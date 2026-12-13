/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_state.cpp Archipelago progress that belongs to one game and is stored in its savegame. */

#include "../stdafx.h"
#include "ap_state.h"
#include "../3rdparty/nlohmann/json.hpp"

#include "../safeguards.h"

using json = nlohmann::json;

ApGameState _ap_state;

uint64_t ApStatKey(ApStatScope scope, uint32_t cargo_label, uint32_t id)
{
	return (static_cast<uint64_t>(scope) << 56) | (static_cast<uint64_t>(cargo_label) << 24) | (id & 0xFFFFFF);
}

void ApResetState()
{
	_ap_state = ApGameState{};
}

std::string ApStateToJson()
{
	if (!_ap_state.active) return {};

	const ApStats &s = _ap_state.stats;
	json stats = {
		{"deliveries", json::array()},
	};
	for (const auto &[key, value] : s.deliveries) stats["deliveries"].push_back({key, value});

	json item_counts = json::array();
	for (const auto &[item, count] : _ap_state.item_counts) item_counts.push_back({item, count});
	json scouts = json::array();
	for (const auto &[location, scout] : _ap_state.scouts) {
		scouts.push_back({location, scout.item_name, scout.player_name, scout.flags, scout.for_self});
	}
	json rounds = json::array();
	for (const ApRoundState &round : _ap_state.rounds) {
		json offers = json::array();
		for (const ApOffer &offer : round.offers) offers.push_back({offer.contract, offer.targets, offer.base});
		json accepted = json::array();
		for (const ApAcceptedContract &contract : round.accepted) {
			json counts = json::array();
			for (const auto &[key, count] : contract.counts) counts.push_back({key, count});
			accepted.push_back({contract.offer, contract.progress, contract.year, counts});
		}
		rounds.push_back({{"offers", offers}, {"accepted", accepted}});
	}

	json j = {
		{"version", 1},
		{"seed", _ap_state.seed},
		{"slot", _ap_state.slot},
		{"slot_data", _ap_state.slot_data_json},
		{"items_applied", _ap_state.items_applied},
		{"item_counts", item_counts},
		{"checked", _ap_state.checked},
		{"unsent", _ap_state.unsent},
		{"rounds", rounds},
		{"hidden", _ap_state.hidden},
		{"shop_slots_announced", _ap_state.shop_slots_announced},
		{"goal_reached", _ap_state.goal_reached},
		{"stats", stats},
		{"scouts", scouts},
		{"ruins", [] {
			json ruins = json::array();
			for (const ApRuin &ruin : _ap_state.ruins) ruins.push_back({ruin.location, ruin.tile, ruin.variant, ruin.delivered});
			return ruins;
		}()},
		{"stars", [] {
			json stars = json::array();
			for (const ApStar &star : _ap_state.stars) stars.push_back({star.location, star.tile, star.variant});
			return stars;
		}()},
		{"timed", {
			{"reliability_until", _ap_state.timed.reliability_until},
			{"station_boost_until", _ap_state.timed.station_boost_until},
			{"fuel_shortage_until", _ap_state.timed.fuel_shortage_until},
			{"payment_until", _ap_state.timed.payment_until},
			{"payment_percent", _ap_state.timed.payment_percent},
			{"costs_until", _ap_state.timed.costs_until},
			{"costs_percent", _ap_state.timed.costs_percent},
			{"breakdowns_until", _ap_state.timed.breakdowns_until},
			{"breakdowns_saved", _ap_state.timed.breakdowns_saved},
			{"strike", {_ap_state.timed.strike.until, _ap_state.timed.strike.industry, _ap_state.timed.strike.saved_level}},
			{"boost", {_ap_state.timed.boost.until, _ap_state.timed.boost.industry, _ap_state.timed.boost.saved_level}},
			{"recall_until", _ap_state.timed.recall_until},
			{"recalled", _ap_state.timed.recalled},
		}},
	};
	return j.dump();
}

