/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_world.cpp Creating the game world an Archipelago slot describes. */

#include "../stdafx.h"
#include "ap_world.h"
#include "../newgrf_config.h"
#include "../settings_internal.h"
#include "../settings_type.h"
#include "../debug.h"

#include "../safeguards.h"

/** How one Archipelago option maps onto an OpenTTD setting. */
struct ApSettingMapping {
	const char *option; ///< Option name in the slot data.
	const char *setting; ///< OpenTTD setting name.
	int64_t offset; ///< Added to the option value to get the setting value.
};

static const ApSettingMapping _ap_setting_mappings[] = {
	{"start_year", "game_creation.starting_year", 0},
	{"map_size_x", "game_creation.map_x", 6},
	{"map_size_y", "game_creation.map_y", 6},
	{"landscape", "game_creation.landscape", 0},
	{"land_generator", "game_creation.land_generator", 0},
	{"terrain_type", "difficulty.terrain_type", 0},
	{"sea_level", "difficulty.quantity_sea_lakes", 0},
	{"rivers", "game_creation.amount_of_rivers", 0},
	{"smoothness", "game_creation.tgen_smoothness", 0},
	{"variety", "game_creation.variety", 0},
	{"number_towns", "difficulty.number_towns", 0},
	{"industry_density", "difficulty.industry_density", 0},
	{"town_names", "game_creation.town_name", 0},
	{"infinite_money", "difficulty.infinite_money", 0},
	{"inflation", "economy.inflation", 0},
	{"max_loan", "difficulty.max_loan", 0},
	{"infrastructure_maintenance", "economy.infrastructure_maintenance", 0},
	{"vehicle_costs", "difficulty.vehicle_costs", 0},
	{"construction_cost", "difficulty.construction_cost", 0},
	{"economy_type", "economy.type", 0},
	{"bribe", "economy.bribe", 0},
	{"exclusive_rights", "economy.exclusive_rights", 0},
	{"fund_buildings", "economy.fund_buildings", 0},
	{"fund_roads", "economy.fund_roads", 0},
	{"give_money", "economy.give_money", 0},
	{"town_cargo_scale", "economy.town_cargo_scale", 0},
	{"industry_cargo_scale", "economy.industry_cargo_scale", 0},
	{"max_trains", "vehicle.max_trains", 0},
	{"max_roadveh", "vehicle.max_roadveh", 0},
	{"max_aircraft", "vehicle.max_aircraft", 0},
	{"max_ships", "vehicle.max_ships", 0},
	{"max_train_length", "vehicle.max_train_length", 0},
	{"station_spread", "station.station_spread", 0},
	{"road_stop_on_town_road", "construction.road_stop_on_town_road", 0},
	{"road_stop_on_competitor_road", "construction.road_stop_on_competitor_road", 0},
	{"crossing_with_competitor", "construction.crossing_with_competitor", 0},
	{"road_side", "vehicle.road_side", 0},
	{"town_growth_rate", "economy.town_growth_rate", 0},
	{"found_town", "economy.found_town", 0},
	{"allow_town_roads", "economy.allow_town_roads", 0},
	{"disasters", "difficulty.disasters", 0},
	{"plane_crashes", "vehicle.plane_crashes", 0},
	{"vehicle_breakdowns", "difficulty.vehicle_breakdowns", 0},
};

/** Settings forced on in every Archipelago game: vehicles never retire, and there are no rival companies. */
static const std::pair<const char *, int32_t> _ap_forced_settings[] = {
	{"vehicle.never_expire_vehicles", 1},
	{"difficulty.max_no_competitors", 0},
};

/** Write a setting value into a settings object, clamped to the setting's valid range. */
static void WriteSetting(GameSettings &target, const char *name, int64_t value)
{
	const SettingDesc *sd = GetSettingFromName(name);
	if (sd == nullptr || !sd->IsIntSetting()) {
		Debug(misc, 0, "[archipelago] unknown setting {}", name);
		return;
	}
	int64_t clamped = std::clamp<int64_t>(value, INT32_MIN, INT32_MAX);
	sd->AsIntSetting()->MakeValueValidAndWrite(&target, static_cast<int32_t>(clamped));
}

/** Find the bundled FIRS among the scanned NewGRFs. */
static const GRFConfig *FindFirs()
{
	for (const auto &config : _all_grfs) {
		std::string name = config->filename;
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
		if (name.ends_with("firs.grf")) return config.get();
	}
	return nullptr;
}

std::string ApApplyNewGameSettings(const ApSlotData &data)
{
	for (const ApSettingMapping &mapping : _ap_setting_mappings) {
		auto it = data.settings.find(mapping.option);
		if (it == data.settings.end()) continue;
		WriteSetting(_settings_newgame, mapping.setting, it->second + mapping.offset);
	}
	for (const auto &[name, value] : _ap_forced_settings) WriteSetting(_settings_newgame, name, value);
	_settings_newgame.game_creation.generation_seed = data.world_seed;

	/* The player's own NewGRFs stay, since vehicle sets are supported; whether FIRS is used is up to the slot. */
	const GRFConfig *firs = FindFirs();
	if (firs != nullptr) {
		uint32_t firs_grfid = firs->ident.grfid;
		std::erase_if(_grfconfig_newgame, [firs_grfid](const auto &config) { return config->ident.grfid == firs_grfid; });
	}
	if (data.firs_economy >= 0) {
		if (firs == nullptr) return "this seed uses FIRS, but firs.grf was not found in the game's newgrf folder";
		auto config = std::make_unique<GRFConfig>(*firs);
		config->SetParameterDefaults();
		if (config->param.empty()) config->param.resize(1);
		/* FIRS chooses its economy with its first parameter. */
		config->param[0] = static_cast<uint32_t>(data.firs_economy);
		AppendToGRFConfigList(_grfconfig_newgame, std::move(config));
	}
	return {};
}

void ApEnforceGameSettings()
{
	for (const auto &[name, value] : _ap_forced_settings) WriteSetting(_settings_game, name, value);
}

std::string ApSavegameName(const std::string &seed, const std::string &slot)
{
	std::string name = "archipelago_" + seed + "_" + slot;
	for (char &c : name) {
		bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!safe) c = '_';
	}
	return name + ".sav";
}
