/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_missions.cpp Missions, the shop, the goal and the statistics they are measured by. */

#include "../stdafx.h"
#include "ap_missions.h"
#include "ap_items.h"
#include "ap_session.h"
#include "ap_state.h"
#include "../cargotype.h"
#include "../command_type.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../industry.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include <random>

#include "../safeguards.h"

static const std::string TIERS[] = {"easy", "medium", "hard", "extreme"};

/** A cargo label written as text in slot data, converted to the game's label type. */
static uint32_t LabelFromString(const std::string &text)
{
	uint32_t label = 0;
	for (size_t i = 0; i < 4; i++) label = (label << 8) | static_cast<uint8_t>(i < text.size() ? text[i] : ' ');
	return label;
}

static CargoType CargoFromLabel(const std::string &text)
{
	return GetCargoTypeByLabel(CargoLabel{LabelFromString(text)});
}

static uint64_t Stat(ApStatScope scope, uint32_t label, uint32_t id = 0)
{
	auto it = _ap_state.stats.deliveries.find(ApStatKey(scope, label, id));
	return it == _ap_state.stats.deliveries.end() ? 0 : it->second;
}

static void AddStat(ApStatScope scope, uint32_t label, uint32_t id, uint amount)
{
	_ap_state.stats.deliveries[ApStatKey(scope, label, id)] += amount;
}

/* -------------------------------------------------------------------------------- */
/* Statistics                                                                        */
/* -------------------------------------------------------------------------------- */

void ApOnCargoDelivered(CompanyID company, CargoType cargo, uint amount, const Station *st, Source source, Money profit)
{
	if (!ApIsActive() || company != _local_company || amount == 0) return;

	uint32_t label = CargoSpec::Get(cargo)->label.base();
	AddStat(ApStatScope::Total, label, 0, amount);
	AddStat(ApStatScope::Station, label, st->index.base(), amount);
	if (st->town != nullptr) AddStat(ApStatScope::Town, label, st->town->index.base(), amount);
	if (source.type == SourceType::Industry && source.id != Source::Invalid) AddStat(ApStatScope::FromIndustry, label, source.id, amount);

	_ap_state.stats.income_total += profit;
	_ap_state.stats.income_this_month += profit;
}

void ApOnCargoDeliveredToIndustry(CompanyID company, CargoType cargo, uint amount, IndustryID industry)
{
	if (!ApIsActive() || company != _local_company || amount == 0) return;
	AddStat(ApStatScope::ToIndustry, CargoSpec::Get(cargo)->label.base(), industry.base(), amount);
}

/** Whether a station has been served, i.e. some cargo has a rating there. */
static bool IsStationInService(const Station *st)
{
	for (const GoodsEntry &ge : st->goods) {
		if (ge.HasRating()) return true;
	}
	return false;
}

static bool HasStationRatingAtLeast(int percent)
{
	for (const Station *st : Station::Iterate()) {
		if (st->owner != _local_company) continue;
		for (const GoodsEntry &ge : st->goods) {
			if (ge.HasRating() && ge.rating * 100 >= percent * 255) return true;
		}
	}
	return false;
}

static int CountRunningVehicles(VehicleType type = VEH_INVALID)
{
	int count = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != _local_company || !v->IsPrimaryVehicle()) continue;
		if (type != VEH_INVALID && v->type != type) continue;
		if (v->vehstatus.Any({VehState::Crashed, VehState::Stopped})) continue;
		count++;
	}
	return count;
}

static int CountStations(std::optional<StationFacility> facility)
{
	int count = 0;
	for (const Station *st : Station::Iterate()) {
		if (st->owner != _local_company || !IsStationInService(st)) continue;
		if (facility.has_value() && !st->facilities.Test(*facility)) continue;
		count++;
	}
	return count;
}

static int CountTownsServed(std::optional<StationFacility> facility)
{
	std::set<TownID> towns;
	for (const Station *st : Station::Iterate()) {
		if (st->owner != _local_company || st->town == nullptr || !IsStationInService(st)) continue;
		if (facility.has_value() && !st->facilities.Test(*facility)) continue;
		towns.insert(st->town->index);
	}
	return static_cast<int>(towns.size());
}

static uint64_t BestStationDelivery(uint32_t label)
{
	uint64_t best = 0;
	for (const Station *st : Station::Iterate()) {
		if (st->owner == _local_company) best = std::max(best, Stat(ApStatScope::Station, label, st->index.base()));
	}
	return best;
}

/* -------------------------------------------------------------------------------- */
/* Named targets                                                                     */
/* -------------------------------------------------------------------------------- */

