#pragma once

#include <veka.h>
#include <filesystem>

namespace Krampus::VekaUI
{
	inline constexpr char ContentDragKind[] = "krampus.asset";
	std::filesystem::path DroppedContentPath(const VekaDragItem* _items, std::size_t _count);
}
