/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_company.h The shop, the goal and the statistics it is measured by, and Death Link. */

#ifndef ARCHIPELAGO_AP_COMPANY_H
#define ARCHIPELAGO_AP_COMPANY_H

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

/** How far something has come towards its target. */
struct ApProgress {
	int64_t current = 0;
	int64_t target = 0;
};

/** Record a delivery the company was paid for. */
void ApOnCargoDelivered(CompanyID company, CargoType cargo, uint amount, const Station *st, Source source, VehicleType vehicle_type);

/** Record cargo an industry accepted from the company. */
void ApOnCargoDeliveredToIndustry(CompanyID company, CargoType cargo, uint amount, IndustryID industry);

/** Note that a vehicle was destroyed, for Death Link. */
void ApOnVehicleCrashed(const Vehicle *v);

/** Destroy one of the company's vehicles because someone else died. */
void ApKillRandomVehicle();

/** Catch up on shop slots that opened while the game was not running; call when a game starts. */
void ApCompanyOnStartGame();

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

#endif /* ARCHIPELAGO_AP_COMPANY_H */
