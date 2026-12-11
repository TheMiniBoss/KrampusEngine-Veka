#include "EditorLayer.h"

#include <format>
#include <memory>

using namespace Krampus;

namespace
{
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;

	void Line(VekaPath* _path, float _x, float _y, float _endX, float _endY)
	{
		veka_path_move_to(_path, _x, _y);
		veka_path_line_to(_path, _endX, _endY);
	}

	void Stroke(VekaCanvasCtx* _canvas, const VekaPath* _path, VekaColor _color, float _width)
	{
		const VekaStrokeStyle _style = veka_stroke_style(_width);
		veka_canvas_stroke(_canvas, _path, _color, &_style);
	}
}

void EditorLayer::DrawViewportGuides(VekaCanvasCtx* _canvas, float _width, float _height, void* _user)
{
	const auto& _editor = *static_cast<EditorLayer*>(_user);
	const auto& _context = _editor.context;
	const auto& _settings = _editor.viewportSettings;
	if (_width < 2.f || _height < 2.f) return;
	veka_canvas_clip(_canvas, 0.f, 0.f, _width, _height);

	if (_context.playing)
	{
		const bool _paused = _editor.engine.IsGamePaused();
		const VekaColor _modeColor = _paused ? VekaColor{ 0.96f, 0.69f, 0.28f, 1.f } : VekaColor{ 0.3f, 0.8f, 0.5f, 1.f };
		const Path _border(veka_path_rect(1.5f, 1.5f, _width - 3.f, _height - 3.f), veka_path_free);
		Stroke(_canvas, _border.get(), _modeColor, 3.f);
		const char* _label = _paused ? "Paused" : "Playing";
		float _textWidth = 0.f;
		veka_canvas_measure_text(_canvas, _label, &_textWidth, nullptr);
		veka_canvas_text_styled(_canvas, _label, (_width - _textWidth) * 0.5f, 8.f, 0.f, _modeColor);
		return;
	}
	if (!_context.cameraReady) return;

	const auto _windowWidth = static_cast<float>(_editor.window.getSize().x);
	if (_windowWidth < 1.f) return;
	const double _perUnit = _context.cameraZoom * _width / _windowWidth;
	const double _base = std::max(_editor.editorSettings.gridSize, 1);
	double _step = _base;
	bool _grid = _editor.editorSettings.showGrid;
	if (_settings.gridAdaptive)
		while (_step * _perUnit < 8.0) _step *= 4.0;
	else if (_step * _perUnit < 4.0) _grid = false;

	const sf::Vector2f _origin{ _width * 0.5f - static_cast<float>(_context.cameraCenter.x * _perUnit),
		_height * 0.5f - static_cast<float>(_context.cameraCenter.y * _perUnit) };
	const auto _lines = [&](double _spacing, bool _adaptive, bool _pixel)
	{
		const Path _regular(veka_path_new(), veka_path_free);
		const Path _major(veka_path_new(), veka_path_free);
		const Path _fine(veka_path_new(), veka_path_free);
		const double _majorStep = _base * std::max(_settings.gridMajorEvery, 2);
		const double _points = _spacing * _perUnit;
		const auto _axis = [&](double _extent, double _offset, bool _vertical)
		{
			const auto _first = static_cast<long long>(std::ceil(-_offset / _points));
			const auto _last = static_cast<long long>(std::floor((_extent - _offset) / _points));
			for (auto _i = _first; _i <= _last; ++_i)
			{
				if (_i == 0 && _settings.showAxes) continue;
				const auto _pos = static_cast<float>(_offset + static_cast<double>(_i) * _points);
				const bool _strong = !_pixel && _majorStep > _spacing * 4.0
					&& std::fmod(std::abs(static_cast<double>(_i) * _spacing), _majorStep) < 0.5;
				VekaPath* _path = _strong ? _major.get() : (_adaptive && _i % 4 != 0 ? _fine.get() : _regular.get());
				if (_vertical) Line(_path, _pos, 0.f, _pos, _height);
				else Line(_path, 0.f, _pos, _width, _pos);
			}
		};
		_axis(_width, _origin.x, true);
		_axis(_height, _origin.y, false);
		const float _alpha = _pixel ? 0.042f : 0.07f;
		Stroke(_canvas, _regular.get(), { 1.f, 1.f, 1.f, _alpha }, 1.f);
		if (!_pixel) Stroke(_canvas, _major.get(), { 1.f, 1.f, 1.f, 0.14f }, 1.f);
		if (_adaptive)
			Stroke(_canvas, _fine.get(), { 1.f, 1.f, 1.f, _alpha * static_cast<float>(std::clamp((_points - 8.0) / 16.0, 0.0, 1.0)) }, 1.f);
	};
	if (_settings.pixelPerfect && _settings.pixelGrid && _perUnit >= 8.0) _lines(1.0, false, true);
	if (_grid) _lines(_step, _settings.gridAdaptive, false);

	if (_settings.showAxes)
	{
		const Path _xAxis(veka_path_new(), veka_path_free);
		const Path _yAxis(veka_path_new(), veka_path_free);
		Line(_xAxis.get(), 0.f, _origin.y, _width, _origin.y);
		Line(_yAxis.get(), _origin.x, 0.f, _origin.x, _height);
		Stroke(_canvas, _xAxis.get(), { 0.94f, 0.34f, 0.35f, 0.56f }, 1.5f);
		Stroke(_canvas, _yAxis.get(), { 0.36f, 0.8f, 0.44f, 0.56f }, 1.5f);
		if (_origin.x >= 0.f && _origin.y >= 0.f && _origin.x < _width && _origin.y < _height)
		{
			const Path _circle(veka_path_circle(_origin.x, _origin.y, 5.f), veka_path_free);
			Stroke(_canvas, _circle.get(), { 1.f, 1.f, 1.f, 0.59f }, 1.5f);
			veka_canvas_text_styled(_canvas, "0,0", _origin.x + 6.f, _origin.y + 3.f, 0.f, { 1.f, 1.f, 1.f, 0.43f });
		}
	}
	_editor.DrawResolutionFrame(_canvas, _width, _height);
	const auto _visible = _editor.DrawWorldOverlays(_canvas, static_cast<float>(_perUnit));
	_editor.DrawViewportSelection(_canvas);
	_editor.DrawHudSelection(_canvas);
	_editor.DrawBillboards(_canvas);
	_editor.DrawSelectionDistances(_canvas);
	_editor.DrawGizmo(_canvas);
	if (_editor.measureTool) _editor.DrawMeasurements(_canvas, _width, _height);
	_editor.DrawAssetPreview(_canvas, _width, _height);
	const auto _caption = [&](const std::string& _text, bool _topRight)
	{
		float _textWidth = 0.f, _textHeight = 0.f;
		veka_canvas_measure_text(_canvas, _text.c_str(), &_textWidth, &_textHeight);
		if (_textWidth + 20.f > _width || _textHeight + 14.f > _height) return false;
		const float _x = _topRight ? _width - _textWidth - 15.f : 5.f;
		const float _y = _topRight ? 5.f : _height - _textHeight - 9.f;
		const Path _background(veka_path_rounded_rect(_x, _y, _textWidth + 10.f, _textHeight + 4.f, 3.f), veka_path_free);
		veka_canvas_fill(_canvas, _background.get(), { 0.06f, 0.07f, 0.08f, 0.82f }, VEKA_FILL_RULE_NON_ZERO);
		veka_canvas_text(_canvas, _text.c_str(), _x + 5.f, _y + 2.f);
		return true;
	};
	if (_settings.showStats)
		_caption(std::format("{} fps   Viewport {:.2f} ms   {} visible   {} selected",
			_editor.fps, _editor.viewportMilliseconds, _visible, _context.selection.size()), true);
	if (_settings.showHints && !_editor.measureTool && !_editor.hudEditing)
	{
		std::string _coordinates;
		if (_editor.viewportPointer && sf::FloatRect({ 0.f, 0.f }, { _width, _height }).contains(*_editor.viewportPointer))
		{
			const sf::Vector2f _world = (*_editor.viewportPointer - _origin) / static_cast<float>(_perUnit);
			_coordinates = std::format("X {:.0f}  Y {:.0f}", _world.x, _world.y);
		}
		std::string _hint = _settings.panWithSpace ? "Right drag or Space+drag to pan" : "Right or middle drag to pan";
		_hint += "   Wheel to zoom   F to focus   Right click for menu   Alt+drag to duplicate   Alt for distances";
		if (!_coordinates.empty()) _hint += "   " + _coordinates;
		if (!_caption(_hint, false))
		{
			_hint = "Right drag to pan   Wheel to zoom   F to focus   Alt for distances";
			if (!_coordinates.empty()) _hint += "   " + _coordinates;
			if (!_caption(_hint, false) && !_coordinates.empty()) _caption(_coordinates, false);
		}
	}
}
