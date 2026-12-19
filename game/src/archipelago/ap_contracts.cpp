/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_contracts.cpp Contracts: the rounds they are offered in, and the progress made on accepted ones. */

#include "../stdafx.h"
#include "ap_contracts.h"
#include "ap_cargo.h"
#include "ap_gui.h"
#include "ap_items.h"
#include "ap_session.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../industry.h"
#include "../map_func.h"
#include "../news_func.h"
#include "../order_base.h"
#include "../roadveh.h"
#include "../ship.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../timer/timer_game_tick.h"
#include "../town.h"
#include "../town_cmd.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../water_map.h"
#include "../table/strings.h"

#include <random>
#include <set>
#include <unordered_map>

#include "../safeguards.h"

/** Named industries a service request lets the player choose from. */
static constexpr size_t MAX_SERVICE_INDUSTRIES = 3;
/** Speed a train has to keep up for Shinkansen. */
static constexpr int SHINKANSEN_SPEED = 150;
/** Station rating Efficient Service asks for, in percent. */
static constexpr int EFFICIENT_SERVICE_RATING = 70;
/** Days a town has to hate the company before it counts for Vilified, about half a year. */
static constexpr int VILIFIED_DAYS = 180;
/** Revenue a year needs before its profit margin counts for Good Returns. */
static constexpr int64_t GOOD_RETURNS_MIN_REVENUE = 20'000;
/** Towns smaller than this are not chosen for Boom Town when there are others. */
static constexpr uint32_t BOOM_TOWN_MIN_POPULATION = 200;

/** Times cargo has to be transferred on its way to count for Hot Potato. */
static constexpr int HOT_POTATO_TRANSFERS = 6;
/** Share of the map's shorter side that Coast to Coast deliveries have to cover, in percent. */
static constexpr uint COAST_TO_COAST_PERCENT = 80;
/** How many of its nearest towns count as a town's neighbours when measuring how far apart towns are. */
static constexpr size_t TOWN_NEIGHBOURS = 3;
/** Shortest limit for the length of short trips, in tiles, so there is always room for two airports. */
static constexpr int64_t SHORT_TRIP_MIN_LIMIT = 25;

static void StartMoneyContracts(ApRoundState &state, size_t round);

static const ApContractsData &Data()
{
	return _ap_state.slot_data.contracts;
}

static CargoType CargoFromLabel(const std::string &text)
{
	uint32_t label = 0;
	for (size_t i = 0; i < 4; i++) label = (label << 8) | static_cast<uint8_t>(i < text.size() ? text[i] : ' ');
	return GetCargoTypeByLabel(CargoLabel{label});
}

/** The vehicle type a contract is about, or VEH_INVALID when it is about any. */
static VehicleType ContractVehicleType(const ApContract &contract)
{
	if (contract.vehicle_type == "train") return VEH_TRAIN;
	if (contract.vehicle_type == "road") return VEH_ROAD;
	if (contract.vehicle_type == "ship") return VEH_SHIP;
	if (contract.vehicle_type == "aircraft") return VEH_AIRCRAFT;
	return VEH_INVALID;
}

/** A contract of a round by its number, which counts the backups after the offers. */
static const ApContract &ContractByNumber(size_t round, int number)
{
	const ApContractRound &data = Data().rounds[round];
	size_t index = static_cast<size_t>(number);
	return index < data.offers.size() ? data.offers[index] : data.backups[index - data.offers.size()];
}

const ApContract &ApGetOfferedContract(size_t round, size_t offer)
{
	return ContractByNumber(round, _ap_state.rounds[round].offers[offer].contract);
}

/* -------------------------------------------------------------------------------- */
/* Rounds                                                                            */
/* -------------------------------------------------------------------------------- */

int ApContractTiersDone()
{
	int done = 0;
	for (const ApContractRound &round : Data().rounds) {
		for (const auto &tiers : round.locations) {
			for (int64_t location : tiers) done += _ap_state.checked.contains(location);
		}
	}
	return done;
}

int ApFinalTiersDone()
{
	int done = 0;
	for (const ApContractRound &round : Data().rounds) {
		for (const auto &tiers : round.locations) done += _ap_state.checked.contains(tiers.back());
	}
	return done;
}

int ApContractTiersTotal()
{
	int total = 0;
	for (const ApContractRound &round : Data().rounds) {
		for (const auto &tiers : round.locations) total += static_cast<int>(tiers.size());
	}
	return total;
}

int ApTiersUntilRound(size_t round)
{
	return std::max(0, static_cast<int>(round) * Data().tiers_per_round - ApContractTiersDone());
}

bool ApIsRoundOpen(size_t round)
{
	return round < _ap_state.rounds.size();
}

bool ApIsRoundAccepted(size_t round)
{
	return ApIsRoundOpen(round) && !_ap_state.rounds[round].accepted.empty();
}

ApUnlockCount ApRoundUnlocks(size_t round)
{
	ApUnlockCount count;
	count.expected = Data().rounds[round].unlocks_expected;
	for (const auto &[item, name] : Data().unlock_names) count.found += ApItemCount(item);
	return count;
}

std::string ApAcceptContracts(size_t round, const std::vector<int> &offers)
{
	if (!ApIsActive()) return "There is no Archipelago game.";
	if (!ApIsRoundOpen(round)) return "This round is not open yet.";
	if (ApIsRoundAccepted(round)) return "The contracts of this round have already been chosen.";
	std::set<int> unique(offers.begin(), offers.end());
	if (offers.size() != AP_CONTRACT_PICKS || unique.size() != offers.size()) return fmt::format("Choose exactly {} different contracts.", AP_CONTRACT_PICKS);
	ApRoundState &state = _ap_state.rounds[round];
	if (*unique.begin() < 0 || static_cast<size_t>(*unique.rbegin()) >= state.offers.size()) return "There is no such contract.";

	for (int offer : offers) {
		ApAcceptedContract &accepted = state.accepted.emplace_back();
		accepted.offer = offer;
		accepted.year = TimerGameEconomy::year.base();
	}
	for (int offer : offers) ApLog("Contract accepted: " + ApContractName(ApGetOfferedContract(round, offer)));
	StartMoneyContracts(state, round);
	ApInvalidateWindows();
	return {};
}

/* -------------------------------------------------------------------------------- */
/* Places on the map                                                                 */
/* -------------------------------------------------------------------------------- */

static bool IsServiceRequest(const ApContract &contract)
{
	return contract.kind == "service_from" || contract.kind == "service_to";
}

static bool IndustryHandles(const Industry *ind, CargoType cargo, bool accepts)
{
	if (accepts) {
		return std::any_of(ind->accepted.begin(), ind->accepted.end(), [cargo](const auto &a) { return a.cargo == cargo; });
	}
	return std::any_of(ind->produced.begin(), ind->produced.end(), [cargo](const auto &p) { return p.cargo == cargo; });
}

