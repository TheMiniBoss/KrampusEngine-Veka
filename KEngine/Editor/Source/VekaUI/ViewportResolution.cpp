#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "Components/CameraComponent.h"
#include "Managers/LevelManager.h"

#include <format>

using namespace Krampus;

namespace
{
	constexpr sf::Vector2f sizes[]{ { 640.f, 360.f }, { 1280.f, 720.f }, { 1920.f, 1080.f }, { 2560.f, 1440.f }, { 3840.f, 2160.f } };
	constexpr float ratios[]{ 16.f / 9.f, 16.f / 10.f, 4.f / 3.f, 21.f / 9.f, 9.f / 16.f };
	constexpr const char* presets[]{ "640 × 360", "1280 × 720", "1920 × 1080", "2560 × 1440", "3840 × 2160",
		"16:9", "16:10", "4:3", "21:9", "9:16", "Custom" };
	constexpr int customPreset = static_cast<int>(std::size(presets)) - 1;
	constexpr int minDimension = 16;
	constexpr int maxDimension = 8192;
	static_assert(std::size(sizes) + std::size(ratios) == customPreset);

	int ReadInt(VekaState* _state, int _min, int _max)
	{
		return static_cast<int>(std::clamp<std::int64_t>(veka_state_get_int(nullptr, _state), _min, _max));
	}
}

void EditorLayer::SetupResolutionControls(VekaContext* _context)
{
	resolutionControls.popover = veka_state_new_bool(_context, false);
	resolutionControls.show = veka_state_new_bool(_context, viewportSettings.showResolution);
	resolutionControls.preset = veka_state_new_int(_context, std::clamp(viewportSettings.resolutionPreset, 0, customPreset));
	resolutionControls.width = veka_state_new_int(_context, std::clamp(viewportSettings.customWidth, minDimension, maxDimension));
	resolutionControls.height = veka_state_new_int(_context, std::clamp(viewportSettings.customHeight, minDimension, maxDimension));
	resolutionControls.safeArea = veka_state_new_bool(_context, viewportSettings.showSafeArea);
	resolutionControls.camera = veka_state_new_int(_context, 0);
}

void EditorLayer::UpdateResolutionSettings()
{
	const int _preset = ReadInt(resolutionControls.preset, 0, customPreset);
	const int _width = ReadInt(resolutionControls.width, minDimension, maxDimension);
	const int _height = ReadInt(resolutionControls.height, minDimension, maxDimension);
	const bool _safeArea = veka_state_get_bool(nullptr, resolutionControls.safeArea);
	const bool _enabled = veka_state_get_bool(nullptr, resolutionControls.show);
	// Choosing a preset also enables the frame, as on the original Viewport.
	const bool _show = _enabled || _preset != viewportSettings.resolutionPreset;
	if (_enabled != _show) veka_state_set_bool(nullptr, resolutionControls.show, _show);
	if (_show == viewportSettings.showResolution && _preset == viewportSettings.resolutionPreset
		&& _width == viewportSettings.customWidth && _height == viewportSettings.customHeight && _safeArea == viewportSettings.showSafeArea) return;
	viewportSettings.showResolution = _show;
	viewportSettings.resolutionPreset = _preset;
	viewportSettings.customWidth = _width;
	viewportSettings.customHeight = _height;
	viewportSettings.showSafeArea = _safeArea;
	EngineSettings::SaveSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings });
	viewportChanged = true;
}

void EditorLayer::ToggleResolutionControls(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	VekaState* _popover = _editor.resolutionControls.popover;
	veka_state_set_bool(_context, _popover, !veka_state_get_bool(_context, _popover));
}

std::vector<const CameraComponent*> EditorLayer::ResolutionCameras() const
{
	std::vector<const CameraComponent*> _cameras;
	if (Level* _level = context.GetLevel())
		for (const auto& _actor : _level->GetActorManager().GetActors())
			if (const auto* _camera = _actor->GetComponent<CameraComponent>(); _camera && _camera->GetView() && !_actor->IsPendingDestroy())
				_cameras.push_back(_camera);
	return _cameras;
}

VekaElement* EditorLayer::BuildResolutionControls()
{
	auto* _button = veka_help(veka_button("Resolution", ToggleResolutionControls, this),
		"Preview the frame a scene camera sees at a particular size or aspect ratio.");
	if (!veka_state_get_bool(nullptr, resolutionControls.popover)) return veka_popover(_button, resolutionControls.popover, veka_spacer());
	std::vector<VekaElement*> _items;
	_items.push_back(veka_help(veka_toggle("Show frame", resolutionControls.show), "Show the game frame and darken everything outside it."));
	_items.push_back(veka_help(veka_picker("Preset", resolutionControls.preset, presets, std::size(presets), VEKA_PICKER_STYLE_MENU),
		"Choose a pixel size or an aspect ratio. Aspect-ratio presets use the current window height."));
	if (veka_state_get_int(nullptr, resolutionControls.preset) == customPreset)
	{
		VekaNumberFormat _format = veka_number_format();
		_format.has_range = true;
		_format.min = minDimension;
		_format.max = maxDimension;
		const auto _field = [&](const char* _label, const char* _tip, VekaState* _state)
		{
			VekaElement* _parts[]{ veka_text(_label), veka_spacer(), veka_frame(veka_int_field(nullptr, _state, &_format), 88.f, -1.f) };
			return veka_help(veka_hstack(8.f, _parts, std::size(_parts)), _tip);
		};
		_items.push_back(_field("Width", "Width of the custom resolution in pixels.", resolutionControls.width));
		_items.push_back(_field("Height", "Height of the custom resolution in pixels.", resolutionControls.height));
	}
	_items.push_back(veka_help(veka_toggle("Safe area", resolutionControls.safeArea), "Mark the central 90% of the frame to help place HUD elements."));
	if (const auto _cameras = ResolutionCameras(); !_cameras.empty())
	{
		std::vector<std::string> _labels;
		_labels.reserve(_cameras.size());
		for (const auto* _camera : _cameras) _labels.push_back(_camera->GetOwner()->GetName());
		std::vector<const char*> _names;
		_names.reserve(_labels.size());
		for (const auto& _label : _labels) _names.push_back(_label.c_str());
		_items.push_back(veka_help(veka_picker("Camera", resolutionControls.camera, _names.data(), _names.size(), VEKA_PICKER_STYLE_MENU),
			"Choose the camera that defines the preview frame."));
	}
	else _items.push_back(veka_text("No camera in this scene"));
	return veka_popover(_button, resolutionControls.popover,
		veka_frame(veka_padding(veka_vstack(6.f, _items.data(), _items.size()), 10.f), 260.f, -1.f));
}

