#include "EditorLayer.h"

#include "Core/ContentPath.h"
#include "Managers/LevelManager.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

using namespace Krampus;

namespace
{
	std::string Utf8Path(const std::filesystem::path& _path)
	{
		const auto _bytes = _path.generic_u8string();
		return { _bytes.begin(), _bytes.end() };
	}

	std::filesystem::path SceneSavePath(std::string_view _name)
	{
		if (_name.empty() || _name.front() == ' ' || _name.back() == ' ' || _name.back() == '.'
			|| _name.find_first_of("\\/:*?\"<>|") != std::string_view::npos
			|| std::any_of(_name.begin(), _name.end(), [](unsigned char _c) { return _c < 32; }))
			return {};
		std::string _device(_name.substr(0, _name.find('.')));
		while (!_device.empty() && _device.back() == ' ') _device.pop_back();
		std::ranges::transform(_device, _device.begin(), [](unsigned char _c) { return static_cast<char>(std::toupper(_c)); });
		const std::string_view _suffix = std::string_view(_device).substr(std::min(std::size_t{3}, _device.size()));
		if (_device == "CON" || _device == "PRN" || _device == "AUX" || _device == "NUL"
			|| ((_device.starts_with("COM") || _device.starts_with("LPT"))
				&& ((_suffix.size() == 1 && _suffix.front() >= '1' && _suffix.front() <= '9')
					|| _suffix == "¹" || _suffix == "²" || _suffix == "³")))
			return {};
		const auto* _bytes = reinterpret_cast<const char8_t*>(_name.data());
		std::filesystem::path _file(std::u8string_view(_bytes, _name.size()));
		const auto* _kind = ContentPath::KindOf(_file);
		if (!_kind || std::string_view(_kind->folder) != "Scenes") _file += Scene::EXTENSION;
		return SCENES_DIRECTORY / _file;
	}
}

bool EditorLayer::CanEditScene() const
{
	const auto* _levels = engine.GetLevelManager();
	return _levels->Peek() && !context.playing && !gizmoDrag && !context.history.IsRestoring()
		&& _levels->GetLevelSerial() != stagedSceneSerial;
}

void EditorLayer::SetSceneDialog(VekaContext* _cx, SceneDialog _dialog)
{
	sceneDialog = _dialog;
	sceneDialogError.clear();
	veka_state_set_bool(_cx, sceneDialogOpen, _dialog != SceneDialog::None);
	viewportChanged = true;
}

void EditorLayer::RequestSceneAction(VekaContext* _cx, SceneAction _action, std::filesystem::path _path)
{
	if (_action == SceneAction::Quit)
	{
		if (sceneAction == SceneAction::Quit) return;
		FinishGizmoDrag(true);
	}
	else if (!CanEditScene()) return;

	sceneAction = _action;
	context.pendingScene = std::move(_path);
	if (context.SceneDirty()) SetSceneDialog(_cx, SceneDialog::Confirm);
	else ApplySceneAction(_cx);
}

void EditorLayer::ApplySceneAction(VekaContext* _cx)
{
	if (sceneAction == SceneAction::Open)
	{
		std::error_code _error;
		if (!std::filesystem::is_regular_file(context.pendingScene, _error))
		{
			CancelSceneDialog(_cx, this);
			notifications.Push("The scene file is no longer available", true);
			return;
		}
	}
	const auto _action = std::exchange(sceneAction, SceneAction::None);
	auto _path = std::exchange(context.pendingScene, {});
	SetSceneDialog(_cx, SceneDialog::None);
	if (_action == SceneAction::Quit)
	{
		engine.QuitGame();
		return;
	}
	if (_action == SceneAction::None) return;

	ClearIsolation();
	CloseMeasureTool();
	CloseHudEditing();
	CancelPan();
	CancelViewportSelection();
	context.history.Clear();
	context.sceneChanges = context.savedChanges = 0;
	context.Select(nullptr);
	context.selectedWidget = nullptr;
	contextActor.reset();
	context.scenePath = std::move(_path);
	context.hasSnapshot = false;
	auto* _levels = engine.GetLevelManager();
	stagedSceneSerial = _levels->GetLevelSerial();
	auto* _scene = _levels->SetLevel<SceneLevel>();
	_scene->SetScenePath(context.scenePath);
	if (_action == SceneAction::New && !editorSettings.newSceneTemplate.empty())
	{
		const auto _template = Scene::Resolve(editorSettings.newSceneTemplate);
		std::error_code _error;
		if (std::filesystem::is_regular_file(_template, _error)) _scene->SetTemplatePath(_template);
		else notifications.Push("New scene template could not be found", true);
	}
	engine.SetLevelPaused(true);
}

