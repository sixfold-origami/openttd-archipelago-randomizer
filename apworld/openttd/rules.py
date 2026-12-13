"""Access rules, derived from exactly which items make which engines buildable."""

from __future__ import annotations

from typing import TYPE_CHECKING, Callable, Dict, FrozenSet, Iterable, List, Mapping, Optional, Sequence, Tuple

from BaseClasses import CollectionState

from .contracts import TIERS_PER_ROUND_OPENING
from .data import WAGON_COMPATIBLE_LOCO_RAILTYPES, Engine, VEHICLE_TYPES
from .items import FIGURINE, cargo_item_name
from .infrastructure import BRIDGE_ITEM, CANAL_ITEM, TERRAFORM_ITEM, TUNNEL_ITEM, InfraPlan
from .vehicles import VehicleUnlocks

if TYPE_CHECKING:
    from . import OpenTTDWorld

# One alternative way of meeting a requirement: every listed item at the given count.
Alternative = FrozenSet[Tuple[str, int]]
Rule = Callable[[CollectionState], bool]

# Ways of delivering a cargo that are kept; leaving some out only makes logic more careful.
MAX_DELIVERY_ALTERNATIVES = 40

# Industries that are only built in towns of 1200 people or more, which a new map does not always have.
BIG_TOWN_INDUSTRIES = frozenset({"Bank"})

# The event item for every completed contract tier.
TIER_DONE = "Contract Tier Completed"
# The event item for every contract whose last tier is completed.
FINAL_TIER_DONE = "Third Contract Tier Completed"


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


def _shortest(alternatives: Iterable[Alternative]) -> Tuple[Alternative, ...]:
    """Keep only the alternatives that need the fewest items."""
    return tuple(sorted(alternatives, key=lambda a: (sum(count for _, count in a), sorted(a)))[:MAX_DELIVERY_ALTERNATIVES])



