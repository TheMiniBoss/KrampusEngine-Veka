#include "EditorLayer.h"

#include "Utilities/System/Transformable.h"

using namespace Krampus;

namespace
{
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;

	void Stroke(VekaCanvasCtx* _canvas, const VekaPath* _path, VekaColor _color, float _width)
	{
		const VekaStrokeStyle _style = veka_stroke_style(_width);
		veka_canvas_stroke(_canvas, _path, _color, &_style);
	}

	void Segment(VekaCanvasCtx* _canvas, sf::Vector2f _from, sf::Vector2f _to, VekaColor _color, float _width)
	{
		const Path _path(veka_path_new(), veka_path_free);
		veka_path_move_to(_path.get(), _from.x, _from.y);
		veka_path_line_to(_path.get(), _to.x, _to.y);
		Stroke(_canvas, _path.get(), _color, _width);
	}

	void Label(VekaCanvasCtx* _canvas, sf::Vector2f _at, const char* _label)
	{
		float _width = 0.f, _height = 0.f;
		veka_canvas_measure_text(_canvas, _label, &_width, &_height);
		const Path _path(veka_path_rounded_rect(_at.x - 4.f, _at.y - 2.f, _width + 8.f, _height + 4.f, 3.f), veka_path_free);
		veka_canvas_fill(_canvas, _path.get(), { 0.07f, 0.075f, 0.09f, 0.89f }, VEKA_FILL_RULE_NON_ZERO);
		veka_canvas_text(_canvas, _label, _at.x, _at.y);
	}
}

