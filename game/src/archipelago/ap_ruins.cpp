/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_ruins.cpp Ruins near towns that are excavated by delivering cargo to them. */

#include "../stdafx.h"
#include "ap_ruins.h"
#include "ap_items.h"
#include "ap_session.h"
#include "ap_state.h"
#include "../cargotype.h"
#include "../core/random_func.hpp"
#include "../map_func.h"
#include "../station_base.h"
#include "../station_func.h"
#include "../strings_func.h"
#include "../tile_cmd.h"
#include "../tile_map.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <set>

#include "../safeguards.h"

static constexpr int RUIN_VARIANTS = 3;
/** Ruins stand this close to a town centre, so a town's stations can reach them. */
static constexpr int RUIN_MIN_TOWN_DISTANCE = 5;
static constexpr int RUIN_MAX_TOWN_DISTANCE = 14;
static constexpr int RUIN_PLACEMENT_ATTEMPTS = 300;
/** Acceptance a ruin contributes for each cargo; 8 is what a station needs to accept a cargo. */
static constexpr uint RUIN_ACCEPTANCE = 8;

static const ApRuinData *RuinData(int64_t location)
{
	for (const ApRuinData &data : _ap_state.slot_data.ruins.list) {
		if (data.location == location) return &data;
	}
	return nullptr;
}

static ApRuin *FindRuin(TileIndex tile)
{
	for (ApRuin &ruin : _ap_state.ruins) {
		if (ruin.tile == tile.base()) return &ruin;
	}
	return nullptr;
}

static CargoType CargoFromLabel(const std::string &text)
{
	uint32_t label = 0;
	for (size_t i = 0; i < 4; i++) label = (label << 8) | static_cast<uint8_t>(i < text.size() ? text[i] : ' ');
	return GetCargoTypeByLabel(CargoLabel{label});
}

bool ApIsRuinTile(TileIndex tile)
{
	return ApIsActive() && FindRuin(tile) != nullptr;
}

int ApRuinsExcavated()
{
	int count = 0;
	for (const ApRuinData &data : _ap_state.slot_data.ruins.list) count += _ap_state.checked.contains(data.location);
	return count;
}

void ApDrawRuinOverlay(const TileInfo *ti)
{
	if (_ap_state.ruins.empty() || !ApIsActive()) return;
	const ApRuin *ruin = FindRuin(ti->tile);
	if (ruin == nullptr) return;
	AddSortableSpriteToDraw(SPR_ARCHIPELAGO_RUINS + ruin->variant % RUIN_VARIANTS, PAL_NONE, ti->x, ti->y, ti->z, {{0, 0, 0}, {TILE_SIZE, TILE_SIZE, 20}, {0, 0, 0}});
}

void ApAddRuinAcceptance(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	if (_ap_state.ruins.empty() || !ApIsActive()) return;
	const ApRuin *ruin = FindRuin(tile);
	if (ruin == nullptr) return;
	const ApRuinData *data = RuinData(ruin->location);
	if (data == nullptr) return;

	for (size_t i = 0; i < data->cargo.size(); i++) {
		if (i < ruin->delivered.size() && ruin->delivered[i] >= data->cargo[i].second) continue;
		CargoType cargo = CargoFromLabel(data->cargo[i].first);
		if (!IsValidCargoType(cargo)) continue;
		acceptance[cargo] += RUIN_ACCEPTANCE;
		SetBit(always_accepted, cargo);
	}
}

/** Recompute what the stations covering a tile accept, after a ruin appeared or went away. */
static void UpdateAcceptanceAround(TileIndex tile)
{
	for (Station *st : Station::Iterate()) {
		if (st->TileIsInCatchment(tile)) UpdateStationAcceptance(st, true);
	}
}

static bool IsRuinComplete(const ApRuin &ruin, const ApRuinData &data)
{
	for (size_t i = 0; i < data.cargo.size(); i++) {
		if (i >= ruin.delivered.size() || ruin.delivered[i] < data.cargo[i].second) return false;
	}
	return true;
}

