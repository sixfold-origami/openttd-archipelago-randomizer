/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_gui.h Windows of the Archipelago integration. */

#ifndef ARCHIPELAGO_AP_GUI_H
#define ARCHIPELAGO_AP_GUI_H

#include "../tile_type.h"

/** Open the window for entering the server, slot and password. */
void ShowApConnectWindow();

/**
 * Open the window with missions, shop, goal and messages; falls back to the connect window outside a game.
 * @param tab The tab to show: 0 missions, 1 shop, 2 stars, 3 ruins, 4 goal, 5 messages, 6 the connection window; negative keeps the current one.
 */
void ShowApWindow(int tab = -1);

/**
 * Open the Ruins tab when a ruin's tile is clicked.
 * @return Whether there was a ruin on the tile.
 */
bool ApOnRuinTileClicked(TileIndex tile);

/** Repaint every Archipelago window after its data changed. */
void ApInvalidateWindows();

#endif /* ARCHIPELAGO_AP_GUI_H */
