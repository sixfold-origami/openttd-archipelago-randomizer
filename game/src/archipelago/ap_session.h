/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_session.h The live connection to the Archipelago server and the game's side of it. */

#ifndef ARCHIPELAGO_AP_SESSION_H
#define ARCHIPELAGO_AP_SESSION_H

#include "ap_state.h"
#include "net/ap_net.h"
#include "../tile_type.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

/** Where the connection is at, as shown to the player. */
enum class ApConnectionStatus {
	Disconnected,
	Connecting,
	Connected,
};

/** What the player typed into the connect window, and other choices remembered between sessions. */
struct ApConnectionSettings {
	std::string server = "archipelago.gg:38281";
	std::string slot;
	std::string password;
	bool only_own_messages = true; ///< Keep server messages that are only about other players out of the chat box.
	bool show_done = true; ///< List completed contracts in the Archipelago window.
};

/** One message from the server, split into coloured parts. */
struct ApLogLine {
	std::vector<apnet::TextPart> parts;
};

ApConnectionSettings &ApGetConnectionSettings();
void ApSaveConnectionSettings();

/** Connect with the remembered settings; the game is loaded or created once the slot is accepted. */
void ApConnect();
void ApDisconnect();
ApConnectionStatus ApGetStatus();

/** A one-line description of the connection, including the last error if there was one. */
const std::string &ApGetStatusText();

/** Whether the connected slot is the one the running game belongs to. */
bool ApIsLinkedToGame();

/** Drive the connection; call once per game loop iteration. */
void ApPoll();

/** Called whenever a game has started, whether it was created or loaded. */
void ApOnStartGame();

/** Report a completed location to the server, or remember it until the server can be told. */
void ApSendCheck(int64_t location);

/** Report that the goal has been reached. */
void ApSendGoal();

void ApSay(const std::string &text);

/** Tell everyone sharing Death Link that one of our vehicles was destroyed. */
void ApSendDeathLink(const std::string &cause);

/** What a location holds, or nullptr when it has not been scouted yet. */
const ApScoutInfo *ApGetScout(int64_t location);


/** Add a locally generated message to the log. */
void ApLog(const std::string &text);

/** Display name of a location in our own game, falling back to its id. */
std::string ApGetOwnLocationName(int64_t location);

/** Centre the main view on a tile at the next game loop, after anything else that positions it. */
void ApScrollToTileSoon(TileIndex tile);

/**
 * Save the running Archipelago game to its own savegame file; does nothing for other games.
 * @param threaded Save in the background; pass false when the game is about to be left.
 */
void ApSaveGame(bool threaded = true);

#endif /* ARCHIPELAGO_AP_SESSION_H */
