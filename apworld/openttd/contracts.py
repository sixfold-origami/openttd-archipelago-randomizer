"""The contracts a seed offers: what kinds there are, what each one needs, and how rounds are drawn."""

from __future__ import annotations

import math
import random
from dataclasses import dataclass
from typing import TYPE_CHECKING, Callable, Dict, FrozenSet, List, Mapping, Sequence, Tuple

from .data import VEHICLE_TYPES, ClimateData
from .vehicles import CLASS_ITEM_NAMES

if TYPE_CHECKING:
    from .rules import Alternative, OpenTTDLogic

MAX_ROUNDS = 6
OFFERS_PER_ROUND = 15
PICKS_PER_ROUND = 5
TIERS_PER_CONTRACT = 3
# Completed tiers, from any round, that open each further round.
TIERS_PER_ROUND_OPENING = 10
# The goal needs as many tiers as would open a round after the last, and one third tier for every so many of those.
GOAL_TIERS_PER_FINAL_TIER = 6
BACKUPS_PER_ROUND = 3
# Offers per round that a map without big towns has no place for, which has to leave some backups for other trouble.
MAX_BIG_TOWN_OFFERS = 2

# How many offers of a round may be about one cargo or one vehicle class, as long as enough other kinds are left.
CATEGORY_LIMITS: Dict[str, int] = {"cargo": 6, "vehicle": 5}

# Times cargo has to be transferred on its way to count for Hot Potato.
HOT_POTATO_TRANSFERS = 6

# Speed a train has to keep up for Shinkansen, in km/h.
SHINKANSEN_SPEED = 150

# Cargoes that come in much smaller amounts than others, with the share of the usual amounts asked for.
CARGO_SCALE: Dict[str, float] = {"VALU": 0.1, "GOLD": 0.1, "DIAM": 0.1, "MAIL": 0.5}

# Share of the usual amounts for cargoes of the original industries, from how much one industry that makes the cargo
# produces at the start compared with a coal mine. Cargoes made from others come out at about what goes in.
VANILLA_CARGO_SCALE: Dict[str, float] = {
    "WOOD": 0.85, "OIL_": 0.8, "GRAI": 0.65, "LVST": 0.65, "IORE": 0.65, "STEL": 0.65, "WHEA": 0.65, "PAPR": 0.85,
    "CORE": 0.65, "FRUT": 0.65, "RUBR": 0.65, "WATR": 0.8, "MAIZ": 0.75, "CTCD": 0.85, "BATT": 0.75, "COLA": 0.8,
    "PLST": 0.95, "BUBL": 0.85, "TOFF": 0.65, "SUGR": 0.75,
}

VEHICLE_NOUNS: Dict[str, str] = {"train": "train", "road": "road vehicle", "ship": "ship", "aircraft": "aircraft"}
STATION_NOUNS: Dict[str, str] = {"train": "train stations", "bus": "bus stations", "truck": "lorry stations",
                                 "dock": "docks", "airport": "airports"}

# What contract names call each vehicle class and station kind, as the game does.
CLASS_WORDS: Dict[str, str] = {"train": "Railroad", "road": "Road", "ship": "Sea", "aircraft": "Air"}
EMPIRE_WORDS: Dict[str, str] = {"train": "Railroad", "bus": "Bus", "truck": "Lorry", "dock": "Sea", "airport": "Air"}

Amounts = Tuple[int, int, int]

# How fast each kind's later tiers grow with Contract Length: running totals grow faster than the game is long,
# because the network keeps growing while it adds to them; rates, holdings and durations grow as fast; percentages
# and small counts stay put.
LENGTH_EXPONENTS: Dict[str, float] = {
    **dict.fromkeys(("courier", "service_from", "service_to", "specialized", "longhaul", "odyssey", "over_river",
                     "through_wood", "shinkansen", "smooth_brained", "puddle_hopper", "across_lake", "rainbow",
                     "michelin_star", "bucket_brigade", "hot_potato", "coast_to_coast", "earthshattering"), 1.5),
    **dict.fromkeys(("opinionated", "empire", "transit_hub", "in_the_black", "big_spender", "household_name",
                     "efficient_service", "beloved", "narcissism", "footgun", "high_five"), 1.0),
    # One route earns no more than its industries produce, however long the game.
    "silk_road": 0.5,
    **dict.fromkeys(("caravan", "good_returns", "boom_town", "vilified"), 0.0),
}