class OpenTTDLogic:
    """Computes what the player must hold to use vehicles for a purpose, given one seed's unlocks.

    A cargo counts as deliverable once a vehicle can carry it and something produces it: towns and primary
    industries always do, and processing industries do once one of their inputs is deliverable. Carrying a
    cargo also needs that cargo's item.
    """

    def __init__(self, player: int, unlocks: VehicleUnlocks, infra: InfraPlan):
        self.player = player
        self.unlocks = unlocks
        self.infra = infra
        self.climate = unlocks.climate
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
        self._deliveries = self._delivery_alternatives()

    def _static_deliverable(self) -> FrozenSet[str]:
        """Cargoes that can be delivered once every item has been found."""
        carriable = {label for label in self.climate.cargoes
                     if self._has_destination(label) and any(self.vehicle_alternatives(t, label) for t in VEHICLE_TYPES)}
        deliverable = set(self.primary_cargoes & carriable)
        changed = True
        while changed:
            changed = False
            for label, inputs in self.cargo_inputs.items():
                if label in carriable and label not in deliverable and inputs & deliverable:
                    deliverable.add(label)
                    changed = True
        return frozenset(deliverable)

    def _accepting_industries(self, label: str) -> List[str]:
        return [industry.name for industry in self.climate.industries if label in industry.accepts]

    def _has_destination(self, label: str) -> bool:
        """Whether towns or any industry take a cargo."""
        return self.climate.cargoes[label].town_effect != 0 or bool(self._accepting_industries(label))

    def needs_big_town(self, label: str) -> bool:
        """Whether a cargo can only be moved once the map has a town big enough for the industries that handle it."""
        cargo = self.climate.cargoes[label]
        producers = [industry.name for industry in self.climate.industries if label in industry.produces]
        return (not cargo.town_produced and BIG_TOWN_INDUSTRIES.issuperset(producers)) or (
            cargo.town_effect == 0 and BIG_TOWN_INDUSTRIES.issuperset(self._accepting_industries(label)))

    def cargo_item(self, label: str) -> str:
        """The name of the item that unlocks carrying `label`."""
        return cargo_item_name(self.climate.cargo_name(label))

    def _needs(self, engine: Engine) -> Dict[str, int]:
        """What it takes to buy an engine and have somewhere to run it."""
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
        engines = [e for e in self.climate.engines if e.type == vehicle_type]
        if vehicle_type == "train":
            return self._train_alternatives(cargo, engines)
        return tuple(_prune([self._needs(e) for e in engines if e.carries(cargo)]))

    def _train_alternatives(self, cargo: str, engines: Sequence[Engine]) -> Tuple[Alternative, ...]:
        """Ways to put together a train from some engines and wagons that carries `cargo`."""
        alternatives: List[Dict[str, int]] = []
        wagons = [e for e in engines if e.is_wagon and e.carries(cargo)]
        for loco in (e for e in engines if e.is_locomotive):
            if loco.carries(cargo):
                alternatives.append(self._needs(loco))
            for wagon in wagons:
                if loco.railtype in WAGON_COMPATIBLE_LOCO_RAILTYPES.get(wagon.railtype or "RAIL", frozenset()):
                    alternatives.append(_merge(self._needs(loco), self._needs(wagon)))
        return tuple(_prune(alternatives))

    def carry_alternatives(self, vehicle_type: str, cargo: str) -> Tuple[Alternative, ...]:
        """Ways to carry `cargo` with a vehicle of `vehicle_type`, including the cargo item."""
        alternatives = self.vehicle_alternatives(vehicle_type, cargo)
        item = self.cargo_item(cargo)
        return tuple(frozenset(_merge(dict(a), {item: 1}).items()) for a in alternatives)

    def starter_alternatives(self, vehicle_type: str, industries: bool = True) -> Tuple[Alternative, ...]:
        """Ways to start carrying something with a vehicle of `vehicle_type`, without needing any other cargo.

        Cargo that needs a big town is left out, as a new map may not have one. Without `industries`, only cargo that
        towns produce is considered.
        """
        alts = [dict(a) for label in sorted(self.primary_cargoes & self.deliverable_cargoes)
                if not self.needs_big_town(label) and (industries or self.climate.cargoes[label].town_produced)
                for a in self.carry_alternatives(vehicle_type, label)]
        return tuple(_prune(alts))

    def engine_alternatives(self, vehicle_type: str) -> List[Alternative]:
        """What each engine of a class needs on its own, without pruning, so that every engine stays a choice."""
        alternatives: List[Alternative] = []
        for engine in self.climate.engines:
            if engine.type != vehicle_type or engine.is_wagon:
                continue
            needs = self._needs(engine)
            alternatives.append(frozenset(needs.items()))
        return alternatives

    @staticmethod
    def combine(first: Iterable[Alternative], second: Iterable[Alternative]) -> Tuple[Alternative, ...]:
        """Ways to meet two requirements at once."""
        second = list(second)
        return tuple(_prune([_merge(dict(a), dict(b)) for a in first for b in second]))

    def _delivery_alternatives(self) -> Dict[str, Tuple[Alternative, ...]]:
        """Ways to deliver each cargo, including having it produced in the first place."""
        carry = {label: tuple(_prune([dict(a) for t in VEHICLE_TYPES for a in self.carry_alternatives(t, label)]))
                 for label in self.deliverable_cargoes}
        found = {label: _shortest(carry[label]) for label in sorted(self.primary_cargoes & self.deliverable_cargoes)}
        # Production chains can loop, so ways are added step by step until nothing changes.
        for _ in range(len(self.deliverable_cargoes)):
            changed = False
            for label in sorted(self.deliverable_cargoes - self.primary_cargoes):
                supply = self._supply_alternatives(label, found)
                ways = _shortest(self.combine(carry[label], supply)) if supply else ()
                if ways and ways != found.get(label):
                    found[label] = ways
                    changed = True
            if not changed:
                break
        return found

    def _supply_alternatives(self, cargo: str, deliveries: Mapping[str, Tuple[Alternative, ...]]) -> Tuple[Alternative, ...]:
        """Ways to have something produce a cargo that is only made from other cargo."""
        return _shortest(_prune([dict(a) for i in sorted(self.cargo_inputs.get(cargo, ())) for a in deliveries.get(i, ())]))

    def deliver_alternatives(self, cargo: str, vehicle_type: Optional[str] = None) -> Tuple[Alternative, ...]:
        """Ways to have a cargo produced and deliver it, with any vehicle or with one class of vehicle."""
        if cargo not in self.deliverable_cargoes:
            return ()
        if vehicle_type is None:
            return self._deliveries[cargo]
        carry = self.carry_alternatives(vehicle_type, cargo)
        if cargo in self.primary_cargoes:
            return _shortest(carry)
        return _shortest(self.combine(carry, self._supply_alternatives(cargo, self._deliveries)))

    def usable_alternatives(self, vehicle_type: str, freight: bool = False) -> Tuple[Alternative, ...]:
        """Ways to have a vehicle of a class with something to carry, or with some freight to carry."""
        labels = sorted(label for label in self.deliverable_cargoes if not freight or self.climate.cargoes[label].is_freight)
        return tuple(_prune([dict(a) for label in labels for a in self.deliver_alternatives(label, vehicle_type)]))

    def every_vehicle_alternatives(self) -> Tuple[Alternative, ...]:
        """Ways to carry one cargo with every class of vehicle, leaving out cargo that a new map may not have."""
        ways: List[Dict[str, int]] = []
        for label in sorted(self.deliverable_cargoes):
            if self.needs_big_town(label):
                continue
            carrying = self.deliver_alternatives(label, VEHICLE_TYPES[0])
            for vehicle_type in VEHICLE_TYPES[1:]:
                carrying = _shortest(self.combine(carrying, self.carry_alternatives(vehicle_type, label)))
            ways.extend(dict(a) for a in carrying)
        return _shortest(_prune(ways))

    def crossing_alternatives(self) -> Tuple[Alternative, ...]:
        """Ways to build a bridge or a tunnel, whichever of them is locked."""
        if not self.infra.bridges or not self.infra.tunnels:
            return (frozenset(),)
        return (frozenset({(BRIDGE_ITEM, 1)}), frozenset({(TUNNEL_ITEM, 1)}))

    def canal_alternatives(self) -> Tuple[Alternative, ...]:
        return (frozenset({(CANAL_ITEM, 1)}) if self.infra.canals else frozenset(),)

    def terraform_alternatives(self) -> Tuple[Alternative, ...]:
        return (frozenset({(TERRAFORM_ITEM, 1)}) if self.infra.terraform else frozenset(),)

    def fast_passenger_train_alternatives(self, speed: int) -> Tuple[Alternative, ...]:
        """Ways to run a passenger train that can reach a speed in km/h."""
        if "PASS" not in self.deliverable_cargoes:
            return ()
        engines = [e for e in self.climate.engines if e.type == "train" and e.can_reach(speed)]
        trains = self._train_alternatives("PASS", engines)
        return self.combine(trains, [frozenset({(self.cargo_item("PASS"), 1)})])

    def alternatives_rule(self, alternatives: Sequence[Alternative]) -> Rule:
        player = self.player
        if any(len(a) == 0 for a in alternatives):
            return lambda state: True
        alt_dicts = [dict(a) for a in alternatives]
        return lambda state: any(state.has_all_counts(alt, player) for alt in alt_dicts)


