#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "Managers/LevelManager.h"
#include "Scene/Scene.h"
#include "UI/Widgets/Widget.h"

#include <format>
#include <numbers>

using namespace Krampus;

namespace
{
	constexpr float pi = std::numbers::pi_v<float>;

	Transform TransformOf(const ITransformable& _object)
	{
		return { _object.GetPosition(), _object.GetRotation(), _object.GetScale() };
	}

	float SegmentDistance(sf::Vector2f _point, sf::Vector2f _a, sf::Vector2f _b)
	{
		const sf::Vector2f _edge = _b - _a;
		const float _t = std::clamp((_point - _a).dot(_edge) / std::max(_edge.lengthSquared(), 0.0001f), 0.f, 1.f);
		return (_point - _a - _edge * _t).length();
	}

	float Snapped(float _value, float _step)
	{
		return std::round(_value / _step) * _step;
	}
}

ITransformable* EditorLayer::GizmoTarget() const
{
	if (hudEditing || context.selectedWidget) return SelectedHudWidget();
	return context.selected;
}

VekaElement* EditorLayer::BuildGizmoToolbar(bool _overflow)
{
	const char* _tools[]{ "All", "Move", "Rotate", "Scale", "Select" };
	const char* _pivots[]{ "Active actor", "Selection center", "Each actor" };
	VekaElement* _snapItems[]{
		veka_help(veka_toggle("Position", gizmoGridSnap), "Snap moves to the grid. Shift temporarily inverts snapping."),
		veka_help(veka_toggle("Objects", gizmoObjectSnap), "Snap to actor bounds or pivots while moving actors or placing measurement points."),
		veka_help(veka_toggle("Rotation", gizmoRotationSnap), "Snap the rotation to the configured angle step. Shift temporarily inverts snapping."),
		veka_help(veka_toggle("Scale", gizmoScaleSnap), "Snap the scale to the configured scale step. Shift temporarily inverts snapping."),
	};
	VekaElement* _items[]{
		veka_help(veka_picker("Tool", gizmoTool, _tools, std::size(_tools), VEKA_PICKER_STYLE_MENU),
			"Choose the visible gizmo handles. Select hides the handles for uninterrupted selection."),
		veka_help(veka_toggle("Local", gizmoLocal), "Turn the gizmo axes with the active actor or HUD widget."),
		veka_help(veka_picker("Pivot", gizmoPivot, _pivots, std::size(_pivots), VEKA_PICKER_STYLE_MENU),
			"Choose the pivot for rotation or scaling when several actors are selected."),
		veka_help(veka_menu("Snap", _snapItems, std::size(_snapItems)), "Choose which gizmo transformations snap to their configured step."),
	};
	if (_overflow) _items[0] = veka_overflow_priority(_items[0], 10.f);
	return veka_disabled(_overflow ? veka_overflow_stack(4.f, _items, std::size(_items))
		: veka_hstack(4.f, _items, std::size(_items)), gizmoDrag.has_value());
}

void EditorLayer::UpdateGizmoMode()
{
	if (gizmoDrag) return;
	const auto _mode = static_cast<GizmoMode>(std::clamp<std::int64_t>(veka_state_get_int(nullptr, gizmoTool), 0, static_cast<int>(GizmoMode::Select)));
	const bool _local = veka_state_get_bool(nullptr, gizmoLocal);
	const int _pivot = static_cast<int>(std::clamp<std::int64_t>(veka_state_get_int(nullptr, gizmoPivot), 0, 2));
	const bool _grid = veka_state_get_bool(nullptr, gizmoGridSnap);
	const bool _objects = veka_state_get_bool(nullptr, gizmoObjectSnap);
	const bool _rotation = veka_state_get_bool(nullptr, gizmoRotationSnap);
	const bool _scale = veka_state_get_bool(nullptr, gizmoScaleSnap);
	if (gizmoMode != _mode) viewportChanged = true;
	gizmoMode = _mode;
	if (_local == viewportSettings.localSpace && _pivot == viewportSettings.pivotMode && _grid == editorSettings.snapToGrid
		&& _objects == viewportSettings.objectSnap && _rotation == viewportSettings.snapRotation && _scale == viewportSettings.snapScale) return;
	viewportSettings.localSpace = _local;
	viewportSettings.pivotMode = _pivot;
	editorSettings.snapToGrid = _grid;
	viewportSettings.objectSnap = _objects;
	viewportSettings.snapRotation = _rotation;
	viewportSettings.snapScale = _scale;
	EngineSettings::SaveSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings });
	viewportChanged = true;
}

