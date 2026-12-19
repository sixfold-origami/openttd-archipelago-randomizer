/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_session.cpp The live connection to the Archipelago server and the game's side of it. */

#include "../stdafx.h"
#include "ap_session.h"
#include "ap_items.h"
#include "ap_company.h"
#include "ap_contracts.h"
#include "ap_ruins.h"
#include "ap_stars.h"
#include "ap_state.h"
#include "ap_world.h"
#include "../3rdparty/nlohmann/json.hpp"
#include "../company_base.h"
#include "../console_func.h"
#include "../core/utf8.hpp"
#include "../debug.h"
#include "../fileio_func.h"
#include "../ini_type.h"
#include "../network/network_func.h"
#include "../openttd.h"
#include "../saveload/saveload.h"
#include "../settings_type.h"
#include "../table/control_codes.h"
#include "../timer/timer.h"
#include "../timer/timer_game_realtime.h"
#include "../viewport_func.h"
#include "../window_func.h"

#include <memory>
#include <optional>
#include <random>

#include "../safeguards.h"

using json = nlohmann::json;

/** Game name the Archipelago world registers under. */
static const std::string AP_GAME_NAME = "OpenTTD";
static const char *AP_CONFIG_FILE = "archipelago.cfg";

/** Repaint every Archipelago window; defined with the windows. */
extern void ApInvalidateWindows();

/** A slot connection that has been accepted, before its game is running. */
struct ApPendingGame {
	std::string seed;
	std::string slot;
	std::string slot_data_json;
	ApSlotData slot_data;
	bool create = false; ///< Create a new world rather than load the saved one.
	std::set<int64_t> checked; ///< Locations the server says are completed already, for example from another computer.
};

static ApConnectionSettings _ap_settings;
static std::string _ap_uuid;
static bool _ap_settings_loaded = false;

static std::unique_ptr<apnet::Client> _ap_client;
/** A client that was dropped from inside one of its own callbacks, destroyed at the next poll. */
static std::unique_ptr<apnet::Client> _ap_client_graveyard;
static std::string _ap_status_text = "Not connected";
static bool _ap_slot_connected = false;
static std::string _ap_connected_seed;
static std::optional<ApPendingGame> _ap_pending;

/** Every item the server has sent this connection, by index. */
static std::vector<apnet::NetworkItem> _ap_received;
static bool _ap_death_link_pending_kill = false;
static double _ap_last_death_link_sent = 0;

/* -------------------------------------------------------------------------------- */
/* Settings                                                                          */
/* -------------------------------------------------------------------------------- */

static void LoadConnectionSettings()
{
	if (_ap_settings_loaded) return;
	_ap_settings_loaded = true;

	IniFile ini;
	ini.LoadFromDisk(AP_CONFIG_FILE, BASE_DIR);
	const IniGroup *group = ini.GetGroup("archipelago");
	if (group != nullptr) {
		auto read = [group](std::string_view name, std::string &target) {
			const IniItem *item = group->GetItem(name);
			if (item != nullptr && item->value.has_value()) target = *item->value;
		};
		read("server", _ap_settings.server);
		read("slot", _ap_settings.slot);
		read("password", _ap_settings.password);
		read("uuid", _ap_uuid);

		std::string only_own_messages;
		read("only_own_messages", only_own_messages);
		if (!only_own_messages.empty()) _ap_settings.only_own_messages = only_own_messages != "false";

		std::string show_done;
		read("show_done", show_done);
		if (!show_done.empty()) _ap_settings.show_done = show_done != "false";
	}

	if (_ap_uuid.empty()) {
		std::random_device rd;
		std::uniform_int_distribution<int> hex(0, 15);
		for (int i = 0; i < 32; i++) _ap_uuid += "0123456789abcdef"[hex(rd)];
		ApSaveConnectionSettings();
	}
}

ApConnectionSettings &ApGetConnectionSettings()
{
	LoadConnectionSettings();
	return _ap_settings;
}

void ApSaveConnectionSettings()
{
	IniFile ini;
	IniGroup &group = ini.GetOrCreateGroup("archipelago");
	group.GetOrCreateItem("server").SetValue(_ap_settings.server);
	group.GetOrCreateItem("slot").SetValue(_ap_settings.slot);
	group.GetOrCreateItem("password").SetValue(_ap_settings.password);
	group.GetOrCreateItem("only_own_messages").SetValue(_ap_settings.only_own_messages ? "true" : "false");
	group.GetOrCreateItem("show_done").SetValue(_ap_settings.show_done ? "true" : "false");
	group.GetOrCreateItem("uuid").SetValue(_ap_uuid);
	ini.SaveToDisk(_personal_dir + AP_CONFIG_FILE);
}

