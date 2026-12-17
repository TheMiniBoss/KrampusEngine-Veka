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
	constexpr float titleBarHeight = 38.f;

	void RecalculateFrame(HWND _window)
	{
		SetWindowPos(_window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	LRESULT WindowHitTest(HWND _window, LPARAM _position, VekaHost* _host)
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
		if (_client.y >= 0 && _client.y < titleBarHeight &&
			veka_host_window_region_at(_host, static_cast<float>(_client.x), static_cast<float>(_client.y)) == VEKA_WINDOW_REGION_DRAG)
			return HTCAPTION;
		return HTCLIENT;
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
		if (_message == WM_NCHITTEST) return WindowHitTest(_window, _lParam, reinterpret_cast<VekaHost*>(_state));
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
	if (!_window || veka_host_set_window_command_callback(host, ApplyWindowCommand, this) != 0 ||
		!SetWindowSubclass(_window, WindowFrameProc, frameSubclassId, reinterpret_cast<DWORD_PTR>(host)))
	{
		LOG_WARNING("Editor: cannot attach the Veka window frame");
		return;
	}
	customWindowFrame = true;
	RecalculateFrame(_window);
	SyncWindowFrame();
	veka_host_refresh(host);
}

void EditorLayer::DetachWindowFrame()
{
	if (!customWindowFrame) return;
	customWindowFrame = false;
	if (const HWND _window = window.getNativeHandle())
	{
		RemoveWindowSubclass(_window, WindowFrameProc, frameSubclassId);
		RecalculateFrame(_window);
	}
}

void EditorLayer::SyncWindowFrame()
{
	if (customWindowFrame) veka_host_set_window_maximized(host, IsZoomed(window.getNativeHandle()) != FALSE);
}

void EditorLayer::ApplyWindowCommand(VekaWindowCommand _command, void* _user)
{
	const HWND _window = static_cast<EditorLayer*>(_user)->window.getNativeHandle();
	switch (_command)
	{
	case VEKA_WINDOW_COMMAND_MINIMIZE:
		PostMessageW(_window, WM_SYSCOMMAND, SC_MINIMIZE, 0);
		break;
	case VEKA_WINDOW_COMMAND_TOGGLE_MAXIMIZE:
		PostMessageW(_window, WM_SYSCOMMAND, IsZoomed(_window) ? SC_RESTORE : SC_MAXIMIZE, 0);
		break;
	case VEKA_WINDOW_COMMAND_CLOSE:
		PostMessageW(_window, WM_CLOSE, 0, 0);
		break;
	default:
		break;
	}
}

VekaElement* EditorLayer::BuildTitleBar()
{
	const HWND _window = window.getNativeHandle();
	const std::string _title = TitleText(_window);
	VekaElement* _caption[]{ veka_frame(veka_spacer(), 12.f, -1.f),
		veka_font_weight(veka_text(_title.c_str()), VEKA_WEIGHT_SEMIBOLD), veka_spacer() };
	auto* _draggable = veka_window_drag_area(veka_frame(veka_hstack(0.f, _caption, std::size(_caption)), -1.f, titleBarHeight));
	VekaElement* _parts[]{ _draggable, veka_window_controls() };
	return veka_background_paint(veka_frame(veka_hstack(1.f, _parts, std::size(_parts)), -1.f, titleBarHeight),
		veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}
