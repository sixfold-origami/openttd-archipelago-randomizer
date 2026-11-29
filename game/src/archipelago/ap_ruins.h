/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_ruins.h Ruins near towns that are excavated by delivering cargo to them. */

#ifndef ARCHIPELAGO_AP_RUINS_H
#define ARCHIPELAGO_AP_RUINS_H

#include "../cargo_type.h"
#include "../tile_type.h"

struct Station;
struct TileInfo;

/** Draw the ruin on a tile, if there is one; called while the viewport collects the tile's sprites. */
void ApDrawRuinOverlay(const TileInfo *ti);

/** Add the cargo a ruin on this tile still wants to the acceptance of stations around it. */
void ApAddRuinAcceptance(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted);

/** Count a delivery towards every ruin the receiving station covers. */
void ApOnRuinDelivery(CargoType cargo, uint amount, const Station *st);

/** Whether a tile holds a ruin. */
bool ApIsRuinTile(TileIndex tile);

/** Put new ruins near towns until the configured number is out, and move ruins whose land was built on. */
void ApTopUpRuins();

/** Number of ruins excavated so far. */
int ApRuinsExcavated();

#endif /* ARCHIPELAGO_AP_RUINS_H */