/* -------------------------------------------------------------------------------- */
/* Log                                                                               */
/* -------------------------------------------------------------------------------- */

/**
 * The standard text colour closest to the one the Archipelago text client uses for part of a message.
 *
 * The chat box can only switch between the game's standard text colours within a message.
 */
static StringControlCode ChatColourCode(const apnet::TextPart &part)
{
	using apnet::TextKind;
	switch (part.kind) {
		case TextKind::PlayerSelf: return SCC_AP_MAGENTA;
		case TextKind::PlayerOther: return SCC_YELLOW;
		case TextKind::ItemProgression: return SCC_PURPLE;
		case TextKind::ItemUseful: return SCC_BLUE;
		case TextKind::ItemTrap: return SCC_RED;
		case TextKind::ItemFiller: return SCC_LTBLUE;
		case TextKind::Location: return SCC_GREEN;
		case TextKind::Entrance: return SCC_BLUE;
		case TextKind::Colour: {
			static const std::pair<const char *, StringControlCode> colours[] = {
				{"black", SCC_BLACK}, {"red", SCC_RED}, {"green", SCC_GREEN}, {"yellow", SCC_YELLOW}, {"blue", SCC_BLUE},
				{"magenta", SCC_AP_MAGENTA}, {"cyan", SCC_LTBLUE}, {"white", SCC_WHITE}, {"slateblue", SCC_BLUE},
				{"plum", SCC_PURPLE}, {"salmon", SCC_RED}, {"orange", SCC_ORANGE},
			};
			for (const auto &[name, code] : colours) {
				if (part.colour == name) return code;
			}
			return SCC_WHITE;
		}
		default: return SCC_WHITE;
	}
}

/** Show a message in the chat box at the bottom of the screen, where multiplayer chat appears. */
static void ShowInChatBox(const ApLogLine &line)
{
	if (_game_mode != GM_NORMAL) return;
	std::string text;
	for (const auto &part : line.parts) {
		auto [buf, len] = EncodeUtf8(ChatColourCode(part));
		text.append(buf, len);
		text += part.text;
	}
	NetworkAddChatMessage(TC_WHITE, _settings_client.gui.network_chat_timeout, text);
}

/**
 * Write a message to the console and, optionally, the chat box.
 * @param line The message.
 * @param in_chat_box Whether to show the message in the chat box as well.
 */
static void AddLogLine(ApLogLine line, bool in_chat_box = true)
{
	std::string plain;
	for (const auto &part : line.parts) plain += part.text;
	IConsolePrint(CC_INFO, "[AP] {}", plain);
	Debug(misc, 1, "[archipelago] {}", plain);
	if (in_chat_box) ShowInChatBox(line);
}

void ApLog(const std::string &text)
{
	AddLogLine({{apnet::TextPart{apnet::TextKind::Plain, text, {}}}});
}

/* -------------------------------------------------------------------------------- */
/* Game lifecycle                                                                    */
/* -------------------------------------------------------------------------------- */

bool ApIsLinkedToGame()
{
	return _ap_slot_connected && ApIsActive() && _ap_state.seed == _ap_connected_seed && _ap_state.slot == _ap_settings.slot;
}

void ApSaveGame(bool threaded)
{
	if (!ApIsActive()) return;
	SaveOrLoad(ApSavegameName(_ap_state.seed, _ap_state.slot), SLO_SAVE, DFT_GAME_FILE, SAVE_DIR, threaded);
}

