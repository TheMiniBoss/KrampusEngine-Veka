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