static std::vector<int32_t> IndustriesHandling(const std::string &label, bool accepts)
{
	std::vector<int32_t> found;
	CargoType cargo = CargoFromLabel(label);
	if (!IsValidCargoType(cargo)) return found;
	for (const Industry *ind : Industry::Iterate()) {
		if (IndustryHandles(ind, cargo, accepts)) found.push_back(ind->index.base());
	}
	return found;
}

static bool TownsProduce(CargoType cargo)
{
	TownProductionEffect effect = CargoSpec::Get(cargo)->town_production_effect;
	return effect == TPE_PASSENGERS || effect == TPE_MAIL;
}

/** Whether the map has what a contract is about. */
static bool IsPossibleOnMap(const ApContract &contract)
{
	if (contract.cargo.empty()) return true;
	CargoType cargo = CargoFromLabel(contract.cargo);
	if (!IsValidCargoType(cargo)) return false;

	std::vector<int32_t> sources = IndustriesHandling(contract.cargo, false);
	std::vector<int32_t> destinations = IndustriesHandling(contract.cargo, true);
	if (contract.kind == "service_from" && sources.empty()) return false;
	if (contract.kind == "service_to" && destinations.empty()) return false;
	bool from_town = TownsProduce(cargo);
	bool to_town = CargoSpec::Get(cargo)->town_acceptance_effect != TAE_NONE;
	if ((!from_town && sources.empty()) || (!to_town && destinations.empty())) return false;
	/* Industries such as banks both hand out and take the same cargo, but not from themselves. */
	return from_town || to_town || sources.size() > 1 || destinations.size() > 1 || sources[0] != destinations[0];
}

/** Towns that grow without needing deliveries, and preferably not the very smallest ones. */
static std::vector<int32_t> BoomTownCandidates()
{
	std::vector<int32_t> good, any;
	for (const Town *t : Town::Iterate()) {
		any.push_back(t->index.base());
		bool demanding = std::any_of(t->goal.begin(), t->goal.end(), [](uint32_t goal) { return goal != 0; });
		if (!demanding && t->cache.population >= BOOM_TOWN_MIN_POPULATION) good.push_back(t->index.base());
	}
	return good.empty() ? any : good;
}

/** Average distance between towns and the ones nearest to them, in tiles. */
static int64_t NeighbouringTownDistance()
{
	int64_t total = 0;
	int64_t count = 0;
	std::vector<uint> distances;
	for (const Town *t : Town::Iterate()) {
		distances.clear();
		for (const Town *other : Town::Iterate()) {
			if (other != t) distances.push_back(DistanceManhattan(t->xy, other->xy));
		}
		size_t nearest = std::min(distances.size(), TOWN_NEIGHBOURS);
		std::partial_sort(distances.begin(), distances.begin() + nearest, distances.end());
		for (size_t i = 0; i < nearest; i++) total += distances[i];
		count += nearest;
	}
	return count == 0 ? 0 : total / count;
}

/** The longest trip that counts for a contract about short trips, rounded up to a multiple of 5 tiles. */
static int64_t ShortTripLimit(const ApContract &contract)
{
	int64_t distance = NeighbouringTownDistance();
	/* Boats have to go around land, and fewer towns are on the coast. */
	if (contract.kind == "across_lake") distance = distance * 3 / 2;
	return std::max(SHORT_TRIP_MIN_LIMIT, (distance + 4) / 5 * 5);
}

static uint CoastToCoastDistance()
{
	return std::min(Map::SizeX(), Map::SizeY()) * COAST_TO_COAST_PERCENT / 100;
}

/** Choose the towns or industries an offer is about, when it needs some and does not have them yet. */
static void BindOffer(size_t round, size_t position, ApOffer &offer)
{
	const ApContract &contract = ContractByNumber(round, offer.contract);
	if (offer.base == 0 && (contract.kind == "puddle_hopper" || contract.kind == "across_lake")) offer.base = ShortTripLimit(contract);

	bool boom_town = contract.kind == "boom_town";
	if (!boom_town && !IsServiceRequest(contract)) return;

	std::erase_if(offer.targets, [boom_town](int32_t target) { return boom_town ? !Town::IsValidID(target) : !Industry::IsValidID(target); });
	if (!offer.targets.empty()) return;

	std::vector<int32_t> candidates = boom_town ? BoomTownCandidates() : IndustriesHandling(contract.cargo, contract.kind == "service_to");
	/* Seeded by the slot so the same seed names the same places; independent of the game's own RNG. */
	std::mt19937 rng(_ap_state.slot_data.world_seed ^ static_cast<uint32_t>((round * 100 + position + 1) * 2654435761u));
	std::shuffle(candidates.begin(), candidates.end(), rng);
	candidates.resize(std::min(candidates.size(), boom_town ? size_t{1} : MAX_SERVICE_INDUSTRIES));
	offer.targets = std::move(candidates);
	if (boom_town && !offer.targets.empty()) offer.base = Town::Get(offer.targets[0])->cache.population;
}

/** Put together the offers of a round that has just opened, replacing contracts this map has no place for. */
static ApRoundState OpenRound(size_t round)
{
	const ApContractRound &data = Data().rounds[round];
	ApRoundState state;
	size_t next_backup = data.offers.size();
	for (size_t i = 0; i < data.offers.size(); i++) {
		ApOffer &offer = state.offers.emplace_back();
		offer.contract = static_cast<int>(i);
		if (!IsPossibleOnMap(data.offers[i]) && next_backup < data.offers.size() + data.backups.size()) {
			offer.contract = static_cast<int>(next_backup++);
		}
		BindOffer(round, i, offer);
	}
	return state;
}

/** Open every round that enough tiers have been completed for. */
static void OpenRounds()
{
	while (_ap_state.rounds.size() < Data().rounds.size() && ApTiersUntilRound(_ap_state.rounds.size()) == 0) {
		size_t round = _ap_state.rounds.size();
		_ap_state.rounds.push_back(OpenRound(round));
		AddNewsItem(GetEncodedString(STR_AP_NEWS_CONTRACTS, static_cast<int>(round + 1), static_cast<int>(AP_CONTRACT_PICKS)), NewsType::General, NewsStyle::Normal, {});
		ApInvalidateWindows();
	}
}

/** Whether every tier of an accepted contract is completed. */
static bool IsFinished(size_t round, size_t pick)
{
	for (size_t tier = 0; tier < 3; tier++) {
		if (!ApIsTierDone(round, pick, tier)) return false;
	}
	return true;
}

bool ApIsIndustryInContract(IndustryID industry)
{
	if (!ApIsActive()) return false;
	auto names = [&](size_t round, size_t offer) {
		const ApOffer &o = _ap_state.rounds[round].offers[offer];
		return IsServiceRequest(ContractByNumber(round, o.contract)) && std::ranges::find(o.targets, industry.base()) != o.targets.end();
	};
	for (size_t round = 0; round < _ap_state.rounds.size(); round++) {
		const ApRoundState &state = _ap_state.rounds[round];
		if (state.accepted.empty()) {
			for (size_t offer = 0; offer < state.offers.size(); offer++) {
				if (names(round, offer)) return true;
			}
		}
		for (size_t pick = 0; pick < state.accepted.size(); pick++) {
			if (!IsFinished(round, pick) && names(round, state.accepted[pick].offer)) return true;
		}
	}
	return false;
}

