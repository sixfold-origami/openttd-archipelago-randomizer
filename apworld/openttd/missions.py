"""Mission kinds, their target amounts per tier, and per-seed mission generation."""

from __future__ import annotations

import random
from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

from .data import VEHICLE_TYPES, ClimateData

TIERS: Tuple[str, ...] = ("easy", "medium", "hard", "extreme")

# Share of the mission count that goes to each tier.
TIER_SHARE: Dict[str, float] = {"easy": 0.30, "medium": 0.35, "hard": 0.25, "extreme": 0.10}

MAX_MISSIONS_PER_TIER = 999

# Cargo town-acceptance effects as exported by the game (CargoSpec::town_acceptance_effect).
TOWN_EFFECT_NONE = 0

# Requirement shapes; see rules.py for what each one demands.
REQ_ANY = "any"                  # Any vehicle that can carry anything.
REQ_CLASS = "class"              # A working vehicle of the given class.
REQ_CARGO = "cargo"              # Any vehicle that can carry the mission's cargo.
REQ_CLASS_CARGO = "class_cargo"  # A vehicle of the given class that can carry the given cargo.
REQ_CLASS_FREIGHT = "class_freight"  # A vehicle of the given class that can carry any freight.
REQ_VEHICLE_CARGO = "vehicle_cargo"  # A vehicle of the mission's class that can carry the mission's cargo.

# How mission descriptions name each vehicle class.
VEHICLE_NOUNS: Dict[str, str] = {"train": "train", "road": "road vehicle", "ship": "ship", "aircraft": "aircraft"}


@dataclass(frozen=True, eq=False)
class MissionKind:
    """A family of missions that share a description and a requirement, differing only in amount (and cargo)."""

    key: str
    text: str
    requirement: Tuple[str, ...]
    amounts: Dict[str, Tuple[int, ...]]
    cargo_filter: Optional[str] = None  # "any", "freight" or "industry_accepted"; None for missions without cargo.
    counts_towns: bool = False


