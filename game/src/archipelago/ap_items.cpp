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
#include "../cargotype.h"
#include "../clear_map.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../openttd.h"
#include "../rail.h"
#include "../road.h"
#include "../road_func.h"
#include "../settings_type.h"
#include "../strings_func.h"
#include "../tree_map.h"
#include "../vehicle_cmd.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../command_func.h"
#include "../command_type.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../gfx_func.h"
#include "../industry.h"
#include "../industrytype.h"
#include "../station_base.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../town.h"
#include "../vehicle_base.h"
#include "../table/strings.h"

#include <set>

#include "../safeguards.h"

void FundTownBuildingsForArchipelago(Town *t);
bool BuildStatueForArchipelago(Town *t, CompanyID company);
void RebuildTownRoadsForArchipelago(Town *t);
void TriggerDisasterForArchipelago(uint index);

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

static bool IsWagon(const Engine *e)
{
	return e->type == VEH_TRAIN && e->VehInfo<RailVehicleInfo>().railveh_type == RAILVEH_WAGON;
}

/** What unlocks an engine: an item, and how many copies of it are needed. */
struct ApEngineUnlock {
	int64_t item = 0;
	int copies = 0;

	auto operator<=>(const ApEngineUnlock &) const = default;
};

/** Which item unlocks each engine of the loaded game, and what that was worked out for. */
struct ApEngineUnlockCache {
	std::string slot_data_json;
	size_t engine_count = 0;
	std::map<EngineID, ApEngineUnlock> unlocks;
};

static ApEngineUnlockCache _ap_engine_unlocks;

/**
 * Work out which item unlocks each engine of the loaded game.
 *
 * Engines the slot data names unlock as it says. Every other engine, such as one added by a NewGRF, unlocks
 * together with the named engine of its type that is closest to it in introduction date, spreading ties out.
 * Wagons are always available, so they have no entry.
 */
static const std::map<EngineID, ApEngineUnlock> &EngineUnlocks()
{
	ApEngineUnlockCache &cache = _ap_engine_unlocks;
	if (cache.engine_count == Engine::GetNumItems() && cache.slot_data_json == _ap_state.slot_data_json) return cache.unlocks;
	cache.slot_data_json = _ap_state.slot_data_json;
	cache.engine_count = Engine::GetNumItems();
	cache.unlocks.clear();

	const ApSlotData &data = _ap_state.slot_data;
	for (const auto &[item, tiers] : data.chains) {
		for (size_t tier = 0; tier < tiers.size(); tier++) {
			for (const ApEngineRef &ref : tiers[tier]) {
				if (const Engine *e = FindEngine(ref); e != nullptr) cache.unlocks[e->index] = {item, static_cast<int>(tier + 1)};
			}
		}
	}
	for (const auto &[item, ref] : data.engine_items) {
		if (const Engine *e = FindEngine(ref); e != nullptr) cache.unlocks[e->index] = {item, 1};
	}

	const std::map<EngineID, ApEngineUnlock> known = cache.unlocks;
	std::map<ApEngineUnlock, int> extras;
	for (const Engine *e : Engine::Iterate()) {
		if (!e->IsEnabled() || IsWagon(e) || known.contains(e->index)) continue;
		const ApEngineUnlock *best = nullptr;
		int32_t best_distance = 0;
		for (const auto &[id, unlock] : known) {
			const Engine *k = Engine::Get(id);
			if (k->type != e->type) continue;
			int32_t distance = std::abs((k->intro_date - e->intro_date).base());
			if (best == nullptr || distance < best_distance || (distance == best_distance && extras[unlock] < extras[*best])) {
				best = &unlock;
				best_distance = distance;
			}
		}
		if (best == nullptr) continue;
		cache.unlocks[e->index] = *best;
		extras[*best]++;
	}
	return cache.unlocks;
}

