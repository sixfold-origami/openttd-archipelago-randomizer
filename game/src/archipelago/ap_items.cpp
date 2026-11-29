/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_items.cpp Effects of items received from the multiworld. */

#include "../stdafx.h"
#include "ap_items.h"
#include "ap_state.h"
#include "../autoreplace_gui.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../openttd.h"
#include "../rail.h"
#include "../road.h"
#include "../road_func.h"
#include "../strings_func.h"
#include "../window_func.h"
#include "../command_type.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../gfx_func.h"
#include "../industry.h"
#include "../station_base.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include <set>

#include "../safeguards.h"

void FundTownBuildingsForArchipelago(Town *t);

bool ApIsActive()
{
	return _ap_state.active && _game_mode == GM_NORMAL;
}

/** Find the engine an engine reference points to in the loaded game. */
static Engine *FindEngine(const ApEngineRef &ref)
{
	for (Engine *e : Engine::IterateType(ref.type)) {
		if (e->grf_prop.grfid == ref.grfid && e->grf_prop.local_id == ref.local_id) return e;
	}
	return nullptr;
}

/** Collect every engine the received items unlock. */
static std::set<EngineID> UnlockedEngines()
{
	std::set<EngineID> unlocked;
	const ApSlotData &data = _ap_state.slot_data;
	for (const auto &[item, chain] : data.chains) {
		size_t count = std::min<size_t>(ApItemCount(item), chain.size());
		for (size_t i = 0; i < count; i++) {
			if (const Engine *e = FindEngine(chain[i]); e != nullptr) unlocked.insert(e->index);
		}
	}
	for (const auto &[item, ref] : data.engine_items) {
		if (ApItemCount(item) == 0) continue;
		if (const Engine *e = FindEngine(ref); e != nullptr) unlocked.insert(e->index);
	}
	if (data.wagons_free) {
		for (const Engine *e : Engine::IterateType(VEH_TRAIN)) {
			if (e->VehInfo<RailVehicleInfo>().railveh_type == RAILVEH_WAGON) unlocked.insert(e->index);
		}
	}
	return unlocked;
}

bool ApIsEngineUnlocked(EngineID engine)
{
	return UnlockedEngines().contains(engine);
}

void ApRefreshEngineAvailability()
{
	if (!_ap_state.active) return;

	std::set<EngineID> unlocked = UnlockedEngines();
	const ApTimedEffects &timed = _ap_state.timed;
	bool revoked = timed.license_revoke_until > TimerGameEconomy::date.base();
	for (Engine *e : Engine::Iterate()) {
		if (!e->IsEnabled()) continue;
		bool licence_revoked = revoked && e->type == timed.license_revoke_type;
		if (unlocked.contains(e->index) && !licence_revoked) {
			e->flags.Reset(EngineFlag::ExclusivePreview).Set(EngineFlag::Available);
			e->preview_company = CompanyID::Invalid();
			e->company_avail.Set();
		} else {
			e->flags.Reset({EngineFlag::Available, EngineFlag::ExclusivePreview});
			e->company_avail = CompanyMask{};
		}
	}

	for (Company *c : Company::Iterate()) {
		c->avail_railtypes = GetCompanyRailTypes(c->index);
		c->avail_roadtypes = GetCompanyRoadTypes(c->index);
	}

	for (VehicleType type = VEH_BEGIN; type < VEH_COMPANY_END; type++) AddRemoveEngineFromAutoreplaceAndBuildWindows(type);
	InvalidateWindowData(WC_MAIN_TOOLBAR, 0);
	InvalidateWindowClassesData(WC_BUILD_TOOLBAR);
	InvalidateWindowClassesData(WC_BUILD_VEHICLE);
}

/** Name the engines an item has unlocked since the previous copy, for the arrival message. */
static std::string DescribeNewEngine(int64_t item)
{
	const ApSlotData &data = _ap_state.slot_data;
	const ApEngineRef *ref = nullptr;
	if (auto chain = data.chains.find(item); chain != data.chains.end()) {
		int count = ApItemCount(item);
		if (count >= 1 && static_cast<size_t>(count) <= chain->second.size()) ref = &chain->second[count - 1];
	} else if (auto single = data.engine_items.find(item); single != data.engine_items.end()) {
		ref = &single->second;
	}
	if (ref == nullptr) return {};
	const Engine *e = FindEngine(*ref);
	return e == nullptr ? std::string{} : GetString(STR_ENGINE_NAME, e->index);
}

