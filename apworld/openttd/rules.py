"""Access rules, derived from exactly which items make which engines buildable."""

from __future__ import annotations

from typing import TYPE_CHECKING, Callable, Dict, FrozenSet, List, Optional, Tuple

from BaseClasses import CollectionState

from .data import WAGON_COMPATIBLE_LOCO_RAILTYPES, Engine, VEHICLE_TYPES
from .missions import (MISSION_KINDS_BY_KEY, REQ_ANY, REQ_CARGO, REQ_CLASS, REQ_CLASS_CARGO, REQ_CLASS_FREIGHT,
                       TIERS, MissionKind)
from .infrastructure import BRIDGE_ITEM, SIGNAL_ITEM, TERRAFORM_ITEM, TUNNEL_ITEM, InfraPlan
from .vehicles import VehicleUnlocks

if TYPE_CHECKING:
    from . import OpenTTDWorld

# Share of all vehicle unlocks the player should hold before a tier's missions are expected of them.
TIER_FLEET_SHARE: Dict[str, float] = {"easy": 0.0, "medium": 0.15, "hard": 0.35, "extreme": 0.55}

# One alternative way of meeting a requirement: every listed item at the given count.
Alternative = FrozenSet[Tuple[str, int]]
Rule = Callable[[CollectionState], bool]


def tier_done_item(tier: str) -> str:
    return f"{tier.capitalize()} Mission Completed"


ALL_TIER_DONE_ITEMS: Tuple[str, ...] = tuple(tier_done_item(t) for t in TIERS)


def _merge(*parts: Dict[str, int]) -> Dict[str, int]:
    merged: Dict[str, int] = {}
    for part in parts:
        for item, count in part.items():
            merged[item] = max(merged.get(item, 0), count)
    return merged


def _prune(alternatives: List[Dict[str, int]]) -> List[Alternative]:
    """Remove alternatives that demand at least as much as some other alternative."""
    unique = {frozenset(a.items()) for a in alternatives}
    ordered = sorted(unique, key=lambda a: (len(a), sorted(a)))
    kept: List[Alternative] = []
    for alt in ordered:
        needs = dict(alt)
        dominated = any(all(needs.get(item, 0) >= count for item, count in other) for other in kept)
        if not dominated:
            kept.append(alt)
    return kept


