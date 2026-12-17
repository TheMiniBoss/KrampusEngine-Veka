#include "EditorLayer.h"
#include "ContentDrag.h"

#include "Actors/Actor.h"
#include "GameFramework/Level.h"
#include "Managers/LevelManager.h"
#include "Reflection/Reflection.h"
#include "UI/Widgets/Widget.h"

#include <algorithm>
#include <cctype>
#include <cstring>

using namespace Krampus;

namespace
{
	constexpr const char* actorDrag = "krampus.actor";
	constexpr const char* widgetDrag = "krampus.widget";
	constexpr const char* assetDrag = VekaUI::ContentDragKind;

	struct HierarchyPayload
	{
		std::uint64_t object;
		std::int64_t serial;
	};

	bool MatchesName(const std::string& _name, const std::string& _filter)
	{
		return std::search(_name.begin(), _name.end(), _filter.begin(), _filter.end(), [](unsigned char _a, unsigned char _b)
		{
			return std::tolower(_a) == std::tolower(_b);
		}) != _name.end() || _filter.empty();
	}

	template<typename Object>
	bool CanReparent(Object* _item, Object* _parent)
	{
		if (!_item || _item->GetParent() == _parent) return false;
		for (const Object* _ancestor = _parent; _ancestor; _ancestor = _ancestor->GetParent())
			if (_ancestor == _item) return false;
		return true;
	}

	template<typename Object>
	void Reparent(Object* _item, Object* _parent)
	{
		if (auto* _old = _item->GetParent()) _old->RemoveChild(_item);
		if (_parent) _parent->AddChild(_item);
	}

	VekaElement* HierarchyIcon(const char* _symbol, VekaColor _ink, float _size = 15.f)
	{
		return veka_frame(veka_foreground(veka_image_system(_symbol), _ink), _size, _size);
	}
}

