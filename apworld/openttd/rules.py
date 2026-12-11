"""Access rules, derived from exactly which items make which engines buildable."""

from __future__ import annotations

from typing import TYPE_CHECKING, Callable, Dict, FrozenSet, List, Optional, Tuple

from BaseClasses import CollectionState

from .data import WAGON_COMPATIBLE_LOCO_RAILTYPES, Engine, VEHICLE_TYPES
from .missions import (MISSION_KINDS_BY_KEY, REQ_ANY, REQ_CARGO, REQ_CLASS, REQ_CLASS_CARGO, REQ_CLASS_FREIGHT,
                       REQ_VEHICLE_CARGO, TIERS, MissionKind)
from .items import FIGURINE
from .infrastructure import BRIDGE_ITEM, CANAL_ITEM, SIGNAL_ITEM, TERRAFORM_ITEM, TUNNEL_ITEM, InfraPlan
from .vehicles import VehicleUnlocks

if TYPE_CHECKING:
    from . import OpenTTDWorld

# Infrastructure whose expectation only applies to missions for one vehicle class, by that class.
CLASS_INFRA: Dict[str, str] = {"signals": "train", "canals": "ship"}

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


def resolve_requirement(kind: MissionKind, cargo: Optional[str], vehicle_type: Optional[str]) -> Tuple[str, ...]:
    """A mission's requirement with the vehicle class and cargo filled in for kinds that take them per mission."""
    if kind.requirement[0] == REQ_VEHICLE_CARGO:
        return (REQ_CLASS_CARGO, vehicle_type or "", cargo or "")
    return kind.requirement


def deliverable_event(cargo_name: str) -> str:
    """The event item that stands for being able to produce and carry a cargo."""
    return f"Can Deliver {cargo_name}"


