#include "ProfilerPanel.h"
#include "EditorContext.h"
#include "Utilities/Debug/Profiler.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <sstream>
#include <utility>

using namespace Krampus;

namespace
{
	constexpr float frameBudget = 1000.f / 60.f;
	constexpr VekaColor chartColor{ 0.30f, 0.73f, 0.94f, 1.f };
	const auto columnSettingsPath = EDITOR_DATA_DIRECTORY / "VekaProfiler.cfg";
	constexpr std::array<float, 5> minimumWidths{ 100.f, 72.f, 70.f, 48.f, 100.f };
	constexpr float maxColumnWidth = 1000.f;

	float ColumnSize(float _value, float _minimum, float _maximum, float _fallback)
	{
		return std::isfinite(_value) ? std::clamp(_value, _minimum, _maximum) : _fallback;
	}

	VekaElement* Muted(const char* _text)
	{
		return veka_foreground(veka_text(_text), { 0.65f, 0.68f, 0.74f, 1.f });
	}

	VekaElement* Fill(VekaElement* _content, bool _height)
	{
		const double _unbounded = std::numeric_limits<double>::infinity();
		const VekaParam _frame[]{
			{ "idealWidth", veka_number(0.0) }, { "maxWidth", veka_number(_unbounded) },
			{ "alignment", veka_string("leading") },
			{ "idealHeight", veka_number(0.0) }, { "maxHeight", veka_number(_unbounded) },
		};
		return veka_modifier(_content, "frame", _frame, _height ? std::size(_frame) : 3);
	}
}

void ProfilerPanel::LoadSettings()
{
	EngineSettings::LoadSections(columnSettingsPath, { &columns });
}

void ProfilerPanel::Setup(VekaContext* _context)
{
	pause = veka_state_new_bool(_context, Profiler::paused);
	frames = veka_state_new_number(_context, 60.0);
}

void ProfilerPanel::ApplyControls()
{
	if (pause) Profiler::paused = veka_state_get_bool(nullptr, pause);
}

bool ProfilerPanel::PanelIsSelected(std::string_view _layout)
{
	// In the Dock serialization, '*' marks the visible tab. Unmarked groups show the first tab.
	std::istringstream _lines{ std::string(_layout) };
	for (std::string _line; std::getline(_lines, _line);)
	{
		std::istringstream _tokens(_line);
		std::string _kind;
		_tokens >> _kind;
		if (_kind == "float")
		{
			std::string _id;
			_tokens >> _id;
			if (_id == "profiler") return true;
			continue;
		}
		if (_kind != "overlay" && _kind != "tabs") _tokens >> _kind;
		if (_kind != "overlay" && _kind != "tabs") continue;
		std::string _first;
		_tokens >> _first;
		if (_first == "profiler*") return true;
		bool _marked = _first.ends_with('*');
		for (std::string _tab; _tokens >> _tab;)
		{
			if (_tab == "profiler*") return true;
			_marked |= _tab.ends_with('*');
		}
		if (!_marked && _first == "profiler") return true;
	}
	return false;
}

bool ProfilerPanel::Update(const char* _layout, bool _immersive, bool _playing)
{
	ApplyControls();
	const bool _resized = std::exchange(sizesChanged, false);
	const bool _relayout = std::exchange(tableWidthChanged, false) || _resized;
	if (_resized) EngineSettings::SaveSections(columnSettingsPath, { &columns });
	if (_layout && lastLayout != _layout)
	{
		lastLayout = _layout;
		selected = PanelIsSelected(lastLayout);
	}
	if (!frames || !selected || _immersive) return _relayout;

	const double _value = veka_state_get_number(nullptr, frames);
	const auto _requested = std::isfinite(_value)
		? static_cast<std::int64_t>(std::clamp(_value, 1.0, static_cast<double>(Profiler::HISTORY))) : 60;
	const int _last = Profiler::GetLastFrame();
	const auto& _history = Profiler::GetFrameTimes();
	const bool _cleared = std::exchange(clearRequested, false);
	if (view && !_cleared && view->requestedFrames == _requested && view->playing == _playing
		&& view->latestFrame == _last && view->latestTime == _history[_last]) return _relayout;

	previousView = std::move(view);
	view = std::make_unique<View>();
	view->requestedFrames = _requested;
	view->playing = _playing;
	view->latestFrame = _last;
	view->latestTime = _history[_last];
	if (_cleared) return true;

	const auto _available = std::ranges::count_if(_history, [](float _sample) { return _sample > 0.f; });
	const auto _samples = static_cast<int>(std::min<std::int64_t>(_requested, _available));
	if (!_samples) return true;
	view->average = Profiler::Average(_history, _samples);
	view->peak = Profiler::Highest(_history, _samples);
	view->frameTimes.reserve(_samples);
	for (int _age = _samples - 1; _age >= 0; --_age)
		view->frameTimes.push_back(_history[(_last - _age + Profiler::HISTORY) % Profiler::HISTORY]);
	for (const auto& _section : Profiler::GetSections())
	{
		const float _average = Profiler::Average(_section.history, _samples);
		view->rows.push_back({ _section.name, _section.depth, _average, Profiler::Highest(_section.history, _samples),
			_section.calls, view->average > 0.f ? _average / view->average : 0.f });
	}
	return true;
}