def all_of(*rules: Optional[Rule]) -> Rule:
    active = [r for r in rules if r is not None]
    if not active:
        return lambda state: True
    if len(active) == 1:
        return active[0]
    return lambda state: all(r(state) for r in active)


def tiers_done_rule(player: int, count: int) -> Optional[Rule]:
    """Enough contract tiers of any round must be completed."""
    if count <= 0:
        return None
    return lambda state: state.has(TIER_DONE, player, count)


def unlocks_rule(world: "OpenTTDWorld", index: int) -> Optional[Rule]:
    """Enough of the player's unlocks must be found before a round, counting from 0, is in logic."""
    expected = world.rounds[index].unlocks_expected
    if expected <= 0:
        return None
    names, player, count = world.unlock_names, world.player, world.starting_unlock_count + expected
    return lambda state: state.has_from_list(names, player, count)


def round_rule(world: "OpenTTDWorld", index: int) -> Rule:
    """A round, counting from 0, is in logic once it is open and every contract it offers is possible.

    The player chooses which of the offers to accept, so logic has to allow for any choice.
    """
    return all_of(
        tiers_done_rule(world.player, index * TIERS_PER_ROUND_OPENING),
        unlocks_rule(world, index),
        *(world.logic.alternatives_rule(requires) for requires in world.rounds[index].requirements),
    )


def figurine_rule(player: int, count: int) -> Optional[Rule]:
    if count <= 0:
        return None
    return lambda state: state.has(FIGURINE, player, count)


def cargo_types_rule(logic: OpenTTDLogic, labels: Sequence[str], count: int) -> Rule:
    """At least `count` of the cargoes must be deliverable."""
    rules = [logic.alternatives_rule(logic.deliver_alternatives(label)) for label in labels]
    return lambda state: sum(rule(state) for rule in rules) >= count


def victory_rule(world: "OpenTTDWorld") -> Rule:
    return all_of(
        unlocks_rule(world, len(world.rounds) - 1),
        tiers_done_rule(world.player, world.goal["contract_tiers"]),
        lambda state: state.has(FINAL_TIER_DONE, world.player, world.goal["final_tiers"]),
        cargo_types_rule(world.logic, world.goal_cargoes, world.goal["cargo_types"]),
        figurine_rule(world.player, world.goal["figurines"]),
    )
