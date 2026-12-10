#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "Components/CameraComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/SpatialSoundComponent.h"
#include "Components/SpriteComponent.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Managers/LevelManager.h"
#include "Utilities/Math/Polygon2D.h"

#include <string_view>
#include <format>
#include <unordered_set>

using namespace Krampus;

namespace
{
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	constexpr VekaColor selectionColor{ 0.30f, 0.55f, 0.96f, 1.f };
	constexpr VekaColor hoverColor{ 0.44f, 0.64f, 0.97f, 1.f };
	constexpr VekaColor removeColor{ 0.92f, 0.36f, 0.36f, 1.f };
	constexpr std::uint32_t addModifiers = VEKA_MODIFIER_CONTROL | VEKA_MODIFIER_SHIFT;

	bool Visible(const Actor& _actor)
	{
		return _actor.IsActive() && !_actor.IsHiddenInEditor() && !_actor.IsPendingDestroy();
	}

	Polygon2D Outline(Actor& _actor)
	{
		const auto* _sprite = _actor.GetComponent<SpriteComponent>();
		if (!_sprite || !_sprite->GetShapeObject()) return {};
		return Polygon2D(Polygon2D::Transform(_sprite->GetShapeObject()->GetOutline().points,
			_sprite->GetPosition(), _sprite->GetRotation(), _sprite->GetScale()));
	}

	sf::FloatRect Between(sf::Vector2f _a, sf::Vector2f _b)
	{
		return { { std::min(_a.x, _b.x), std::min(_a.y, _b.y) }, { std::abs(_b.x - _a.x), std::abs(_b.y - _a.y) } };
	}

	bool Overlaps(const sf::FloatRect& _a, const sf::FloatRect& _b)
	{
		const auto _endA = _a.position + _a.size;
		const auto _endB = _b.position + _b.size;
		return _a.position.x <= _endB.x && _endA.x >= _b.position.x
			&& _a.position.y <= _endB.y && _endA.y >= _b.position.y;
	}

	bool BoxIsLargeEnough(sf::Vector2f _start, sf::Vector2f _end)
	{
		return std::max(std::abs(_end.x - _start.x), std::abs(_end.y - _start.y)) > 4.f;
	}

	void Stroke(VekaCanvasCtx* _canvas, const VekaPath* _path, VekaColor _color, float _width)
	{
		const VekaStrokeStyle _style = veka_stroke_style(_width);
		veka_canvas_stroke(_canvas, _path, _color, &_style);
	}

	void StrokeRect(VekaCanvasCtx* _canvas, const sf::FloatRect& _rect, VekaColor _color, float _width = 1.f)
	{
		const Path _path(veka_path_rect(_rect.position.x, _rect.position.y, _rect.size.x, _rect.size.y), veka_path_free);
		Stroke(_canvas, _path.get(), _color, _width);
	}

	void StrokeLine(VekaCanvasCtx* _canvas, sf::Vector2f _from, sf::Vector2f _to, VekaColor _color)
	{
		const Path _path(veka_path_new(), veka_path_free);
		veka_path_move_to(_path.get(), _from.x, _from.y);
		veka_path_line_to(_path.get(), _to.x, _to.y);
		Stroke(_canvas, _path.get(), _color, 1.f);
	}

	void Label(VekaCanvasCtx* _canvas, sf::Vector2f _at, const std::string& _text)
	{
		float _width = 0.f, _height = 0.f;
		veka_canvas_measure_text(_canvas, _text.c_str(), &_width, &_height);
		const Path _background(veka_path_rounded_rect(_at.x - 4.f, _at.y - 2.f, _width + 8.f, _height + 4.f, 3.f), veka_path_free);
		veka_canvas_fill(_canvas, _background.get(), { 0.07f, 0.075f, 0.09f, 0.88f }, VEKA_FILL_RULE_NON_ZERO);
		veka_canvas_text(_canvas, _text.c_str(), _at.x, _at.y);
	}
}

void EditorContext::Select(Actor* _actor)
{
	selection.clear();
	selected = _actor;
	if (!_actor) return;
	selection.push_back(_actor);
	selectedWidget = nullptr;
}

void EditorContext::AddToSelection(Actor* _actor)
{
	if (!_actor) return;
	if (!IsSelected(_actor)) selection.push_back(_actor);
	selected = _actor;
	selectedWidget = nullptr;
}

