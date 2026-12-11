#include "EditorLayer.h"
#include "ContentDrag.h"

#include "../Module/AssetPlacement.h"
#include "Core/ContentPath.h"
#include "Managers/LevelManager.h"
#include "Managers/TextureManager.h"
#include "Scene/Scene.h"

#include <format>
#include <string_view>

using namespace Krampus;

std::filesystem::path VekaUI::DroppedContentPath(const VekaDragItem* _items, std::size_t _count)
{
	if (!_items || _count != 1 || !_items[0].data || !_items[0].len) return {};
	const std::u8string_view _bytes(reinterpret_cast<const char8_t*>(_items[0].data), _items[0].len);
	if (_bytes.find(u8'\0') != std::u8string_view::npos) return {};
	const std::filesystem::path _file(_bytes);
	if (_file.empty() || _file.has_root_path() || IsInternalPath(_file)) return {};
	if (std::any_of(_file.begin(), _file.end(), [](const auto& _part) { return _part == ".."; })) return {};
	if (*_file.begin() != CONTENT_DIRECTORY || !ContentPath::KindOf(_file)) return {};
	return _file;
}

namespace
{
	constexpr VekaColor previewColor{ 0.26f, 0.8f, 0.95f, 1.f };
	constexpr VekaColor refusedColor{ 1.f, 0.53f, 0.47f, 1.f };

	struct PlacementKind
	{
		const char* description;
		bool valid;
	};

	PlacementKind DescribePlacement(std::string_view _folder)
	{
		if (_folder == "Textures") return { "Sprite actor", true };
		if (_folder == "Shapes") return { "Sprite actor with a polygon", true };
		if (_folder == "Animations") return { "Animated sprite actor", true };
		if (_folder == "Audio") return { "Spatial sound actor", true };
		if (_folder == "Particles") return { "Particle system actor", true };
		if (_folder == "Scenes") return { "Open scene", true };
		return { "This asset cannot be placed in the Viewport", false };
	}
}

VekaElement* EditorLayer::BindAssetDrop(VekaElement* _picture)
{
	const char* _kinds[]{ VekaUI::ContentDragKind };
	_picture = veka_drop_destination(_picture, _kinds, std::size(_kinds), DropAsset, TargetAssetDrop, this);
	return veka_on_drop_move(_picture, MoveAssetDrop, this);
}

void EditorLayer::TargetAssetDrop(VekaContext*, bool _targeted, void* _user)
{
	if (!_targeted) static_cast<EditorLayer*>(_user)->ClearAssetPlacement();
}

void EditorLayer::MoveAssetDrop(VekaContext*, const VekaDragItem* _items, std::size_t _count, float _x, float _y, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	const auto _file = VekaUI::DroppedContentPath(_items, _count);
	if (_file.empty() || _editor.context.playing || !_editor.context.cameraReady || !_editor.context.GetLevel())
	{
		_editor.ClearAssetPlacement();
		return;
	}
	_editor.assetPlacement = AssetPlacement{ _file, { _x, _y } };
	_editor.viewportChanged = true;
}

void EditorLayer::DropAsset(VekaContext* _cx, const VekaDragItem* _items, std::size_t _count, float _x, float _y, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.ClearAssetPlacement();
	if (!_editor.context.cameraReady) return;
	_editor.PlaceContentAsset(_cx, _items, _count, _editor.SnapViewportPoint({ _x, _y }, _editor.measureShift));
}

void EditorLayer::PlaceContentAsset(VekaContext* _cx, const VekaDragItem* _items, std::size_t _count, FVector2 _position)
{
	if (context.playing || !context.GetLevel()) return;
	const auto _file = VekaUI::DroppedContentPath(_items, _count);
	const auto* _kind = _file.empty() ? nullptr : ContentPath::KindOf(_file);
	std::error_code _error;
	if (!_kind || !std::filesystem::is_regular_file(_file, _error) || !DescribePlacement(_kind->folder).valid) return;
	const std::string_view _folder(_kind->folder);
	if (_folder == "Scenes")
	{
		context.pendingScene = _file;
		if (context.SceneDirty())
		{
			droppedSceneError.clear();
			veka_state_set_bool(_cx, droppedSceneOpen, true);
		}
		else OpenDroppedScene(_cx);
		return;
	}
	if (_folder == "Textures" && !M_TEXTURE.GetSharedTexture(String(ContentPath::AssetNameOf(_file)))) return;
	CloseMeasureTool();
	CloseHudEditing();
	SpawnAssetActor(context, _file, _position);
	viewportChanged = true;
}