class OpenTTDLogic:
    """Computes what the player must hold to use vehicles for a purpose, given one seed's unlocks."""

    def __init__(self, player: int, unlocks: VehicleUnlocks, infra: InfraPlan):
        self.player = player
        self.unlocks = unlocks
        self.infra = infra
        self.climate = unlocks.climate

        # Item names whose copies count toward the fleet size, overall and per vehicle class.
        self.class_items: Dict[str, List[str]] = {t: [] for t in VEHICLE_TYPES}
        self.class_sizes: Dict[str, int] = {t: 0 for t in VEHICLE_TYPES}
        for engine in self.climate.engines:
            if engine.is_wagon:
                continue
            unlock = unlocks.unlock_for(engine)
            if unlock is None:
                continue
            if unlock[0] not in self.class_items[engine.type]:
                self.class_items[engine.type].append(unlock[0])
            self.class_sizes[engine.type] += 1
        self.fleet_items: List[str] = [i for t in VEHICLE_TYPES for i in self.class_items[t]]
        self.fleet_size = sum(self.class_sizes.values())
        self._carry_cache: Dict[Tuple[str, Optional[str]], Tuple[Alternative, ...]] = {}
        self._freight_cache: Dict[str, Tuple[Alternative, ...]] = {}

    def _needs(self, engine: Engine) -> Dict[str, int]:
        """What it takes to buy an engine and have somewhere to run it, apart from airports."""
        unlock = self.unlocks.unlock_for(engine)
        needs = {} if unlock is None else {unlock[0]: unlock[1]}
        if engine.type == "train":
            needs = _merge(needs, self.infra.track_items(engine.railtype))
        elif engine.type == "road":
            needs = _merge(needs, self.infra.road_items(engine.is_tram))
        return needs

    def carry_alternatives(self, vehicle_type: str, cargo: Optional[str]) -> Tuple[Alternative, ...]:
        """Ways to obtain a working vehicle of `vehicle_type` that carries `cargo` (any cargo when None)."""
        key = (vehicle_type, cargo)
        if key not in self._carry_cache:
            self._carry_cache[key] = self._compute_carry_alternatives(vehicle_type, cargo)
        return self._carry_cache[key]

    def _compute_carry_alternatives(self, vehicle_type: str, cargo: Optional[str]) -> Tuple[Alternative, ...]:

        def holds(engine: Engine) -> bool:
            return engine.capacity > 0 and (engine.carries(cargo) if cargo is not None else bool(engine.cargoes))

        alternatives: List[Dict[str, int]] = []
        engines = [e for e in self.climate.engines if e.type == vehicle_type]
        if vehicle_type == "aircraft":
            for e in engines:
                if not holds(e):
                    continue
                airports = self.infra.airports_for(e.is_helicopter, e.is_large)
                if airports is None:
                    alternatives.append(self._needs(e))
                else:
                    alternatives.extend(_merge(self._needs(e), {airport: 1}) for airport in airports)
        elif vehicle_type != "train":
            alternatives = [self._needs(e) for e in engines if holds(e)]
        else:
            locos = [e for e in engines if e.is_locomotive]
            wagons = [e for e in engines if e.is_wagon and holds(e)]
            for loco in locos:
                if holds(loco):
                    alternatives.append(self._needs(loco))
                for wagon in wagons:
                    if loco.railtype in WAGON_COMPATIBLE_LOCO_RAILTYPES.get(wagon.railtype or "RAIL", frozenset()):
                        alternatives.append(_merge(self._needs(loco), self._needs(wagon)))
        return tuple(_prune(alternatives))

    def engine_alternatives(self, vehicle_type: str) -> List[Alternative]:
        """What each engine of a class needs on its own, without pruning, so that every engine stays a choice."""
        alternatives: List[Alternative] = []
        for engine in self.climate.engines:
            if engine.type != vehicle_type or engine.is_wagon:
                continue
            needs = self._needs(engine)
            if vehicle_type == "aircraft":
                airports = self.infra.airports_for(engine.is_helicopter, engine.is_large)
                if airports is not None:
                    alternatives.extend(frozenset(_merge(needs, {airport: 1}).items()) for airport in airports)
                    continue
            alternatives.append(frozenset(needs.items()))
        return alternatives

    def freight_alternatives(self, vehicle_type: str) -> Tuple[Alternative, ...]:
        """Ways to obtain a working vehicle of `vehicle_type` that carries some freight."""
        if vehicle_type not in self._freight_cache:
            alts: List[Dict[str, int]] = []
            for cargo in self.climate.cargoes.values():
                if cargo.is_freight:
                    alts.extend(dict(a) for a in self.carry_alternatives(vehicle_type, cargo.label))
            self._freight_cache[vehicle_type] = tuple(_prune(alts))
        return self._freight_cache[vehicle_type]

    def requirement_alternatives(self, requirement: Tuple[str, ...], cargo: Optional[str]) -> Tuple[Alternative, ...]:
        shape = requirement[0]
        if shape == REQ_ANY:
            alts = [dict(a) for t in VEHICLE_TYPES for a in self.carry_alternatives(t, None)]
        elif shape == REQ_CLASS:
            alts = [dict(a) for a in self.carry_alternatives(requirement[1], None)]
        elif shape == REQ_CARGO:
            alts = [dict(a) for t in VEHICLE_TYPES for a in self.carry_alternatives(t, cargo)]
        elif shape == REQ_CLASS_CARGO:
            alts = [dict(a) for a in self.carry_alternatives(requirement[1], requirement[2])]
        elif shape == REQ_CLASS_FREIGHT:
            alts = [dict(a) for a in self.freight_alternatives(requirement[1])]
        else:
            raise ValueError(f"unknown requirement {requirement!r}")
        return tuple(_prune(alts))

    def is_feasible(self, kind: MissionKind, cargo: Optional[str]) -> bool:
        return bool(self.requirement_alternatives(kind.requirement, cargo))

    def alternatives_rule(self, alternatives: Tuple[Alternative, ...]) -> Rule:
        player = self.player
        if any(len(a) == 0 for a in alternatives):
            return lambda state: True
        alt_dicts = [dict(a) for a in alternatives]
        return lambda state: any(state.has_all_counts(alt, player) for alt in alt_dicts)

    def fleet_rule(self, share: float, vehicle_type: Optional[str] = None) -> Optional[Rule]:
        """Require a share of the vehicle unlocks, overall or within one vehicle class."""
        items = self.fleet_items if vehicle_type is None else self.class_items[vehicle_type]
        size = self.fleet_size if vehicle_type is None else self.class_sizes[vehicle_type]
        needed = int(size * share)
        if needed <= 0 or not items:
            return None
        player = self.player
        return lambda state: state.has_from_list(items, player, needed)


