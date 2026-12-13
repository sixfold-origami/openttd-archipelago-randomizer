/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_slot_data.h The per-slot data the Archipelago world generates for the game. */

#ifndef ARCHIPELAGO_AP_SLOT_DATA_H
#define ARCHIPELAGO_AP_SLOT_DATA_H

#include "../vehicle_type.h"

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

/** Identifies an engine independently of the language or load order. */
struct ApEngineRef {
	VehicleType type = VEH_INVALID;
	uint32_t grfid = 0; ///< 0 for the original vehicles.
	uint16_t local_id = 0; ///< Index within the NewGRF, or within the original vehicle table.
};

/** What unlocks something: an item, and how many copies of it are needed. */
struct ApUnlock {
	int64_t item = 0;
	int copies = 0;

	auto operator<=>(const ApUnlock &) const = default;
};

/** One contract as drawn by the Archipelago world. */
struct ApContract {
	std::string kind; ///< For example "courier" or "opinionated".
	std::array<int64_t, 3> amounts{}; ///< What each tier asks for.
	std::string cargo; ///< Four-character cargo label, or empty when the contract is not about one cargo.
	std::string vehicle_type; ///< "train", "road", "ship" or "aircraft", or empty when the contract names none.
	std::string station; ///< "train", "bus", "truck", "dock" or "airport", or empty when the contract names none.
	std::vector<std::vector<ApUnlock>> requires_any; ///< Sets of items that each make the contract possible.
};

/** One round of contracts to choose from. */
struct ApContractRound {
	int unlocks_expected = 0; ///< Unlocks, including the starting ones, the round is meant to be played with.
	std::vector<ApContract> offers;
	std::vector<ApContract> backups; ///< Used instead of offers the map has no place for.
	std::vector<std::array<int64_t, 3>> locations; ///< For each contract the player accepts, the location of each tier.
};

/** Every round of contracts. */
struct ApContractsData {
	int tiers_per_round = 0; ///< Completed tiers that open each further round.
	std::vector<ApContractRound> rounds;
	std::map<int64_t, std::string> unlock_names; ///< Names of the items that contracts can need.
};

/** One purchasable shop slot. */
struct ApShopSlot {
	int64_t location = 0;
	int64_t price = 0;
	int tiers = 0; ///< Completed contract tiers needed before the slot can be seen.
};

/** Targets that must all be met at once before the monument that wins the game can be built; 0 turns one off. */
struct ApGoal {
	int64_t contract_tiers = 0; ///< Contract tiers that must be completed, whichever they are.
	int64_t final_tiers = 0; ///< Contracts whose last tier must be completed.
	int64_t cargo_types = 0; ///< Kinds of cargo that must have been delivered.
	int64_t figurines = 0; ///< Miniature Train Figurines that must have been found.
	int64_t figurine_item = 0;
	int64_t monument_cost = 0;
};

/** What a non-vehicle item does when it is received. */
struct ApEffect {
	std::string type; ///< For example "cash", "recession" or "disaster".
	int64_t amount = 0; ///< Money involved, where the effect has any.
	int days = 0; ///< How long the effect lasts, for effects timed in days.
	int months = 0; ///< How long the effect lasts, for effects timed in months.
	int percent = 0; ///< Percentage involved, where the effect has any.
	int index = 0; ///< Which one of several, such as the game's disaster number.
};

/** Collectable stars on the map. */
struct ApStarsData {
	std::vector<int64_t> locations; ///< One location per star; empty when stars are off.
	int64_t visibility_item = 0; ///< Progressive item that makes stars easier to find.
	int max_active = 0; ///< Stars on the map at once.
};

/** One ruin and the cargo it needs before it can be excavated. */
struct ApRuinData {
	int64_t location = 0;
	std::vector<std::pair<std::string, int64_t>> cargo; ///< Cargo label and amount needed.
};

/** Ruins that appear near towns. */
struct ApRuinsData {
	std::vector<ApRuinData> list;
	int max_active = 0;
};

/** Infrastructure locked behind items; an empty map or a zero item means that part is not locked. */
struct ApInfraData {
	std::map<int64_t, std::pair<std::string, int>> rail_tracks; ///< Item to rail type label and Track.
	std::map<int64_t, std::pair<bool, int>> road_pieces; ///< Item to whether it is tram track, and Axis.
	int64_t bridges_item = 0;
	std::vector<std::vector<int>> bridge_packs; ///< BridgeTypes that each copy of the bridge item unlocks, in order.
	int64_t tunnel_item = 0;
	int64_t terraform_item = 0;
	int64_t canal_item = 0; ///< Unlocks canals, locks and aqueducts.
	std::map<int64_t, std::vector<int>> trees; ///< Item to tree types.
};

/** Everything the game needs to know about the generated slot. */
struct ApSlotData {
	int version = 0;
	uint32_t world_seed = 0;
	std::map<std::string, int64_t> settings; ///< World options keyed by Archipelago option name.
	int firs_economy = -1; ///< FIRS economy parameter, or -1 when FIRS is not used.
	std::map<int64_t, std::vector<std::vector<ApEngineRef>>> chains; ///< Progressive item id to the tiers of engines its copies unlock, in order.
	std::map<int, ApUnlock> airports; ///< Airport type to what unlocks it.
	std::map<int64_t, ApEffect> effects; ///< Item id to what the item does, for items that are not vehicles.
	std::map<int64_t, std::string> cargo_items; ///< Item id to the label of the cargo it unlocks.
	ApContractsData contracts;
	std::vector<ApShopSlot> shop; ///< Cheapest first.
	ApInfraData infra;
	ApStarsData stars;
	ApRuinsData ruins;
	ApGoal goal;
	int64_t starting_cash_bonus = 0;
	bool death_link = false;
};

/** The slot data version this build understands. */
static constexpr int AP_SLOT_DATA_VERSION = 7;
/** Oldest version that can still be played; later ones only added kinds of contracts. */
static constexpr int AP_SLOT_DATA_OLDEST_VERSION = 6;

/**
 * Parse slot data as sent by the server.
 * @param json The raw JSON text.
 * @param[out] out Receives the parsed data.
 * @return An empty string on success, otherwise a description of what was wrong.
 */
std::string ApParseSlotData(const std::string &json, ApSlotData &out);

#endif /* ARCHIPELAGO_AP_SLOT_DATA_H */