void EditorLayer::CancelAssetDrop(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	const bool _placing = _editor.assetPlacement.has_value();
	veka_drag_cancel();
	_editor.ClearAssetPlacement();
	if (!_placing && !_editor.context.pendingScene.empty()) CancelDroppedScene(_cx, _user);
	else if (!_placing) EscapeViewportMode(_cx, _user);
}

void EditorLayer::ClearAssetPlacement()
{
	if (!assetPlacement) return;
	assetPlacement.reset();
	viewportChanged = true;
}

void EditorLayer::UpdateAssetPreview()
{
	const auto _file = assetPlacement ? assetPlacement->file : std::filesystem::path{};
	if (_file == assetPreviewFile) return;
	assetPreviewFile = _file;
	veka_texture_free(assetPreviewTexture.image);
	assetPreviewTexture = {};
	const auto* _kind = _file.empty() ? nullptr : ContentPath::KindOf(_file);
	if (!_kind || std::string_view(_kind->folder) != "Textures") return;
	assetPreviewTexture.source = M_TEXTURE.GetSharedTexture(String(ContentPath::AssetNameOf(_file)));
	if (!assetPreviewTexture.source) return;
	const auto _size = assetPreviewTexture.source->getSize();
	const auto _format = assetPreviewTexture.source->isSrgb() ? VEKA_TEXTURE_FORMAT_RGBA8_UNORM_SRGB : VEKA_TEXTURE_FORMAT_RGBA8_UNORM;
	assetPreviewTexture.image = veka_texture_from_native(host, assetPreviewTexture.source->getNativeHandle(),
		_size.x, _size.y, _format);
}

void EditorLayer::DrawAssetPreview(VekaCanvasCtx* _canvas, float _width, float _height) const
{
	if (!assetPlacement) return;
	const auto* _kind = ContentPath::KindOf(assetPlacement->file);
	if (!_kind) return;
	const std::string_view _folder(_kind->folder);
	PlacementKind _result = DescribePlacement(_folder);
	const auto _at = SnapViewportPoint(assetPlacement->pointer, measureShift);
	const auto _point = ViewportScreenPoint(_at);
	const VekaStrokeStyle _stroke = veka_stroke_style(1.5f);
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	if (_folder == "Textures" && assetPreviewFile == assetPlacement->file)
	{
		if (assetPreviewTexture.image)
		{
			const float _scale = context.cameraZoom * _width / static_cast<float>(std::max(window.getSize().x, 1u));
			const auto _size = sf::Vector2f(assetPreviewTexture.source->getSize()) * _scale;
			const auto _topLeft = _point - _size / 2.f;
			veka_canvas_texture_tinted(_canvas, assetPreviewTexture.image, _topLeft.x, _topLeft.y, _size.x, _size.y,
				0.f, 0.f, 1.f, 1.f, viewportSettings.pixelPerfect ? VEKA_FILTER_NEAREST : VEKA_FILTER_AUTO,
				{ 1.f, 1.f, 1.f, std::clamp(viewportSettings.ghostOpacity, 0.1f, 1.f) });
			const Path _rect(veka_path_rect(_topLeft.x, _topLeft.y, _size.x, _size.y), veka_path_free);
			veka_canvas_stroke(_canvas, _rect.get(), previewColor, &_stroke);
		}
		else _result = { "Texture could not be loaded", false };
	}
	const VekaColor _ink = _result.valid ? previewColor : refusedColor;
	const Path _cross(veka_path_new(), veka_path_free);
	veka_path_move_to(_cross.get(), _point.x - 8.f, _point.y);
	veka_path_line_to(_cross.get(), _point.x + 8.f, _point.y);
	veka_path_move_to(_cross.get(), _point.x, _point.y - 8.f);
	veka_path_line_to(_cross.get(), _point.x, _point.y + 8.f);
	veka_canvas_stroke(_canvas, _cross.get(), _ink, &_stroke);
	const std::string _caption = _result.valid && _folder != "Scenes"
		? std::format("{}   X {:.0f}  Y {:.0f}", _result.description, _at.x, _at.y) : _result.description;
	float _labelWidth = 0.f;
	veka_canvas_measure_text(_canvas, _caption.c_str(), &_labelWidth, nullptr);
	const float _x = std::clamp(_point.x + 12.f, 4.f, std::max(4.f, _width - _labelWidth - 12.f));
	const float _y = std::clamp(_point.y + 12.f, 4.f, std::max(4.f, _height - 43.f));
	const Path _label(veka_path_rect(_x - 4.f, _y - 2.f, _labelWidth + 8.f, 40.f), veka_path_free);
	veka_canvas_fill(_canvas, _label.get(), { 0.09f, 0.1f, 0.12f, 0.9f }, VEKA_FILL_RULE_NON_ZERO);
	veka_canvas_text_styled(_canvas, _caption.c_str(), _x, _y, 0.f, _ink);
	veka_canvas_text_styled(_canvas, "Escape to cancel", _x, _y + 18.f, 0.f, { 0.88f, 0.88f, 0.89f, 1.f });
}

