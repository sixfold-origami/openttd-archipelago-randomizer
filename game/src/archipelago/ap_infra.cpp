/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_infra.cpp Infrastructure that has to be unlocked by Archipelago items before it can be built. */

#include "../stdafx.h"
#include "ap_infra.h"
#include "ap_items.h"
#include "ap_state.h"
#include "../company_func.h"
#include "../rail.h"
#include "../road.h"
#include "../settings_type.h"

#include "../safeguards.h"

/** Whether the checks apply to the company currently giving commands. */
static bool Restricts()
{
	return ApIsActive() && _current_company == _local_company;
}

static const ApInfraData &Infra()
{
	return _ap_state.slot_data.infra;
}

static std::string RailTypeLabelText(RailType railtype)
{
	uint32_t label = GetRailTypeInfo(railtype)->label;
	std::string text;
	for (int shift = 24; shift >= 0; shift -= 8) text += static_cast<char>((label >> shift) & 0xFF);
	return text;
}

bool ApCanBuildTrack(RailType railtype, Track track)
{
	if (!Restricts() || Infra().rail_tracks.empty()) return true;
	std::string label = RailTypeLabelText(railtype);
	bool known = false;
	for (const auto &[item, piece] : Infra().rail_tracks) {
		if (piece.first != label) continue;
		known = true;
		if (piece.second == track && ApItemCount(item) > 0) return true;
	}
	/* Rail types from NewGRFs that have no items of their own are not restricted. */
	return !known;
}

bool ApCanBuildRoad(RoadType roadtype, RoadBits pieces)
{
	if (!Restricts() || Infra().road_pieces.empty()) return true;
	bool tram = RoadTypeIsTram(roadtype);
	auto axis_unlocked = [tram](int axis) {
		for (const auto &[item, piece] : Infra().road_pieces) {
			if (piece.first == tram && piece.second == axis && ApItemCount(item) > 0) return true;
		}
		return false;
	};
	if ((pieces & ROAD_X) != ROAD_NONE && !axis_unlocked(AXIS_X)) return false;
	if ((pieces & ROAD_Y) != ROAD_NONE && !axis_unlocked(AXIS_Y)) return false;
	return true;
}

bool ApCanBuildSignal(SignalType type)
{
	if (!Restricts() || Infra().signals_item == 0) return true;
	int levels = std::min<int>(ApItemCount(Infra().signals_item), static_cast<int>(Infra().signal_levels.size()));
	for (int i = 0; i < levels; i++) {
		for (int unlocked : Infra().signal_levels[i]) {
			if (unlocked == type) return true;
		}
	}
	return false;
}

std::optional<bool> ApIsBridgeUnlocked(uint bridge_type)
{
	if (!Restricts() || Infra().bridges_item == 0) return std::nullopt;
	size_t count = std::min<size_t>(ApItemCount(Infra().bridges_item), Infra().bridge_order.size());
	for (size_t i = 0; i < count; i++) {
		if (static_cast<uint>(Infra().bridge_order[i]) == bridge_type) return true;
	}
	return false;
}

bool ApCanBuildTunnel()
{
	return !Restricts() || Infra().tunnel_item == 0 || ApItemCount(Infra().tunnel_item) > 0;
}

bool ApCanTerraform()
{
	return !Restricts() || Infra().terraform_item == 0 || ApItemCount(Infra().terraform_item) > 0;
}

bool ApCanBuildCanal()
{
	return !Restricts() || Infra().canal_item == 0 || ApItemCount(Infra().canal_item) > 0;
}

std::optional<bool> ApIsAirportUnlocked(uint8_t airport_type)
{
	if (!Restricts() || Infra().airports.empty()) return std::nullopt;
	bool known = false;
	for (const auto &[item, type] : Infra().airports) {
		if (type != airport_type) continue;
		known = true;
		if (ApItemCount(item) > 0) return true;
	}
	/* Airports without an item of their own (from NewGRFs, or the oil rig) keep their usual rules. */
	return known ? std::optional<bool>(false) : std::nullopt;
}

bool ApCanDoTownAction(uint8_t action)
{
	if (!Restricts() || Infra().town_actions.empty()) return true;
	for (const auto &[item, actions] : Infra().town_actions) {
		if (ApItemCount(item) == 0) continue;
		for (int a : actions) {
			if (a == action) return true;
		}
	}
	return false;
}

bool ApAreTreesLocked()
{
	return Restricts() && !Infra().trees.empty();
}

bool ApCanPlantTree(uint8_t tree_type)
{
	if (!ApAreTreesLocked()) return true;
	for (const auto &[item, types] : Infra().trees) {
		if (ApItemCount(item) == 0) continue;
		for (int t : types) {
			if (t == tree_type) return true;
		}
	}
	return false;
}

std::vector<uint8_t> ApUnlockedTrees()
{
	std::vector<uint8_t> trees;
	if (!ApAreTreesLocked()) return trees;
	for (const auto &[item, types] : Infra().trees) {
		if (ApItemCount(item) == 0) continue;
		for (int t : types) trees.push_back(static_cast<uint8_t>(t));
	}
	return trees;
}
