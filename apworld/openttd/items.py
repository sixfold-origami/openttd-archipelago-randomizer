"""The static item registry: every item name this world can ever produce, with stable ids."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, FrozenSet, List

from BaseClasses import Item, ItemClassification

from .data import VEHICLE_TYPES, EngineKey, all_climates
from .infrastructure import INFRA_ITEMS
from .vehicles import CLASS_ITEM_NAMES

GAME_NAME = "OpenTTD"

# Id blocks. Ids only need to be unique within this game, so small numbers are fine.
CLASS_ITEM_ID_BASE = 1
UTILITY_ITEM_ID_BASE = 1_000
TRAP_ITEM_ID_BASE = 1_200
STAR_VISIBILITY_ITEM_ID = 1_300
STAR_VISIBILITY = "Progressive Star Visibility"
STAR_VISIBILITY_LEVELS = 3
FIGURINE_ITEM_ID = 1_310
FIGURINE = "Miniature Train Figurine"
CARGO_ITEM_ID_BASE = 3_000
ENGINE_ITEM_ID_BASE = 10_000  # + vehicle type index * 1000 + local id, for vanilla engines.


@dataclass(frozen=True)
class EffectItem:
    """An item that does something to the game when received, rather than unlocking something.

    `effect` is sent to the game in slot data and tells it what to do; options can add to it, such as how long
    the effect lasts. `weight` is how often the item is picked when the pool is padded with utility items, or
    the default weight of a trap.
    """

    name: str
    item_id: int
    effect: Dict[str, object]
    classification: ItemClassification
    weight: int = 0


# Effect types that change the receiving company's money or loan, which would be pointless to buy in its own shop.
MONEY_EFFECT_TYPES = frozenset({"cash", "loan_reduction"})

UTILITY_ITEMS: List[EffectItem] = [
    EffectItem("Cash Injection £50,000", UTILITY_ITEM_ID_BASE + 0, {"type": "cash", "amount": 50_000}, ItemClassification.filler, 4),
    EffectItem("Cash Injection £200,000", UTILITY_ITEM_ID_BASE + 1, {"type": "cash", "amount": 200_000}, ItemClassification.filler, 3),
    EffectItem("Cash Injection £500,000", UTILITY_ITEM_ID_BASE + 2, {"type": "cash", "amount": 500_000}, ItemClassification.filler, 2),
    EffectItem("Loan Reduction £100,000", UTILITY_ITEM_ID_BASE + 3, {"type": "loan_reduction", "amount": 100_000}, ItemClassification.filler, 2),
    EffectItem("Reliability Boost (90 days)", UTILITY_ITEM_ID_BASE + 5, {"type": "reliability_boost", "days": 90}, ItemClassification.useful, 1),
    EffectItem("Station Rating Boost (30 days)", UTILITY_ITEM_ID_BASE + 7, {"type": "station_boost", "days": 30}, ItemClassification.useful, 1),
    EffectItem("High Demand Period", UTILITY_ITEM_ID_BASE + 8, {"type": "high_demand"}, ItemClassification.useful, 1),
    EffectItem("Town Development Fund", UTILITY_ITEM_ID_BASE + 9, {"type": "town_fund"}, ItemClassification.filler, 2),
    EffectItem("Civic Honours", UTILITY_ITEM_ID_BASE + 10, {"type": "civic_honours"}, ItemClassification.filler, 1),
    EffectItem("Industry Boost", UTILITY_ITEM_ID_BASE + 11, {"type": "industry_boost"}, ItemClassification.useful, 1),
]

TRAP_ITEMS: List[EffectItem] = [
    EffectItem("Recession", TRAP_ITEM_ID_BASE + 1, {"type": "recession"}, ItemClassification.trap, 3),
    EffectItem("Maintenance Surge", TRAP_ITEM_ID_BASE + 2, {"type": "maintenance_surge"}, ItemClassification.trap, 3),
    EffectItem("Fuel Shortage", TRAP_ITEM_ID_BASE + 4, {"type": "fuel_shortage"}, ItemClassification.trap, 3),
    EffectItem("Breakdown Crisis", TRAP_ITEM_ID_BASE + 8, {"type": "breakdown_crisis"}, ItemClassification.trap, 3),
    EffectItem("Driver Strike", TRAP_ITEM_ID_BASE + 9, {"type": "driver_strike"}, ItemClassification.trap, 2),
    EffectItem("Industry Strike", TRAP_ITEM_ID_BASE + 10, {"type": "industry_strike"}, ItemClassification.trap, 3),
    EffectItem("Product Recall", TRAP_ITEM_ID_BASE + 11, {"type": "product_recall"}, ItemClassification.trap, 2),
    EffectItem("Town Roadworks", TRAP_ITEM_ID_BASE + 12, {"type": "town_roadworks"}, ItemClassification.trap, 3),
    EffectItem("Company Scandal", TRAP_ITEM_ID_BASE + 13, {"type": "company_scandal"}, ItemClassification.trap, 2),
    EffectItem("Wildfire", TRAP_ITEM_ID_BASE + 14, {"type": "wildfire"}, ItemClassification.trap, 3),
    # Disasters are the game's own, by their index in its disaster table.
    EffectItem("Zeppelin Crash", TRAP_ITEM_ID_BASE + 15, {"type": "disaster", "index": 0}, ItemClassification.trap, 1),
    EffectItem("Small UFO", TRAP_ITEM_ID_BASE + 16, {"type": "disaster", "index": 1}, ItemClassification.trap, 1),
    EffectItem("Military Aircraft", TRAP_ITEM_ID_BASE + 17, {"type": "disaster", "index": 2}, ItemClassification.trap, 1),
    EffectItem("Military Helicopter", TRAP_ITEM_ID_BASE + 18, {"type": "disaster", "index": 3}, ItemClassification.trap, 1),
    EffectItem("Large UFO", TRAP_ITEM_ID_BASE + 19, {"type": "disaster", "index": 4}, ItemClassification.trap, 1),
    EffectItem("Small Submarine", TRAP_ITEM_ID_BASE + 20, {"type": "disaster", "index": 5}, ItemClassification.trap, 1),
    EffectItem("Large Submarine", TRAP_ITEM_ID_BASE + 21, {"type": "disaster", "index": 6}, ItemClassification.trap, 1),
    EffectItem("Coal Mine Collapse", TRAP_ITEM_ID_BASE + 22, {"type": "disaster", "index": 7}, ItemClassification.trap, 1),
]

EFFECT_ITEMS: List[EffectItem] = UTILITY_ITEMS + TRAP_ITEMS
EFFECT_ITEMS_BY_NAME: Dict[str, EffectItem] = {item.name: item for item in EFFECT_ITEMS}
MONEY_ITEMS: FrozenSet[str] = frozenset(item.name for item in EFFECT_ITEMS if item.effect["type"] in MONEY_EFFECT_TYPES)


class OpenTTDItem(Item):
    game = GAME_NAME


def _engine_item_id(key: EngineKey) -> int:
    vehicle_type, grfid, local_id = key
    assert grfid == 0, "NewGRF engines need their own id scheme"
    return ENGINE_ITEM_ID_BASE + VEHICLE_TYPES.index(vehicle_type) * 1000 + local_id


def _all_cargo_names() -> List[str]:
    return sorted({cargo.name for climate in all_climates() for cargo in climate.cargoes.values()})


def cargo_item_name(cargo_name: str) -> str:
    """The name of the item that unlocks carrying a cargo."""
    return f"{cargo_name} Transportation Permit"


CARGO_ITEM_NAMES: List[str] = [cargo_item_name(name) for name in _all_cargo_names()]


def _build_registry() -> Dict[str, int]:
    registry: Dict[str, int] = {}

    def add(name: str, item_id: int) -> None:
        existing = registry.get(name)
        assert existing is None or existing == item_id, f"item {name!r} would get two ids"
        assert item_id not in registry.values() or existing == item_id, f"id {item_id} reused by {name!r}"
        registry[name] = item_id

    for offset, name in enumerate(CLASS_ITEM_NAMES.values()):
        add(name, CLASS_ITEM_ID_BASE + offset)

    for climate in all_climates():
        for engine in climate.engines:
            if not engine.is_wagon:
                add(engine.item_name, _engine_item_id(engine.key))

    for offset, name in enumerate(CARGO_ITEM_NAMES):
        add(name, CARGO_ITEM_ID_BASE + offset)

    for item in EFFECT_ITEMS:
        add(item.name, item.item_id)
    add(STAR_VISIBILITY, STAR_VISIBILITY_ITEM_ID)
    add(FIGURINE, FIGURINE_ITEM_ID)
    for name, (item_id, _) in INFRA_ITEMS.items():
        add(name, item_id)
    return registry


ITEM_NAME_TO_ID: Dict[str, int] = _build_registry()

ITEM_NAME_GROUPS: Dict[str, set] = {
    "Vehicle Unlocks": set(CLASS_ITEM_NAMES.values()),
    "Cargo": set(CARGO_ITEM_NAMES),
    "Utilities": {item.name for item in UTILITY_ITEMS},
    "Traps": {item.name for item in TRAP_ITEMS},
    "Infrastructure": set(INFRA_ITEMS),
}


def classification_of(name: str) -> ItemClassification:
    effect = EFFECT_ITEMS_BY_NAME.get(name)
    if effect is not None:
        return effect.classification
    if name in INFRA_ITEMS:
        return INFRA_ITEMS[name][1]
    if name == FIGURINE:
        return ItemClassification.progression_skip_balancing
    return ItemClassification.progression