/** The company items act on: the local one, which is the only one in an Archipelago game. */
static Company *ApCompany()
{
	return Company::GetIfValid(_local_company);
}

static void ChangeMoney(Company *c, Money amount)
{
	c->money += amount;
	InvalidateWindowClassesData(WC_FINANCES);
	SetWindowClassesDirty(WC_STATUS_BAR);
}

/** Make every vehicle of the company (optionally of one type) break down right away. */
static int BreakDownVehicles(Company *c, VehicleType only_type)
{
	int count = 0;
	for (Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != c->index || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed) || v->IsChainInDepot()) continue;
		if (only_type != VEH_INVALID && v->type != only_type) continue;
		if (v->breakdown_ctr != 0) continue;
		/* A counter of 2 starts a breakdown on the vehicle's next tick, just like a natural one. */
		v->breakdown_ctr = 2;
		v->breakdown_delay = 255;
		count++;
	}
	return count;
}

/** Extend a timed effect by some days, counting from today when it is not active. */
static void ExtendUntil(int32_t &until, int days)
{
	int32_t today = TimerGameEconomy::date.base();
	until = std::max(until, today) + days;
}

static void ApplyBoostsToday()
{
	const ApTimedEffects &timed = _ap_state.timed;
	int32_t today = TimerGameEconomy::date.base();
	if (timed.reliability_until > today) {
		for (Vehicle *v : Vehicle::Iterate()) {
			if (v->owner != _local_company || !v->IsPrimaryVehicle()) continue;
			v->reliability = v->GetEngine()->reliability_max;
		}
	}
	if (timed.station_boost_until > today) {
		for (Station *st : Station::Iterate()) {
			if (st->owner != _local_company) continue;
			for (GoodsEntry &ge : st->goods) {
				if (ge.HasRating()) ge.rating = MAX_STATION_RATING;
			}
		}
	}
}

/** Pick an industry the company serves, or any industry when it serves none. */
static Industry *ChooseIndustryToClose(Company *c)
{
	std::vector<Industry *> served;
	std::vector<Industry *> all;
	for (Industry *ind : Industry::Iterate()) {
		if (ind->prod_level == PRODLEVEL_CLOSURE) continue;
		all.push_back(ind);
		bool is_served = false;
		for (const auto &st : ind->stations_near) {
			if (st->owner != c->index) continue;
			for (const auto &p : ind->produced) {
				if (IsValidCargoType(p.cargo) && st->goods[p.cargo].HasRating()) is_served = true;
			}
		}
		if (is_served) served.push_back(ind);
	}
	const std::vector<Industry *> &pool = served.empty() ? all : served;
	if (pool.empty()) return nullptr;
	return pool[InteractiveRandomRange(static_cast<uint32_t>(pool.size()))];
}

