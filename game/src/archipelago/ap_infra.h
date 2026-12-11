/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_infra.h Infrastructure that has to be unlocked by Archipelago items before it can be built. */

#ifndef ARCHIPELAGO_AP_INFRA_H
#define ARCHIPELAGO_AP_INFRA_H

#include "../rail_type.h"
#include "../road_type.h"
#include "../signal_type.h"
#include "../track_type.h"
#include "../direction_type.h"

#include <cstdint>
#include <optional>
#include <vector>

/* Every check passes for anyone but the local company, and in games that are not Archipelago games. */

bool ApCanBuildTrack(RailType railtype, Track track);
bool ApCanBuildRoad(RoadType roadtype, RoadBits pieces);
bool ApCanBuildSignal(SignalType type);
bool ApCanBuildTunnel();
bool ApCanTerraform();
bool ApCanBuildCanal();
bool ApCanDoTownAction(uint8_t action);
bool ApCanPlantTree(uint8_t tree_type);

/**
 * Whether a bridge type may be built.
 * @return Nothing when bridges are not locked, so the usual year check applies; otherwise whether it is unlocked.
 */
std::optional<bool> ApIsBridgeUnlocked(uint bridge_type);

/**
 * Whether an airport type may be built.
 * @return Nothing when airports are not locked, so the usual year check applies; otherwise whether it is unlocked.
 */
std::optional<bool> ApIsAirportUnlocked(uint8_t airport_type);

/** Tree types of the current climate the player may plant; empty when trees are not locked. */
std::vector<uint8_t> ApUnlockedTrees();

/** Whether planting is restricted at all, so random planting has to choose among the unlocked trees. */
bool ApAreTreesLocked();

#endif /* ARCHIPELAGO_AP_INFRA_H */