void EditorLayer::UpdateHierarchy()
{
	const bool _tapped = std::exchange(hierarchyRowTapped, false);
	const auto _uiIndex = veka_state_get_int(nullptr, hierarchySelection);
	const int _serial = engine.GetLevelManager()->GetLevelSerial();
	if (!_tapped && _uiIndex != lastHierarchySelection && hierarchyTree && _uiIndex >= 0
		&& static_cast<std::size_t>(_uiIndex) < hierarchyTree->rows.size())
	{
		hierarchyKeyboardFocus = true;
		SelectHierarchyRow(hierarchyTree->rows[_uiIndex], hierarchyModifiers);
	}
	if (renamingHierarchyRow && !HierarchyRowAlive(*renamingHierarchyRow)) CancelHierarchyRename(nullptr, this);

	const char* _search = veka_state_get_string(nullptr, hierarchyFilter);
	const std::string _filter = _search ? _search : "";
	std::vector<HierarchyRow> _rows;
	if (Level* _level = context.GetLevel())
	{
		if (hierarchyClasses.empty())
		{
			for (auto* _class : ClassRegistry::GetActorClasses())
				if (_class->factory) hierarchyClasses.push_back({ this, _class, false });
			for (auto* _class : ClassRegistry::GetWidgetClasses())
				if (_class->widgetFactory) hierarchyClasses.push_back({ this, _class, true });
		}
		const auto& _actors = _level->GetActorManager().GetActors();
		const auto& _widgets = _level->GetHUD().GetWidgets();
		_rows.reserve(_actors.size() + _widgets.size() + 1);
		const auto _inspect = [&](auto* _object, int _parent)
		{
			HierarchyRow _row{ this, _serial, _parent };
			_row.name = _object->GetName();
			_row.className = _object->ClassName();
			_row.attached = _object->GetParent() != nullptr;
			if constexpr (std::is_same_v<std::remove_pointer_t<decltype(_object)>, Actor>)
			{
				_row.actor = _object;
				_row.actorId = _object->GetId();
				_row.hidden = _object->IsHiddenInEditor();
				_row.locked = _object->editorLocked;
			}
			else _row.widget = _object;
			return _row;
		};
		const auto _append = [&](auto&& _self, auto* _object, int _parent) -> void
		{
			if (_object->IsPendingDestroy()) return;
			const int _index = static_cast<int>(_rows.size());
			_rows.push_back(_inspect(_object, _parent));
			for (auto* _child : _object->GetChildren()) _self(_self, _child, _index);
		};
		for (const auto& _actor : _actors)
		{
			if (_filter.empty())
			{
				if (!_actor->GetParent()) _append(_append, _actor.get(), -1);
			}
			else if (!_actor->IsPendingDestroy() && MatchesName(_actor->GetName(), _filter))
				_rows.push_back(_inspect(_actor.get(), -1));
		}
		const int _hudIndex = static_cast<int>(_rows.size());
		_rows.push_back({ this, _serial });
		for (const auto& _widget : _widgets)
			if (!_widget->GetParent()) _append(_append, _widget.get(), _hudIndex);
	}

	const bool _filterChanged = std::exchange(lastHierarchyFilter, _filter) != _filter;
	const bool _rebuilt = !hierarchyTree || hierarchyTree->rows != _rows || _filterChanged;
	if (_rebuilt)
	{
		previousHierarchyTree = std::move(hierarchyTree);
		hierarchyTree = std::make_unique<HierarchyTree>();
		hierarchyTree->rows = std::move(_rows);
		hierarchyTree->expanded = std::make_unique<bool[]>(hierarchyTree->rows.size());
		std::unordered_map<const void*, bool> _expansion;
		const auto _key = [](const HierarchyRow& _row) -> const void* { return _row.actor ? static_cast<const void*>(_row.actor) : _row.widget; };
		if (previousHierarchyTree && !previousHierarchyTree->rows.empty() && previousHierarchyTree->rows.front().serial == _serial)
			for (std::size_t _i = 0; _i < previousHierarchyTree->rows.size(); ++_i)
				_expansion.emplace(_key(previousHierarchyTree->rows[_i]), previousHierarchyTree->expanded[_i]);
		for (const auto& _row : hierarchyTree->rows)
		{
			const auto _previous = _expansion.find(_key(_row));
			hierarchyTree->expanded[hierarchyTree->parents.size()] = _previous == _expansion.end() || _previous->second;
			hierarchyTree->parents.push_back(_row.parent);
		}
		viewportChanged = true;
	}

	std::int64_t _selected = -1;
	for (std::size_t _i = 0; _i < hierarchyTree->rows.size(); ++_i)
	{
		const HierarchyRow& _row = hierarchyTree->rows[_i];
		if ((_row.actor && _row.actor == context.selected) || (_row.widget && _row.widget == context.selectedWidget))
		{
			_selected = static_cast<std::int64_t>(_i);
			break;
		}
	}
	if (_selected != _uiIndex) veka_state_set_int(nullptr, hierarchySelection, _selected);
	if (_selected >= 0 && !_tapped && (_selected != lastHierarchySelection || _rebuilt))
		veka_state_set_int(nullptr, hierarchyReveal, _selected);
	lastHierarchySelection = _selected;
}

bool EditorLayer::HierarchyRowAlive(const HierarchyRow& _row) const
{
	if (!context.GetLevel() || _row.serial != engine.GetLevelManager()->GetLevelSerial()) return false;
	if (_row.actor)
		return std::any_of(context.GetLevel()->GetActorManager().GetActors().begin(), context.GetLevel()->GetActorManager().GetActors().end(),
			[&](const auto& _actor) { return _actor.get() == _row.actor && (!_row.actorId || _actor->GetId() == _row.actorId) && !_actor->IsPendingDestroy(); });
	if (_row.widget)
		return std::any_of(context.GetLevel()->GetHUD().GetWidgets().begin(), context.GetLevel()->GetHUD().GetWidgets().end(),
			[&](const auto& _widget) { return _widget.get() == _row.widget && !_widget->IsPendingDestroy(); });
	return false;
}