std::optional<EditorLayer::GizmoGeometry> EditorLayer::GetGizmo() const
{
	const auto* _target = GizmoTarget();
	if (gizmoDrag)
	{
		GizmoGeometry _geometry = gizmoDrag->geometry;
		if (_target && gizmoDrag->handle <= GizmoHandle::MoveFree)
		{
			_geometry.pivot += _target->GetPosition() - gizmoDrag->leader.position;
			const sf::Vector2f _now = gizmoDrag->widget ? HudScreenPoint(_geometry.pivot) : ViewportScreenPoint(_geometry.pivot);
			const sf::Vector2f _offset = _now - _geometry.origin;
			_geometry.origin = _now;
			_geometry.scaleX += _offset;
			_geometry.scaleY += _offset;
			_geometry.scaleAll += _offset;
		}
		return _geometry;
	}
	if (context.playing || !editorSettings.showGizmo || gizmoMode == GizmoMode::Select || !_target
		|| (context.selected && context.selected->IsHiddenInEditor()) || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return std::nullopt;

	const bool _hud = context.selectedWidget != nullptr;
	if (_hud && HudViewport().size.x * HudViewport().size.y <= 0.f) return std::nullopt;
	FVector2 _pivot = _target->GetPosition();
	if (!_hud && viewportSettings.pivotMode == 1 && context.selection.size() > 1)
		if (const auto _bounds = ActorBounds(context.SelectedRoots())) _pivot = FVector2(_bounds->getCenter());
	const sf::Vector2f _origin = _hud ? HudScreenPoint(_pivot) : ViewportScreenPoint(_pivot);
	if (!sf::FloatRect({}, pictureBounds.size).contains(_origin)) return std::nullopt;
	const float _angle = viewportSettings.localSpace ? _target->GetRotation().ToRadians() : 0.f;
	sf::Vector2f _x{ std::cos(_angle), std::sin(_angle) };
	sf::Vector2f _y{ -_x.y, _x.x };
	if (_hud)
	{
		if (!HudViewport().contains(_origin)) return std::nullopt;
		_x = HudScreenPoint(_pivot + FVector2(_x)) - _origin;
		_y = HudScreenPoint(_pivot + FVector2(_y)) - _origin;
		if (_x.lengthSquared() == 0.f || _y.lengthSquared() == 0.f) return std::nullopt;
		_x = _x.normalized();
		_y = _y.normalized();
	}
	const float _arrow = std::max(editorSettings.gizmoSize, 12.f);
	const float _ring = gizmoMode == GizmoMode::Rotate ? _arrow : _arrow * 0.82f;
	const float _scale = gizmoMode == GizmoMode::Scale ? _arrow : _arrow * 0.5f;
	return GizmoGeometry{ _pivot, _origin, _x, _y, _origin + _x * _scale, _origin + _y * _scale,
		gizmoMode == GizmoMode::Scale ? _origin : _origin + (_x + _y) * (_arrow * 0.3f), _arrow, _ring, _scale, _angle,
		gizmoMode == GizmoMode::All || gizmoMode == GizmoMode::Move,
		gizmoMode == GizmoMode::All || gizmoMode == GizmoMode::Rotate,
		gizmoMode == GizmoMode::All || gizmoMode == GizmoMode::Scale };
}

EditorLayer::GizmoHandle EditorLayer::HitGizmo(const GizmoGeometry& _geometry, sf::Vector2f _pointer) const
{
	const sf::Vector2f _offset = _pointer - _geometry.origin;
	const auto _near = [_pointer](sf::Vector2f _point) { return (_pointer - _point).lengthSquared() <= 81.f; };
	if (_geometry.scale && _near(_geometry.scaleX)) return GizmoHandle::ScaleX;
	if (_geometry.scale && _near(_geometry.scaleY)) return GizmoHandle::ScaleY;
	if (_geometry.scale && _near(_geometry.scaleAll)) return GizmoHandle::ScaleAll;
	if (_geometry.move && std::abs(_offset.x) <= 9.f && std::abs(_offset.y) <= 9.f) return GizmoHandle::MoveFree;
	const auto _nearAxis = [&](sf::Vector2f _axis)
	{
		return SegmentDistance(_offset, _axis * 12.f, _axis * (_geometry.arrowLength + 10.f)) <= 8.f;
	};
	if (_geometry.move && _nearAxis(_geometry.x)) return GizmoHandle::MoveX;
	if (_geometry.move && _nearAxis(_geometry.y)) return GizmoHandle::MoveY;
	if (_geometry.rotate && std::abs(_offset.length() - _geometry.ringRadius) < 7.f) return GizmoHandle::Ring;
	return GizmoHandle::None;
}

std::uint32_t EditorLayer::GizmoCursor(float _x, float _y, void* _user)
{
	const auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.selectionBox || _editor.panButton || (_editor.spaceHeld && _editor.viewportSettings.panWithSpace)) return VEKA_CURSOR_DEFAULT;
	if (_editor.measureTool) return VEKA_CURSOR_POINTING_HAND;
	const auto _geometry = _editor.GetGizmo();
	if (!_geometry) return VEKA_CURSOR_DEFAULT;
	const GizmoHandle _handle = _editor.gizmoDrag ? _editor.gizmoDrag->handle : _editor.HitGizmo(*_geometry, { _x, _y });
	switch (_handle)
	{
	case GizmoHandle::None: return VEKA_CURSOR_DEFAULT;
	case GizmoHandle::MoveX: return VEKA_CURSOR_RESIZE_HORIZONTAL;
	case GizmoHandle::MoveY: return VEKA_CURSOR_RESIZE_VERTICAL;
	case GizmoHandle::Ring: return VEKA_CURSOR_POINTING_HAND;
	default: return VEKA_CURSOR_RESIZE_ALL;
	}
}

