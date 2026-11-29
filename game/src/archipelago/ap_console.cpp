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

void ApRegisterConsoleCommands()
{
	IConsole::CmdRegister("ap_dump_game_data", ConApDumpGameData);
}