void EditorLayer::DrawGizmo(VekaCanvasCtx* _canvas) const
{
	const auto _shape = GetGizmo();
	const auto* _target = GizmoTarget();
	if (!_shape || !_target) return;
	const GizmoGeometry& _geometry = *_shape;
	const sf::Vector2f _origin = _geometry.origin;
	const bool _pointing = viewportPointer && !panButton && !selectionBox && !(spaceHeld && viewportSettings.panWithSpace);
	const GizmoHandle _hot = gizmoDrag ? gizmoDrag->handle : _pointing ? HitGizmo(_geometry, *viewportPointer) : GizmoHandle::None;
	const VekaColor _red{ 0.92f, 0.28f, 0.26f, 1.f };
	const VekaColor _green{ 0.35f, 0.83f, 0.41f, 1.f };
	const VekaColor _gold{ 0.95f, 0.76f, 0.31f, 1.f };
	const VekaColor _shadow{ 0.f, 0.f, 0.f, gizmoDrag ? 0.25f : 0.78f };
	const auto _tint = [&](GizmoHandle _handle, VekaColor _color)
	{
		if (_handle == _hot)
		{
			_color.r = std::lerp(_color.r, 1.f, 0.22f);
			_color.g = std::lerp(_color.g, 1.f, 0.22f);
			_color.b = std::lerp(_color.b, 1.f, 0.22f);
		}
		else if (gizmoDrag) _color.a *= 0.25f;
		return _color;
	};
	const auto _box = [&](sf::Vector2f _point, float _half, VekaColor _color)
	{
		const Path _path(veka_path_rounded_rect(_point.x - _half, _point.y - _half, _half * 2.f, _half * 2.f, 1.5f), veka_path_free);
		veka_canvas_fill(_canvas, _path.get(), _color, VEKA_FILL_RULE_NON_ZERO);
		Stroke(_canvas, _path.get(), _shadow, 1.5f);
	};
	if (_geometry.rotate)
	{
		const VekaColor _color = _tint(GizmoHandle::Ring, { 0.88f, 0.89f, 0.92f, 0.92f });
		const Path _ring(veka_path_circle(_origin.x, _origin.y, _geometry.ringRadius), veka_path_free);
		Stroke(_canvas, _ring.get(), { 0.f, 0.f, 0.f, _color.a * 0.47f }, 5.f);
		Stroke(_canvas, _ring.get(), _color, _hot == GizmoHandle::Ring ? 3.f : 2.f);
		const auto _direction = [&](float _angle)
		{
			const sf::Vector2f _unit{ std::cos(_angle), std::sin(_angle) };
			if (!context.selectedWidget) return _unit;
			const auto _projected = HudScreenPoint(_geometry.pivot + FVector2(_unit)) - _origin;
			return _projected.lengthSquared() > 0.f ? _projected.normalized() : _unit;
		};
		const sf::Vector2f _tick = _origin + _direction(_target->GetRotation().ToRadians()) * _geometry.ringRadius;
		const Path _mark(veka_path_circle(_tick.x, _tick.y, 4.f), veka_path_free);
		veka_canvas_fill(_canvas, _mark.get(), _color, VEKA_FILL_RULE_NON_ZERO);
		if (gizmoDrag && _hot == GizmoHandle::Ring)
		{
			const Path _sector(veka_path_new(), veka_path_free);
			veka_path_move_to(_sector.get(), _origin.x, _origin.y);
			const auto _from = _direction(gizmoDrag->lastAngle - gizmoDrag->angle);
			const float _begin = _from.angle().asDegrees();
			const float _sweep = (_target->GetRotation() - gizmoDrag->leader.rotation).ToDegrees();
			veka_path_arc(_sector.get(), _origin.x, _origin.y, _geometry.ringRadius, _begin, _begin + _sweep);
			veka_path_close(_sector.get());
			veka_canvas_fill(_canvas, _sector.get(), { _gold.r, _gold.g, _gold.b, 0.30f }, VEKA_FILL_RULE_NON_ZERO);
			Segment(_canvas, _origin, gizmoDrag->pointer, _gold, 1.5f);
		}
	}
	if (_geometry.move)
	{
		const auto _arrow = [&](sf::Vector2f _direction, GizmoHandle _handle, VekaColor _base)
		{
			const VekaColor _color = _tint(_handle, _base);
			const sf::Vector2f _end = _origin + _direction * _geometry.arrowLength;
			const sf::Vector2f _side{ -_direction.y, _direction.x };
			const sf::Vector2f _tip = _end + _direction * 10.f;
			const sf::Vector2f _a = _end - _direction * 4.f + _side * 6.f;
			const sf::Vector2f _b = _end - _direction * 4.f - _side * 6.f;
			Segment(_canvas, _origin, _end, _color, _hot == _handle ? 4.f : 3.f);
			const Path _head(veka_path_new(), veka_path_free);
			veka_path_move_to(_head.get(), _tip.x, _tip.y);
			veka_path_line_to(_head.get(), _a.x, _a.y);
			veka_path_line_to(_head.get(), _b.x, _b.y);
			veka_path_close(_head.get());
			veka_canvas_fill(_canvas, _head.get(), _color, VEKA_FILL_RULE_NON_ZERO);
		};
		_arrow(_geometry.x, GizmoHandle::MoveX, _red);
		_arrow(_geometry.y, GizmoHandle::MoveY, _green);
		_box(_origin, _hot == GizmoHandle::MoveFree ? 7.f : 6.f, _tint(GizmoHandle::MoveFree, _gold));
	}
	if (_geometry.scale)
	{
		const VekaColor _x = _tint(GizmoHandle::ScaleX, { _red.r * 0.75f, _red.g * 0.75f, _red.b * 0.75f, 1.f });
		const VekaColor _y = _tint(GizmoHandle::ScaleY, { _green.r * 0.75f, _green.g * 0.75f, _green.b * 0.75f, 1.f });
		if (!_geometry.move)
		{
			Segment(_canvas, _origin, _geometry.scaleX, _x, 2.f);
			Segment(_canvas, _origin, _geometry.scaleY, _y, 2.f);
		}
		_box(_geometry.scaleX, _hot == GizmoHandle::ScaleX ? 6.f : 5.f, _x);
		_box(_geometry.scaleY, _hot == GizmoHandle::ScaleY ? 6.f : 5.f, _y);
		_box(_geometry.scaleAll, _hot == GizmoHandle::ScaleAll ? 6.f : 5.f, _tint(GizmoHandle::ScaleAll, { 0.75f, 0.75f, 0.79f, 1.f }));
	}
	if (gizmoDrag)
	{
		const VekaColor _guide{ 0.4f, 0.82f, 0.94f, 0.88f };
		for (const SnapGuide& _item : gizmoDrag->guides)
		{
			const sf::Vector2f _a = ViewportScreenPoint(_item.start), _b = ViewportScreenPoint(_item.end);
			Segment(_canvas, _a, _b, _guide, 1.f);
			if (_item.gap)
			{
				const sf::Vector2f _d = _b - _a;
				const sf::Vector2f _n = sf::Vector2f(-_d.y, _d.x) * (5.f / std::max(_d.length(), 0.001f));
				Segment(_canvas, _a - _n, _a + _n, _guide, 1.f);
				Segment(_canvas, _b - _n, _b + _n, _guide, 1.f);
			}
			if (!_item.label.empty()) Label(_canvas, (_a + _b) * 0.5f, _item.label.c_str());
		}
		if (!gizmoDrag->note.empty())
		{
			const std::string _text = gizmoDrag->note + "\nEscape: cancel";
			Label(_canvas, gizmoDrag->pointer + sf::Vector2f{ 18.f, 10.f }, _text.c_str());
		}
	}
	else if (_hot != GizmoHandle::None && _pointing)
	{
		const char* _help[]{ "", "Move on X", "Move on Y", context.selectedWidget ? "Move freely" : "Move freely (Alt: duplicate)", "Rotate", "Scale X", "Scale Y", "Scale both" };
		Label(_canvas, *viewportPointer + sf::Vector2f{ 16.f, 14.f }, _help[static_cast<std::size_t>(_hot)]);
	}
}
