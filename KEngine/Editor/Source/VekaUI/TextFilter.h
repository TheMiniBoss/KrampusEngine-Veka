#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace Krampus
{
	inline std::string Lowercase(std::string_view _text)
	{
		std::string _lower(_text);
		std::ranges::transform(_lower, _lower.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _lower;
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
