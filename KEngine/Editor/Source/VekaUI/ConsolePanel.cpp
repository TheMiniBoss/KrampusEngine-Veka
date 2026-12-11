#include "ConsolePanel.h"
#include "EditorSettings.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <set>
#include <utility>

using namespace Krampus;

namespace
{
	VekaColor ColorOf(VerbosityType _type)
	{
		switch (_type)
		{
		case VerbosityType::Display: return { 0.95f, 0.95f, 0.97f, 1.f };
		case VerbosityType::Warning: return { 1.f, 0.85f, 0.2f, 1.f };
		case VerbosityType::Error: return { 1.f, 0.35f, 0.35f, 1.f };
		case VerbosityType::Fatal: return { 1.f, 0.2f, 0.6f, 1.f };
		default: return { 0.64f, 0.66f, 0.74f, 1.f };
		}
	}

	std::string CategoryOf(std::string_view _message)
	{
		const auto _date = _message.find("] ");
		if (_date != std::string_view::npos)
		{
			const auto _severity = _message.find(": ", _date + 2);
			if (_severity != std::string_view::npos) _message.remove_prefix(_severity + 2);
		}
		const auto _colon = _message.find(':');
		if (_colon == std::string_view::npos || _colon == 0 || _colon > 24) return {};
		const auto _word = _message.substr(0, _colon);
		return _word.find_first_of(" ()[]\"'") == std::string_view::npos ? std::string(_word) : std::string{};
	}

