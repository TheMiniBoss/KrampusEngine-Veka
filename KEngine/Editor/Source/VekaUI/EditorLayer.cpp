#include "EditorLayer.h"
#include "ConsolePanel.h"
#include "HostInput.h"
#include "InspectorPanel.h"
#include "NetworkPanel.h"
#include "ProfilerPanel.h"

#include "Core/Engine.h"
#include "Graphics/Shaders/ShaderLibrary.h"
#include "Layers/ScreenSpace.h"
#include "Managers/LevelManager.h"
#include "Navigation/NavigationSystem.h"
#include "Scene/Scene.h"
#include "Utilities/Debug/Profiler.h"

#include <utility>

using namespace Krampus;

namespace
{
	const void* GetOpenGLFunction(const char* _name, void*)
	{
		return reinterpret_cast<const void*>(sf::Context::getFunction(_name));
	}

	void LogVekaError(const char* _operation)
	{
		const char* _error = veka_last_error();
		LOG_ERROR(std::string("Editor: ") + _operation + (_error && *_error ? ": " + std::string(_error) : ""));
	}
}

EditorLayer::~EditorLayer()
{
	ReleaseHost();
}

void EditorLayer::OnAttach()
{
	if (!window.setActive(true))
	{
		LOG_ERROR("Editor: cannot activate the SFML OpenGL context for Veka");
		return;
	}
	windowContextId = sf::Context::getActiveContextId();

	LoadLayout();
	EngineSettings::LoadSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings });
	profiler->LoadSettings();
	veka_set_app_name("Krampus Engine");
	VekaGpu* _gpu = veka_gpu_from_opengl(GetOpenGLFunction, nullptr);
	if (!_gpu)
	{
		LogVekaError("cannot create the Veka OpenGL device");
		return;
	}
	host = veka_host_new(_gpu, Setup, Body, this);
	if (!host)
	{
		LogVekaError("cannot create the Veka host");
		return;
	}
	AttachWindowFrame();
	engine.SetLevelPaused(true);
	Logger::collectEntries = true;
	LOG_MSG("Editor: Veka host started");
}

void EditorLayer::OnDetach()
{
	if (!host) return;
	FinishGizmoDrag(true);
	ClearIsolation();
	context.history.Clear();
	SaveLayout();
	ReleaseHost();
	NavigationSystem::showNavigation = false;
	engine.SetLevelPaused(false);
	engine.GetWindowRef().ResetMouseViewport();
	if (Level* _level = engine.GetLevelManager()->Peek()) _level->GetCameraManager().ClearViewOverride();
}

void EditorLayer::ReleaseHost()
{
	if (!host) return;
	Logger::collectEntries = false;
	DetachWindowFrame();
	// The launcher keeps the window and Veka DLL alive until this synchronous call finishes.
	if (!window.setActive(true))
		LOG_ERROR("Editor: cannot reactivate the SFML OpenGL context for Veka shutdown");
	veka_texture_free(viewportImage);
	viewportImage = nullptr;
	veka_texture_free(assetPreviewTexture.image);
	assetPreviewTexture = {};
	ClearContentThumbnails();
	for (const auto& _entry : billboardTextures) veka_texture_free(_entry.second.image);
	veka_host_free(host);
	host = nullptr;
	billboardTextures.clear();
	overlay = sf::Texture{};
	viewportTexture = sf::Texture{};
}

void EditorLayer::OnUpdate(const Float&)
{
	if (!host) return;
	context.history.Update(context);
	UpdateHistoryPanel();
	UpdateViewportSettings();
	UpdateResolutionSettings();
	UpdateGizmoMode();
	UpdateCamera();
	RefreshStatus();
	UpdateBookmarks();
	UpdateIsolation();
	UpdateMeasureScene();
	UpdateViewportSelection();
}

