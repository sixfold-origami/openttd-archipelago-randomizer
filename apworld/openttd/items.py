"""The static item registry: every item name this world can ever produce, with stable ids."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, List, Optional

from BaseClasses import Item, ItemClassification

from .data import VEHICLE_TYPES, EngineKey, all_climates
from .infrastructure import INFRA_ITEMS
from .vehicles import CLASS_ITEM_NAMES, role_item_name, role_of

GAME_NAME = "OpenTTD"

# Id blocks. Ids only need to be unique within this game, so small numbers are fine.
CLASS_ITEM_ID_BASE = 1
ROLE_ITEM_ID_BASE = 100
UTILITY_ITEM_ID_BASE = 1_000
SPEED_BOOST_ITEM_ID = 1_100
TRAP_ITEM_ID_BASE = 1_200
STAR_VISIBILITY_ITEM_ID = 1_300
STAR_VISIBILITY = "Progressive Star Visibility"
STAR_VISIBILITY_LEVELS = 3
ENGINE_ITEM_ID_BASE = 10_000  # + vehicle type index * 1000 + local id, for vanilla engines.


@dataclass(frozen=True)
class EffectItem:
    """An item that does something to the game when received, rather than unlocking a vehicle.

    `effect` is sent to the game in slot data and tells it what to do; `weight` is how often the item is
    picked when the pool is padded with utility items.
    """

    name: str
    item_id: int
    effect: Dict[str, object]
    classification: ItemClassification
    weight: int = 0


UTILITY_ITEMS: List[EffectItem] = [
    EffectItem("Cash Injection £50,000", UTILITY_ITEM_ID_BASE + 0, {"type": "cash", "amount": 50_000}, ItemClassification.filler, 4),
    EffectItem("Cash Injection £200,000", UTILITY_ITEM_ID_BASE + 1, {"type": "cash", "amount": 200_000}, ItemClassification.filler, 3),
    EffectItem("Cash Injection £500,000", UTILITY_ITEM_ID_BASE + 2, {"type": "cash", "amount": 500_000}, ItemClassification.filler, 2),
    EffectItem("Loan Reduction £100,000", UTILITY_ITEM_ID_BASE + 3, {"type": "loan_reduction", "amount": 100_000}, ItemClassification.filler, 2),
    EffectItem("Cargo Bonus (2x payment, 60 days)", UTILITY_ITEM_ID_BASE + 4, {"type": "cargo_bonus", "days": 60}, ItemClassification.useful, 1),
    EffectItem("Reliability Boost (90 days)", UTILITY_ITEM_ID_BASE + 5, {"type": "reliability_boost", "days": 90}, ItemClassification.useful, 1),
    EffectItem("Town Growth Boost", UTILITY_ITEM_ID_BASE + 6, {"type": "town_growth"}, ItemClassification.filler, 1),
    EffectItem("Station Rating Boost (30 days)", UTILITY_ITEM_ID_BASE + 7, {"type": "station_boost", "days": 30}, ItemClassification.useful, 1),
]

SPEED_BOOST = EffectItem("Speed Boost", SPEED_BOOST_ITEM_ID, {"type": "speed_boost", "percent": 10}, ItemClassification.useful)

# Keyed by the option that enables each trap.
TRAP_ITEMS: Dict[str, EffectItem] = {
    "trap_breakdown_wave": EffectItem("Breakdown Wave", TRAP_ITEM_ID_BASE + 0, {"type": "breakdown_wave"}, ItemClassification.trap),
    "trap_recession": EffectItem("Recession", TRAP_ITEM_ID_BASE + 1, {"type": "recession"}, ItemClassification.trap),
    "trap_maintenance_surge": EffectItem("Maintenance Surge", TRAP_ITEM_ID_BASE + 2, {"type": "maintenance_surge"}, ItemClassification.trap),
    "trap_signal_failure": EffectItem("Signal Failure", TRAP_ITEM_ID_BASE + 3, {"type": "signal_failure"}, ItemClassification.trap),
    "trap_fuel_shortage": EffectItem("Fuel Shortage", TRAP_ITEM_ID_BASE + 4, {"type": "fuel_shortage", "days": 30}, ItemClassification.trap),
    "trap_bank_loan": EffectItem("Bank Loan Forced", TRAP_ITEM_ID_BASE + 5, {"type": "forced_loan"}, ItemClassification.trap),
    "trap_industry_closure": EffectItem("Industry Closure", TRAP_ITEM_ID_BASE + 6, {"type": "industry_closure"}, ItemClassification.trap),
    "trap_license_revoke": EffectItem("Vehicle License Revoke", TRAP_ITEM_ID_BASE + 7, {"type": "license_revoke", "days": 365}, ItemClassification.trap),
}

EFFECT_ITEMS: List[EffectItem] = UTILITY_ITEMS + [SPEED_BOOST] + list(TRAP_ITEMS.values())
EFFECT_ITEMS_BY_NAME: Dict[str, EffectItem] = {item.name: item for item in EFFECT_ITEMS}


class OpenTTDItem(Item):
    game = GAME_NAME


def _engine_item_id(key: EngineKey) -> int:
    vehicle_type, grfid, local_id = key
    assert grfid == 0, "NewGRF engines need their own id scheme"
    return ENGINE_ITEM_ID_BASE + VEHICLE_TYPES.index(vehicle_type) * 1000 + local_id


def _build_registry() -> Dict[str, int]:
    registry: Dict[str, int] = {}

    def add(name: str, item_id: int) -> None:
        existing = registry.get(name)
        assert existing is None or existing == item_id, f"item {name!r} would get two ids"
        assert item_id not in registry.values() or existing == item_id, f"id {item_id} reused by {name!r}"
        registry[name] = item_id

    for offset, name in enumerate(CLASS_ITEM_NAMES.values()):
        add(name, CLASS_ITEM_ID_BASE + offset)

    roles = set()
    for climate in all_climates():
        for engine in climate.engines:
            add(engine.item_name, _engine_item_id(engine.key))
            if not engine.is_wagon:
                roles.add(role_item_name(role_of(engine, climate)))
    for offset, name in enumerate(sorted(roles)):
        add(name, ROLE_ITEM_ID_BASE + offset)

    for item in EFFECT_ITEMS:
        add(item.name, item.item_id)
    add(STAR_VISIBILITY, STAR_VISIBILITY_ITEM_ID)
    for name, (item_id, _) in INFRA_ITEMS.items():
        add(name, item_id)
    return registry


ITEM_NAME_TO_ID: Dict[str, int] = _build_registry()

ITEM_NAME_GROUPS: Dict[str, set] = {
    "Vehicles": set(CLASS_ITEM_NAMES.values()),
    "Utilities": {item.name for item in UTILITY_ITEMS},
    "Traps": {item.name for item in TRAP_ITEMS.values()},
    "Infrastructure": set(INFRA_ITEMS),
}


def classification_of(name: str) -> ItemClassification:
    effect = EFFECT_ITEMS_BY_NAME.get(name)
    if effect is not None:
        return effect.classification
    if name in INFRA_ITEMS:
        return INFRA_ITEMS[name][1]
    return ItemClassification.progression
