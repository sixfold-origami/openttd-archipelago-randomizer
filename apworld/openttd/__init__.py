"""Archipelago world for OpenTTD."""

from __future__ import annotations

import math
from collections import Counter
from typing import Any, Dict, List, Optional, TextIO, Tuple

from BaseClasses import Item, ItemClassification, Location, LocationProgressType, Region, Tutorial
from Options import OptionError
from worlds.AutoWorld import WebWorld, World

from .contracts import (GOAL_TIERS_PER_FINAL_TIER, GOAL_TIERS_PER_ROUND, PICKS_PER_ROUND, TIERS_PER_CONTRACT,
                        TIERS_PER_ROUND_OPENING, Round, all_contracts, generate_rounds, max_towns_on_map)
from .data import LANDSCAPES, VEHICLE_TYPES, Engine, data_name, load_climate
from .infrastructure import InfraPlan
from .items import (EFFECT_ITEMS, FIGURINE, FIGURINE_ITEM_ID, GAME_NAME, ITEM_NAME_GROUPS, ITEM_NAME_TO_ID, MONEY_ITEMS, STAR_VISIBILITY, STAR_VISIBILITY_LEVELS,
                    TRAP_ITEMS, UTILITY_ITEMS, EffectItem, OpenTTDItem, classification_of)
from .locations import LOCATION_NAME_TO_ID, contract_location_name, ruin_location_name, shop_location_name, star_location_name
from .options import OpenTTDOptions, option_groups
from .rules import FINAL_TIER_DONE, TIER_DONE, OpenTTDLogic, all_of, round_rule, tiers_done_rule, victory_rule
from .vehicles import VehicleUnlocks, build_vehicle_unlocks

SLOT_DATA_VERSION = 7

# Option value of StartingVehicleType mapped to a vehicle class; 0 ("any") picks at random.
STARTING_VEHICLE_TYPES = {1: "train", 2: "road", 3: "aircraft", 4: "ship"}

# Money items are refused by their owner's shop, so they may fill at most this share of the locations outside it.
MONEY_ITEM_MAX_SHARE = 0.5

# Units of each cargo a ruin asks for, before rounding.
RUIN_AMOUNT_RANGE = (300, 2_000)

# Options that the game applies to its settings when it creates the world; the keys are the option names.
WORLD_SETTING_OPTIONS = (
    "start_year", "map_size_x", "map_size_y", "landscape", "land_generator", "terrain_type", "sea_level", "rivers",
    "smoothness", "variety", "number_towns", "industry_density", "town_names", "infinite_money", "inflation",
    "max_loan", "infrastructure_maintenance", "vehicle_costs", "construction_cost", "economy_type", "bribe",
    "exclusive_rights", "fund_buildings", "fund_roads", "give_money", "town_cargo_scale", "industry_cargo_scale",
    "max_trains", "max_roadveh", "max_aircraft", "max_ships", "max_train_length", "station_spread",
    "road_stop_on_town_road", "road_stop_on_competitor_road", "crossing_with_competitor", "road_side",
    "town_growth_rate", "found_town", "allow_town_roads", "disasters", "plane_crashes", "vehicle_breakdowns",
)


class OpenTTDWeb(WebWorld):
    theme = "partyTime"
    option_groups = option_groups
    tutorials = [Tutorial(
        "Multiworld Setup Guide",
        "How to set up OpenTTD for Archipelago.",
        "English",
        "setup_en.md",
        "setup/en",
        ["sixfold"],
    )]


class OpenTTDLocation(Location):
    game = GAME_NAME