void EditorLayer::SelectHierarchyRow(const HierarchyRow& _row, std::uint32_t _modifiers)
{
	if (context.playing || !HierarchyRowAlive(_row)) return;
	CloseMeasureTool();
	if (_row.widget)
	{
		context.Select(nullptr);
		context.selectedWidget = _row.widget;
		hudEditing = true;
	}
	else
	{
		CloseHudEditing();
		if (_modifiers & VEKA_MODIFIER_CONTROL) context.ToggleSelected(_row.actor);
		else if ((_modifiers & VEKA_MODIFIER_SHIFT) && context.selected)
		{
			std::vector<Actor*> _visible;
			for (std::size_t _i = 0; _i < hierarchyTree->rows.size(); ++_i)
			{
				const auto& _candidate = hierarchyTree->rows[_i];
				if (!_candidate.actor) continue;
				int _parent = _candidate.parent;
				while (_parent >= 0 && hierarchyTree->expanded[_parent]) _parent = hierarchyTree->parents[_parent];
				if (_parent < 0) _visible.push_back(_candidate.actor);
			}
			const auto _from = std::find(_visible.begin(), _visible.end(), context.selected);
			const auto _to = std::find(_visible.begin(), _visible.end(), _row.actor);
			if (_from != _visible.end() && _to != _visible.end())
			{
				const auto [_first, _last] = std::minmax(_from, _to);
				for (auto _it = _first; _it <= _last; ++_it) context.AddToSelection(*_it);
				context.AddToSelection(_row.actor);
			}
			else context.Select(_row.actor);
		}
		else context.Select(_row.actor);
	}
	viewportChanged = true;
}

void EditorLayer::ClickHierarchyRow(VekaContext*, float, float, std::uint32_t, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	_row.editor->hierarchyKeyboardFocus = true;
	_row.editor->hierarchyRowTapped = true;
	_row.editor->SelectHierarchyRow(_row, _row.editor->hierarchyModifiers);
}

void EditorLayer::FrameHierarchyRow(VekaContext*, float, float, std::uint32_t, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	if (!_row.actor || _row.editor->hierarchyModifiers) return;
	_row.editor->SelectHierarchyRow(_row, 0);
	_row.editor->FrameActors(true);
}

void EditorLayer::HierarchyGeometry(VekaContext*, float _x, float _y, float _width, float _height, void* _user)
{
	static_cast<EditorLayer*>(_user)->hierarchyBounds = { { _x, _y }, { _width, _height } };
}

VekaElement* EditorLayer::BuildHierarchyPanel()
{
	const auto _add = [this](const char* _label, bool _widget)
	{
		std::vector<VekaElement*> _types;
		for (auto& _action : hierarchyClasses)
			if (_action.widget == _widget) _types.push_back(veka_button(_action.type->name.c_str(), AddHierarchyObject, &_action));
		return veka_menu(_label, _types.data(), _types.size());
	};
	VekaElement* _actions[]{ veka_help(_add("Add Actor", false), "Create an actor at the Viewport camera center."),
		veka_help(_add("Add Widget", true), "Create a screen widget in the level HUD."), veka_spacer() };
	auto* _filter = veka_help(veka_text_field("Search actors", hierarchyFilter), "Filter actor names. HUD widgets stay visible.");
	VekaElement* _tree;
	if (hierarchyTree && !hierarchyTree->rows.empty())
		_tree = veka_outline_group_ex(hierarchyTree->parents.data(), hierarchyTree->rows.size(), BuildHierarchyRow,
			hierarchyTree.get(), hierarchySelection, hierarchyTree->expanded.get(), hierarchyReveal);
	else _tree = veka_text("No active level");
	const char* _kinds[]{ actorDrag, widgetDrag, assetDrag };
	auto* _root = veka_help(veka_padding(veka_text("Drop here to make root"), 4.f),
		"Detach an actor or a HUD widget. A Content asset is placed at the Viewport camera center.");
	_root = veka_drop_destination(_root, _kinds, std::size(_kinds), DropOnHierarchyRoot, nullptr, this);
	std::vector<VekaElement*> _parts{ veka_overflow_stack(4.f, _actions, std::size(_actions)), _filter, veka_divider() };
	if (!lastHierarchyFilter.empty() && hierarchyTree && std::none_of(hierarchyTree->rows.begin(), hierarchyTree->rows.end(),
		[](const HierarchyRow& _row) { return _row.actor != nullptr; })) _parts.push_back(veka_text("No matching actors"));
	_parts.insert(_parts.end(), { _tree, veka_divider(), _root });
	return veka_on_geometry_change(veka_disabled(veka_padding(veka_vstack(4.f, _parts.data(), _parts.size()), 5.f), context.playing),
		HierarchyGeometry, this);
}

