/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_console.cpp Console commands for the Archipelago integration. */

#include "../stdafx.h"
#include "ap_console.h"
#include "ap_dump.h"
#include "ap_gui.h"
#include "ap_missions.h"
#include "ap_session.h"
#include "ap_stars.h"
#include "../viewport_func.h"
#include "ap_state.h"
#include "../core/string_consumer.hpp"
#include "../console_func.h"
#include "../console_internal.h"

#include "../safeguards.h"

static bool ConApDumpGameData(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Write the engines and cargoes of the current game to a JSON file. Usage: 'ap_dump_game_data <file>'.");
		return true;
	}
	if (argv.size() != 2) return false;

	std::string error = ApDumpGameData(std::string(argv[1]));
	if (!error.empty()) {
		IConsolePrint(CC_ERROR, "ap_dump_game_data: {}", error);
		return true;
	}
	IConsolePrint(CC_INFO, "Wrote game data to {}.", argv[1]);
	return true;
}

static bool ConAp(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Archipelago. Usage: 'ap connect [<server> <slot> [<password>]]', 'ap disconnect', 'ap status', 'ap say <text>', 'ap window [<tab>]', 'ap missions', 'ap buy <slot>', 'ap star <n>', 'ap ruin <n>'.");
		return true;
	}

	std::string_view command = argv[1];
	if (command == "connect") {
		if (argv.size() >= 4) {
			ApConnectionSettings &settings = ApGetConnectionSettings();
			settings.server = argv[2];
			settings.slot = argv[3];
			settings.password = argv.size() >= 5 ? std::string(argv[4]) : std::string{};
			ApSaveConnectionSettings();
		}
		ApConnect();
	} else if (command == "disconnect") {
		ApDisconnect();
	} else if (command == "status") {
		IConsolePrint(CC_INFO, "{}", ApGetStatusText());
	} else if (command == "say") {
		std::string text;
		for (size_t i = 2; i < argv.size(); i++) text += (i > 2 ? " " : "") + std::string(argv[i]);
		ApSay(text);
	} else if (command == "window") {
		ShowApWindow(argv.size() >= 3 ? ParseInteger<int>(argv[2]).value_or(-1) : -1);
	} else if (command == "missions") {
		for (const ApMission &m : _ap_state.slot_data.missions) {
			ApProgress p = ApMissionProgress(m);
			IConsolePrint(ApIsMissionDone(m) ? CC_INFO : CC_DEFAULT, "[{}] {}{}: {} / {}", m.tier, ApMissionText(m), ApIsTierOpen(m.tier) ? "" : " (locked)", p.current, p.target);
		}
	} else if (command == "star" && argv.size() == 3) {
		/* Jumping to stars is what the highest Star Visibility level allows in the Stars tab. */
		auto index = ParseInteger<size_t>(argv[2]);
		if (ApStarVisibility() < 3) {
			IConsolePrint(CC_ERROR, "Stars can only be located with the third Star Visibility upgrade.");
		} else if (!index.has_value() || *index == 0 || *index > _ap_state.stars.size()) {
			IConsolePrint(CC_ERROR, "There are {} stars on the map.", _ap_state.stars.size());
		} else {
			ApScrollToTileSoon(TileIndex{_ap_state.stars[*index - 1].tile});
		}
	} else if (command == "ruin" && argv.size() == 3) {
		auto index = ParseInteger<size_t>(argv[2]);
		if (!index.has_value() || *index == 0 || *index > _ap_state.ruins.size()) {
			IConsolePrint(CC_ERROR, "There are {} ruins on the map.", _ap_state.ruins.size());
		} else {
			ApScrollToTileSoon(TileIndex{_ap_state.ruins[*index - 1].tile});
		}
	} else if (command == "buy" && argv.size() == 3) {
		auto slot = ParseInteger<size_t>(argv[2]);
		if (!slot.has_value() || *slot == 0) return false;
		std::string error = ApBuyShopSlot(*slot - 1);
		IConsolePrint(error.empty() ? CC_INFO : CC_ERROR, "{}", error.empty() ? std::string("Bought.") : error);
	} else {
		return false;
	}
	return true;
}

void ApRegisterConsoleCommands()
{
	IConsole::CmdRegister("ap", ConAp);
	IConsole::CmdRegister("ap_dump_game_data", ConApDumpGameData);
}