bool EditorLayer::CanOpenViewportContext(float, float, void* _user)
{
	const auto& _editor = *static_cast<const EditorLayer*>(_user);
	return !_editor.gizmoDrag && !_editor.measureTool && !_editor.hudEditing;
}

bool EditorLayer::BeginGizmoDrag(const VekaDragValue& _value)
{
	const auto _geometry = GetGizmo();
	if (!_geometry) return false;
	const sf::Vector2f _pointer{ _value.x, _value.y };
	const GizmoHandle _handle = HitGizmo(*_geometry, _pointer);
	if (_handle == GizmoHandle::None) return false;
	Level* _level = context.GetLevel();
	if (!_level || !Cast<SceneLevel>(_level)) return true;
	std::vector<Actor*> _roots = context.SelectedRoots();
	Widget* _widget = SelectedHudWidget();
	if (_roots.empty() && !_widget) return true;
	GizmoDrag _drag{};
	_drag.widget = _widget;
	_drag.handle = _handle;
	_drag.geometry = *_geometry;
	_drag.pointer = _drag.start = _pointer;
	_drag.startWorld = _widget ? HudWorldPoint(_pointer) : ViewportWorldPoint(_pointer);
	_drag.serial = engine.GetLevelManager()->GetLevelSerial();
	_drag.pivotMode = _roots.size() > 1 ? viewportSettings.pivotMode : 0;
	if (!_widget) _drag.bounds = ActorBounds(_roots).value_or(sf::FloatRect(_geometry->pivot, {}));
	const FVector2 _offset = _widget ? _drag.startWorld - _geometry->pivot : FVector2(_pointer - _geometry->origin);
	_drag.lastAngle = std::atan2(_offset.y, _offset.x);

	if (!_widget && (_value.modifiers & VEKA_MODIFIER_OPTION) && _handle != GizmoHandle::Ring)
	{
		const auto _clipboard = EDITOR_SAVED_DIRECTORY / "_veka_duplicate.ka7";
		if (!Scene::CopyActors(_roots, _clipboard)) return true;
		const int _previousChanges = context.sceneChanges;
		context.history.Record(context, "Duplicate");
		if (context.sceneChanges == _previousChanges) return true;
		auto _copies = Scene::PasteActors(*_level, _clipboard);
		if (_copies.empty())
		{
			context.history.DropLast(context, "Duplicate");
			return true;
		}
		for (const Actor* _actor : context.selection) _drag.previousSelection.push_back(_actor->GetId());
		_drag.previousLeader = context.selected->GetId();
		const auto _leaderIndex = std::distance(_roots.begin(), std::find(_roots.begin(), _roots.end(), context.selected));
		context.Select(nullptr);
		for (Actor* _copy : _copies) context.AddToSelection(_copy);
		if (static_cast<std::size_t>(_leaderIndex) < _copies.size()) context.AddToSelection(_copies[_leaderIndex]);
		_roots = std::move(_copies);
		_drag.recorded = _drag.duplicated = true;
	}
	_drag.leader = TransformOf(*GizmoTarget());
	for (Actor* _root : _roots) _drag.actors.emplace_back(_root, TransformOf(*_root));
	CancelPan();
	glidingCamera = false;
	gizmoDrag = std::move(_drag);
	viewportChanged = true;
	return true;
}

