#pragma once

#include "Core/Settings.h"
#include "Reflection/Reflection.h"
#include <veka.h>

#include <chrono>
#include <memory>
#include <string_view>

namespace Krampus
{
	class ProfilerColumnSettings : public SettingsSection
	{
		KCLASS(ProfilerColumnSettings, SettingsSection)

	public:
		const char* Title() const override { return "Profiler columns"; }
		KPROPERTY(Float, partWeight) = 2.f;
		KPROPERTY(Float, averageWidth) = 86.f;
		KPROPERTY(Float, peakWidth) = 84.f;
		KPROPERTY(Float, callsWidth) = 64.f;
		KPROPERTY(Float, shareWeight) = 1.5f;
	};

	class ProfilerPanel
	{
	public:
		void LoadSettings();
		void Setup(VekaContext* _context);
		void ApplyControls();
		void Update(const char* _layout, bool _immersive, bool _playing);
		VekaElement* Build();

	private:
		struct Row
		{
			std::string name;
			int depth = 0;
			float average = 0.f;
			float peak = 0.f;
			int calls = 0;
			float share = 0.f;
		};

		struct View
		{
			std::vector<float> frameTimes;
			std::vector<Row> rows;
			float average = 0.f;
			float peak = 0.f;
			std::int64_t requestedFrames = 0;
			int latestFrame = -1;
			float latestTime = 0.f;
			bool playing = false;
			bool paused = false;
		};

		static void Clear(VekaContext*, void* _user);
		static void ResizeColumns(VekaContext*, const VekaTableColumnSize* _sizes, std::size_t _count, void* _user);
		static void MeasureTable(VekaContext*, float, float, float _width, float, void* _user);
		static VekaElement* BuildCell(VekaContext*, std::size_t _row, std::size_t _column, void* _user);
		static void DrawShare(VekaCanvasCtx* _canvas, float _width, float _height, void* _user);
		static VekaElement* Body(VekaContext*, void* _user);
		bool UpdateView(const char* _layout, bool _immersive, bool _playing);
		VekaElement* BuildView();
		VekaElement* BuildTable();

		ProfilerColumnSettings columns;
		VekaState* pause = nullptr;
		VekaState* frames = nullptr;
		std::unique_ptr<VekaShared, decltype(&veka_shared_free)> model{ nullptr, veka_shared_free };
		std::chrono::steady_clock::time_point lastSample;
		std::string lastLayout;
		bool selected = false;
		bool clearRequested = false;
		bool sizesChanged = false;
		float tableWidth = 0.f;
		bool tableWidthChanged = false;
		std::unique_ptr<View> view;
		// Lazy table cells can still refer to the outgoing view during reconciliation.
		std::unique_ptr<View> previousView;
	};
}