void EditorContext::ToggleSelected(Actor* _actor)
{
	if (!IsSelected(_actor))
	{
		AddToSelection(_actor);
		return;
	}
	std::erase(selection, _actor);
	if (selected == _actor) selected = selection.empty() ? nullptr : selection.back();
}

bool EditorContext::IsSelected(const Actor* _actor) const
{
	return _actor && std::find(selection.begin(), selection.end(), _actor) != selection.end();
}

std::vector<Actor*> EditorContext::SelectedRoots() const
{
	std::vector<Actor*> _roots;
	Level* _level = GetLevel();
	if (!_level) return _roots;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (!IsSelected(_actor.get()) || _actor->IsPendingDestroy()) continue;
		const Actor* _parent = _actor->GetParent();
		while (_parent && !IsSelected(_parent)) _parent = _parent->GetParent();
		if (!_parent) _roots.push_back(_actor.get());
	}
	return _roots;
}

void EditorContext::SyncSelection()
{
	if (!selected)
	{
		selection.clear();
		return;
	}
	if (!IsSelected(selected)) selection = { selected };
	Level* _level = GetLevel();
	if (!_level)
	{
		Select(nullptr);
		return;
	}
	const auto& _actors = _level->GetActorManager().GetActors();
	if (selection.size() == 1)
	{
		const auto _alive = std::find_if(_actors.begin(), _actors.end(), [this](const auto& _actor)
		{
			return _actor.get() == selected && !_actor->IsPendingDestroy();
		});
		if (_alive == _actors.end()) Select(nullptr);
		return;
	}
	std::unordered_set<const Actor*> _alive;
	_alive.reserve(_actors.size());
	for (const auto& _actor : _actors)
		if (!_actor->IsPendingDestroy()) _alive.insert(_actor.get());
	std::erase_if(selection, [&](const Actor* _actor) { return !_alive.contains(_actor); });
	if (!IsSelected(selected)) selected = selection.empty() ? nullptr : selection.back();
}

FVector2 EditorLayer::ViewportWorldPoint(sf::Vector2f _point) const
{
	const sf::View _view = context.GetCameraView(sf::Vector2f(window.getSize()));
	return FVector2(_view.getInverseTransform().transformPoint({
		2.f * _point.x / pictureBounds.size.x - 1.f, 1.f - 2.f * _point.y / pictureBounds.size.y }));
}

sf::Vector2f EditorLayer::ViewportScreenPoint(FVector2 _point) const
{
	const sf::View _view = context.GetCameraView(sf::Vector2f(window.getSize()));
	const sf::Vector2f _clip = _view.getTransform().transformPoint(_point);
	return { (_clip.x + 1.f) * 0.5f * pictureBounds.size.x, (1.f - _clip.y) * 0.5f * pictureBounds.size.y };
}

