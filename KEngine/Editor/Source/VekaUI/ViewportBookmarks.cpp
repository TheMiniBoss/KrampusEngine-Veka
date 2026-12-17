#include "EditorLayer.h"

#include "Core/ContentPath.h"

#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <string_view>

using namespace Krampus;

namespace
{
	const std::filesystem::path bookmarksPath = EDITOR_DATA_DIRECTORY / "CameraBookmarks.cfg";

	std::string SceneKey(const std::filesystem::path& _scene)
	{
		if (_scene.empty()) return "(unsaved)";
		auto _key = _scene.lexically_normal();
		if (_key.is_absolute())
		{
			// The game may supply an absolute Content path. Bookmark keys are project-relative.
			const auto _relative = _key.lexically_relative(ContentPath::Root().lexically_normal());
			if (!_relative.empty() && *_relative.begin() != "..") _key = CONTENT_DIRECTORY / _relative;
		}
		const auto _utf8 = _key.generic_u8string();
		return { _utf8.begin(), _utf8.end() };
	}

	std::string_view Field(std::string_view& _line)
	{
		const auto _delimiter = _line.find('|');
		const std::string_view _value = _line.substr(0, _delimiter);
		_line.remove_prefix(_delimiter == std::string_view::npos ? _line.size() : _delimiter + 1);
		return _value;
	}

	template <class Number>
	bool ParseNumber(std::string_view _text, Number& _out)
	{
		if (_text.empty()) return false;
		const auto _parsed = std::from_chars(_text.data(), _text.data() + _text.size(), _out);
		return _parsed.ec == std::errc{} && _parsed.ptr == _text.data() + _text.size();
	}

	std::optional<int> ReadSlot(std::string_view& _line, const std::string& _scene)
	{
		const auto _key = Field(_line);
		if (_key.empty()) return std::nullopt;
		if (_key != _scene)
		{
			try
			{
				if (SceneKey(std::filesystem::u8path(_key.begin(), _key.end())) != _scene) return std::nullopt;
			}
			catch (const std::exception&)
			{
				return std::nullopt;
			}
		}
		int _index = 0;
		if (!ParseNumber(Field(_line), _index)) return std::nullopt;
		return _index;
	}
}

void EditorLayer::UpdateBookmarks()
{
	if (context.playing) return;
	const std::string _scene = SceneKey(context.scenePath);
	if (bookmarkScene == _scene) return;
	bookmarkScene = _scene;
	bookmarks = {};
	lastBookmark = -1;
	CancelBookmarkRename(nullptr, this);
	std::ifstream _file(bookmarksPath);
	std::string _line;
	while (std::getline(_file, _line))
	{
		std::string_view _fields(_line);
		const auto _index = ReadSlot(_fields, bookmarkScene);
		if (!_index || *_index < 0 || *_index >= static_cast<int>(bookmarks.size())) continue;
		CameraBookmark _bookmark{};
		if (!ParseNumber(Field(_fields), _bookmark.center.x) || !ParseNumber(Field(_fields), _bookmark.center.y)
			|| !ParseNumber(Field(_fields), _bookmark.zoom) || !std::isfinite(_bookmark.center.x)
			|| !std::isfinite(_bookmark.center.y) || !std::isfinite(_bookmark.zoom) || _bookmark.zoom <= 0.f) continue;
		_bookmark.name = _fields.empty() ? std::format("Bookmark {}", *_index + 1) : std::string(_fields);
		bookmarks[*_index] = std::move(_bookmark);
	}
	viewportChanged = true;
}

