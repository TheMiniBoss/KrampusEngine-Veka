#include "NetworkPanel.h"
#include "Core/Engine.h"
#include "DockLayout.h"
#include "Network/NetworkManager.h"
#include "TextFilter.h"

#include <algorithm>
#include <format>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <utility>

using namespace Krampus;

namespace
{
	std::string Text(VekaContext* _context, VekaState* _state)
	{
		const char* _text = veka_state_get_string(_context, _state);
		return _text ? _text : "";
	}

	std::string Describe(const PropertyValue& _value)
	{
		return std::visit([](const auto& _v) -> std::string
		{
			using Value = std::decay_t<decltype(_v)>;
			if constexpr (std::is_same_v<Value, bool>) return _v ? "true" : "false";
			else if constexpr (std::is_same_v<Value, int>) return std::to_string(_v);
			else if constexpr (std::is_same_v<Value, float>) return std::format("{:.3g}", _v);
			else if constexpr (std::is_same_v<Value, std::string>) return std::format("\"{}\"", _v);
			else if constexpr (std::is_same_v<Value, FVector2>) return std::format("({:.3g}, {:.3g})", _v.x, _v.y);
			else return std::format("color({}, {}, {}, {})", static_cast<int>(_v.r), static_cast<int>(_v.g),
				static_cast<int>(_v.b), static_cast<int>(_v.a));
		}, _value);
	}

	PropertyValue Parse(const std::string& _text)
	{
		if (_text == "true") return true;
		if (_text == "false") return false;
		try
		{
			std::size_t _used = 0;
			const int _integer = std::stoi(_text, &_used);
			if (_used == _text.size()) return _integer;
			const float _real = std::stof(_text, &_used);
			if (_used == _text.size()) return _real;
		}
		catch (const std::exception&) { }
		return _text;
	}

	std::string Bytes(double _bytes)
	{
		if (_bytes < 1024.0) return std::format("{:.0f} B", _bytes);
		if (_bytes < 1024.0 * 1024.0) return std::format("{:.1f} KB", _bytes / 1024.0);
		return std::format("{:.1f} MB", _bytes / (1024.0 * 1024.0));
	}

	std::string LanKey(const NetLanGame& _game)
	{
		return std::format("{}:{}#{}", _game.address, _game.port, _game.session);
	}

	VekaElement* Stack(std::initializer_list<VekaElement*> _views)
	{
		return veka_vstack_aligned(6.f, VEKA_ALIGNMENT_LEADING, _views.begin(), _views.size());
	}

	VekaElement* Controls(std::initializer_list<VekaElement*> _views)
	{
		return veka_overflow_stack(5.f, _views.begin(), _views.size());
	}

	VekaElement* LeadingFrame(VekaElement* _view, double _width)
	{
		const VekaParam _frame[]{ { "maxWidth", veka_number(_width) }, { "alignment", veka_string("leading") } };
		return veka_modifier(_view, "frame", _frame, std::size(_frame));
	}

	VekaElement* Field(const char* _label, VekaState* _state, const char* _help)
	{
		return Stack({ veka_text(_label), LeadingFrame(veka_help(veka_text_field(_label, _state), _help), 360.0) });
	}
}

NetworkPanel::NetworkPanel(Engine& _engine) : engine(_engine)
{
	for (std::size_t _i = 0; _i < commands.size(); ++_i) commands[_i] = { this, static_cast<Action>(_i) };
}

void NetworkPanel::Setup(VekaContext* _context)
{
	const auto& _settings = engine.GetSettings().network;
	name = veka_state_new_string(_context, engine.GetNetwork()->playerName.c_str());
	port = veka_state_new_int(_context, std::clamp(_settings.port, 1, 65535));
	address = veka_state_new_string(_context, _settings.address.c_str());
	friendsOnly = veka_state_new_bool(_context, _settings.steamFriendsOnly);
	steamId = veka_state_new_string(_context, "");
	sharedKey = veka_state_new_string(_context, "score");
	sharedValue = veka_state_new_string(_context, "0");
	messageName = veka_state_new_string(_context, "Hello");
	messageValue = veka_state_new_string(_context, "");
	filter = veka_state_new_string(_context, "");
	for (std::size_t _i = 0; _i < sections.size(); ++_i) sections[_i] = veka_state_new_bool(_context, _i != 5);
	for (auto* _table : { &lanGames, &steamLobbies, &players, &shared })
		_table->selection = veka_state_new_int(_context, -1);
	model.reset(veka_shared_new());
}