std::vector<ApContractPlace> ApContractPlaces(size_t round, size_t offer)
{
	std::vector<ApContractPlace> places;
	const ApOffer &o = _ap_state.rounds[round].offers[offer];
	bool town = ContractByNumber(round, o.contract).kind == "boom_town";
	for (int32_t target : o.targets) {
		if (town && Town::IsValidID(target)) places.push_back({GetString(STR_TOWN_NAME, TownID(target)), Town::Get(target)->xy});
		if (!town && Industry::IsValidID(target)) places.push_back({GetString(STR_INDUSTRY_NAME, IndustryID(target)), Industry::Get(target)->location.tile});
	}
	return places;
}

/* -------------------------------------------------------------------------------- */
/* Counting                                                                          */
/* -------------------------------------------------------------------------------- */

/**
 * Call a function for every accepted contract of some kind that still has tiers to complete.
 * @param kind The kind of contract.
 * @param func Receives the contract, the offer it was accepted from and its progress.
 */
template <typename F>
static void ForEachRunning(std::string_view kind, F func)
{
	for (size_t round = 0; round < _ap_state.rounds.size(); round++) {
		ApRoundState &state = _ap_state.rounds[round];
		for (size_t pick = 0; pick < state.accepted.size(); pick++) {
			ApAcceptedContract &accepted = state.accepted[pick];
			const ApOffer &offer = state.offers[accepted.offer];
			const ApContract &contract = ContractByNumber(round, offer.contract);
			if (contract.kind == kind && !IsFinished(round, pick)) func(contract, offer, accepted);
		}
	}
}

static bool HasTarget(const ApOffer &offer, int32_t id)
{
	return std::ranges::find(offer.targets, id) != offer.targets.end();
}

static bool IsOwn(const Vehicle *v)
{
	return ApIsActive() && v->owner == _local_company;
}

void ApContractsOnDelivery(CargoType cargo, uint amount, Source source, VehicleType vehicle_type)
{
	ForEachRunning("courier", [&](const ApContract &contract, const ApOffer &, ApAcceptedContract &accepted) {
		if (CargoFromLabel(contract.cargo) == cargo) accepted.progress += amount;
	});
	ForEachRunning("specialized", [&](const ApContract &contract, const ApOffer &, ApAcceptedContract &accepted) {
		if (CargoFromLabel(contract.cargo) == cargo && ContractVehicleType(contract) == vehicle_type) accepted.progress += amount;
	});
	if (source.type != SourceType::Industry || source.id == Source::Invalid) return;
	ForEachRunning("service_from", [&](const ApContract &contract, const ApOffer &offer, ApAcceptedContract &accepted) {
		if (CargoFromLabel(contract.cargo) == cargo && HasTarget(offer, source.id)) accepted.progress += amount;
	});
}

void ApContractsOnIndustryDelivery(CargoType cargo, uint amount, IndustryID industry)
{
	ForEachRunning("service_to", [&](const ApContract &contract, const ApOffer &offer, ApAcceptedContract &accepted) {
		if (CargoFromLabel(contract.cargo) == cargo && HasTarget(offer, industry.base())) accepted.progress += amount;
	});
}

void ApOnVehicleIncome(const Vehicle *front, uint amount, uint distance, Money income, const ApCargoJourney &journey)
{
	if (!IsOwn(front)) return;
	ForEachRunning("longhaul", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		/* Distance is squared so that it outweighs volume, and scaled so that a unit hauled 100 tiles counts as 100. */
		accepted.progress += static_cast<int64_t>(amount) * distance * distance / 100;
	});
	auto count_delivery = [amount](std::string_view kind) {
		ForEachRunning(kind, [amount](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) { accepted.progress += amount; });
	};
	if (front->type == VEH_TRAIN && journey.passed_signal == 0) count_delivery("smooth_brained");
	if (journey.UsedEveryVehicleType(front->type)) count_delivery("rainbow");
	if (journey.transfers >= HOT_POTATO_TRANSFERS) count_delivery("hot_potato");
	if (distance >= CoastToCoastDistance()) count_delivery("coast_to_coast");

	if (front->orders == nullptr) return;
	/* Vehicles that share their orders share the list, so it stands for the route. */
	int64_t route = front->orders->index.base();
	ForEachRunning("silk_road", [&](const ApContract &contract, const ApOffer &, ApAcceptedContract &accepted) {
		if (ContractVehicleType(contract) != front->type) return;
		int64_t &earned = accepted.counts[route];
		earned += income;
		accepted.progress = std::max(accepted.progress, earned);
	});
}

void ApOnTrainPassedSignal(Vehicle *front)
{
	if (!IsOwn(front)) return;
	for (Vehicle *v = front; v != nullptr; v = v->Next()) v->cargo.ApMarkPassedSignal();
}

void ApOnCargoTransferred(const Vehicle *front, uint amount)
{
	if (!IsOwn(front)) return;
	ForEachRunning("bucket_brigade", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		accepted.progress += amount;
	});
}

void ApOnStationStop(const Vehicle *front)
{
	if (!IsOwn(front)) return;
	const Station *st = Station::GetIfValid(front->last_station_visited);
	/* Stations without an owner, such as oil rigs, count like the company's own. */
	if (st == nullptr || (st->owner != _local_company && st->owner != OWNER_NONE)) return;
	ForEachRunning("transit_hub", [&](const ApContract &contract, const ApOffer &, ApAcceptedContract &accepted) {
		if (ContractVehicleType(contract) != front->type) return;
		accepted.progress = std::max(accepted.progress, ++accepted.counts[st->index.base()]);
	});

	if (front->type != VEH_AIRCRAFT && front->type != VEH_SHIP) return;
	ForEachRunning(front->type == VEH_AIRCRAFT ? "puddle_hopper" : "across_lake", [&](const ApContract &, const ApOffer &offer, ApAcceptedContract &accepted) {
		/* The station each vehicle stopped at last is kept, as a trip is from one stop to the next. */
		auto [last, first_stop] = accepted.counts.try_emplace(front->index.base(), st->index.base());
		const Station *from = first_stop ? nullptr : Station::GetIfValid(StationID(last->second));
		last->second = st->index.base();
		if (from != nullptr && from != st && DistanceManhattan(from->xy, st->xy) <= offer.base) accepted.progress++;
	});
}

void ApOnTownAction(TownID town, TownAction action, Money cost)
{
	if (!ApIsActive() || _current_company != _local_company) return;
	switch (action) {
		case TownAction::AdvertiseSmall:
		case TownAction::AdvertiseMedium:
		case TownAction::AdvertiseLarge:
			ForEachRunning("michelin_star", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
				accepted.progress += cost;
			});
			break;

		case TownAction::RoadRebuild:
			/* The months themselves are counted as they pass. */
			ForEachRunning("footgun", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
				accepted.counts[town.base()] = 1;
			});
			break;

		default: break;
	}
}