/** Apply every received item the running game has not applied yet. */
static void ApplyPendingItems()
{
	if (!ApIsLinkedToGame()) return;

	bool changed = false;
	while (_ap_state.items_applied < static_cast<int64_t>(_ap_received.size())) {
		const apnet::NetworkItem &item = _ap_received[_ap_state.items_applied];
		std::string effect = ApApplyItem(item.item);
		if (item.item == _ap_state.slot_data.stars.visibility_item) ApMarkStarsDirty();
		_ap_state.items_applied++;
		changed = true;

		using apnet::TextKind;
		TextKind item_kind = (item.flags & apnet::ITEM_FLAG_PROGRESSION) ? TextKind::ItemProgression
				: (item.flags & apnet::ITEM_FLAG_TRAP) ? TextKind::ItemTrap
				: (item.flags & apnet::ITEM_FLAG_USEFUL) ? TextKind::ItemUseful : TextKind::ItemFiller;
		ApLogLine line;
		line.parts.push_back({TextKind::Plain, "Received ", {}});
		line.parts.push_back({item_kind, _ap_client->GetItemName(item.item, AP_GAME_NAME), {}});
		if (item.player != _ap_client->GetPlayerNumber()) {
			line.parts.push_back({TextKind::Plain, " from ", {}});
			line.parts.push_back({TextKind::PlayerOther, _ap_client->GetPlayerAlias(item.player), {}});
		}
		if (!effect.empty()) line.parts.push_back({TextKind::Plain, " (" + effect + ")", {}});
		AddLogLine(std::move(line));
	}
	if (changed) ApInvalidateWindows();
}

/**
 * Record locations that the server reports as checked.
 *
 * Once the goal is reached the server may release every remaining location at once, and those are left open so that
 * the player can still complete them.
 */
template <typename Locations>
static void TakeServerChecks(const Locations &locations)
{
	if (_ap_state.goal_reached) return;
	_ap_state.checked.insert(locations.begin(), locations.end());
}

/** Tell the server everything that happened while it could not be reached. */
static void SyncWithServer()
{
	if (!ApIsLinkedToGame()) return;

	/* A check sent just before a connection broke may never have arrived, and the server ignores the ones it already knows. */
	if (!_ap_state.checked.empty()) _ap_client->LocationChecks({_ap_state.checked.begin(), _ap_state.checked.end()});
	_ap_state.unsent.clear();
	if (_ap_state.goal_reached) _ap_client->StatusGoal();

	std::vector<std::string> tags;
	if (_ap_state.slot_data.death_link) tags.push_back("DeathLink");
	_ap_client->ConnectUpdateTags(tags);

	std::vector<int64_t> shop;
	for (const ApShopSlot &slot : _ap_state.slot_data.shop) shop.push_back(slot.location);
	if (!shop.empty()) _ap_client->LocationScouts(shop);

	ApplyPendingItems();
}

void ApOnStartGame()
{
	std::set<int64_t> checked;
	if (_ap_pending.has_value()) checked = std::move(_ap_pending->checked);
	if (_ap_pending.has_value() && _ap_pending->create && _game_mode == GM_NORMAL) {
		ApPendingGame pending = std::move(*_ap_pending);
		_ap_pending.reset();

		ApResetState();
		_ap_state.active = true;
		_ap_state.seed = pending.seed;
		_ap_state.slot = pending.slot;
		_ap_state.slot_data_json = pending.slot_data_json;
		_ap_state.slot_data = std::move(pending.slot_data);
		for (Company *c : Company::Iterate()) c->money += _ap_state.slot_data.starting_cash_bonus;
		ApLog("Created the world for slot " + _ap_state.slot);
	}
	_ap_pending.reset();

	if (!ApIsActive()) return;

	if (ApIsLinkedToGame()) TakeServerChecks(checked);
	ApEnforceGameSettings();
	ApRefreshEngineAvailability();
	if (_ap_slot_connected && !ApIsLinkedToGame()) {
		ApLog("The loaded game belongs to a different slot than the one connected; progress will not be sent.");
	}
	SyncWithServer();
	ApContractsOnStartGame();
	ApCompanyOnStartGame();
	ApTopUpStars();
	ApTopUpRuins();
	ApSaveGame();
	ApInvalidateWindows();
}

/** Load the slot's savegame, or create its world when there is none yet. */
static void StartSlotGame(ApPendingGame pending)
{
	std::string name = ApSavegameName(pending.seed, pending.slot);
	pending.create = !FioCheckFileExists(name, SAVE_DIR);

	if (pending.create) {
		std::string error = ApApplyNewGameSettings(pending.slot_data);
		if (!error.empty()) {
			_ap_status_text = "Cannot create the world: " + error;
			ApLog(_ap_status_text);
			ApInvalidateWindows();
			return;
		}
		_switch_mode = SM_NEWGAME;
	} else {
		_file_to_saveload.SetMode(FIOS_TYPE_FILE, SLO_LOAD);
		_file_to_saveload.name = FioFindFullPath(SAVE_DIR, name);
		_switch_mode = SM_LOAD_GAME;
	}
	_ap_pending = std::move(pending);
}

