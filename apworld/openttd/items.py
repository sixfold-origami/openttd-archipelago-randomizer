"""The static item registry: every item name this world can ever produce, with stable ids."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, List, Optional

from BaseClasses import Item, ItemClassification

from .data import VEHICLE_TYPES, EngineKey, all_climates
from .vehicles import CLASS_ITEM_NAMES, role_item_name, role_of

GAME_NAME = "OpenTTD"

# Id blocks. Ids only need to be unique within this game, so small numbers are fine.
CLASS_ITEM_ID_BASE = 1
ROLE_ITEM_ID_BASE = 100
UTILITY_ITEM_ID_BASE = 1_000
ENGINE_ITEM_ID_BASE = 10_000  # + vehicle type index * 1000 + local id, for vanilla engines.


@dataclass(frozen=True)
class CashItem:
    """A one-off amount of money paid into the company's bank account."""

    name: str
    amount: int


CASH_ITEMS: List[CashItem] = [
    CashItem("Cash Injection £50,000", 50_000),
    CashItem("Cash Injection £200,000", 200_000),
    CashItem("Cash Injection £500,000", 500_000),
]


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

    for offset, cash in enumerate(CASH_ITEMS):
        add(cash.name, UTILITY_ITEM_ID_BASE + offset)
    return registry


ITEM_NAME_TO_ID: Dict[str, int] = _build_registry()

FILLER_ITEM_NAMES: List[str] = [cash.name for cash in CASH_ITEMS]

ITEM_NAME_GROUPS: Dict[str, set] = {
    "Vehicles": set(CLASS_ITEM_NAMES.values()),
    "Cash": set(FILLER_ITEM_NAMES),
}


def cash_item(name: str) -> Optional[CashItem]:
    return next((c for c in CASH_ITEMS if c.name == name), None)


def classification_of(name: str) -> ItemClassification:
    if name in FILLER_ITEM_NAMES:
        return ItemClassification.filler
    return ItemClassification.progression
