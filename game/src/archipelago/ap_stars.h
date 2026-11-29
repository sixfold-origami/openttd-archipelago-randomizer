/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_stars.h Collectable stars scattered over the map. */

#ifndef ARCHIPELAGO_AP_STARS_H
#define ARCHIPELAGO_AP_STARS_H

#include "../tile_type.h"

#include <cstdint>

struct TileInfo;

/** How well stars can be seen: 0 outlines, 1 yellow, 2 magenta, 3 also listed in the Stars tab. */
int ApStarVisibility();

/** Draw the star on a tile, if there is one; called while the viewport collects the tile's sprites. */
void ApDrawStarOverlay(const TileInfo *ti);

/**
 * Collect the star on a clicked tile.
 * @return Whether there was a star, in which case the click needs no further handling.
 */
bool ApOnTileClicked(TileIndex tile);

/** Put new stars on the map until the configured number is out; also drops stars that were collected elsewhere. */
void ApTopUpStars();

/** Redraw every star, after the visibility changed or stars were moved. */
void ApMarkStarsDirty();

/** Number of stars collected so far. */
int ApStarsCollected();

#endif /* ARCHIPELAGO_AP_STARS_H */