bool EditorLayer::WriteScene(const std::filesystem::path& _path)
{
	if (!CanEditScene()) return false;
	Level* _level = context.GetLevel();
	if (!_level) return false;
	try
	{
		if (!Scene::Save(*_level, _path)) return false;
	}
	catch (const std::exception& _error)
	{
		LOG_ERROR(std::string("Editor: cannot save the scene: ") + _error.what());
		return false;
	}

	context.scenePath = _path;
	if (auto* _scene = Cast<SceneLevel>(_level)) _scene->SetScenePath(_path);
	context.savedChanges = context.sceneChanges;
	contentNeedsRefresh = true;
	viewportChanged = true;
	notifications.Push("Scene saved");
	return true;
}

void EditorLayer::Quit(VekaContext* _cx, void* _user)
{
	static_cast<EditorLayer*>(_user)->RequestSceneAction(_cx, SceneAction::Quit);
}

void EditorLayer::NewScene(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.sceneDialog == SceneDialog::None) _editor.RequestSceneAction(_cx, SceneAction::New);
}

void EditorLayer::BrowseScenes(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.CanEditScene() || _editor.sceneDialog != SceneDialog::None) return;
	_editor.sceneChoices.clear();
	const auto _root = std::filesystem::path(CONTENT_DIRECTORY);
	std::error_code _error;
	for (std::filesystem::recursive_directory_iterator _it(_root, std::filesystem::directory_options::skip_permission_denied, _error), _end;
		!_error && _it != _end; _it.increment(_error))
	{
		const auto& _path = _it->path();
		if (IsInternalPath(_path))
		{
			_it.disable_recursion_pending();
			continue;
		}
		std::error_code _entryError;
		const auto* _kind = ContentPath::KindOf(_path);
		if (_kind && std::string_view(_kind->folder) == "Scenes" && _it->is_regular_file(_entryError))
			_editor.sceneChoices.push_back({ &_editor, _path, Utf8Path(_path.lexically_relative(_root)) });
	}
	std::ranges::sort(_editor.sceneChoices, {}, &SceneChoice::label);
	_editor.SetSceneDialog(_cx, SceneDialog::Browse);
	if (_error) _editor.sceneDialogError = "Some scene files could not be listed.";
}

void EditorLayer::OpenSceneChoice(VekaContext* _cx, void* _user)
{
	const auto& _choice = *static_cast<SceneChoice*>(_user);
	if (_choice.editor->sceneDialog != SceneDialog::Browse) return;
	std::error_code _error;
	if (std::filesystem::is_regular_file(_choice.path, _error))
		_choice.editor->RequestSceneAction(_cx, SceneAction::Open, _choice.path);
	else
	{
		_choice.editor->sceneDialogError = "This scene file is no longer available.";
		_choice.editor->viewportChanged = true;
	}
}

void EditorLayer::SaveScene(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.CanEditScene() || _editor.sceneDialog != SceneDialog::None) return;
	if (_editor.context.scenePath.empty()) SaveSceneAs(_cx, _user);
	else if (!_editor.WriteScene(_editor.context.scenePath))
		_editor.notifications.Push("Could not save the scene", true);
}

void EditorLayer::SaveSceneAs(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (!_editor.CanEditScene() || (_editor.sceneDialog != SceneDialog::None && _editor.sceneDialog != SceneDialog::Confirm)) return;
	veka_state_set_string(_cx, _editor.sceneFileName, "");
	_editor.SetSceneDialog(_cx, SceneDialog::SaveAs);
}

void EditorLayer::CommitSceneName(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.sceneDialog != SceneDialog::SaveAs) return;
	const char* _name = veka_state_get_string(_cx, _editor.sceneFileName);
	const auto _path = SceneSavePath(_name ? _name : "");
	if (_path.empty()) return;
	if (_editor.WriteScene(_path)) _editor.ApplySceneAction(_cx);
	else
	{
		_editor.sceneDialogError = "Could not write the scene file.";
		_editor.viewportChanged = true;
	}
}