/** Collect every engine the received items unlock. */
static std::set<EngineID> UnlockedEngines()
{
	std::set<EngineID> unlocked;
	for (const auto &[engine, unlock] : EngineUnlocks()) {
		if (ApItemCount(unlock.item) >= unlock.copies) unlocked.insert(engine);
	}
	for (const Engine *e : Engine::IterateType(VEH_TRAIN)) {
		if (IsWagon(e)) unlocked.insert(e->index);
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
	std::set<EngineID> recalled;
	for (uint16_t id : timed.recalled) recalled.insert(EngineID(id));
	for (Engine *e : Engine::Iterate()) {
		if (!e->IsEnabled()) continue;
		if (unlocked.contains(e->index) && !recalled.contains(e->index)) {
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

/** Name the engines an item has unlocked with its latest copy, for the arrival message. */
static std::string DescribeNewEngines(int64_t item)
{
	ApEngineUnlock latest{item, ApItemCount(item)};
	std::vector<std::string> names;
	for (const auto &[engine, unlock] : EngineUnlocks()) {
		if (unlock == latest) names.push_back(GetString(STR_ENGINE_NAME, engine));
	}
	if (names.empty()) return {};
	static constexpr size_t MAX_NAMED = 3;
	std::string text = names[0];
	for (size_t i = 1; i < std::min(names.size(), MAX_NAMED); i++) text += (i + 1 == names.size() ? " and " : ", ") + names[i];
	if (names.size() > MAX_NAMED) text += fmt::format(" and {} more", names.size() - MAX_NAMED);
	return text;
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

static int32_t Today()
{
	return TimerGameEconomy::date.base();
}

/**
 * Make some of the company's vehicles break down right away, just like a natural breakdown.
 * @param c The company.
 * @param percent Share of the vehicles that break down, picked at random.
 * @return How many vehicles broke down.
 */
static int BreakDownVehicles(Company *c, int percent)
{
	std::vector<Vehicle *> candidates;
	for (Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != c->index || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed) || v->IsChainInDepot()) continue;
		if (v->breakdown_ctr != 0) continue;
		candidates.push_back(v);
	}
	size_t count = (candidates.size() * percent + 99) / 100;
	for (size_t i = 0; i < count; i++) {
		size_t pick = i + InteractiveRandomRange(static_cast<uint32_t>(candidates.size() - i));
		std::swap(candidates[i], candidates[pick]);
		/* A counter of 2 starts a breakdown on the vehicle's next tick, just like a natural one. */
		candidates[i]->breakdown_ctr = 2;
		candidates[i]->breakdown_delay = 255;
	}
	return static_cast<int>(count);
}

/** Extend a timed effect by some days, counting from today when it is not active. */
static void ExtendUntil(int32_t &until, int days)
{
	until = std::max(until, Today()) + days;
}

/** Extend a timed effect by some months, counting from today when it is not active. */
static void ExtendUntilMonths(int32_t &until, int months)
{
	TimerGameEconomy::YearMonthDay ymd = TimerGameEconomy::ConvertDateToYMD(TimerGameEconomy::Date{std::max(until, Today())});
	int month = ymd.month + months;
	TimerGameEconomy::Year year = ymd.year + month / 12;
	/* Day 28 exists in every month, so a long month never spills into the next. */
	until = TimerGameEconomy::ConvertYMDToDate(year, month % 12, std::min<TimerGameEconomy::Day>(ymd.day, 28)).base();
}

static void ApplyBoostsToday()
{
	const ApTimedEffects &timed = _ap_state.timed;
	int32_t today = Today();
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

/** Pick the busiest industry the company serves, or the busiest of all when it serves none, skipping one industry. */
static Industry *ChooseBusiestIndustry(Company *c, int32_t skip)
{
	Industry *best_served = nullptr;
	Industry *best_any = nullptr;
	uint32_t served_production = 0;
	uint32_t any_production = 0;
	for (Industry *ind : Industry::Iterate()) {
		if (ind->prod_level == PRODLEVEL_CLOSURE || ind->index.base() == skip) continue;
		uint32_t production = 0;
		bool is_served = false;
		for (const auto &p : ind->produced) {
			if (!IsValidCargoType(p.cargo)) continue;
			production += p.history[LAST_MONTH].production;
			for (const auto &st : ind->stations_near) {
				if (st->owner == c->index && st->goods[p.cargo].HasRating()) is_served = true;
			}
		}
		if (best_any == nullptr || production > any_production) {
			best_any = ind;
			any_production = production;
		}
		if (is_served && (best_served == nullptr || production > served_production)) {
			best_served = ind;
			served_production = production;
		}
	}
	return best_served != nullptr ? best_served : best_any;
}

/** Put an industry back to the production level it had before an override, if it still exists. */
static void EndIndustryOverride(ApIndustryOverride &o)
{
	if (o.industry >= 0) {
		if (Industry *ind = Industry::GetIfValid(o.industry); ind != nullptr && ind->prod_level != PRODLEVEL_CLOSURE) {
			ind->prod_level = o.saved_level;
			ind->RecomputeProductionMultipliers();
			SetWindowDirty(WC_INDUSTRY_VIEW, ind->index);
		}
	}
	o = {};
}

/**
 * Hold the company's busiest industry at a production level for some months.
 *
 * The industry another override holds is never picked, so the two never fight over what to restore.
 */
static Industry *StartIndustryOverride(ApIndustryOverride &o, const ApIndustryOverride &other, Company *c, uint8_t level, int months)
{
	EndIndustryOverride(o);
	Industry *ind = ChooseBusiestIndustry(c, other.industry);
	if (ind == nullptr) return nullptr;
	o.industry = ind->index.base();
	o.saved_level = ind->prod_level;
	ExtendUntilMonths(o.until, months);
	ind->prod_level = level;
	ind->RecomputeProductionMultipliers();
	SetWindowDirty(WC_INDUSTRY_VIEW, ind->index);
	return ind;
}

/** The town with the most inhabitants, optionally skipping towns where the company already has a statue. */
static Town *LargestTown(CompanyID without_statue_of = CompanyID::Invalid())
{
	Town *best = nullptr;
	for (Town *t : Town::Iterate()) {
		if (without_statue_of != CompanyID::Invalid() && t->statues.Test(without_statue_of)) continue;
		if (best == nullptr || t->cache.population > best->cache.population) best = t;
	}
	return best;
}

/** Fund new buildings, usually in the largest town but now and then in a few smaller ones instead. */
static std::string FundTowns()
{
	static constexpr uint32_t SMALL_TOWNS_CHANCE_PERCENT = 25;
	static constexpr size_t SMALL_TOWNS_FUNDED = 3;
	std::vector<Town *> towns;
	for (Town *t : Town::Iterate()) towns.push_back(t);
	if (towns.empty()) return {};
	std::sort(towns.begin(), towns.end(), [](const Town *a, const Town *b) { return a->cache.population > b->cache.population; });

	if (towns.size() > 1 && InteractiveRandomRange(100) < SMALL_TOWNS_CHANCE_PERCENT) {
		std::vector<Town *> smaller(towns.begin() + towns.size() / 2, towns.end());
		size_t count = std::min(SMALL_TOWNS_FUNDED, smaller.size());
		std::string names;
		for (size_t i = 0; i < count; i++) {
			size_t pick = i + InteractiveRandomRange(static_cast<uint32_t>(smaller.size() - i));
			std::swap(smaller[i], smaller[pick]);
			FundTownBuildingsForArchipelago(smaller[i]);
			names += (i == 0 ? "" : (i + 1 == count ? " and " : ", ")) + smaller[i]->GetCachedName();
		}
		return names + " are growing";
	}
	FundTownBuildingsForArchipelago(towns[0]);
	return towns[0]->GetCachedName() + " is growing";
}

/** Stop every vehicle of the company that may be stopped, returning how many were stopped. */
static int StopAllVehicles(Company *c)
{
	std::vector<VehicleID> running;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner == c->index && v->IsPrimaryVehicle() && !v->vehstatus.Any({VehState::Stopped, VehState::Crashed})) running.push_back(v->index);
	}
	Backup<CompanyID> cur_company(_current_company, c->index);
	int stopped = 0;
	for (VehicleID id : running) {
		if (Command<CMD_START_STOP_VEHICLE>::Do(DoCommandFlag::Execute, id, false).Succeeded()) stopped++;
	}
	cur_company.Restore();
	return stopped;
}

/** Take a share of the company's buyable vehicle models off the market for some months. */
static std::string RecallProducts(Company *c, int percent, int months)
{
	std::set<uint16_t> recalled(_ap_state.timed.recalled.begin(), _ap_state.timed.recalled.end());
	std::vector<uint16_t> candidates;
	for (const Engine *e : Engine::Iterate()) {
		if (e->IsEnabled() && !IsWagon(e) && e->company_avail.Test(c->index) && !recalled.contains(e->index.base())) candidates.push_back(e->index.base());
	}
	size_t count = (candidates.size() * percent + 99) / 100;
	for (size_t i = 0; i < count; i++) {
		size_t pick = i + InteractiveRandomRange(static_cast<uint32_t>(candidates.size() - i));
		std::swap(candidates[i], candidates[pick]);
		_ap_state.timed.recalled.push_back(candidates[i]);
	}
	ExtendUntilMonths(_ap_state.timed.recall_until, months);
	ApRefreshEngineAvailability();
	return fmt::format("{} vehicle models recalled", count);
}

/** Lower the company's rating in every town by a lot, though never below appalling because of this. */
static void CauseScandal(Company *c)
{
	static constexpr int SCANDAL_RATING_LOSS = 500;
	for (Town *t : Town::Iterate()) {
		if (!t->have_ratings.Test(c->index)) {
			t->have_ratings.Set(c->index);
			t->ratings[c->index] = RATING_INITIAL;
		}
		int16_t &rating = t->ratings[c->index];
		rating = std::min<int>(rating, std::max(RATING_APPALLING, rating - SCANDAL_RATING_LOSS));
	}
	SetWindowClassesDirty(WC_TOWN_AUTHORITY);
	SetWindowClassesDirty(WC_TOWN_VIEW);
}

/** Burn the trees around one of the company's stations, returning a description. */
static std::string StartWildfire(Company *c)
{
	static constexpr int WILDFIRE_RADIUS = 20;
	std::vector<const Station *> owned;
	for (const Station *st : Station::Iterate()) {
		if (st->owner == c->index) owned.push_back(st);
	}
	if (owned.empty()) return {};
	const Station *target = owned[InteractiveRandomRange(static_cast<uint32_t>(owned.size()))];

	int burned = 0;
	int cx = TileX(target->xy);
	int cy = TileY(target->xy);
	for (int y = std::max(0, cy - WILDFIRE_RADIUS); y <= std::min<int>(Map::MaxY(), cy + WILDFIRE_RADIUS); y++) {
		for (int x = std::max(0, cx - WILDFIRE_RADIUS); x <= std::min<int>(Map::MaxX(), cx + WILDFIRE_RADIUS); x++) {
			TileIndex tile = TileXY(x, y);
			if (!IsTileType(tile, MP_TREES)) continue;
			/* Trees on the shore stand partly in water, so they cannot burn. */
			ClearGround ground;
			switch (GetTreeGround(tile)) {
				case TREE_GROUND_SHORE: continue;
				case TREE_GROUND_ROUGH: ground = CLEAR_ROUGH; break;
				case TREE_GROUND_SNOW_DESERT:
				case TREE_GROUND_ROUGH_SNOW: ground = _settings_game.game_creation.landscape == LandscapeType::Tropic ? CLEAR_DESERT : CLEAR_SNOW; break;
				default: ground = CLEAR_GRASS; break;
			}
			MakeClear(tile, ground, ground == CLEAR_DESERT ? 3 : GetTreeDensity(tile));
			MarkTileDirtyByTile(tile);
			burned++;
		}
	}
	return fmt::format("{} trees burned near {}", burned, GetString(STR_STATION_NAME, target->index));
}

/** Set the cargo payment level for some months; an opposite effect that is running is cancelled instead. */
static std::string ChangeDemand(int percent, int months, const char *started, const char *cancelled)
{
	ApTimedEffects &timed = _ap_state.timed;
	bool active = timed.payment_until > Today();
	if (active && (timed.payment_percent > 100) != (percent > 100)) {
		timed.payment_until = 0;
		timed.payment_percent = 100;
		return cancelled;
	}
	if (!active) timed.payment_until = 0;
	timed.payment_percent = percent;
	ExtendUntilMonths(timed.payment_until, months);
	return fmt::format("{}: cargo pays {}%", started, percent);
}

/** Make breakdowns one step more likely for some months, or break half the fleet when they cannot get more likely. */
static std::string StartBreakdownCrisis(Company *c, int months)
{
	static constexpr int MOST_BREAKDOWNS = 2;
	ApTimedEffects &timed = _ap_state.timed;
	int current = _settings_game.difficulty.vehicle_breakdowns;
	if (current >= MOST_BREAKDOWNS) return fmt::format("{} vehicles broke down", BreakDownVehicles(c, 50));
	if (timed.breakdowns_saved < 0) timed.breakdowns_saved = current;
	_settings_game.difficulty.vehicle_breakdowns = current + 1;
	ExtendUntilMonths(timed.breakdowns_until, months);
	return "vehicles break down more often";
}

/** Apply a non-vehicle item, returning a short description of what happened. */
static std::string ApplyEffect(const ApEffect &e)
{
	Company *c = ApCompany();
	if (c == nullptr) return {};
	const std::string &t = e.type;
	ApTimedEffects &timed = _ap_state.timed;

	if (t == "cash") {
		ChangeMoney(c, Money(e.amount));
		return {};
	}
	if (t == "loan_reduction") {
		c->current_loan = std::max<Money>(0, c->current_loan - Money(e.amount));
		InvalidateWindowClassesData(WC_FINANCES);
		return {};
	}
	if (t == "reliability_boost") {
		ExtendUntil(timed.reliability_until, e.days);
		ApplyBoostsToday();
		return "vehicles at full reliability";
	}
	if (t == "station_boost") {
		ExtendUntil(timed.station_boost_until, e.days);
		ApplyBoostsToday();
		return "station ratings maxed";
	}
	if (t == "high_demand") return ChangeDemand(e.percent, e.months, "high demand", "the recession is over");
	if (t == "recession") return ChangeDemand(e.percent, e.months, "recession", "the high demand is over");
	if (t == "town_fund") return FundTowns();
	if (t == "civic_honours") {
		Town *town = LargestTown(c->index);
		if (town == nullptr || !BuildStatueForArchipelago(town, c->index)) return {};
		return town->GetCachedName() + " put up a statue in your honour";
	}
	if (t == "industry_boost") {
		Industry *ind = StartIndustryOverride(timed.boost, timed.strike, c, PRODLEVEL_MAXIMUM, e.months);
		return ind == nullptr ? std::string{} : GetString(STR_INDUSTRY_NAME, ind->index) + " is producing all it can";
	}
	if (t == "maintenance_surge") {
		timed.costs_percent = e.percent;
		ExtendUntilMonths(timed.costs_until, e.months);
		return fmt::format("operating costs up {}%", e.percent);
	}
	if (t == "fuel_shortage") {
		ExtendUntil(timed.fuel_shortage_until, e.days);
		return "road vehicles and trains at half speed";
	}
	if (t == "breakdown_crisis") return StartBreakdownCrisis(c, e.months);
	if (t == "driver_strike") return fmt::format("{} vehicles stopped", StopAllVehicles(c));
	if (t == "industry_strike") {
		Industry *ind = StartIndustryOverride(timed.strike, timed.boost, c, PRODLEVEL_MINIMUM, e.months);
		return ind == nullptr ? std::string{} : GetString(STR_INDUSTRY_NAME, ind->index) + " is on strike";
	}
	if (t == "product_recall") return RecallProducts(c, e.percent, e.months);
	if (t == "town_roadworks") {
		Town *town = LargestTown();
		if (town == nullptr) return {};
		RebuildTownRoadsForArchipelago(town);
		return town->GetCachedName() + " is rebuilding its roads";
	}
	if (t == "company_scandal") {
		CauseScandal(c);
		return "every town thinks less of you";
	}
	if (t == "wildfire") return StartWildfire(c);
	if (t == "disaster") {
		TriggerDisasterForArchipelago(e.index);
		return {};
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

	if (auto cargo = data.cargo_items.find(item); cargo != data.cargo_items.end()) {
		return "vehicles can now load it";
	}

	if (data.chains.contains(item) || data.engine_items.contains(item)) {
		ApRefreshEngineAvailability();
		std::string engines = DescribeNewEngines(item);
		return engines.empty() ? std::string{} : "unlocked " + engines;
	}
	return {};
}

Money ApAdjustCargoProfit(Money profit)
{
	const ApTimedEffects &timed = _ap_state.timed;
	if (!ApIsActive() || timed.payment_until <= Today()) return profit;
	return profit * timed.payment_percent / 100;
}

Money ApAdjustOperatingCost(CompanyID company, Money cost)
{
	const ApTimedEffects &timed = _ap_state.timed;
	if (!ApIsActive() || company != _local_company || timed.costs_until <= Today()) return cost;
	return cost + cost * timed.costs_percent / 100;
}

bool ApIsFuelShortage(Owner owner)
{
	return ApIsActive() && owner == _local_company && _ap_state.timed.fuel_shortage_until > Today();
}

bool ApMayLoadCargo(Owner owner, CargoType cargo)
{
	const ApSlotData &data = _ap_state.slot_data;
	if (!ApIsActive() || !data.cargosanity || owner != _local_company) return true;
	const CargoSpec *cs = CargoSpec::Get(cargo);
	bool known = false;
	for (const auto &[item, label] : data.cargo_items) {
		if (label.size() != 4) continue;
		CargoLabel item_label{static_cast<uint32_t>(label[0]) << 24 | static_cast<uint32_t>(label[1]) << 16 | static_cast<uint32_t>(label[2]) << 8 | static_cast<uint32_t>(label[3])};
		if (item_label != cs->label) continue;
		if (ApItemCount(item) > 0) return true;
		known = true;
	}
	/* Cargo the slot has no item for can never be unlocked, so it is never locked either. */
	return !known;
}

bool ApIsIndustryUnservable(const Industry *industry)
{
	if (!ApIsActive() || !_ap_state.slot_data.cargosanity) return false;
	/* Processing industries are served by delivering to them, the others by picking up from them. */
	bool processing = GetIndustrySpec(industry->type)->life_type.Test(IndustryLifeType::Processing);
	bool any_cargo = false;
	auto servable = [&](CargoType cargo) {
		if (!IsValidCargoType(cargo)) return false;
		any_cargo = true;
		return ApMayLoadCargo(_local_company, cargo);
	};
	if (processing) {
		for (const auto &a : industry->accepted) {
			if (servable(a.cargo)) return false;
		}
	} else {
		for (const auto &p : industry->produced) {
			if (servable(p.cargo)) return false;
		}
	}
	return any_cargo;
}

bool ApIsIndustryHeld(IndustryID industry)
{
	if (!ApIsActive()) return false;
	const ApTimedEffects &timed = _ap_state.timed;
	return timed.strike.industry == industry.base() || timed.boost.industry == industry.base();
}

/** Timed effects are renewed every day and undone when they run out. */
static const IntervalTimer<TimerGameEconomy> _ap_effects_daily({TimerGameEconomy::DAY, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;
	ApplyBoostsToday();
	ApTimedEffects &timed = _ap_state.timed;
	int32_t today = Today();
	if (timed.breakdowns_until != 0 && timed.breakdowns_until <= today) {
		if (timed.breakdowns_saved >= 0) _settings_game.difficulty.vehicle_breakdowns = timed.breakdowns_saved;
		timed.breakdowns_until = 0;
		timed.breakdowns_saved = -1;
	}
	if (timed.strike.industry >= 0 && timed.strike.until <= today) EndIndustryOverride(timed.strike);
	if (timed.boost.industry >= 0 && timed.boost.until <= today) EndIndustryOverride(timed.boost);
	if (timed.recall_until != 0 && timed.recall_until <= today) {
		timed.recall_until = 0;
		timed.recalled.clear();
		ApRefreshEngineAvailability();
	}
});