std::string ApStateFromJson(const std::string &text)
{
	ApResetState();
	if (text.empty()) return {};

	try {
		json j = json::parse(text);
		ApGameState state;
		state.active = true;
		state.seed = j.at("seed").get<std::string>();
		state.slot = j.at("slot").get<std::string>();
		state.slot_data_json = j.at("slot_data").get<std::string>();
		std::string error = ApParseSlotData(state.slot_data_json, state.slot_data);
		if (!error.empty()) return error;
		state.items_applied = j.at("items_applied").get<int64_t>();
		for (const json &pair : j.at("item_counts")) state.item_counts[pair.at(0).get<int64_t>()] = pair.at(1).get<int>();
		state.checked = j.at("checked").get<std::set<int64_t>>();
		state.unsent = j.at("unsent").get<std::set<int64_t>>();
		for (const json &r : j.at("rounds")) {
			ApRoundState &round = state.rounds.emplace_back();
			for (const json &o : r.at("offers")) {
				round.offers.push_back({o.at(0).get<int>(), o.at(1).get<std::vector<int32_t>>(), o.at(2).get<int64_t>()});
			}
			for (const json &a : r.at("accepted")) {
				ApAcceptedContract &contract = round.accepted.emplace_back();
				contract.offer = a.at(0).get<int>();
				contract.progress = a.at(1).get<int64_t>();
				contract.year = a.at(2).get<int32_t>();
				for (const json &count : a.at(3)) contract.counts[count.at(0).get<int64_t>()] = count.at(1).get<int64_t>();
			}
		}
		state.goal_reached = j.at("goal_reached").get<bool>();
		state.shop_slots_announced = j.value("shop_slots_announced", -1);
		if (j.contains("hidden")) state.hidden = j.at("hidden").get<std::set<int64_t>>();

		for (const json &s : j.value("scouts", json::array())) {
			state.scouts[s.at(0).get<int64_t>()] = {s.at(1).get<std::string>(), s.at(2).get<std::string>(), s.at(3).get<unsigned>(), s.at(4).get<bool>()};
		}

		for (const json &r : j.value("ruins", json::array())) {
			state.ruins.push_back({r.at(0).get<int64_t>(), r.at(1).get<uint32_t>(), r.at(2).get<uint8_t>(), r.at(3).get<std::vector<int64_t>>()});
		}
		for (const json &s : j.value("stars", json::array())) {
			state.stars.push_back({s.at(0).get<int64_t>(), s.at(1).get<uint32_t>(), s.at(2).get<uint8_t>()});
		}

		if (j.contains("timed")) {
			const json &t = j.at("timed");
			state.timed.reliability_until = t.value("reliability_until", 0);
			state.timed.station_boost_until = t.value("station_boost_until", 0);
			state.timed.fuel_shortage_until = t.value("fuel_shortage_until", 0);
			state.timed.payment_until = t.value("payment_until", 0);
			state.timed.payment_percent = t.value("payment_percent", 100);
			state.timed.costs_until = t.value("costs_until", 0);
			state.timed.costs_percent = t.value("costs_percent", 0);
			state.timed.breakdowns_until = t.value("breakdowns_until", 0);
			state.timed.breakdowns_saved = t.value("breakdowns_saved", -1);
			auto read_override = [&t](const char *key, ApIndustryOverride &out) {
				if (!t.contains(key)) return;
				const json &o = t.at(key);
				out = {o.at(0).get<int32_t>(), o.at(1).get<int32_t>(), o.at(2).get<uint8_t>()};
			};
			read_override("strike", state.timed.strike);
			read_override("boost", state.timed.boost);
			state.timed.recall_until = t.value("recall_until", 0);
			state.timed.recalled = t.value("recalled", std::vector<uint16_t>{});
		}

		const json &stats = j.at("stats");
		for (const json &pair : stats.at("deliveries")) state.stats.deliveries[pair.at(0).get<uint64_t>()] = pair.at(1).get<uint64_t>();
		_ap_state = std::move(state);
		return {};
	} catch (const std::exception &e) {
		return std::string("corrupt Archipelago state in savegame: ") + e.what();
	}
}