std::string NetworkPanel::Table::SelectedKey(VekaContext* _context) const
{
	const auto _index = veka_state_get_int(_context, selection);
	return _index >= 0 && static_cast<std::size_t>(_index) < rows.size() ? rows[_index].key : std::string{};
}

bool NetworkPanel::Table::Replace(std::vector<Row> _rows)
{
	if (rows == _rows) return false;
	const auto _selected = SelectedKey(nullptr);
	rows = std::move(_rows);
	const auto _newRow = std::ranges::find(rows, _selected, &Row::key);
	const auto _index = _newRow == rows.end() ? -1 : _newRow - rows.begin();
	if (_index != veka_state_get_int(nullptr, selection)) veka_state_set_int(nullptr, selection, _index);
	return true;
}

void NetworkPanel::ApplyPreferences(VekaContext* _context)
{
	auto& _settings = engine.GetSettings().network;
	_settings.port = static_cast<int>(std::clamp<std::int64_t>(veka_state_get_int(_context, port), 1, 65535));
	_settings.address = Text(_context, address);
	_settings.steamFriendsOnly = veka_state_get_bool(_context, friendsOnly);
	engine.GetNetwork()->steamFriendsOnly = _settings.steamFriendsOnly;
}

void NetworkPanel::EditName(VekaContext* _context, bool _editing, void* _user)
{
	if (!_editing) CommitName(_context, _user);
}

void NetworkPanel::CommitName(VekaContext* _context, void* _user)
{
	auto& _panel = *static_cast<NetworkPanel*>(_user);
	auto& _net = *_panel.engine.GetNetwork();
	const auto _draft = Text(_context, _panel.name);
	if (_draft != _net.playerName) _net.SetPlayerName(_draft);
	_panel.engine.GetSettings().network.playerName = _net.playerName;
	if (_draft != _net.playerName) veka_state_set_string(_context, _panel.name, _net.playerName.c_str());
}

void NetworkPanel::Update(const char* _layout, bool _immersive)
{
	if (_layout && lastLayout != _layout)
	{
		lastLayout = _layout;
		selected = DockPanelIsSelected(lastLayout, "network");
	}
	const bool _visible = selected && !_immersive;
	const bool _opened = _visible && !wasVisible;
	wasVisible = _visible;
	if (!_visible) return;
	if (!messageListener) messageListener = engine.GetNetwork()->onMessage.AddListener(this, &NetworkPanel::LogMessage);
	ApplyPreferences(nullptr);
	const auto _now = std::chrono::steady_clock::now();
	if (_opened || _now >= nextUpdate)
	{
		nextUpdate = _now + std::chrono::milliseconds(250);
		Refresh();
	}
}

void NetworkPanel::Refresh()
{
	auto& _net = *engine.GetNetwork();
	const bool _online = _net.IsOnline();
	const auto& _stats = _net.GetStats();
	const bool _steamReady = _net.IsSteamReady();
	Status _status{
		_net.GetStatusText(),
		_online ? std::format("Player {} · {} in the game{}", _net.GetLocalId(), _net.GetPlayerCount(),
			_net.IsUdpReady() ? "" : " · UDP not ready, using TCP") : "Not in a game",
		_online ? "" : _net.GetDisconnectReason(),
		_steamReady ? _net.GetSteamName() : _net.GetSteamError(),
		std::format("Sent {}/s · {} · {} packets", Bytes(_stats.sentPerSecond), Bytes(static_cast<double>(_stats.bytesSent)), _stats.packetsSent),
		std::format("Received {}/s · {} · {} packets", Bytes(_stats.receivedPerSecond), Bytes(static_cast<double>(_stats.bytesReceived)), _stats.packetsReceived),
		_net.GetRole() == NetRole::Offline, _net.IsHost(), _net.IsSearchingLan(), _steamReady,
	};
	bool _changed = _status != status;
	status = std::move(_status);
	std::vector<Row> _lan, _lobbies, _players, _shared;
	for (const auto& _game : _net.GetLanGames())
		_lan.push_back({ LanKey(_game), { std::format("{} by {}", _game.gameName, _game.hostName),
			std::format("{}:{}", _game.address, _game.port), std::format("{}/{}", _game.players, _game.maxPlayers) } });
	for (const auto& _lobby : _net.GetSteamLobbies())
		_lobbies.push_back({ std::to_string(_lobby.id), { _lobby.name, std::to_string(_lobby.host), std::format("{}/{}", _lobby.players, _lobby.maxPlayers) } });
	if (_online)
		for (const auto& _player : _net.GetPlayers())
			_players.push_back({ std::to_string(_player.id), { _player.name + (_player.isHost ? " (host)" : "") + (_player.isLocal ? " (you)" : ""),
				std::to_string(_player.id), _player.isHost ? "—" : std::format("{:.0f} ms", _player.pingMs) } });
	for (const auto& [_key, _value] : _net.GetSharedValues()) _shared.push_back({ _key, { _key, Describe(_value), {} } });
	_changed |= lanGames.Replace(std::move(_lan));
	_changed |= steamLobbies.Replace(std::move(_lobbies));
	_changed |= players.Replace(std::move(_players));
	_changed |= shared.Replace(std::move(_shared));
	_changed |= std::exchange(logChanged, false);
	if (_changed) veka_shared_changed(model.get());
}

