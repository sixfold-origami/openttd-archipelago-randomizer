"""The static location registry: every location name this world can ever produce, with stable ids."""

from typing import Dict

from .missions import MAX_MISSIONS_PER_TIER, TIERS, mission_location_name

# Mission ids are 1000 * (tier index + 1) + mission number; shop ids start at SHOP_ID_BASE.
SHOP_ID_BASE = 10_000
MAX_SHOP_SLOTS = 2_000
STAR_ID_BASE = 20_000
MAX_STARS = 500
RUIN_ID_BASE = 30_000
MAX_RUINS = 200

# The first slots of the shop are open from the start; each completed mission opens this many more.
SHOP_FREE_SLOTS = 10
SHOP_SLOTS_PER_MISSION = 10


def shop_location_name(number: int) -> str:
    return f"Shop Slot {number}"


def star_location_name(number: int) -> str:
    return f"Star {number}"


def ruin_location_name(number: int) -> str:
    return f"Ruin {number}"


def _build_registry() -> Dict[str, int]:
    registry: Dict[str, int] = {}
    for tier_index, tier in enumerate(TIERS):
        for number in range(1, MAX_MISSIONS_PER_TIER + 1):
            registry[mission_location_name(tier, number)] = 1_000 * (tier_index + 1) + number
    for number in range(1, MAX_SHOP_SLOTS + 1):
        registry[shop_location_name(number)] = SHOP_ID_BASE + number
    for number in range(1, MAX_STARS + 1):
        registry[star_location_name(number)] = STAR_ID_BASE + number
    for number in range(1, MAX_RUINS + 1):
        registry[ruin_location_name(number)] = RUIN_ID_BASE + number
    return registry


LOCATION_NAME_TO_ID: Dict[str, int] = _build_registry()
