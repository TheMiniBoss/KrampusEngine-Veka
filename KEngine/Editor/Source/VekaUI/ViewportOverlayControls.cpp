#include "EditorLayer.h"

#include <cctype>
#include <string_view>

using namespace Krampus;

namespace
{
	std::string Lowercase(std::string_view _text)
	{
		std::string _result(_text);
		for (char& _character : _result) _character = static_cast<char>(std::tolower(static_cast<unsigned char>(_character)));
		return _result;
	}

	bool MatchesFilter(std::string_view _filter, const char* _label, const char* _group)
	{
		const std::string _name = Lowercase(_label);
		const std::string _category = Lowercase(_group);
		bool _hasInclude = false;
		bool _included = false;
		while (!_filter.empty())
		{
			const auto _comma = _filter.find(',');
			std::string_view _term = _filter.substr(0, _comma);
			_filter.remove_prefix(_comma == std::string_view::npos ? _filter.size() : _comma + 1);
			const auto _begin = _term.find_first_not_of(" \t");
			if (_begin == std::string_view::npos) continue;
			_term = _term.substr(_begin, _term.find_last_not_of(" \t") - _begin + 1);
			const bool _exclude = _term.front() == '-';
			if (_exclude) _term.remove_prefix(1);
			if (_term.empty()) continue;
			const bool _found = _name.find(_term) != std::string::npos || _category.find(_term) != std::string::npos;
			if (_exclude && _found) return false;
			_hasInclude |= !_exclude;
			_included |= !_exclude && _found;
		}
		return !_hasInclude || _included;
	}
}

VekaElement* EditorLayer::BuildOverlayControls()
{
	const auto _toggle = [](VekaContext* _cx, void* _user)
	{
		auto& _editor = *static_cast<EditorLayer*>(_user);
		const bool _open = !veka_state_get_bool(_cx, _editor.overlaysOpen);
		if (_open) veka_state_set_string(_cx, _editor.overlayFilter, "");
		veka_state_set_bool(_cx, _editor.overlaysOpen, _open);
	};
	auto* _button = veka_help(veka_button("Show", _toggle, this), "Choose the overlays drawn in the editor Viewport.");
	if (!veka_state_get_bool(nullptr, overlaysOpen)) return veka_popover(_button, overlaysOpen, veka_spacer());

	const char* _query = veka_state_get_string(nullptr, overlayFilter);
	const std::string _filter = _query ? Lowercase(_query) : std::string{};
	std::vector<VekaElement*> _rows;
	std::string_view _group;
	for (const ViewportToggle& _entry : viewportToggles)
	{
		if (!_entry.group || (!_filter.empty() && !MatchesFilter(_filter, _entry.label, _entry.group))) continue;
		if (_group != _entry.group)
		{
			_group = _entry.group;
			_rows.push_back(veka_font_weight(veka_text(_entry.group), VEKA_WEIGHT_SEMIBOLD));
		}
		_rows.push_back(veka_help(veka_toggle(_entry.label, _entry.state), _entry.tooltip));
	}
	if (_rows.empty()) _rows.push_back(veka_text("No matching overlays"));
	const auto _preset = [&]<std::size_t Index>(const char* _name, const char* _tip)
	{
		const auto _apply = [](VekaContext* _cx, void* _user)
		{
			auto& _editor = *static_cast<EditorLayer*>(_user);
			for (const ViewportToggle& _entry : _editor.viewportToggles)
				if (const auto _value = _entry.presetValues[Index]) veka_state_set_bool(_cx, _entry.state, *_value);
		};
		return veka_help(veka_button(_name, _apply, this), _tip);
	};
	VekaElement* _presets[]{
		_preset.operator()<0>("Default", "Restore the default overlay preferences."),
		_preset.operator()<1>("Minimal", "Keep selection outlines and the gizmo with a clear scene view."),
		_preset.operator()<2>("Everything", "Show actor, selection and performance overlays together.")
	};
	auto* _list = veka_scroll_view(VEKA_SCROLL_VERTICAL, veka_vstack(5.f, _rows.data(), _rows.size()));
	VekaElement* _parts[]{
		veka_help(veka_text_field("Search overlays", overlayFilter), "Search by name or group. Separate terms with commas and prefix a term with - to exclude it."),
		veka_frame(_list, -1.f, 306.f), veka_divider(), veka_hstack(6.f, _presets, std::size(_presets))
	};
	return veka_popover(_button, overlaysOpen, veka_frame(veka_padding(veka_vstack(6.f, _parts, std::size(_parts)), 10.f), 316.f, -1.f));
}
