/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_company.cpp The shop, the goal and the deliveries it counts, and Death Link. */

#include "../stdafx.h"
#include "ap_company.h"
#include "ap_contracts.h"
#include "ap_items.h"
#include "ap_ruins.h"
#include "ap_session.h"
#include "ap_state.h"
#include "../cargotype.h"
#include "../command_type.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../industry.h"
#include "../news_func.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include <random>

bool BuildMonumentForArchipelago(Town *t, CompanyID company);

#include "../safeguards.h"

/* -------------------------------------------------------------------------------- */
/* Deliveries                                                                        */
/* -------------------------------------------------------------------------------- */

void ApOnCargoDelivered(CompanyID company, CargoType cargo, uint amount, const Station *st, Source source, VehicleType vehicle_type)
{
	if (!ApIsActive() || company != _local_company || amount == 0) return;

	_ap_state.delivered_cargoes.insert(CargoSpec::Get(cargo)->label.base());
	ApContractsOnDelivery(cargo, amount, source, vehicle_type);
	ApOnRuinDelivery(cargo, amount, st);
}

void ApOnCargoDeliveredToIndustry(CompanyID company, CargoType cargo, uint amount, IndustryID industry)
{
	if (!ApIsActive() || company != _local_company || amount == 0) return;
	ApContractsOnIndustryDelivery(cargo, amount, industry);
}

/* -------------------------------------------------------------------------------- */
/* Goal                                                                              */
/* -------------------------------------------------------------------------------- */

std::vector<ApGoalPart> ApGoalProgress()
{
	const ApGoal &goal = _ap_state.slot_data.goal;
	std::string cargoes;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (_ap_state.delivered_cargoes.contains(cs->label.base())) cargoes += (cargoes.empty() ? "" : ", ") + GetString(cs->name);
	}

	std::vector<ApGoalPart> parts = {
		{GetString(STR_AP_GOAL_CONTRACT_TIERS), {ApContractTiersDone(), goal.contract_tiers}, {}},
		{GetString(STR_AP_GOAL_FINAL_TIERS), {ApFinalTiersDone(), goal.final_tiers}, {}},
		{GetString(STR_AP_GOAL_CARGO_TYPES), {static_cast<int64_t>(_ap_state.delivered_cargoes.size()), goal.cargo_types}, cargoes},
		{GetString(STR_AP_GOAL_FIGURINES), {goal.figurine_item == 0 ? 0 : ApItemCount(goal.figurine_item), goal.figurines}, {}},
	};
	/* A target of 0 means the requirement is turned off. */
	std::erase_if(parts, [](const ApGoalPart &part) { return part.progress.target <= 0; });
	return parts;
}

bool ApGoalRequirementsMet()
{
	for (const ApGoalPart &part : ApGoalProgress()) {
		if (part.progress.current < part.progress.target) return false;
	}
	return true;
}

std::string ApBuildMonument(TownID town_id)
{
	if (!ApIsActive()) return "There is no Archipelago game.";
	if (_ap_state.goal_reached) return "The monument has already been built.";
	if (!ApGoalRequirementsMet()) return "Meet every goal requirement first.";
	Town *t = Town::GetIfValid(town_id);
	if (t == nullptr) return "There is no such town.";
	Money cost(_ap_state.slot_data.goal.monument_cost);
	if (GetAvailableMoney(_local_company) < cost) return "Not enough money.";
	if (!BuildMonumentForArchipelago(t, _local_company)) return "There is no room for the monument in this town.";

	Backup<CompanyID> cur_company(_current_company, _local_company);
	SubtractMoneyFromCompany(CommandCost(EXPENSES_OTHER, cost));
	cur_company.Restore();

	ApLog(GetString(STR_AP_MONUMENT_BUILT, t->index));
	ApSendGoal();
	return {};
}

/* -------------------------------------------------------------------------------- */
/* Shop                                                                              */
/* -------------------------------------------------------------------------------- */

bool ApIsShopSlotVisible(size_t index)
{
	const ApSlotData &data = _ap_state.slot_data;
	return index < data.shop.size() && ApContractTiersDone() >= data.shop[index].tiers;
}

bool ApIsShopSlotBought(size_t index)
{
	return index < _ap_state.slot_data.shop.size() && _ap_state.checked.contains(_ap_state.slot_data.shop[index].location);
}

std::string ApBuyShopSlot(size_t index)
{
	if (!ApIsActive() || index >= _ap_state.slot_data.shop.size()) return "There is nothing to buy here.";
	if (ApIsShopSlotBought(index)) return "Already bought.";
	if (!ApIsShopSlotVisible(index)) return "Complete more contract tiers to open this slot.";

	const ApShopSlot &slot = _ap_state.slot_data.shop[index];
	if (GetAvailableMoney(_local_company) < Money(slot.price)) return "Not enough money.";

	Backup<CompanyID> cur_company(_current_company, _local_company);
	SubtractMoneyFromCompany(CommandCost(EXPENSES_OTHER, Money(slot.price)));
	cur_company.Restore();

	ApSendCheck(slot.location);
	return {};
}

/**
 * Publish a news item when shop slots have opened since the last call.
 *
 * Slots that are open the first time a game is looked at are not news, and neither are slots whose item has
 * already been handed out.
 */
static void AnnounceNewShopSlots()
{
	int open = 0;
	int to_announce = 0;
	for (size_t i = 0; i < _ap_state.slot_data.shop.size(); i++) {
		if (!ApIsShopSlotVisible(i)) continue;
		if (open >= _ap_state.shop_slots_announced && !ApIsShopSlotBought(i)) to_announce++;
		open++;
	}

	bool first_count = _ap_state.shop_slots_announced < 0;
	_ap_state.shop_slots_announced = open;
	if (first_count || to_announce == 0) return;
	AddNewsItem(GetEncodedString(STR_AP_NEWS_SHOP_SLOTS, to_announce), NewsType::General, NewsStyle::Normal, {});
}

void ApCompanyOnStartGame()
{
	if (ApIsActive()) AnnounceNewShopSlots();
}

static const IntervalTimer<TimerGameEconomy> _ap_shop_daily({TimerGameEconomy::DAY, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (ApIsActive()) AnnounceNewShopSlots();
});

/* -------------------------------------------------------------------------------- */
/* Death Link                                                                        */
/* -------------------------------------------------------------------------------- */

/** Set while we destroy a vehicle on someone else's behalf, so it is not reported back as our own death. */
static bool _ap_killing_for_death_link = false;

void ApOnVehicleCrashed(const Vehicle *v)
{
	if (_ap_killing_for_death_link || !ApIsActive() || v->owner != _local_company) return;
	ApSendDeathLink(GetString(STR_VEHICLE_NAME, v->index) + " was destroyed");
}

void ApKillRandomVehicle()
{
	std::vector<Vehicle *> candidates;
	for (Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != _local_company || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed)) continue;
		/* Ships have no crash handling of their own, so they are spared, as is anything parked in a depot. */
		if (v->type == VEH_SHIP || v->IsChainInDepot()) continue;
		candidates.push_back(v);
	}
	if (candidates.empty()) return;

	std::random_device rd;
	Vehicle *victim = candidates[rd() % candidates.size()];
	ApLog(GetString(STR_VEHICLE_NAME, victim->index) + " was destroyed by Death Link");

	_ap_killing_for_death_link = true;
	victim->Crash();
	_ap_killing_for_death_link = false;
}
