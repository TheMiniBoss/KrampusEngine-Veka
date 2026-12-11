#include "EditorLayer.h"
#include "ContentDrag.h"

#include "Core/ContentPath.h"

#include <algorithm>
#include <cmath>

using namespace Krampus;

namespace
{
	std::string DisplayPath(const std::filesystem::path& _path)
	{
		const auto _text = _path.generic_u8string();
		return { _text.begin(), _text.end() };
	}

	std::shared_ptr<sf::Texture> LoadContentThumbnail(const std::filesystem::path& _path)
	{
		std::error_code _error;
		if (std::filesystem::file_size(_path, _error) >= 16u * 1024u * 1024u || _error) return {};
		sf::Image _source;
		if (!_source.loadFromFile(_path)) return {};
		const auto _size = _source.getSize();
		if (!_size.x || !_size.y) return {};
		constexpr float _limit = 144.f;
		const float _scale = std::min(1.f, _limit / static_cast<float>(std::max(_size.x, _size.y)));
		const sf::Vector2u _extent{ std::max(1u, static_cast<unsigned>(std::lround(_size.x * _scale))),
			std::max(1u, static_cast<unsigned>(std::lround(_size.y * _scale))) };
		auto _texture = std::make_shared<sf::Texture>();
		if (_extent == _size) return _texture->loadFromImage(_source) ? _texture : nullptr;
		sf::Image _preview(_extent, sf::Color::Transparent);
		for (unsigned _y = 0; _y < _extent.y; ++_y)
			for (unsigned _x = 0; _x < _extent.x; ++_x)
				_preview.setPixel({ _x, _y }, _source.getPixel({ _x * _size.x / _extent.x, _y * _size.y / _extent.y }));
		return _texture->loadFromImage(_preview) ? _texture : nullptr;
	}
}

void EditorLayer::UpdateContent()
{
	if (contentNeedsRefresh)
	{
		contentNeedsRefresh = false;
		contentError.clear();
		ClearContentThumbnails();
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
	int _budget = 3;
	for (ContentEntry& _entry : contentEntries)
	{
		if (!_entry.thumbnailRequested || _entry.thumbnail.source) continue;
		_entry.thumbnailRequested = false;
		_entry.thumbnailAttempted = true;
		_entry.thumbnail.source = LoadContentThumbnail(_entry.path);
		if (_entry.thumbnail.source)
		{
			const auto _size = _entry.thumbnail.source->getSize();
			_entry.thumbnail.image = veka_texture_from_native(host, _entry.thumbnail.source->getNativeHandle(),
				_size.x, _size.y, VEKA_TEXTURE_FORMAT_RGBA8_UNORM);
			viewportChanged = true;
		}
		if (--_budget == 0) break;
	}
}

void EditorLayer::ClearContentThumbnails()
{
	for (ContentEntry& _entry : contentEntries)
	{
		veka_texture_free(_entry.thumbnail.image);
		_entry.thumbnail = {};
	}
}

void EditorLayer::RequestContentThumbnail(VekaContext*, float, float, float _width, float _height, void* _user)
{
	auto& _entry = *static_cast<ContentEntry*>(_user);
	if (_width > 0.f && _height > 0.f && !_entry.thumbnailAttempted) _entry.thumbnailRequested = true;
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
			const auto* _kind = _entry.folder ? nullptr : ContentPath::KindOf(_entry.path);
			const std::string_view _type = _kind ? _kind->folder : "";
			VekaElement* _picture;
			if (_entry.thumbnail.image)
			{
				const sf::Vector2f _size(_entry.thumbnail.source->getSize());
				const sf::Vector2f _fit = _size * (52.f / std::max(_size.x, _size.y));
				auto* _image = veka_image_texture_filter(veka_image_texture(_entry.thumbnail.image), VEKA_FILTER_AUTO);
				_picture = veka_frame(veka_modifier(_image, "resizable", nullptr, 0), _fit.x, _fit.y);
			}
			else
			{
				const char* _symbol = _entry.folder ? "folder.fill" : _type == "Textures" ? "photo" : _type == "Audio" ? "music.note" : "doc";
				const VekaColor _tint = _entry.folder ? VekaColor{ 0.98f, 0.75f, 0.33f, 1.f } : VekaColor{ 0.63f, 0.72f, 0.84f, 1.f };
				_picture = veka_frame(veka_foreground(veka_font(veka_image_system(_symbol), VEKA_FONT_LARGE_TITLE), _tint), 40.f, 40.f);
			}
			VekaElement* _label = _entry.folder ? veka_button(_name.c_str(), EnterContentFolder, &_entry) : veka_text(_name.c_str());
			VekaElement* _lines[]{ veka_frame(_picture, -1.f, 54.f), _label };
			auto* _tile = veka_padding(veka_vstack(4.f, _lines, std::size(_lines)), 4.f);
			_tile = veka_help(veka_background_paint(_tile, veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY)), _path.c_str());
			if (_entry.folder) _tile = veka_on_tap(_tile, EnterContentFolder, &_entry);
			else _tile = veka_draggable(_tile, VekaUI::ContentDragKind, reinterpret_cast<const std::uint8_t*>(_path.data()), _path.size());
			_tile = veka_frame(_tile, -1.f, 94.f);
			if (_type == "Textures" && !_entry.thumbnailAttempted)
				_tile = veka_on_geometry_change(_tile, RequestContentThumbnail, &_entry);
			_tiles.push_back(_tile);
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
