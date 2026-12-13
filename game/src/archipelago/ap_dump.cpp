/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_dump.cpp Export of game data that the Archipelago world needs at generation time. */

#include "../stdafx.h"
#include "ap_dump.h"
#include "../3rdparty/nlohmann/json.hpp"
#include "../articulated_vehicles.h"
#include "../cargotype.h"
#include "../engine_base.h"
#include "../industrytype.h"
#include "../rail.h"
#include "../road.h"
#include "../settings_type.h"
#include "../strings_func.h"
#include "../timer/timer_game_calendar.h"
#include "../table/strings.h"

#include <fstream>

#include "../safeguards.h"

/** Render a four-byte label such as a cargo or rail type label as text. */
static std::string LabelToString(uint32_t label)
{
	std::string out;
	for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>((label >> shift) & 0xFF);
	return out;
}

/** List the labels of every cargo in a cargo bitmask. */
static nlohmann::json CargoMaskToLabels(CargoTypes mask)
{
	nlohmann::json out = nlohmann::json::array();
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (HasBit(mask, cs->Index())) out.push_back(LabelToString(cs->label.base()));
	}
	return out;
}

static const char *VehicleTypeName(VehicleType type)
{
	switch (type) {
		case VEH_TRAIN: return "train";
		case VEH_ROAD: return "road";
		case VEH_SHIP: return "ship";
		case VEH_AIRCRAFT: return "aircraft";
		default: return "unknown";
	}
}

/** Describe one engine with the fields the Archipelago world uses for item and logic generation. */
static nlohmann::json DescribeEngine(const Engine *e)
{
	nlohmann::json j;
	j["type"] = VehicleTypeName(e->type);
	j["grfid"] = e->grf_prop.grfid;
	j["local_id"] = e->grf_prop.local_id;
	j["name"] = GetString(STR_ENGINE_NAME, e->index);
	TimerGameCalendar::YearMonthDay ymd = TimerGameCalendar::ConvertDateToYMD(e->info.base_intro);
	j["intro_date"] = e->info.base_intro.base();
	j["intro_year"] = ymd.year.base();

	CargoType default_cargo = e->GetDefaultCargoType();
	j["default_cargo"] = IsValidCargoType(default_cargo) ? nlohmann::json(LabelToString(CargoSpec::Get(default_cargo)->label.base())) : nlohmann::json(nullptr);
	j["cargoes"] = CargoMaskToLabels(GetUnionOfArticulatedRefitMasks(e->index, true));
	j["capacity"] = e->CanCarryCargo() ? e->GetDisplayDefaultCapacity() : 0;
	j["max_speed"] = e->GetDisplayMaxSpeed();

	switch (e->type) {
		case VEH_TRAIN: {
			const RailVehicleInfo &rvi = e->VehInfo<RailVehicleInfo>();
			j["is_wagon"] = rvi.railveh_type == RAILVEH_WAGON;
			j["power"] = e->GetPower();
			nlohmann::json railtypes = nlohmann::json::array();
			for (RailType rt : rvi.intended_railtypes) railtypes.push_back(LabelToString(GetRailTypeInfo(rt)->label));
			j["railtypes"] = railtypes;
			break;
		}
		case VEH_ROAD: {
			const RoadVehicleInfo &rvi = e->VehInfo<RoadVehicleInfo>();
			j["is_tram"] = RoadTypeIsTram(rvi.roadtype);
			j["roadtype"] = LabelToString(GetRoadTypeInfo(rvi.roadtype)->label);
			j["power"] = e->GetPower();
			break;
		}
		case VEH_AIRCRAFT: {
			const AircraftVehicleInfo &avi = e->VehInfo<AircraftVehicleInfo>();
			j["is_helicopter"] = avi.subtype == AIR_HELI;
			j["is_large"] = (avi.subtype & AIR_FAST) != 0;
			break;
		}
		default: break;
	}
	return j;
}

std::string ApDumpGameData(const std::string &path)
{
	static const char *const LANDSCAPES[] = {"temperate", "arctic", "tropic", "toyland"};

	nlohmann::json root;
	root["landscape"] = LANDSCAPES[to_underlying(_settings_game.game_creation.landscape)];

	nlohmann::json cargoes = nlohmann::json::array();
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		nlohmann::json c;
		c["label"] = LabelToString(cs->label.base());
		c["name"] = GetString(cs->name);
		c["town_effect"] = static_cast<int>(cs->town_acceptance_effect);
		c["is_freight"] = cs->is_freight;
		c["town_produced"] = cs->town_production_effect != TPE_NONE && cs->town_production_effect != INVALID_TPE;
		cargoes.push_back(c);
	}
	root["cargoes"] = cargoes;

	nlohmann::json engines = nlohmann::json::array();
	for (const Engine *e : Engine::Iterate()) {
		if (!e->IsEnabled()) continue;
		engines.push_back(DescribeEngine(e));
	}
	root["engines"] = engines;

	nlohmann::json industries = nlohmann::json::array();
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *indsp = GetIndustrySpec(type);
		/* This already covers the climate; NewGRF industries still carry the climates of the ones they replace. */
		if (!indsp->enabled) continue;
		nlohmann::json ind;
		ind["name"] = GetString(indsp->name);
		nlohmann::json produces = nlohmann::json::array();
		for (CargoType cargo : indsp->produced_cargo) {
			if (IsValidCargoType(cargo)) produces.push_back(LabelToString(CargoSpec::Get(cargo)->label.base()));
		}
		nlohmann::json accepts = nlohmann::json::array();
		for (CargoType cargo : indsp->accepts_cargo) {
			if (IsValidCargoType(cargo)) accepts.push_back(LabelToString(CargoSpec::Get(cargo)->label.base()));
		}
		ind["produces"] = produces;
		ind["accepts"] = accepts;
		/* Processing industries only produce from what is delivered to them; the rest produce on their own. */
		ind["processing"] = indsp->IsProcessingIndustry();
		industries.push_back(ind);
	}
	root["industries"] = industries;

	std::ofstream out(path);
	if (!out) return "could not open " + path + " for writing";
	out << root.dump(1, '\t') << '\n';
	return out ? std::string{} : "failed while writing " + path;
}