void ProfilerPanel::Clear(VekaContext*, void* _user)
{
	Profiler::Clear();
	static_cast<ProfilerPanel*>(_user)->clearRequested = true;
}

void ProfilerPanel::ResizeColumns(VekaContext*, const VekaTableColumnSize* _sizes, std::size_t _count, void* _user)
{
	if (_count != minimumWidths.size()) return;
	auto& _panel = *static_cast<ProfilerPanel*>(_user);
	auto& _columns = _panel.columns;
	_columns.partWeight = ColumnSize(_sizes[0].weight, 0.01f, 1000.f, _columns.partWeight);
	_columns.averageWidth = ColumnSize(_sizes[1].width, minimumWidths[1], maxColumnWidth, _columns.averageWidth);
	_columns.peakWidth = ColumnSize(_sizes[2].width, minimumWidths[2], maxColumnWidth, _columns.peakWidth);
	_columns.callsWidth = ColumnSize(_sizes[3].width, minimumWidths[3], maxColumnWidth, _columns.callsWidth);
	_columns.shareWeight = ColumnSize(_sizes[4].weight, 0.01f, 1000.f, _columns.shareWeight);
	_panel.sizesChanged = true;
}

void ProfilerPanel::MeasureTable(VekaContext*, float, float, float _width, float, void* _user)
{
	auto& _panel = *static_cast<ProfilerPanel*>(_user);
	if (std::abs(_width - _panel.tableWidth) < .5f) return;
	_panel.tableWidth = _width;
	_panel.tableWidthChanged = true;
}

void ProfilerPanel::DrawShare(VekaCanvasCtx* _canvas, float _width, float _height, void* _user)
{
	const auto& _row = *static_cast<Row*>(_user);
	const auto _bar = [&](float _length, VekaColor _ink)
	{
		if (_length <= 0.f || _height <= 0.f) return;
		auto* _path = veka_path_rounded_rect(0.f, 0.f, _length, _height, std::min({ 3.f, _length * .5f, _height * .5f }));
		veka_canvas_fill(_canvas, _path, _ink, VEKA_FILL_RULE_NON_ZERO);
		veka_path_free(_path);
	};
	_bar(_width, { 0.21f, 0.24f, 0.28f, 1.f });
	_bar(_width * std::clamp(_row.share, 0.f, 1.f), chartColor);
}

VekaElement* ProfilerPanel::BuildCell(VekaContext*, std::size_t _row, std::size_t _column, void* _user)
{
	auto& _data = *static_cast<View*>(_user);
	if (_row >= _data.rows.size()) return veka_spacer();
	auto& _sample = _data.rows[_row];
	switch (_column)
	{
	case 0:
	{
		VekaElement* _parts[]{ veka_frame(veka_spacer(), 12.f * _sample.depth, 0.f), veka_text(_sample.name.c_str()) };
		return veka_help(veka_hstack(0.f, _parts, std::size(_parts)), _sample.name.c_str());
	}
	case 1: return veka_help(veka_text(std::format("{:.3f}", _sample.average).c_str()), "Mean duration over the selected frames, in milliseconds.");
	case 2: return veka_help(veka_text(std::format("{:.3f}", _sample.peak).c_str()), "Longest duration in the selected frames, in milliseconds.");
	case 3: return veka_help(veka_text(std::to_string(_sample.calls).c_str()), "Number of calls in the last captured frame.");
	case 4:
	{
		const auto _tip = std::format("{:.1f}% of the mean frame duration. Nested scopes also contribute to their parent.", _sample.share * 100.f);
		return veka_help(Fill(veka_frame(veka_canvas(DrawShare, &_sample), -1.f, 9.f), false), _tip.c_str());
	}
	default: return veka_spacer();
	}
}

