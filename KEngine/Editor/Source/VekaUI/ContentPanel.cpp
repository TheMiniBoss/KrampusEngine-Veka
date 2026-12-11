#include "EditorLayer.h"

#include "Core/ContentPath.h"

#include <algorithm>

using namespace Krampus;

namespace
{
	std::string DisplayPath(const std::filesystem::path& _path)
	{
		const auto _text = _path.generic_u8string();
		return { _text.begin(), _text.end() };
	}
}

void EditorLayer::UpdateContent()
{
	if (!contentNeedsRefresh) return;
	contentNeedsRefresh = false;
	contentError.clear();
	contentEntries.clear();
	std::error_code _error;
	for (std::filesystem::directory_iterator _it(contentFolder, _error), _end; !_error && _it != _end; _it.increment(_error))
	{
		std::error_code _entryError;
		if (IsInternalPath(_it->path()) || _it->is_symlink(_entryError) || _entryError) continue;
		const bool _folder = _it->is_directory(_entryError);
		if (_folder || (_it->is_regular_file(_entryError) && ContentPath::KindOf(_it->path())))
			contentEntries.push_back({ this, _it->path(), _folder });
	}
	if (_error) contentError = "Cannot read this folder.";
	std::sort(contentEntries.begin(), contentEntries.end(), [](const ContentEntry& _left, const ContentEntry& _right)
	{
		if (_left.folder != _right.folder) return _left.folder;
		return _left.path.filename() < _right.path.filename();
	});
	viewportChanged = true;
}

void EditorLayer::EnterContentFolder(VekaContext*, void* _user)
{
	const auto& _entry = *static_cast<const ContentEntry*>(_user);
	_entry.editor->contentFolder = _entry.path;
	_entry.editor->contentNeedsRefresh = true;
}

void EditorLayer::ParentContentFolder(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.contentFolder == CONTENT_DIRECTORY) return;
	_editor.contentFolder = _editor.contentFolder.parent_path();
	_editor.contentNeedsRefresh = true;
}

void EditorLayer::RefreshContentFolder(VekaContext*, void* _user)
{
	static_cast<EditorLayer*>(_user)->contentNeedsRefresh = true;
}

VekaElement* EditorLayer::BuildContentPanel()
{
	const auto _folder = DisplayPath(contentFolder);
	VekaElement* _heading[]{
		veka_help(veka_disabled(veka_button("Up", ParentContentFolder, this), contentFolder == CONTENT_DIRECTORY), "Open the parent Content folder."),
		veka_text(_folder.c_str()), veka_spacer(),
		veka_help(veka_button("Refresh", RefreshContentFolder, this), "Find assets added or removed on disk."),
	};
	VekaElement* _files;
	if (!contentEntries.empty())
	{
		std::vector<VekaElement*> _tiles;
		_tiles.reserve(contentEntries.size());
		for (ContentEntry& _entry : contentEntries)
		{
			const std::string _name = DisplayPath(_entry.path.filename());
			const std::string _path = DisplayPath(_entry.path);
			VekaElement* _tile;
			if (_entry.folder)
				_tile = veka_help(veka_button(_name.c_str(), EnterContentFolder, &_entry), _path.c_str());
			else
			{
				const auto* _kind = ContentPath::KindOf(_entry.path);
				VekaElement* _lines[]{ veka_text(_name.c_str()), veka_font(veka_text(_kind->label), VEKA_FONT_FOOTNOTE) };
				_tile = veka_padding(veka_vstack(3.f, _lines, std::size(_lines)), 7.f);
				_tile = veka_help(veka_background_paint(_tile, veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY)), _path.c_str());
				_tile = veka_draggable(_tile, "krampus.asset", reinterpret_cast<const std::uint8_t*>(_path.data()), _path.size());
			}
			_tiles.push_back(veka_frame(_tile, -1.f, 46.f));
		}
		const VekaGridItem _column{ VEKA_GRID_ITEM_KIND_ADAPTIVE, 136.f, 220.f };
		_files = veka_lazy_vgrid(&_column, 1, 4.f, 4.f, _tiles.data(), _tiles.size());
		// The dock also asks for the panel's ideal size without a width constraint.
		const VekaParam _limit[]{ { "maxWidth", veka_number(static_cast<double>(window.getSize().x)) } };
		_files = veka_modifier(_files, "frame", _limit, std::size(_limit));
	}
	else _files = veka_text(contentError.empty() ? "No assets in this folder." : contentError.c_str());
	VekaElement* _body[]{ veka_hstack(5.f, _heading, std::size(_heading)), veka_divider(), veka_scroll_view(VEKA_SCROLL_VERTICAL, _files) };
	return veka_padding(veka_vstack(4.f, _body, std::size(_body)), 5.f);
}
