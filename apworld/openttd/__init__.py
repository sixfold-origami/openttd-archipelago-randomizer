"""Archipelago world for OpenTTD."""

from __future__ import annotations

import math
from collections import Counter
from typing import Any, Dict, List, Optional, Tuple

from BaseClasses import Item, ItemClassification, Location, LocationProgressType, Region, Tutorial
from Options import OptionError
from worlds.AutoWorld import WebWorld, World

from .data import LANDSCAPES, VEHICLE_TYPES, Engine, data_name, load_climate
from .infrastructure import BRIDGE_ITEM, CANAL_ITEM, TERRAFORM_ITEM, TUNNEL_ITEM, InfraPlan
from .items import (EFFECT_ITEMS, FIGURINE, FIGURINE_ITEM_ID, GAME_NAME, ITEM_NAME_GROUPS, ITEM_NAME_TO_ID, MONEY_ITEMS, STAR_VISIBILITY, STAR_VISIBILITY_LEVELS,
                    TRAP_ITEMS, UTILITY_ITEMS, EffectItem, OpenTTDItem, classification_of)
from .locations import LOCATION_NAME_TO_ID, ruin_location_name, shop_location_name, star_location_name
from .missions import MISSION_KINDS_BY_KEY, REQ_CARGO, TIERS, Mission, generate_missions, max_towns_on_map
from .options import CLASS_OPTION_KEYS, ExpectedFrom, OpenTTDOptions, ProgressiveItemCountPreset, option_groups
from .rules import OpenTTDLogic, all_of, deliverable_event, mission_rule, shop_rule, tier_done_item, victory_rule
from .vehicles import MODE_PER_CLASS, MODE_INDIVIDUAL, VehicleUnlocks, build_vehicle_unlocks

SLOT_DATA_VERSION = 3

# Keyed by the VehicleUnlockMode option value.
VEHICLE_MODES = {0: MODE_PER_CLASS, 1: MODE_INDIVIDUAL}

# The whole shop is open once this share of the missions is complete.
SHOP_FULLY_OPEN_MISSION_SHARE = 0.25

# Option value of StartingVehicleType mapped to a vehicle class; 0 ("any") picks at random.
STARTING_VEHICLE_TYPES = {1: "train", 2: "road", 3: "aircraft", 4: "ship"}

# Units of each cargo a ruin asks for, before rounding.
RUIN_AMOUNT_RANGE = (300, 2_000)

# Starting passenger service is preferred, unless it costs more than this many extra items compared to any cargo.
STARTING_PASSENGER_MAX_EXTRA_COST = 1

