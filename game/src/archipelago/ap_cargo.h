/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_cargo.h What contracts need to know about how a cargo packet has travelled. */

#ifndef ARCHIPELAGO_AP_CARGO_H
#define ARCHIPELAGO_AP_CARGO_H

#include "../vehicle_type.h"

#include <cstdint>

/** How a cargo packet has travelled since it left its source. */
struct ApCargoJourney {
	uint8_t transfers = 0; ///< Times the cargo was dropped at a station for another vehicle, up to 255.
	uint8_t vehicle_types = 0; ///< Bit per VehicleType that carried the cargo to one of those stations.
	uint8_t passed_signal = 0; ///< Whether the train carrying the cargo has passed a signal since loading it.

	bool operator==(const ApCargoJourney &) const = default;

	/** Note that a vehicle drops the cargo for another one to pick up. */
	void AddTransfer(VehicleType type)
	{
		if (this->transfers < UINT8_MAX) this->transfers++;
		this->vehicle_types |= 1U << type;
		this->passed_signal = 0;
	}

	/** Whether the cargo has been carried by every type of vehicle, the last of which is given. */
	bool UsedEveryVehicleType(VehicleType last) const
	{
		return (this->vehicle_types | 1U << last) == (1U << VEH_COMPANY_END) - 1;
	}
};

#endif /* ARCHIPELAGO_AP_CARGO_H */