VekaElement* EditorLayer::BuildHierarchyRow(VekaContext*, std::size_t _index, void* _user)
{
	auto& _tree = *static_cast<HierarchyTree*>(_user);
	if (_index >= _tree.rows.size()) return veka_spacer();
	HierarchyRow& _row = _tree.rows[_index];
	if (!_row.actor && !_row.widget) return veka_font_weight(veka_text("HUD"), VEKA_WEIGHT_SEMIBOLD);
	const VekaColor _normal{ 0.83f, 0.87f, 0.93f, 1.f }, _muted{ 0.54f, 0.57f, 0.64f, 1.f };
	auto* _label = veka_foreground(veka_text(_row.name.c_str()), _row.hidden ? _muted : _normal);
	VekaElement* _nameParts[]{ HierarchyIcon(_row.actor ? "cube" : "rectangle", _muted), _label, veka_spacer() };
	auto* _nameLine = veka_help(veka_hstack(5.f, _nameParts, std::size(_nameParts)), _row.className.c_str());
	_nameLine = veka_spatial_tap_gesture(_nameLine, 1, ClickHierarchyRow, VEKA_GESTURE_PRIORITY_HIGH, &_row);
	if (_row.actor) _nameLine = veka_spatial_tap_gesture(_nameLine, 2, FrameHierarchyRow, VEKA_GESTURE_PRIORITY_SIMULTANEOUS, &_row);
	const HierarchyPayload _payload{ _row.actor ? _row.actorId : reinterpret_cast<std::uintptr_t>(_row.widget), _row.serial };
	_nameLine = veka_draggable(_nameLine, _row.actor ? actorDrag : widgetDrag,
		reinterpret_cast<const std::uint8_t*>(&_payload), sizeof(_payload));
	VekaElement* _parts[]{ _nameLine, nullptr, nullptr };
	if (_row.actor)
	{
		_parts[1] = veka_help(veka_on_tap(HierarchyIcon(_row.hidden ? "eye.slash" : "eye", _muted, 17.f), ToggleHierarchyHidden, &_row),
			_row.hidden ? "Show this actor and its children in the Viewport." : "Hide this actor and its children in the Viewport. The game still shows them.");
		_parts[2] = veka_help(veka_on_tap(HierarchyIcon(_row.locked ? "lock" : "lock.open", _muted, 17.f), ToggleHierarchyLocked, &_row),
			_row.locked ? "Allow selection in the Viewport." : "Lock Viewport selection for this actor and its children.");
	}
	auto* _line = veka_padding(veka_hstack(4.f, _parts, _row.actor ? 3 : 1), 2.f);
	if (_row.actor && _row.actor != _row.editor->context.selected && _row.editor->context.IsSelected(_row.actor))
		_line = veka_background(_line, { 0.16f, 0.32f, 0.49f, 0.8f });
	VekaElement* _items[]{ veka_button("Rename", BeginHierarchyRename, &_row),
		veka_disabled(veka_button("Unparent", UnparentHierarchyRow, &_row), !_row.attached),
		veka_button("Delete", DeleteHierarchyRow, &_row) };
	_line = veka_context_menu_on_release(veka_context_menu(_line, _items, std::size(_items)), true);
	const char* _kinds[]{ _row.actor ? actorDrag : widgetDrag };
	_line = veka_drop_destination(_line, _kinds, std::size(_kinds), DropOnHierarchyRow, nullptr, &_row);
	return veka_drop_accepts(_line, CanDropOnHierarchyRow, &_row);
}

