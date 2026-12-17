#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "GameFramework/Level.h"

#include <algorithm>
#include <format>

using namespace Krampus;

void EditorLayer::ToggleIsolation(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing || _editor.gizmoDrag || _editor.selectionBox || _editor.panButton) return;
	if (!_editor.isolationRoots.empty())
	{
		_editor.ClearIsolation();
		return;
	}
	for (const Actor* _actor : _editor.context.SelectedRoots())
		if (!_actor->IsHiddenInEditor()) _editor.isolationRoots.insert(_actor->GetId());
	if (_editor.isolationRoots.empty())
	{
		_editor.notifications.Push("Select actors to isolate first");
		return;
	}
	_editor.isolationScene = _editor.context.scenePath;
	_editor.ApplyIsolation();
	_editor.viewportChanged = true;
}

void EditorLayer::ClearIsolation()
{
	if (isolationRoots.empty()) return;
	isolationRoots.clear();
	isolationScene.clear();
	ApplyIsolation();
	viewportChanged = true;
}

void EditorLayer::UpdateIsolation()
{
	if (isolationRoots.empty() || context.playing) return;
	Level* _level = context.GetLevel();
	if (!_level || (!isolationScene.empty() && isolationScene != context.scenePath))
	{
		ClearIsolation();
		return;
	}
	const auto& _actors = _level->GetActorManager().GetActors();
	const auto _liveRoots = std::count_if(_actors.begin(), _actors.end(), [this](const auto& _actor)
	{
		return !_actor->IsPendingDestroy() && isolationRoots.contains(_actor->GetId());
	});
	if (_liveRoots == 0)
	{
		ClearIsolation();
		return;
	}
	if (static_cast<std::size_t>(_liveRoots) != isolationRoots.size())
	{
		std::erase_if(isolationRoots, [&](std::uint64_t _id)
		{
			return std::none_of(_actors.begin(), _actors.end(), [&](const auto& _actor)
			{
				return !_actor->IsPendingDestroy() && _actor->GetId() == _id;
			});
		});
		viewportChanged = true;
	}
	if (isolationScene.empty()) isolationScene = context.scenePath;
	ApplyIsolation();
}

void EditorLayer::ApplyIsolation()
{
	Level* _level = context.GetLevel();
	if (!_level) return;
	const bool _isolating = !isolationRoots.empty() && !context.playing;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		const Actor* _ancestor = _actor.get();
		if (_isolating)
			while (_ancestor && !isolationRoots.contains(_ancestor->GetId())) _ancestor = _ancestor->GetParent();
		const bool _hide = _isolating && !_ancestor;
		viewportChanged |= _actor->editorIsolatedOut != _hide;
		_actor->editorIsolatedOut = _hide;
	}
}

void EditorLayer::ToggleImmersiveViewport(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.ImmersiveShortcutAvailable()) return;
	_editor.immersiveViewport = !_editor.immersiveViewport;
	_editor.viewportPointer.reset();
	_editor.viewportChanged = true;
}

bool EditorLayer::ImmersiveShortcutAvailable() const
{
	return !gizmoDrag && !selectionBox && !panButton && !measurementDrag
		&& !veka_state_get_bool(nullptr, bookmarkRenameOpen) && !veka_state_get_bool(nullptr, zoomOpen)
		&& !veka_state_get_bool(nullptr, resolutionControls.popover) && !veka_state_get_bool(nullptr, overlaysOpen);
}

bool EditorLayer::HandleImmersiveShortcut(const sf::Event::KeyPressed& _key)
{
	using Key = sf::Keyboard::Key;
	if (_key.code != Key::F11 && !((immersiveViewport || measureTool || hudEditing) && _key.code == Key::Escape)) return false;
	if (_key.alt || _key.control || _key.shift || _key.system || (veka_host_wants(host) & VEKA_TAKEN_TEXT)
		|| !ImmersiveShortcutAvailable()) return false;
	if (_key.code == Key::Escape) EscapeViewportMode(nullptr, this);
	else ToggleImmersiveViewport(nullptr, this);
	return true;
}

void EditorLayer::EscapeViewportMode(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.ImmersiveShortcutAvailable()) return;
	if (_editor.measureTool) _editor.CloseMeasureTool();
	else if (_editor.hudEditing) _editor.CloseHudEditing();
	else if (_editor.immersiveViewport) ToggleImmersiveViewport(nullptr, &_editor);
}

VekaElement* EditorLayer::BuildViewportModes()
{
	const bool _isolated = !isolationRoots.empty();
	VekaElement* _items[]{
		veka_help(veka_disabled(veka_button(_isolated ? "Exit Isolation" : "Isolate Selection", ToggleIsolation, this), !_isolated && !context.selected),
			"Show the selected actors and their children. Press I over the Viewport to toggle isolation."),
		veka_help(veka_button(measureTool ? "Exit Measure Tool" : "Measure Tool", ToggleMeasureTool, this),
			"Measure distances, offsets and angles. Press M over the Viewport to toggle the tool."),
		veka_help(veka_button(hudEditing ? "Exit HUD Editing" : "Edit HUD", ToggleHudEditing, this),
			"Pick screen widgets in the Viewport and transform them using the gizmo."),
		veka_help(veka_button(immersiveViewport ? "Exit Immersive" : "Immersive Viewport", ToggleImmersiveViewport, this),
			"Fill the work area with the Viewport. Press F11 to toggle or Escape to exit.")
	};
	return veka_menu("Modes", _items, std::size(_items));
}

VekaElement* EditorLayer::BuildIsolationBar()
{
	const auto _count = isolationRoots.size();
	const std::string _caption = std::format("{} {} and {} children isolated", _count, _count == 1 ? "actor" : "actors", _count == 1 ? "its" : "their");
	VekaElement* _items[]{ veka_spacer(), veka_text(_caption.c_str()),
		veka_help(veka_button("Exit Isolation", ToggleIsolation, this), "Show the other scene actors again."), veka_spacer() };
	return veka_background_paint(veka_padding(veka_hstack(8.f, _items, std::size(_items)), 4.f), veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}

VekaElement* EditorLayer::BuildImmersiveBar()
{
	auto* _exit = veka_button("Exit Immersive", ToggleImmersiveViewport, this);
	_exit = veka_keyboard_shortcut(_exit, "f11", 0);
	VekaElement* _items[]{
		veka_help(_exit, "Restore the docked panels. F11 and Escape also exit immersive mode."),
		veka_spacer(), BuildPlayControls(), veka_spacer()
	};
	return veka_background_paint(veka_padding(veka_hstack(4.f, _items, std::size(_items)), 4.f), veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}