VekaElement* EditorLayer::BuildDroppedSceneSheet(VekaElement* _body)
{
	if (context.pendingScene.empty()) return _body;
	VekaElement* _cancel = veka_keyboard_shortcut(veka_button("Cancel", CancelDroppedScene, this), "escape", 0);
	VekaElement* _buttons[]{ _cancel, veka_button("Discard and Open", DiscardAndOpenDroppedScene, this),
		veka_button("Save and Open", SaveAndOpenDroppedScene, this) };
	std::vector<VekaElement*> _parts{ veka_font_weight(veka_text("Save changes before opening the scene?"), VEKA_WEIGHT_SEMIBOLD),
		veka_text("The current scene has unsaved changes."), veka_hstack(8.f, _buttons, std::size(_buttons)) };
	if (!droppedSceneError.empty()) _parts.push_back(veka_foreground(veka_text(droppedSceneError.c_str()), refusedColor));
	VekaElement* _dialog = veka_padding(veka_vstack(12.f, _parts.data(), _parts.size()), 16.f);
	return veka_sheet(_body, droppedSceneOpen, veka_interactive_dismiss_disabled(_dialog, true));
}

void EditorLayer::OpenDroppedScene(VekaContext* _cx)
{
	if (context.pendingScene.empty() || context.playing) return;
	ClearIsolation();
	CloseMeasureTool();
	CloseHudEditing();
	context.history.Clear();
	context.sceneChanges = context.savedChanges = 0;
	context.Select(nullptr);
	context.selectedWidget = nullptr;
	contextActor.reset();
	context.scenePath = std::exchange(context.pendingScene, {});
	context.hasSnapshot = false;
	engine.GetLevelManager()->SetLevel<SceneLevel>()->SetScenePath(context.scenePath);
	engine.SetLevelPaused(true);
	veka_state_set_bool(_cx, droppedSceneOpen, false);
	viewportChanged = true;
}

void EditorLayer::SaveAndOpenDroppedScene(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	Level* _level = _editor.context.GetLevel();
	if (!_level || _editor.context.scenePath.empty() || !Scene::Save(*_level, _editor.context.scenePath))
	{
		_editor.droppedSceneError = "The current scene could not be saved.";
		_editor.viewportChanged = true;
		return;
	}
	_editor.OpenDroppedScene(_cx);
}

void EditorLayer::DiscardAndOpenDroppedScene(VekaContext* _cx, void* _user)
{
	static_cast<EditorLayer*>(_user)->OpenDroppedScene(_cx);
}

void EditorLayer::CancelDroppedScene(VekaContext* _cx, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.context.pendingScene.clear();
	veka_state_set_bool(_cx, _editor.droppedSceneOpen, false);
	_editor.viewportChanged = true;
}