void EditorLayer::UpdateGizmoDrag(const VekaDragValue& _value)
{
	if (!gizmoDrag) return;
	if (gizmoDrag->serial != engine.GetLevelManager()->GetLevelSerial())
	{
		gizmoDrag.reset();
		viewportChanged = true;
		return;
	}
	if (gizmoDrag->widget && (gizmoDrag->widget != SelectedHudWidget() || HudViewport().size.x * HudViewport().size.y <= 0.f)) return;
	GizmoDrag& _drag = *gizmoDrag;
	const GizmoGeometry& _geometry = _drag.geometry;
	const sf::Vector2f _pointer{ _value.x, _value.y };
	_drag.pointer = _pointer;
	if (!_drag.recorded && _pointer == _drag.start) return;
	const bool _shift = _value.modifiers & VEKA_MODIFIER_SHIFT;
	const bool _move = _drag.handle <= GizmoHandle::MoveFree;
	const bool _rotate = _drag.handle == GizmoHandle::Ring;
	FVector2 _delta;
	FVector2 _scale(1.f, 1.f);
	float _angle = 0.f;
	_drag.note.clear();
	if (_move)
	{
		const FVector2 _offset = (_drag.widget ? HudWorldPoint(_pointer) : ViewportWorldPoint(_pointer)) - _drag.startWorld;
		const float _step = static_cast<float>(std::max(editorSettings.gridSize, 1));
		const bool _snap = editorSettings.snapToGrid != _shift;
		const bool _x = _drag.handle != GizmoHandle::MoveY, _y = _drag.handle != GizmoHandle::MoveX;
		const FVector2 _axisX(std::cos(_geometry.axisAngle), std::sin(_geometry.axisAngle));
		if (_drag.handle == GizmoHandle::MoveFree || (_axisX.x > 0.f && std::abs(_axisX.y) < 0.0001f))
		{
			_delta = { _x ? _offset.x : 0.f, _y ? _offset.y : 0.f };
			if (_snap)
			{
				if (_x) _delta.x = Snapped(_geometry.pivot.x + _delta.x, _step) - _geometry.pivot.x;
				if (_y) _delta.y = Snapped(_geometry.pivot.y + _delta.y, _step) - _geometry.pivot.y;
			}
			if (!_drag.widget) _delta = SnapGizmoMove(_drag, _delta, _x, _y);
		}
		else
		{
			const FVector2 _axis = _x ? _axisX : FVector2(-_axisX.y, _axisX.x);
			const float _distance = _axis.Dot(_offset);
			_delta = _axis * (_snap ? Snapped(_distance, _step) : _distance);
		}
		_drag.note = std::format("dX {:+.0f} px   dY {:+.0f} px", _delta.x, _delta.y);
	}
	else if (_rotate)
	{
		const FVector2 _offset = _drag.widget ? HudWorldPoint(_pointer) - _geometry.pivot : FVector2(_pointer - _geometry.origin);
		const float _now = std::atan2(_offset.y, _offset.x);
		_drag.angle += std::remainder(_now - _drag.lastAngle, 2.f * pi);
		_drag.lastAngle = _now;
		_angle = _drag.angle;
		if (viewportSettings.snapRotation != _shift)
		{
			const float _step = Angle::FromDegrees(std::max(viewportSettings.rotationSnap, 0.1f)).ToRadians();
			const float _base = _drag.pivotMode == 0 ? _drag.leader.rotation.ToRadians() : 0.f;
			_angle = Snapped(_base + _angle, _step) - _base;
		}
		_drag.note = std::format("Rotation {:+.1f}\xC2\xB0", Angle::FromRadians(_angle).ToDegrees());
	}
	else
	{
		const sf::Vector2f _offset = _pointer - _drag.start;
		const float _x = _offset.dot(_geometry.x), _y = _offset.dot(_geometry.y);
		const float _step = std::max(viewportSettings.scaleSnap, 0.001f);
		const auto _factor = [&](float _pixels)
		{
			const float _value = std::max(0.01f, 1.f + _pixels / _geometry.scaleReach);
			return viewportSettings.snapScale != _shift ? std::max(_step, Snapped(_value, _step)) : _value;
		};
		if (_drag.handle == GizmoHandle::ScaleX) _scale.x = _factor(_x);
		if (_drag.handle == GizmoHandle::ScaleY) _scale.y = _factor(_y);
		if (_drag.handle == GizmoHandle::ScaleAll) _scale.x = _scale.y = _factor((_x + _y) * 0.7071068f);
		_drag.note = std::format("Scale {:.0f}% x {:.0f}%", _scale.x * 100.f, _scale.y * 100.f);
	}
	const char* _label = _move ? "Move" : _rotate ? "Rotate" : "Scale";
	const float _frame = _drag.leader.rotation.ToRadians();
	const auto _apply = [&](ITransformable& _object, const Transform& _start)
	{
		const FVector2 _pivot = _drag.pivotMode == 2 ? _start.position : _geometry.pivot;
		FVector2 _position = _start.position + _delta;
		if (!_move)
		{
			const FVector2 _offset = (_start.position - _pivot).Rotated(-_frame);
			_position = _pivot + FVector2(_offset.x * _scale.x, _offset.y * _scale.y).Rotated(_frame + _angle);
		}
		if (viewportSettings.pixelPerfect) _position = { std::round(_position.x), std::round(_position.y) };
		const Angle _rotation = _start.rotation + _angle;
		const FVector2 _resultScale(_start.scale.x * _scale.x, _start.scale.y * _scale.y);
		if (!_drag.recorded)
		{
			if ((_position - _start.position).LengthSquared() < 0.000001f && _angle == 0.f && _resultScale == _start.scale) return true;
			const int _before = context.sceneChanges;
			context.history.Record(context, _label);
			_drag.recorded = context.sceneChanges != _before;
			if (!_drag.recorded) return false;
		}
		// Keep the same setter ordering as other scene transforms so children follow their parent.
		_object.SetPosition(_position);
		if (_rotate) _object.SetRotation(_rotation);
		if (!_move && !_rotate) _object.SetScale(_resultScale);
		return true;
	};
	if (_drag.widget) _apply(*_drag.widget, _drag.leader);
	else
		for (const auto& [_actor, _start] : _drag.actors)
			if (context.IsSelected(_actor) && !_apply(*_actor, _start)) break;
	viewportChanged = true;
}

