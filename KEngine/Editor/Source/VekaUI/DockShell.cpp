#include "EditorLayer.h"
#include "ConsolePanel.h"
#include "EditorContext.h"
#include "InspectorPanel.h"
#include "NetworkPanel.h"
#include "ProfilerPanel.h"

#include <fstream>
#include <iterator>

using namespace Krampus;

namespace
{
	enum class Menu { View, Tools, Settings };

	struct Panel
	{
		const char* id;
		const char* title;
		Menu menu;
	};

	constexpr Panel panels[]{
		{"viewport", "Viewport", Menu::View},
		{"hierarchy", "Hierarchy", Menu::View},
		{"inspector", "Inspector", Menu::View},
		{"content", "Content", Menu::View},
		{"console", "Console", Menu::View},
		{"profiler", "Profiler", Menu::Tools},
		{"network", "Network", Menu::Tools},
		{"history", "History", Menu::Tools},
		{"plugins", "Plugins", Menu::Tools},
		{"command-palette", "Command Palette", Menu::Tools},
		{"animation-editor", "Animation Editor", Menu::Tools},
		{"animation-graph", "Animation Graph", Menu::Tools},
		{"shape-editor", "Shape Editor", Menu::Tools},
		{"sprite-editor", "Sprite Editor", Menu::Tools},
		{"curve-editor", "Curve Editor", Menu::Tools},
		{"shader-editor", "Shader Editor", Menu::Tools},
		{"input-mapping", "Input Mapping Editor", Menu::Tools},
		{"input-debugger", "Input Debugger", Menu::Tools},
		{"object-assets", "Object Asset Editors", Menu::Tools},
		{"gameplay-tags", "Gameplay Tags", Menu::Tools},
		{"settings", "Editor Settings", Menu::Settings},
		{"shortcuts", "Shortcuts", Menu::Settings},
	};

	constexpr char defaultLayout[] =
		"veka-dock 1\n"
		"split horizontal\n"
		"  0.18 tabs hierarchy*\n"
		"  0.6232 split vertical\n"
		"    0.72 tabs viewport*\n"
		"    0.28 tabs console content*\n"
		"  0.1968 tabs inspector*\n"
		"hidden profiler network history plugins command-palette animation-editor animation-graph shape-editor "
		"sprite-editor curve-editor shader-editor input-mapping input-debugger object-assets gameplay-tags settings shortcuts\n";

	const std::filesystem::path layoutPath = EDITOR_DATA_DIRECTORY / "VekaDockLayout.txt";

