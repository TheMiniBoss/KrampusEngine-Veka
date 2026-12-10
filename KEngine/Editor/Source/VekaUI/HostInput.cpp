#include "HostInput.h"

namespace
{
	using Key = sf::Keyboard::Key;

	std::uint32_t Modifiers(bool _shift, bool _control, bool _alt, bool _system)
	{
		return (_shift ? VEKA_MODIFIER_SHIFT : 0u)
			| (_control ? VEKA_MODIFIER_CONTROL : 0u)
			| (_alt ? VEKA_MODIFIER_OPTION : 0u)
			| (_system ? VEKA_MODIFIER_META : 0u);
	}

	std::uint32_t PointerModifiers()
	{
		const auto _down = [](Key _left, Key _right)
		{
			return sf::Keyboard::isKeyPressed(_left) || sf::Keyboard::isKeyPressed(_right);
		};
		return Modifiers(_down(Key::LShift, Key::RShift), _down(Key::LControl, Key::RControl),
			_down(Key::LAlt, Key::RAlt), _down(Key::LSystem, Key::RSystem));
	}

	bool IsModifier(Key _key)
	{
		return _key == Key::LShift || _key == Key::RShift || _key == Key::LControl || _key == Key::RControl
			|| _key == Key::LAlt || _key == Key::RAlt || _key == Key::LSystem || _key == Key::RSystem;
	}

	std::uint32_t VekaKey(Key _key)
	{
		const auto _offset = [_key](Key _first) { return static_cast<std::uint32_t>(static_cast<int>(_key) - static_cast<int>(_first)); };
		if (_key >= Key::A && _key <= Key::Z) return 'a' + _offset(Key::A);
		if (_key >= Key::Num0 && _key <= Key::Num9) return '0' + _offset(Key::Num0);
		if (_key >= Key::Numpad0 && _key <= Key::Numpad9) return '0' + _offset(Key::Numpad0);
		if (_key >= Key::F1 && _key <= Key::F15) return VEKA_KEY_F1 + _offset(Key::F1);
		switch (_key)
		{
		case Key::Enter: return VEKA_KEY_ENTER;
		case Key::Tab: return VEKA_KEY_TAB;
		case Key::Escape: return VEKA_KEY_ESCAPE;
		case Key::Backspace: return VEKA_KEY_BACKSPACE;
		case Key::Delete: return VEKA_KEY_DELETE;
		case Key::Insert: return VEKA_KEY_INSERT;
		case Key::Left: return VEKA_KEY_LEFT;
		case Key::Right: return VEKA_KEY_RIGHT;
		case Key::Up: return VEKA_KEY_UP;
		case Key::Down: return VEKA_KEY_DOWN;
		case Key::Home: return VEKA_KEY_HOME;
		case Key::End: return VEKA_KEY_END;
		case Key::PageUp: return VEKA_KEY_PAGE_UP;
		case Key::PageDown: return VEKA_KEY_PAGE_DOWN;
		case Key::Space: return ' ';
		case Key::Comma: return ',';
		case Key::Period: return '.';
		case Key::Hyphen:
		case Key::Subtract: return '-';
		case Key::Equal: return '=';
		case Key::Add: return '+';
		case Key::Multiply: return '*';
		case Key::Slash:
		case Key::Divide: return '/';
		case Key::Backslash: return '\\';
		case Key::Semicolon: return ';';
		case Key::Apostrophe: return '\'';
		case Key::Grave: return '`';
		case Key::LBracket: return '[';
		case Key::RBracket: return ']';
		default: return 0;
		}
	}

	template <typename Event>
	std::optional<VekaHostEvent> KeyEvent(const Event& _key, VekaHostEventKind _kind)
	{
		VekaHostEvent _result{};
		_result.modifiers = Modifiers(_key.shift, _key.control, _key.alt, _key.system);
		if (IsModifier(_key.code))
		{
			_result.kind = VEKA_HOST_EVENT_KIND_MODIFIERS;
			return _result;
		}
		_result.kind = _kind;
		_result.key = VekaKey(_key.code);
		if (_result.key == 0) return std::nullopt;
		return _result;
	}