COURIER_AMOUNTS: Amounts = (10, 3_700, 11_000)
SERVICE_AMOUNTS: Amounts = (10, 2_800, 8_300)
SPECIALIZED_AMOUNTS: Dict[str, Amounts] = {
    "train": (10, 2_800, 8_300), "road": (10, 1_100, 3_300), "ship": (10, 2_200, 6_600), "aircraft": (10, 750, 2_200)}
OPINIONATED_AMOUNTS: Dict[str, Amounts] = {
    "train": (3, 15, 40), "road": (5, 30, 75), "ship": (3, 12, 24), "aircraft": (3, 12, 30)}
EMPIRE_AMOUNTS: Dict[str, Amounts] = {
    "train": (3, 12, 24), "bus": (3, 15, 30), "truck": (3, 12, 24), "dock": (2, 8, 15), "airport": (2, 8, 15)}
TRANSIT_HUB_AMOUNTS: Dict[str, Amounts] = {
    "train": (20, 150, 450), "road": (50, 380, 1_100), "ship": (10, 60, 180), "aircraft": (30, 220, 600)}
SILK_ROAD_AMOUNTS: Dict[str, Amounts] = {
    "train": (5_000, 25_000, 60_000), "road": (2_000, 8_000, 20_000), "ship": (5_000, 15_000, 40_000),
    "aircraft": (5_000, 25_000, 60_000)}


@dataclass(frozen=True)
class Contract:
    """One contract that can be offered, with the amount each of its tiers asks for.

    `requires` lists the alternative sets of items that each make the contract possible; an empty set means that
    any starting vehicle will do.
    """

    kind: str
    category: str  # "cargo", "vehicle" or "general".
    amounts: Amounts
    text: str
    requires: Tuple["Alternative", ...] = (frozenset(),)
    cargo: str = ""
    vehicle_type: str = ""
    station: str = ""
    map_dependent: bool = False  # Whether the generated map can turn out not to have what it needs.
    needs_big_town: bool = False  # Whether that is likely, because it takes a town bigger than most at the start.

    @property
    def key(self) -> Tuple[str, str, str, str]:
        """What tells this contract apart from every other one."""
        return (self.kind, self.cargo, self.vehicle_type, self.station)

    def possible_with(self, items: Mapping[str, int]) -> bool:
        return any(all(items.get(name, 0) >= count for name, count in alternative) for alternative in self.requires)

    def to_slot_data(self, item_ids: Mapping[str, int]) -> dict:
        return {"kind": self.kind, "amounts": list(self.amounts), "cargo": self.cargo,
                "vehicle_type": self.vehicle_type, "station": self.station,
                "requires": [[[item_ids[name], count] for name, count in sorted(alternative)]
                             for alternative in self.requires]}


@dataclass
class Round:
    """One round of contracts to choose from."""

    offers: List[Contract]
    backups: List[Contract]
    unlocks_expected: int  # Unlocks beyond the starting items the player should have found before the round is in logic.

    @property
    def requirements(self) -> List[Tuple["Alternative", ...]]:
        """What every offer needs, without repeating requirements that several offers share."""
        return [r for r in dict.fromkeys(offer.requires for offer in self.offers) if frozenset() not in r]


def max_towns_on_map(map_bits_x: int, map_bits_y: int, town_density: int) -> int:
    """A conservative estimate of how many towns the generated map will hold.

    The engine places a density-dependent number of towns per 256x256 area and scales it with map area;
    towns that cannot be placed are dropped, so a safety margin is applied.
    """
    initial_towns_at_256 = (5, 11, 23, 46)
    density = min(max(0, town_density), len(initial_towns_at_256) - 1)
    scaled = initial_towns_at_256[density] * (1 << max(0, map_bits_x + map_bits_y - 16))
    return max(4, int(scaled * 0.6))


def _scaled(amounts: Amounts, cargo: str, firs: bool) -> Amounts:
    """Scale the amounts of a contract about a cargo by how much of that cargo industries produce.

    FIRS sets its own production, so only the rarest cargoes are scaled when `firs` is set.
    """
    factor = CARGO_SCALE.get(cargo, 1.0 if firs else VANILLA_CARGO_SCALE.get(cargo, 1.0))
    first, second, third = (max(1, round(amount * factor)) for amount in amounts)
    return (first, second, third)


def _round_figures(amount: float) -> int:
    """Round an amount to two significant figures, so that it reads as a round number."""
    if amount < 100:
        return round(amount)
    unit = 10 ** (math.floor(math.log10(amount)) - 1)
    return round(amount / unit) * unit


