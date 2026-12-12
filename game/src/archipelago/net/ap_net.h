/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_net.h Connection to an Archipelago server. */

#ifndef ARCHIPELAGO_NET_AP_NET_H
#define ARCHIPELAGO_NET_AP_NET_H

/*
 * This header deliberately uses only the standard library: the implementation is built as C++17
 * against websocketpp and asio, which do not compile as C++20, and must not leak into game code.
 */

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace apnet {

/** An item as the server describes it: what it is, where it was found and who it belongs to. */
struct NetworkItem {
	int64_t item = 0; ///< Item id, in the namespace of the receiving player's game.
	int64_t location = 0; ///< Location id, in the namespace of the finding player's game.
	int player = 0; ///< For received items the finding player; for scouted locations the receiving player.
	unsigned flags = 0; ///< Combination of #ItemFlags.
	int index = -1; ///< Position in the received-items list; only meaningful for received items.
};

/** Classification flags carried by every network item. */
enum ItemFlags : unsigned {
	ITEM_FLAG_PROGRESSION = 1,
	ITEM_FLAG_USEFUL = 2,
	ITEM_FLAG_TRAP = 4,
};

/** What a piece of a chat message refers to, so the game can colour it the way Archipelago clients do. */
enum class TextKind {
	Plain,
	PlayerSelf,
	PlayerOther,
	ItemProgression,
	ItemUseful,
	ItemTrap,
	ItemFiller,
	Location,
	Entrance,
	Colour, ///< An explicitly named colour, see #TextPart::colour.
};

/** One run of text inside a chat message. */
struct TextPart {
	TextKind kind = TextKind::Plain;
	std::string text;
	std::string colour; ///< Archipelago colour name; only set for #TextKind::Colour.
};

/** Connection progress, from nothing to a usable slot connection. */
enum class State {
	Disconnected,
	SocketConnecting,
	SocketConnected,
	RoomInfo,
	SlotConnected,
};

/** Callbacks raised from within #Client::Poll, always on the calling thread. */
struct Callbacks {
	std::function<void()> on_room_info; ///< The server is ready for #Client::ConnectSlot.
	std::function<void(const std::string &slot_data_json, const std::set<int64_t> &checked)> on_slot_connected;
	std::function<void(const std::vector<std::string> &errors)> on_slot_refused;
	std::function<void(const std::vector<NetworkItem> &items)> on_items_received;
	std::function<void(const std::vector<NetworkItem> &items)> on_location_info;
	std::function<void(const std::vector<int64_t> &locations)> on_locations_checked;
	std::function<void(const std::string &bounce_json)> on_bounced;
	std::function<void(const std::vector<TextPart> &message, bool concerns_self)> on_print; ///< `concerns_self` is false for messages that are only about other players.
	std::function<void(const std::string &reason)> on_disconnected;
};

/** A connection to one Archipelago room, driven by calling #Poll regularly. */
class Client {
public:
	/**
	 * Start connecting to a server.
	 * @param uuid Stable identifier for this installation.
	 * @param game The game name the slot was generated for.
	 * @param uri Server address, with or without a ws:// or wss:// scheme.
	 * @param callbacks Event handlers; they may be left empty.
	 */
	Client(const std::string &uuid, const std::string &game, const std::string &uri, Callbacks callbacks);
	~Client();

	Client(const Client &) = delete;
	Client &operator=(const Client &) = delete;

	/** Process network traffic and raise callbacks. */
	void Poll();

	State GetState() const;

	bool ConnectSlot(const std::string &name, const std::string &password, const std::vector<std::string> &tags);
	bool ConnectUpdateTags(const std::vector<std::string> &tags);
	bool LocationChecks(const std::vector<int64_t> &locations);
	bool LocationScouts(const std::vector<int64_t> &locations);
	bool StatusGoal();
	bool Say(const std::string &text);
	bool Bounce(const std::string &data_json, const std::vector<std::string> &tags);

	int GetPlayerNumber() const;
	std::string GetSeed() const;
	std::string GetPlayerAlias(int slot) const;
	std::string GetPlayerGame(int slot) const;
	std::string GetItemName(int64_t item, const std::string &game) const;
	std::string GetLocationName(int64_t location, const std::string &game) const;
	double GetServerTime() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

} // namespace apnet

#endif /* ARCHIPELAGO_NET_AP_NET_H */