MISSION_KINDS: List[MissionKind] = [
    MissionKind("vehicles", "Have {amount} vehicles running", (REQ_ANY,), {
        "easy": (10, 17, 24, 31, 38), "medium": (45, 52, 59, 66, 73),
        "hard": (80, 87, 94, 101, 108), "extreme": (150, 157, 164, 171, 178)}),
    MissionKind("trains", "Have {amount} trains running", (REQ_CLASS, "train"), {
        "easy": (10, 17, 24, 31, 38), "medium": (45, 52, 59, 66, 73),
        "hard": (80, 87, 94, 101, 108), "extreme": (150, 157, 164, 171, 178)}),
    MissionKind("road_vehicles", "Have {amount} road vehicles running", (REQ_CLASS, "road"), {
        "easy": (10, 17, 24, 31, 38), "medium": (45, 52, 59, 66, 73),
        "hard": (80, 87, 94, 101, 108), "extreme": (150, 157, 164, 171, 178)}),
    MissionKind("ships", "Have {amount} ships running", (REQ_CLASS, "ship"), {
        "medium": (10, 17, 24, 31, 38), "hard": (45, 52, 59, 66, 73), "extreme": (80, 87, 94, 101, 108)}),
    MissionKind("aircraft", "Have {amount} aircraft running", (REQ_CLASS, "aircraft"), {
        "medium": (10, 17, 24, 31, 38), "hard": (45, 52, 59, 66, 73), "extreme": (80, 87, 94, 101, 108)}),
    MissionKind("train_stations", "Have {amount} train stations in service", (REQ_CLASS, "train"), {
        "easy": (2, 5, 10, 18), "medium": (15, 25, 40, 60), "hard": (50, 80, 120), "extreme": (150, 220, 300)}),
    MissionKind("bus_stops", "Have {amount} bus stops in service", (REQ_CLASS_CARGO, "road", "PASS"), {
        "easy": (2, 5, 10, 18), "medium": (15, 25, 40), "hard": (40, 70, 100), "extreme": (120, 180, 250)}),
    MissionKind("truck_stops", "Have {amount} truck stops in service", (REQ_CLASS_FREIGHT, "road"), {
        "easy": (2, 5, 10)}),
    MissionKind("harbours", "Have {amount} docks in service", (REQ_CLASS, "ship"), {
        "medium": (2, 5, 10), "hard": (10, 20, 35), "extreme": (30, 55, 80)}),
    MissionKind("airports", "Have {amount} airports in service", (REQ_CLASS, "aircraft"), {
        "medium": (2, 5, 10), "hard": (8, 15, 25), "extreme": (20, 40, 60)}),
    MissionKind("stations", "Have {amount} stations of any kind in service", (REQ_ANY,), {
        "easy": (3, 8, 15, 25), "medium": (20, 40, 65), "hard": (80, 130, 200), "extreme": (250, 400, 550)}),
    MissionKind("towns_served", "Serve {amount} different towns", (REQ_ANY,), {
        "easy": (2, 3, 5, 8, 12, 18), "medium": (6, 10, 15, 22, 30),
        "hard": (15, 22, 32, 45, 60), "extreme": (40, 60, 80, 100)}, counts_towns=True),
    MissionKind("rail_towns", "Have train stations in {amount} different towns", (REQ_CLASS, "train"), {
        "medium": (4, 6, 9, 13, 18), "hard": (12, 18, 26, 36, 48), "extreme": (35, 55, 75, 100)}, counts_towns=True),
    MissionKind("passengers", "Transport {amount} passengers", (REQ_CARGO,), {
        "easy": (1_000, 3_000, 6_000, 12_000, 25_000, 50_000, 80_000),
        "medium": (50_000, 100_000, 200_000, 400_000, 700_000, 1_200_000),
        "hard": (500_000, 1_000_000, 2_000_000, 4_000_000, 7_000_000),
        "extreme": (5_000_000, 10_000_000, 20_000_000, 40_000_000)}),
    MissionKind("passengers_to_town", "Deliver {amount} passengers to a chosen town", (REQ_CARGO,), {
        "easy": (200, 500, 1_000, 2_000, 3_500, 5_000, 8_000, 12_000),
        "medium": (5_000, 10_000, 20_000, 40_000, 80_000), "hard": (80_000, 180_000, 350_000, 700_000),
        "extreme": (500_000, 1_500_000, 4_000_000)}),
    MissionKind("mail_to_town", "Deliver {amount} bags of mail to a chosen town", (REQ_CARGO,), {
        "easy": (100, 300, 700, 1_500, 3_000, 6_000, 10_000), "medium": (3_000, 8_000, 18_000, 40_000),
        "hard": (40_000, 100_000, 220_000, 500_000)}),
    MissionKind("profit_total", "Earn £{amount} in total", (REQ_ANY,), {
        "easy": (30_000, 80_000, 150_000, 300_000, 600_000, 1_200_000, 2_500_000),
        "medium": (500_000, 1_200_000, 3_000_000, 6_000_000, 12_000_000, 25_000_000),
        "hard": (6_000_000, 15_000_000, 35_000_000, 80_000_000, 160_000_000),
        "extreme": (80_000_000, 180_000_000, 400_000_000, 800_000_000)}),
    MissionKind("profit_month", "Earn £{amount} in a single month", (REQ_ANY,), {
        "easy": (3_000, 8_000, 15_000, 30_000, 60_000, 120_000, 250_000),
        "medium": (80_000, 200_000, 450_000, 900_000, 1_800_000),
        "hard": (500_000, 1_200_000, 2_500_000, 5_000_000, 10_000_000),
        "extreme": (8_000_000, 18_000_000, 40_000_000, 80_000_000)}),
    MissionKind("rating_75_months", "Keep a station rating of 75% or more for {amount} months", (REQ_ANY,), {
        "medium": (4, 7, 12, 18)}),
    MissionKind("rating_90_months", "Keep a station rating of 90% or more for {amount} months", (REQ_ANY,), {
        "hard": (6, 12, 20)}),
    MissionKind("cargo", "Transport {amount} units of {cargo}", (REQ_CARGO,), {
        "easy": (500, 1_000, 2_500, 5_000, 8_000, 12_000, 18_000, 25_000, 40_000, 60_000),
        "medium": (20_000, 40_000, 70_000, 110_000, 160_000),
        "hard": (200_000, 450_000, 900_000, 1_800_000),
        "extreme": (2_000_000, 5_000_000, 10_000_000, 20_000_000)}, cargo_filter="any"),
    MissionKind("cargo_to_station", "Deliver {amount} units of {cargo} to a single station", (REQ_CARGO,), {
        "medium": (6_000, 15_000, 30_000, 55_000), "extreme": (400_000, 1_000_000, 2_500_000, 5_000_000)},
        cargo_filter="any"),
    MissionKind("cargo_to_industry", "Supply {amount} units of {cargo} to a chosen industry", (REQ_CARGO,), {
        "medium": (5_000, 12_000, 25_000, 50_000), "hard": (30_000, 80_000, 180_000, 400_000),
        "extreme": (200_000, 600_000, 1_500_000)}, cargo_filter="industry_accepted"),
    MissionKind("cargo_from_industry", "Transport {amount} units of {cargo} from a chosen industry", (REQ_CARGO,), {
        "medium": (5_000, 12_000, 25_000, 50_000), "hard": (30_000, 100_000, 250_000, 600_000),
        "extreme": (200_000, 600_000, 1_500_000)}, cargo_filter="freight"),
    MissionKind("cargo_by_vehicle", "Transport {amount} units of {cargo} by {vehicle}", (REQ_VEHICLE_CARGO,), {
        "easy": (500, 1_000, 2_500, 5_000, 10_000, 20_000),
        "medium": (15_000, 30_000, 60_000, 100_000),
        "hard": (150_000, 350_000, 700_000, 1_500_000),
        "extreme": (1_500_000, 4_000_000, 8_000_000)}, cargo_filter="any"),
]

MISSION_KINDS_BY_KEY: Dict[str, MissionKind] = {kind.key: kind for kind in MISSION_KINDS}