void EditorLayer::FinishGizmoDrag(bool _cancel)
{
	if (!gizmoDrag) return;
	GizmoDrag _drag = std::move(*gizmoDrag);
	gizmoDrag.reset();
	viewportChanged = true;
	if (_drag.serial != engine.GetLevelManager()->GetLevelSerial() || !_drag.recorded) return;
	const bool _move = _drag.handle <= GizmoHandle::MoveFree;
	const bool _rotate = _drag.handle == GizmoHandle::Ring;
	const char* _label = _drag.duplicated ? "Duplicate" : _move ? "Move" : _rotate ? "Rotate" : "Scale";
	if (_cancel && _drag.duplicated)
	{
		for (const auto& [_actor, _start] : _drag.actors)
			if (context.IsSelected(_actor)) _actor->Destroy();
		context.Select(nullptr);
		Actor* _leader = nullptr;
		if (Level* _level = context.GetLevel())
			for (const auto& _actor : _level->GetActorManager().GetActors())
			{
				if (std::find(_drag.previousSelection.begin(), _drag.previousSelection.end(), _actor->GetId()) != _drag.previousSelection.end())
					context.AddToSelection(_actor.get());
				if (_drag.previousLeader == _actor->GetId()) _leader = _actor.get();
			}
		if (_leader) context.AddToSelection(_leader);
	}
	bool _changed = _drag.duplicated;
	if (_drag.widget && _drag.widget == SelectedHudWidget())
	{
		if (_cancel) _drag.widget->SetTransform(_drag.leader);
		else
		{
			const auto _end = TransformOf(*_drag.widget);
			_changed = (_end.position - _drag.leader.position).LengthSquared() >= 0.000001f
				|| _end.rotation.ToRadians() != _drag.leader.rotation.ToRadians() || _end.scale != _drag.leader.scale;
		}
	}
	for (const auto& [_actor, _start] : _drag.actors)
	{
		if (_drag.duplicated || !context.IsSelected(_actor)) continue;
		if (_cancel) _actor->SetTransform(_start);
		else if ((_actor->GetPosition() - _start.position).LengthSquared() >= 0.000001f
			|| _actor->GetRotation().ToRadians() != _start.rotation.ToRadians() || _actor->GetScale() != _start.scale) _changed = true;
	}
	if (_cancel || !_changed) context.history.DropLast(context, _label);
}

void EditorLayer::Undo(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.gizmoDrag && _editor.context.history.Undo(_editor.context)) _editor.viewportChanged = true;
}

void EditorLayer::Redo(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.gizmoDrag && _editor.context.history.Redo(_editor.context)) _editor.viewportChanged = true;
}
