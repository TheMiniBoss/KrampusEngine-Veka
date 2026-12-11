#pragma once

#include "Utilities/Debug/Logger.h"
#include <veka.h>

#include <array>
#include <deque>
#include <memory>

namespace Krampus
{
	class EditorSettings;

	class ConsolePanel
	{
	public:
		explicit ConsolePanel(EditorSettings& _settings);
		void Setup(VekaContext* _context);
		bool Update();
		VekaElement* Build();

	private:
		enum Group { Verbose, Log, Messages, Warnings, Errors, GroupCount };

		struct Severity
		{
			ConsolePanel* console;
			Bool* setting;
			VekaState* state = nullptr;
		};

		struct Line
		{
			ConsolePanel* console;
			Logger::Entry entry;
			std::string category;
			std::size_t sourceStart;
			std::int64_t id;
		};

		struct View
		{
			std::array<std::size_t, GroupCount> counts{};
			std::vector<std::string> categories;
			std::vector<std::shared_ptr<Line>> rows;
			std::size_t longestLine = 0;
			bool showSource = false;
		};

		static Group GroupOf(VerbosityType _type);
		std::string ReadCategory(VekaContext* _context) const;
		void SelectCategory(VekaContext* _context, const std::string& _category);
		std::unique_ptr<View> Filter(VekaContext* _context, const std::string& _category) const;
		VekaElement* BuildCategories();
		static VekaElement* BuildLine(VekaContext*, std::size_t _row, void* _user);
		static void Clear(VekaContext*, void* _user);
		static void ResetFilters(VekaContext* _context, void* _user);
		static void OnlySeverity(VekaContext* _context, float, float, void* _user);
		static void ToggleCategories(VekaContext* _context, void* _user);
		static void CopyVisible(VekaContext* _context, void* _user);
		static void CopyLine(VekaContext*, void* _user);
		static void OnlyCategory(VekaContext* _context, void* _user);

		EditorSettings& settings;
		std::array<Severity, GroupCount> severities;
		VekaState* autoScroll = nullptr;
		VekaState* showSource = nullptr;
		VekaState* search = nullptr;
		VekaState* categoryOpen = nullptr;
		VekaState* categorySelection = nullptr;
		std::string lastSearch;
		std::string category;
		std::deque<std::shared_ptr<Line>> lines;
		std::unique_ptr<View> view;
		// Lazy rows still use the previous view until Veka reconciles the refreshed tree.
		std::unique_ptr<View> previousView;
		std::int64_t nextId = 0;
		bool cleared = false;
	};
}
