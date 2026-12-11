#include "EditorLayer.h"

#include "Managers/LevelManager.h"

using namespace Krampus;

namespace
{
	float PixelZoom(float _zoom, int _step)
	{
		const int _index = _zoom >= 1.f ? static_cast<int>(std::lround(_zoom))
			: 2 - static_cast<int>(std::lround(1.f / std::max(_zoom, 0.001f)));
		const int _target = _index + _step;
		return _target >= 1 ? static_cast<float>(_target) : 1.f / static_cast<float>(2 - _target);
	}

	sf::Vector2f Center(const EditorContext& _context)
	{
		return { _context.cameraCenter.x, _context.cameraCenter.y };
	}
}

float EditorLayer::ClampZoom(float _zoom) const
{
	const float _low = std::max(0.01f, std::min(viewportSettings.zoomMin, viewportSettings.zoomMax));
	const float _high = std::max(_low, std::max(viewportSettings.zoomMin, viewportSettings.zoomMax));
	const float _clamped = std::clamp(_zoom, _low, _high);
	return viewportSettings.pixelPerfect ? std::clamp(PixelZoom(_clamped, 0), _low, _high) : _clamped;
}

void EditorLayer::CancelPan()
{
	panButton = 0;
	panTranslation = {};
	panVelocity = {};
	throwingCamera = false;
}

void EditorLayer::Pan(VekaContext*, const VekaDragValue* _drag, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing || _editor.gizmoDrag || !_editor.context.cameraReady || _editor.pictureBounds.size.x < 1.f
		|| (_drag->button == VEKA_BUTTON_PRIMARY && !_editor.panWithPrimary)) return;
	if (_editor.panButton == 0)
	{
		_editor.CancelPan();
		_editor.glidingCamera = false;
		_editor.panButton = _drag->button;
	}
	if (_editor.panButton != _drag->button) return;

	const float _pixelsPerPoint = static_cast<float>(_editor.window.getSize().x) / _editor.pictureBounds.size.x;
	const float _worldPerPoint = _pixelsPerPoint / _editor.context.cameraZoom;
	const sf::Vector2f _translation{ _drag->translation_x, _drag->translation_y };
	const sf::Vector2f _delta = (_editor.panTranslation - _translation) * _worldPerPoint;
	_editor.context.cameraCenter = _editor.context.cameraCenter + FVector2(_delta.x, _delta.y);
	if (_editor.glidingCamera)
	{
		_editor.goalCenter += _delta;
		if (_editor.zoomAnchor) *_editor.zoomAnchor += _delta;
	}
	_editor.panTranslation = _translation;
	_editor.panVelocity = sf::Vector2f(-_drag->velocity_x, -_drag->velocity_y) * _worldPerPoint;
	_editor.viewportChanged = true;
}

void EditorLayer::EndPan(VekaContext*, const VekaDragValue* _drag, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.panButton != _drag->button) return;
	_editor.panButton = 0;
	_editor.throwingCamera = _editor.editorSettings.throwCamera
		&& _editor.panVelocity.length() * _editor.context.cameraZoom > 150.f;
}

void EditorLayer::AimCamera(sf::Vector2f _center, float _zoom)
{
	throwingCamera = false;
	goalCenter = _center;
	goalZoom = ClampZoom(_zoom);
	zoomAnchor.reset();
	glidingCamera = editorSettings.smoothCamera && viewportSettings.animations;
	if (!glidingCamera)
	{
		context.cameraCenter = FVector2(goalCenter.x, goalCenter.y);
		context.cameraZoom = goalZoom;
	}
	viewportChanged = true;
}