def all_of(*rules: Optional[Rule]) -> Rule:
    active = [r for r in rules if r is not None]
    if not active:
        return lambda state: True
    if len(active) == 1:
        return active[0]
    return lambda state: all(r(state) for r in active)


def crossing_rule(world: "OpenTTDWorld") -> Optional[Rule]:
    """A way across rivers and valleys: any bridge or a tunnel, whichever of them is locked."""
    infra, player = world.logic.infra, world.player
    if infra.bridges and infra.tunnels:
        return lambda state: state.has(BRIDGE_ITEM, player) or state.has(TUNNEL_ITEM, player)
    if infra.bridges:
        return lambda state: state.has(BRIDGE_ITEM, player)
    if infra.tunnels:
        return lambda state: state.has(TUNNEL_ITEM, player)
    return None


def terraform_rule(world: "OpenTTDWorld") -> Optional[Rule]:
    if not world.logic.infra.terraform:
        return None
    player = world.player
    return lambda state: state.has(TERRAFORM_ITEM, player)


def signal_rule(world: "OpenTTDWorld") -> Optional[Rule]:
    if not world.logic.infra.signals:
        return None
    player = world.player
    return lambda state: state.has(SIGNAL_ITEM, player)


def tier_gate_rule(world: "OpenTTDWorld", tier: str) -> Optional[Rule]:
    """The player must complete some missions of the previous tier before this tier opens in game."""
    index = TIERS.index(tier)
    if index == 0:
        return None
    needed = world.tier_gate_count(TIERS[index - 1])
    if needed <= 0:
        return None
    item, player = tier_done_item(TIERS[index - 1]), world.player
    return lambda state: state.has(item, player, needed)


def missions_done_rule(player: int, count: int) -> Optional[Rule]:
    if count <= 0:
        return None
    return lambda state: state.has_from_list(ALL_TIER_DONE_ITEMS, player, count)


def mission_rule(world: "OpenTTDWorld", tier: str, kind_key: str, cargo: Optional[str]) -> Rule:
    logic = world.logic
    kind = MISSION_KINDS_BY_KEY[kind_key]
    share = TIER_FLEET_SHARE[tier]
    class_rule = None
    if kind.requirement[0] in (REQ_CLASS, REQ_CLASS_CARGO, REQ_CLASS_FREIGHT):
        class_rule = logic.fleet_rule(share, kind.requirement[1])
    tier_index = TIERS.index(tier)
    trains = kind.requirement[0] == REQ_CLASS and kind.requirement[1] == "train"
    return all_of(
        logic.alternatives_rule(logic.requirement_alternatives(kind.requirement, cargo)),
        logic.fleet_rule(share),
        class_rule,
        tier_gate_rule(world, tier),
        signal_rule(world) if trains and tier_index >= 1 else None,
        crossing_rule(world) if tier_index >= 2 else None,
        terraform_rule(world) if tier_index >= 3 else None,
    )


def shop_rule(world: "OpenTTDWorld", index: int, slot_count: int) -> Rule:
    """Shop slot `index` (cheapest first) needs enough completed missions to be visible and a fleet to afford it."""
    logic = world.logic
    share = TIER_FLEET_SHARE["extreme"] * index / max(1, slot_count)
    return all_of(
        logic.alternatives_rule(logic.requirement_alternatives((REQ_ANY,), None)),
        logic.fleet_rule(share),
        missions_done_rule(world.player, world.shop_missions_needed(index)),
    )


def victory_rule(world: "OpenTTDWorld") -> Rule:
    logic = world.logic
    return all_of(
        logic.alternatives_rule(logic.requirement_alternatives((REQ_ANY,), None)),
        logic.fleet_rule(TIER_FLEET_SHARE["extreme"]),
        tier_gate_rule(world, "extreme"),
        missions_done_rule(world.player, world.win_missions_needed()),
        crossing_rule(world),
        terraform_rule(world),
    )
