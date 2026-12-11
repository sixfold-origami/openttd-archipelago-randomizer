/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_items.h Effects of items received from the multiworld. */

#ifndef ARCHIPELAGO_AP_ITEMS_H
#define ARCHIPELAGO_AP_ITEMS_H

#include "../cargo_type.h"
#include "../company_type.h"
#include "../economy_type.h"
#include "../engine_type.h"
#include "../industry_type.h"

#include <cstdint>
#include <string>

/** Whether the running game is an Archipelago game, so its rules apply. */
bool ApIsActive();

/**
 * Apply one received item to the running game.
 * @param item The item id.
 * @return A short description of the effect, for the player.
 */
std::string ApApplyItem(int64_t item);

/** Make exactly the engines the received items unlock buildable, and no others. */
void ApRefreshEngineAvailability();

/** Whether an engine has been unlocked by received items. */
bool ApIsEngineUnlocked(EngineID engine);

/** Cargo payment after any active Recession or High Demand Period. */
Money ApAdjustCargoProfit(Money profit);

/** A company's running or maintenance cost after any active Maintenance Surge. */
Money ApAdjustOperatingCost(CompanyID company, Money cost);

/** Whether a company's ground vehicles are slowed by a fuel shortage. */
bool ApIsFuelShortage(Owner owner);

/** Whether a company's vehicles may load a cargo, which cargolocking forbids until its item arrives. */
bool ApMayLoadCargo(Owner owner, CargoType cargo);

/** Whether an industry's production is held by an Industry Strike or Boost, so it must not change. */
bool ApIsIndustryHeld(IndustryID industry);

/** Whether cargolocking keeps the player from serving an industry at all, because all its relevant cargo is locked. */
bool ApIsIndustryUnservable(const Industry *industry);

#endif /* ARCHIPELAGO_AP_ITEMS_H */
