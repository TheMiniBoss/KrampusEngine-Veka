#pragma once

#include <filesystem>

#include "Utilities/Math/Transform.h"

namespace Krampus
{
	class Actor;
	struct EditorContext;

	Actor* SpawnAssetActor(EditorContext& _context, const std::filesystem::path& _file, const FVector2& _position);
}