void EditorLayer::AddHierarchyObject(VekaContext*, void* _user)
{
	const auto& _action = *static_cast<const HierarchyClassAction*>(_user);
	auto& _editor = *_action.editor;
	Level* _level = _editor.context.GetLevel();
	if (!_level || _editor.context.playing) return;
	_editor.context.history.Record(_editor.context, "Add " + _action.type->name);
	if (_action.widget)
	{
		if (Widget* _widget = _action.type->widgetFactory(_level))
			_editor.SelectHierarchyRow({ &_editor, _editor.engine.GetLevelManager()->GetLevelSerial(), -1, nullptr, _widget }, 0);
	}
	else if (Actor* _actor = _action.type->factory(_level))
	{
		_actor->SetPosition(_editor.context.cameraCenter);
		_editor.SelectHierarchyRow({ &_editor, _editor.engine.GetLevelManager()->GetLevelSerial(), -1, _actor }, 0);
	}
}

bool EditorLayer::HandleHierarchyShortcut(const sf::Event::KeyPressed& _key)
{
	using Key = sf::Keyboard::Key;
	if (_key.code == Key::Escape && renamingHierarchyRow)
	{
		CancelHierarchyRename(nullptr, this);
		return true;
	}
	if (_key.code != Key::Delete && _key.code != Key::F2) return false;
	if (!hierarchyKeyboardFocus || immersiveViewport || context.playing || textInputActive || renamingHierarchyRow
		|| sceneDialog != SceneDialog::None || _key.alt || _key.control || _key.system || _key.shift) return false;
	if (!context.selected && !context.selectedWidget) return false;
	if (_key.code == Key::Delete) DeleteHierarchySelection(nullptr, this);
	else
	{
		HierarchyRow _row{ this, engine.GetLevelManager()->GetLevelSerial(), -1, context.selected, context.selectedWidget };
		BeginHierarchyRename(nullptr, &_row);
	}
	return true;
}

void EditorLayer::BeginHierarchyRename(VekaContext* _cx, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	auto& _editor = *_row.editor;
	if (_editor.context.playing || !_editor.HierarchyRowAlive(_row)) return;
	_editor.renamingHierarchyRow = _row;
	const std::string _name = _row.actor ? _row.actor->GetName() : _row.widget->GetName();
	veka_state_set_string(_cx, _editor.hierarchyRenameText, _name.c_str());
	veka_state_set_bool(_cx, _editor.hierarchyRenameOpen, true);
	veka_state_set_int(_cx, _editor.hierarchyRenameFocus, 1);
	_editor.viewportChanged = true;
}

void EditorLayer::FinishHierarchyRename(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.renamingHierarchyRow || _editor.context.playing) return;
	const HierarchyRow _row = *_editor.renamingHierarchyRow;
	const char* _value = veka_state_get_string(_cx, _editor.hierarchyRenameText);
	if (!_value || !*_value) return;
	if (_editor.HierarchyRowAlive(_row))
	{
		const std::string _before = _row.actor ? _row.actor->GetName() : _row.widget->GetName();
		if (_before != _value)
		{
			_editor.context.history.Record(_editor.context, "Rename " + _before);
			if (_row.actor) _row.actor->SetName(_value);
			else _row.widget->SetName(_value);
		}
	}
	CancelHierarchyRename(_cx, _user);
}