/* -------------------------------------------------------------------------------- */
/* Server events                                                                     */
/* -------------------------------------------------------------------------------- */

static void OnSlotConnected(const std::string &slot_data_json, const std::set<int64_t> &checked)
{
	ApPendingGame pending;
	pending.seed = _ap_client->GetSeed();
	pending.slot = _ap_settings.slot;
	pending.slot_data_json = slot_data_json;
	std::string error = ApParseSlotData(slot_data_json, pending.slot_data);
	if (!error.empty()) {
		_ap_status_text = "Cannot play this slot: " + error;
		ApLog(_ap_status_text);
		ApDisconnect();
		return;
	}

	_ap_slot_connected = true;
	_ap_connected_seed = pending.seed;
	_ap_status_text = "Connected as " + pending.slot;
	ApLog(_ap_status_text);

	if (ApIsActive() && _ap_state.seed == pending.seed && _ap_state.slot == pending.slot) {
		/* Reconnecting to the game that is already running. */
		TakeServerChecks(checked);
		SyncWithServer();
	} else {
		pending.checked = checked;
		StartSlotGame(std::move(pending));
	}
	ApInvalidateWindows();
}

static void OnItemsReceived(const std::vector<apnet::NetworkItem> &items)
{
	for (const apnet::NetworkItem &item : items) {
		if (item.index < 0) continue;
		if (static_cast<size_t>(item.index) >= _ap_received.size()) _ap_received.resize(item.index + 1);
		_ap_received[item.index] = item;
	}
	ApplyPendingItems();
}

static void OnLocationInfo(const std::vector<apnet::NetworkItem> &items)
{
	for (const apnet::NetworkItem &item : items) {
		ApScoutInfo info;
		std::string game = _ap_client->GetPlayerGame(item.player);
		info.item_name = _ap_client->GetItemName(item.item, game);
		info.player_name = _ap_client->GetPlayerAlias(item.player);
		info.flags = item.flags;
		info.for_self = item.player == _ap_client->GetPlayerNumber();
		if (ApIsLinkedToGame()) _ap_state.scouts[item.location] = std::move(info);
	}
	ApInvalidateWindows();
}

static void OnLocationsChecked(const std::vector<int64_t> &locations)
{
	if (!ApIsLinkedToGame()) return;
	TakeServerChecks(locations);
	ApTopUpStars();
	ApTopUpRuins();
	ApInvalidateWindows();
}

static void OnBounced(const std::string &bounce_json)
{
	if (!ApIsLinkedToGame() || !_ap_state.slot_data.death_link) return;
	try {
		json bounce = json::parse(bounce_json);
		bool is_death = false;
		for (const json &tag : bounce.value("tags", json::array())) is_death |= tag == "DeathLink";
		if (!is_death) return;
		const json &data = bounce.at("data");
		if (data.value("source", "") == _ap_settings.slot) return;

		std::string cause = data.value("cause", "");
		ApLog("Death Link from " + data.value("source", std::string("someone")) + (cause.empty() ? std::string{} : ": " + cause));
		_ap_death_link_pending_kill = true;
	} catch (const std::exception &) {
		/* A malformed bounce is not ours to worry about. */
	}
}

static void OnDisconnected(const std::string &reason)
{
	if (!_ap_slot_connected && _ap_client == nullptr) return;
	_ap_slot_connected = false;
	_ap_status_text = "Disconnected: " + reason;
	ApInvalidateWindows();
}

/* -------------------------------------------------------------------------------- */
/* Public interface                                                                  */
/* -------------------------------------------------------------------------------- */