bool EditorLayer::SaveBookmark(int _slot, std::optional<CameraBookmark> _bookmark)
{
	if (context.playing || bookmarkScene.empty()) return false;
	std::vector<std::string> _lines;
	std::error_code _error;
	const bool _exists = std::filesystem::exists(bookmarksPath, _error);
	if (_error) return false;
	if (_exists)
	{
		std::ifstream _file(bookmarksPath);
		if (!_file) return false;
		std::string _line;
		while (std::getline(_file, _line))
		{
			std::string_view _fields(_line);
			if (ReadSlot(_fields, bookmarkScene) != _slot) _lines.push_back(std::move(_line));
		}
		if (!_file.eof()) return false;
	}
	if (_bookmark)
	{
		for (char& _character : _bookmark->name)
			if (_character == '|') _character = '/';
			else if (_character == '\r' || _character == '\n') _character = ' ';
		_lines.push_back(std::format("{}|{}|{:.6f}|{:.6f}|{:.6f}|{}", bookmarkScene, _slot,
			_bookmark->center.x, _bookmark->center.y, _bookmark->zoom, _bookmark->name));
	}
	std::filesystem::create_directories(bookmarksPath.parent_path(), _error);
	if (_error) return false;
	const auto _stamp = std::chrono::steady_clock::now().time_since_epoch().count();
	const auto _temporary = bookmarksPath.parent_path() / std::format("CameraBookmarks.{}.tmp", _stamp);
	std::ofstream _file(_temporary, std::ios::trunc);
	for (const auto& _line : _lines) _file << _line << '\n';
	_file.close();
	if (_file) std::filesystem::rename(_temporary, bookmarksPath, _error);
	if (!_file || _error)
	{
		std::error_code _cleanup;
		std::filesystem::remove(_temporary, _cleanup);
		return false;
	}
	bookmarks[_slot] = std::move(_bookmark);
	viewportChanged = true;
	return true;
}

void EditorLayer::SetBookmark(VekaContext*, void* _user)
{
	const auto& _slot = *static_cast<const BookmarkSlot*>(_user);
	auto& _editor = *_slot.editor;
	if (!_editor.context.cameraReady || _editor.context.playing || _editor.gizmoDrag
		|| veka_state_get_bool(nullptr, _editor.bookmarkRenameOpen)) return;
	const auto& _existing = _editor.bookmarks[_slot.index];
	CameraBookmark _bookmark{ _editor.context.cameraCenter, _editor.context.cameraZoom,
		_existing ? _existing->name : std::format("Bookmark {}", _slot.index + 1) };
	if (_editor.SaveBookmark(_slot.index, std::move(_bookmark)))
	{
		_editor.lastBookmark = _slot.index;
		_editor.notifications.Push("Camera bookmark saved");
	}
	else
	{
		LOG_WARNING("Viewport: cannot save the camera bookmark");
		_editor.notifications.Push("Could not save the camera bookmark", true);
	}
}

void EditorLayer::GoToBookmark(VekaContext*, void* _user)
{
	const auto& _slot = *static_cast<const BookmarkSlot*>(_user);
	auto& _editor = *_slot.editor;
	if (_editor.context.playing || _editor.gizmoDrag || veka_state_get_bool(nullptr, _editor.bookmarkRenameOpen)) return;
	const auto& _bookmark = _editor.bookmarks[_slot.index];
	if (!_bookmark) return;
	_editor.lastBookmark = _slot.index;
	_editor.AimCamera(_bookmark->center, _bookmark->zoom);
}

void EditorLayer::CycleBookmark(int _direction)
{
	const int _size = static_cast<int>(bookmarks.size());
	const int _origin = lastBookmark >= 0 ? lastBookmark : (_direction > 0 ? -1 : 0);
	for (int _step = 1; _step <= _size; ++_step)
	{
		const int _candidate = (_origin + _step * _direction + _size) % _size;
		if (!bookmarks[_candidate]) continue;
		GoToBookmark(nullptr, &bookmarkSlots[_candidate]);
		return;
	}
}

void EditorLayer::NextBookmark(VekaContext*, void* _user) { static_cast<EditorLayer*>(_user)->CycleBookmark(1); }
void EditorLayer::PreviousBookmark(VekaContext*, void* _user) { static_cast<EditorLayer*>(_user)->CycleBookmark(-1); }

void EditorLayer::BeginBookmarkRename(VekaContext* _context, void* _user)
{
	const auto& _slot = *static_cast<const BookmarkSlot*>(_user);
	auto& _editor = *_slot.editor;
	if (_editor.context.playing || !_editor.bookmarks[_slot.index]) return;
	_editor.renamingBookmark = _slot.index;
	veka_state_set_string(_context, _editor.bookmarkRenameText, _editor.bookmarks[_slot.index]->name.c_str());
	veka_state_set_bool(_context, _editor.bookmarkRenameOpen, true);
}

void EditorLayer::FinishBookmarkRename(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	const int _index = _editor.renamingBookmark;
	if (_index < 0 || !_editor.bookmarks[_index] || _editor.context.playing) return;
	const char* _value = veka_state_get_string(_context, _editor.bookmarkRenameText);
	if (!_value || !*_value) return;
	CameraBookmark _bookmark = *_editor.bookmarks[_index];
	_bookmark.name = _value;
	if (_editor.SaveBookmark(_index, std::move(_bookmark)))
	{
		CancelBookmarkRename(_context, _user);
		_editor.notifications.Push("Camera bookmark renamed");
	}
	else
	{
		LOG_WARNING("Viewport: cannot rename the camera bookmark");
		_editor.notifications.Push("Could not rename the camera bookmark", true);
	}
}