void EditorLayer::SaveAndContinue(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.sceneDialog != SceneDialog::Confirm || !_editor.CanEditScene()) return;
	if (_editor.context.scenePath.empty()) SaveSceneAs(_cx, _user);
	else if (_editor.WriteScene(_editor.context.scenePath)) _editor.ApplySceneAction(_cx);
	else
	{
		_editor.sceneDialogError = "The current scene could not be saved.";
		_editor.viewportChanged = true;
	}
}

void EditorLayer::DiscardAndContinue(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.sceneDialog == SceneDialog::Confirm) _editor.ApplySceneAction(_cx);
}

void EditorLayer::CancelSceneDialog(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.sceneDialog == SceneDialog::SaveAs && _editor.sceneAction != SceneAction::None)
	{
		_editor.SetSceneDialog(_cx, SceneDialog::Confirm);
		return;
	}
	_editor.context.pendingScene.clear();
	_editor.sceneAction = SceneAction::None;
	_editor.SetSceneDialog(_cx, SceneDialog::None);
}

VekaElement* EditorLayer::BuildSceneDialog(VekaElement* _body)
{
	if (sceneDialog == SceneDialog::None) return _body;
	const char* _title = "Open Scene";
	std::vector<VekaElement*> _parts;
	auto* _cancel = veka_button("Cancel", CancelSceneDialog, this);
	if (sceneDialog == SceneDialog::Browse)
	{
		if (sceneChoices.empty()) _parts.push_back(veka_text("No scene files found in Content."));
		else
		{
			std::vector<VekaElement*> _files;
			_files.reserve(sceneChoices.size());
			for (auto& _choice : sceneChoices)
				_files.push_back(veka_button(_choice.label.c_str(), OpenSceneChoice, &_choice));
			auto* _list = veka_vstack_aligned(4.f, VEKA_ALIGNMENT_LEADING, _files.data(), _files.size());
			_parts.push_back(veka_frame(veka_scroll_view(VEKA_SCROLL_VERTICAL, _list), 360.f, 240.f));
		}
		_parts.push_back(_cancel);
	}
	else if (sceneDialog == SceneDialog::SaveAs)
	{
		_title = "Save Scene As";
		const char* _name = veka_state_get_string(nullptr, sceneFileName);
		const auto _path = SceneSavePath(_name ? _name : "");
		std::error_code _error;
		const bool _exists = !_path.empty() && std::filesystem::exists(_path, _error);
		_parts.push_back(veka_frame(veka_text_field("Scene name", sceneFileName), 340.f, -1.f));
		_parts.push_back(veka_text("Saved in Content/Scenes as a .ka7 file."));
		if (_exists) _parts.push_back(veka_text("A file with this name exists. Replace it?"));
		if (_name && *_name && _path.empty()) _parts.push_back(veka_text("Enter a valid file name."));
		VekaElement* _buttons[]{ _cancel, veka_disabled(veka_button(_exists ? "Replace" : "Save", CommitSceneName, this), _path.empty()) };
		_parts.push_back(veka_hstack(8.f, _buttons, std::size(_buttons)));
	}
	else
	{
		const bool _quit = sceneAction == SceneAction::Quit;
		const bool _new = sceneAction == SceneAction::New;
		_title = _quit ? "Save changes before quitting?" : _new ? "Save changes before creating a scene?" : "Save changes before opening the scene?";
		_parts.push_back(veka_text(context.playing ? "Stop Play to save your changes." : "The current scene has unsaved changes."));
		VekaElement* _buttons[]{ _cancel,
			veka_button(_quit ? "Discard and Quit" : _new ? "Discard and Create" : "Discard and Open", DiscardAndContinue, this),
			veka_disabled(veka_button(_quit ? "Save and Quit" : _new ? "Save and Create" : "Save and Open", SaveAndContinue, this), !CanEditScene()) };
		_parts.push_back(veka_hstack(8.f, _buttons, std::size(_buttons)));
	}
	_parts.insert(_parts.begin(), veka_font_weight(veka_text(_title), VEKA_WEIGHT_SEMIBOLD));
	if (!sceneDialogError.empty()) _parts.push_back(veka_foreground(veka_text(sceneDialogError.c_str()), { 1.f, 0.53f, 0.47f, 1.f }));
	auto* _dialog = veka_padding(veka_vstack(12.f, _parts.data(), _parts.size()), 16.f);
	return veka_sheet(_body, sceneDialogOpen, veka_interactive_dismiss_disabled(_dialog, true));
}