static bool KindNeedsTown(const std::string &kind)
{
	return kind == "passengers_to_town" || kind == "mail_to_town";
}

static bool KindNeedsIndustry(const std::string &kind)
{
	return kind == "cargo_to_industry" || kind == "cargo_from_industry";
}

static bool IndustryHandles(const Industry *ind, CargoType cargo, bool accepts)
{
	if (accepts) {
		return std::any_of(ind->accepted.begin(), ind->accepted.end(), [cargo](const auto &a) { return a.cargo == cargo; });
	}
	return std::any_of(ind->produced.begin(), ind->produced.end(), [cargo](const auto &p) { return p.cargo == cargo; });
}

/** Choose a town or industry for each named mission that does not have one yet. */
static void BindMissionTargets()
{
	for (const ApMission &m : _ap_state.slot_data.missions) {
		bool town = KindNeedsTown(m.kind);
		if (!town && !KindNeedsIndustry(m.kind)) continue;

		auto bound = _ap_state.mission_targets.find(m.location);
		if (bound != _ap_state.mission_targets.end()) {
			bool still_valid = town ? Town::IsValidID(bound->second) : Industry::IsValidID(bound->second);
			if (still_valid) continue;
			_ap_state.mission_targets.erase(bound);
		}

		std::vector<int32_t> candidates;
		if (town) {
			for (const Town *t : Town::Iterate()) candidates.push_back(t->index.base());
		} else {
			CargoType cargo = CargoFromLabel(m.cargo);
			if (!IsValidCargoType(cargo)) continue;
			bool accepts = m.kind == "cargo_to_industry";
			for (const Industry *ind : Industry::Iterate()) {
				if (IndustryHandles(ind, cargo, accepts)) candidates.push_back(ind->index.base());
			}
		}
		if (candidates.empty()) continue;

		/* Seeded by the slot so the same seed binds the same targets; independent of the game's own RNG. */
		std::mt19937 rng(_ap_state.slot_data.world_seed ^ static_cast<uint32_t>(m.location * 2654435761u));
		_ap_state.mission_targets[m.location] = candidates[rng() % candidates.size()];
	}
}

static std::optional<int32_t> MissionTarget(const ApMission &m)
{
	auto it = _ap_state.mission_targets.find(m.location);
	if (it == _ap_state.mission_targets.end()) return std::nullopt;
	return it->second;
}

/* -------------------------------------------------------------------------------- */
/* Missions                                                                          */
/* -------------------------------------------------------------------------------- */

ApProgress ApMissionProgress(const ApMission &m)
{
	ApProgress p;
	p.target = m.amount;
	uint32_t label = m.cargo.empty() ? 0 : LabelFromString(m.cargo);
	const std::string &k = m.kind;

	if (k == "vehicles") p.current = CountRunningVehicles();
	else if (k == "trains") p.current = CountRunningVehicles(VEH_TRAIN);
	else if (k == "road_vehicles") p.current = CountRunningVehicles(VEH_ROAD);
	else if (k == "ships") p.current = CountRunningVehicles(VEH_SHIP);
	else if (k == "aircraft") p.current = CountRunningVehicles(VEH_AIRCRAFT);
	else if (k == "train_stations") p.current = CountStations(StationFacility::Train);
	else if (k == "bus_stops") p.current = CountStations(StationFacility::BusStop);
	else if (k == "truck_stops") p.current = CountStations(StationFacility::TruckStop);
	else if (k == "harbours") p.current = CountStations(StationFacility::Dock);
	else if (k == "airports") p.current = CountStations(StationFacility::Airport);
	else if (k == "stations") p.current = CountStations(std::nullopt);
	else if (k == "towns_served") p.current = CountTownsServed(std::nullopt);
	else if (k == "rail_towns") p.current = CountTownsServed(StationFacility::Train);
	else if (k == "profit_total") p.current = _ap_state.stats.income_total;
	else if (k == "profit_month") p.current = std::max(_ap_state.stats.best_month_income, _ap_state.stats.income_this_month);
	else if (k == "rating_75_months") p.current = _ap_state.stats.best_rating_streak_75;
	else if (k == "rating_90_months") p.current = _ap_state.stats.best_rating_streak_90;
	else if (k == "passengers" || k == "cargo") p.current = Stat(ApStatScope::Total, label);
	else if (k == "cargo_to_station") p.current = BestStationDelivery(label);
	else if (k == "passengers_to_town" || k == "mail_to_town") {
		if (auto target = MissionTarget(m)) p.current = Stat(ApStatScope::Town, label, *target);
	} else if (k == "cargo_to_industry") {
		if (auto target = MissionTarget(m)) p.current = Stat(ApStatScope::ToIndustry, label, *target);
	} else if (k == "cargo_from_industry") {
		if (auto target = MissionTarget(m)) p.current = Stat(ApStatScope::FromIndustry, label, *target);
	}
	return p;
}

