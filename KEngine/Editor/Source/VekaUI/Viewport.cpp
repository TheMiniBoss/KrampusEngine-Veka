#include "EditorLayer.h"

#include "EditorScene.h"
#include "Managers/LevelManager.h"
#include "Navigation/NavigationSystem.h"
#include "Utilities/Debug/Debug.h"

#include <limits>

using namespace Krampus;

Level* EditorContext::GetLevel() const
{
	return engine->GetLevelManager()->Peek();
}

sf::View EditorContext::GetCameraView(const sf::Vector2f& _windowSize) const
{
	return sf::View({ cameraCenter.x, cameraCenter.y }, _windowSize / std::max(cameraZoom, 0.01f));
}

void EditorLayer::CaptureViewport()
{
	const sf::Vector2u _size = window.getSize();
	if (!viewportImage || viewportTexture.getSize() != _size)
	{
		sf::Texture _picture;
		if (!_picture.resize(_size)) return;
		VekaTexture* _image = veka_texture_from_native(host, _picture.getNativeHandle(),
			_size.x, _size.y, VEKA_TEXTURE_FORMAT_RGBA8_UNORM);
		if (!_image) return;
		veka_texture_free(viewportImage);
		viewportImage = _image;
		viewportTexture = std::move(_picture);
		viewportChanged = true;
	}
	viewportTexture.update(window);
	veka_texture_changed(viewportImage);
}

void EditorLayer::SetPictureBounds(float _x, float _y, float _width, float _height)
{
	if (pictureBounds.size != sf::Vector2f(_width, _height)) viewportChanged = true;
	pictureBounds = { { _x, _y }, { _width, _height } };
	engine.GetWindowRef().SetMouseViewport(pictureBounds);
	if (_width > 0.f) Debug::displayScale = static_cast<float>(window.getSize().x) / _width;
}

void EditorLayer::PictureGeometry(VekaContext*, float _x, float _y, float _width, float _height, void* _user)
{
	static_cast<EditorLayer*>(_user)->SetPictureBounds(_x, _y, _width, _height);
}

void EditorLayer::GameGeometry(float _x, float _y, float _width, float _height, void* _user)
{
	static_cast<EditorLayer*>(_user)->SetPictureBounds(_x, _y, _width, _height);
}

void EditorLayer::ViewportGeometry(VekaContext*, float, float, float _width, float _height, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	const sf::Vector2f _size{ _width, _height };
	if (_editor.viewportArea == _size) return;
	_editor.viewportArea = _size;
	_editor.viewportChanged = true;
}

void EditorLayer::ViewportHover(VekaContext*, bool _hovering, float _x, float _y, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	const auto _position = _hovering ? std::optional(sf::Vector2f(_x, _y)) : std::nullopt;
	if (_editor.viewportPointer == _position) return;
	_editor.viewportPointer = _position;
	_editor.viewportChanged = true;
}

void EditorLayer::UpdateViewportSettings()
{
	bool _changed = false;
	for (ViewportToggle& _toggle : viewportToggles)
	{
		if (!_toggle.value) continue; // Resolution controls own the shared frame setting.
		const bool _enabled = veka_state_get_bool(nullptr, _toggle.state);
		if (*_toggle.value == _enabled) continue;
		*_toggle.value = _enabled;
		_changed = true;
	}
	NavigationSystem::showNavigation = editorSettings.showNavigation && !context.playing;
	if (!_changed) return;
	if (viewportSettings.pixelPerfect)
	{
		context.cameraZoom = ClampZoom(context.cameraZoom);
		goalZoom = ClampZoom(goalZoom);
	}
	EngineSettings::SaveSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings });
	viewportChanged = true;
}