void ApOnTerraformed(uint corners)
{
	if (!ApIsActive() || _current_company != _local_company) return;
	ForEachRunning("earthshattering", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		accepted.progress += corners;
	});
}

/* -------------------------------------------------------------------------------- */
/* Vehicle movement                                                                  */
/* -------------------------------------------------------------------------------- */

/** Ticks between two looks at where vehicles are. */
static constexpr uint MOVEMENT_INTERVAL = 4;
/** Longest believable movement in that time; trains jump further than this when they turn around. */
static constexpr int MAX_MOVEMENT = 48;
/** How far apart two vehicles may be along their way to count as passing each other. */
static constexpr int PASS_DISTANCE = 24;
/** Days before the same two vehicles can be counted as passing each other again. */
static constexpr int PASS_COOLDOWN_DAYS = 10;

/** Where each vehicle was at the last look; not saved, as a gap of one look does not matter. */
static std::unordered_map<uint32_t, std::pair<int, int>> _ap_last_positions;
/** When each pair of vehicles last passed each other. */
static std::unordered_map<uint64_t, int32_t> _ap_recent_passes;

/** Whether a vehicle is on a bridge or in a tunnel. */
static bool IsInWormhole(const Vehicle *v)
{
	switch (v->type) {
		case VEH_TRAIN: return Train::From(v)->track == TRACK_BIT_WORMHOLE;
		case VEH_ROAD: return RoadVehicle::From(v)->state == RVSB_WORMHOLE;
		case VEH_SHIP: return Ship::From(v)->state == TRACK_BIT_WORMHOLE;
		default: return false;
	}
}

static bool IsOnCanal(const Vehicle *ship)
{
	/* Ships can only cross bridges that are aqueducts, which are canals themselves. */
	return IsInWormhole(ship) || (HasTileWaterClass(ship->tile) && GetWaterClass(ship->tile) == WaterClass::Canal);
}

static bool IsFastPassengerTrain(const Vehicle *front)
{
	if (front->cur_speed < SHINKANSEN_SPEED) return false;
	CargoType passengers = GetCargoTypeByLabel(CT_PASSENGERS);
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap > 0 && v->cargo_type == passengers) return true;
	}
	return false;
}

/** Whether two moving vehicles are right now passing each other in opposite directions. */
static bool ArePassing(const Vehicle *a, const Vehicle *b)
{
	int dx = std::abs(a->x_pos - b->x_pos);
	int dy = std::abs(a->y_pos - b->y_pos);
	DirDiff turn = DirDifference(a->direction, b->direction);

	/* One vehicle crossing over the other on a bridge counts, whatever kinds they are. */
	bool a_bridge = IsInWormhole(a) && !a->vehstatus.Test(VehState::Hidden);
	bool b_bridge = IsInWormhole(b) && !b->vehstatus.Test(VehState::Hidden);
	if (a_bridge != b_bridge && (turn == DIRDIFF_90RIGHT || turn == DIRDIFF_90LEFT)) {
		const Vehicle *above = a_bridge ? a : b;
		const Vehicle *below = a_bridge ? b : a;
		return !below->vehstatus.Test(VehState::Hidden) && above->z_pos > below->z_pos && dx <= PASS_DISTANCE / 2 && dy <= PASS_DISTANCE / 2;
	}

	if (a->type != b->type || turn != DIRDIFF_REVERSE) return false;
	/* Ships and aircraft only have to be near each other. */
	if (a->type == VEH_SHIP || a->type == VEH_AIRCRAFT) return dx <= 3 * (int)TILE_SIZE && dy <= 3 * (int)TILE_SIZE;

	if (std::abs(a->z_pos - b->z_pos) > (int)TILE_HEIGHT || a->vehstatus.Test(VehState::Hidden) != b->vehstatus.Test(VehState::Hidden)) return false;
	/* Directions along one axis are odd; diagonal directions change both coordinates and are measured as such. */
	if (IsDiagonalDirection(a->direction)) {
		bool along_x = DirToDiagDir(a->direction) == DIAGDIR_NE || DirToDiagDir(a->direction) == DIAGDIR_SW;
		int along = along_x ? dx : dy;
		int across = along_x ? dy : dx;
		/* Road vehicles have to be on the same road, and trains on tracks right beside each other. */
		return along <= PASS_DISTANCE && across > 0 && across <= (a->type == VEH_ROAD ? (int)TILE_SIZE / 2 : (int)TILE_SIZE);
	}
	return dx <= (int)TILE_SIZE && dy <= (int)TILE_SIZE && (dx != 0 || dy != 0);
}

/** Count vehicles of the company that are passing each other at this moment. */
static void CountPasses(const std::vector<const Vehicle *> &moving)
{
	int32_t today = TimerGameEconomy::date.base();
	std::unordered_map<uint64_t, std::vector<const Vehicle *>> cells;
	auto cell_key = [](int x, int y) { return static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y); };
	static constexpr int CELL_SIZE = 4 * TILE_SIZE;
	for (const Vehicle *v : moving) {
		int cx = v->x_pos / CELL_SIZE;
		int cy = v->y_pos / CELL_SIZE;
		for (int x = cx - 1; x <= cx + 1; x++) {
			for (int y = cy - 1; y <= cy + 1; y++) {
				auto cell = cells.find(cell_key(x, y));
				if (cell == cells.end()) continue;
				for (const Vehicle *other : cell->second) {
					if (!ArePassing(v, other)) continue;
					auto [low, high] = std::minmax({v->index.base(), other->index.base()});
					uint64_t pair = static_cast<uint64_t>(low) << 32 | high;
					auto [it, inserted] = _ap_recent_passes.try_emplace(pair, today);
					bool counted = inserted || today - it->second >= PASS_COOLDOWN_DAYS;
					it->second = today;
					if (!counted) continue;
					ForEachRunning("high_five", [](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) { accepted.progress++; });
				}
			}
		}
		cells[cell_key(cx, cy)].push_back(v);
	}
}