	VekaHostEvent PointerEvent(VekaHostEventKind _kind, sf::Vector2i _position)
	{
		VekaHostEvent _result{};
		_result.kind = _kind;
		_result.x = static_cast<float>(_position.x);
		_result.y = static_cast<float>(_position.y);
		_result.modifiers = PointerModifiers();
		return _result;
	}

	template <typename Event>
	std::optional<VekaHostEvent> ButtonEvent(const Event& _event, VekaHostEventKind _kind)
	{
		VekaHostEvent _result = PointerEvent(_kind, _event.position);
		switch (_event.button)
		{
		case sf::Mouse::Button::Left: _result.button = 0; break;
		case sf::Mouse::Button::Right: _result.button = 1; break;
		case sf::Mouse::Button::Middle: _result.button = 2; break;
		default: return std::nullopt;
		}
		return _result;
	}
}

std::optional<VekaHostEvent> Krampus::VekaUI::TranslateEvent(const sf::Event& _event)
{
	if (const auto* _move = _event.getIf<sf::Event::MouseMoved>())
		return PointerEvent(VEKA_HOST_EVENT_KIND_POINTER_MOVED, _move->position);
	if (const auto* _pressed = _event.getIf<sf::Event::MouseButtonPressed>())
		return ButtonEvent(*_pressed, VEKA_HOST_EVENT_KIND_POINTER_DOWN);
	if (const auto* _released = _event.getIf<sf::Event::MouseButtonReleased>())
		return ButtonEvent(*_released, VEKA_HOST_EVENT_KIND_POINTER_UP);
	if (const auto* _wheel = _event.getIf<sf::Event::MouseWheelScrolled>())
	{
		VekaHostEvent _result = PointerEvent(VEKA_HOST_EVENT_KIND_SCROLL, _wheel->position);
		constexpr float pointsPerNotch = 60.0f;
		if (_wheel->wheel == sf::Mouse::Wheel::Vertical) _result.dy = -_wheel->delta * pointsPerNotch;
		else _result.dx = _wheel->delta * pointsPerNotch;
		return _result;
	}
	if (const auto* _pressed = _event.getIf<sf::Event::KeyPressed>())
		return KeyEvent(*_pressed, VEKA_HOST_EVENT_KIND_KEY_DOWN);
	if (const auto* _released = _event.getIf<sf::Event::KeyReleased>())
		return KeyEvent(*_released, VEKA_HOST_EVENT_KIND_KEY_UP);

	VekaHostEvent _result{};
	if (const auto* _text = _event.getIf<sf::Event::TextEntered>())
	{
		_result.kind = VEKA_HOST_EVENT_KIND_CHAR;
		_result.character = static_cast<std::uint32_t>(_text->unicode);
	}
	else if (_event.is<sf::Event::MouseLeft>()) _result.kind = VEKA_HOST_EVENT_KIND_POINTER_LEFT;
	else if (_event.is<sf::Event::FocusGained>()) _result.kind = VEKA_HOST_EVENT_KIND_FOCUS_GAINED;
	else if (_event.is<sf::Event::FocusLost>()) _result.kind = VEKA_HOST_EVENT_KIND_FOCUS_LOST;
	else return std::nullopt;
	return _result;
}

sf::Cursor::Type Krampus::VekaUI::CursorType(VekaCursor _cursor)
{
	using Type = sf::Cursor::Type;
	switch (_cursor)
	{
	case VEKA_CURSOR_TEXT: return Type::Text;
	case VEKA_CURSOR_POINTING_HAND:
	case VEKA_CURSOR_OPEN_HAND:
	case VEKA_CURSOR_CLOSED_HAND: return Type::Hand;
	case VEKA_CURSOR_RESIZE_HORIZONTAL: return Type::SizeHorizontal;
	case VEKA_CURSOR_RESIZE_VERTICAL: return Type::SizeVertical;
	case VEKA_CURSOR_NOT_ALLOWED: return Type::NotAllowed;
	case VEKA_CURSOR_RESIZE_ALL: return Type::SizeAll;
	case VEKA_CURSOR_RESIZE_NWSE: return Type::SizeTopLeftBottomRight;
	case VEKA_CURSOR_RESIZE_NESW: return Type::SizeBottomLeftTopRight;
	case VEKA_CURSOR_CROSSHAIR: return Type::Cross;
	default: return Type::Arrow;
	}
}
