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

void ApOnCargoDelivered(CompanyID company, CargoType cargo, uint amount, const Station *st, Source source, Money profit, VehicleType vehicle_type)
{
	if (!ApIsActive() || company != _local_company || amount == 0) return;

	uint32_t label = CargoSpec::Get(cargo)->label.base();
	AddStat(ApStatScope::Total, label, 0, amount);
	AddStat(ApStatScope::Station, label, st->index.base(), amount);
	if (st->town != nullptr) AddStat(ApStatScope::Town, label, st->town->index.base(), amount);
	if (source.type == SourceType::Industry && source.id != Source::Invalid) AddStat(ApStatScope::FromIndustry, label, source.id, amount);
	AddStat(ApStatScope::ByVehicleType, label, vehicle_type, amount);

	ApOnRuinDelivery(cargo, amount, st);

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

/** The vehicle type a mission asks for, if it names a known one. */
static std::optional<VehicleType> MissionVehicleType(const ApMission &m)
{
	if (m.vehicle_type == "train") return VEH_TRAIN;
	if (m.vehicle_type == "road") return VEH_ROAD;
	if (m.vehicle_type == "ship") return VEH_SHIP;
	if (m.vehicle_type == "aircraft") return VEH_AIRCRAFT;
	return std::nullopt;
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
	} else if (k == "cargo_by_vehicle") {
		if (auto type = MissionVehicleType(m)) p.current = Stat(ApStatScope::ByVehicleType, label, *type);
	}
	return p;
}

std::string ApMissionText(const ApMission &m)
{
	const std::string &k = m.kind;
	const int64_t a = m.amount;

	if (k == "vehicles") return GetString(STR_AP_MISSION_VEHICLES, a);
	if (k == "trains") return GetString(STR_AP_MISSION_TRAINS, a);
	if (k == "road_vehicles") return GetString(STR_AP_MISSION_ROAD_VEHICLES, a);
	if (k == "ships") return GetString(STR_AP_MISSION_SHIPS, a);
	if (k == "aircraft") return GetString(STR_AP_MISSION_AIRCRAFT, a);
	if (k == "train_stations") return GetString(STR_AP_MISSION_TRAIN_STATIONS, a);
	if (k == "bus_stops") return GetString(STR_AP_MISSION_BUS_STOPS, a);
	if (k == "truck_stops") return GetString(STR_AP_MISSION_TRUCK_STOPS, a);
	if (k == "harbours") return GetString(STR_AP_MISSION_HARBOURS, a);
	if (k == "airports") return GetString(STR_AP_MISSION_AIRPORTS, a);
	if (k == "stations") return GetString(STR_AP_MISSION_STATIONS, a);
	if (k == "towns_served") return GetString(STR_AP_MISSION_TOWNS_SERVED, a);
	if (k == "rail_towns") return GetString(STR_AP_MISSION_RAIL_TOWNS, a);
	if (k == "profit_total") return GetString(STR_AP_MISSION_PROFIT_TOTAL, Money(a));
	if (k == "profit_month") return GetString(STR_AP_MISSION_PROFIT_MONTH, Money(a));
	if (k == "rating_75_months") return GetString(STR_AP_MISSION_RATING_75, a);
	if (k == "rating_90_months") return GetString(STR_AP_MISSION_RATING_90, a);

	/* Everything else is about an amount of one cargo, which the game formats with the cargo's own units. */
	CargoType cargo = CargoFromLabel(m.cargo);
	if (!IsValidCargoType(cargo)) return GetString(STR_AP_MISSION_UNKNOWN, k + " " + m.cargo, a);
	auto bound = MissionTarget(m);

	if (k == "passengers" || k == "cargo") return GetString(STR_AP_MISSION_TRANSPORT, cargo, a);
	if (k == "cargo_by_vehicle") {
		switch (MissionVehicleType(m).value_or(VEH_INVALID)) {
			case VEH_TRAIN: return GetString(STR_AP_MISSION_TRANSPORT_BY_TRAIN, cargo, a);
			case VEH_ROAD: return GetString(STR_AP_MISSION_TRANSPORT_BY_ROAD, cargo, a);
			case VEH_SHIP: return GetString(STR_AP_MISSION_TRANSPORT_BY_SHIP, cargo, a);
			case VEH_AIRCRAFT: return GetString(STR_AP_MISSION_TRANSPORT_BY_AIRCRAFT, cargo, a);
			default: break;
		}
	}
	if (k == "cargo_to_station") return GetString(STR_AP_MISSION_DELIVER_TO_STATION, cargo, a);
	if (k == "passengers_to_town" || k == "mail_to_town") {
		if (bound.has_value() && Town::IsValidID(*bound)) return GetString(STR_AP_MISSION_DELIVER_TO_TOWN, cargo, a, TownID(*bound));
		return GetString(STR_AP_MISSION_DELIVER_TO_TOWN_UNBOUND, cargo, a);
	}
	if (k == "cargo_to_industry") {
		if (bound.has_value() && Industry::IsValidID(*bound)) return GetString(STR_AP_MISSION_SUPPLY_INDUSTRY, cargo, a, IndustryID(*bound));
		return GetString(STR_AP_MISSION_SUPPLY_INDUSTRY_UNBOUND, cargo, a);
	}
	if (k == "cargo_from_industry") {
		if (bound.has_value() && Industry::IsValidID(*bound)) return GetString(STR_AP_MISSION_TRANSPORT_FROM_INDUSTRY, cargo, a, IndustryID(*bound));
		return GetString(STR_AP_MISSION_TRANSPORT_FROM_INDUSTRY_UNBOUND, cargo, a);
	}
	return GetString(STR_AP_MISSION_UNKNOWN, k, a);
}

std::optional<ApMissionPlace> ApGetMissionPlace(const ApMission &m)
{
	auto bound = MissionTarget(m);
	if (!bound.has_value()) return std::nullopt;
	const std::string &k = m.kind;
	if ((k == "passengers_to_town" || k == "mail_to_town") && Town::IsValidID(*bound)) {
		return ApMissionPlace{GetString(STR_TOWN_NAME, TownID(*bound)), Town::Get(*bound)->xy};
	}
	if ((k == "cargo_to_industry" || k == "cargo_from_industry") && Industry::IsValidID(*bound)) {
		return ApMissionPlace{GetString(STR_INDUSTRY_NAME, IndustryID(*bound)), Industry::Get(*bound)->location.tile};
	}
	return std::nullopt;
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

	std::vector<ApGoalPart> parts = {
		{GetString(STR_AP_GOAL_COMPANY_VALUE), {c == nullptr ? 0 : CalculateCompanyValue(c).base(), goal.company_value}, true},
		{GetString(STR_AP_GOAL_TOWN_POPULATION), {population, goal.town_population == 0 ? 0 : population_target}, false},
		{GetString(STR_AP_GOAL_VEHICLES), {CountRunningVehicles(), goal.vehicle_count}, false},
		{GetString(STR_AP_GOAL_CARGO), {static_cast<int64_t>(delivered), goal.cargo_delivered}, false},
		{GetString(STR_AP_GOAL_YEARLY_PROFIT), {yearly_profit, goal.yearly_profit}, true},
		{GetString(STR_AP_GOAL_MISSIONS), {ApMissionsDone(), goal.missions}, false},
		{GetString(STR_AP_GOAL_FIGURINES), {goal.figurine_item == 0 ? 0 : ApItemCount(goal.figurine_item), goal.figurines}, false},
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
	return index < data.shop.size() && ApMissionsDone() >= data.shop[index].missions;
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

	AnnounceNewShopSlots();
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