void ApConnect()
{
	LoadConnectionSettings();
	ApDisconnect();

	apnet::Callbacks callbacks;
	callbacks.on_room_info = []() {
		_ap_status_text = "Logging in...";
		_ap_client->ConnectSlot(_ap_settings.slot, _ap_settings.password, {});
		ApInvalidateWindows();
	};
	callbacks.on_slot_connected = OnSlotConnected;
	callbacks.on_slot_refused = [](const std::vector<std::string> &errors) {
		std::string text;
		for (const auto &e : errors) text += (text.empty() ? "" : ", ") + e;
		ApDisconnect();
		_ap_status_text = "Refused by server: " + text;
		ApLog(_ap_status_text);
	};
	callbacks.on_items_received = OnItemsReceived;
	callbacks.on_location_info = OnLocationInfo;
	callbacks.on_locations_checked = OnLocationsChecked;
	callbacks.on_bounced = OnBounced;
	callbacks.on_print = [](const std::vector<apnet::TextPart> &parts, bool concerns_self) {
		AddLogLine({parts}, concerns_self || !_ap_settings.only_own_messages);
	};
	callbacks.on_disconnected = OnDisconnected;

	_ap_received.clear();
	_ap_status_text = "Connecting to " + _ap_settings.server + "...";
	_ap_client = std::make_unique<apnet::Client>(_ap_uuid, AP_GAME_NAME, _ap_settings.server, std::move(callbacks));
	ApInvalidateWindows();
}

void ApDisconnect()
{
	if (_ap_client == nullptr) return;
	/* Destroying the client while inside one of its callbacks is not safe, so defer it to the next poll. */
	_ap_slot_connected = false;
	_ap_status_text = "Not connected";
	_ap_client_graveyard = std::move(_ap_client);
	ApInvalidateWindows();
}

ApConnectionStatus ApGetStatus()
{
	if (_ap_slot_connected) return ApConnectionStatus::Connected;
	if (_ap_client != nullptr) return ApConnectionStatus::Connecting;
	return ApConnectionStatus::Disconnected;
}

const std::string &ApGetStatusText()
{
	return _ap_status_text;
}


static std::optional<TileIndex> _ap_pending_scroll;

void ApScrollToTileSoon(TileIndex tile)
{
	_ap_pending_scroll = tile;
}

void ApPoll()
{
	_ap_client_graveyard.reset();
	if (_ap_pending_scroll.has_value() && _game_mode == GM_NORMAL) {
		ScrollMainWindowToTile(*_ap_pending_scroll, true);
		_ap_pending_scroll.reset();
	}
	if (_ap_client != nullptr) _ap_client->Poll();

	if (_ap_death_link_pending_kill && ApIsActive()) {
		_ap_death_link_pending_kill = false;
		ApKillRandomVehicle();
	}
}

void ApSendCheck(int64_t location)
{
	if (_ap_state.checked.contains(location) && !_ap_state.unsent.contains(location)) return;
	_ap_state.checked.insert(location);
	if (ApIsLinkedToGame()) {
		_ap_client->LocationChecks({location});
	} else {
		_ap_state.unsent.insert(location);
	}
	ApInvalidateWindows();
}

void ApSendGoal()
{
	if (_ap_state.goal_reached) return;
	_ap_state.goal_reached = true;
	ApLog("Goal reached!");
	if (ApIsLinkedToGame()) _ap_client->StatusGoal();
}

void ApSay(const std::string &text)
{
	if (_ap_client != nullptr && _ap_slot_connected) _ap_client->Say(text);
}

void ApSendDeathLink(const std::string &cause)
{
	if (!ApIsLinkedToGame() || !_ap_state.slot_data.death_link) return;

	/* One vehicle disaster often destroys several vehicles; only the first counts as a death. */
	double now = _ap_client->GetServerTime();
	if (now - _ap_last_death_link_sent < 10.0) return;
	_ap_last_death_link_sent = now;

	json data = {{"time", now}, {"source", _ap_settings.slot}, {"cause", cause}};
	_ap_client->Bounce(data.dump(), {"DeathLink"});
}

const ApScoutInfo *ApGetScout(int64_t location)
{
	auto it = _ap_state.scouts.find(location);
	return it == _ap_state.scouts.end() ? nullptr : &it->second;
}

std::string ApGetOwnLocationName(int64_t location)
{
	if (_ap_client != nullptr) {
		std::string name = _ap_client->GetLocationName(location, AP_GAME_NAME);
		if (!name.empty() && name != "Unknown") return name;
	}
	return "Location " + fmt::format("{}", location);
}

/** Keep the slot's own savegame current, so a crash or forced quit loses little. */
static const IntervalTimer<TimerGameRealtime> _ap_autosave({std::chrono::minutes(2), TimerGameRealtime::UNPAUSED}, [](auto) {
	ApSaveGame();
});