void EditorLayer::CancelBookmarkRename(VekaContext* _context, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	_editor.renamingBookmark = -1;
	veka_state_set_bool(_context, _editor.bookmarkRenameOpen, false);
}

void EditorLayer::DeleteBookmark(VekaContext*, void* _user)
{
	const auto& _slot = *static_cast<const BookmarkSlot*>(_user);
	auto& _editor = *_slot.editor;
	if (!_editor.bookmarks[_slot.index]) return;
	if (_editor.SaveBookmark(_slot.index, std::nullopt)) _editor.notifications.Push("Camera bookmark removed");
	else
	{
		LOG_WARNING("Viewport: cannot remove the camera bookmark");
		_editor.notifications.Push("Could not remove the camera bookmark", true);
	}
}

VekaElement* EditorLayer::BuildBookmarkMenu()
{
	std::vector<VekaElement*> _items;
	std::vector<VekaElement*> _emptySlots;
	BookmarkSlot* _free = nullptr;
	bool _any = false;
	for (BookmarkSlot& _slot : bookmarkSlots)
	{
		const auto& _bookmark = bookmarks[_slot.index];
		const std::string _key = std::to_string(_slot.index + 1);
		if (!_bookmark)
		{
			if (!_free) _free = &_slot;
			const std::string _label = "Slot " + _key;
			auto* _set = veka_button(_label.c_str(), SetBookmark, &_slot);
			_emptySlots.push_back(veka_help(_set, "Save the current camera view in this slot."));
			continue;
		}
		_any = true;
		const std::string _label = std::format("{}  {}  ({:.0f}%)", _key, _bookmark->name, _bookmark->zoom * 100.f);
		VekaElement* _actions[]{
			veka_help(veka_button("Go", GoToBookmark, &_slot), "Return to the saved camera view."),
			veka_help(veka_button("Update to this view", SetBookmark, &_slot), "Store the current camera position and zoom in this bookmark."),
			veka_help(veka_button("Rename...", BeginBookmarkRename, &_slot), "Change the name of this camera bookmark."),
			veka_help(veka_button("Delete", DeleteBookmark, &_slot), "Remove this camera bookmark from the scene."),
		};
		_items.push_back(veka_menu(_label.c_str(), _actions, std::size(_actions)));
	}
	if (!_any) _items.push_back(veka_text("No camera bookmark in this scene"));
	_items.push_back(veka_divider());
	if (_free)
	{
		_items.push_back(veka_help(veka_button("Add Bookmark Here", SetBookmark, _free), "Save the current camera view in the first free slot."));
		_items.push_back(veka_menu("Set an empty slot", _emptySlots.data(), _emptySlots.size()));
	}
	_items.push_back(veka_help(veka_disabled(veka_button("Next", NextBookmark, this), !_any), "Go to the next saved camera view with Period."));
	_items.push_back(veka_help(veka_disabled(veka_button("Previous", PreviousBookmark, this), !_any), "Go to the previous saved camera view with Comma."));
	return veka_help(veka_menu("Bookmarks", _items.data(), _items.size()), "Save with Ctrl+1 to Ctrl+9 and recall with 1 to 9 over the Viewport.");
}

VekaElement* EditorLayer::BuildBookmarkRename(VekaElement* _body)
{
	auto* _field = veka_help(veka_on_submit(veka_text_field("Bookmark name", bookmarkRenameText), FinishBookmarkRename, this),
		"Enter the name that appears in the Bookmarks menu.");
	VekaElement* _buttons[]{ veka_spacer(), veka_button("Cancel", CancelBookmarkRename, this), veka_button("Rename", FinishBookmarkRename, this) };
	VekaElement* _parts[]{ veka_font_weight(veka_text("Rename Camera Bookmark"), VEKA_WEIGHT_SEMIBOLD),
		_field, veka_hstack(8.f, _buttons, std::size(_buttons)) };
	return veka_sheet(_body, bookmarkRenameOpen, veka_frame(veka_padding(veka_vstack(12.f, _parts, std::size(_parts)), 16.f), 320.f, -1.f));
}