void EditorLayer::CancelHierarchyRename(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.renamingHierarchyRow.reset();
	veka_state_set_bool(_cx, _editor.hierarchyRenameOpen, false);
	veka_state_set_int(_cx, _editor.hierarchyRenameFocus, 0);
	_editor.viewportChanged = true;
}

VekaElement* EditorLayer::BuildHierarchyRename(VekaElement* _body)
{
	auto* _field = veka_on_submit(veka_text_field("Name", hierarchyRenameText), FinishHierarchyRename, this);
	_field = veka_help(veka_focused(_field, hierarchyRenameFocus, 1), "Set the name displayed in the Hierarchy and the Viewport.");
	VekaElement* _buttons[]{ veka_spacer(), veka_button("Cancel", CancelHierarchyRename, this),
		veka_button("Rename", FinishHierarchyRename, this) };
	const bool _widget = renamingHierarchyRow && renamingHierarchyRow->widget;
	VekaElement* _parts[]{ veka_font_weight(veka_text(_widget ? "Rename Widget" : "Rename Actor"), VEKA_WEIGHT_SEMIBOLD),
		_field, veka_hstack(8.f, _buttons, std::size(_buttons)) };
	return veka_sheet(_body, hierarchyRenameOpen, veka_interactive_dismiss_disabled(
		veka_frame(veka_padding(veka_vstack(12.f, _parts, std::size(_parts)), 16.f), 320.f, -1.f), true));
}

void EditorLayer::DeleteHierarchyRow(VekaContext*, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	auto& _editor = *_row.editor;
	if (_editor.context.playing || !_editor.HierarchyRowAlive(_row)) return;
	const std::string _name = _row.actor ? _row.actor->GetName() : _row.widget->GetName();
	_editor.context.history.Record(_editor.context, "Delete " + _name);
	if (_row.actor) _row.actor->Destroy();
	else
	{
		if (auto* _parent = _row.widget->GetParent()) _parent->RemoveChild(_row.widget);
		if (_editor.context.selectedWidget == _row.widget) _editor.context.selectedWidget = nullptr;
		_row.widget->Destroy();
	}
	_editor.viewportChanged = true;
}

void EditorLayer::DeleteHierarchySelection(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing) return;
	if (_editor.context.selected)
	{
		_editor.context.SyncSelection();
		const auto _selected = _editor.context.selection;
		if (_selected.empty()) return;
		_editor.context.history.Record(_editor.context, _selected.size() == 1 ? "Delete " + _selected[0]->GetName()
			: "Delete " + std::to_string(_selected.size()) + " actors");
		for (Actor* _actor : _selected) _actor->Destroy();
		_editor.context.Select(nullptr);
		_editor.viewportChanged = true;
	}
	else if (_editor.context.selectedWidget)
	{
		HierarchyRow _row{ &_editor, _editor.engine.GetLevelManager()->GetLevelSerial(), -1, nullptr, _editor.context.selectedWidget };
		DeleteHierarchyRow(_cx, &_row);
	}
}

void EditorLayer::ToggleHierarchyHidden(VekaContext*, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	auto& _editor = *_row.editor;
	if (_editor.context.playing || !_row.actor || !_editor.HierarchyRowAlive(_row)) return;
	auto& _hidden = _row.actor->editorHidden;
	_editor.context.history.Record(_editor.context, (_hidden ? "Show " : "Hide ") + _row.actor->GetName());
	_hidden = !_hidden;
	_editor.viewportChanged = true;
}

void EditorLayer::ToggleHierarchyLocked(VekaContext*, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	auto& _editor = *_row.editor;
	if (_editor.context.playing || !_row.actor || !_editor.HierarchyRowAlive(_row)) return;
	auto& _locked = _row.actor->editorLocked;
	_editor.context.history.Record(_editor.context, (_locked ? "Unlock " : "Lock ") + _row.actor->GetName());
	_locked = !_locked;
	_editor.viewportChanged = true;
}