/** Look at where the company's vehicles are, for contracts about how they travel. */
static void SampleMovement()
{
	if (!ApIsActive()) return;
	bool distances = false;
	bool passes = false;
	for (const char *kind : {"odyssey", "over_river", "through_wood", "shinkansen"}) {
		ForEachRunning(kind, [&](const ApContract &, const ApOffer &, ApAcceptedContract &) { distances = true; });
	}
	ForEachRunning("high_five", [&](const ApContract &, const ApOffer &, ApAcceptedContract &) { passes = true; });
	if (!distances && !passes) {
		_ap_last_positions.clear();
		_ap_recent_passes.clear();
		return;
	}

	int64_t canal = 0, rail_crossing = 0, road_crossing = 0, fast = 0;
	std::vector<const Vehicle *> moving;
	std::unordered_map<uint32_t, std::pair<int, int>> positions;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != _local_company || !v->IsPrimaryVehicle() || v->vehstatus.Any({VehState::Crashed, VehState::Stopped}) || v->IsInDepot()) continue;
		if (v->cur_speed > 0) moving.push_back(v);
		positions[v->index.base()] = {v->x_pos, v->y_pos};
		auto last = _ap_last_positions.find(v->index.base());
		if (last == _ap_last_positions.end()) continue;
		int moved = std::abs(v->x_pos - last->second.first) + std::abs(v->y_pos - last->second.second);
		if (moved == 0 || moved > MAX_MOVEMENT) continue;
		if (v->type == VEH_SHIP && IsOnCanal(v)) canal += moved;
		if (v->type == VEH_ROAD && IsInWormhole(v)) road_crossing += moved;
		if (v->type == VEH_TRAIN) {
			if (IsInWormhole(v)) rail_crossing += moved;
			if (IsFastPassengerTrain(v)) fast += moved;
		}
	}
	_ap_last_positions = std::move(positions);

	/* Progress is counted in tiles, so the rest that does not fill a tile is kept for later. */
	auto add = [](std::string_view kind, int64_t moved) {
		if (moved == 0) return;
		ForEachRunning(kind, [moved](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
			int64_t &rest = accepted.counts[0];
			rest += moved;
			accepted.progress += rest / TILE_SIZE;
			rest %= TILE_SIZE;
		});
	};
	add("odyssey", canal);
	add("over_river", rail_crossing);
	add("through_wood", road_crossing);
	add("shinkansen", fast);
	if (passes) CountPasses(moving);
}

static const IntervalTimer<TimerGameTick> _ap_contracts_movement({TimerGameTick::Priority::NONE, MOVEMENT_INTERVAL}, [](auto) {
	SampleMovement();
});

/* -------------------------------------------------------------------------------- */
/* Money                                                                             */
/* -------------------------------------------------------------------------------- */

/** What the company earned and what running it cost, in one year. */
struct ApYearResult {
	int64_t revenue = 0;
	int64_t profit = 0;
};

static ApYearResult YearResult(const Expenses &expenses)
{
	/* Revenue is stored as negative expenses. */
	ApYearResult result;
	for (ExpensesType type : {EXPENSES_TRAIN_REVENUE, EXPENSES_ROADVEH_REVENUE, EXPENSES_AIRCRAFT_REVENUE, EXPENSES_SHIP_REVENUE}) {
		result.revenue -= static_cast<int64_t>(expenses[type]);
	}
	result.profit = result.revenue;
	for (ExpensesType type : {EXPENSES_TRAIN_RUN, EXPENSES_ROADVEH_RUN, EXPENSES_AIRCRAFT_RUN, EXPENSES_SHIP_RUN, EXPENSES_PROPERTY}) {
		result.profit -= static_cast<int64_t>(expenses[type]);
	}
	return result;
}

/** Keys under which a money contract remembers what the company had made before it was accepted. */
enum ApMoneyBaseline : int64_t { BASE_REVENUE, BASE_PROFIT };

static bool IsMoneyContract(const ApContract &contract)
{
	return contract.kind == "in_the_black" || contract.kind == "good_returns" || contract.kind == "big_spender";
}

/** Remember what the company had already made this year, which does not count for newly accepted contracts. */
static void StartMoneyContracts(ApRoundState &state, size_t round)
{
	const Company *c = Company::GetIfValid(_local_company);
	if (c == nullptr) return;
	ApYearResult now = YearResult(c->yearly_expenses[0]);
	for (ApAcceptedContract &accepted : state.accepted) {
		if (!IsMoneyContract(ApGetOfferedContract(round, accepted.offer))) continue;
		accepted.counts[BASE_REVENUE] = now.revenue;
		accepted.counts[BASE_PROFIT] = now.profit;
	}
}

static int64_t Margin(const ApYearResult &result)
{
	return result.revenue <= 0 ? 0 : result.profit * 100 / result.revenue;
}

/** Subtract what had already been made when the contract was accepted. */
static ApYearResult SinceAccepted(ApYearResult result, const ApAcceptedContract &accepted)
{
	auto revenue = accepted.counts.find(BASE_REVENUE);
	auto profit = accepted.counts.find(BASE_PROFIT);
	if (revenue != accepted.counts.end()) result.revenue -= revenue->second;
	if (profit != accepted.counts.end()) result.profit -= profit->second;
	return result;
}

/** Update the contracts about the company's yearly results. */
static void UpdateMoneyContracts()
{
	const Company *c = Company::GetIfValid(_local_company);
	if (c == nullptr) return;
	/* On the first day of a year the books of the old year have not been closed yet. */
	TimerGameEconomy::YearMonthDay today = TimerGameEconomy::ConvertDateToYMD(TimerGameEconomy::date);
	if (today.month == 0 && today.day == 1) return;

	for (const char *kind : {"in_the_black", "good_returns", "big_spender"}) {
		ForEachRunning(kind, [&](const ApContract &contract, const ApOffer &, ApAcceptedContract &accepted) {
			auto count = [&](const ApYearResult &result) {
				if (contract.kind == "in_the_black") accepted.progress = std::max(accepted.progress, result.profit);
				if (contract.kind == "big_spender") accepted.progress = std::max(accepted.progress, result.revenue);
			};
			if (accepted.year != TimerGameEconomy::year.base()) {
				ApYearResult finished = SinceAccepted(YearResult(c->yearly_expenses[1]), accepted);
				count(finished);
				if (contract.kind == "good_returns" && finished.revenue >= GOOD_RETURNS_MIN_REVENUE) {
					accepted.progress = std::max(accepted.progress, Margin(finished));
				}
				accepted.counts.clear();
				accepted.year = TimerGameEconomy::year.base();
			}
			count(SinceAccepted(YearResult(c->yearly_expenses[0]), accepted));
		});
	}
}

/* -------------------------------------------------------------------------------- */
/* The state of the company                                                          */
/* -------------------------------------------------------------------------------- */

/** Whether cargo has been picked up or dropped off at a station in the last year and a half or so. */
static bool IsStationInService(const Station *st)
{
	/* Only cargo that is picked up has a rating, and the time since the last drop-off stops counting after as long as a rating lasts. */
	return st->time_since_unload != UINT8_MAX || std::any_of(std::begin(st->goods), std::end(st->goods), [](const GoodsEntry &ge) { return ge.HasRating(); });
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

static int CountRunningVehicles(VehicleType type)
{
	int count = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->type == type && v->owner == _local_company && v->IsPrimaryVehicle() && !v->vehstatus.Any({VehState::Crashed, VehState::Stopped})) count++;
	}
	return count;
}

