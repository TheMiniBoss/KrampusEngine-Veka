#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "GameFramework/Level.h"

#include <algorithm>
#include <format>
#include <numbers>

using namespace Krampus;

namespace
{
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	constexpr VekaColor measureColor{ 1.f, 0.79f, 0.30f, 1.f };
	constexpr float endpointRadius = 9.f;
	constexpr float removeRadius = 8.f;

	void Stroke(VekaCanvasCtx* _canvas, const VekaPath* _path, VekaColor _color, float _width)
	{
		const VekaStrokeStyle _style = veka_stroke_style(_width);
		veka_canvas_stroke(_canvas, _path, _color, &_style);
	}
}

void EditorLayer::ToggleMeasureTool(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.measureTool)
	{
		_editor.CloseMeasureTool();
		return;
	}
	if (_editor.context.playing || !_editor.context.cameraReady || _editor.gizmoDrag || _editor.primaryGesture || _editor.panButton) return;
	_editor.CloseHudEditing();
	_editor.measureTool = true;
	_editor.measureScene = _editor.context.scenePath;
	_editor.context.Select(nullptr);
	_editor.context.selectedWidget = nullptr;
	_editor.contextActor.reset();
	_editor.viewportChanged = true;
}

void EditorLayer::CloseMeasureTool()
{
	if (!measureTool) return;
	measureTool = false;
	measureScene.clear();
	measurements.clear();
	CancelMeasurement();
	viewportChanged = true;
}

void EditorLayer::UpdateMeasureScene()
{
	if (measureTool && (context.playing || !context.GetLevel() || measureScene != context.scenePath)) CloseMeasureTool();
}

void EditorLayer::CancelMeasurement()
{
	if (!measurementDrag) return;
	measurementDrag.reset();
	viewportChanged = true;
}

FVector2 EditorLayer::SnapViewportPoint(sf::Vector2f _pointer, bool _shift) const
{
	const sf::Vector2f _world = ViewportWorldPoint(_pointer);
	if (Level* _level = context.GetLevel(); _level && viewportSettings.objectSnap)
	{
		const float _scale = context.cameraZoom * pictureBounds.size.x / std::max(static_cast<float>(window.getSize().x), 1.f);
		const float _radius = viewportSettings.snapDistance / std::max(_scale, 0.001f);
		float _best = _radius * _radius;
		std::optional<sf::Vector2f> _nearest;
		const auto _consider = [&](sf::Vector2f _point)
		{
			const float _distance = (_point - _world).lengthSquared();
			if (_distance >= _best) return;
			_best = _distance;
			_nearest = _point;
		};
		for (const auto& _actor : _level->GetActorManager().GetActors())
		{
			if (!_actor->IsActive() || _actor->IsHiddenInEditor() || _actor->IsPendingDestroy()) continue;
			const sf::FloatRect _bounds = BoundsOfActor(*_actor);
			const sf::Vector2f _min = _bounds.position, _max = _min + _bounds.size, _center = _bounds.getCenter();
			for (const float _x : { _min.x, _center.x, _max.x })
				for (const float _y : { _min.y, _center.y, _max.y }) _consider({ _x, _y });
			_consider(_actor->GetPosition());
		}
		if (_nearest) return FVector2(*_nearest);
	}
	const bool _grid = editorSettings.snapToGrid != _shift;
	if (_grid || viewportSettings.pixelPerfect)
	{
		const float _step = _grid ? static_cast<float>(std::max(editorSettings.gridSize, 1)) : 1.f;
		return { std::round(_world.x / _step) * _step, std::round(_world.y / _step) * _step };
	}
	return FVector2(_world);
}

void EditorLayer::BeginMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers)
{
	const FVector2 _point = SnapViewportPoint(_pointer, (_modifiers & VEKA_MODIFIER_SHIFT) != 0);
	MeasurementDrag _drag{ { _point, _point }, std::nullopt, false };
	float _nearest = endpointRadius * endpointRadius;
	for (std::size_t _i = 0; _i < measurements.size(); ++_i)
	{
		const Measurement& _line = measurements[_i];
		const float _start = (ViewportScreenPoint(_line.start) - _pointer).lengthSquared();
		const float _end = (ViewportScreenPoint(_line.end) - _pointer).lengthSquared();
		const float _distance = std::min(_start, _end);
		if (_distance >= _nearest) continue;
		_nearest = _distance;
		_drag = { _line, _i, _start <= _end };
	}
	measurementDrag = _drag;
	viewportChanged = true;
}

void EditorLayer::MoveMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers)
{
	if (!measurementDrag) return;
	const FVector2 _point = SnapViewportPoint(_pointer, (_modifiers & VEKA_MODIFIER_SHIFT) != 0);
	auto& _draft = *measurementDrag;
	(_draft.movesStart ? _draft.line.start : _draft.line.end) = _point;
	viewportChanged = true;
}

