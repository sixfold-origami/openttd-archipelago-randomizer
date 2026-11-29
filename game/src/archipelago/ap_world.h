/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_world.h Creating the game world an Archipelago slot describes. */

#ifndef ARCHIPELAGO_AP_WORLD_H
#define ARCHIPELAGO_AP_WORLD_H

#include "ap_slot_data.h"

#include <string>

/**
 * Configure the new-game settings and NewGRFs to produce the world the slot describes.
 * @return An empty string on success, otherwise why the world cannot be created.
 */
std::string ApApplyNewGameSettings(const ApSlotData &data);

/** Force the settings every Archipelago game needs, whatever the save or slot says. */
void ApEnforceGameSettings();

/** File name, inside the save directory, of the savegame for a slot. */
std::string ApSavegameName(const std::string &seed, const std::string &slot);

#endif /* ARCHIPELAGO_AP_WORLD_H */