/** Whether a station without an owner, such as an oil rig, is in the orders of one of the company's vehicles. */
static bool IsServedNeutralStation(const Station *st)
{
	if (st->owner != OWNER_NONE) return false;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != _local_company || !v->IsPrimaryVehicle()) continue;
		for (const Order &o : v->Orders()) {
			if (o.IsType(OT_GOTO_STATION) && o.GetDestination().ToStationID() == st->index) return true;
		}
	}
	return false;
}

static int CountStations(const std::string &kind)
{
	static const std::map<std::string, StationFacility> facilities = {
		{"train", StationFacility::Train}, {"bus", StationFacility::BusStop}, {"truck", StationFacility::TruckStop},
		{"dock", StationFacility::Dock}, {"airport", StationFacility::Airport},
	};
	auto facility = facilities.find(kind);
	if (facility == facilities.end()) return 0;
	int count = 0;
	for (const Station *st : Station::Iterate()) {
		if (!st->facilities.Test(facility->second) || !IsStationInService(st)) continue;
		if (st->owner == _local_company || IsServedNeutralStation(st)) count++;
	}
	return count;
}

static int CountTownsServed()
{
	std::set<TownID> towns;
	for (const Station *st : Station::Iterate()) {
		if (st->owner == _local_company && st->town != nullptr && IsStationInService(st)) towns.insert(st->town->index);
	}
	return static_cast<int>(towns.size());
}

static int CountStatues()
{
	int count = 0;
	for (const Town *t : Town::Iterate()) count += t->statues.Test(_local_company);
	return count;
}

/** The most vehicles that are on their way between the same two stations, in the same direction. */
static int LargestCaravan()
{
	std::map<std::pair<StationID, StationID>, int> groups;
	int best = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != _local_company || !v->IsPrimaryVehicle() || v->vehstatus.Any({VehState::Crashed, VehState::Stopped})) continue;
		if (!v->current_order.IsType(OT_GOTO_STATION) || !Station::IsValidID(v->last_station_visited)) continue;
		StationID destination = v->current_order.GetDestination().ToStationID();
		if (destination == v->last_station_visited) continue;
		best = std::max(best, ++groups[{v->last_station_visited, destination}]);
	}
	return best;
}

/** Whether a contract is measured by how things are right now, rather than by counting what happens. */
static bool IsMeasuredLive(const ApContract &contract)
{
	static const std::set<std::string> kinds = {"opinionated", "empire", "household_name", "caravan", "boom_town", "narcissism"};
	return kinds.contains(contract.kind);
}

static int64_t MeasureLive(const ApContract &contract, const ApOffer &offer)
{
	if (contract.kind == "opinionated") return CountRunningVehicles(ContractVehicleType(contract));
	if (contract.kind == "empire") return CountStations(contract.station);
	if (contract.kind == "household_name") return CountTownsServed();
	if (contract.kind == "caravan") return LargestCaravan();
	if (contract.kind == "narcissism") return CountStatues();
	if (contract.kind == "boom_town" && !offer.targets.empty() && Town::IsValidID(offer.targets[0])) return Town::Get(offer.targets[0])->cache.population;
	return 0;
}

int64_t ApContractProgress(size_t round, size_t pick)
{
	const ApRoundState &state = _ap_state.rounds[round];
	const ApAcceptedContract &accepted = state.accepted[pick];
	const ApOffer &offer = state.offers[accepted.offer];
	const ApContract &contract = ContractByNumber(round, offer.contract);
	return IsMeasuredLive(contract) ? MeasureLive(contract, offer) : accepted.progress;
}

std::array<int64_t, 3> ApContractTargets(size_t round, size_t offer)
{
	const ApOffer &o = _ap_state.rounds[round].offers[offer];
	const ApContract &contract = ContractByNumber(round, o.contract);
	std::array<int64_t, 3> targets = contract.amounts;
	if (contract.kind == "boom_town") {
		/* The amounts are percentages of the population the town had when the contract was drawn up. */
		for (int64_t &target : targets) target = o.base * target / 100;
	}
	return targets;
}

bool ApIsTierDone(size_t round, size_t pick, size_t tier)
{
	return _ap_state.checked.contains(Data().rounds[round].locations[pick][tier]);
}

std::vector<std::string> ApContractMissingItems(const ApContract &contract)
{
	/* Of all the ways to make the contract possible, name what is missing from the one that is closest. */
	const std::vector<ApUnlock> *closest = nullptr;
	int fewest = INT_MAX;
	for (const auto &way : contract.requires_any) {
		int missing = 0;
		for (const ApUnlock &unlock : way) missing += std::max(0, unlock.copies - ApItemCount(unlock.item));
		if (missing == 0) return {};
		if (missing < fewest) {
			fewest = missing;
			closest = &way;
		}
	}
	std::vector<std::string> names;
	if (closest == nullptr) return names;
	for (const ApUnlock &unlock : *closest) {
		int missing = unlock.copies - ApItemCount(unlock.item);
		if (missing <= 0) continue;
		auto name = Data().unlock_names.find(unlock.item);
		std::string text = name == Data().unlock_names.end() ? fmt::format("item {}", unlock.item) : name->second;
		names.push_back(missing == 1 ? text : fmt::format("{} x{}", text, missing));
	}
	return names;
}

/* -------------------------------------------------------------------------------- */
/* Evaluation                                                                        */
/* -------------------------------------------------------------------------------- */

/** Report every tier whose target has been reached. */
static void EvaluateContracts()
{
	for (size_t round = 0; round < _ap_state.rounds.size(); round++) {
		const ApRoundState &state = _ap_state.rounds[round];
		for (size_t pick = 0; pick < state.accepted.size(); pick++) {
			if (IsFinished(round, pick)) continue;
			int64_t progress = ApContractProgress(round, pick);
			std::array<int64_t, 3> targets = ApContractTargets(round, state.accepted[pick].offer);
			for (size_t tier = 0; tier < targets.size(); tier++) {
				if (progress < targets[tier] || targets[tier] <= 0 || ApIsTierDone(round, pick, tier)) continue;
				ApLog(fmt::format("Contract tier {} complete: {}", tier + 1, ApContractName(ApGetOfferedContract(round, state.accepted[pick].offer))));
				ApSendCheck(Data().rounds[round].locations[pick][tier]);
			}
		}
	}
	OpenRounds();
}

void ApContractsOnStartGame()
{
	_ap_last_positions.clear();
	_ap_recent_passes.clear();
	EvaluateContracts();
}