static std::string CargoName(const std::string &label)
{
	CargoType cargo = CargoFromLabel(label);
	return IsValidCargoType(cargo) ? GetString(CargoSpec::Get(cargo)->name) : label;
}

static std::string FormatAmount(int64_t amount)
{
	std::string digits = fmt::format("{}", amount);
	for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(i, ",");
	return digits;
}

std::string ApMissionText(const ApMission &m)
{
	const std::string a = FormatAmount(m.amount);
	const std::string &k = m.kind;
	std::string target = "a town or industry that does not exist yet";
	if (auto bound = MissionTarget(m)) {
		if (KindNeedsTown(k) && Town::IsValidID(*bound)) target = GetString(STR_TOWN_NAME, *bound);
		if (KindNeedsIndustry(k) && Industry::IsValidID(*bound)) target = GetString(STR_INDUSTRY_NAME, *bound);
	}

	if (k == "vehicles") return "Have " + a + " vehicles running";
	if (k == "trains") return "Have " + a + " trains running";
	if (k == "road_vehicles") return "Have " + a + " road vehicles running";
	if (k == "ships") return "Have " + a + " ships running";
	if (k == "aircraft") return "Have " + a + " aircraft running";
	if (k == "train_stations") return "Have " + a + " train stations in service";
	if (k == "bus_stops") return "Have " + a + " bus stations in service";
	if (k == "truck_stops") return "Have " + a + " lorry stations in service";
	if (k == "harbours") return "Have " + a + " docks in service";
	if (k == "airports") return "Have " + a + " airports in service";
	if (k == "stations") return "Have " + a + " stations of any kind in service";
	if (k == "towns_served") return "Serve " + a + " different towns";
	if (k == "rail_towns") return "Have train stations in " + a + " different towns";
	if (k == "passengers") return "Transport " + a + " passengers";
	if (k == "passengers_to_town") return "Deliver " + a + " passengers to " + target;
	if (k == "mail_to_town") return "Deliver " + a + " bags of mail to " + target;
	if (k == "profit_total") return "Earn £" + a + " from cargo in total";
	if (k == "profit_month") return "Earn £" + a + " from cargo in a single month";
	if (k == "rating_75_months") return "Keep a station rated 75% or better for " + a + " months in a row";
	if (k == "rating_90_months") return "Keep a station rated 90% or better for " + a + " months in a row";
	if (k == "cargo") return "Transport " + a + " units of " + CargoName(m.cargo);
	if (k == "cargo_to_station") return "Deliver " + a + " units of " + CargoName(m.cargo) + " to a single station";
	if (k == "cargo_to_industry") return "Supply " + a + " units of " + CargoName(m.cargo) + " to " + target;
	if (k == "cargo_from_industry") return "Transport " + a + " units of " + CargoName(m.cargo) + " from " + target;
	return k + " " + a;
}

bool ApIsMissionDone(const ApMission &m)
{
	return _ap_state.checked.contains(m.location);
}

int ApMissionsDone(const std::string &tier)
{
	int count = 0;
	for (const ApMission &m : _ap_state.slot_data.missions) {
		if ((tier.empty() || m.tier == tier) && ApIsMissionDone(m)) count++;
	}
	return count;
}

bool ApIsTierOpen(const std::string &tier)
{
	for (size_t i = 1; i < std::size(TIERS); i++) {
		if (TIERS[i] != tier) continue;
		const std::string &previous = TIERS[i - 1];
		auto it = _ap_state.slot_data.tier_unlock_count.find(previous);
		int needed = it == _ap_state.slot_data.tier_unlock_count.end() ? 0 : it->second;
		return ApMissionsDone(previous) >= needed;
	}
	return true;
}

/* -------------------------------------------------------------------------------- */
/* Goal                                                                              */
/* -------------------------------------------------------------------------------- */