std::vector<Actor*> EditorLayer::ActorsUnder(sf::Vector2f _point, bool _locked) const
{
	std::vector<Actor*> _order;
	Level* _level = context.GetLevel();
	if (!_level || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return _order;
	const FVector2 _world = ViewportWorldPoint(_point);
	const auto& _actors = _level->GetActorManager().GetActors();
	struct Hit { Actor* actor; int order; };
	std::vector<Hit> _hits;
	for (auto _it = _actors.rbegin(); _it != _actors.rend(); ++_it)
	{
		Actor& _actor = **_it;
		if (!Visible(_actor) || _actor.IsLockedInEditor() != _locked) continue;
		if (editorSettings.showBillboards && BillboardBounds(_actor).contains(_point))
		{
			_order.push_back(&_actor);
			continue;
		}
		const auto* _physics = _actor.GetComponent<PhysicsComponent>();
		if ((!_physics || !_physics->ContainsPoint(_world)) && !Outline(_actor).Contains(_world)) continue;
		const auto* _sprite = _actor.GetComponent<SpriteComponent>();
		_hits.push_back({ &_actor, _sprite ? _sprite->GetZOrder() : 0 });
	}
	std::stable_sort(_hits.begin(), _hits.end(), [](const Hit& _a, const Hit& _b) { return _a.order > _b.order; });
	for (const Hit& _hit : _hits) _order.push_back(_hit.actor);
	return _order;
}

std::vector<Actor*> EditorLayer::ActorsInside(const SelectionBox& _box) const
{
	std::vector<Actor*> _candidates;
	Level* _level = context.GetLevel();
	if (!_level || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return _candidates;
	const sf::FloatRect _rect = Between(_box.start, _box.end);
	const sf::FloatRect _visible{ { -16.f, -16.f }, pictureBounds.size + sf::Vector2f{ 32.f, 32.f } };
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (!Visible(*_actor) || _actor->IsLockedInEditor()) continue;
		const Polygon2D _outline = Outline(*_actor);
		const FRect _bounds = _outline.points.empty() ? FRect(_actor->GetPosition(), {}) : _outline.Bounds();
		const sf::FloatRect _screen = Between(ViewportScreenPoint(_bounds.GetPosition()),
			ViewportScreenPoint(_bounds.GetPosition() + _bounds.GetSize()));
		if (!Overlaps(_visible, _screen)) continue;
		const sf::Vector2f _max = _rect.position + _rect.size;
		const sf::Vector2f _end = _screen.position + _screen.size;
		const bool _inside = _screen.position.x >= _rect.position.x && _screen.position.y >= _rect.position.y
			&& _end.x <= _max.x && _end.y <= _max.y;
		if (viewportSettings.boxSelectInside ? _inside : Overlaps(_rect, _screen)) _candidates.push_back(_actor.get());
	}
	return _candidates;
}

void EditorLayer::SelectInViewport(VekaContext* _cx, const VekaDragValue* _drag, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing || !_editor.context.cameraReady || _editor.pictureBounds.size.x < 1.f) return;
	if (_editor.panWithPrimary)
	{
		if (_editor.panButton == VEKA_BUTTON_PRIMARY
			|| BoxIsLargeEnough({}, { _drag->translation_x, _drag->translation_y })) Pan(_cx, _drag, _user);
		return;
	}
	if (_editor.panButton != 0) return;
	const sf::Vector2f _point{ _drag->x, _drag->y };
	if (_editor.gizmoDrag)
	{
		_editor.UpdateGizmoDrag(*_drag);
		return;
	}
	if (_editor.primaryGesture)
	{
		if (_editor.selectionBox)
		{
			_editor.selectionBox->end = _point;
			_editor.selectionBox->modifiers = _drag->modifiers;
			_editor.viewportChanged = true;
		}
		return;
	}
	// The zero-threshold Veka gesture begins on press. A late move cannot start a second selection.
	if (_drag->translation_x != 0.f || _drag->translation_y != 0.f) return;
	_editor.primaryGesture = true;
	if (_editor.BeginGizmoDrag(*_drag)) return;
	auto& _context = _editor.context;
	const auto _order = _editor.ActorsUnder(_point, false);
	if (_order.empty())
	{
		if ((_drag->modifiers & (addModifiers | VEKA_MODIFIER_OPTION)) == 0)
		{
			_context.Select(nullptr);
			_context.selectedWidget = nullptr;
		}
		_editor.selectionBox = SelectionBox{ _point, _point, _drag->modifiers };
	}
	else if (_drag->modifiers & addModifiers) _context.ToggleSelected(_order.front());
	else
	{
		const auto _active = std::find(_order.begin(), _order.end(), _context.selected);
		const auto _next = _active == _order.end() ? _order.end() : std::next(_active);
		_context.Select(_next == _order.end() ? _order.front() : *_next);
	}
	_editor.viewportChanged = true;
}

void EditorLayer::EndViewportSelection(VekaContext* _cx, const VekaDragValue* _drag, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	EndPan(_cx, _drag, _user);
	_editor.primaryGesture = false;
	if (_editor.gizmoDrag)
	{
		_editor.UpdateGizmoDrag(*_drag);
		_editor.FinishGizmoDrag(false);
		return;
	}
	if (!_editor.selectionBox) return;
	SelectionBox _box = *_editor.selectionBox;
	_editor.selectionBox.reset();
	_editor.viewportChanged = true;
	_box.end = { _drag->x, _drag->y };
	if (_editor.context.playing || !BoxIsLargeEnough(_box.start, _box.end)) return;
	const bool _remove = (_drag->modifiers & VEKA_MODIFIER_OPTION) != 0;
	auto& _context = _editor.context;
	if ((_drag->modifiers & (addModifiers | VEKA_MODIFIER_OPTION)) == 0) _context.Select(nullptr);
	for (Actor* _actor : _editor.ActorsInside(_box))
	{
		if (_remove && _context.IsSelected(_actor)) _context.ToggleSelected(_actor);
		if (!_remove && !_context.IsSelected(_actor)) _context.AddToSelection(_actor);
	}
}

