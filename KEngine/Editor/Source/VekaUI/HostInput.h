#pragma once

#include <SFML/Window/Cursor.hpp>
#include <SFML/Window/Event.hpp>
#include <veka.h>

#ifndef VEKA_CURSOR_DEFAULT
#error The KrampusEngine Veka editor requires the Veka 0.26.0 SDK or newer.
#endif

#include <optional>

namespace Krampus::VekaUI
{
	std::optional<VekaHostEvent> TranslateEvent(const sf::Event& _event);
	sf::Cursor::Type CursorType(VekaCursor _cursor);
}