void EditorLayer::RefreshStatus()
{
	Level* _level = engine.GetLevelManager()->Peek();
	if (!_level) return;

	const auto& _timer = _level->GetTimerManager();
	now += _timer.GetElapsedTime();
	if (now >= nextFpsUpdate)
	{
		nextFpsUpdate = now + 0.25;
		const float _smoothedFPS = _timer.GetSmoothedFPS();
		const int _fps = std::isfinite(_smoothedFPS) ? static_cast<int>(std::lround(_smoothedFPS)) : 0;
		viewportChanged |= fps != _fps;
		fps = _fps;
	}
	if (!context.playing)
		if (const auto* _scene = Cast<SceneLevel>(_level))
		{
			const auto& _path = _scene->GetScenePath();
			if (!_path.empty() && _path != PLAY_SNAPSHOT_PATH && _path != RELOAD_BACKUP_PATH
				&& _path != AUTOSAVE_PATH && _path.parent_path() != EditHistory::Directory())
				context.scenePath = _path;
		}
	const auto _name = context.scenePath.stem().u8string();
	const std::string _sceneName(_name.begin(), _name.end());
	const std::size_t _actorCount = _level->GetActorManager().GetActors().size();
	viewportChanged |= sceneName != _sceneName || actorCount != _actorCount;
	sceneName = _sceneName;
	actorCount = _actorCount;
}

bool EditorLayer::Resize(sf::Vector2u _size)
{
	if (_size.x == 0 || _size.y == 0) return false;
	if (overlay.getSize() == _size) return true;

	sf::Texture _target;
	// An sRGB overlay can be decoded during composition only if the window encodes the result again.
	if (!_target.resize(_size, window.isSrgb())) return false;
	if (veka_host_resize(host, static_cast<float>(_size.x), static_cast<float>(_size.y), 1.0f) != 0)
	{
		LogVekaError("cannot resize the Veka host");
		return false;
	}
	overlay = std::move(_target);
	hasOverlay = false;
	return true;
}

Bool EditorLayer::OnEvent(const sf::Event& _event)
{
	if (!host) return false;
	if (_event.is<sf::Event::Closed>())
	{
		RequestSceneAction(nullptr, SceneAction::Quit);
		return true;
	}
	if (sf::Context::getActiveContextId() != windowContextId && !window.setActive(true)) return false;
	if (const auto* _resize = _event.getIf<sf::Event::Resized>())
	{
		Resize(_resize->size);
		SyncWindowFrame();
		return false;
	}
	if (_event.is<sf::Event::FocusLost>())
	{
		spaceHeld = false;
		altHeld = false;
		isolationKeyHeld = false;
		immersiveKeyHeld = false;
		measureKeyHeld = false;
		measureShift = false;
		hierarchyModifiers = 0;
		hierarchyKeyboardFocus = false;
		CancelPan();
		primaryGesture = false;
		CancelViewportSelection();
		CancelMeasurement();
		ClearAssetPlacement();
		FinishGizmoDrag(true);
		viewportPointer.reset();
	}
	const auto* _pressed = _event.getIf<sf::Event::KeyPressed>();
	bool _repeatedModeKey = false;
	if (_pressed)
	{
		using Key = sf::Keyboard::Key;
		if (_pressed->code == Key::Escape && sceneDialog != SceneDialog::None)
		{
			CancelSceneDialog(nullptr, this);
			return true;
		}
		if (HandleHierarchyShortcut(*_pressed)) return true;
		if (_pressed->code == Key::Space) spaceHeld = true;
		if (_pressed->code == Key::I) _repeatedModeKey = std::exchange(isolationKeyHeld, true);
		if (_pressed->code == Key::F11) _repeatedModeKey = std::exchange(immersiveKeyHeld, true);
		if (_pressed->code == Key::M) _repeatedModeKey = std::exchange(measureKeyHeld, true);
		if (_pressed->code == Key::Escape && (gizmoDrag || selectionBox || measurementDrag))
		{
			FinishGizmoDrag(true);
			CancelViewportSelection();
			CancelMeasurement();
			return true;
		}
	}
	if (const auto* _key = _event.getIf<sf::Event::KeyReleased>())
	{
		if (_key->code == sf::Keyboard::Key::Space) spaceHeld = false;
		if (_key->code == sf::Keyboard::Key::I) isolationKeyHeld = false;
		if (_key->code == sf::Keyboard::Key::F11) immersiveKeyHeld = false;
		if (_key->code == sf::Keyboard::Key::M) measureKeyHeld = false;
	}
	if (const auto* _button = _event.getIf<sf::Event::MouseButtonPressed>())
	{
		hierarchyKeyboardFocus = !immersiveViewport && hierarchyBounds.contains(sf::Vector2f(_button->position));
		if (_button->button == sf::Mouse::Button::Left)
			panWithPrimary = spaceHeld && viewportSettings.panWithSpace && !(veka_host_wants(host) & VEKA_TAKEN_TEXT);
	}

	auto _translated = VekaUI::TranslateEvent(_event);
	if (!_translated) return false;
	_translated->repeat = _repeatedModeKey;
	if (_event.is<sf::Event::KeyPressed>() || _event.is<sf::Event::KeyReleased>())
	{
		hierarchyModifiers = _translated->modifiers;
		const bool _alt = (_translated->modifiers & VEKA_MODIFIER_OPTION) != 0;
		viewportChanged |= altHeld != _alt;
		altHeld = _alt;
		const bool _shift = (_translated->modifiers & VEKA_MODIFIER_SHIFT) != 0;
		viewportChanged |= (measureTool || assetPlacement.has_value()) && measureShift != _shift;
		measureShift = _shift;
	}
	if (selectionBox && selectionBox->modifiers != _translated->modifiers
		&& (_translated->kind == VEKA_HOST_EVENT_KIND_MODIFIERS || _translated->kind == VEKA_HOST_EVENT_KIND_KEY_DOWN
			|| _translated->kind == VEKA_HOST_EVENT_KIND_KEY_UP))
	{
		selectionBox->modifiers = _translated->modifiers;
		viewportChanged = true;
	}
	const std::uint32_t _taken = veka_host_event(host, &*_translated);
	profiler->ApplyControls();
	viewportChanged |= inspector->ApplyEdits();
	cursorNeedsUpdate = true;
	if (!_taken && _pressed && !_repeatedModeKey && sceneDialog == SceneDialog::None
		&& (HandleImmersiveShortcut(*_pressed) || HandleCameraShortcut(*_pressed))) return true;
	return _taken != 0 || sceneDialog != SceneDialog::None;
}