def _lengthened(amounts: Amounts, exponent: float, length: float) -> Amounts:
    """Scale the later tiers of a contract for a game `length` times as long as usual.

    The first tier only shows that the player can do it at all, so it stays as it is.
    """
    if exponent == 0 or length == 1:
        return amounts
    factor = length ** exponent
    first, second, third = amounts
    second = max(first + 1, _round_figures(second * factor))
    third = max(second + 1, _round_figures(third * factor))
    return (first, second, third)


def all_contracts(logic: "OpenTTDLogic", max_towns: int, fund_roads: bool, industries: bool,
                  length: float = 1.0, firs: bool = False) -> List[Contract]:
    """Every contract that can be completed in a seed once all of its items have been found.

    `fund_roads` says whether the player may pay for road works, and `industries` whether the map starts with any.
    `length` is how many times longer than usual the game is meant to take, which raises the later tiers, and `firs`
    says whether FIRS replaces the industries.
    """
    climate: ClimateData = logic.climate
    contracts: List[Contract] = []

    def add(kind: str, category: str, amounts: Amounts, text: str, requires=(frozenset(),), most: int = 0,
            **details) -> None:
        """Add a contract unless nothing makes it possible, capping its amounts at `most` if that is given."""
        if requires:
            amounts = _lengthened(amounts, LENGTH_EXPONENTS[kind], length)
            if most:
                first, second, third = (min(amount, most) for amount in amounts)
                amounts = (first, second, third)
            contracts.append(Contract(kind, category, amounts, text, tuple(requires), **details))

    produced = {label for industry in climate.industries for label in industry.produces}
    accepted = {label for industry in climate.industries for label in industry.accepts}
    for label in sorted(logic.deliverable_cargoes):
        cargo = climate.cargoes[label]
        delivering = logic.deliver_alternatives(label)
        big_town = logic.needs_big_town(label)
        add("courier", "cargo", _scaled(COURIER_AMOUNTS, label, firs), f"{cargo.name} Courier: deliver {{}} {cargo.name}",
            delivering, cargo=label, map_dependent=not cargo.town_produced, needs_big_town=big_town)
        if industries and cargo.is_freight:
            amounts = _scaled(SERVICE_AMOUNTS, label, firs)
            if label in produced:
                add("service_from", "cargo", amounts,
                    f"{cargo.name} Service Request (Pickup): deliver {{}} {cargo.name} from specific industries", delivering, cargo=label,
                    map_dependent=True, needs_big_town=big_town)
            if label in accepted:
                add("service_to", "cargo", amounts, f"{cargo.name} Service Request (Drop-off): deliver {{}} {cargo.name} to specific industries",
                    delivering, cargo=label, map_dependent=True, needs_big_town=big_town)
        for vehicle_type in VEHICLE_TYPES:
            add("specialized", "cargo", _scaled(SPECIALIZED_AMOUNTS[vehicle_type], label, firs),
                f"{cargo.name} Delivery by {CLASS_WORDS[vehicle_type]}: deliver {{}} {cargo.name} by {VEHICLE_NOUNS[vehicle_type]}",
                logic.deliver_alternatives(label, vehicle_type), cargo=label, vehicle_type=vehicle_type,
                map_dependent=not cargo.town_produced, needs_big_town=big_town)

    for vehicle_type in VEHICLE_TYPES:
        usable = logic.usable_alternatives(vehicle_type)
        noun = VEHICLE_NOUNS[vehicle_type]
        plural = noun if noun == "aircraft" else noun + "s"
        add("opinionated", "vehicle", OPINIONATED_AMOUNTS[vehicle_type],
            f"Opinionated about {plural.title()}: have {{}} {plural} running", usable, vehicle_type=vehicle_type)
        add("transit_hub", "vehicle", TRANSIT_HUB_AMOUNTS[vehicle_type],
            f"{CLASS_WORDS[vehicle_type]} Transit Hub: have {{}} {noun} stops at one station in a year", usable, vehicle_type=vehicle_type)
        add("silk_road", "vehicle", SILK_ROAD_AMOUNTS[vehicle_type],
            f"Silk {CLASS_WORDS[vehicle_type]}: earn £{{}} with one {noun} route in a month", usable, vehicle_type=vehicle_type)

    for station, usable in {
        "train": logic.usable_alternatives("train"), "bus": logic.deliver_alternatives("PASS", "road"),
        "truck": logic.usable_alternatives("road", freight=True), "dock": logic.usable_alternatives("ship"),
        "airport": logic.usable_alternatives("aircraft"),
    }.items():
        add("empire", "vehicle", EMPIRE_AMOUNTS[station], f"{EMPIRE_WORDS[station]} Empire: have {{}} {STATION_NOUNS[station]} in service", usable,
            station=station)

    crossing = logic.crossing_alternatives()
    add("odyssey", "vehicle", (10, 280, 830), "Odyssey: have ships travel {} km on canals",
        logic.combine(logic.usable_alternatives("ship"), logic.canal_alternatives()))
    add("over_river", "vehicle", (20, 730, 2_200), "Over the River: have trains travel {} km over bridges or through tunnels",
        logic.combine(logic.usable_alternatives("train"), crossing))
    add("through_wood", "vehicle", (20, 550, 1_700),
        "Through the Wood: have road vehicles travel {} km over bridges or through tunnels",
        logic.combine(logic.usable_alternatives("road"), crossing))
    add("shinkansen", "vehicle", (20, 1_100, 3_300),
        f"Shinkansen: have passenger trains travel {{}} km at {SHINKANSEN_SPEED} km/h or more",
        logic.fast_passenger_train_alternatives(SHINKANSEN_SPEED))

    add("smooth_brained", "vehicle", (10, 1_800, 5_500),
        "Smooth Brained: deliver {} cargo by train without passing a signal", logic.usable_alternatives("train"))
    add("puddle_hopper", "vehicle", (20, 460, 1_400), "Puddle Hopper: make {} short flights",
        logic.usable_alternatives("aircraft"))
    add("across_lake", "vehicle", (10, 180, 550), "Across the Lake: make {} short boat trips",
        logic.usable_alternatives("ship"))
    add("rainbow", "vehicle", (10, 370, 1_100),
        "Rainbow: deliver {} cargo that has travelled by train, road vehicle, ship and aircraft",
        logic.every_vehicle_alternatives())

    add("longhaul", "general", (7_500, 730_000, 2_200_000), "Longhaul: earn {} points by hauling cargo far")
    add("caravan", "general", (2, 5, 10), "Caravan: have {} vehicles on the way from one station to the same next one")
    add("in_the_black", "general", (20_000, 300_000, 900_000), "In the Black: make £{} operating profit in a year")
    add("good_returns", "general", (10, 30, 50), "Good Returns: finish a year with an operating profit margin of {}%")
    add("big_spender", "general", (50_000, 300_000, 1_500_000), "Big Spender: make £{} revenue in a year")
    add("household_name", "general", (3, 15, 30), "Household Name: serve {} towns", most=max_towns)
    add("boom_town", "general", (115, 140, 180), "Boom Town: grow a specific town to {}% of its population",
        map_dependent=True)
    add("efficient_service", "general", (30, 270, 810), "Efficient Service: have a station rated 70% or better for {} days")
    add("beloved", "general", (30, 270, 810), "Beloved: have an excellent rating with a local authority for {} days")
    add("vilified", "general", (1, 2, 3), "Vilified: have {} towns hate you for 6 months each")
    add("michelin_star", "general", (1_000, 90_000, 370_000), "Michelin Star: spend £{} on advertising")
    add("high_five", "general", (1, 3, 8), "High Five: have vehicles pass each other {} times")
    add("bucket_brigade", "general", (20, 3_700, 11_000), "Bucket Brigade: transfer {} units of cargo at stations")
    add("narcissism", "general", (1, 8, 20), "Narcissism: have statues in {} towns", most=max_towns)
    add("hot_potato", "general", (10, 550, 1_700),
        f"Hot Potato: deliver {{}} cargo that was transferred at least {HOT_POTATO_TRANSFERS} times")
    add("coast_to_coast", "general", (10, 920, 2_800), "Coast to Coast: deliver {} cargo across 80% of the map")
    add("earthshattering", "general", (10, 460, 1_400), "Earthshattering: move {} cubic kilometres of earth",
        logic.terraform_alternatives())
    if fund_roads:
        add("footgun", "general", (1, 9, 18), "Footgun: fund road works for {} months in towns where you have road stations",
            logic.usable_alternatives("road"))
    return contracts