void EditorLayer::Wheel(VekaContext*, float _x, float _y, float, float _dy, std::uint32_t, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing || _editor.gizmoDrag || !_editor.context.cameraReady || _editor.pictureBounds.size.x < 1.f || _dy == 0.f) return;
	const float _pixelsPerPoint = static_cast<float>(_editor.window.getSize().x) / _editor.pictureBounds.size.x;
	const sf::Vector2f _offset = (sf::Vector2f(_x, _y) - _editor.pictureBounds.size * 0.5f) * _pixelsPerPoint;
	const float _zoom = _editor.context.cameraZoom;
	const sf::Vector2f _world = Center(_editor.context) + _offset / _zoom;
	const float _from = _editor.glidingCamera ? _editor.goalZoom : _zoom;
	const float _desired = _editor.viewportSettings.pixelPerfect ? PixelZoom(_from, _dy < 0.f ? 1 : -1)
		: _from * std::pow(_editor.viewportSettings.zoomStep, -_dy / 60.f);
	const float _next = _editor.ClampZoom(_desired);
	_editor.AimCamera(_world - _offset / _next, _next);
	if (_editor.glidingCamera)
	{
		_editor.zoomAnchor = _world;
		_editor.zoomOffset = _offset;
	}
}

void EditorLayer::ResetCamera(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.AimCamera(sf::Vector2f(_editor.window.getSize()) * 0.5f, 1.f);
}

void EditorLayer::ResetZoom(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.AimCamera(Center(_editor.context), 1.f);
}

bool EditorLayer::HandleCameraShortcut(const sf::Event::KeyPressed& _key)
{
	if (!viewportPointer || !context.cameraReady || context.playing || gizmoDrag || panButton || _key.alt || _key.shift || _key.system
		|| (veka_host_wants(host) & VEKA_TAKEN_TEXT) || veka_state_get_bool(nullptr, bookmarkRenameOpen)
		|| veka_state_get_bool(nullptr, zoomOpen) || veka_state_get_bool(nullptr, resolutionControls.popover)
		|| veka_state_get_bool(nullptr, overlaysOpen)) return false;
	using Key = sf::Keyboard::Key;
	if (_key.code >= Key::Num1 && _key.code <= Key::Num9)
	{
		const int _index = static_cast<int>(_key.code) - static_cast<int>(Key::Num1);
		if (_key.control) SetBookmark(nullptr, &bookmarkSlots[_index]);
		else if (bookmarks[_index]) GoToBookmark(nullptr, &bookmarkSlots[_index]);
		else return false;
		return true;
	}
	if (_key.control && _key.code == Key::Num0)
	{
		ResetZoom(nullptr, this);
		return true;
	}
	if (_key.control) return false;
	switch (_key.code)
	{
	case Key::F: FocusViewport(nullptr, this); return true;
	case Key::Home: FrameScene(nullptr, this); return true;
	case Key::I: ToggleIsolation(nullptr, this); return true;
	case Key::M: ToggleMeasureTool(nullptr, this); return true;
	// The SDK treats a leading period as a key-name prefix. Read the literal key from the host.
	case Key::Period: CycleBookmark(1); return true;
	case Key::Comma: CycleBookmark(-1); return true;
	default: return false;
	}
}