void NetworkPanel::LogMessage(const NetMessage& _message)
{
	std::string _text = std::format("{} {}: {}", _message.reliable ? "TCP" : "UDP", engine.GetNetwork()->GetPlayerName(_message.sender), _message.name);
	for (const auto& _arg : _message.args) _text += " " + Describe(_arg);
	messages.push_back({ nextMessage++, std::move(_text) });
	if (messages.size() > 200) messages.pop_front();
	logChanged = true;
}

void NetworkPanel::RunAction(VekaContext* _context, void* _user)
{
	const auto& _command = *static_cast<Command*>(_user);
	_command.panel->HandleAction(_context, _command.action);
}

void NetworkPanel::HandleAction(VekaContext* _context, Action _action)
{
	auto& _net = *engine.GetNetwork();
	const bool _offline = _net.GetRole() == NetRole::Offline;
	ApplyPreferences(_context);
	switch (_action)
	{
	case Action::Host: if (_offline) _net.Host(); break;
	case Action::Join: if (_offline) _net.Join(); break;
	case Action::Disconnect: if (!_offline) _net.Disconnect(); break;
	case Action::SearchLan: if (!_net.IsSearchingLan()) _net.SearchLan(); break;
	case Action::JoinLan:
	{
		const auto& _games = _net.GetLanGames();
		const auto _game = std::ranges::find(_games, lanGames.SelectedKey(_context), LanKey);
		if (_offline && _game != _games.end()) { const auto _copy = *_game; _net.Join(_copy); }
		break;
	}
	case Action::StartSteam: _net.InitSteam(); break;
	case Action::HostSteam: if (_offline) _net.HostSteam(); break;
	case Action::Invite: if (_net.IsHost()) _net.InviteSteamFriends(); break;
	case Action::SearchSteam: _net.SearchSteam(); break;
	case Action::JoinLobby:
	{
		const auto& _lobbies = _net.GetSteamLobbies();
		const auto _lobby = std::ranges::find(_lobbies, steamLobbies.SelectedKey(_context), [](const auto& _l) { return std::to_string(_l.id); });
		if (_offline && _lobby != _lobbies.end()) _net.JoinSteamLobby(*_lobby);
		break;
	}
	case Action::JoinSteamId:
		if (const auto _id = Text(_context, steamId); _offline && !_id.empty()) _net.JoinSteam(_id);
		break;
	case Action::Kick:
	{
		const auto _players = _net.GetPlayers();
		const auto _player = std::ranges::find(_players, players.SelectedKey(_context), [](const auto& _p) { return std::to_string(_p.id); });
		if (_net.IsHost() && _player != _players.end() && !_player->isLocal) _net.Kick(_player->id);
		break;
	}
	case Action::SetShared:
		if (const auto _key = Text(_context, sharedKey); !_key.empty()) _net.SetShared(_key, Parse(Text(_context, sharedValue)));
		break;
	case Action::AddShared:
		if (const auto _key = Text(_context, sharedKey); !_key.empty()) _net.AddShared(_key, 1.f);
		break;
	case Action::Send:
	{
		const auto _name = Text(_context, messageName);
		const auto _value = Text(_context, messageValue);
		if (!_name.empty()) _net.Send(_name, _value.empty() ? std::vector<PropertyValue>{} : std::vector<PropertyValue>{ Parse(_value) });
		break;
	}
	case Action::Clear: messages.clear(); logChanged = true; break;
	case Action::Count: break;
	}
	nextUpdate = {};
}

VekaElement* NetworkPanel::Cell(VekaContext*, std::size_t _row, std::size_t _column, void* _user)
{
	const auto& _rows = static_cast<const Table*>(_user)->rows;
	if (_row >= _rows.size() || _column >= _rows[_row].cells.size()) return veka_spacer();
	const auto* _text = _rows[_row].cells[_column].c_str();
	return veka_help(veka_text(_text), _text);
}

