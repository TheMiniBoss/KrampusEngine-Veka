#pragma once

#include <sstream>
#include <string>
#include <string_view>

namespace Krampus
{
	inline bool DockPanelIsSelected(std::string_view _layout, std::string_view _panel)
	{
		// In the dock serialization, '*' marks the visible tab. Unmarked groups show the first tab.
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
				if (_id == _panel) return true;
				continue;
			}
			if (_kind != "overlay" && _kind != "tabs") _tokens >> _kind;
			if (_kind != "overlay" && _kind != "tabs") continue;
			std::string _first;
			_tokens >> _first;
			const auto _isActive = [_panel](std::string_view _tab) {
				return _tab.ends_with('*') && _tab.substr(0, _tab.size() - 1) == _panel;
			};
			if (_isActive(_first)) return true;
			bool _marked = _first.ends_with('*');
			for (std::string _tab; _tokens >> _tab;)
			{
				if (_isActive(_tab)) return true;
				_marked |= _tab.ends_with('*');
			}
			if (!_marked && _first == _panel) return true;
		}
		return false;
	}
}
