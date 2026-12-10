#include "EditorLayer.h"
#include "Actors/Actor.h"
#include "Components/SpriteComponent.h"
#include "Managers/LevelManager.h"

#include <cfloat>
#include <format>

using namespace Krampus;

namespace
{
	struct Item { Actor* actor; FVector2 low; FVector2 high; bool shaped; };

	// The four lines of a box on one axis that snap: low edge, center, high edge, and the pivot (index 3).
	struct Lines { float at[4]; };

	Lines LinesOf(const float& _low, const float& _high, const float& _pivot)
	{
		return { { _low, (_low + _high) * 0.5f, _high, _pivot } };
	}

	bool Dragged(const Actor* _actor, const std::vector<std::pair<Actor*, Transform>>& _dragged)
	{
		for (; _actor; _actor = _actor->GetParent())	// the children of a dragged actor move with it
			for (const auto& [_moving, _start] : _dragged)
				if (_moving == _actor) return true;
		return false;
	}
}

// Object snapping and smart guides for a gizmo move, on the axes being moved. The dragged selection's edges, center and pivot meet
// those of the visible actors, the world origin and the resolution frame. The closest wins, the first one found on a tie.
// Hysteresis: a target is kept while it stays within 1.5 x the snap distance, so it does not flicker between two near candidates.
// Equal gaps (Figma): with no edge lock on an axis, the selection sticks where its gap to its neighbor equals the next gap.
// Only actors overlapping the current view can act as snapping targets.
FVector2 EditorLayer::SnapGizmoMove(GizmoDrag& _drag, const FVector2& _move, bool _axisX, bool _axisY) const
{
	_drag.guides.clear();
	const bool _stick = viewportSettings.objectSnap, _show = viewportSettings.smartGuides;
	if ((!_stick && !_show) || _drag.actors.empty()) { _drag.lockX = _drag.lockY = SnapLock(); return _move; }

	const float _perUnit = std::max(context.cameraZoom * pictureBounds.size.x / static_cast<float>(std::max(window.getSize().x, 1u)), 0.0001f);
	const float _threshold = viewportSettings.snapDistance / _perUnit;
	const FVector2 _start(_drag.bounds.position), _end(_drag.bounds.position + _drag.bounds.size);
	const FVector2 _low = _start + _move, _high = _end + _move, _pivot = _drag.geometry.pivot + _move;
	std::vector<Item> _items;
	if (Level* _level = context.GetLevel())
	{
		const FVector2 _visibleLow = ViewportWorldPoint({});
		const FVector2 _visibleHigh = ViewportWorldPoint(pictureBounds.size);
		const float _margin = 16.f / _perUnit;
		for (const auto& _actor : _level->GetActorManager().GetActors())
		{
			if (!_actor->IsActive() || _actor->IsHiddenInEditor() || _actor->IsPendingDestroy() || Dragged(_actor.get(), _drag.actors)) continue;
			const sf::FloatRect _bounds = BoundsOfActor(*_actor);
			const FVector2 _a(_bounds.position), _b(_bounds.position + _bounds.size);
			if (_b.x < _visibleLow.x - _margin || _a.x > _visibleHigh.x + _margin
				|| _b.y < _visibleLow.y - _margin || _a.y > _visibleHigh.y + _margin) continue;
			_items.push_back({ _actor.get(), _a, _b, _actor->GetComponent<SpriteComponent>() != nullptr });
		}
	}
	const Lines _movingX = LinesOf(_low.x, _high.x, _pivot.x), _movingY = LinesOf(_low.y, _high.y, _pivot.y);

	struct Best { float distance = FLT_MAX; float value = 0.f; int edge = 0; float spanLow = 0.f, spanHigh = 0.f; };
	Best _bestX, _bestY;
	const auto _consider = [&](Best& _best, const Lines& _moving, const Lines& _target, const float& _spanLow, const float& _spanHigh)
	{
		for (int _m = 0; _m < 4; ++_m)
			for (int _t = 0; _t < 4; ++_t)
			{
				if ((_m == 3) != (_t == 3)) continue;	// pivots meet pivots, edges and centers meet edges and centers
				const float _distance = std::fabs(_target.at[_t] - _moving.at[_m]);
				if (_distance < _best.distance) _best = { _distance, _target.at[_t], _m, _spanLow, _spanHigh };
			}
	};

	// The viewport uses the same camera bounds for snapping and for the visible frame.
	_consider(_bestX, _movingX, LinesOf(0.f, 0.f, 0.f), -1e9f, 1e9f);
	_consider(_bestY, _movingY, LinesOf(0.f, 0.f, 0.f), -1e9f, 1e9f);
	if (const auto _frame = GetResolutionFrame())
	{
		const sf::Vector2f _a = _frame->world.position;
		const sf::Vector2f _b = _a + _frame->world.size;
		const sf::Vector2f _center = _frame->world.getCenter();
		_consider(_bestX, _movingX, LinesOf(_a.x, _b.x, _center.x), _a.y, _b.y);
		_consider(_bestY, _movingY, LinesOf(_a.y, _b.y, _center.y), _a.x, _b.x);
	}
	// Neighbors for the equal gaps: the nearest boxes left / right (overlapping in Y) and above / below (overlapping in X).
	const Item* _left = nullptr; const Item* _right = nullptr; const Item* _up = nullptr; const Item* _down = nullptr;
	for (const Item& _item : _items)
	{
		const FVector2 _p = _item.actor->GetPosition();
		_consider(_bestX, _movingX, LinesOf(_item.low.x, _item.high.x, _p.x), _item.low.y, _item.high.y);
		_consider(_bestY, _movingY, LinesOf(_item.low.y, _item.high.y, _p.y), _item.low.x, _item.high.x);
		if (!_item.shaped) continue;
		if (_item.high.y > _low.y && _item.low.y < _high.y)
		{
			if (_item.high.x <= _low.x + _threshold && (!_left || _item.high.x > _left->high.x)) _left = &_item;
			if (_item.low.x >= _high.x - _threshold && (!_right || _item.low.x < _right->low.x)) _right = &_item;
		}
		if (_item.high.x > _low.x && _item.low.x < _high.x)
		{
			if (_item.high.y <= _low.y + _threshold && (!_up || _item.high.y > _up->high.y)) _up = &_item;
			if (_item.low.y >= _high.y - _threshold && (!_down || _item.low.y < _down->low.y)) _down = &_item;
		}
	}

	const auto _decide = [&](SnapLock& _lock, const Best& _best, const Lines& _moving)
	{
		if (_lock.active && std::fabs(_moving.at[_lock.edge] - _lock.value) < _threshold * 1.5f) return;	// kept: hysteresis
		_lock = SnapLock();
		if (_best.distance < _threshold) _lock = { true, _best.value, _best.edge, _best.spanLow, _best.spanHigh };
	};
	if (_axisX) _decide(_drag.lockX, _bestX, _movingX); else _drag.lockX = SnapLock();
	if (_axisY) _decide(_drag.lockY, _bestY, _movingY); else _drag.lockY = SnapLock();

	// Shown (guides) when aligned within half a screen pixel even when not sticking.
	FVector2 _result = _move;
	const float _half = 0.5f / _perUnit;
	const bool _alignedX = _drag.lockX.active && (_stick || std::fabs(_movingX.at[_drag.lockX.edge] - _drag.lockX.value) < _half);
	const bool _alignedY = _drag.lockY.active && (_stick || std::fabs(_movingY.at[_drag.lockY.edge] - _drag.lockY.value) < _half);
	if (_stick && _drag.lockX.active) _result.x += _drag.lockX.value - _movingX.at[_drag.lockX.edge];
	if (_stick && _drag.lockY.active) _result.y += _drag.lockY.value - _movingY.at[_drag.lockY.edge];

	// Equal gaps, on an axis with no edge lock.
	struct Gap { bool found = false; float shift = 0.f; float a1, a2, b1, b2, across; };
	const auto _equalGap = [&](const Item* _near, const bool& _before, const bool& _horizontal) -> Gap
	{
		Gap _gap;
		if (!_near) return _gap;
		// The neighbor of the neighbor, on the same side.
		const Item* _far = nullptr;
		for (const Item& _item : _items)
		{
			if (&_item == _near || !_item.shaped) continue;
			const bool _overlap = _horizontal ? (_item.high.y > _near->low.y && _item.low.y < _near->high.y) : (_item.high.x > _near->low.x && _item.low.x < _near->high.x);
			if (!_overlap) continue;
			const float _itemEnd = _horizontal ? (_before ? _item.high.x : _item.low.x) : (_before ? _item.high.y : _item.low.y);
			const float _nearStart = _horizontal ? (_before ? _near->low.x : _near->high.x) : (_before ? _near->low.y : _near->high.y);
			if (_before ? _itemEnd > _nearStart : _itemEnd < _nearStart) continue;
			const float _farEnd = !_far ? 0.f : _horizontal ? (_before ? _far->high.x : _far->low.x) : (_before ? _far->high.y : _far->low.y);
			if (!_far || (_before ? _itemEnd > _farEnd : _itemEnd < _farEnd)) _far = &_item;
		}
		if (!_far) return _gap;
		const float _farEnd = _horizontal ? (_before ? _far->high.x : _far->low.x) : (_before ? _far->high.y : _far->low.y);
		const float _nearStart = _horizontal ? (_before ? _near->low.x : _near->high.x) : (_before ? _near->low.y : _near->high.y);
		const float _nearEnd = _horizontal ? (_before ? _near->high.x : _near->low.x) : (_before ? _near->high.y : _near->low.y);
		const float _wanted = std::fabs(_nearStart - _farEnd);
		const float _movingStart = _horizontal ? (_before ? _low.x : _high.x) : (_before ? _low.y : _high.y);
		const float _now = std::fabs(_movingStart - _nearEnd);
		if (std::fabs(_now - _wanted) >= _threshold) return _gap;
		_gap.found = true;
		_gap.shift = (_before ? 1.f : -1.f) * (_wanted - _now);
		_gap.a1 = _farEnd; _gap.a2 = _nearStart; _gap.b1 = _nearEnd; _gap.b2 = _nearEnd + (_before ? _wanted : -_wanted);
		_gap.across = _horizontal ? (_low.y + _high.y) * 0.5f : (_low.x + _high.x) * 0.5f;
		return _gap;
	};
	const auto _addGap = [&](const Gap& _gap, const bool& _horizontal)
	{
		for (int _i = 0; _i < 2; ++_i)
		{
			const float _from = _i == 0 ? _gap.a1 : _gap.b1, _to = _i == 0 ? _gap.a2 : _gap.b2;
			SnapGuide _guide;
			_guide.gap = true;
			_guide.start = _horizontal ? FVector2(_from, _gap.across) : FVector2(_gap.across, _from);
			_guide.end = _horizontal ? FVector2(_to, _gap.across) : FVector2(_gap.across, _to);
			_guide.label = std::format("{:.0f}", std::fabs(_to - _from));
			_drag.guides.push_back(_guide);
		}
	};
	if (_axisX && !_drag.lockX.active)
	{
		Gap _gap = _equalGap(_left, true, true);
		if (!_gap.found) _gap = _equalGap(_right, false, true);
		if (_gap.found) { if (_stick) _result.x += _gap.shift; if (_show) _addGap(_gap, true); }
	}
	if (_axisY && !_drag.lockY.active)
	{
		Gap _gap = _equalGap(_up, true, false);
		if (!_gap.found) _gap = _equalGap(_down, false, false);
		if (_gap.found) { if (_stick) _result.y += _gap.shift; if (_show) _addGap(_gap, false); }
	}

	// Alignment guides: a line through the shared coordinate, over both boxes, with the gap between them.
	if (_show)
	{
		const FVector2 _newLow = _start + _result, _newHigh = _end + _result;
		const auto _line = [&](const SnapLock& _lock, const bool& _vertical)
		{
			const float _spanLow = std::max(-1e7f, std::min(_lock.spanLow, _vertical ? _newLow.y : _newLow.x));
			const float _spanHigh = std::min(1e7f, std::max(_lock.spanHigh, _vertical ? _newHigh.y : _newHigh.x));
			SnapGuide _guide;
			_guide.start = _vertical ? FVector2(_lock.value, _spanLow) : FVector2(_spanLow, _lock.value);
			_guide.end = _vertical ? FVector2(_lock.value, _spanHigh) : FVector2(_spanHigh, _lock.value);
			const float _gap = _vertical
				? std::max(_lock.spanLow - _newHigh.y, _newLow.y - _lock.spanHigh)
				: std::max(_lock.spanLow - _newHigh.x, _newLow.x - _lock.spanHigh);
			if (_gap > 0.5f && _gap < 1e6f) _guide.label = std::format("{:.0f}", _gap);
			_drag.guides.push_back(_guide);
		};
		if (_alignedX) _line(_drag.lockX, true);
		if (_alignedY) _line(_drag.lockY, false);
	}
	return _result;
}
