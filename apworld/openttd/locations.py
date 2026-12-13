"""The static location registry: every location name this world can ever produce, with stable ids."""

from typing import Dict

from .contracts import MAX_ROUNDS, PICKS_PER_ROUND, TIERS_PER_CONTRACT

# Contract ids are 1000 * round + 10 * contract + tier; shop ids start at SHOP_ID_BASE.
SHOP_ID_BASE = 10_000
MAX_SHOP_SLOTS = 2_000
STAR_ID_BASE = 20_000
MAX_STARS = 500
RUIN_ID_BASE = 30_000
MAX_RUINS = 200


def contract_location_name(round_number: int, contract: int, tier: int) -> str:
    """The check for one tier of one of the contracts accepted in a round, numbered from 1 in the order accepted."""
    return f"Round {round_number} Contract {contract} Tier {tier}"


def shop_location_name(number: int) -> str:
    return f"Shop Slot {number}"


def star_location_name(number: int) -> str:
    return f"Star {number}"


def ruin_location_name(number: int) -> str:
    return f"Ruin {number}"


def _build_registry() -> Dict[str, int]:
    registry: Dict[str, int] = {}
    for round_number in range(1, MAX_ROUNDS + 1):
        for contract in range(1, PICKS_PER_ROUND + 1):
            for tier in range(1, TIERS_PER_CONTRACT + 1):
                registry[contract_location_name(round_number, contract, tier)] = 1_000 * round_number + 10 * contract + tier
    for number in range(1, MAX_SHOP_SLOTS + 1):
        registry[shop_location_name(number)] = SHOP_ID_BASE + number
    for number in range(1, MAX_STARS + 1):
        registry[star_location_name(number)] = STAR_ID_BASE + number
    for number in range(1, MAX_RUINS + 1):
        registry[ruin_location_name(number)] = RUIN_ID_BASE + number
    return registry


LOCATION_NAME_TO_ID: Dict[str, int] = _build_registry()
