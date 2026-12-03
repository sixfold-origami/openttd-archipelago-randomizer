"""How vehicles are unlocked by items, for each vehicle unlock mode."""

from __future__ import annotations

import random
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from .data import ClimateData, Engine, EngineKey, all_climates

MODE_PER_CLASS = "progressive_per_class"
MODE_INDIVIDUAL = "individual"

CLASS_ITEM_NAMES: Dict[str, str] = {
    "train": "Progressive Rail Vehicle",
    "road": "Progressive Road Vehicle",
    "ship": "Progressive Ship",
    "aircraft": "Progressive Aircraft",
}

# An (item name, copies needed) pair: the engine is buildable once the player holds that many copies.
Unlock = Tuple[str, int]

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


def split_into_tiers(engines: List[Engine], tier_count: int) -> List[List[Engine]]:
    """Split an ordered list into `tier_count` consecutive tiers whose sizes differ by at most one.

    The count is capped at the number of engines, so no tier is ever empty.
    """
    count = max(1, min(tier_count, len(engines)))
    return [engines[len(engines) * i // count:len(engines) * (i + 1) // count] for i in range(count)]


@dataclass
class VehicleUnlocks:
    """The complete mapping from items to engines for one seed.

    `chains` lists, for each progressive item, the tiers of engines it unlocks in order; the game unlocks the
    first N tiers of a chain once it has received N copies of the item. Wagons are never locked.
    """

    mode: str
    climate: ClimateData
    chains: Dict[str, List[List[Engine]]] = field(default_factory=dict)
    single_items: Dict[str, Engine] = field(default_factory=dict)
    unlock_of: Dict[EngineKey, Unlock] = field(default_factory=dict)

    def item_counts(self) -> Dict[str, int]:
        """How many copies of each vehicle item belong in the pool (before starting items are taken out)."""
        counts = {name: len(tiers) for name, tiers in self.chains.items()}
        counts.update({name: 1 for name in self.single_items})
        return counts

    def unlock_for(self, engine: Engine) -> Optional[Unlock]:
        """What the player needs to build `engine`, or None when it is always available."""
        return self.unlock_of.get(engine.key)


def build_vehicle_unlocks(mode: str, climate: ClimateData, rng: random.Random,
                          year_shuffle: Optional[Dict[str, int]] = None,
                          tier_counts: Optional[Dict[str, int]] = None) -> VehicleUnlocks:
    """Decide which items unlock which engines.

    `year_shuffle` maps a vehicle type (train, road, ship, aircraft) to how many years its chain order may be
    loosened by, and `tier_counts` to how many copies its progressive item has; both only apply in per-class
    mode. A class without a tier count gets one tier per engine.
    """
    unlocks = VehicleUnlocks(mode, climate)
    engines = [e for e in climate.engines if not e.is_wagon]

    if mode == MODE_PER_CLASS:
        for vehicle_type, item in CLASS_ITEM_NAMES.items():
            members = [e for e in engines if e.type == vehicle_type]
            if not members:
                continue
            chain = _ordered(members, rng, (year_shuffle or {}).get(vehicle_type, 0))
            unlocks.chains[item] = split_into_tiers(chain, (tier_counts or {}).get(vehicle_type, len(chain)))
    elif mode == MODE_INDIVIDUAL:
        for engine in engines:
            unlocks.single_items[engine.item_name] = engine
    else:
        raise ValueError(f"unknown vehicle unlock mode {mode!r}")

    for item, tiers in unlocks.chains.items():
        for position, tier in enumerate(tiers):
            for engine in tier:
                unlocks.unlock_of[engine.key] = (item, position + 1)
    for item, engine in unlocks.single_items.items():
        unlocks.unlock_of[engine.key] = (item, 1)
    return unlocks


def all_vehicle_item_names() -> List[str]:
    """Every vehicle item name any climate and mode can produce, for the static item registry."""
    names = set(CLASS_ITEM_NAMES.values())
    for climate in all_climates():
        for engine in climate.engines:
            if not engine.is_wagon:
                names.add(engine.item_name)
    return sorted(names)