# Infrastructure items that are only needed in logic when their expectation option is not Never.
INFRA_EXPECTATION_ITEMS: Dict[str, Tuple[str, ...]] = {
    "crossings": (BRIDGE_ITEM, TUNNEL_ITEM), "terraform": (TERRAFORM_ITEM,), "canals": (CANAL_ITEM,),
}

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
    missions and a shop of other players' items are the checks."""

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
    missions: List[Mission]
    starting_cargo: Optional[str]
    starting_items: List[str]
    trap_names: List[str]
    shop_prices: List[int]
    cargo_items: List[str]
    world_seed: int
    ruins: List[List[Tuple[str, int]]]
    goal: Dict[str, int]

    def generate_early(self) -> None:
        landscape = LANDSCAPES[self.options.landscape.value]
        self.firs_economy: Optional[int] = None
        if self.options.enable_firs.value and landscape != "toyland":
            self.firs_economy = self.options.firs_economy.value
        climate = load_climate(data_name(landscape, self.firs_economy))
        mode = VEHICLE_MODES[self.options.vehicle_unlock_mode.value]
        year_shuffle = {t: self.options.progressive_year_shuffle.years_for(t) for t in VEHICLE_TYPES}
        self.unlocks = build_vehicle_unlocks(mode, climate, self.random, year_shuffle, self._tier_counts())
        o = self.options
        self.infra = InfraPlan(
            rail_directions=bool(o.enable_rail_direction_unlocks.value), road_directions=bool(o.enable_road_direction_unlocks.value),
            bridges=bool(o.enable_bridge_unlocks.value), tunnels=bool(o.enable_tunnel_unlocks.value),
            airports=bool(o.enable_airport_unlocks.value), terraform=bool(o.enable_terraform_unlocks.value),
            canals=bool(o.enable_canal_unlocks.value),
            trees=o.tree_unlocks.current_key, landscape=o.landscape.value,
        )
        self.logic = OpenTTDLogic(self.player, self.unlocks, self.infra, bool(o.cargolock.value))
        self.world_seed = self.random.getrandbits(31)
        self.cargo_items = sorted({self.logic.cargo_item(label) for label in self.logic.deliverable_cargoes}
                                  if o.cargolock.value else set())

        if not any(self.options.filler_weights.value.get(u.name, 0) > 0 for u in UTILITY_ITEMS):
            raise OptionError(f"{self.player_name}: at least one filler weight must be above 0")
        self.starting_cargo = self._resolve_starting_cargo()
        self.starting_items = self._choose_starting_items()

        max_towns = max_towns_on_map(self.options.map_size_x.map_bits, self.options.map_size_y.map_bits,
                                     self.options.number_towns.value)
        self.missions = generate_missions(self.random, climate, self.options.mission_count.value, max_towns,
                                          self.logic.is_feasible)

        self.ruins = self._generate_ruins(climate)
        self.goal = self._choose_goal()

        # Every non-padding item needs a location; the shop grows to make room when the missions alone are too few.
        self.trap_names = []
        pool_size = sum(self._pool_counts().values())
        other_locations = len(self.missions) + self.star_count() + len(self.ruins)
        shop_slots = max(self.options.shop_slots.value, pool_size - other_locations)
        low, high = sorted((self.options.shop_price_min.value, self.options.shop_price_max.value))
        self.shop_prices = sorted(_round_price(math.exp(self.random.uniform(math.log(low), math.log(high))))
                                  for _ in range(shop_slots))
        self.trap_names = self._choose_traps(other_locations + shop_slots - pool_size)

    def _tier_counts(self) -> Optional[Dict[str, int]]:
        """Copies of each class's progressive item, or None for one copy per vehicle."""
        preset = self.options.progressive_item_count_preset.value
        if preset == ProgressiveItemCountPreset.option_base_game:
            return None
        values = (ProgressiveItemCountPreset.CARGOLOCK if preset == ProgressiveItemCountPreset.option_cargolock
                  else self.options.progressive_item_counts.value)
        default = self.options.progressive_item_counts.default
        return {t: values.get(key, default[key]) for t, key in CLASS_OPTION_KEYS.items()}

    def fleet_share(self, tier: str) -> float:
        """The share of all vehicle unlock items expected before missions of `tier` are in logic."""
        option = self.options.expected_vehicle_unlocks
        return option.value.get(tier, option.default[tier]) / 100

    def infra_expected_from(self, name: str) -> Optional[int]:
        """The first mission tier index that expects a kind of infrastructure, or None when none ever does."""
        option = {
            "crossings": self.options.crossings_expected_from, "terraform": self.options.terraform_expected_from,
            "canals": self.options.canals_expected_from,
        }[name]
        return None if option.value == ExpectedFrom.option_never else option.value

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
        return label

    def _choose_starting_items(self) -> List[str]:
        """Pick items that give the player `starting_vehicle_count` usable vehicles, preferring passenger service."""
        owned: Counter = Counter()
        chosen: List[str] = []
        fixed_type = STARTING_VEHICLE_TYPES.get(self.options.starting_vehicle_type.value)
        climate = self.logic.climate
        cargo = self.starting_cargo
        if cargo is None:
            usable_types = [t for t in VEHICLE_TYPES if self.logic.starter_alternatives(t)]
        else:
            usable_types = [t for t in VEHICLE_TYPES if self.logic.carry_alternatives(t, cargo)]
        if fixed_type is not None and fixed_type not in usable_types:
            what = f"{fixed_type} vehicles" if cargo is None else f"{fixed_type} vehicles carry {climate.cargo_name(cargo)}"
            raise OptionError(f"{self.player_name}: no {what} in this climate")
        if not usable_types:
            raise OptionError(f"{self.player_name}: nothing can carry {climate.cargo_name(cargo or '')}")

        def extra_cost(alternative) -> int:
            return sum(max(0, count - owned[item]) for item, count in alternative)

        for pick in range(self.options.starting_vehicle_count.value):
            vehicle_type = fixed_type or self.random.choice(usable_types)
            # The first vehicle has to be able to carry something; later ones are simply one more engine.
            if pick == 0 and cargo is not None:
                candidates = [a for a in self.logic.carry_alternatives(vehicle_type, cargo) if extra_cost(a) > 0]
            elif pick == 0:
                candidates = [a for a in self.logic.starter_alternatives(vehicle_type) if extra_cost(a) > 0]
            else:
                candidates = [a for a in self.logic.engine_alternatives(vehicle_type) if extra_cost(a) > 0]
            if pick == 0 and cargo is None and "PASS" in self.logic.primary_cargoes:
                passenger = [a for a in self.logic.carry_alternatives(vehicle_type, "PASS") if extra_cost(a) > 0]
                cheapest_any = min((extra_cost(a) for a in candidates), default=0)
                cheapest_passenger = [a for a in passenger
                                      if extra_cost(a) <= cheapest_any + STARTING_PASSENGER_MAX_EXTRA_COST]
                if cheapest_passenger:
                    candidates = cheapest_passenger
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
        candidates = [label for label in climate.cargoes if self.logic.is_feasible(MISSION_KINDS_BY_KEY["cargo"], label)]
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

    def tier_gate_count(self, tier: str) -> int:
        """Missions of `tier` the player must complete before the next tier opens."""
        return min(self.options.mission_tier_unlock_count.value, sum(1 for m in self.missions if m.tier == tier))

    def shop_missions_needed(self, index: int) -> int:
        """Completed missions needed before shop slot `index` (cheapest first) becomes visible.

        A first share of the slots is open from the start, and the rest open in even steps with each completed
        mission until the whole shop is open.
        """
        slots = len(self.shop_prices)
        full = max(1, math.ceil(len(self.missions) * SHOP_FULLY_OPEN_MISSION_SHARE))
        for done in range(full):
            if slots * (done + 1) // (full + 1) > index:
                return done
        return full

    def _choose_goal(self) -> Dict[str, int]:
        """The goal requirements for this seed, where 0 means a requirement is off, and the monument's cost."""
        o = self.options
        goal = {
            "company_value": o.goal_company_value.resolve(),
            "town_population": o.goal_town_population.resolve(),
            "vehicle_count": o.goal_vehicle_count.resolve(),
            "cargo_delivered": o.goal_cargo_delivered.resolve(),
            "yearly_profit": o.goal_yearly_profit.resolve(),
            "missions": o.goal_missions_completed.resolve(len(self.missions)),
            "figurines": o.goal_miniature_figurines.resolve(o.miniature_figurine_count.value),
            "monument_cost": o.monument_cost.value,
        }
        goal["figurine_count"] = o.miniature_figurine_count.value if goal["figurines"] > 0 else 0
        return goal

    def win_missions_needed(self) -> int:
        return self.goal["missions"]

    def create_regions(self) -> None:
        menu = Region("Menu", self.player, self.multiworld)
        self.multiworld.regions.append(menu)

        # Events mark each cargo that can be produced and carried, which many other rules build on.
        for label in sorted(self.logic.deliverable_cargoes):
            name = deliverable_event(self.logic.climate.cargo_name(label))
            event = OpenTTDLocation(self.player, name, None, menu)
            event.access_rule = self.logic.deliverable_rule(label)
            event.place_locked_item(self._create_event(name))
            menu.locations.append(event)

        for mission in self.missions:
            location = OpenTTDLocation(self.player, mission.location, LOCATION_NAME_TO_ID[mission.location], menu)
            location.access_rule = mission_rule(self, mission.tier, mission.kind, mission.cargo, mission.vehicle_type)
            menu.locations.append(location)

            # A twin event lets other rules count completed missions per tier.
            event = OpenTTDLocation(self.player, f"{mission.location} Completed", None, menu)
            event.access_rule = location.access_rule
            event.place_locked_item(self._create_event(tier_done_item(mission.tier)))
            menu.locations.append(event)

        for index in range(len(self.shop_prices)):
            name = shop_location_name(index + 1)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            location.access_rule = shop_rule(self, index, len(self.shop_prices))
            # Buying your own money with money would be pointless.
            location.item_rule = lambda item, player=self.player: not (item.player == player and item.name in MONEY_ITEMS)
            menu.locations.append(location)

        # Stars can be collected without help, but are never required before they can be seen properly.
        for number in range(1, self.star_count() + 1):
            name = star_location_name(number)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            location.access_rule = lambda state, player=self.player: state.has(STAR_VISIBILITY, player)
            menu.locations.append(location)

        # A ruin needs a vehicle for each cargo it asks for, and a network about the size of a medium mission's.
        for number, cargoes in enumerate(self.ruins, start=1):
            name = ruin_location_name(number)
            location = OpenTTDLocation(self.player, name, LOCATION_NAME_TO_ID[name], menu)
            carry_rules = [self.logic.requirement_rule((REQ_CARGO,), label) for label, _ in cargoes]
            location.access_rule = all_of(*carry_rules, self.logic.fleet_rule(self.fleet_share("medium")))
            menu.locations.append(location)

        victory = OpenTTDLocation(self.player, "Victory", None, menu)
        victory.access_rule = victory_rule(self)
        victory.place_locked_item(self._create_event("Victory"))
        menu.locations.append(victory)
        self.multiworld.completion_condition[self.player] = lambda state: state.has("Victory", self.player)

    def _create_event(self, name: str) -> Item:
        return OpenTTDItem(name, ItemClassification.progression, None, self.player)

    def create_item(self, name: str) -> Item:
        classification = classification_of(name)
        if classification == ItemClassification.progression and name in self._unexpected_infra():
            classification = ItemClassification.useful
        return OpenTTDItem(name, classification, ITEM_NAME_TO_ID[name], self.player)

    def _unexpected_infra(self) -> set:
        """Infrastructure items that logic never needs, because their expectation option is Never."""
        return {item for name, items in INFRA_EXPECTATION_ITEMS.items()
                if self.infra_expected_from(name) is None for item in items}

    def create_items(self) -> None:
        for name in self.starting_items:
            self.multiworld.push_precollected(self.create_item(name))

        pool: List[Item] = []
        for name, count in self._pool_counts().items():
            pool.extend(self.create_item(name) for _ in range(count))
        location_count = len(self.missions) + len(self.shop_prices) + self.star_count() + len(self.ruins)
        if len(pool) > location_count:
            raise RuntimeError(f"{self.player_name}: {len(pool)} items for {location_count} locations")
        pool.extend(self.create_filler() for _ in range(location_count - len(pool)))
        self.multiworld.itempool.extend(pool)

    def get_filler_item_name(self) -> str:
        weights = self.options.filler_weights.value
        return self.random.choices([u.name for u in UTILITY_ITEMS],
                                   weights=[weights.get(u.name, 0) for u in UTILITY_ITEMS])[0]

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

    def fill_slot_data(self) -> Dict[str, Any]:
        def engine_ref(engine: Engine) -> List[Any]:
            return [engine.type, engine.grfid, engine.local_id]

        return {
            "version": SLOT_DATA_VERSION,
            "world_seed": self.world_seed,
            "settings": {name: getattr(self.options, name).value for name in WORLD_SETTING_OPTIONS},
            "firs_economy": -1 if self.firs_economy is None else self.firs_economy,
            "vehicle_unlock_mode": self.unlocks.mode,
            "chains": {str(ITEM_NAME_TO_ID[item]): [[engine_ref(e) for e in tier] for tier in tiers]
                       for item, tiers in self.unlocks.chains.items()},
            "engine_items": {str(ITEM_NAME_TO_ID[item]): engine_ref(e)
                             for item, e in self.unlocks.single_items.items()},
            "effects": {str(item.item_id): self._effect(item) for item in EFFECT_ITEMS},
            "cargolock": bool(self.options.cargolock.value),
            "cargo_items": {str(ITEM_NAME_TO_ID[self.logic.cargo_item(label)]): label
                            for label in sorted(self.logic.deliverable_cargoes)},
            "infra": self.infra.slot_data(ITEM_NAME_TO_ID),
            "missions": [m.to_slot_data(LOCATION_NAME_TO_ID[m.location]) for m in self.missions],
            "tier_unlock_count": {tier: self.tier_gate_count(tier) for tier in TIERS},
            "shop": [{"location": LOCATION_NAME_TO_ID[shop_location_name(i + 1)], "price": price,
                      "missions": self.shop_missions_needed(i)}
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