VekaElement* EditorLayer::BuildViewport()
{
	VekaElement* _area = veka_spacer();
	if (viewportImage && viewportArea.x > 0.f && viewportArea.y > 0.f)
	{
		const sf::Vector2f _pixels(viewportTexture.getSize());
		const float _scale = std::min(viewportArea.x / _pixels.x, viewportArea.y / _pixels.y);
		const sf::Vector2f _fit = _pixels * _scale;

		auto* _image = veka_image_texture_region(viewportImage, 0.f, 1.f, 1.f, 0.f);
		_image = veka_image_texture_filter(_image, viewportSettings.pixelPerfect ? VEKA_FILTER_NEAREST : VEKA_FILTER_AUTO);
		_image = veka_frame(veka_modifier(_image, "resizable", nullptr, 0), _fit.x, _fit.y);
		auto* _guides = veka_frame(veka_canvas(DrawViewportGuides, this), _fit.x, _fit.y);
		VekaElement* _visuals[]{ _image, veka_allows_hit_testing(_guides, false) };
		VekaElement* _picture = veka_frame(veka_zstack(_visuals, std::size(_visuals)), _fit.x, _fit.y);
		if (context.playing)
			_picture = veka_host_passthrough(_picture, GameGeometry, this);
		else
		{
			_picture = veka_on_geometry_change(_picture, PictureGeometry, this);
			_picture = veka_on_continuous_hover(_picture, ViewportHover, this);
			_picture = veka_drag_gesture_buttons(_picture, 0.f, VEKA_BUTTON_PRIMARY,
				SelectInViewport, EndViewportSelection, VEKA_GESTURE_PRIORITY_NORMAL, this);
			_picture = veka_drag_gesture_buttons(_picture, 4.f, VEKA_BUTTON_SECONDARY | VEKA_BUTTON_MIDDLE,
				Pan, EndPan, VEKA_GESTURE_PRIORITY_NORMAL, this);
			_picture = veka_on_scroll_wheel(_picture, Wheel, this);
			_picture = veka_cursor_at(_picture, GizmoCursor, this);
			_picture = veka_on_right_click(_picture, OpenViewportContext, this);
			_picture = veka_context_menu_accepts(_picture, CanOpenViewportContext, this);
			std::vector<VekaElement*> _cameraActions;
			if (context.selected && (context.selection.size() > 1 || contextActor == context.selected->GetId()))
			{
				const char* _label = context.selection.size() > 1 ? "Focus Selection" : "Focus Actor";
				_cameraActions.push_back(veka_help(veka_button(_label, FocusViewport, this), "Frame the selected actors and their children."));
			}
			_cameraActions.push_back(veka_help(veka_button("Frame Scene", FrameScene, this), "Fit the scene in the editor camera."));
			_cameraActions.push_back(veka_help(veka_button("Reset Camera", ResetCamera, this), "Return the editor camera to its starting position and zoom."));
			_cameraActions.push_back(veka_help(veka_button("Zoom 100%", ResetZoom, this), "Reset the editor zoom around the current center."));
			_picture = veka_context_menu_on_release(veka_context_menu(_picture, _cameraActions.data(), _cameraActions.size()), true);
			_picture = BindAssetDrop(_picture);
		}
		VekaElement* _contents[]{ _area, _picture };
		_area = veka_zstack(_contents, std::size(_contents));
	}
	// Measure the space assigned by the dock instead of the picture from the preceding layout.
	// Otherwise the old picture can keep the panel oversized after a window or splitter resize.
	const double _unbounded = std::numeric_limits<double>::infinity();
	const VekaParam _fill[]{ { "idealWidth", veka_number(0) }, { "idealHeight", veka_number(0) },
		{ "maxWidth", veka_number(_unbounded) }, { "maxHeight", veka_number(_unbounded) } };
	_area = veka_on_geometry_change(veka_modifier(_area, "frame", _fill, std::size(_fill)), ViewportGeometry, this);
	_area = veka_background(_area, { 0.06f, 0.06f, 0.07f, 1.f });
	std::vector<VekaElement*> _parts{ BuildViewportToolbar() };
	if (!context.playing && !isolationRoots.empty()) _parts.push_back(BuildIsolationBar());
	if (measureTool) _parts.push_back(BuildMeasureBar());
	if (hudEditing) _parts.push_back(BuildHudEditingBar());
	_parts.push_back(_area);
	return veka_vstack(0.f, _parts.data(), _parts.size());
}