std::vector<ApGoalPart> ApGoalProgress()
{
	const ApGoal &goal = _ap_state.slot_data.goal;
	const Company *c = Company::GetIfValid(_local_company);

	int64_t population = 0;
	int towns = 0;
	for (const Town *t : Town::Iterate()) {
		population += t->cache.population;
		towns++;
	}
	/* A small map cannot hold a big map's population, so the target is capped by the towns that exist. */
	int64_t population_target = std::min<int64_t>(goal.town_population, std::max(1, towns) * 10000);

	uint64_t delivered = 0;
	for (const auto &[key, amount] : _ap_state.stats.deliveries) {
		if ((key >> 56) == static_cast<uint64_t>(ApStatScope::Total)) delivered += amount;
	}

	int64_t yearly_profit = 0;
	if (c != nullptr) {
		for (size_t i = 0; i < 4 && i < c->num_valid_stat_ent; i++) yearly_profit += (c->old_economy[i].income + c->old_economy[i].expenses).base();
	}

	return {
		{"Company value", {c == nullptr ? 0 : CalculateCompanyValue(c).base(), goal.company_value}},
		{"Town population", {population, population_target}},
		{"Vehicles running", {CountRunningVehicles(), goal.vehicle_count}},
		{"Cargo delivered", {static_cast<int64_t>(delivered), goal.cargo_delivered}},
		{"Profit over the last year", {yearly_profit, goal.yearly_profit}},
		{"Missions completed", {ApMissionsDone(), goal.missions}},
	};
}

/* -------------------------------------------------------------------------------- */
/* Shop                                                                              */
/* -------------------------------------------------------------------------------- */

bool ApIsShopSlotVisible(size_t index)
{
	const ApSlotData &data = _ap_state.slot_data;
	if (index < static_cast<size_t>(data.shop_free_slots)) return true;
	if (data.shop_slots_per_mission <= 0) return false;
	int needed = static_cast<int>((index - data.shop_free_slots) / data.shop_slots_per_mission) + 1;
	return ApMissionsDone() >= needed;
}

bool ApIsShopSlotBought(size_t index)
{
	return index < _ap_state.slot_data.shop.size() && _ap_state.checked.contains(_ap_state.slot_data.shop[index].location);
}

std::string ApBuyShopSlot(size_t index)
{
	if (!ApIsActive() || index >= _ap_state.slot_data.shop.size()) return "There is nothing to buy here.";
	if (ApIsShopSlotBought(index)) return "Already bought.";
	if (!ApIsShopSlotVisible(index)) return "Complete more missions to open this slot.";

	const ApShopSlot &slot = _ap_state.slot_data.shop[index];
	if (GetAvailableMoney(_local_company) < Money(slot.price)) return "Not enough money.";

	Backup<CompanyID> cur_company(_current_company, _local_company);
	SubtractMoneyFromCompany(CommandCost(EXPENSES_OTHER, Money(slot.price)));
	cur_company.Restore();

	ApSendCheck(slot.location);
	return {};
}

/* -------------------------------------------------------------------------------- */
/* Evaluation                                                                        */
/* -------------------------------------------------------------------------------- */

static void EvaluateMissions()
{
	if (!ApIsActive()) return;

	for (const ApMission &m : _ap_state.slot_data.missions) {
		if (ApIsMissionDone(m) || !ApIsTierOpen(m.tier)) continue;
		ApProgress p = ApMissionProgress(m);
		if (p.current >= p.target) {
			ApLog("Mission complete: " + ApMissionText(m));
			ApSendCheck(m.location);
		}
	}

	if (!_ap_state.goal_reached) {
		bool all = true;
		for (const ApGoalPart &part : ApGoalProgress()) all &= part.progress.current >= part.progress.target;
		if (all) ApSendGoal();
	}
}

void ApMissionsOnStartGame()
{
	if (!ApIsActive()) return;
	BindMissionTargets();
	EvaluateMissions();
}

static const IntervalTimer<TimerGameEconomy> _ap_missions_daily({TimerGameEconomy::DAY, TimerGameEconomy::Priority::NONE}, [](auto) {
	EvaluateMissions();
});

static const IntervalTimer<TimerGameEconomy> _ap_missions_monthly({TimerGameEconomy::MONTH, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;
	ApStats &s = _ap_state.stats;
	s.best_month_income = std::max(s.best_month_income, s.income_this_month);
	s.income_this_month = 0;

	s.rating_streak_75 = HasStationRatingAtLeast(75) ? s.rating_streak_75 + 1 : 0;
	s.rating_streak_90 = HasStationRatingAtLeast(90) ? s.rating_streak_90 + 1 : 0;
	s.best_rating_streak_75 = std::max(s.best_rating_streak_75, s.rating_streak_75);
	s.best_rating_streak_90 = std::max(s.best_rating_streak_90, s.rating_streak_90);

	/* Industries open and close, so named missions that lost or never had a target try again. */
	BindMissionTargets();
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