class OpenTTDWorld(World):
    """OpenTTD is an open-source transport simulation game. Vehicles are unlocked by items, and transport
    contracts and a shop of other players' items are the checks."""

    game = GAME_NAME
    web = OpenTTDWeb()
    options_dataclass = OpenTTDOptions
    options: OpenTTDOptions
    item_name_to_id = ITEM_NAME_TO_ID
    location_name_to_id = LOCATION_NAME_TO_ID
    item_name_groups = ITEM_NAME_GROUPS
    topology_present = False

    unlocks: VehicleUnlocks
    infra: InfraPlan
    logic: OpenTTDLogic
    rounds: List[Round]
    unlock_names: List[str]
    starting_unlock_count: int
    starting_cargo: Optional[str]
    starting_items: List[str]
    trap_names: List[str]
    shop_prices: List[int]
    cargo_items: List[str]
    world_seed: int
    ruins: List[List[Tuple[str, int]]]
    goal: Dict[str, int]
    goal_cargoes: List[str]

    def generate_early(self) -> None:
        landscape = LANDSCAPES[self.options.landscape.value]
        self.firs_economy: Optional[int] = None
        if self.options.enable_firs.value and landscape != "toyland":
            self.firs_economy = self.options.firs_economy.value
        climate = load_climate(data_name(landscape, self.firs_economy))
        self.unlocks = build_vehicle_unlocks(climate)
        o = self.options
        self.infra = InfraPlan(
            rail_directions=bool(o.enable_rail_direction_unlocks.value), road_directions=bool(o.enable_road_direction_unlocks.value),
            bridges=bool(o.enable_bridge_unlocks.value), tunnels=bool(o.enable_tunnel_unlocks.value),
            terraform=bool(o.enable_terraform_unlocks.value),
            canals=bool(o.enable_canal_unlocks.value),
            trees=o.tree_unlocks.current_key, landscape=o.landscape.value,
        )
        self.logic = OpenTTDLogic(self.player, self.unlocks, self.infra)
        self.world_seed = self.random.getrandbits(31)
        self.cargo_items = sorted({self.logic.cargo_item(label) for label in self.logic.deliverable_cargoes})

        if not any(self.options.filler_weights.value.get(u.name, 0) > 0 for u in UTILITY_ITEMS):
            raise OptionError(f"{self.player_name}: at least one filler weight must be above 0")
        self.starting_cargo = self._resolve_starting_cargo()
        self.starting_items = self._choose_starting_items()

        self._generate_rounds()

        self.ruins = self._generate_ruins(climate)
        self.goal = self._choose_goal()

        # Every non-padding item needs a location; the shop grows to make room when the contracts alone are too few.
        self.trap_names = []
        pool_size = sum(self._pool_counts().values())
        other_locations = self.contract_tier_count() + self.star_count() + len(self.ruins)
        shop_slots = max(self.options.shop_slots.value, pool_size - other_locations)
        low, high = sorted((self.options.shop_price_min.value, self.options.shop_price_max.value))
        self.shop_prices = sorted(_round_price(math.exp(self.random.uniform(math.log(low), math.log(high))))
                                  for _ in range(shop_slots))
        self.trap_names = self._choose_traps(other_locations + shop_slots - pool_size)

    def _generate_rounds(self) -> None:
        """Draw the contracts of every round, and note which items count as unlocks."""
        o = self.options
        max_towns = max_towns_on_map(o.map_size_x.map_bits, o.map_size_y.map_bits, o.number_towns.value)
        contracts = all_contracts(self.logic, max_towns, fund_roads=bool(o.fund_roads.value),
                                  industries=self._map_has_industries(), length=o.contract_length.value / 100,
                                  firs=self.firs_economy is not None)
        limits = {"train": o.max_trains, "road": o.max_roadveh, "ship": o.max_ships, "aircraft": o.max_aircraft}
        for contract in contracts:
            if contract.kind == "opinionated" and contract.amounts[-1] > limits[contract.vehicle_type].value:
                limit = limits[contract.vehicle_type]
                raise OptionError(f"{self.player_name}: {limit.display_name} is {limit.value}, but Opinionated contracts "
                                  f"can ask for {contract.amounts[-1]}; raise it or lower Contract Length")
        unlocks = Counter(self.unlocks.item_counts())
        unlocks.update(self.cargo_items)
        unlocks.update({name: count for name, count in self.infra.counts.items()
                        if classification_of(name) == ItemClassification.progression})
        self.unlock_names = sorted(unlocks)
        starting = Counter(self.starting_items)
        self.starting_unlock_count = sum(starting.values())
        unlocks.subtract(starting)
        left = sorted((+unlocks).elements())
        vehicles, cargo = set(self.unlocks.chains), set(self.cargo_items)
        groups = [[name for name in left if name in vehicles], [name for name in left if name in cargo],
                  [name for name in left if name not in vehicles | cargo]]
        self.rounds = generate_rounds(self.random, contracts, o.contract_rounds.value, starting, groups,
                                      o.expected_unlocks.value / 100)

    def contract_tier_count(self) -> int:
        return len(self.rounds) * PICKS_PER_ROUND * TIERS_PER_CONTRACT

    def _resolve_starting_cargo(self) -> Optional[str]:
        """The label of the cargo chosen by Starting Cargo Type, or None to pick one automatically."""
        value = self.options.starting_cargo_type.value
        if not isinstance(value, str):
            return None
        climate = self.logic.climate
        wanted = value.strip().lower()
        label = next((c.label for c in climate.cargoes.values()
                      if wanted in (c.name.lower(), c.label.strip().lower())), None)
        if label is None:
            names = ", ".join(sorted(climate.cargo_name(c) for c in self.logic.primary_cargoes & self.logic.deliverable_cargoes))
            raise OptionError(f"{self.player_name}: no cargo named {value!r} in this climate; choose one of {names}")
        if label not in self.logic.primary_cargoes or label not in self.logic.deliverable_cargoes:
            raise OptionError(f"{self.player_name}: {climate.cargo_name(label)} cannot be the starting cargo, "
                              "because it is only made from other cargo or nothing can carry it")
        if self.logic.needs_big_town(label):
            raise OptionError(f"{self.player_name}: {climate.cargo_name(label)} cannot be the starting cargo, "
                              "because it needs a bank and a new map may not have a town big enough for one")
        return label

    def _map_has_industries(self) -> bool:
        """Whether the map starts with industries, rather than only with those the player pays for."""
        return self.options.industry_density.value != self.options.industry_density.option_fund_only

    def _choose_starting_items(self) -> List[str]:
        """Pick items that give the player `starting_vehicle_packs` vehicle packs and something to carry."""
        owned: Counter = Counter()
        chosen: List[str] = []
        fixed_type = STARTING_VEHICLE_TYPES.get(self.options.starting_vehicle_type.value)
        climate = self.logic.climate
        cargo = self.starting_cargo
        industries = self._map_has_industries()
        if cargo is None:
            usable_types = [t for t in VEHICLE_TYPES if self.logic.starter_alternatives(t, industries)]
        else:
            usable_types = [t for t in VEHICLE_TYPES if self.logic.carry_alternatives(t, cargo)]
        if fixed_type is not None and fixed_type not in usable_types:
            what = f"{fixed_type} vehicles" if cargo is None else f"{fixed_type} vehicles carry {climate.cargo_name(cargo)}"
            raise OptionError(f"{self.player_name}: no {what} in this climate")
        if not usable_types:
            raise OptionError(f"{self.player_name}: nothing can carry {climate.cargo_name(cargo or '')}")

        def extra_cost(alternative) -> int:
            return sum(max(0, count - owned[item]) for item, count in alternative)

        for pick in range(self.options.starting_vehicle_packs.value):
            vehicle_type = fixed_type or self.random.choice(usable_types)
            # The first vehicle has to be able to carry something; later ones are simply one more pack.
            if pick == 0 and cargo is not None:
                candidates = [a for a in self.logic.carry_alternatives(vehicle_type, cargo) if extra_cost(a) > 0]
            elif pick == 0:
                candidates = [a for a in self.logic.starter_alternatives(vehicle_type, industries) if extra_cost(a) > 0]
            else:
                candidates = [a for a in self.logic.engine_alternatives(vehicle_type) if extra_cost(a) > 0]
            if not candidates:
                continue
            lowest = min(extra_cost(a) for a in candidates)
            alternative = self.random.choice(sorted(a for a in candidates if extra_cost(a) == lowest))
            for item, count in alternative:
                while owned[item] < count:
                    owned[item] += 1
                    chosen.append(item)
        return chosen

    def _generate_ruins(self, climate) -> List[List[Tuple[str, int]]]:
        """Choose, for every ruin, the cargoes and amounts it needs before it can be excavated."""
        candidates = [label for label in climate.cargoes if label in self.logic.deliverable_cargoes]
        if not candidates:
            return []
        low = self.options.ruin_cargo_types_min.value
        high = max(low, self.options.ruin_cargo_types_max.value)
        ruins = []
        for _ in range(self.options.ruin_count.value):
            count = min(len(candidates), self.random.randint(low, high))
            cargoes = self.random.sample(candidates, count)
            ruins.append([(label, round(self.random.randint(*RUIN_AMOUNT_RANGE), -1)) for label in cargoes])
        return ruins

    def star_count(self) -> int:
        return self.options.star_count.value if self.options.enable_stars.value else 0

    def _choose_traps(self, filler_count: int) -> List[str]:
        """Turn a share of the filler into traps, drawn by the trap weights."""
        weights = {item.name: self.options.trap_weights.value.get(item.name, 0) for item in TRAP_ITEMS}
        names = [name for name, weight in weights.items() if weight > 0]
        count = round(max(0, filler_count) * self.options.trap_frequency.value / 100)
        if not names or count <= 0:
            return []
        return self.random.choices(names, weights=[weights[n] for n in names], k=count)

    def _pool_counts(self) -> Dict[str, int]:
        """Every item the pool must contain, apart from the utility items that pad it to the location count."""
        counts = Counter(self.unlocks.item_counts())
        counts.update(self.cargo_items)
        counts.subtract(Counter(self.starting_items))
        counts.update(self.trap_names)
        if self.star_count() > 0:
            counts[STAR_VISIBILITY] += STAR_VISIBILITY_LEVELS
        counts.update(self.infra.counts)
        counts[FIGURINE] += self.goal["figurine_count"]
        return {name: count for name, count in counts.items() if count > 0}

    def shop_tiers_needed(self, index: int) -> int:
        """Completed contract tiers needed before shop slot `index` (cheapest first) becomes visible.

        A first share of the slots is open from the start, and the rest open in even steps with each completed
        tier until the whole shop is open when the last round opens.
        """
        slots = len(self.shop_prices)
        full = max(1, len(self.rounds) - 1) * TIERS_PER_ROUND_OPENING
        for done in range(full):
            if slots * (done + 1) // (full + 1) > index:
                return done
        return full

    def _choose_goal(self) -> Dict[str, int]:
        """What the goal asks for in this seed, where 0 figurines means none are needed, and the monument's cost."""
        o = self.options
        # A new map may not have the banks that some cargo needs, so the goal does not count on it.
        self.goal_cargoes = sorted(label for label in self.logic.deliverable_cargoes if not self.logic.needs_big_town(label))
        opening = len(self.rounds) * TIERS_PER_ROUND_OPENING
        figurine_count = o.miniature_figurine_count.value if o.goal_miniature_figurines.value > 0 else 0
        figurines = max(1, round(figurine_count * o.goal_miniature_figurines.value / 100)) if figurine_count > 0 else 0
        return {
            "contract_tiers": len(self.rounds) * GOAL_TIERS_PER_ROUND,
            "final_tiers": round(opening / GOAL_TIERS_PER_FINAL_TIER),
            "cargo_types": min(o.goal_cargo_types.value, len(self.goal_cargoes)),
            "figurines": figurines,
            "figurine_count": figurine_count,
            "monument_cost": o.monument_cost.value,
        }

    def create_regions(self) -> None:
        menu = Region("Menu", self.player, self.multiworld)
        self.multiworld.regions.append(menu)

        for round_index in range(len(self.rounds)):
            rule = round_rule(self, round_index)
            for contract in range(1, PICKS_PER_ROUND + 1):
                # The tiers of a contract are completed in order, so each one waits for the event of the one before it.
                previous = None
                for tier in range(1, TIERS_PER_CONTRACT + 1):
                    name = contract_location_name(round_index + 1, contract, tier)
                    location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
                    location.access_rule = rule if previous is None else (
                        lambda state, player=self.player, before=previous: state.has(before, player))
                    menu.locations.append(location)

                    # Twin events let other rules count completed tiers and tell which ones are done.
                    events = [(f"{name} Completed", f"{name} Completed"), (f"{name} Counted", TIER_DONE)]
                    if tier == TIERS_PER_CONTRACT:
                        events.append((f"{name} Finished", FINAL_TIER_DONE))
                    for event_name, item_name in events:
                        event = OpenTTDLocation(self.player, event_name, None, menu)
                        event.access_rule = location.access_rule
                        event.place_locked_item(self._create_event(item_name))
                        event.show_in_spoiler = False
                        menu.locations.append(event)
                    previous = f"{name} Completed"

        for index in range(len(self.shop_prices)):
            name = shop_location_name(index + 1)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            location.access_rule = all_of(tiers_done_rule(self.player, self.shop_tiers_needed(index)))
            # Buying your own money with money would be pointless.
            location.item_rule = lambda item, player=self.player: not (item.player == player and item.name in MONEY_ITEMS)
            menu.locations.append(location)

        # Stars can be collected without help, but are never required before they can be seen properly.
        for number in range(1, self.star_count() + 1):
            name = star_location_name(number)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            location.access_rule = lambda state, player=self.player: state.has(STAR_VISIBILITY, player)
            menu.locations.append(location)

        # A ruin needs every cargo it asks for to be deliverable.
        for number, cargoes in enumerate(self.ruins, start=1):
            name = ruin_location_name(number)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            location.access_rule = all_of(*(self.logic.alternatives_rule(self.logic.deliver_alternatives(label))
                                            for label, _ in cargoes))
            menu.locations.append(location)

        victory = OpenTTDLocation(self.player, "Victory", None, menu)
        victory.access_rule = victory_rule(self)
        victory.place_locked_item(self._create_event("Victory"))
        menu.locations.append(victory)
        self.multiworld.completion_condition[self.player] = lambda state: state.has("Victory", self.player)

    def _create_event(self, name: str) -> Item:
        return OpenTTDItem(name, ItemClassification.progression, None, self.player)

    def create_item(self, name: str) -> Item:
        return OpenTTDItem(name, classification_of(name), ITEM_NAME_TO_ID[name], self.player)

    def create_items(self) -> None:
        for name in self.starting_items:
            self.multiworld.push_precollected(self.create_item(name))

        pool: List[Item] = []
        for name, count in self._pool_counts().items():
            pool.extend(self.create_item(name) for _ in range(count))
        location_count = self.contract_tier_count() + len(self.shop_prices) + self.star_count() + len(self.ruins)
        if len(pool) > location_count:
            raise RuntimeError(f"{self.player_name}: {len(pool)} items for {location_count} locations")
        money_allowed = int((location_count - len(self.shop_prices)) * MONEY_ITEM_MAX_SHARE)
        while len(pool) < location_count:
            name = self._choose_filler(allow_money=money_allowed > 0)
            if name in MONEY_ITEMS:
                money_allowed -= 1
            pool.append(self.create_item(name))
        self.multiworld.itempool.extend(pool)

    def get_filler_item_name(self) -> str:
        return self._choose_filler()

    def _choose_filler(self, allow_money: bool = True) -> str:
        """Draw a utility item by the filler weights.

        Without `allow_money`, money items are only drawn when every other utility item is turned off.
        """
        weights = {u.name: self.options.filler_weights.value.get(u.name, 0) for u in UTILITY_ITEMS}
        others = {name: weight for name, weight in weights.items() if name not in MONEY_ITEMS}
        if not allow_money and any(others.values()):
            weights = others
        return self.random.choices(list(weights), weights=list(weights.values()))[0]

    def _effect(self, item: EffectItem) -> Dict[str, object]:
        """What the game should do for an effect item, with the durations and strengths set by the options."""
        o = self.options
        params: Dict[str, Dict[str, int]] = {
            "recession": {"months": o.recession_months.value, "percent": o.recession_payment_percent.value},
            "maintenance_surge": {"months": o.maintenance_surge_months.value, "percent": o.maintenance_surge_percent.value},
            "fuel_shortage": {"days": o.fuel_shortage_days.value},
            "breakdown_crisis": {"months": o.breakdown_crisis_months.value},
            "industry_strike": {"months": o.industry_strike_months.value},
            "product_recall": {"months": o.product_recall_months.value, "percent": o.product_recall_percent.value},
            "high_demand": {"months": o.high_demand_months.value, "percent": o.high_demand_payment_percent.value},
            "industry_boost": {"months": o.industry_boost_months.value},
        }
        return {**item.effect, **params.get(str(item.effect["type"]), {})}

    def fill_hook(self, progitempool: List[Item], usefulitempool: List[Item], filleritempool: List[Item],
                  fill_locations: List[Location]) -> None:
        """Place this player's money items before anything else, while there are still slots outside their shop.

        Progression can otherwise take every other slot in a small multiworld, leaving only shop slots, which
        refuse these items.
        """
        money = [item for item in filleritempool if item.player == self.player and item.name in MONEY_ITEMS]
        for item in money:
            # The fill locations are already shuffled, so the first suitable one is a random choice.
            for index, location in enumerate(fill_locations):
                if location.progress_type != LocationProgressType.PRIORITY and location.can_fill(self.multiworld.state, item, False):
                    self.multiworld.push_item(fill_locations.pop(index), item, collect=False)
                    filleritempool.remove(item)
                    break

    def write_spoiler(self, spoiler_handle: TextIO) -> None:
        spoiler_handle.write(f"\n\nContracts offered to {self.player_name}:\n")
        for number, contract_round in enumerate(self.rounds, start=1):
            spoiler_handle.write(f"\nRound {number}:\n")
            for contract in contract_round.offers:
                amounts = " / ".join(f"{amount:,}" for amount in contract.amounts)
                spoiler_handle.write(f"    {contract.text.format(amounts)}\n")

    def fill_slot_data(self) -> Dict[str, Any]:
        def engine_ref(engine: Engine) -> List[Any]:
            return [engine.type, engine.grfid, engine.local_id]

        return {
            "version": SLOT_DATA_VERSION,
            "world_seed": self.world_seed,
            "settings": {name: getattr(self.options, name).value for name in WORLD_SETTING_OPTIONS},
            "firs_economy": -1 if self.firs_economy is None else self.firs_economy,
            "chains": {str(ITEM_NAME_TO_ID[item]): [[engine_ref(e) for e in tier] for tier in tiers]
                       for item, tiers in self.unlocks.chains.items()},
            "airports": {str(airport): [ITEM_NAME_TO_ID[item], copies]
                         for airport, (item, copies) in self.unlocks.airports.items()},
            "effects": {str(item.item_id): self._effect(item) for item in EFFECT_ITEMS},
            "cargo_items": {str(ITEM_NAME_TO_ID[self.logic.cargo_item(label)]): label
                            for label in sorted(self.logic.deliverable_cargoes)},
            "infra": self.infra.slot_data(ITEM_NAME_TO_ID),
            "contracts": {
                "tiers_per_round": TIERS_PER_ROUND_OPENING,
                "unlock_names": {str(ITEM_NAME_TO_ID[name]): name for name in self.unlock_names},
                "rounds": [{
                    "unlocks_expected": self.starting_unlock_count + contract_round.unlocks_expected,
                    "offers": [c.to_slot_data(ITEM_NAME_TO_ID) for c in contract_round.offers],
                    "backups": [c.to_slot_data(ITEM_NAME_TO_ID) for c in contract_round.backups],
                    "locations": [[LOCATION_NAME_TO_ID[contract_location_name(number, contract, tier)]
                                   for tier in range(1, TIERS_PER_CONTRACT + 1)]
                                  for contract in range(1, PICKS_PER_ROUND + 1)],
                } for number, contract_round in enumerate(self.rounds, start=1)],
            },
            "shop": [{"location": LOCATION_NAME_TO_ID[shop_location_name(i + 1)], "price": price,
                      "tiers": self.shop_tiers_needed(i)}
                     for i, price in enumerate(self.shop_prices)],
            "stars": {
                "locations": [LOCATION_NAME_TO_ID[star_location_name(n)] for n in range(1, self.star_count() + 1)],
                "visibility_item": ITEM_NAME_TO_ID[STAR_VISIBILITY],
                "max_active": self.options.max_active_stars.value,
            },
            "ruins": {
                "list": [{"location": LOCATION_NAME_TO_ID[ruin_location_name(n)], "cargo": [list(c) for c in cargoes]}
                         for n, cargoes in enumerate(self.ruins, start=1)],
                "max_active": self.options.max_active_ruins.value,
            },
            "goal": {**self.goal, "figurine_item": FIGURINE_ITEM_ID},
            "starting_cash_bonus": self.options.starting_cash_bonus.value,
            "death_link": bool(self.options.death_link.value),
        }


def _round_price(price: float) -> int:
    """Round a price to two significant figures so shop prices read as round numbers."""
    magnitude = 10 ** max(0, int(math.log10(price)) - 1)
    return int(round(price / magnitude) * magnitude)