VekaElement* NetworkPanel::Grid(Table& _table, std::span<const VekaTableColumn> _columns, const char* _empty)
{
	if (_table.rows.empty()) return veka_text(_empty);
	const float _minimum = std::accumulate(_columns.begin(), _columns.end(), 0.f,
		[](float _sum, const auto& _column) { return _sum + _column.min_width; });
	const VekaParam _frame[]{ { "minWidth", veka_number(_minimum) } };
	auto* _grid = veka_table(_table.rows.size(), _columns.data(), _columns.size(), Cell, nullptr, &_table, _table.selection);
	_grid = veka_table_grid_lines(_grid, true, false);
	_grid = veka_modifier(_grid, "frame", _frame, std::size(_frame));
	const float _height = 32.f + static_cast<float>(std::min<std::size_t>(_table.rows.size(), 5)) * 48.f;
	return veka_frame(veka_scroll_view(VEKA_SCROLL_HORIZONTAL, _grid), -1.f, _height);
}

VekaElement* NetworkPanel::Button(const char* _title, Action _action, const char* _help, bool _disabled)
{
	auto* _button = veka_button(_title, RunAction, &commands[static_cast<std::size_t>(_action)]);
	return veka_help(veka_disabled(_button, _disabled), _help);
}

VekaElement* NetworkPanel::BuildConnection()
{
	auto _format = veka_number_format();
	_format.has_range = true;
	_format.min = 1.0;
	_format.max = 65535.0;
	auto* _name = veka_on_submit(veka_on_editing_changed(veka_text_field("Player name", name), EditName, this), CommitName, this);
	_name = LeadingFrame(veka_help(_name, "Name seen by the other players. Applied when you finish editing."), 360.0);
	auto* _port = veka_disabled(veka_int_field("Port", port, &_format), !status.offline);
	_port = LeadingFrame(veka_help(_port, "TCP and UDP port for hosting and joining."), 120.0);
	return Stack({
		veka_text(status.connection.c_str()),
		veka_text(status.players.c_str()),
		Stack({ veka_text("Player name"), _name }),
		veka_disabled(Field("Host address", address, "IP address or computer name of the host to join."), !status.offline),
		Stack({ veka_text("Port"), _port }),
		Controls({ Button("Host", Action::Host, "Host a TCP and UDP game on this port.", !status.offline),
			Button("Join", Action::Join, "Connect to the host address on this port.", !status.offline),
			Button("Disconnect", Action::Disconnect, "Leave the current game or cancel the connection.", status.offline) }),
	});
}

VekaElement* NetworkPanel::BuildLan(VekaContext* _context)
{
	const VekaTableColumn _columns[]{ { "Game", 85.f, 145.f, 700.f, false, 1.f },
		{ "Address", 100.f, 145.f, 340.f, false, 0.f }, { "Players", 50.f, 68.f, 100.f, false, 0.f } };
	const auto _port = std::format("Discovery port {}", engine.GetNetwork()->discoveryPort);
	return Stack({ veka_text(_port.c_str()), Grid(lanGames, _columns, status.searching ? "Looking for games…" : "No LAN games found."),
		Controls({ Button(status.searching ? "Searching…" : "Search LAN", Action::SearchLan, "Look for Krampus games on your local network.", status.searching),
			Button("Join selected game", Action::JoinLan, "Join the selected LAN game.", !status.offline || lanGames.SelectedKey(_context).empty()) }) });
}

VekaElement* NetworkPanel::BuildSteam(VekaContext* _context)
{
	if (!SteamNet::IsCompiled()) return veka_text("This build has no Steamworks SDK.");
	if (!status.steamReady)
		return Stack({ veka_text(status.steam.empty() ? "The Steam client must be running." : status.steam.c_str()),
			Button("Start Steam", Action::StartSteam, "Connect Krampus to the running Steam client.") });
	const VekaTableColumn _columns[]{ { "Host", 75.f, 135.f, 400.f, false, 1.f },
		{ "Steam ID", 112.f, 160.f, 360.f, false, 0.f }, { "Players", 50.f, 68.f, 100.f, false, 0.f } };
	return Stack({ veka_text(std::format("Steam: {}", status.steam).c_str()),
		veka_help(veka_toggle("Friends only", friendsOnly), "Make hosted Steam lobbies visible to friends only."),
		Controls({ Button("Host on Steam", Action::HostSteam, "Open a game through Steam.", !status.offline),
			Button("Invite friends", Action::Invite, "Open the Steam invite overlay for the game you host.", !status.host),
			Button("Find lobbies", Action::SearchSteam, "Search for Steam lobbies of this game.") }),
		Grid(steamLobbies, _columns, "No Steam lobbies listed."),
		Button("Join selected lobby", Action::JoinLobby, "Connect to the host of the selected lobby.", !status.offline || steamLobbies.SelectedKey(_context).empty()),
		Field("Host SteamID64", steamId, "The SteamID64 of a host to join directly."),
		Button("Join ID", Action::JoinSteamId, "Connect to this host through Steam.", !status.offline || Text(_context, steamId).empty()),
	});
}

