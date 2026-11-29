"""How vehicles are unlocked by items, for each vehicle unlock mode."""

from __future__ import annotations

import random
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from .data import ClimateData, Engine, EngineKey, RAILTYPE_NAMES, all_climates

MODE_PER_CLASS = "progressive_per_class"
MODE_PER_ROLE = "progressive_per_role"
MODE_INDIVIDUAL = "individual"

CLASS_ITEM_NAMES: Dict[str, str] = {
    "train": "Progressive Rail Vehicle",
    "road": "Progressive Road Vehicle",
    "ship": "Progressive Ship",
    "aircraft": "Progressive Aircraft",
}

# An (item name, copies needed) pair: the engine is buildable once the player holds that many copies.
Unlock = Tuple[str, int]


def role_of(engine: Engine, climate: ClimateData) -> str:
    """Name the role an engine fills, which groups it into one progressive chain in per-role mode."""
    if engine.type == "train":
        return f"{RAILTYPE_NAMES.get(engine.railtype or 'RAIL', 'Rail')} Engine"
    if engine.type == "road":
        cargo = _primary_cargo(engine)
        if engine.is_tram:
            return "Passenger Tram" if cargo == "PASS" else f"{climate.cargo_name(cargo)} Tram"
        return "Bus" if cargo == "PASS" else f"{climate.cargo_name(cargo)} Truck"
    if engine.type == "ship":
        cargo = _primary_cargo(engine)
        if cargo == "PASS":
            return "Ferry"
        if cargo == "OIL_":
            return "Tanker"
        return "Cargo Ship"
    if engine.is_helicopter:
        return "Helicopter"
    return "Large Aircraft" if engine.is_large else "Small Aircraft"


def role_item_name(role: str) -> str:
    return f"Progressive {role}"


def _primary_cargo(engine: Engine) -> str:
    """The cargo an engine is best known for, preferring passengers when it can take them."""
    if "PASS" in engine.cargoes:
        return "PASS"
    return min(engine.cargoes) if engine.cargoes else "NONE"


DAYS_PER_YEAR = 365.25


def _ordered(engines: List[Engine], rng: random.Random, shuffle_years: int = 0) -> List[Engine]:
    """Sort engines by introduction date, optionally loosened by up to `shuffle_years` either way.

    With no shuffle, ties are broken at random so equal-date engines vary per seed. With a shuffle, each
    engine sorts as if introduced at a random date within that many years of its real one.
    """
    if shuffle_years <= 0:
        tiebreak = {e.key: rng.random() for e in engines}
        return sorted(engines, key=lambda e: (e.intro_date, tiebreak[e.key]))
    spread = shuffle_years * DAYS_PER_YEAR
    shifted = {e.key: e.intro_date + rng.uniform(-spread, spread) for e in engines}
    return sorted(engines, key=lambda e: shifted[e.key])


@dataclass
class VehicleUnlocks:
    """The complete mapping from items to engines for one seed.

    `chains` lists, for each progressive item, the engines it unlocks in order; the game unlocks the first N
    engines of a chain once it has received N copies of the item.
    """

    mode: str
    climate: ClimateData
    wagons_free: bool
    chains: Dict[str, List[Engine]] = field(default_factory=dict)
    single_items: Dict[str, Engine] = field(default_factory=dict)
    unlock_of: Dict[EngineKey, Unlock] = field(default_factory=dict)

    def item_counts(self) -> Dict[str, int]:
        """How many copies of each vehicle item belong in the pool (before starting items are taken out)."""
        counts = {name: len(chain) for name, chain in self.chains.items()}
        counts.update({name: 1 for name in self.single_items})
        return counts

    def unlock_for(self, engine: Engine) -> Optional[Unlock]:
        """What the player needs to build `engine`, or None when it is always available."""
        return self.unlock_of.get(engine.key)


def build_vehicle_unlocks(mode: str, climate: ClimateData, wagons_free: bool, rng: random.Random,
                          year_shuffle: Optional[Dict[str, int]] = None) -> VehicleUnlocks:
    """Decide which items unlock which engines.

    `year_shuffle` maps a vehicle type (train, road, ship, aircraft) to how many years its chain order may be
    loosened by; it only applies in per-class mode.
    """
    unlocks = VehicleUnlocks(mode, climate, wagons_free)
    engines = [e for e in climate.engines if not e.is_wagon]

    if mode == MODE_PER_CLASS:
        for vehicle_type, item in CLASS_ITEM_NAMES.items():
            shuffle = (year_shuffle or {}).get(vehicle_type, 0)
            chain = _ordered([e for e in engines if e.type == vehicle_type], rng, shuffle)
            if chain:
                unlocks.chains[item] = chain
    elif mode == MODE_PER_ROLE:
        by_role: Dict[str, List[Engine]] = {}
        for engine in engines:
            by_role.setdefault(role_item_name(role_of(engine, climate)), []).append(engine)
        for item, members in sorted(by_role.items()):
            unlocks.chains[item] = _ordered(members, rng)
    elif mode == MODE_INDIVIDUAL:
        for engine in engines:
            unlocks.single_items[engine.item_name] = engine
    else:
        raise ValueError(f"unknown vehicle unlock mode {mode!r}")

    # Wagons are never part of a progressive chain; when they are locked, each one is its own item.
    if not wagons_free:
        for wagon in climate.wagons:
            unlocks.single_items[wagon.item_name] = wagon

    for item, chain in unlocks.chains.items():
        for position, engine in enumerate(chain):
            unlocks.unlock_of[engine.key] = (item, position + 1)
    for item, engine in unlocks.single_items.items():
        unlocks.unlock_of[engine.key] = (item, 1)
    return unlocks


def all_vehicle_item_names() -> List[str]:
    """Every vehicle item name any climate and mode can produce, for the static item registry."""
    names = set(CLASS_ITEM_NAMES.values())
    for climate in all_climates():
        for engine in climate.engines:
            names.add(engine.item_name)
            if not engine.is_wagon:
                names.add(role_item_name(role_of(engine, climate)))
    return sorted(names)
