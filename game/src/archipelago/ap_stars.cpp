/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_stars.cpp Collectable stars scattered over the map. */

#include "../stdafx.h"
#include "ap_stars.h"
#include "ap_items.h"
#include "ap_session.h"
#include "ap_state.h"
#include "../core/random_func.hpp"
#include "../effectvehicle_func.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../sound_func.h"
#include "../tile_cmd.h"
#include "../tile_map.h"
#include "../timer/timer.h"
#include "../timer/timer_game_economy.h"
#include "../viewport_func.h"
#include "../table/sprites.h"

#include <algorithm>
#include <set>

#include "../safeguards.h"

/** Number of different star shapes per look. */
static constexpr int STAR_VARIANTS = 3;
/** Number of distinct looks; the highest visibility level reuses the last one. */
static constexpr int STAR_LOOKS = 3;
/** Attempts at finding a free tile for one star before giving up until the next month. */
static constexpr int STAR_PLACEMENT_ATTEMPTS = 200;
/** How high above the ground stars float, in world units. */
static constexpr int STAR_HEIGHT = 4;

int ApStarVisibility()
{
	const ApStarsData &stars = _ap_state.slot_data.stars;
	if (stars.visibility_item == 0) return 0;
	return ApItemCount(stars.visibility_item);
}

int ApStarsCollected()
{
	int count = 0;
	for (int64_t location : _ap_state.slot_data.stars.locations) count += _ap_state.checked.contains(location);
	return count;
}

static const ApStar *FindStar(TileIndex tile)
{
	for (const ApStar &star : _ap_state.stars) {
		if (star.tile == tile.base()) return &star;
	}
	return nullptr;
}

void ApDrawStarOverlay(const TileInfo *ti)
{
	if (_ap_state.stars.empty() || !ApIsActive()) return;
	const ApStar *star = FindStar(ti->tile);
	if (star == nullptr) return;

	int look = std::min(ApStarVisibility(), STAR_LOOKS - 1);
	SpriteID sprite = SPR_ARCHIPELAGO_STARS + look * STAR_VARIANTS + star->variant % STAR_VARIANTS;
	/* The bounding box sits in the tile's southern corner so the star sorts in front of trees and
	 * buildings on its tile; the offset moves the image back to cover the whole tile. */
	constexpr int8_t edge = TILE_SIZE - 1;
	AddSortableSpriteToDraw(sprite, PAL_NONE, ti->x, ti->y, ti->z, {{edge, edge, STAR_HEIGHT}, {1, 1, 1}, {-edge, -edge, 0}});
}

void ApMarkStarsDirty()
{
	for (const ApStar &star : _ap_state.stars) MarkTileDirtyByTile(TileIndex{star.tile});
}

bool ApOnTileClicked(TileIndex tile)
{
	if (!ApIsActive()) return false;
	auto it = std::find_if(_ap_state.stars.begin(), _ap_state.stars.end(), [tile](const ApStar &s) { return s.tile == tile.base(); });
	if (it == _ap_state.stars.end()) return false;

	int64_t location = it->location;
	_ap_state.stars.erase(it);
	MarkTileDirtyByTile(tile);

	/* A little burst of sparks where the star was. */
	int x = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
	int y = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
	CreateEffectVehicleAbove(x, y, STAR_HEIGHT * 2, EV_EXPLOSION_SMALL);

	ApLog("Collected a star");
	ApSendCheck(location);
	return true;
}

/** Whether a tile is open countryside a star may appear on. */
static bool IsGoodStarTile(TileIndex tile, const std::set<uint32_t> &occupied)
{
	if (occupied.contains(tile.base())) return false;
	if (!IsTileType(tile, MP_CLEAR) && !IsTileType(tile, MP_TREES)) return false;
	/* Keep away from the map edge, where tiles cannot be built on anyway. */
	return TileX(tile) > 1 && TileY(tile) > 1 && TileX(tile) < Map::MaxX() - 1 && TileY(tile) < Map::MaxY() - 1;
}

void ApTopUpStars()
{
	if (!ApIsActive()) return;
	const ApStarsData &data = _ap_state.slot_data.stars;
	if (data.locations.empty()) return;

	/* Stars whose location was checked some other way (a release, or another copy of the game) disappear. */
	std::erase_if(_ap_state.stars, [](const ApStar &s) {
		if (!_ap_state.checked.contains(s.location)) return false;
		MarkTileDirtyByTile(TileIndex{s.tile});
		return true;
	});

	std::set<int64_t> on_map;
	std::set<uint32_t> occupied;
	for (const ApStar &star : _ap_state.stars) {
		on_map.insert(star.location);
		occupied.insert(star.tile);
	}

	for (int64_t location : data.locations) {
		if (static_cast<int>(_ap_state.stars.size()) >= data.max_active) break;
		if (_ap_state.checked.contains(location) || on_map.contains(location)) continue;

		for (int attempt = 0; attempt < STAR_PLACEMENT_ATTEMPTS; attempt++) {
			TileIndex tile = RandomTileSeed(InteractiveRandom());
			if (!IsGoodStarTile(tile, occupied)) continue;
			_ap_state.stars.push_back({location, tile.base(), static_cast<uint8_t>(InteractiveRandomRange(STAR_VARIANTS))});
			occupied.insert(tile.base());
			MarkTileDirtyByTile(tile);
			break;
		}
	}
}

static const IntervalTimer<TimerGameEconomy> _ap_stars_monthly({TimerGameEconomy::MONTH, TimerGameEconomy::Priority::NONE}, [](auto) {
	ApTopUpStars();
});