def _by_kind(contracts: Sequence[Contract], rng: random.Random) -> List[Contract]:
    """Shuffle contracts so that their kinds take turns, whatever the number of variants each kind has."""
    groups: Dict[str, List[Contract]] = {}
    for contract in contracts:
        groups.setdefault(contract.kind, []).append(contract)
    for group in groups.values():
        rng.shuffle(group)
    kinds = sorted(groups)
    rng.shuffle(kinds)
    return [groups[kind][turn] for turn in range(max(map(len, groups.values()), default=0)) for kind in kinds
            if turn < len(groups[kind])]


def _mixed_order(groups: Sequence[Sequence[str]], rng: random.Random) -> List[str]:
    """Shuffle every group and spread each evenly, so that any start of the order has a fair share of all groups."""
    placed: List[Tuple[float, str]] = []
    for group in groups:
        items = list(group)
        rng.shuffle(items)
        placed.extend(((position + rng.random()) / len(items), item) for position, item in enumerate(items))
    return [item for _, item in sorted(placed)]


def _limit_big_town(contracts: Sequence[Contract], rng: random.Random) -> List[Contract]:
    """Leave out contracts that need a big town beyond the few that a round can have backups for."""
    needing = [c for c in contracts if c.needs_big_town]
    kept = rng.sample(needing, min(len(needing), MAX_BIG_TOWN_OFFERS))
    return [c for c in contracts if not c.needs_big_town or c in kept]