VekaElement* ProfilerPanel::BuildTable()
{
	const VekaTableColumn _columns[]{
		{ "Part", minimumWidths[0], 180.f, maxColumnWidth, false, ColumnSize(columns.partWeight, 0.01f, 1000.f, 2.f) },
		{ "Mean (ms)", minimumWidths[1], ColumnSize(columns.averageWidth, minimumWidths[1], maxColumnWidth, 86.f), maxColumnWidth, false, 0.f },
		{ "Peak (ms)", minimumWidths[2], ColumnSize(columns.peakWidth, minimumWidths[2], maxColumnWidth, 84.f), maxColumnWidth, false, 0.f },
		{ "Calls", minimumWidths[3], ColumnSize(columns.callsWidth, minimumWidths[3], maxColumnWidth, 64.f), maxColumnWidth, false, 0.f },
		{ "Frame share", minimumWidths[4], 150.f, maxColumnWidth, false, ColumnSize(columns.shareWeight, 0.01f, 1000.f, 1.5f) },
	};
	auto* _table = veka_table(view->rows.size(), _columns, std::size(_columns), BuildCell, nullptr, view.get(), nullptr);
	_table = veka_table_on_column_resize(_table, ResizeColumns, this);
	_table = veka_table_grid_lines(_table, true, false);
	const VekaParam _minimum[]{ { "minWidth", veka_number(tableWidth) }, { "alignment", veka_string("leading") } };
	_table = veka_modifier(_table, "frame", _minimum, std::size(_minimum));
	return veka_on_geometry_change(Fill(veka_scroll_view(VEKA_SCROLL_HORIZONTAL, _table), true), MeasureTable, this);
}

VekaElement* ProfilerPanel::Build()
{
	if (!selected) return veka_spacer();
	const auto _range = static_cast<int>(view ? view->requestedFrames : 60);
	const auto _rangeLabel = std::format("Frames: {}", _range);
	const std::string _summary = view && view->average > 0.f
		? std::format("{:.2f} ms/frame   ·   {:.0f} FPS   ·   {:.2f} ms peak", view->average, 1000.f / view->average, view->peak)
		: "Waiting for frame samples";
	const auto _pause = [this]
	{
		return veka_help(veka_frame(veka_toggle("Pause", pause), 104.f, -1.f), "Freeze the Profiler while the game keeps running.");
	};
	const auto _clear = [this]
	{
		return veka_help(veka_button("Clear", Clear, this), "Clear all recorded frame and section timings.");
	};
	const auto _frameRange = [&](float _width)
	{
		VekaElement* _controls[]{
			veka_text(_rangeLabel.c_str()),
			veka_help(veka_frame(veka_slider_exact_entry(veka_slider(frames, 1., Profiler::HISTORY, 1.), true), _width, -1.f),
				"Number of recent frames used by the chart and statistics. Click to type an exact value."),
		};
		return veka_hstack(7.f, _controls, std::size(_controls));
	};
	VekaElement* _wide[]{ _pause(), _clear(), _frameRange(145.f) };
	VekaElement* _buttons[]{ _pause(), _clear() };
	VekaElement* _compact[]{ veka_hstack(8.f, _buttons, std::size(_buttons)), _frameRange(104.f) };
	VekaElement* _variants[]{ veka_hstack(8.f, _wide, std::size(_wide)),
		veka_vstack_aligned(4.f, VEKA_ALIGNMENT_LEADING, _compact, std::size(_compact)) };
	std::vector<VekaElement*> _parts{
		Fill(veka_help(veka_font_weight(veka_text(_summary.c_str()), VEKA_WEIGHT_SEMIBOLD),
			"Frame time includes the frame limit, display and editor. The chart shows milliseconds from oldest to newest, with a reference line at 60 FPS."), false),
		Fill(veka_view_that_fits(VEKA_SCROLL_HORIZONTAL, _variants, std::size(_variants)), false),
	};
	if (view && !view->playing)
		_parts.push_back(Fill(Muted("Play to capture level updates, including actors and physics."), false));
	if (view && !view->frameTimes.empty())
	{
		auto _style = veka_chart_style();
		_style.area = true;
		_style.grid = 4;
		_style.labels = true;
		_style.has_range = true;
		_style.min = 0.f;
		_style.max = std::max(frameBudget * 1.15f, view->peak * 1.1f);
		_style.has_rule = true;
		_style.rule = frameBudget;
		_style.rule_color = { 0.82f, 0.64f, 0.36f, 1.f };
		const VekaChartSeries _series{ view->frameTimes.data(), view->frameTimes.size(), chartColor };
		auto* _chart = Fill(veka_frame(veka_chart_ex(&_series, 1, &_style, nullptr, true), -1.f, 104.f), false);
		_parts.push_back(_chart);
		_parts.push_back(BuildTable());
	}
	return Fill(veka_padding(veka_vstack_aligned(6.f, VEKA_ALIGNMENT_LEADING, _parts.data(), _parts.size()), 8.f), true);
}