/** Apply a non-vehicle item, returning a short description of what happened. */
static std::string ApplyEffect(const ApEffect &e)
{
	Company *c = ApCompany();
	if (c == nullptr) return {};
	const std::string &t = e.type;

	if (t == "cash") {
		ChangeMoney(c, Money(e.amount));
		return {};
	}
	if (t == "loan_reduction") {
		c->current_loan = std::max<Money>(0, c->current_loan - Money(e.amount));
		InvalidateWindowClassesData(WC_FINANCES);
		return {};
	}
	if (t == "cargo_bonus") {
		ExtendUntil(_ap_state.timed.cargo_bonus_until, e.days);
		return "cargo pays double";
	}
	if (t == "reliability_boost") {
		ExtendUntil(_ap_state.timed.reliability_until, e.days);
		ApplyBoostsToday();
		return "vehicles at full reliability";
	}
	if (t == "station_boost") {
		ExtendUntil(_ap_state.timed.station_boost_until, e.days);
		ApplyBoostsToday();
		return "station ratings maxed";
	}
	if (t == "town_growth") {
		for (Town *town : Town::Iterate()) FundTownBuildingsForArchipelago(town);
		return "every town is growing";
	}
	if (t == "speed_boost") {
		/* Re-apply the speed so a running fast-forward picks up the new limit at once. */
		ChangeGameSpeed(_game_speed != 100);
		return fmt::format("fast-forward limit {}%", ApFastForwardLimit());
	}
	if (t == "breakdown_wave") {
		return fmt::format("{} vehicles broke down", BreakDownVehicles(c, VEH_INVALID));
	}
	if (t == "signal_failure") {
		return fmt::format("{} trains broke down", BreakDownVehicles(c, VEH_TRAIN));
	}
	if (t == "recession") {
		Money loss = c->money > 0 ? c->money / 2 : c->GetMaxLoan() / 4;
		ChangeMoney(c, -loss);
		return {};
	}
	if (t == "maintenance_surge") {
		Money cost = std::max<Money>(50'000, CalculateCompanyValue(c) / 10);
		Backup<CompanyID> cur_company(_current_company, c->index);
		SubtractMoneyFromCompany(CommandCost(EXPENSES_PROPERTY, cost));
		cur_company.Restore();
		return {};
	}
	if (t == "forced_loan") {
		Money loan = c->GetMaxLoan();
		c->current_loan += loan;
		ChangeMoney(c, loan);
		return {};
	}
	if (t == "fuel_shortage") {
		ExtendUntil(_ap_state.timed.fuel_shortage_until, e.days);
		return "road vehicles and trains at half speed";
	}
	if (t == "industry_closure") {
		Industry *ind = ChooseIndustryToClose(c);
		if (ind == nullptr) return {};
		/* The industry closes at its next monthly update, with the usual closure news. */
		ind->prod_level = PRODLEVEL_CLOSURE;
		SetWindowDirty(WC_INDUSTRY_VIEW, ind->index);
		return GetString(STR_INDUSTRY_NAME, ind->index) + " is closing";
	}
	if (t == "license_revoke") {
		std::vector<VehicleType> types;
		for (VehicleType type : {VEH_TRAIN, VEH_ROAD, VEH_SHIP, VEH_AIRCRAFT}) {
			for (const Engine *engine : Engine::IterateType(type)) {
				if (engine->company_avail.Test(c->index)) {
					types.push_back(type);
					break;
				}
			}
		}
		if (types.empty()) return {};
		_ap_state.timed.license_revoke_type = types[InteractiveRandomRange(static_cast<uint32_t>(types.size()))];
		ExtendUntil(_ap_state.timed.license_revoke_until, e.days);
		ApRefreshEngineAvailability();
		static const char *const names[] = {"trains", "road vehicles", "ships", "aircraft"};
		return fmt::format("no new {} for a year", names[_ap_state.timed.license_revoke_type]);
	}
	return {};
}

std::string ApApplyItem(int64_t item)
{
	_ap_state.item_counts[item]++;
	const ApSlotData &data = _ap_state.slot_data;

	if (auto effect = data.effects.find(item); effect != data.effects.end()) {
		return ApplyEffect(effect->second);
	}

	if (data.chains.contains(item) || data.engine_items.contains(item)) {
		ApRefreshEngineAvailability();
		std::string engine = DescribeNewEngine(item);
		return engine.empty() ? std::string{} : "unlocked " + engine;
	}
	return {};
}

Money ApAdjustCargoProfit(Money profit)
{
	if (!ApIsActive() || _ap_state.timed.cargo_bonus_until <= TimerGameEconomy::date.base()) return profit;
	return profit * 2;
}

bool ApIsFuelShortage(Owner owner)
{
	return ApIsActive() && owner == _local_company && _ap_state.timed.fuel_shortage_until > TimerGameEconomy::date.base();
}

uint ApFastForwardLimit()
{
	if (!ApIsActive() || _ap_state.slot_data.speed_boosts <= 0) return 0;
	int boosts = 0;
	int percent = 0;
	for (const auto &[item, effect] : _ap_state.slot_data.effects) {
		if (effect.type != "speed_boost") continue;
		boosts += ApItemCount(item);
		percent = effect.percent;
	}
	return 100 + std::min(boosts, _ap_state.slot_data.speed_boosts) * percent;
}

/** Timed effects are renewed every day and the licence comes back when its revocation ends. */
static const IntervalTimer<TimerGameEconomy> _ap_effects_daily({TimerGameEconomy::DAY, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;
	ApplyBoostsToday();
	ApTimedEffects &timed = _ap_state.timed;
	if (timed.license_revoke_until != 0 && timed.license_revoke_until <= TimerGameEconomy::date.base()) {
		timed.license_revoke_until = 0;
		timed.license_revoke_type = -1;
		ApRefreshEngineAvailability();
	}
});