VekaElement* NetworkPanel::BuildPlayers(VekaContext* _context)
{
	const VekaTableColumn _columns[]{ { "Player", 145.f, 200.f, 700.f, false, 1.f },
		{ "ID", 38.f, 48.f, 82.f, false, 0.f }, { "Ping", 50.f, 72.f, 150.f, false, 0.f } };
	const auto _selected = players.SelectedKey(_context);
	auto* _table = Grid(players, _columns, "Not in a game.");
	if (!status.disconnectReason.empty())
		return Stack({ _table, veka_text(std::format("Last game ended: {}", status.disconnectReason).c_str()) });
	return Stack({ _table, Button("Kick selected player", Action::Kick, "Remove the selected remote player from the game you host.",
		!status.host || _selected.empty() || _selected == std::to_string(engine.GetNetwork()->GetLocalId())) });
}

VekaElement* NetworkPanel::BuildShared()
{
	const VekaTableColumn _columns[]{ { "Key", 60.f, 110.f, 400.f, false, 1.f }, { "Value", 65.f, 150.f, 600.f, false, 1.f } };
	return Stack({ Grid(shared, _columns, "No shared values."),
		Field("Key", sharedKey, "Name of the value shared with every player."),
		Field("Value", sharedValue, "A number, true, false or text. The host keeps the shared value."),
		Controls({ Button("Set", Action::SetShared, "Set the shared value for this key."),
			Button("+1", Action::AddShared, "Increment the shared value for this key.") }) });
}

VekaElement* NetworkPanel::LogRow(VekaContext*, std::size_t _row, void* _user)
{
	const auto& _log = static_cast<NetworkPanel*>(_user)->filteredMessages;
	if (_row >= _log.size()) return veka_spacer();
	return veka_id(LeadingFrame(veka_text(_log[_row].text.c_str()), std::numeric_limits<double>::infinity()), _log[_row].id);
}

VekaElement* NetworkPanel::BuildMessages(VekaContext* _context)
{
	const TextFilter _filter(Text(_context, filter));
	filteredMessages.clear();
	for (const auto& _message : messages)
		if (_filter.Matches(_message.text)) filteredMessages.push_back(_message);
	VekaElement* _rows[]{ veka_for_each(filteredMessages.size(), LogRow, this) };
	auto* _log = veka_scroll_view(VEKA_SCROLL_VERTICAL, veka_lazy_vstack(3.f, _rows, std::size(_rows)));
	_log = veka_frame(veka_default_scroll_anchor(_log, 0.f, 1.f), -1.f, 160.f);
	return Stack({ Field("Message name", messageName, "Name received by matching Network Events components."),
		Field("Argument", messageValue, "Optional number, boolean or text sent with the message."),
		Button("Send to all", Action::Send, "Send the message to every player including this one."),
		Field("Filter messages", filter, "Separate search alternatives with commas. A leading minus excludes a term."),
		Button("Clear", Action::Clear, "Clear the retained message log."), _log });
}

VekaElement* NetworkPanel::Body(VekaContext* _context, void* _user)
{
	auto& _panel = *static_cast<NetworkPanel*>(_user);
	veka_shared_read(_panel.model.get());
	return _panel.BuildView(_context);
}

VekaElement* NetworkPanel::BuildView(VekaContext* _context)
{
	auto* _sections = Stack({
		veka_disclosure_group("Connection", sections[0], BuildConnection()),
		veka_disclosure_group("Games on the LAN", sections[1], BuildLan(_context)),
		veka_disclosure_group("Steam", sections[2], BuildSteam(_context)),
		veka_disclosure_group("Players", sections[3], BuildPlayers(_context)),
		veka_disclosure_group("Shared values", sections[4], BuildShared()),
		veka_disclosure_group("Traffic", sections[5], Stack({ veka_text(status.sent.c_str()), veka_text(status.received.c_str()) })),
		veka_disclosure_group("Messages", sections[6], BuildMessages(_context)),
	});
	return veka_scroll_view(VEKA_SCROLL_VERTICAL, LeadingFrame(veka_padding(_sections, 8.f), std::numeric_limits<double>::infinity()));
}

VekaElement* NetworkPanel::Build()
{
	return veka_view(nullptr, Body, this);
}