class OpenTTDLogic:
    """Computes what the player must hold to use vehicles for a purpose, given one seed's unlocks.

    A cargo counts as deliverable once a vehicle can carry it and something produces it: towns and primary
    industries always do, and processing industries do once one of their inputs is deliverable. With
    cargosanity, carrying a cargo also needs that cargo's item.
    """

    def __init__(self, player: int, unlocks: VehicleUnlocks, infra: InfraPlan, cargosanity: bool = False):
        self.player = player
        self.unlocks = unlocks
        self.infra = infra
        self.climate = unlocks.climate
        self.cargosanity = cargosanity

        # Item names whose copies count toward the fleet size, overall and per vehicle class.
        self.class_items: Dict[str, List[str]] = {t: [] for t in VEHICLE_TYPES}
        for engine in self.climate.engines:
            if engine.is_wagon:
                continue
            unlock = unlocks.unlock_for(engine)
            if unlock is not None and unlock[0] not in self.class_items[engine.type]:
                self.class_items[engine.type].append(unlock[0])
        copies = unlocks.item_counts()
        self.class_sizes: Dict[str, int] = {t: sum(copies[i] for i in self.class_items[t]) for t in VEHICLE_TYPES}
        self.fleet_items: List[str] = [i for t in VEHICLE_TYPES for i in self.class_items[t]]
        self.fleet_size = sum(self.class_sizes.values())
        self._vehicle_cache: Dict[Tuple[str, str], Tuple[Alternative, ...]] = {}

        # Cargoes produced without help, and for the others, the inputs any of which lets them be produced.
        self.primary_cargoes: FrozenSet[str] = frozenset(
            {c.label for c in self.climate.cargoes.values() if c.town_produced}
            | {label for ind in self.climate.industries if not ind.processing for label in ind.produces})
        self.cargo_inputs: Dict[str, FrozenSet[str]] = {}
        for ind in self.climate.industries:
            if ind.processing:
                for label in ind.produces:
                    self.cargo_inputs[label] = self.cargo_inputs.get(label, frozenset()) | ind.accepts
        self.deliverable_cargoes: FrozenSet[str] = self._static_deliverable()

    def _static_deliverable(self) -> FrozenSet[str]:
        """Cargoes that can be delivered once every item has been found."""
        carriable = {label for label in self.climate.cargoes
                     if any(self.vehicle_alternatives(t, label) for t in VEHICLE_TYPES)}
        deliverable = set(self.primary_cargoes & carriable)
        changed = True
        while changed:
            changed = False
            for label, inputs in self.cargo_inputs.items():
                if label in carriable and label not in deliverable and inputs & deliverable:
                    deliverable.add(label)
                    changed = True
        return frozenset(deliverable)

    def cargo_item(self, label: str) -> str:
        return self.climate.cargo_name(label)

    def _needs(self, engine: Engine) -> Dict[str, int]:
        """What it takes to buy an engine and have somewhere to run it, apart from airports."""
        unlock = self.unlocks.unlock_for(engine)
        needs = {} if unlock is None else {unlock[0]: unlock[1]}
        if engine.type == "train":
            needs = _merge(needs, self.infra.track_items(engine.railtype))
        elif engine.type == "road":
            needs = _merge(needs, self.infra.road_items(engine.is_tram))
        return needs

    def vehicle_alternatives(self, vehicle_type: str, cargo: str) -> Tuple[Alternative, ...]:
        """Ways to obtain a working vehicle of `vehicle_type` that carries `cargo`, ignoring cargo items."""
        key = (vehicle_type, cargo)
        if key not in self._vehicle_cache:
            self._vehicle_cache[key] = self._compute_vehicle_alternatives(vehicle_type, cargo)
        return self._vehicle_cache[key]

    def _compute_vehicle_alternatives(self, vehicle_type: str, cargo: str) -> Tuple[Alternative, ...]:
        alternatives: List[Dict[str, int]] = []
        engines = [e for e in self.climate.engines if e.type == vehicle_type]
        if vehicle_type == "aircraft":
            for e in engines:
                if not e.carries(cargo):
                    continue
                airports = self.infra.airports_for(e.is_helicopter, e.is_large)
                if airports is None:
                    alternatives.append(self._needs(e))
                else:
                    alternatives.extend(_merge(self._needs(e), {airport: 1}) for airport in airports)
        elif vehicle_type != "train":
            alternatives = [self._needs(e) for e in engines if e.carries(cargo)]
        else:
            locos = [e for e in engines if e.is_locomotive]
            wagons = [e for e in engines if e.is_wagon and e.carries(cargo)]
            for loco in locos:
                if loco.carries(cargo):
                    alternatives.append(self._needs(loco))
                for wagon in wagons:
                    if loco.railtype in WAGON_COMPATIBLE_LOCO_RAILTYPES.get(wagon.railtype or "RAIL", frozenset()):
                        alternatives.append(_merge(self._needs(loco), self._needs(wagon)))
        return tuple(_prune(alternatives))

    def carry_alternatives(self, vehicle_type: str, cargo: str) -> Tuple[Alternative, ...]:
        """Ways to carry `cargo` with a vehicle of `vehicle_type`, including the cargo item under cargosanity."""
        alternatives = self.vehicle_alternatives(vehicle_type, cargo)
        if not self.cargosanity:
            return alternatives
        item = self.cargo_item(cargo)
        return tuple(frozenset(_merge(dict(a), {item: 1}).items()) for a in alternatives)

    def starter_alternatives(self, vehicle_type: str) -> Tuple[Alternative, ...]:
        """Ways to start carrying something with a vehicle of `vehicle_type`, without needing any other cargo."""
        alts = [dict(a) for label in sorted(self.primary_cargoes & self.deliverable_cargoes)
                for a in self.carry_alternatives(vehicle_type, label)]
        return tuple(_prune(alts))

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

    def produced_rule(self, cargo: str) -> Optional[Rule]:
        """What it takes for something to produce `cargo`, or None when it is produced without help."""
        if cargo in self.primary_cargoes:
            return None
        events = [deliverable_event(self.climate.cargo_name(i)) for i in sorted(self.cargo_inputs.get(cargo, ()))
                  if i in self.deliverable_cargoes]
        player = self.player
        return lambda state: state.has_any(events, player)

    def deliverable_rule(self, cargo: str) -> Rule:
        """The rule of the event that marks `cargo` as deliverable."""
        carry = [dict(a) for t in VEHICLE_TYPES for a in self.carry_alternatives(t, cargo)]
        return all_of(self.alternatives_rule(tuple(_prune(carry))), self.produced_rule(cargo))

    def _cargo_candidates(self, requirement: Tuple[str, ...], cargo: Optional[str]) -> List[str]:
        """The deliverable cargoes that could satisfy a requirement."""
        shape = requirement[0]
        if shape == REQ_CARGO:
            return [cargo] if cargo in self.deliverable_cargoes else []
        if shape == REQ_CLASS_CARGO:
            return [requirement[2]] if requirement[2] in self.deliverable_cargoes else []
        labels = sorted(self.deliverable_cargoes)
        if shape == REQ_CLASS_FREIGHT:
            labels = [label for label in labels if self.climate.cargoes[label].is_freight]
        return labels

    def is_feasible(self, kind: MissionKind, cargo: Optional[str], vehicle_type: Optional[str] = None) -> bool:
        requirement = resolve_requirement(kind, cargo, vehicle_type)
        candidates = self._cargo_candidates(requirement, cargo)
        if requirement[0] in (REQ_ANY, REQ_CARGO):
            return bool(candidates)
        return any(self.vehicle_alternatives(requirement[1], label) for label in candidates)

    def requirement_rule(self, requirement: Tuple[str, ...], cargo: Optional[str]) -> Rule:
        """What it takes to work on a mission with this requirement."""
        player = self.player
        candidates = self._cargo_candidates(requirement, cargo)
        if requirement[0] in (REQ_ANY, REQ_CARGO):
            events = [deliverable_event(self.climate.cargo_name(label)) for label in candidates]
            return lambda state: state.has_any(events, player)

        # A vehicle of the class must carry a cargo that is produced; cargoes produced without help pool together.
        vehicle_type = requirement[1]
        primary = [dict(a) for label in candidates if label in self.primary_cargoes
                   for a in self.carry_alternatives(vehicle_type, label)]
        options: List[Rule] = []
        if primary:
            options.append(self.alternatives_rule(tuple(_prune(primary))))
        for label in candidates:
            if label not in self.primary_cargoes and self.vehicle_alternatives(vehicle_type, label):
                options.append(all_of(self.alternatives_rule(self.carry_alternatives(vehicle_type, label)),
                                      self.produced_rule(label)))
        if not options:
            return lambda state: False
        return lambda state: any(option(state) for option in options)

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


