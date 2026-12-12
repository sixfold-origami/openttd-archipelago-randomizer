"""The packs that vehicles and airports are unlocked in."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional, Tuple

from .data import VEHICLE_TYPES, ClimateData, Engine, EngineKey

CLASS_ITEM_NAMES: Dict[str, str] = {
    "train": "Progressive Rail Vehicle",
    "road": "Progressive Road Vehicle",
    "ship": "Progressive Ship",
    "aircraft": "Progressive Aircraft",
}

# An (item name, copies needed) pair: the engine is buildable once the player holds that many copies.
Unlock = Tuple[str, int]

# The game's airport types that come with each aircraft pack, so that every pack's planes have somewhere to land.
AIRPORT_PACKS: Tuple[Tuple[int, ...], ...] = (
    (0, 2),  # Small Airport, Heliport
    (1, 6),  # City Airport, Helidepot
    (5, 3, 4, 8),  # Commuter Airport, Metropolitan Airport, International Airport, Helistation
    (7,),  # Intercontinental Airport
)


def _train_pack(engine: Engine) -> int:
    """Steam, diesel, electric, monorail, then maglev."""
    by_railtype = {"ELRL": 2, "MONO": 3, "MGLV": 4}
    if engine.railtype in by_railtype:
        return by_railtype[engine.railtype]
    # Toyland names its steam engines Choo-Choo instead of marking them (Steam).
    return 0 if "(Steam)" in engine.name or "Choo-Choo" in engine.name else 1


def _road_pack(engine: Engine) -> int:
    """The three generations of road vehicles, each of which covers every cargo."""
    return 0 if engine.intro_year < 1950 else 1 if engine.intro_year < 1985 else 2


def _ship_pack(engine: Engine) -> int:
    """The two generations of ships, each of which covers every cargo."""
    return 0 if engine.intro_year < 1960 else 1


def _aircraft_pack(engine: Engine) -> int:
    """Propeller planes with the first helicopter, then three generations of jets."""
    # The first large jets appeared before the first helicopter, but they cannot land at the first pack's airports.
    if engine.intro_year < 1960 and not engine.is_large:
        return 0
    return 1 if engine.intro_year < 1979 else 2 if engine.intro_year < 2000 else 3


_PACK_OF: Dict[str, Callable[[Engine], int]] = {
    "train": _train_pack,
    "road": _road_pack,
    "ship": _ship_pack,
    "aircraft": _aircraft_pack,
}


@dataclass
class VehicleUnlocks:
    """The complete mapping from items to vehicles and airports for one climate.

    `chains` lists, for each progressive item, the packs of engines it unlocks in order; the game unlocks the
    first N packs of a chain once it has received N copies of the item. Wagons are never locked.
    """

    climate: ClimateData
    chains: Dict[str, List[List[Engine]]] = field(default_factory=dict)
    airports: Dict[int, Unlock] = field(default_factory=dict)
    unlock_of: Dict[EngineKey, Unlock] = field(default_factory=dict)

    def item_counts(self) -> Dict[str, int]:
        """How many copies of each vehicle item belong in the pool (before starting items are taken out)."""
        return {name: len(packs) for name, packs in self.chains.items()}

    def pack_count(self, vehicle_type: str) -> int:
        """How many packs a vehicle class has."""
        return len(self.chains.get(CLASS_ITEM_NAMES[vehicle_type], []))

    def unlock_for(self, engine: Engine) -> Optional[Unlock]:
        """What the player needs to build `engine`, or None when it is always available."""
        return self.unlock_of.get(engine.key)


def build_vehicle_unlocks(climate: ClimateData) -> VehicleUnlocks:
    """Sort a climate's vehicles and airports into packs.

    Packs that would be empty in this climate are left out, so classes can have fewer packs in some climates.
    """
    unlocks = VehicleUnlocks(climate)
    for vehicle_type in VEHICLE_TYPES:
        item = CLASS_ITEM_NAMES[vehicle_type]
        packs: Dict[int, List[Engine]] = {}
        for engine in sorted(climate.engines_of_type(vehicle_type), key=lambda e: (e.intro_date, e.key)):
            packs.setdefault(_PACK_OF[vehicle_type](engine), []).append(engine)
        if not packs:
            continue
        unlocks.chains[item] = [packs[index] for index in sorted(packs)]
        for copies, pack in enumerate(unlocks.chains[item], start=1):
            for engine in pack:
                unlocks.unlock_of[engine.key] = (item, copies)

    aircraft_packs = unlocks.pack_count("aircraft")
    if aircraft_packs > 0:
        for index, airports in enumerate(AIRPORT_PACKS, start=1):
            for airport in airports:
                # Airports of packs this climate does not have come with its last pack.
                unlocks.airports[airport] = (CLASS_ITEM_NAMES["aircraft"], min(index, aircraft_packs))
    return unlocks