void EditorLayer::CancelViewportSelection()
{
	if (!selectionBox) return;
	selectionBox.reset();
	viewportChanged = true;
}

bool EditorLayer::ViewportSelectionKey(VekaContext*, const char* _key, std::uint32_t, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if ((!_editor.selectionBox && !_editor.gizmoDrag) || std::string_view(_key) != "escape") return false;
	_editor.FinishGizmoDrag(true);
	_editor.CancelViewportSelection();
	return true;
}

void EditorLayer::OpenViewportContext(VekaContext*, float _x, float _y, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.CancelViewportSelection();
	_editor.contextActor.reset();
	const auto _order = _editor.ActorsUnder({ _x, _y }, false);
	if (!_order.empty())
	{
		Actor* _actor = _order.front();
		_editor.contextActor = _actor->GetId();
		if (!_editor.context.IsSelected(_actor)) _editor.context.Select(_actor);
	}
	_editor.viewportChanged = true;
}

void EditorLayer::FocusViewport(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.FrameActors(_editor.context.selected != nullptr);
}

void EditorLayer::FrameScene(VekaContext*, void* _user)
{
	static_cast<EditorLayer*>(_user)->FrameActors(false);
}

std::optional<sf::FloatRect> EditorLayer::ActorBounds(const std::vector<Actor*>& _actors) const
{
	Level* _level = context.GetLevel();
	if (!_level) return std::nullopt;
	std::optional<sf::FloatRect> _bounds;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (_actor->IsHiddenInEditor() || _actor->IsPendingDestroy()) continue;
		if (!_actors.empty())
		{
			const Actor* _parent = _actor.get();
			while (_parent && std::find(_actors.begin(), _actors.end(), _parent) == _actors.end()) _parent = _parent->GetParent();
			if (!_parent) continue;
		}
		const sf::FloatRect _rect = BoundsOfActor(*_actor);
		if (!_bounds)
		{
			_bounds = _rect;
			continue;
		}
		const sf::Vector2f _end = _bounds->position + _bounds->size;
		const sf::Vector2f _actorEnd = _rect.position + _rect.size;
		_bounds = Between({ std::min(_bounds->position.x, _rect.position.x), std::min(_bounds->position.y, _rect.position.y) },
			{ std::max(_end.x, _actorEnd.x), std::max(_end.y, _actorEnd.y) });
	}
	return _bounds;
}

sf::FloatRect EditorLayer::BoundsOfActor(Actor& _actor) const
{
	const Polygon2D _outline = Outline(_actor);
	return _outline.points.empty() ? sf::FloatRect(_actor.GetPosition(), {}) : static_cast<sf::FloatRect>(_outline.Bounds());
}

void EditorLayer::FrameActors(bool _selectedOnly)
{
	if (context.playing) return;
	const auto _bounds = ActorBounds(_selectedOnly ? context.SelectedRoots() : std::vector<Actor*>{});
	if (!_bounds) return;
	float _zoom = context.cameraZoom;
	if (_bounds->size.x > 1.f || _bounds->size.y > 1.f)
	{
		const sf::Vector2f _size(window.getSize());
		const float _fill = 1.f - std::clamp(viewportSettings.focusMargin, 0.f, 0.9f);
		_zoom = std::min(_fill * std::min(_size.x / std::max(_bounds->size.x, 1.f), _size.y / std::max(_bounds->size.y, 1.f)), 8.f);
	}
	AimCamera(_bounds->getCenter(), _zoom);
}

void EditorLayer::UpdateViewportSelection()
{
	const std::size_t _previousCount = context.selection.size();
	context.SyncSelection();
	if (_previousCount != context.selection.size()) viewportChanged = true;

	Actor* _hovered = nullptr;
	if (!context.playing && viewportPointer && !selectionBox && !gizmoDrag && panButton == 0 && !spaceHeld)
	{
		const auto _under = ActorsUnder(*viewportPointer, false);
		if (!_under.empty()) _hovered = _under.front();
		else
		{
			const auto _locked = ActorsUnder(*viewportPointer, true);
			if (!_locked.empty()) _hovered = _locked.front();
		}
	}
	if (_hovered != hoveredActor)
	{
		hoveredActor = _hovered;
		hoveredSince = now;
		viewportChanged = true;
	}
	if (_hovered && !context.IsSelected(_hovered) && !_hovered->IsLockedInEditor() && viewportSettings.showHoverOutline)
	{
		Level* _level = context.GetLevel();
		const double _elapsed = now - hoveredSince;
		if ((viewportSettings.animations && _elapsed <= 0.12)
			|| (_elapsed >= viewportSettings.hoverNameDelay && _elapsed - _level->GetTimerManager().GetElapsedTime() < viewportSettings.hoverNameDelay))
			viewportChanged = true;
	}
}