	std::string Lowercase(std::string_view _text)
	{
		std::string _lower(_text);
		std::ranges::transform(_lower, _lower.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _lower;
	}

	std::size_t LongestLine(std::string_view _text)
	{
		std::size_t _longest = 0;
		while (!_text.empty())
		{
			const auto _break = _text.find('\n');
			_longest = std::max(_longest, std::min(_break, _text.size()));
			if (_break == std::string_view::npos) break;
			_text.remove_prefix(_break + 1);
		}
		return _longest;
	}

	// Match ImGuiTextFilter's ordered alternatives and its default for exclusion-only filters.
	struct TextFilter
	{
		struct Term { std::string text; bool exclude; };
		std::vector<Term> terms;
		bool hasInclude = false;

		explicit TextFilter(std::string_view _query)
		{
			while (!_query.empty())
			{
				const auto _comma = _query.find(',');
				auto _term = _query.substr(0, _comma);
				const auto _first = _term.find_first_not_of(" \t");
				if (_first != std::string_view::npos)
				{
					_term = _term.substr(_first, _term.find_last_not_of(" \t") - _first + 1);
					const bool _exclude = _term.front() == '-';
					if (_exclude) _term.remove_prefix(1);
					terms.push_back({ Lowercase(_term), _exclude });
					hasInclude |= !_exclude;
				}
				if (_comma == std::string_view::npos) break;
				_query.remove_prefix(_comma + 1);
			}
		}

		bool Matches(std::string_view _text) const
		{
			if (terms.empty()) return true;
			const auto _lower = Lowercase(_text);
			for (const auto& _term : terms)
				if (_lower.find(_term.text) != std::string::npos) return !_term.exclude;
			return !hasInclude;
		}
	};
}

ConsolePanel::ConsolePanel(EditorSettings& _settings)
	: settings(_settings), severities{{
		{ this, &settings.consoleShowVerbose }, { this, &settings.consoleShowLog }, { this, &settings.consoleShowMessages },
		{ this, &settings.consoleShowWarnings }, { this, &settings.consoleShowErrors },
	}}
{
}

ConsolePanel::Group ConsolePanel::GroupOf(VerbosityType _type)
{
	switch (_type)
	{
	case VerbosityType::VeryVerbose:
	case VerbosityType::Verbose: return Verbose;
	case VerbosityType::Log: return Log;
	case VerbosityType::Display: return Messages;
	case VerbosityType::Warning: return Warnings;
	default: return Errors;
	}
}

void ConsolePanel::Setup(VekaContext* _context)
{
	autoScroll = veka_state_new_bool(_context, settings.autoScrollConsole);
	showSource = veka_state_new_bool(_context, settings.consoleShowSource);
	search = veka_state_new_string(_context, "");
	categoryOpen = veka_state_new_bool(_context, false);
	categorySelection = veka_state_new_int(_context, 0);
	for (auto& _severity : severities) _severity.state = veka_state_new_bool(_context, *_severity.setting);
}

std::string ConsolePanel::ReadCategory(VekaContext* _context) const
{
	const auto _index = veka_state_get_int(_context, categorySelection);
	if (!view || _index <= 0 || static_cast<std::size_t>(_index) > view->categories.size()) return {};
	return view->categories[_index - 1];
}

void ConsolePanel::SelectCategory(VekaContext* _context, const std::string& _category)
{
	const auto _found = std::ranges::find(view->categories, _category);
	veka_state_set_int(_context, categorySelection, _found == view->categories.end() ? 0 : _found - view->categories.begin() + 1);
	veka_state_set_bool(_context, categoryOpen, false);
}

std::unique_ptr<ConsolePanel::View> ConsolePanel::Filter(VekaContext* _context, const std::string& _category) const
{
	auto _view = std::make_unique<View>();
	_view->showSource = veka_state_get_bool(_context, showSource);
	const char* _query = veka_state_get_string(_context, search);
	const TextFilter _filter(_query ? _query : "");
	std::array<bool, GroupCount> _visible{};
	for (std::size_t _i = 0; _i < GroupCount; ++_i) _visible[_i] = veka_state_get_bool(_context, severities[_i].state);

	std::set<std::string> _categories;
	if (!_category.empty()) _categories.insert(_category);
	_view->rows.reserve(lines.size());
	for (const auto& _line : lines)
	{
		const Group _group = GroupOf(_line->entry.type);
		++_view->counts[_group];
		if (!_line->category.empty()) _categories.insert(_line->category);
		if (_visible[_group] && (_category.empty() || _line->category == _category)
			&& _filter.Matches(std::string_view(_line->entry.text).substr(0, _line->sourceStart)))
		{
			_view->rows.push_back(_line);
			_view->longestLine = std::max(_view->longestLine, LongestLine(
				std::string_view(_line->entry.text).substr(0, _view->showSource ? std::string::npos : _line->sourceStart)));
		}
	}
	_view->categories.assign(_categories.begin(), _categories.end());
	return _view;
}

bool ConsolePanel::Update()
{
	std::vector<Logger::Entry> _pending;
	Logger::DrainEntries(_pending);
	for (auto& _entry : _pending)
	{
		const auto _source = _entry.text.rfind(" (File : ");
		auto _category = CategoryOf(std::string_view(_entry.text).substr(0, _source));
		lines.push_back(std::make_shared<Line>(this, std::move(_entry), std::move(_category), _source, ++nextId));
	}
	const auto _limit = static_cast<std::size_t>(std::clamp(settings.consoleMaxLines, 100, 20000));
	const bool _trimmed = lines.size() > _limit;
	while (lines.size() > _limit) lines.pop_front();
	if (!search) return false;

	const auto _sync = [](VekaState* _state, Bool& _setting)
	{
		const bool _value = veka_state_get_bool(nullptr, _state);
		return std::exchange(_setting, _value) != _value;
	};
	bool _settingsChanged = _sync(autoScroll, settings.autoScrollConsole);
	_settingsChanged |= _sync(showSource, settings.consoleShowSource);
	for (auto& _severity : severities) _settingsChanged |= _sync(_severity.state, *_severity.setting);
	if (_settingsChanged) EngineSettings::SaveSections(EditorSettings::GetPath(), { &settings });

	const char* _query = veka_state_get_string(nullptr, search);
	const std::string _search = _query ? _query : "";
	const bool _searchChanged = std::exchange(lastSearch, _search) != _search;
	const std::string _selected = ReadCategory(nullptr);
	const bool _categoryChanged = std::exchange(category, _selected) != _selected;
	if (_categoryChanged) veka_state_set_bool(nullptr, categoryOpen, false);
	const bool _cleared = std::exchange(cleared, false);
	if (view && _pending.empty() && !_trimmed && !_settingsChanged && !_searchChanged && !_categoryChanged && !_cleared) return false;

	previousView = std::move(view);
	view = Filter(nullptr, category);
	const auto _found = std::ranges::find(view->categories, category);
	const auto _index = _found == view->categories.end() ? 0 : _found - view->categories.begin() + 1;
	if (_index != veka_state_get_int(nullptr, categorySelection))
		veka_state_set_int(nullptr, categorySelection, _index);
	return true;
}

void ConsolePanel::Clear(VekaContext*, void* _user)
{
	auto& _console = *static_cast<ConsolePanel*>(_user);
	std::vector<Logger::Entry> _discard;
	Logger::DrainEntries(_discard);
	_console.lines.clear();
	_console.cleared = true;
}

void ConsolePanel::ResetFilters(VekaContext* _context, void* _user)
{
	auto& _console = *static_cast<ConsolePanel*>(_user);
	for (const auto& _severity : _console.severities) veka_state_set_bool(_context, _severity.state, true);
	veka_state_set_string(_context, _console.search, "");
	veka_state_set_int(_context, _console.categorySelection, 0);
	veka_state_set_bool(_context, _console.categoryOpen, false);
}

void ConsolePanel::OnlySeverity(VekaContext* _context, float, float, void* _user)
{
	const auto& _choice = *static_cast<Severity*>(_user);
	for (const auto& _severity : _choice.console->severities)
		veka_state_set_bool(_context, _severity.state, &_severity == &_choice);
}

void ConsolePanel::ToggleCategories(VekaContext* _context, void* _user)
{
	auto& _console = *static_cast<ConsolePanel*>(_user);
	veka_state_set_bool(_context, _console.categoryOpen, !veka_state_get_bool(_context, _console.categoryOpen));
}

void ConsolePanel::CopyVisible(VekaContext* _context, void* _user)
{
	const auto& _console = *static_cast<ConsolePanel*>(_user);
	const auto _filtered = _console.Filter(_context, _console.ReadCategory(_context));
	std::string _text;
	for (const auto& _line : _filtered->rows)
		_text.append(std::string_view(_line->entry.text).substr(0, _filtered->showSource ? std::string::npos : _line->sourceStart)).push_back('\n');
	veka_clipboard_set_text(_text.c_str());
}

void ConsolePanel::CopyLine(VekaContext*, void* _user)
{
	veka_clipboard_set_text(static_cast<Line*>(_user)->entry.text.c_str());
}

void ConsolePanel::OnlyCategory(VekaContext* _context, void* _user)
{
	const auto& _line = *static_cast<Line*>(_user);
	if (_line.console->view) _line.console->SelectCategory(_context, _line.category);
}

VekaElement* ConsolePanel::BuildLine(VekaContext*, std::size_t _row, void* _user)
{
	const auto& _view = *static_cast<View*>(_user);
	if (_row >= _view.rows.size()) return veka_spacer();
	auto& _line = *_view.rows[_row];
	const auto& _text = _line.entry.text;
	const std::string _shown = _view.showSource ? _text : _text.substr(0, _line.sourceStart);
	auto* _label = veka_foreground(veka_font(veka_text(_shown.c_str()), VEKA_FONT_CALLOUT), ColorOf(_line.entry.type));
	std::vector<VekaElement*> _actions{ veka_help(veka_button("Copy line", CopyLine, &_line), "Copy this message with its source location.") };
	if (!_line.category.empty())
	{
		const std::string _only = "Only " + _line.category;
		_actions.push_back(veka_help(veka_button(_only.c_str(), OnlyCategory, &_line), "Filter the Console to this category."));
	}
	_label = veka_context_menu_on_release(veka_context_menu(_label, _actions.data(), _actions.size()), true);
	const VekaParam _rowFrame[]{ { "maxWidth", veka_number(std::numeric_limits<double>::infinity()) },
		{ "alignment", veka_string("leading") } };
	return veka_id(veka_modifier(veka_padding(_label, 2.f), "frame", _rowFrame, std::size(_rowFrame)), _line.id);
}

VekaElement* ConsolePanel::BuildCategories()
{
	auto* _button = veka_help(veka_button(category.empty() ? "All categories" : category.c_str(), ToggleCategories, this),
		"Show lines from one category, such as Network.");
	if (!view || !veka_state_get_bool(nullptr, categoryOpen)) return veka_popover(_button, categoryOpen, veka_spacer());
	std::vector<VekaElement*> _rows{ veka_id(veka_text("All categories"), 0) };
	for (std::size_t _i = 0; _i < view->categories.size(); ++_i)
		_rows.push_back(veka_id(veka_text(view->categories[_i].c_str()), static_cast<std::int64_t>(_i + 1)));
	auto* _list = veka_list(categorySelection, _rows.data(), _rows.size());
	return veka_popover(_button, categoryOpen, veka_frame(_list, 215.f, 200.f));
}

VekaElement* ConsolePanel::Build()
{
	constexpr const char* _names[]{ "Verbose", "Log", "Messages", "Warnings", "Errors" };
	constexpr VerbosityType _types[]{ VerbosityType::Verbose, VerbosityType::Log, VerbosityType::Display, VerbosityType::Warning, VerbosityType::Error };
	std::vector<VekaElement*> _severityBar{
		veka_help(veka_button("Clear", Clear, this), "Clear the retained messages in the Console."),
		veka_help(veka_toggle("Auto-scroll", autoScroll), "Follow new messages while the Console is scrolled to the bottom."),
	};
	for (std::size_t _i = 0; _i < GroupCount; ++_i)
	{
		const std::string _label = std::format("{} ({})", _names[_i], view ? view->counts[_i] : 0);
		auto* _toggle = veka_foreground(veka_toggle(_label.c_str(), severities[_i].state), ColorOf(_types[_i]));
		_toggle = veka_on_right_click(_toggle, OnlySeverity, &severities[_i]);
		_severityBar.push_back(veka_help(_toggle, "Toggle this severity. Right-click to show it alone."));
	}

	const auto _shown = view ? view->rows.size() : 0;
	const std::string _count = std::format("{} / {}", _shown, lines.size());
	auto* _search = veka_help(veka_text_field("Search logs (a,b, -exclude)", search),
		"Search without case sensitivity. Separate alternatives with commas. A leading minus excludes a term. The first matching term wins.");
	VekaElement* _filterBar[]{
		BuildCategories(),
		veka_overflow_priority(_search, VEKA_OVERFLOW_NEVER),
		veka_help(veka_toggle("Source", showSource), "Show the file, function and line of each message."),
		veka_help(veka_button("Reset filters", ResetFilters, this), "Show every severity and clear the category and text filters."),
		veka_help(veka_button("Copy", CopyVisible, this), "Copy all matching messages in the displayed format."),
		veka_help(veka_text(_count.c_str()), "Matching messages / retained messages"),
	};

	VekaElement* _content = veka_text(lines.empty() ? "No log messages." : "No messages match the filters.");
	if (_shown)
	{
		VekaElement* _rows[]{ veka_for_each(_shown, BuildLine, view.get()) };
		// A two-axis scroll view proposes no width. Give the lazy rows a stable width
		// measured in the same Veka font, even before the longest line is in view.
		const std::string _measure(view->longestLine, 'W');
		auto* _extent = veka_opacity(veka_padding(veka_font(veka_text(_measure.c_str()), VEKA_FONT_CALLOUT), 2.f), 0.f);
		VekaElement* _layers[]{ veka_allows_hit_testing(_extent, false), veka_lazy_vstack(0.f, _rows, std::size(_rows)) };
		_content = veka_zstack(_layers, std::size(_layers));
	}
	const double _unbounded = std::numeric_limits<double>::infinity();
	const VekaParam _fill[]{ { "idealWidth", veka_number(0.0) }, { "idealHeight", veka_number(0.0) },
		{ "maxWidth", veka_number(_unbounded) }, { "maxHeight", veka_number(_unbounded) } };
	auto* _scroll = veka_scroll_view(VEKA_SCROLL_VERTICAL | VEKA_SCROLL_HORIZONTAL, _content);
	if (settings.autoScrollConsole) _scroll = veka_default_scroll_anchor(_scroll, 0.f, 1.f);
	_scroll = veka_modifier(_scroll, "frame", _fill, std::size(_fill));
	VekaElement* _parts[]{
		veka_overflow_stack(5.f, _severityBar.data(), _severityBar.size()),
		veka_overflow_stack(5.f, _filterBar, std::size(_filterBar)),
		veka_divider(),
		_scroll,
	};
	return veka_padding(veka_vstack(4.f, _parts, std::size(_parts)), 5.f);
}