VekaElement* EditorLayer::BuildViewportToolbar()
{
	const auto _camera = [this](bool _overflow)
	{
		std::vector<VekaElement*> _gridItems;
		for (const ViewportToggle& _toggle : viewportToggles)
			if (_toggle.inGridMenu) _gridItems.push_back(veka_help(veka_toggle(_toggle.label, _toggle.state), _toggle.tooltip));
		auto* _grid = veka_help(veka_menu("Grid", _gridItems.data(), _gridItems.size()), "Change the Viewport grid and pixel display.");
		auto* _focus = veka_help(veka_button("Focus", FocusViewport, this), "Frame the selected actors, or the whole scene when no actor is selected.");
		auto* _zoom = BuildZoomControls();
		auto* _resolution = BuildResolutionControls();
		auto* _show = BuildOverlayControls();
		auto* _modes = BuildViewportModes();
		if (_overflow)
		{
			_zoom = veka_overflow_priority(_zoom, VEKA_OVERFLOW_NEVER);
			_resolution = veka_overflow_priority(_resolution, VEKA_OVERFLOW_NEVER);
			_show = veka_overflow_priority(_show, VEKA_OVERFLOW_NEVER);
			_modes = veka_overflow_priority(_modes, 10.f);
		}
		VekaElement* _items[]{ _zoom, _grid, _focus, _resolution, BuildBookmarkMenu(), _show, _modes };
		return _overflow ? veka_overflow_stack(4.f, _items, std::size(_items)) : veka_hstack(4.f, _items, std::size(_items));
	};
	VekaElement* _full[]{ BuildGizmoToolbar(false), _camera(false) };
	VekaElement* _compact[]{ BuildGizmoToolbar(true), _camera(true) };
	VekaElement* _variants[]{ veka_hstack(6.f, _full, std::size(_full)), veka_vstack(4.f, _compact, std::size(_compact)) };
	return veka_disabled(veka_padding(veka_view_that_fits(VEKA_SCROLL_HORIZONTAL, _variants, std::size(_variants)), 4.f), context.playing);
}

VekaElement* EditorLayer::BuildPlayControls()
{
	auto* _play = veka_help(veka_button(context.playing ? "Stop" : "Play", TogglePlay, this),
		"Run the level, or stop and restore it from before Play.");
	_play = veka_keyboard_shortcut(_play, "p", VEKA_MODIFIER_CONTROL);
	if (!context.playing) return _play;

	auto* _pause = veka_help(veka_button(engine.IsGamePaused() ? "Resume" : "Pause", ToggleGamePause, this),
		"Pause or resume the game while staying in Play.");
	_pause = veka_keyboard_shortcut(_pause, "p", VEKA_MODIFIER_CONTROL | VEKA_MODIFIER_SHIFT);
	auto* _step = veka_help(veka_button("Next Frame", AdvanceGameFrame, this), "Run one game frame and pause again.");
	_step = veka_keyboard_shortcut(_step, "f10", 0);
	VekaElement* _controls[]{ _play, _pause, _step };
	return veka_hstack(4.f, _controls, std::size(_controls));
}

void EditorLayer::TogglePlay(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	veka_state_set_bool(_context, _editor.resolutionControls.popover, false);
	veka_state_set_bool(_context, _editor.zoomOpen, false);
	veka_state_set_bool(_context, _editor.overlaysOpen, false);
	CancelBookmarkRename(_context, &_editor);
	_editor.CancelPan();
	_editor.ClearAssetPlacement();
	_editor.FinishGizmoDrag(true);
	_editor.primaryGesture = false;
	_editor.CancelViewportSelection();
	_editor.contextActor.reset();
	_editor.viewportPointer.reset();
	_editor.glidingCamera = false;
	try
	{
		if (_editor.context.playing) Stop(_editor.context);
		else
		{
			Play(_editor.context);
			_editor.CloseMeasureTool();
			_editor.CloseHudEditing();
			if (!_editor.isolationRoots.empty()) _editor.ApplyIsolation();
		}
	}
	catch (const std::exception& _error)
	{
		LOG_ERROR(std::string("Editor: cannot change game mode: ") + _error.what());
	}
	_editor.viewportChanged = true;
}

void EditorLayer::ToggleGamePause(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	TogglePause(_editor.context);
	_editor.viewportChanged = true;
}

void EditorLayer::AdvanceGameFrame(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	StepFrame(_editor.context);
	_editor.viewportChanged = true;
}
