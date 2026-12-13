/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_state.h Archipelago progress that belongs to one game and is stored in its savegame. */

#ifndef ARCHIPELAGO_AP_STATE_H
#define ARCHIPELAGO_AP_STATE_H

#include "ap_slot_data.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>

/** What a delivery statistic is counted against. */
enum class ApStatScope : uint8_t {
	Total, ///< Everything the company delivered.
};

/** Running totals that the goal is measured against. */
struct ApStats {
	std::map<uint64_t, uint64_t> deliveries; ///< Keyed by #ApStatKey.
};

/** Build the key under which a delivery statistic is stored. */
uint64_t ApStatKey(ApStatScope scope, uint32_t cargo_label, uint32_t id);

/** What a scouted location holds, for showing in the shop. */
struct ApScoutInfo {
	std::string item_name;
	std::string player_name;
	unsigned flags = 0;
	bool for_self = false;
};

/** An industry whose production level was changed for a while, to be put back afterwards. */
struct ApIndustryOverride {
	int32_t until = 0;
	int32_t industry = -1; ///< IndustryID, or -1 when there is none.
	uint8_t saved_level = 0; ///< Production level to restore.
};

/** Effects of received items that last for a while; dates are economy dates, 0 when not active. */
struct ApTimedEffects {
	int32_t reliability_until = 0;
	int32_t station_boost_until = 0;
	int32_t fuel_shortage_until = 0;
	int32_t payment_until = 0;
	int payment_percent = 100; ///< Cargo payment during a Recession or High Demand Period.
	int32_t costs_until = 0;
	int costs_percent = 0; ///< Extra operating costs during a Maintenance Surge.
	int32_t breakdowns_until = 0;
	int breakdowns_saved = -1; ///< Breakdown setting to restore when a Breakdown Crisis ends.
	ApIndustryOverride strike; ///< Industry Strike.
	ApIndustryOverride boost; ///< Industry Boost.
	int32_t recall_until = 0;
	std::vector<uint16_t> recalled; ///< EngineIDs off the market during a Product Recall.
};

/** A star waiting on the map to be collected. */
struct ApStar {
	int64_t location = 0;
	uint32_t tile = 0;
	uint8_t variant = 0; ///< Which of the star shapes is drawn.
};

/** A ruin standing on the map, with what has been delivered to it so far. */
struct ApRuin {
	int64_t location = 0;
	uint32_t tile = 0;
	uint8_t variant = 0;
	std::vector<int64_t> delivered; ///< Per cargo, in the order of the slot data's requirements.
};

/** One contract as it is offered on this map. */
struct ApOffer {
	int contract = 0; ///< Position in the round's slot data, counting the backups after the offers.
	std::vector<int32_t> targets; ///< Towns or industries it names, for contracts that name any.
	int64_t base = 0; ///< Population of the named town when it was chosen, for contracts about its growth.
};

/** A contract the player has accepted. */
struct ApAcceptedContract {
	int offer = 0; ///< Position in the round's offers.
	int64_t progress = 0; ///< The best result so far, for contracts that count what happens.
	int32_t year = 0; ///< Economy year that the counts of contracts about a year's results belong to.
	std::map<int64_t, int64_t> counts; ///< Partial results, such as per station or per route; what the keys are depends on the kind of contract.
};

/** One round of contracts that has opened. */
struct ApRoundState {
	std::vector<ApOffer> offers;
	std::vector<ApAcceptedContract> accepted; ///< In the order accepted; empty until the player has chosen.
};

/** All Archipelago state of the running game. */
struct ApGameState {
	bool active = false; ///< Whether the running game is an Archipelago game at all.
	std::string seed; ///< The multiworld seed name, as reported by the server.
	std::string slot; ///< Slot name.
	std::string slot_data_json; ///< Kept verbatim so the game can be played without a connection.
	ApSlotData slot_data; ///< Parsed from #slot_data_json.

	int64_t items_applied = 0; ///< Number of received items already applied, in server order.
	std::map<int64_t, int> item_counts; ///< Copies received of each item id.
	std::set<int64_t> checked; ///< Locations completed, by us or as reported by the server.
	std::set<int64_t> unsent; ///< Locations completed while the server could not be told.
	std::vector<ApRoundState> rounds; ///< Rounds of contracts that have opened so far, in order.
	std::set<int64_t> hidden; ///< Contracts, by their first tier, and shop slots the player has hidden from the lists, by location.
	int shop_slots_announced = -1; ///< Open shop slots the player has been told about, or -1 before the first count.
	bool goal_reached = false;
	ApStats stats;
	std::map<int64_t, ApScoutInfo> scouts; ///< Kept so the shop can be shown before the server answers.
	ApTimedEffects timed;
	std::vector<ApStar> stars; ///< Stars on the map right now.
	std::vector<ApRuin> ruins; ///< Ruins on the map right now.
};

extern ApGameState _ap_state;

/** Forget all Archipelago state, as for a game that is not an Archipelago game. */
void ApResetState();

std::string ApStateToJson();

/**
 * Restore state written by #ApStateToJson.
 * @return An empty string on success, otherwise a description of the problem.
 */
std::string ApStateFromJson(const std::string &text);

/** Number of copies received of an item. */
inline int ApItemCount(int64_t item)
{
	auto it = _ap_state.item_counts.find(item);
	return it == _ap_state.item_counts.end() ? 0 : it->second;
}

#endif /* ARCHIPELAGO_AP_STATE_H */