	VekaElement* Bar(VekaElement* _content)
	{
		return veka_background_paint(veka_padding(_content, 4.f), veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
	}
}

EditorLayer::EditorLayer(Engine* _engine) : engine(*_engine), window(_engine->GetWindowRef().GetRenderWindow())
{
	context.engine = _engine;
	context.settings = &editorSettings;
	console = std::make_unique<ConsolePanel>(editorSettings);
	inspector = std::make_unique<InspectorPanel>(context);
	network = std::make_unique<NetworkPanel>(engine);
	profiler = std::make_unique<ProfilerPanel>();
	panelActions.reserve(std::size(panels));
	for (const Panel& _panel : panels) panelActions.push_back({ this, _panel.id });
	for (std::size_t _i = 0; _i < bookmarkSlots.size(); ++_i) bookmarkSlots[_i] = { this, static_cast<int>(_i) };
}

void EditorLayer::LoadLayout()
{
	std::ifstream _file(layoutPath, std::ios::binary);
	lastLayout.assign(std::istreambuf_iterator<char>(_file), std::istreambuf_iterator<char>());
	if (lastLayout.empty()) lastLayout = defaultLayout;
}

void EditorLayer::SaveLayout()
{
	if (!layout) return;
	const char* _value = veka_state_get_string(nullptr, layout);
	if (!_value || lastLayout == _value) return;
	lastLayout = _value;

	std::error_code _error;
	std::filesystem::create_directories(layoutPath.parent_path(), _error);
	const auto _temporary = layoutPath.parent_path() / "VekaDockLayout.tmp";
	std::ofstream _file(_temporary, std::ios::binary | std::ios::trunc);
	_file << lastLayout;
	_file.close();
	if (_file && !_error) std::filesystem::rename(_temporary, layoutPath, _error);
	if (!_file || _error)
		LOG_WARNING("Editor: cannot save the Veka dock layout");
}

void EditorLayer::Setup(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.SetupResolutionControls(_context);
	for (ViewportToggle& _toggle : _editor.viewportToggles)
		_toggle.state = _toggle.value ? veka_state_new_bool(_context, *_toggle.value) : _editor.resolutionControls.show;
	_editor.layout = veka_state_new_string(_context, _editor.lastLayout.c_str());
	_editor.focusedPanel = veka_state_new_string(_context, "");
	_editor.historySelection = veka_state_new_int(_context, 0);
	_editor.gizmoTool = veka_state_new_int(_context, static_cast<int>(_editor.gizmoMode));
	_editor.gizmoLocal = veka_state_new_bool(_context, _editor.viewportSettings.localSpace);
	_editor.gizmoPivot = veka_state_new_int(_context, _editor.viewportSettings.pivotMode);
	_editor.gizmoGridSnap = veka_state_new_bool(_context, _editor.editorSettings.snapToGrid);
	_editor.gizmoObjectSnap = veka_state_new_bool(_context, _editor.viewportSettings.objectSnap);
	_editor.gizmoRotationSnap = veka_state_new_bool(_context, _editor.viewportSettings.snapRotation);
	_editor.gizmoScaleSnap = veka_state_new_bool(_context, _editor.viewportSettings.snapScale);
	_editor.zoomOpen = veka_state_new_bool(_context, false);
	_editor.zoomValue = veka_state_new_number(_context, 100.0);
	_editor.overlaysOpen = veka_state_new_bool(_context, false);
	_editor.overlayFilter = veka_state_new_string(_context, "");
	_editor.bookmarkRenameOpen = veka_state_new_bool(_context, false);
	_editor.bookmarkRenameText = veka_state_new_string(_context, "");
	_editor.sceneDialogOpen = veka_state_new_bool(_context, false);
	_editor.sceneFileName = veka_state_new_string(_context, "");
	_editor.hierarchyFilter = veka_state_new_string(_context, "");
	_editor.hierarchySelection = veka_state_new_int(_context, -1);
	_editor.hierarchyReveal = veka_state_new_int(_context, -1);
	_editor.hierarchyRenameOpen = veka_state_new_bool(_context, false);
	_editor.hierarchyRenameText = veka_state_new_string(_context, "");
	_editor.hierarchyRenameFocus = veka_state_new_int(_context, 0);
	_editor.console->Setup(_context);
	_editor.network->Setup(_context);
	_editor.profiler->Setup(_context);
	// Inspector allocates new hooks at the end as selections expose more fields.
	_editor.inspector->Setup(_context);
}

VekaElement* EditorLayer::Body(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	std::vector<VekaElement*> _parts;
	if (_editor.customWindowFrame)
	{
		_parts.push_back(_editor.BuildTitleBar());
		_parts.push_back(veka_divider());
	}
	if (_editor.immersiveViewport) _parts.push_back(_editor.BuildImmersiveBar());
	else
	{
		VekaElement* _toolbar[]{ veka_menu_bar(), veka_spacer(), _editor.BuildPlayControls(), veka_spacer() };
		_parts.push_back(Bar(veka_hstack(4.f, _toolbar, std::size(_toolbar))));
	}
	_parts.push_back(veka_divider());
	_parts.push_back(_editor.immersiveViewport ? _editor.BuildViewport() : _editor.BuildDock());
	if (!_editor.immersiveViewport)
	{
		_parts.push_back(veka_divider());
		_parts.push_back(_editor.BuildStatusBar());
	}
	auto* _body = _editor.notifications.Overlay(veka_vstack(0.f, _parts.data(), _parts.size()));
	_body = _editor.BuildBookmarkRename(_body);
	_body = _editor.BuildHierarchyRename(_body);
	_body = _editor.BuildSceneDialog(_body);
	_body = veka_keyboard_shortcut(veka_on_key_press(_body, "escape", CancelAssetDrop, &_editor), "escape", 0);
	return veka_color_scheme(_editor.WithAppCommands(_body), VEKA_COLOR_SCHEME_DARK);
}

void EditorLayer::ShowPanel(VekaContext* _context, void* _user)
{
	const auto& _action = *static_cast<PanelAction*>(_user);
	EditorLayer& _editor = *_action.editor;
	const VekaValue _args[]{ veka_string(veka_state_get_string(_context, _editor.layout)), veka_string(_action.id) };
	if (const char* _front = veka_plugin_call_text("dock.activate", _args, std::size(_args)))
	{
		veka_state_set_string(_context, _editor.layout, _front);
		veka_state_set_string(_context, _editor.focusedPanel, _action.id);
	}
}

void EditorLayer::ResetLayout(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	veka_state_set_string(_context, _editor.layout, defaultLayout);
	veka_state_set_string(_context, _editor.focusedPanel, "viewport");
}

VekaElement* EditorLayer::WithAppCommands(VekaElement* _body)
{
	const auto _panelMenu = [this](const char* _title, Menu _menu)
	{
		std::vector<VekaElement*> _items;
		if (_menu == Menu::View)
		{
			auto* _immersive = veka_keyboard_shortcut(veka_button("Immersive Viewport", ToggleImmersiveViewport, this), "f11", 0);
			_items.push_back(veka_help(_immersive, "Fill the editor work area with the Viewport. F11 toggles this mode."));
			_items.push_back(veka_divider());
		}
		for (std::size_t _i = 0; _i < std::size(panels); ++_i)
		{
			const Panel& _panel = panels[_i];
			if (_panel.menu != _menu) continue;
			const std::string _help = std::string("Show ") + _panel.title + ".";
			_items.push_back(veka_help(veka_button(_panel.title, ShowPanel, &panelActions[_i]), _help.c_str()));
		}
		if (_menu == Menu::View)
		{
			_items.push_back(veka_help(veka_button("Reset Dock Layout", ResetLayout, this),
				"Restore the default panel positions and tab groups."));
			return veka_command_group(VEKA_COMMAND_GROUP_POSITION_AFTER, VEKA_COMMAND_GROUP_PLACEMENT_SIDEBAR,
				_items.data(), _items.size());
		}
		return veka_command_menu(_title, _items.data(), _items.size());
	};

	VekaElement* _fileItems[]{ veka_help(veka_button("Exit", Quit, this), "Close the editor.") };
	const bool _fileEnabled = CanEditScene() && sceneDialog == SceneDialog::None;
	VekaElement* _openItems[]{
		veka_disabled(veka_keyboard_shortcut(veka_button("New Scene", NewScene, this), "n", VEKA_MODIFIER_CONTROL), !_fileEnabled),
		veka_disabled(veka_keyboard_shortcut(veka_button("Open Scene…", BrowseScenes, this), "o", VEKA_MODIFIER_CONTROL), !_fileEnabled),
	};
	VekaElement* _saveItems[]{
		veka_disabled(veka_keyboard_shortcut(veka_button("Save Scene", SaveScene, this), "s", VEKA_MODIFIER_CONTROL), !_fileEnabled),
		veka_disabled(veka_keyboard_shortcut(veka_button("Save Scene As…", SaveSceneAs, this), "s",
			VEKA_MODIFIER_CONTROL | VEKA_MODIFIER_SHIFT), !_fileEnabled),
	};
	const bool _sceneEditable = !context.playing && !gizmoDrag;
	const auto _historyAction = [this](const char* _label, const char* _help, VekaActionFn _action, bool _enabled, std::uint32_t _modifiers)
	{
		auto* _button = veka_keyboard_shortcut(veka_button(_label, _action, this), "z", _modifiers);
		return veka_help(veka_disabled(_button, !_enabled), _help);
	};
	VekaElement* _editItems[]{
		_historyAction("Undo", "Restore the scene before the last edit.", Undo, _sceneEditable && context.history.CanUndo(), VEKA_MODIFIER_CONTROL),
		_historyAction("Redo", "Restore the next edit in the scene history.", Redo, _sceneEditable && context.history.CanRedo(), VEKA_MODIFIER_CONTROL | VEKA_MODIFIER_SHIFT),
	};
	VekaElement* _menus[]{
		veka_command_group(VEKA_COMMAND_GROUP_POSITION_REPLACING, VEKA_COMMAND_GROUP_PLACEMENT_NEW_ITEM,
			_openItems, std::size(_openItems)),
		veka_command_group(VEKA_COMMAND_GROUP_POSITION_REPLACING, VEKA_COMMAND_GROUP_PLACEMENT_SAVE_ITEM,
			_saveItems, std::size(_saveItems)),
		veka_command_group(VEKA_COMMAND_GROUP_POSITION_REPLACING, VEKA_COMMAND_GROUP_PLACEMENT_APP_TERMINATION,
			_fileItems, std::size(_fileItems)),
		veka_command_group(VEKA_COMMAND_GROUP_POSITION_REPLACING, VEKA_COMMAND_GROUP_PLACEMENT_UNDO,
			_editItems, std::size(_editItems)),
		_panelMenu("View", Menu::View),
		_panelMenu("Tools", Menu::Tools),
		_panelMenu("Settings", Menu::Settings),
	};
	return veka_commands(_body, _menus, std::size(_menus));
}

VekaElement* EditorLayer::BuildDock()
{
	std::array<VekaElement*, std::size(panels)> _children{};
	for (std::size_t _i = 0; _i < std::size(panels); ++_i)
	{
		const Panel& _panel = panels[_i];
		const VekaParam _params[]{
			{ "id", veka_string(_panel.id) },
			{ "title", veka_string(_panel.title) },
			{ "closable", veka_bool(_panel.menu != Menu::View || std::string_view(_panel.id) != "viewport") },
		};
		const std::string_view _id(_panel.id);
		VekaElement* _content;
		if (_id == "viewport") _content = BuildViewport();
		else if (_id == "content") _content = BuildContentPanel();
		else if (_id == "hierarchy") _content = BuildHierarchyPanel();
		else if (_id == "inspector") _content = inspector->Build();
		else if (_id == "console") _content = console->Build();
		else if (_id == "network") _content = network->Build();
		else if (_id == "profiler") _content = profiler->Build();
		else if (_id == "history") _content = BuildHistoryPanel();
		else _content = veka_spacer();
		_children[_i] = veka_plugin_view("dock.Panel", _params, std::size(_params), &_content, 1);
	}
	const VekaParam _params[]{
		{ "layout", veka_state_value(layout, VEKA_STATE_KIND_STRING) },
		{ "focused", veka_state_value(focusedPanel, VEKA_STATE_KIND_STRING) },
		{ "allowNativeWindows", veka_bool(false) },
	};
	return veka_plugin_view("dock.Space", _params, std::size(_params), _children.data(), _children.size());
}

VekaElement* EditorLayer::BuildStatusBar() const
{
	const std::string _activeScene = (sceneName.empty() ? "Untitled scene" : sceneName) + std::string(context.SceneDirty() ? " *" : "");
	const std::string _actors = std::to_string(actorCount) + (actorCount == 1 ? " actor" : " actors");
	const std::string _fps = std::to_string(fps) + " FPS";
	VekaElement* _labels[]{
		veka_text(context.playing ? (engine.IsGamePaused() ? "Paused" : "Playing") : "Editing"),
		veka_text(_activeScene.c_str()),
		veka_text(_actors.c_str()),
		veka_spacer(),
		veka_text(_fps.c_str()),
	};
	return Bar(veka_font(veka_hstack(12.f, _labels, std::size(_labels)), VEKA_FONT_FOOTNOTE));
}