# Fixed cargo for kinds whose description already names it.
FIXED_CARGO: Dict[str, str] = {"passengers": "PASS", "passengers_to_town": "PASS", "mail_to_town": "MAIL"}


@dataclass(frozen=True)
class Mission:
    """One generated mission, bound to one location."""

    location: str
    tier: str
    kind: str
    amount: int
    cargo: Optional[str]
    text: str
    vehicle_type: Optional[str] = None

    def to_slot_data(self, location_id: int) -> dict:
        return {"location": location_id, "tier": self.tier, "kind": self.kind, "amount": self.amount,
                "cargo": self.cargo, "vehicle_type": self.vehicle_type}


def mission_location_name(tier: str, index: int) -> str:
    return f"{tier.capitalize()} Mission {index}"


def tier_counts(mission_count: int) -> Dict[str, int]:
    """Split the mission count across tiers so the parts add up to the whole, with at least one per tier."""
    counts = {tier: max(1, int(mission_count * TIER_SHARE[tier])) for tier in TIERS}
    remainder = mission_count - sum(counts.values())
    for tier in TIERS:
        if remainder <= 0:
            break
        counts[tier] += 1
        remainder -= 1
    return {tier: min(count, MAX_MISSIONS_PER_TIER) for tier, count in counts.items()}


def max_towns_on_map(map_bits_x: int, map_bits_y: int, town_density: int) -> int:
    """A conservative estimate of how many towns the generated map will hold.

    The engine places a density-dependent number of towns per 256x256 area and scales it with map area;
    towns that cannot be placed are dropped, so a safety margin is applied.
    """
    initial_towns_at_256 = (5, 11, 23, 46)
    density = min(max(0, town_density), len(initial_towns_at_256) - 1)
    scaled = initial_towns_at_256[density] * (1 << max(0, map_bits_x + map_bits_y - 16))
    return max(4, int(scaled * 0.6))


def _cargo_candidates(kind: MissionKind, climate: ClimateData) -> List[str]:
    if kind.key in FIXED_CARGO:
        return [FIXED_CARGO[kind.key]]
    cargoes = list(climate.cargoes.values())
    if kind.cargo_filter == "freight":
        return [c.label for c in cargoes if c.is_freight]
    if kind.cargo_filter == "industry_accepted":
        return [c.label for c in cargoes if c.is_freight and c.town_effect == TOWN_EFFECT_NONE]
    return [c.label for c in cargoes]


def describe(kind: MissionKind, amount: int, cargo: Optional[str], climate: ClimateData,
             vehicle_type: Optional[str] = None) -> str:
    return kind.text.format(amount=f"{amount:,}", cargo=climate.cargo_name(cargo) if cargo else "",
                            vehicle=VEHICLE_NOUNS.get(vehicle_type or "", ""))


def generate_missions(
    rng: random.Random,
    climate: ClimateData,
    mission_count: int,
    max_towns: int,
    is_feasible,
) -> List[Mission]:
    """Draw missions for every tier.

    `is_feasible(kind, cargo, vehicle_type)` filters out missions that no vehicle in this seed could ever
    complete.
    """
    missions: List[Mission] = []
    for tier, count in tier_counts(mission_count).items():
        candidates: List[Tuple[MissionKind, int, Optional[str], Optional[str]]] = []
        for kind in MISSION_KINDS:
            for amount in kind.amounts.get(tier, ()):
                if kind.counts_towns:
                    amount = min(amount, max_towns)
                if kind.cargo_filter is None and kind.key not in FIXED_CARGO:
                    if is_feasible(kind, None):
                        candidates.append((kind, amount, None, None))
                    continue
                if kind.requirement[0] == REQ_VEHICLE_CARGO:
                    # The class is picked first so that classes carrying many cargoes do not crowd out the rest.
                    by_class = {t: [c for c in _cargo_candidates(kind, climate) if is_feasible(kind, c, t)]
                                for t in VEHICLE_TYPES}
                    classes = [t for t, cargoes in by_class.items() if cargoes]
                    if classes:
                        vehicle_type = rng.choice(classes)
                        candidates.append((kind, amount, rng.choice(by_class[vehicle_type]), vehicle_type))
                    continue
                cargoes = [c for c in _cargo_candidates(kind, climate) if is_feasible(kind, c)]
                if cargoes:
                    candidates.append((kind, amount, rng.choice(cargoes), None))

        # Drop duplicates that town clamping can create.
        candidates = list(dict.fromkeys(candidates))
        if not candidates:
            raise RuntimeError(f"no feasible {tier} missions")

        chosen: List[Tuple[MissionKind, int, Optional[str], Optional[str]]] = []
        while len(chosen) < count:
            batch = list(candidates)
            rng.shuffle(batch)
            chosen.extend(batch)
        chosen = chosen[:count]
        chosen.sort(key=lambda c: (MISSION_KINDS.index(c[0]), c[1]))

        for index, (kind, amount, cargo, vehicle_type) in enumerate(chosen, start=1):
            missions.append(Mission(mission_location_name(tier, index), tier, kind.key, amount, cargo,
                                    describe(kind, amount, cargo, climate, vehicle_type), vehicle_type))
    return missions
