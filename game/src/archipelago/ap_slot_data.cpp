/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_slot_data.cpp Parsing of the per-slot data the Archipelago world generates. */

#include "../stdafx.h"
#include "ap_slot_data.h"
#include "../3rdparty/nlohmann/json.hpp"

#include "../core/string_consumer.hpp"

#include "../safeguards.h"

using json = nlohmann::json;

static VehicleType ParseVehicleType(const std::string &name)
{
	if (name == "train") return VEH_TRAIN;
	if (name == "road") return VEH_ROAD;
	if (name == "ship") return VEH_SHIP;
	if (name == "aircraft") return VEH_AIRCRAFT;
	throw std::runtime_error("unknown vehicle type " + name);
}

static ApEngineRef ParseEngineRef(const json &j)
{
	ApEngineRef ref;
	ref.type = ParseVehicleType(j.at(0).get<std::string>());
	ref.grfid = j.at(1).get<uint32_t>();
	ref.local_id = j.at(2).get<uint16_t>();
	return ref;
}

static ApContract ParseContract(const json &j)
{
	ApContract contract;
	contract.kind = j.at("kind").get<std::string>();
	contract.amounts = j.at("amounts").get<std::array<int64_t, 3>>();
	contract.cargo = j.at("cargo").get<std::string>();
	contract.vehicle_type = j.at("vehicle_type").get<std::string>();
	contract.station = j.at("station").get<std::string>();
	for (const json &way : j.at("requires")) {
		auto &unlocks = contract.requires_any.emplace_back();
		for (const json &unlock : way) unlocks.push_back({unlock.at(0).get<int64_t>(), unlock.at(1).get<int>()});
	}
	return contract;
}

std::string ApParseSlotData(const std::string &text, ApSlotData &out)
{
	try {
		json j = json::parse(text);
		ApSlotData data;
		data.version = j.at("version").get<int>();
		if (data.version != AP_SLOT_DATA_VERSION) {
			return "this seed was generated for slot data version " + fmt::format("{}", data.version) + ", but this game understands version " + fmt::format("{}", AP_SLOT_DATA_VERSION);
		}
		data.world_seed = j.at("world_seed").get<uint32_t>();
		for (const auto &[key, value] : j.at("settings").items()) data.settings[key] = value.get<int64_t>();
		data.firs_economy = j.value("firs_economy", -1);
		for (const auto &[item, chain] : j.at("chains").items()) {
			auto &tiers = data.chains[ParseInteger<int64_t>(item).value_or(0)];
			for (const json &tier : chain) {
				auto &engines = tiers.emplace_back();
				for (const json &ref : tier) engines.push_back(ParseEngineRef(ref));
			}
		}
		for (const auto &[type, unlock] : j.at("airports").items()) data.airports[ParseInteger<int>(type).value_or(-1)] = {unlock.at(0).get<int64_t>(), unlock.at(1).get<int>()};
		for (const auto &[item, effect] : j.at("effects").items()) {
			ApEffect &e = data.effects[ParseInteger<int64_t>(item).value_or(0)];
			e.type = effect.at("type").get<std::string>();
			e.amount = effect.value("amount", int64_t{0});
			e.days = effect.value("days", 0);
			e.months = effect.value("months", 0);
			e.percent = effect.value("percent", 0);
			e.index = effect.value("index", 0);
		}
		for (const auto &[item, label] : j.at("cargo_items").items()) data.cargo_items[ParseInteger<int64_t>(item).value_or(0)] = label.get<std::string>();
		const json &contracts = j.at("contracts");
		data.contracts.tiers_per_round = contracts.at("tiers_per_round").get<int>();
		for (const auto &[item, name] : contracts.at("unlock_names").items()) {
			data.contracts.unlock_names[ParseInteger<int64_t>(item).value_or(0)] = name.get<std::string>();
		}
		for (const json &r : contracts.at("rounds")) {
			ApContractRound &round = data.contracts.rounds.emplace_back();
			round.unlocks_expected = r.at("unlocks_expected").get<int>();
			for (const json &c : r.at("offers")) round.offers.push_back(ParseContract(c));
			for (const json &c : r.at("backups")) round.backups.push_back(ParseContract(c));
			round.locations = r.at("locations").get<std::vector<std::array<int64_t, 3>>>();
		}
		for (const json &s : j.at("shop")) data.shop.push_back({s.at("location").get<int64_t>(), s.at("price").get<int64_t>(), s.at("tiers").get<int>()});
		const json &infra = j.at("infra");
		auto item_key = [](const std::string &key) { return ParseInteger<int64_t>(key).value_or(0); };
		for (const auto &[item, v] : infra.at("rail_tracks").items()) data.infra.rail_tracks[item_key(item)] = {v.at(0).get<std::string>(), v.at(1).get<int>()};
		for (const auto &[item, v] : infra.at("road_pieces").items()) data.infra.road_pieces[item_key(item)] = {v.at(0).get<bool>(), v.at(1).get<int>()};
		if (!infra.at("bridges").is_null()) {
			data.infra.bridges_item = infra.at("bridges").at("item").get<int64_t>();
			data.infra.bridge_packs = infra.at("bridges").at("packs").get<std::vector<std::vector<int>>>();
		}
		data.infra.tunnel_item = infra.at("tunnel_item").get<int64_t>();
		data.infra.terraform_item = infra.at("terraform_item").get<int64_t>();
		data.infra.canal_item = infra.value("canal_item", int64_t{0});
		for (const auto &[item, v] : infra.at("trees").items()) data.infra.trees[item_key(item)] = v.get<std::vector<int>>();

		const json &stars = j.at("stars");
		data.stars.locations = stars.at("locations").get<std::vector<int64_t>>();
		data.stars.visibility_item = stars.at("visibility_item").get<int64_t>();
		data.stars.max_active = stars.at("max_active").get<int>();
		const json &ruins = j.at("ruins");
		for (const json &r : ruins.at("list")) {
			ApRuinData ruin;
			ruin.location = r.at("location").get<int64_t>();
			for (const json &c : r.at("cargo")) ruin.cargo.emplace_back(c.at(0).get<std::string>(), c.at(1).get<int64_t>());
			data.ruins.list.push_back(std::move(ruin));
		}
		data.ruins.max_active = ruins.at("max_active").get<int>();
		const json &goal = j.at("goal");
		data.goal.company_value = goal.at("company_value").get<int64_t>();
		data.goal.town_population = goal.at("town_population").get<int64_t>();
		data.goal.vehicle_count = goal.at("vehicle_count").get<int64_t>();
		data.goal.cargo_delivered = goal.at("cargo_delivered").get<int64_t>();
		data.goal.yearly_profit = goal.at("yearly_profit").get<int64_t>();
		data.goal.contract_tiers = goal.at("contract_tiers").get<int64_t>();
		data.goal.figurines = goal.value("figurines", int64_t{0});
		data.goal.figurine_item = goal.value("figurine_item", int64_t{0});
		data.goal.monument_cost = goal.value("monument_cost", int64_t{0});
		data.starting_cash_bonus = j.at("starting_cash_bonus").get<int64_t>();
		data.death_link = j.at("death_link").get<bool>();
		out = std::move(data);
		return {};
	} catch (const std::exception &e) {
		return std::string("malformed slot data: ") + e.what();
	}
}