void EditorLayer::DrawViewportSelection(VekaCanvasCtx* _canvas) const
{
	if (pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return;
	const auto _outline = [&](Actor& _actor, VekaColor _color, float _thickness, bool _active = false)
	{
		const Polygon2D _polygon = Outline(_actor);
		Path _path(nullptr, veka_path_free);
		if (_polygon.points.size() > 1)
		{
			_path.reset(veka_path_new());
			const sf::Vector2f _start = ViewportScreenPoint(_polygon.points.front());
			veka_path_move_to(_path.get(), _start.x, _start.y);
			for (std::size_t _i = 1; _i < _polygon.points.size(); ++_i)
			{
				const sf::Vector2f _point = ViewportScreenPoint(_polygon.points[_i]);
				veka_path_line_to(_path.get(), _point.x, _point.y);
			}
			veka_path_close(_path.get());
		}
		else
		{
			const sf::Vector2f _center = ViewportScreenPoint(_actor.GetPosition());
			_path.reset(veka_path_rect(_center.x - 6.f, _center.y - 6.f, 12.f, 12.f));
		}
		if (_active) Stroke(_canvas, _path.get(), { 0.f, 0.f, 0.f, 0.43f }, 4.5f);
		Stroke(_canvas, _path.get(), _color, _thickness);
	};
	if (hoveredActor && viewportPointer && !context.IsSelected(hoveredActor))
	{
		const float _elapsed = static_cast<float>(now - hoveredSince);
		if (hoveredActor->IsLockedInEditor())
			Label(_canvas, *viewportPointer + sf::Vector2f{ 14.f, 18.f }, hoveredActor->GetName() + " (locked in the Hierarchy)");
		else if (viewportSettings.showHoverOutline)
		{
			const float _fade = viewportSettings.animations ? std::clamp(_elapsed / 0.1f, 0.f, 1.f) : 1.f;
			_outline(*hoveredActor, { hoverColor.r, hoverColor.g, hoverColor.b, _fade }, 1.5f);
			if (_elapsed >= viewportSettings.hoverNameDelay)
				Label(_canvas, *viewportPointer + sf::Vector2f{ 14.f, 18.f }, hoveredActor->GetName() + " (" + ClassNameOf(*hoveredActor) + ")");
		}
	}
	if (viewportSettings.showSelectionOutline)
		for (Actor* _actor : context.selection)
		{
			if (_actor->IsHiddenInEditor()) continue;
			const bool _active = _actor == context.selected;
			VekaColor _color = selectionColor;
			_color.a = _active ? 1.f : 0.7f;
			_outline(*_actor, _color, _active ? 2.5f : 1.5f, _active);
		}
	if (!selectionBox || !BoxIsLargeEnough(selectionBox->start, selectionBox->end)) return;
	const sf::FloatRect _box = Between(selectionBox->start, selectionBox->end);
	const Path _path(veka_path_rect(_box.position.x, _box.position.y, _box.size.x, _box.size.y), veka_path_free);
	const bool _remove = (selectionBox->modifiers & VEKA_MODIFIER_OPTION) != 0;
	const bool _add = (selectionBox->modifiers & addModifiers) != 0;
	const VekaColor _color = _remove ? removeColor : selectionColor;
	veka_canvas_fill(_canvas, _path.get(), { _color.r, _color.g, _color.b, 0.18f }, VEKA_FILL_RULE_NON_ZERO);
	Stroke(_canvas, _path.get(), _color, viewportSettings.boxSelectInside ? 1.5f : 1.f);
	for (Actor* _actor : ActorsInside(*selectionBox)) _outline(*_actor, _color, 1.f);
	const char* _hint = _remove ? "Remove" : _add ? "Add" : viewportSettings.boxSelectInside ? "Fully inside" : "Touching";
	Label(_canvas, _box.position + _box.size + sf::Vector2f{ 8.f, 4.f }, std::string(_hint) + "   Escape: cancel");
}

std::size_t EditorLayer::DrawWorldOverlays(VekaCanvasCtx* _canvas, float _pointsPerUnit) const
{
	Level* _level = context.GetLevel();
	if (!_level || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return 0;
	const auto& _show = viewportSettings;
	const bool _actorOverlay = _show.showActorNames || _show.showPivots || _show.showBounds || _show.showStats;
	if (!_actorOverlay && !_show.showCameras && !_show.showAudioZones) return 0;

	const sf::FloatRect _visible{ { -16.f, -16.f }, pictureBounds.size + sf::Vector2f{ 32.f, 32.f } };
	constexpr VekaColor _faint{ 1.f, 1.f, 1.f, 0.62f };
	constexpr VekaColor _cameraColor{ 0.28f, 0.91f, 0.57f, 0.68f };
	constexpr VekaColor _soundColor{ 0.96f, 0.78f, 0.26f, 0.65f };
	float _lineHeight = 0.f;
	if (_show.showActorNames) veka_canvas_measure_text(_canvas, "Mg", nullptr, &_lineHeight);
	std::size_t _count = 0;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (!Visible(*_actor)) continue;
		const auto* _camera = _show.showCameras ? _actor->GetComponent<CameraComponent>() : nullptr;
		const auto* _sound = _show.showAudioZones ? _actor->GetComponent<SpatialSoundComponent>() : nullptr;
		if (!_actorOverlay && !_camera && !_sound) continue;
		const sf::FloatRect _world = BoundsOfActor(*_actor);
		const sf::FloatRect _screen = Between(ViewportScreenPoint(_world.position), ViewportScreenPoint(_world.position + _world.size));
		if (!Overlaps(_visible, _screen)) continue;
		++_count;
		const sf::Vector2f _pivot = ViewportScreenPoint(_actor->GetPosition());
		if (_show.showBounds && _screen.size.x > 0.f && _screen.size.y > 0.f) StrokeRect(_canvas, _screen, _faint);
		if (_show.showPivots)
		{
			const sf::Vector2f _x{ 5.f, 0.f }, _y{ 0.f, 5.f };
			StrokeLine(_canvas, _pivot - _x, _pivot + _x, _faint);
			StrokeLine(_canvas, _pivot - _y, _pivot + _y, _faint);
		}
		if (_show.showActorNames)
			veka_canvas_text_styled(_canvas, _actor->GetName().c_str(), _screen.position.x, _screen.position.y - _lineHeight - 2.f, 0.f, _faint);
		if (const sf::View* _view = _camera ? _camera->GetView() : nullptr)
		{
			const sf::Vector2f _half = _view->getSize() * 0.5f;
			StrokeRect(_canvas, Between(ViewportScreenPoint(_view->getCenter() - _half), ViewportScreenPoint(_view->getCenter() + _half)), _cameraColor, 1.5f);
		}
		if (_sound)
		{
			const auto _ring = [&](float _distance, VekaColor _color, float _width)
			{
				const float _radius = _distance * _pointsPerUnit;
				if (!std::isfinite(_radius) || _radius < 1.f || _radius > pictureBounds.size.length() + (_pivot - pictureBounds.size * 0.5f).length()) return;
				const Path _circle(veka_path_circle(_pivot.x, _pivot.y, _radius), veka_path_free);
				Stroke(_canvas, _circle.get(), _color, _width);
			};
			const float _distance = std::max(_sound->GetSound().GetMinDistance(), 1.f);
			_ring(_distance, _soundColor, 1.5f);
			if (const float _attenuation = _sound->GetAttenuation(); _attenuation > 0.f)
				_ring(_distance + _distance / _attenuation, { _soundColor.r, _soundColor.g, _soundColor.b, _soundColor.a * 0.5f }, 1.f);
		}
	}
	return _count;
}

void EditorLayer::DrawSelectionDistances(VekaCanvasCtx* _canvas) const
{
	if (!altHeld || !viewportSettings.showDistances || !viewportPointer || !context.selected || context.selectedWidget
		|| gizmoDrag || selectionBox || panButton || throwingCamera || spaceHeld || textInputActive) return;
	const auto _roots = context.SelectedRoots();
	if (_roots.empty()) return;
	const auto _bounds = ActorBounds(_roots);
	if (!_bounds) return;
	constexpr VekaColor _guide{ 0.19f, 0.67f, 0.96f, 1.f }, _outline{ 0.19f, 0.67f, 0.96f, 0.6f };
	const auto _measure = [&](sf::Vector2f _from, sf::Vector2f _to)
	{
		const float _length = (_to - _from).length();
		if (_length < 0.5f) return;
		const sf::Vector2f _a = ViewportScreenPoint(_from), _b = ViewportScreenPoint(_to);
		StrokeLine(_canvas, _a, _b, _guide);
		for (const sf::Vector2f _end : { _a, _b })
		{
			const Path _point(veka_path_circle(_end.x, _end.y, 2.5f), veka_path_free);
			veka_canvas_fill(_canvas, _point.get(), _guide, VEKA_FILL_RULE_NON_ZERO);
		}
		const std::string _text = std::format("{:.0f}", _length);
		float _width = 0.f, _height = 0.f;
		veka_canvas_measure_text(_canvas, _text.c_str(), &_width, &_height);
		Label(_canvas, (_a + _b - sf::Vector2f{ _width, _height }) * 0.5f, _text);
	};
	const sf::Vector2f _low = _bounds->position, _high = _low + _bounds->size;
	const sf::Vector2f _center = _bounds->getCenter();
	StrokeRect(_canvas, Between(ViewportScreenPoint(_low), ViewportScreenPoint(_high)), _outline);
	const std::string _size = std::format("{:.0f} x {:.0f}", _bounds->size.x, _bounds->size.y);
	float _width = 0.f;
	veka_canvas_measure_text(_canvas, _size.c_str(), &_width, nullptr);
	Label(_canvas, ViewportScreenPoint({ _center.x, _high.y }) + sf::Vector2f{ -_width * 0.5f, 6.f }, _size);

	const sf::Vector2f _pivot = context.selected->GetPosition();
	if (!hoveredActor || context.IsSelected(hoveredActor))
	{
		_measure({ 0.f, _pivot.y }, _pivot);
		_measure({ _pivot.x, 0.f }, _pivot);
		return;
	}

	const sf::FloatRect _other = BoundsOfActor(*hoveredActor);
	const sf::Vector2f _bLow = _other.position, _bHigh = _bLow + _other.size;
	StrokeRect(_canvas, Between(ViewportScreenPoint(_bLow), ViewportScreenPoint(_bHigh)), _outline);
	if (_low.x >= _bLow.x && _high.x <= _bHigh.x && _low.y >= _bLow.y && _high.y <= _bHigh.y)
	{
		_measure({ _bLow.x, _center.y }, { _low.x, _center.y });
		_measure({ _high.x, _center.y }, { _bHigh.x, _center.y });
		_measure({ _center.x, _bLow.y }, { _center.x, _low.y });
		_measure({ _center.x, _high.y }, { _center.x, _bHigh.y });
	}
	else
	{
		const float _x = _high.x > _bLow.x && _low.x < _bHigh.x ? (std::max(_low.x, _bLow.x) + std::min(_high.x, _bHigh.x)) * 0.5f : _center.x;
		const float _y = _high.y > _bLow.y && _low.y < _bHigh.y ? (std::max(_low.y, _bLow.y) + std::min(_high.y, _bHigh.y)) * 0.5f : _center.y;
		if (_bLow.x >= _high.x) _measure({ _high.x, _y }, { _bLow.x, _y });
		if (_bHigh.x <= _low.x) _measure({ _bHigh.x, _y }, { _low.x, _y });
		if (_bLow.y >= _high.y) _measure({ _x, _high.y }, { _x, _bLow.y });
		if (_bHigh.y <= _low.y) _measure({ _x, _bHigh.y }, { _x, _low.y });
	}
	const sf::Vector2f _otherPivot = hoveredActor->GetPosition();
	StrokeLine(_canvas, ViewportScreenPoint(_pivot), ViewportScreenPoint(_otherPivot), { _guide.r, _guide.g, _guide.b, 0.35f });
	Label(_canvas, *viewportPointer + sf::Vector2f{ 14.f, 36.f }, std::format("Pivots  dX {:.0f}  dY {:.0f}", _otherPivot.x - _pivot.x, _otherPivot.y - _pivot.y));
}
