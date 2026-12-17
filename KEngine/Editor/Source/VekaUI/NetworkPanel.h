#pragma once

#include "Utilities/System/Event.h"
#include <veka.h>

#include <array>
#include <chrono>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Krampus
{
	class Engine;
	struct NetMessage;

	class NetworkPanel
	{
	public:
		explicit NetworkPanel(Engine& _engine);
		void Setup(VekaContext* _context);
		void Update(const char* _layout, bool _immersive);
		VekaElement* Build();

	private:
		enum class Action { Host, Join, Disconnect, SearchLan, JoinLan, StartSteam, HostSteam, Invite, SearchSteam,
			JoinLobby, JoinSteamId, Kick, SetShared, AddShared, Send, Clear, Count };
		struct Command { NetworkPanel* panel; Action action; };
		struct Row
		{
			std::string key;
			std::array<std::string, 3> cells;
			bool operator==(const Row&) const = default;
		};
		struct Table
		{
			std::vector<Row> rows;
			VekaState* selection = nullptr;
			std::string SelectedKey(VekaContext* _context) const;
			bool Replace(std::vector<Row> _rows);
		};
		struct Message { std::int64_t id; std::string text; };
		struct Status
		{
			std::string connection, players, disconnectReason, steam, sent, received;
			bool offline = true, host = false, searching = false, steamReady = false;
			bool operator==(const Status&) const = default;
		};
		static VekaElement* Body(VekaContext* _context, void* _user);
		static VekaElement* Cell(VekaContext*, std::size_t _row, std::size_t _column, void* _user);
		static VekaElement* LogRow(VekaContext*, std::size_t _row, void* _user);
		static void RunAction(VekaContext* _context, void* _user);
		static void EditName(VekaContext* _context, bool _editing, void* _user);
		static void CommitName(VekaContext* _context, void* _user);
		void HandleAction(VekaContext* _context, Action _action);
		void ApplyPreferences(VekaContext* _context);
		void LogMessage(const NetMessage& _message);
		void Refresh();
		VekaElement* BuildView(VekaContext* _context);
		VekaElement* BuildConnection();
		VekaElement* BuildLan(VekaContext* _context);
		VekaElement* BuildSteam(VekaContext* _context);
		VekaElement* BuildPlayers(VekaContext* _context);
		VekaElement* BuildShared();
		VekaElement* BuildMessages(VekaContext* _context);
		VekaElement* Button(const char* _title, Action _action, const char* _help, bool _disabled = false);
		static VekaElement* Grid(Table& _table, std::span<const VekaTableColumn> _columns, const char* _empty);

		Engine& engine;
		ListenerHandle messageListener;
		std::unique_ptr<VekaShared, decltype(&veka_shared_free)> model{ nullptr, veka_shared_free };
		std::array<Command, static_cast<std::size_t>(Action::Count)> commands;
		std::array<VekaState*, 7> sections{};
		VekaState *name = nullptr, *port = nullptr, *address = nullptr, *friendsOnly = nullptr, *steamId = nullptr;
		VekaState *sharedKey = nullptr, *sharedValue = nullptr, *messageName = nullptr, *messageValue = nullptr, *filter = nullptr;
		Table lanGames, steamLobbies, players, shared;
		Status status;
		std::deque<Message> messages;
		std::vector<Message> filteredMessages;
		std::int64_t nextMessage = 0;
		bool logChanged = false;
		bool wasVisible = false;
		bool selected = false;
		std::string lastLayout;
		std::chrono::steady_clock::time_point nextUpdate;
	};
}