static const IntervalTimer<TimerGameEconomy> _ap_contracts_daily({TimerGameEconomy::DAY, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;

	/* Places can disappear, so contracts that lost all of theirs get new ones. */
	for (size_t round = 0; round < _ap_state.rounds.size(); round++) {
		ApRoundState &state = _ap_state.rounds[round];
		for (size_t i = 0; i < state.offers.size(); i++) BindOffer(round, i, state.offers[i]);
	}

	bool efficient = false;
	ForEachRunning("efficient_service", [&](const ApContract &, const ApOffer &, ApAcceptedContract &) { efficient = true; });
	if (efficient && HasStationRatingAtLeast(EFFICIENT_SERVICE_RATING)) {
		ForEachRunning("efficient_service", [](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) { accepted.progress++; });
	}

	auto rating_of = [](const Town *t) -> int { return t->have_ratings.Test(_local_company) ? t->ratings[_local_company] : RATING_INITIAL; };
	ForEachRunning("beloved", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		for (const Town *t : Town::Iterate()) {
			if (rating_of(t) <= RATING_VERYGOOD) continue;
			accepted.progress++;
			break;
		}
	});
	ForEachRunning("vilified", [&](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		for (const Town *t : Town::Iterate()) {
			if (rating_of(t) <= RATING_VERYPOOR) accepted.counts[t->index.base()]++;
		}
		accepted.progress = std::count_if(accepted.counts.begin(), accepted.counts.end(), [](const auto &entry) { return entry.second >= VILIFIED_DAYS; });
	});

	UpdateMoneyContracts();
	EvaluateContracts();
});

static const IntervalTimer<TimerGameEconomy> _ap_contracts_monthly({TimerGameEconomy::MONTH, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;
	/* A route's income is only added up within one month. */
	ForEachRunning("silk_road", [](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) { accepted.counts.clear(); });

	ForEachRunning("footgun", [](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) {
		std::erase_if(accepted.counts, [](const auto &entry) { return !Town::IsValidID(entry.first) || Town::Get(entry.first)->road_build_months == 0; });
		for (const auto &[town, _] : accepted.counts) {
			for (const Station *st : Station::Iterate()) {
				if (st->owner != _local_company || st->town == nullptr || st->town->index.base() != town) continue;
				if (!st->facilities.Any({StationFacility::BusStop, StationFacility::TruckStop})) continue;
				accepted.progress++;
				break;
			}
		}
	});
});

static const IntervalTimer<TimerGameEconomy> _ap_contracts_yearly({TimerGameEconomy::YEAR, TimerGameEconomy::Priority::NONE}, [](auto) {
	if (!ApIsActive()) return;
	/* Stops at a station are only added up within one year. */
	ForEachRunning("transit_hub", [](const ApContract &, const ApOffer &, ApAcceptedContract &accepted) { accepted.counts.clear(); });
});

/* -------------------------------------------------------------------------------- */
/* Text                                                                              */
/* -------------------------------------------------------------------------------- */

/** Pick the string for a contract's vehicle type. */
static StringID ByVehicleType(const ApContract &contract, StringID train, StringID road, StringID ship, StringID aircraft)
{
	switch (ContractVehicleType(contract)) {
		case VEH_TRAIN: return train;
		case VEH_ROAD: return road;
		case VEH_SHIP: return ship;
		default: return aircraft;
	}
}

static std::string CargoName(const ApContract &contract)
{
	CargoType cargo = CargoFromLabel(contract.cargo);
	return IsValidCargoType(cargo) ? GetString(CargoSpec::Get(cargo)->name) : contract.cargo;
}

std::string ApContractName(const ApContract &contract)
{
	static const std::map<std::string, StringID> names = {
		{"longhaul", STR_AP_CONTRACT_LONGHAUL}, {"caravan", STR_AP_CONTRACT_CARAVAN}, {"odyssey", STR_AP_CONTRACT_ODYSSEY},
		{"over_river", STR_AP_CONTRACT_OVER_RIVER}, {"through_wood", STR_AP_CONTRACT_THROUGH_WOOD},
		{"in_the_black", STR_AP_CONTRACT_IN_THE_BLACK}, {"good_returns", STR_AP_CONTRACT_GOOD_RETURNS},
		{"big_spender", STR_AP_CONTRACT_BIG_SPENDER}, {"household_name", STR_AP_CONTRACT_HOUSEHOLD_NAME},
		{"boom_town", STR_AP_CONTRACT_BOOM_TOWN}, {"efficient_service", STR_AP_CONTRACT_EFFICIENT_SERVICE},
		{"beloved", STR_AP_CONTRACT_BELOVED}, {"vilified", STR_AP_CONTRACT_VILIFIED},
		{"michelin_star", STR_AP_CONTRACT_MICHELIN_STAR}, {"earthshattering", STR_AP_CONTRACT_EARTHSHATTERING},
		{"shinkansen", STR_AP_CONTRACT_SHINKANSEN}, {"high_five", STR_AP_CONTRACT_HIGH_FIVE},
		{"footgun", STR_AP_CONTRACT_FOOTGUN}, {"bucket_brigade", STR_AP_CONTRACT_BUCKET_BRIGADE},
		{"smooth_brained", STR_AP_CONTRACT_SMOOTH_BRAINED}, {"puddle_hopper", STR_AP_CONTRACT_PUDDLE_HOPPER},
		{"across_lake", STR_AP_CONTRACT_ACROSS_LAKE}, {"rainbow", STR_AP_CONTRACT_RAINBOW},
		{"narcissism", STR_AP_CONTRACT_NARCISSISM}, {"hot_potato", STR_AP_CONTRACT_HOT_POTATO},
		{"coast_to_coast", STR_AP_CONTRACT_COAST_TO_COAST},
	};
	const std::string &k = contract.kind;
	if (k == "courier") return GetString(STR_AP_CONTRACT_COURIER, CargoName(contract));
	if (k == "service_from") return GetString(STR_AP_CONTRACT_SERVICE_FROM, CargoName(contract));
	if (k == "service_to") return GetString(STR_AP_CONTRACT_SERVICE_TO, CargoName(contract));
	if (k == "specialized") {
		return GetString(ByVehicleType(contract, STR_AP_CONTRACT_SPECIALIZED_NAME_TRAIN, STR_AP_CONTRACT_SPECIALIZED_NAME_ROAD, STR_AP_CONTRACT_SPECIALIZED_NAME_SHIP, STR_AP_CONTRACT_SPECIALIZED_NAME_AIRCRAFT), CargoName(contract));
	}
	if (k == "opinionated") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_OPINIONATED_NAME_TRAIN, STR_AP_CONTRACT_OPINIONATED_NAME_ROAD, STR_AP_CONTRACT_OPINIONATED_NAME_SHIP, STR_AP_CONTRACT_OPINIONATED_NAME_AIRCRAFT));
	if (k == "transit_hub") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_TRANSIT_HUB_NAME_TRAIN, STR_AP_CONTRACT_TRANSIT_HUB_NAME_ROAD, STR_AP_CONTRACT_TRANSIT_HUB_NAME_SHIP, STR_AP_CONTRACT_TRANSIT_HUB_NAME_AIRCRAFT));
	if (k == "silk_road") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_SILK_ROAD_NAME_TRAIN, STR_AP_CONTRACT_SILK_ROAD_NAME_ROAD, STR_AP_CONTRACT_SILK_ROAD_NAME_SHIP, STR_AP_CONTRACT_SILK_ROAD_NAME_AIRCRAFT));
	if (k == "empire") {
		if (contract.station == "train") return GetString(STR_AP_CONTRACT_EMPIRE_NAME_TRAIN);
		if (contract.station == "bus") return GetString(STR_AP_CONTRACT_EMPIRE_NAME_BUS);
		if (contract.station == "truck") return GetString(STR_AP_CONTRACT_EMPIRE_NAME_TRUCK);
		if (contract.station == "dock") return GetString(STR_AP_CONTRACT_EMPIRE_NAME_DOCK);
		return GetString(STR_AP_CONTRACT_EMPIRE_NAME_AIRPORT);
	}
	auto name = names.find(contract.kind);
	return name == names.end() ? contract.kind : GetString(name->second);
}