void EditorLayer::UpdateCursor()
{
	const std::uint32_t _wants = veka_host_wants(host);
	textInputActive = (_wants & VEKA_TAKEN_TEXT) != 0;
	const VekaCursor _kind = _wants & VEKA_TAKEN_POINTER ? veka_host_cursor(host) : VEKA_CURSOR_ARROW;
	if (currentCursor == _kind) return;
	auto& _cursor = cursors[static_cast<std::size_t>(_kind)];
	if (!_cursor) _cursor = sf::Cursor::createFromSystem(VekaUI::CursorType(_kind));
	if (_cursor) window.setMouseCursor(*_cursor);
	currentCursor = _kind;
}

void EditorLayer::OnRender(Window& _window)
{
	if (!host || !window.setActive(true) || !Resize(window.getSize())) return;
	PROFILE_SCOPE("Editor");
	const sf::Clock _viewportTime;
	UpdateContent();
	UpdateHierarchy();
	viewportChanged |= console->Update();
	ShaderLibrary::CheckChanges();
	viewportChanged |= inspector->Update();
	profiler->Update(layout ? veka_state_get_string(nullptr, layout) : nullptr, immersiveViewport, context.playing);
	network->Update(layout ? veka_state_get_string(nullptr, layout) : nullptr, immersiveViewport);
	notifications.Update();
	CaptureViewport();
	UpdateBillboardTextures();
	UpdateAssetPreview();
	if (viewportChanged)
	{
		veka_host_refresh(host);
		viewportChanged = false;
	}

	if (veka_host_needs_frame(host))
	{
		const auto _size = overlay.getSize();
		const VekaTextureFormat _format = overlay.isSrgb() ? VEKA_TEXTURE_FORMAT_RGBA8_UNORM_SRGB : VEKA_TEXTURE_FORMAT_RGBA8_UNORM;
		const VekaHostTarget _target{ overlay.getNativeHandle(), _size.x, _size.y, _format, false };
		const int _rendered = veka_host_render(host, now, &_target);
		window.resetGLStates();
		if (_rendered < 0)
		{
			LogVekaError("cannot draw the Veka host");
			return;
		}
		hasOverlay = hasOverlay || _rendered > 0;
		cursorNeedsUpdate = true;
	}
	if (std::exchange(cursorNeedsUpdate, false)) UpdateCursor();
	if (!hasOverlay) return;

	const sf::View _gameView = window.getView();
	UseScreenView(_window);
	window.clear(sf::Color(25, 25, 28));
	const sf::BlendMode _premultiplied(sf::BlendMode::Factor::One, sf::BlendMode::Factor::OneMinusSrcAlpha);
	window.draw(sf::Sprite(overlay), sf::RenderStates(_premultiplied));
	window.setView(_gameView);
	viewportMilliseconds = _viewportTime.getElapsedTime().asSeconds() * 1000.f;
	SaveLayout();
}