void ApOnRuinDelivery(CargoType cargo, uint amount, const Station *st)
{
	if (_ap_state.ruins.empty() || !ApIsActive() || amount == 0) return;

	std::vector<int64_t> finished;
	for (ApRuin &ruin : _ap_state.ruins) {
		if (!st->TileIsInCatchment(TileIndex{ruin.tile})) continue;
		const ApRuinData *data = RuinData(ruin.location);
		if (data == nullptr) continue;
		ruin.delivered.resize(data->cargo.size(), 0);
		for (size_t i = 0; i < data->cargo.size(); i++) {
			if (CargoFromLabel(data->cargo[i].first) != cargo) continue;
			ruin.delivered[i] = std::min(data->cargo[i].second, ruin.delivered[i] + static_cast<int64_t>(amount));
		}
		if (IsRuinComplete(ruin, *data)) finished.push_back(ruin.location);
	}

	for (int64_t location : finished) {
		auto it = std::find_if(_ap_state.ruins.begin(), _ap_state.ruins.end(), [location](const ApRuin &r) { return r.location == location; });
		TileIndex tile{it->tile};
		const Town *town = ClosestTownFromTile(tile, UINT_MAX);
		_ap_state.ruins.erase(it);
		MarkTileDirtyByTile(tile);
		UpdateAcceptanceAround(tile);
		ApLog(town != nullptr ? "Excavated the ruin near " + GetString(STR_TOWN_NAME, town->index) : std::string("Excavated a ruin"));
		ApSendCheck(location);
	}
}

/** Whether a tile is open land where a ruin may stand. */
static bool IsGoodRuinTile(TileIndex tile, const std::set<uint32_t> &occupied)
{
	return !occupied.contains(tile.base()) && IsTileType(tile, MP_CLEAR) && IsTileFlat(tile);
}

/** Find open land near a random town. */
static TileIndex FindRuinTile(const std::set<uint32_t> &occupied)
{
	std::vector<const Town *> towns;
	for (const Town *t : Town::Iterate()) towns.push_back(t);
	if (towns.empty()) return INVALID_TILE;

	for (int attempt = 0; attempt < RUIN_PLACEMENT_ATTEMPTS; attempt++) {
		const Town *town = towns[InteractiveRandomRange(static_cast<uint32_t>(towns.size()))];
		int dx = static_cast<int>(InteractiveRandomRange(RUIN_MAX_TOWN_DISTANCE * 2 + 1)) - RUIN_MAX_TOWN_DISTANCE;
		int dy = static_cast<int>(InteractiveRandomRange(RUIN_MAX_TOWN_DISTANCE * 2 + 1)) - RUIN_MAX_TOWN_DISTANCE;
		if (std::abs(dx) + std::abs(dy) < RUIN_MIN_TOWN_DISTANCE) continue;
		TileIndex tile = TileAddWrap(town->xy, dx, dy);
		if (tile != INVALID_TILE && IsGoodRuinTile(tile, occupied)) return tile;
	}
	return INVALID_TILE;
}

void ApTopUpRuins()
{
	if (!ApIsActive()) return;
	const ApRuinsData &data = _ap_state.slot_data.ruins;
	if (data.list.empty()) return;

	/* Ruins checked some other way disappear. */
	std::erase_if(_ap_state.ruins, [](const ApRuin &r) {
		if (!_ap_state.checked.contains(r.location)) return false;
		MarkTileDirtyByTile(TileIndex{r.tile});
		UpdateAcceptanceAround(TileIndex{r.tile});
		return true;
	});

	std::set<int64_t> on_map;
	std::set<uint32_t> occupied;
	for (const ApRuin &ruin : _ap_state.ruins) {
		on_map.insert(ruin.location);
		occupied.insert(ruin.tile);
	}

	/* A ruin whose land has been built on moves elsewhere, keeping what was delivered. */
	for (ApRuin &ruin : _ap_state.ruins) {
		TileIndex tile{ruin.tile};
		if (IsTileType(tile, MP_CLEAR)) continue;
		TileIndex moved = FindRuinTile(occupied);
		if (moved == INVALID_TILE) continue;
		MarkTileDirtyByTile(tile);
		UpdateAcceptanceAround(tile);
		occupied.erase(ruin.tile);
		ruin.tile = moved.base();
		occupied.insert(ruin.tile);
		MarkTileDirtyByTile(moved);
		UpdateAcceptanceAround(moved);
	}

	for (const ApRuinData &ruin_data : data.list) {
		if (static_cast<int>(_ap_state.ruins.size()) >= data.max_active) break;
		if (_ap_state.checked.contains(ruin_data.location) || on_map.contains(ruin_data.location)) continue;
		TileIndex tile = FindRuinTile(occupied);
		if (tile == INVALID_TILE) break;
		ApRuin ruin{ruin_data.location, tile.base(), static_cast<uint8_t>(InteractiveRandomRange(RUIN_VARIANTS)), std::vector<int64_t>(ruin_data.cargo.size(), 0)};
		_ap_state.ruins.push_back(std::move(ruin));
		occupied.insert(tile.base());
		MarkTileDirtyByTile(tile);
		UpdateAcceptanceAround(tile);
	}
}

static const IntervalTimer<TimerGameEconomy> _ap_ruins_monthly({TimerGameEconomy::MONTH, TimerGameEconomy::Priority::NONE}, [](auto) {
	ApTopUpRuins();
});