std::optional<EditorLayer::ResolutionFrame> EditorLayer::GetResolutionFrame() const
{
	if (context.playing || !viewportSettings.showResolution) return std::nullopt;
	const auto _cameras = ResolutionCameras();
	const sf::Vector2u _window = window.getSize();
	if (_cameras.empty() || _window.x == 0 || _window.y == 0) return std::nullopt;
	const auto* _camera = _cameras[ReadInt(resolutionControls.camera, 0, static_cast<int>(_cameras.size() - 1))];
	const sf::View& _view = *_camera->GetView();
	const int _preset = std::clamp(viewportSettings.resolutionPreset, 0, customPreset);
	sf::Vector2f _pixels{ static_cast<float>(viewportSettings.customWidth), static_cast<float>(viewportSettings.customHeight) };
	if (_preset < static_cast<int>(std::size(sizes))) _pixels = sizes[_preset];
	else if (_preset < customPreset)
	{
		const float _height = static_cast<float>(_window.y);
		_pixels = { _height * ratios[_preset - std::size(sizes)], _height };
	}
	const sf::Vector2f _extent = _pixels * (_view.getSize().x / static_cast<float>(_window.x));
	if (!std::isfinite(_extent.x) || !std::isfinite(_extent.y) || _extent.x <= 0.f || _extent.y <= 0.f) return std::nullopt;
	return ResolutionFrame{ { _view.getCenter() - _extent * 0.5f, _extent }, _pixels, _camera };
}

void EditorLayer::DrawResolutionFrame(VekaCanvasCtx* _canvas, float _width, float _height) const
{
	const auto _frame = GetResolutionFrame();
	if (!_frame || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return;
	const sf::Vector2f _low = ViewportScreenPoint(FVector2(_frame->world.position));
	const sf::Vector2f _high = ViewportScreenPoint(FVector2(_frame->world.position + _frame->world.size));
	const sf::Vector2f _size = _high - _low;
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	const Path _outer(veka_path_rect(0.f, 0.f, _width, _height), veka_path_free);
	const Path _inner(veka_path_rect(_low.x, _low.y, _size.x, _size.y), veka_path_free);
	veka_path_append(_outer.get(), _inner.get());
	veka_canvas_fill(_canvas, _outer.get(), { 0.f, 0.f, 0.f, 0.55f }, VEKA_FILL_RULE_EVEN_ODD);
	const VekaColor _accent{ 0.3f, 0.8f, 0.5f, 1.f };
	const VekaStrokeStyle _border = veka_stroke_style(2.f);
	veka_canvas_stroke(_canvas, _inner.get(), _accent, &_border);
	if (viewportSettings.showSafeArea)
	{
		const sf::Vector2f _inset = _low + _size * 0.05f;
		const Path _safe(veka_path_rect(_inset.x, _inset.y, _size.x * 0.90f, _size.y * 0.90f), veka_path_free);
		const VekaStrokeStyle _guide = veka_stroke_style(1.f);
		veka_canvas_stroke(_canvas, _safe.get(), { 1.f, 1.f, 1.f, 0.35f }, &_guide);
	}
	const std::string _caption = std::format("{:.0f} × {:.0f} · {}", _frame->pixels.x, _frame->pixels.y, _frame->camera->GetOwner()->GetName());
	float _labelWidth = 0.f, _labelHeight = 0.f;
	veka_canvas_measure_text(_canvas, _caption.c_str(), &_labelWidth, &_labelHeight);
	const float _x = std::clamp(_low.x + 6.f, 6.f, std::max(6.f, _width - _labelWidth - 6.f));
	const float _y = std::clamp(_low.y + 6.f, 6.f, std::max(6.f, _height - _labelHeight - 6.f));
	const Path _label(veka_path_rounded_rect(_x - 3.f, _y - 2.f, _labelWidth + 6.f, _labelHeight + 4.f, 3.f), veka_path_free);
	veka_canvas_fill(_canvas, _label.get(), { 0.06f, 0.07f, 0.08f, 0.87f }, VEKA_FILL_RULE_NON_ZERO);
	veka_canvas_text_styled(_canvas, _caption.c_str(), _x, _y, 0.f, _accent);
}