std::optional<EditorLayer::HierarchyRow> EditorLayer::DecodeHierarchyDrag(const VekaDragItem* _items, std::size_t _count) const
{
	Level* _level = context.GetLevel();
	if (!_level || context.playing || !_items || _count != 1 || !_items[0].kind || !_items[0].data || _items[0].len != sizeof(HierarchyPayload)) return {};
	HierarchyPayload _payload;
	std::memcpy(&_payload, _items[0].data, sizeof(_payload));
	const int _serial = engine.GetLevelManager()->GetLevelSerial();
	if (_payload.serial != _serial) return {};
	const std::string_view _kind = _items[0].kind;
	if (_kind == actorDrag)
	{
		for (const auto& _actor : _level->GetActorManager().GetActors())
			if (_actor->GetId() == _payload.object && !_actor->IsPendingDestroy()) return HierarchyRow{ nullptr, _serial, -1, _actor.get() };
	}
	else if (_kind == widgetDrag)
	{
		for (const auto& _widget : _level->GetHUD().GetWidgets())
			if (reinterpret_cast<std::uintptr_t>(_widget.get()) == _payload.object && !_widget->IsPendingDestroy())
				return HierarchyRow{ nullptr, _serial, -1, nullptr, _widget.get() };
	}
	return {};
}

bool EditorLayer::CanDropOnHierarchyRow(const VekaDragItem* _items, std::size_t _count, float, float, void* _user)
{
	const auto& _target = *static_cast<const HierarchyRow*>(_user);
	const auto _item = _target.editor->DecodeHierarchyDrag(_items, _count);
	if (!_item || !_target.editor->HierarchyRowAlive(_target)) return false;
	return _target.actor ? CanReparent(_item->actor, _target.actor) : CanReparent(_item->widget, _target.widget);
}

void EditorLayer::ReparentHierarchyRow(const HierarchyRow& _item, const HierarchyRow* _target)
{
	if (context.playing || !HierarchyRowAlive(_item) || (_target && !HierarchyRowAlive(*_target))) return;
	if (_item.actor)
	{
		Actor* _parent = _target ? _target->actor : nullptr;
		if (!CanReparent(_item.actor, _parent)) return;
		context.history.Record(context, "Reparent " + _item.actor->GetName());
		Reparent(_item.actor, _parent);
	}
	else
	{
		Widget* _parent = _target ? _target->widget : nullptr;
		if (!CanReparent(_item.widget, _parent)) return;
		context.history.Record(context, "Reparent " + _item.widget->GetName());
		Reparent(_item.widget, _parent);
	}
	viewportChanged = true;
}

void EditorLayer::DropOnHierarchyRow(VekaContext*, const VekaDragItem* _items, std::size_t _count, float, float, void* _user)
{
	const auto& _target = *static_cast<const HierarchyRow*>(_user);
	if (const auto _item = _target.editor->DecodeHierarchyDrag(_items, _count)) _target.editor->ReparentHierarchyRow(*_item, &_target);
}

void EditorLayer::DropOnHierarchyRoot(VekaContext* _cx, const VekaDragItem* _items, std::size_t _count, float, float, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_items && _count == 1 && _items[0].kind && std::string_view(_items[0].kind) == assetDrag)
		_editor.PlaceContentAsset(_cx, _items, _count, _editor.context.cameraCenter);
	else if (const auto _item = _editor.DecodeHierarchyDrag(_items, _count)) _editor.ReparentHierarchyRow(*_item, nullptr);
}

void EditorLayer::UnparentHierarchyRow(VekaContext*, void* _user)
{
	const auto& _row = *static_cast<const HierarchyRow*>(_user);
	_row.editor->ReparentHierarchyRow(_row, nullptr);
}