def canal_rule(world: "OpenTTDWorld") -> Optional[Rule]:
    if not world.logic.infra.canals:
        return None
    player = world.player
    return lambda state: state.has(CANAL_ITEM, player)


INFRA_RULES: Dict[str, Callable[["OpenTTDWorld"], Optional[Rule]]] = {
    "signals": signal_rule, "crossings": crossing_rule, "terraform": terraform_rule, "canals": canal_rule,
}


def infra_expectation_rules(world: "OpenTTDWorld", tier_index: int, vehicle_type: Optional[str]) -> List[Optional[Rule]]:
    """The infrastructure a mission of this tier, for this vehicle class if any, is expected to have."""
    rules: List[Optional[Rule]] = []
    for name, rule in INFRA_RULES.items():
        expected_from = world.infra_expected_from(name)
        if expected_from is None or tier_index < expected_from:
            continue
        if name in CLASS_INFRA and CLASS_INFRA[name] != vehicle_type:
            continue
        rules.append(rule(world))
    return rules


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


def mission_rule(world: "OpenTTDWorld", tier: str, kind_key: str, cargo: Optional[str],
                 vehicle_type: Optional[str] = None) -> Rule:
    logic = world.logic
    requirement = resolve_requirement(MISSION_KINDS_BY_KEY[kind_key], cargo, vehicle_type)
    share = world.fleet_share(tier)
    mission_class = None
    class_rule = None
    if requirement[0] in (REQ_CLASS, REQ_CLASS_CARGO, REQ_CLASS_FREIGHT):
        mission_class = requirement[1]
        class_rule = logic.fleet_rule(share, mission_class)
    return all_of(
        logic.requirement_rule(requirement, cargo),
        logic.fleet_rule(share),
        class_rule,
        tier_gate_rule(world, tier),
        *infra_expectation_rules(world, TIERS.index(tier), mission_class),
    )


def shop_rule(world: "OpenTTDWorld", index: int, slot_count: int) -> Rule:
    """Shop slot `index` (cheapest first) needs enough completed missions to be visible and a fleet to afford it."""
    logic = world.logic
    share = world.fleet_share("extreme") * index / max(1, slot_count)
    return all_of(
        logic.requirement_rule((REQ_ANY,), None),
        logic.fleet_rule(share),
        missions_done_rule(world.player, world.shop_missions_needed(index)),
    )


def figurine_rule(player: int, count: int) -> Optional[Rule]:
    if count <= 0:
        return None
    return lambda state: state.has(FIGURINE, player, count)


def victory_rule(world: "OpenTTDWorld") -> Rule:
    logic = world.logic
    return all_of(
        logic.requirement_rule((REQ_ANY,), None),
        logic.fleet_rule(world.fleet_share("extreme")),
        tier_gate_rule(world, "extreme"),
        missions_done_rule(world.player, world.win_missions_needed()),
        figurine_rule(world.player, world.goal["figurines"]),
        crossing_rule(world) if world.infra_expected_from("crossings") is not None else None,
        terraform_rule(world) if world.infra_expected_from("terraform") is not None else None,
    )
