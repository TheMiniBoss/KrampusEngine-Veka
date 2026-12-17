#pragma once

#include <veka.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace Krampus
{
	class Notifications
	{
	public:
		void Push(std::string _text, bool _error = false);
		void Update();
		VekaElement* Overlay(VekaElement* _body);

	private:
		using Clock = std::chrono::steady_clock;

		struct Toast
		{
			std::string text;
			Clock::time_point start;
			bool error;
			float opacity = 0.f;
		};

		static VekaElement* Body(VekaContext*, void* _user);

		std::unique_ptr<VekaShared, decltype(&veka_shared_free)> model{ veka_shared_new(), veka_shared_free };
		std::vector<Toast> toasts;
	};
}
