/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_missions.h Missions, the shop, the goal and the statistics they are measured by. */

#ifndef ARCHIPELAGO_AP_MISSIONS_H
#define ARCHIPELAGO_AP_MISSIONS_H

#include "ap_slot_data.h"
#include "../cargo_type.h"
#include "../company_type.h"
#include "../economy_type.h"
#include "../industry_type.h"
#include "../map_type.h"
#include "../source_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"

#include <cstdint>
#include <optional>
#include <string>

struct Station;
struct Vehicle;

/** How far a mission has come. */
struct ApProgress {
	int64_t current = 0;
	int64_t target = 0;
};

/** Record a delivery the company was paid for. */
void ApOnCargoDelivered(CompanyID company, CargoType cargo, uint amount, const Station *st, Source source, Money profit, VehicleType vehicle_type);

/** Record cargo an industry accepted from the company. */
void ApOnCargoDeliveredToIndustry(CompanyID company, CargoType cargo, uint amount, IndustryID industry);

/** Note that a vehicle was destroyed, for Death Link. */
void ApOnVehicleCrashed(const Vehicle *v);

/** Destroy one of the company's vehicles because someone else died. */
void ApKillRandomVehicle();

/** Bind named missions to towns and industries, and evaluate everything once; call when a game starts. */
void ApMissionsOnStartGame();

/** The mission's description, with its bound town or industry filled in. */
std::string ApMissionText(const ApMission &mission);

/** A town or industry on the map that a mission names. */
struct ApMissionPlace {
	std::string name; ///< The name as it appears in the mission's description.
	TileIndex tile; ///< Where it is on the map.
};

/** The town or industry a mission names, if it has one that still exists. */
std::optional<ApMissionPlace> ApGetMissionPlace(const ApMission &mission);

ApProgress ApMissionProgress(const ApMission &mission);
bool ApIsMissionDone(const ApMission &mission);
bool ApIsTierOpen(const std::string &tier);

/** Completed missions of a tier, or of every tier when `tier` is empty. */
int ApMissionsDone(const std::string &tier = {});

/** Whether a shop slot (cheapest first) can be seen and bought yet. */
bool ApIsShopSlotVisible(size_t index);
bool ApIsShopSlotBought(size_t index);

/**
 * Buy a shop slot for the local company.
 * @return An empty string on success, otherwise why it could not be bought.
 */
std::string ApBuyShopSlot(size_t index);

/** One victory target and how close the company is to it. */
struct ApGoalPart {
	std::string name;
	ApProgress progress;
	bool is_money = false; ///< Whether the amounts are money rather than counts.
};

std::vector<ApGoalPart> ApGoalProgress();

/** Whether every goal requirement is met right now, so the monument can be built. */
bool ApGoalRequirementsMet();

/**
 * Build the Best Transport Company in the World monument in a town, which wins the game.
 * @param town_id The town to build it in.
 * @return An error message, or an empty string when the monument was built.
 */
std::string ApBuildMonument(TownID town_id);

#endif /* ARCHIPELAGO_AP_MISSIONS_H */