VekaElement* EditorLayer::BuildZoomControls()
{
	const auto _toggle = [](VekaContext* _cx, void* _user)
	{
		auto& _editor = *static_cast<EditorLayer*>(_user);
		const bool _show = !veka_state_get_bool(_cx, _editor.zoomOpen);
		if (_show) veka_state_set_number(_cx, _editor.zoomValue, _editor.context.cameraZoom * 100.0);
		veka_state_set_bool(_cx, _editor.zoomOpen, _show);
	};
	const std::string _label = std::to_string(static_cast<int>(std::lround(context.cameraZoom * 100.f))) + "%";
	auto* _button = veka_help(veka_button(_label.c_str(), _toggle, this), "Choose a preset or enter the editor camera zoom in percent.");
	if (!veka_state_get_bool(nullptr, zoomOpen)) return veka_popover(_button, zoomOpen, veka_spacer());

	const auto _preset = [&]<int Percent>(const char* _label)
	{
		return veka_button(_label, [](VekaContext* _cx, void* _user)
		{
			auto& _editor = *static_cast<EditorLayer*>(_user);
			_editor.AimCamera(Center(_editor.context), Percent / 100.f);
			veka_state_set_bool(_cx, _editor.zoomOpen, false);
		}, this);
	};
	VekaElement* _presets[]{ _preset.operator()<25>("25%"), _preset.operator()<50>("50%"),
		_preset.operator()<100>("100%"), _preset.operator()<200>("200%"), _preset.operator()<400>("400%") };
	const auto _submit = [](VekaContext* _cx, void* _user)
	{
		auto& _editor = *static_cast<EditorLayer*>(_user);
		const double _value = veka_state_get_number(_cx, _editor.zoomValue);
		if (std::isfinite(_value) && _value > 0) _editor.AimCamera(Center(_editor.context), static_cast<float>(_value / 100.));
		veka_state_set_bool(_cx, _editor.zoomOpen, false);
	};
	VekaNumberFormat _format = veka_number_format();
	_format.has_range = true;
	_format.min = std::max(0.01f, std::min(viewportSettings.zoomMin, viewportSettings.zoomMax)) * 100.0;
	_format.max = std::max<double>(_format.min, std::max(viewportSettings.zoomMin, viewportSettings.zoomMax) * 100.0);
	auto* _field = veka_help(veka_on_submit(veka_number_field("Zoom", zoomValue, &_format), _submit, this),
		"Enter the editor camera zoom in percent, then press Enter or Apply.");
	VekaElement* _entry[]{ veka_text("Zoom (%)"), veka_spacer(), veka_frame(_field, 78.f, -1.f), veka_button("Apply", _submit, this) };
	const auto _frame = [&]<bool Selection>(const char* _label)
	{
		return veka_button(_label, [](VekaContext* _cx, void* _user)
		{
			auto& _editor = *static_cast<EditorLayer*>(_user);
			_editor.FrameActors(Selection);
			veka_state_set_bool(_cx, _editor.zoomOpen, false);
		}, this);
	};
	VekaElement* _framing[]{ veka_help(veka_disabled(_frame.operator()<true>("Focus Selection"), !context.selected),
		"Frame the selected actors and their children."), _frame.operator()<false>("Frame Scene") };
	VekaElement* _parts[]{ veka_hstack(4.f, _presets, std::size(_presets)), veka_divider(),
		veka_hstack(6.f, _entry, std::size(_entry)), veka_divider(), veka_hstack(6.f, _framing, std::size(_framing)) };
	return veka_popover(_button, zoomOpen, veka_padding(veka_vstack(6.f, _parts, std::size(_parts)), 10.f));
}

void EditorLayer::UpdateCamera()
{
	Level* _level = context.GetLevel();
	if (!_level) return;
	if (context.stepFrame)
	{
		context.stepFrame = false;
		engine.SetGamePaused(true);
		viewportChanged = true;
	}
	if (context.playing)
	{
		_level->GetCameraManager().ClearViewOverride();
		return;
	}

	const sf::Vector2f _size(window.getSize());
	if (!context.cameraReady && _size.x > 0.f && _size.y > 0.f)
	{
		context.cameraCenter = FVector2(_size.x * 0.5f, _size.y * 0.5f);
		context.cameraZoom = ClampZoom(1.f);
		context.cameraReady = true;
	}
	const float _dt = std::clamp(_level->GetTimerManager().GetElapsedTime(), 0.f, 0.1f);
	if (throwingCamera)
	{
		const sf::Vector2f _step = panVelocity * _dt;
		context.cameraCenter = context.cameraCenter + FVector2(_step.x, _step.y);
		panVelocity *= std::exp(-viewportSettings.throwFriction * _dt);
		throwingCamera = panVelocity.length() * context.cameraZoom >= 5.f;
		viewportChanged = true;
	}
	if (glidingCamera)
	{
		const float _t = 1.f - std::exp(-viewportSettings.cameraSharpness * _dt);
		float _zoom = std::exp(std::lerp(std::log(context.cameraZoom), std::log(goalZoom), _t));
		sf::Vector2f _center = zoomAnchor ? *zoomAnchor - zoomOffset / _zoom : Center(context) + (goalCenter - Center(context)) * _t;
		if (std::abs(std::log(_zoom / goalZoom)) < 0.002f && (goalCenter - _center).lengthSquared() * _zoom * _zoom < 0.25f)
		{
			_zoom = goalZoom;
			_center = goalCenter;
			glidingCamera = false;
		}
		context.cameraZoom = _zoom;
		context.cameraCenter = FVector2(_center.x, _center.y);
		viewportChanged = true;
	}
	if (context.cameraReady) _level->GetCameraManager().SetViewOverride(context.GetCameraView(_size));
}