def _draw_offers(available: Sequence[Contract], rounds_left: int, rng: random.Random) -> List[Contract]:
    """Choose the offers of one round, leaving later rounds their share of the general contracts."""
    pools = {category: _by_kind([c for c in available if c.category == category], rng)
             for category in ("cargo", "vehicle", "general")}
    counts = {category: min(limit, len(pools[category])) for category, limit in CATEGORY_LIMITS.items()}
    counts["general"] = min(OFFERS_PER_ROUND - sum(counts.values()), len(pools["general"]) // rounds_left)
    # Going over a limit is better than repeating a contract, and general ones are used up only as a last resort.
    while sum(counts.values()) < OFFERS_PER_ROUND:
        spare = [c for c in ("cargo", "vehicle") if counts[c] < len(pools[c])] or ["general"]
        counts[min(spare, key=lambda c: counts[c] - CATEGORY_LIMITS.get(c, 0))] += 1
    offers = [contract for category, count in counts.items() for contract in pools[category][:count]]
    rng.shuffle(offers)
    return offers


def generate_rounds(rng: random.Random, contracts: Sequence[Contract], round_count: int, starting_items: Mapping[str, int],
                    unlocks: Sequence[Sequence[str]], final_share: float) -> List[Round]:
    """Draw the contracts of every round without offering any contract twice.

    Each round only offers what a growing random selection of the unlocks makes possible, so that no round needs
    more than its share of them. `unlocks` lists every unlock that is not a starting item, once per copy, grouped by
    what it is for; `final_share` is the share of them that the last round may need. The first round needs none.
    """
    order = _mixed_order(unlocks, rng)
    items = dict(starting_items)
    found = 0

    def find_next() -> None:
        nonlocal found
        items[order[found]] = items.get(order[found], 0) + 1
        found += 1

    rounds: List[Round] = []
    used: set = set()
    for index in range(round_count):
        expected = math.floor(len(order) * final_share * index / max(1, round_count - 1))
        while found < expected:
            find_next()
        available = _limit_big_town([c for c in contracts if c.key not in used and c.possible_with(items)], rng)
        # A selection that happens to allow too little is extended until it fills the round.
        while len(available) < OFFERS_PER_ROUND and found < len(order):
            find_next()
            available = _limit_big_town([c for c in contracts if c.key not in used and c.possible_with(items)], rng)
        if len(available) < OFFERS_PER_ROUND:
            raise RuntimeError(f"only {len(available)} contracts are left for round {index + 1}")
        offers = _draw_offers(available, round_count - index, rng)
        used.update(c.key for c in offers)
        rounds.append(Round(offers, [], expected))

    # Backups replace offers the map has no place for, so they must be possible on any map and with any items.
    spare = [c for c in contracts if not c.map_dependent and frozenset() in c.requires]
    for contract_round in rounds:
        offered = {c.key for c in contract_round.offers}
        candidates = [c for c in spare if c.key not in offered]
        rng.shuffle(candidates)
        candidates.sort(key=lambda c: c.key in used)
        contract_round.backups = candidates[:BACKUPS_PER_ROUND]
    return rounds