void EditorLayer::FinishMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers)
{
	if (!measurementDrag) return;
	MoveMeasurement(_pointer, _modifiers);
	const auto& _draft = *measurementDrag;
	const FVector2 _delta = _draft.line.end - _draft.line.start;
	const bool _empty = std::abs(_delta.x) < 0.5f && std::abs(_delta.y) < 0.5f;
	if (_draft.index)
	{
		if (_empty) measurements.erase(measurements.begin() + *_draft.index);
		else measurements[*_draft.index] = _draft.line;
	}
	else if (!_empty) measurements.push_back(_draft.line);
	CancelMeasurement();
}

void EditorLayer::RemoveMeasurement(sf::Vector2f _pointer)
{
	if (measurementDrag || panButton || context.playing) return;
	float _nearest = removeRadius * removeRadius;
	auto _remove = measurements.end();
	for (auto _it = measurements.begin(); _it != measurements.end(); ++_it)
	{
		const sf::Vector2f _start = ViewportScreenPoint(_it->start);
		const sf::Vector2f _ab = ViewportScreenPoint(_it->end) - _start;
		const float _position = std::clamp((_pointer - _start).dot(_ab) / std::max(_ab.lengthSquared(), 0.001f), 0.f, 1.f);
		const float _distance = (_pointer - _start - _ab * _position).lengthSquared();
		if (_distance >= _nearest) continue;
		_nearest = _distance;
		_remove = _it;
	}
	if (_remove == measurements.end()) return;
	measurements.erase(_remove);
	viewportChanged = true;
}

void EditorLayer::DrawMeasurements(VekaCanvasCtx* _canvas, float _width, float _height) const
{
	if (pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return;
	const auto _draw = [&](const Measurement& _line)
	{
		const sf::Vector2f _a = ViewportScreenPoint(_line.start), _b = ViewportScreenPoint(_line.end);
		const sf::Vector2f _corner{ _b.x, _a.y };
		const Path _legs(veka_path_new(), veka_path_free);
		veka_path_move_to(_legs.get(), _a.x, _a.y);
		veka_path_line_to(_legs.get(), _corner.x, _corner.y);
		veka_path_line_to(_legs.get(), _b.x, _b.y);
		Stroke(_canvas, _legs.get(), { measureColor.r, measureColor.g, measureColor.b, 0.48f }, 1.f);
		const Path _diagonal(veka_path_new(), veka_path_free);
		veka_path_move_to(_diagonal.get(), _a.x, _a.y);
		veka_path_line_to(_diagonal.get(), _b.x, _b.y);
		Stroke(_canvas, _diagonal.get(), measureColor, 2.f);
		for (const auto _point : { _a, _b })
		{
			const Path _ring(veka_path_circle(_point.x, _point.y, 5.f), veka_path_free);
			Stroke(_canvas, _ring.get(), measureColor, 2.f);
		}
		const sf::Vector2f _delta = _line.end - _line.start;
		const float _angle = std::atan2(_delta.y, _delta.x) * (180.f / std::numbers::pi_v<float>);
		const std::string _text = std::format("{:.1f} px   dX {:.1f}   dY {:.1f}   {:.1f}\xC2\xB0", _delta.length(), _delta.x, _delta.y, _angle);
		float _textWidth = 0.f, _textHeight = 0.f;
		veka_canvas_measure_text(_canvas, _text.c_str(), &_textWidth, &_textHeight);
		const auto _anchor = (_a + _b) * 0.5f + sf::Vector2f{ 10.f, 6.f };
		const float _x = std::clamp(_anchor.x, 3.f, std::max(3.f, _width - _textWidth - 13.f));
		const float _y = std::clamp(_anchor.y, 3.f, std::max(3.f, _height - _textHeight - 9.f));
		const Path _label(veka_path_rounded_rect(_x, _y, _textWidth + 10.f, _textHeight + 6.f, 3.f), veka_path_free);
		veka_canvas_fill(_canvas, _label.get(), { 0.08f, 0.085f, 0.10f, 0.92f }, VEKA_FILL_RULE_NON_ZERO);
		veka_canvas_text_styled(_canvas, _text.c_str(), _x + 5.f, _y + 3.f, 0.f, measureColor);
	};
	for (std::size_t _i = 0; _i < measurements.size(); ++_i)
		if (!measurementDrag || measurementDrag->index != _i) _draw(measurements[_i]);
	if (measurementDrag) _draw(measurementDrag->line);
	else if (viewportPointer && !panButton && !textInputActive && !(viewportSettings.panWithSpace && spaceHeld))
	{
		const sf::Vector2f _point = ViewportScreenPoint(SnapViewportPoint(*viewportPointer, measureShift));
		const Path _ring(veka_path_circle(_point.x, _point.y, 4.f), veka_path_free);
		Stroke(_canvas, _ring.get(), measureColor, 1.5f);
	}
}

VekaElement* EditorLayer::BuildMeasureBar()
{
	VekaElement* _items[]{ veka_spacer(), veka_text("Drag to measure or move an endpoint. Right-click a line to remove it."),
		veka_help(veka_button("Exit Measure Tool", ToggleMeasureTool, this), "End measuring and clear the temporary measurements. Escape also exits."),
		veka_spacer() };
	return veka_background_paint(veka_padding(veka_hstack(8.f, _items, std::size(_items)), 4.f), veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}