std::string ApContractDescription(size_t round, size_t offer)
{
	const ApContract &contract = ApGetOfferedContract(round, offer);
	int64_t base = _ap_state.rounds[round].offers[offer].base;
	const std::string &k = contract.kind;
	if (k == "courier") return GetString(STR_AP_CONTRACT_COURIER_TEXT, CargoName(contract));
	if (k == "service_from") return GetString(STR_AP_CONTRACT_SERVICE_FROM_TEXT, CargoName(contract));
	if (k == "service_to") return GetString(STR_AP_CONTRACT_SERVICE_TO_TEXT, CargoName(contract));
	if (k == "specialized") {
		return GetString(ByVehicleType(contract, STR_AP_CONTRACT_SPECIALIZED_TRAIN, STR_AP_CONTRACT_SPECIALIZED_ROAD, STR_AP_CONTRACT_SPECIALIZED_SHIP, STR_AP_CONTRACT_SPECIALIZED_AIRCRAFT), CargoName(contract));
	}
	if (k == "opinionated") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_OPINIONATED_TRAIN, STR_AP_CONTRACT_OPINIONATED_ROAD, STR_AP_CONTRACT_OPINIONATED_SHIP, STR_AP_CONTRACT_OPINIONATED_AIRCRAFT));
	if (k == "transit_hub") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_TRANSIT_HUB_TRAIN, STR_AP_CONTRACT_TRANSIT_HUB_ROAD, STR_AP_CONTRACT_TRANSIT_HUB_SHIP, STR_AP_CONTRACT_TRANSIT_HUB_AIRCRAFT));
	if (k == "silk_road") return GetString(ByVehicleType(contract, STR_AP_CONTRACT_SILK_ROAD_TRAIN, STR_AP_CONTRACT_SILK_ROAD_ROAD, STR_AP_CONTRACT_SILK_ROAD_SHIP, STR_AP_CONTRACT_SILK_ROAD_AIRCRAFT));
	if (k == "empire") {
		if (contract.station == "train") return GetString(STR_AP_CONTRACT_EMPIRE_TRAIN);
		if (contract.station == "bus") return GetString(STR_AP_CONTRACT_EMPIRE_BUS);
		if (contract.station == "truck") return GetString(STR_AP_CONTRACT_EMPIRE_TRUCK);
		if (contract.station == "dock") return GetString(STR_AP_CONTRACT_EMPIRE_DOCK);
		return GetString(STR_AP_CONTRACT_EMPIRE_AIRPORT);
	}
	if (k == "good_returns") return GetString(STR_AP_CONTRACT_GOOD_RETURNS_TEXT, Money(GOOD_RETURNS_MIN_REVENUE));
	if (k == "shinkansen") return GetString(STR_AP_CONTRACT_SHINKANSEN_TEXT, PackVelocity(SHINKANSEN_SPEED, VEH_TRAIN));
	if (k == "puddle_hopper") return GetString(STR_AP_CONTRACT_PUDDLE_HOPPER_TEXT, base);
	if (k == "across_lake") return GetString(STR_AP_CONTRACT_ACROSS_LAKE_TEXT, base);
	if (k == "hot_potato") return GetString(STR_AP_CONTRACT_HOT_POTATO_TEXT, HOT_POTATO_TRANSFERS);
	if (k == "coast_to_coast") return GetString(STR_AP_CONTRACT_COAST_TO_COAST_TEXT, CoastToCoastDistance());
	if (k == "efficient_service") return GetString(STR_AP_CONTRACT_EFFICIENT_SERVICE_TEXT, EFFICIENT_SERVICE_RATING);

	static const std::map<std::string, StringID> texts = {
		{"longhaul", STR_AP_CONTRACT_LONGHAUL_TEXT}, {"caravan", STR_AP_CONTRACT_CARAVAN_TEXT},
		{"odyssey", STR_AP_CONTRACT_ODYSSEY_TEXT}, {"over_river", STR_AP_CONTRACT_OVER_RIVER_TEXT},
		{"through_wood", STR_AP_CONTRACT_THROUGH_WOOD_TEXT}, {"in_the_black", STR_AP_CONTRACT_IN_THE_BLACK_TEXT},
		{"big_spender", STR_AP_CONTRACT_BIG_SPENDER_TEXT}, {"household_name", STR_AP_CONTRACT_HOUSEHOLD_NAME_TEXT},
		{"boom_town", STR_AP_CONTRACT_BOOM_TOWN_TEXT}, {"beloved", STR_AP_CONTRACT_BELOVED_TEXT},
		{"vilified", STR_AP_CONTRACT_VILIFIED_TEXT}, {"michelin_star", STR_AP_CONTRACT_MICHELIN_STAR_TEXT},
		{"earthshattering", STR_AP_CONTRACT_EARTHSHATTERING_TEXT}, {"high_five", STR_AP_CONTRACT_HIGH_FIVE_TEXT},
		{"footgun", STR_AP_CONTRACT_FOOTGUN_TEXT}, {"bucket_brigade", STR_AP_CONTRACT_BUCKET_BRIGADE_TEXT},
		{"smooth_brained", STR_AP_CONTRACT_SMOOTH_BRAINED_TEXT}, {"rainbow", STR_AP_CONTRACT_RAINBOW_TEXT},
		{"narcissism", STR_AP_CONTRACT_NARCISSISM_TEXT},
	};
	auto text = texts.find(k);
	return text == texts.end() ? std::string{} : GetString(text->second);
}

std::string ApContractAmountText(const ApContract &contract, int64_t amount)
{
	static const std::map<std::string, StringID> units = {
		{"silk_road", STR_AP_MONEY}, {"in_the_black", STR_AP_MONEY}, {"big_spender", STR_AP_MONEY}, {"michelin_star", STR_AP_MONEY},
		{"good_returns", STR_AP_PERCENT}, {"odyssey", STR_AP_KILOMETRES}, {"over_river", STR_AP_KILOMETRES},
		{"through_wood", STR_AP_KILOMETRES}, {"shinkansen", STR_AP_KILOMETRES}, {"earthshattering", STR_AP_CUBIC_KILOMETRES},
		{"efficient_service", STR_AP_DAYS}, {"beloved", STR_AP_DAYS}, {"footgun", STR_AP_MONTHS},
	};
	auto unit = units.find(contract.kind);
	return GetString(unit == units.end() ? STR_AP_NUMBER : unit->second, amount);
}
