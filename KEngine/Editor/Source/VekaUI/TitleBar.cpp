#include "EditorLayer.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

using namespace Krampus;

namespace
{
	constexpr UINT_PTR frameSubclassId = 1;

	void RecalculateFrame(HWND _window)
	{
		SetWindowPos(_window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	LRESULT WindowHitTest(HWND _window, LPARAM _position, const sf::FloatRect& _caption)
	{
		const POINT _screen{ GET_X_LPARAM(_position), GET_Y_LPARAM(_position) };
		if (!IsZoomed(_window))
		{
			RECT _outer{};
			GetWindowRect(_window, &_outer);
			const UINT _dpi = GetDpiForWindow(_window);
			const int _padding = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, _dpi);
			const int _width = GetSystemMetricsForDpi(SM_CXSIZEFRAME, _dpi) + _padding;
			const int _height = GetSystemMetricsForDpi(SM_CYSIZEFRAME, _dpi) + _padding;
			const int _column = _screen.x < _outer.left + _width ? 0 : _screen.x >= _outer.right - _width ? 2 : 1;
			const int _row = _screen.y < _outer.top + _height ? 0 : _screen.y >= _outer.bottom - _height ? 2 : 1;
			constexpr LRESULT _border[3][3]{ { HTTOPLEFT, HTTOP, HTTOPRIGHT }, { HTLEFT, HTCLIENT, HTRIGHT },
				{ HTBOTTOMLEFT, HTBOTTOM, HTBOTTOMRIGHT } };
			if (_border[_row][_column] != HTCLIENT) return _border[_row][_column];
		}
		POINT _client = _screen;
		ScreenToClient(_window, &_client);
		return _caption.contains({ static_cast<float>(_client.x), static_cast<float>(_client.y) }) ? HTCAPTION : HTCLIENT;
	}

	LRESULT CALLBACK WindowFrameProc(HWND _window, UINT _message, WPARAM _wParam, LPARAM _lParam,
		UINT_PTR _id, DWORD_PTR _state)
	{
		if (_message == WM_NCCALCSIZE)
		{
			auto& _client = _wParam ? reinterpret_cast<NCCALCSIZE_PARAMS*>(_lParam)->rgrc[0] : *reinterpret_cast<RECT*>(_lParam);
			if (IsZoomed(_window))
			{
				MONITORINFO _monitor{};
				_monitor.cbSize = sizeof(_monitor);
				// A maximized Win32 frame extends past the screen by the invisible resize margins.
				if (GetMonitorInfoW(MonitorFromRect(&_client, MONITOR_DEFAULTTONEAREST), &_monitor))
				{
					RECT _visible{};
					if (IntersectRect(&_visible, &_client, &_monitor.rcWork)) _client = _visible;
				}
			}
			return 0;
		}
		if (_message == WM_NCHITTEST) return WindowHitTest(_window, _lParam, *reinterpret_cast<const sf::FloatRect*>(_state));
		if (_message == WM_NCDESTROY) RemoveWindowSubclass(_window, WindowFrameProc, _id);
		return DefSubclassProc(_window, _message, _wParam, _lParam);
	}

	std::string TitleText(HWND _window)
	{
		std::wstring _title(static_cast<std::size_t>(GetWindowTextLengthW(_window)) + 1, L'\0');
		const int _length = GetWindowTextW(_window, _title.data(), static_cast<int>(_title.size()));
		const int _count = WideCharToMultiByte(CP_UTF8, 0, _title.data(), _length, nullptr, 0, nullptr, nullptr);
		if (_count <= 0) return "Krampus Engine";
		std::string _caption(static_cast<std::size_t>(_count), '\0');
		WideCharToMultiByte(CP_UTF8, 0, _title.data(), _length, _caption.data(), _count, nullptr, nullptr);
		return _caption;
	}
}

void EditorLayer::AttachWindowFrame()
{
	const HWND _window = window.getNativeHandle();
	if (!_window || !SetWindowSubclass(_window, WindowFrameProc, frameSubclassId, reinterpret_cast<DWORD_PTR>(&captionBounds)))
	{
		LOG_WARNING("Editor: cannot attach the Veka window frame");
		return;
	}
	customWindowFrame = true;
	RecalculateFrame(_window);
	veka_host_refresh(host);
}

void EditorLayer::DetachWindowFrame()
{
	if (!customWindowFrame) return;
	customWindowFrame = false;
	captionBounds = {};
	if (const HWND _window = window.getNativeHandle())
	{
		RemoveWindowSubclass(_window, WindowFrameProc, frameSubclassId);
		RecalculateFrame(_window);
	}
}

void EditorLayer::CaptionGeometry(VekaContext*, float _x, float _y, float _width, float _height, void* _user)
{
	static_cast<EditorLayer*>(_user)->captionBounds = { { _x, _y }, { _width, _height } };
}

void EditorLayer::MinimizeWindow(VekaContext*, void* _user)
{
	PostMessageW(static_cast<EditorLayer*>(_user)->window.getNativeHandle(), WM_SYSCOMMAND, SC_MINIMIZE, 0);
}

void EditorLayer::ToggleMaximizedWindow(VekaContext*, void* _user)
{
	const HWND _window = static_cast<EditorLayer*>(_user)->window.getNativeHandle();
	PostMessageW(_window, WM_SYSCOMMAND, IsZoomed(_window) ? SC_RESTORE : SC_MAXIMIZE, 0);
}

void EditorLayer::CloseWindow(VekaContext*, void* _user)
{
	PostMessageW(static_cast<EditorLayer*>(_user)->window.getNativeHandle(), WM_CLOSE, 0, 0);
}

void EditorLayer::DrawWindowSizeIcon(VekaCanvasCtx* _canvas, float _width, float _height, void* _user)
{
	const bool _maximized = IsZoomed(static_cast<EditorLayer*>(_user)->window.getNativeHandle()) != FALSE;
	const float _x = std::floor(_width * 0.5f) + 0.5f;
	const float _y = std::floor(_height * 0.5f) + 0.5f;
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	const Path _icon(veka_path_rect(_x - 5.f, _y - (_maximized ? 3.f : 5.f), _maximized ? 8.f : 10.f, _maximized ? 8.f : 10.f), veka_path_free);
	if (_maximized)
	{
		veka_path_move_to(_icon.get(), _x - 2.f, _y - 3.f);
		veka_path_line_to(_icon.get(), _x - 2.f, _y - 6.f);
		veka_path_line_to(_icon.get(), _x + 6.f, _y - 6.f);
		veka_path_line_to(_icon.get(), _x + 6.f, _y + 2.f);
		veka_path_line_to(_icon.get(), _x + 3.f, _y + 2.f);
	}
	const VekaStrokeStyle _style = veka_stroke_style(1.f);
	veka_canvas_stroke(_canvas, _icon.get(), { 0.94f, 0.94f, 0.95f, 1.f }, &_style);
}

VekaElement* EditorLayer::BuildTitleBar()
{
	const HWND _window = window.getNativeHandle();
	const std::string _title = TitleText(_window);
	const bool _maximized = IsZoomed(_window) != FALSE;
	constexpr float _height = 38.f;
	VekaElement* _caption[]{ veka_frame(veka_spacer(), 12.f, -1.f),
		veka_font_weight(veka_text(_title.c_str()), VEKA_WEIGHT_SEMIBOLD), veka_spacer() };
	auto* _draggable = veka_on_geometry_change(veka_frame(veka_hstack(0.f, _caption, std::size(_caption)), -1.f, _height),
		CaptionGeometry, this);
	const auto _button = [this](const char* _mark, const char* _help, VekaActionFn _action)
	{
		return veka_frame(veka_help(veka_button(_mark, _action, this), _help), 36.f, -1.f);
	};
	VekaElement* _sizeParts[]{ _button("  ", _maximized ? "Restore window" : "Maximize", ToggleMaximizedWindow),
		veka_allows_hit_testing(veka_frame(veka_canvas(DrawWindowSizeIcon, this), 36.f, 24.f), false) };
	VekaElement* _parts[]{ _draggable,
		_button("\xE2\x88\x92", "Minimize", MinimizeWindow),
		veka_zstack(_sizeParts, std::size(_sizeParts)),
		_button("\xC3\x97", "Close", CloseWindow), veka_frame(veka_spacer(), 6.f, -1.f) };
	return veka_background_paint(veka_frame(veka_hstack(1.f, _parts, std::size(_parts)), -1.f, _height),
		veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}
