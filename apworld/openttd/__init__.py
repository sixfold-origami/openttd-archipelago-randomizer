"""Archipelago world for OpenTTD."""

from __future__ import annotations

import math
from collections import Counter
from typing import Any, Dict, List, Optional, Tuple

from BaseClasses import Item, ItemClassification, Location, Region, Tutorial
from Options import OptionError
from worlds.AutoWorld import WebWorld, World

from .data import LANDSCAPES, VEHICLE_TYPES, Engine, data_name, load_climate
from .infrastructure import InfraPlan
from .items import (EFFECT_ITEMS, GAME_NAME, ITEM_NAME_GROUPS, ITEM_NAME_TO_ID, SPEED_BOOST, STAR_VISIBILITY,
                    STAR_VISIBILITY_LEVELS, TRAP_ITEMS, UTILITY_ITEMS, OpenTTDItem, classification_of)
from .locations import (LOCATION_NAME_TO_ID, SHOP_FREE_SLOTS, SHOP_SLOTS_PER_MISSION, ruin_location_name,
                        shop_location_name, star_location_name)
from .missions import MISSION_KINDS_BY_KEY, TIERS, Mission, generate_missions, max_towns_on_map, tier_counts
from .options import OpenTTDOptions, option_groups
from .rules import (TIER_FLEET_SHARE, OpenTTDLogic, all_of, mission_rule, shop_rule, tier_done_item, victory_rule)
from .vehicles import MODE_PER_CLASS, MODE_PER_ROLE, MODE_INDIVIDUAL, VehicleUnlocks, build_vehicle_unlocks

SLOT_DATA_VERSION = 1

VEHICLE_MODES = (MODE_PER_CLASS, MODE_PER_ROLE, MODE_INDIVIDUAL)

# Option value of StartingVehicleType mapped to a vehicle class; 0 ("any") picks at random.
STARTING_VEHICLE_TYPES = {1: "train", 2: "road", 3: "aircraft", 4: "ship"}

# Units of each cargo a ruin asks for, before rounding.
RUIN_AMOUNT_RANGE = (300, 2_000)

# Starting passenger service is preferred, unless it costs more than this many extra items compared to any cargo.
STARTING_PASSENGER_MAX_EXTRA_COST = 1

SHOP_PRICE_RANGES = [
    (10_000, 500_000), (50_000, 1_000_000), (100_000, 5_000_000), (500_000, 15_000_000),
    (1_000_000, 50_000_000), (5_000_000, 150_000_000), (10_000_000, 500_000_000),
]

STARTING_CASH_BONUS = [0, 50_000, 200_000, 500_000, 2_000_000]

# (company_value, town_population, vehicle_count, cargo_delivered, yearly_profit, missions) per WinDifficulty.
WIN_PRESETS = [
    (1_500_000, 50_000, 40, 1_500_000, 1_000_000, 20),
    (5_000_000, 100_000, 80, 3_000_000, 3_000_000, 40),
    (10_000_000, 150_000, 120, 6_000_000, 10_000_000, 50),
    (20_000_000, 200_000, 160, 9_000_000, 15_000_000, 60),
    (30_000_000, 300_000, 200, 12_000_000, 20_000_000, 70),
    (40_000_000, 400_000, 240, 15_000_000, 25_000_000, 80),
    (50_000_000, 500_000, 280, 20_000_000, 30_000_000, 80),
    (60_000_000, 600_000, 320, 25_000_000, 35_000_000, 80),
    (70_000_000, 700_000, 360, 30_000_000, 40_000_000, 80),
    (80_000_000, 800_000, 400, 35_000_000, 50_000_000, 80),
]
WIN_DIFFICULTY_CUSTOM = 10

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
    starting_items: List[str]
    trap_names: List[str]
    shop_prices: List[int]
    world_seed: int
    ruins: List[List[Tuple[str, int]]]

    def generate_early(self) -> None:
        landscape = LANDSCAPES[self.options.landscape.value]
        self.firs_economy: Optional[int] = None
        if self.options.enable_firs.value and landscape != "toyland":
            self.firs_economy = self.options.firs_economy.value
        climate = load_climate(data_name(landscape, self.firs_economy))
        mode = VEHICLE_MODES[self.options.vehicle_unlock_mode.value]
        wagons_free = not self.options.enable_wagon_unlocks.value
        year_shuffle = {t: self.options.progressive_year_shuffle.years_for(t) for t in VEHICLE_TYPES}
        self.unlocks = build_vehicle_unlocks(mode, climate, wagons_free, self.random, year_shuffle)
        o = self.options
        self.infra = InfraPlan(
            rail_directions=bool(o.enable_rail_direction_unlocks.value), road_directions=bool(o.enable_road_direction_unlocks.value),
            signals=bool(o.enable_signal_unlocks.value), bridges=bool(o.enable_bridge_unlocks.value),
            tunnels=bool(o.enable_tunnel_unlocks.value), airports=bool(o.enable_airport_unlocks.value),
            terraform=bool(o.enable_terraform_unlocks.value), town_actions=bool(o.enable_town_action_unlocks.value),
            trees=o.tree_unlocks.current_key, landscape=o.landscape.value,
        )
        self.logic = OpenTTDLogic(self.player, self.unlocks, self.infra)
        self.world_seed = self.random.getrandbits(31)

        self.starting_items = self._choose_starting_items()

        max_towns = max_towns_on_map(self.options.map_size_x.map_bits, self.options.map_size_y.map_bits,
                                     self.options.number_towns.value)
        self.missions = generate_missions(self.random, climate, self.options.mission_count.value, max_towns,
                                          self.logic.is_feasible)

        self.trap_names = self._choose_traps()
        self.ruins = self._generate_ruins(climate)

        # Every non-padding item needs a location; the shop grows to make room when the missions alone are too few.
        pool_size = sum(self._pool_counts().values())
        other_locations = len(self.missions) + self.star_count() + len(self.ruins)
        shop_slots = max(self.options.shop_slots.value, pool_size - other_locations)
        low, high = SHOP_PRICE_RANGES[self.options.shop_price_tier.value]
        self.shop_prices = sorted(_round_price(math.exp(self.random.uniform(math.log(low), math.log(high))))
                                  for _ in range(shop_slots))

    def _choose_starting_items(self) -> List[str]:
        """Pick items that give the player `starting_vehicle_count` usable vehicles, preferring passenger service."""
        owned: Counter = Counter()
        chosen: List[str] = []
        fixed_type = STARTING_VEHICLE_TYPES.get(self.options.starting_vehicle_type.value)
        usable_types = [t for t in VEHICLE_TYPES if self.logic.carry_alternatives(t, None)]
        if fixed_type is not None and fixed_type not in usable_types:
            raise OptionError(f"{self.player_name}: no {fixed_type} vehicles exist in this climate")

        def extra_cost(alternative) -> int:
            return sum(max(0, count - owned[item]) for item, count in alternative)

        for pick in range(self.options.starting_vehicle_count.value):
            vehicle_type = fixed_type or self.random.choice(usable_types)
            # The first vehicle has to be able to carry something; later ones are simply one more engine.
            if pick == 0:
                candidates = [a for a in self.logic.carry_alternatives(vehicle_type, None) if extra_cost(a) > 0]
            else:
                candidates = [a for a in self.logic.engine_alternatives(vehicle_type) if extra_cost(a) > 0]
            if pick == 0:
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

    def _choose_traps(self) -> List[str]:
        """Draw the trap items, spread evenly over the traps the player enabled."""
        enabled = [item.name for option, item in TRAP_ITEMS.items() if getattr(self.options, option).value]
        if not enabled:
            return []
        count = self.options.trap_count.value
        traps = [enabled[i % len(enabled)] for i in range(count)]
        self.random.shuffle(traps)
        return traps

    def _pool_counts(self) -> Dict[str, int]:
        """Every item the pool must contain, apart from the utility items that pad it to the location count."""
        counts = Counter(self.unlocks.item_counts())
        counts.subtract(Counter(self.starting_items))
        counts[SPEED_BOOST.name] += self.options.speed_boost_count.value
        counts.update(self.trap_names)
        if self.star_count() > 0:
            counts[STAR_VISIBILITY] += STAR_VISIBILITY_LEVELS
        counts.update(self.infra.counts)
        return {name: count for name, count in counts.items() if count > 0}

    def tier_gate_count(self, tier: str) -> int:
        """Missions of `tier` the player must complete before the next tier opens."""
        return min(self.options.mission_tier_unlock_count.value, sum(1 for m in self.missions if m.tier == tier))

    def shop_missions_needed(self, index: int) -> int:
        """Completed missions needed before shop slot `index` (cheapest first) becomes visible."""
        if index < SHOP_FREE_SLOTS:
            return 0
        return (index - SHOP_FREE_SLOTS) // SHOP_SLOTS_PER_MISSION + 1

    def win_targets(self) -> Dict[str, int]:
        if self.options.win_difficulty.value == WIN_DIFFICULTY_CUSTOM:
            preset = (self.options.win_custom_company_value.value, self.options.win_custom_town_population.value,
                      self.options.win_custom_vehicle_count.value, self.options.win_custom_cargo_delivered.value,
                      self.options.win_custom_monthly_profit.value,
                      self.options.win_custom_missions_completed.value)
        else:
            preset = WIN_PRESETS[self.options.win_difficulty.value]
        keys = ("company_value", "town_population", "vehicle_count", "cargo_delivered", "yearly_profit", "missions")
        targets = dict(zip(keys, preset))
        targets["missions"] = min(targets["missions"], len(self.missions))
        return targets

    def win_missions_needed(self) -> int:
        return self.win_targets()["missions"]

    def create_regions(self) -> None:
        menu = Region("Menu", self.player, self.multiworld)
        self.multiworld.regions.append(menu)

        for mission in self.missions:
            location = OpenTTDLocation(self.player, mission.location, LOCATION_NAME_TO_ID[mission.location], menu)
            location.access_rule = mission_rule(self, mission.tier, mission.kind, mission.cargo)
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
            carry_rules = [self.logic.alternatives_rule(self.logic.requirement_alternatives(("cargo",), label))
                           for label, _ in cargoes]
            location.access_rule = all_of(*carry_rules, self.logic.fleet_rule(TIER_FLEET_SHARE["medium"]))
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
        location_count = len(self.missions) + len(self.shop_prices) + self.star_count() + len(self.ruins)
        if len(pool) > location_count:
            raise RuntimeError(f"{self.player_name}: {len(pool)} items for {location_count} locations")
        pool.extend(self.create_filler() for _ in range(location_count - len(pool)))
        self.multiworld.itempool.extend(pool)

    def get_filler_item_name(self) -> str:
        return self.random.choices([u.name for u in UTILITY_ITEMS], weights=[u.weight for u in UTILITY_ITEMS])[0]

    def fill_slot_data(self) -> Dict[str, Any]:
        def engine_ref(engine: Engine) -> List[Any]:
            return [engine.type, engine.grfid, engine.local_id]

        return {
            "version": SLOT_DATA_VERSION,
            "world_seed": self.world_seed,
            "settings": {name: getattr(self.options, name).value for name in WORLD_SETTING_OPTIONS},
            "firs_economy": -1 if self.firs_economy is None else self.firs_economy,
            "vehicle_unlock_mode": self.unlocks.mode,
            "wagons_free": self.unlocks.wagons_free,
            "chains": {str(ITEM_NAME_TO_ID[item]): [engine_ref(e) for e in chain]
                       for item, chain in self.unlocks.chains.items()},
            "engine_items": {str(ITEM_NAME_TO_ID[item]): engine_ref(e)
                             for item, e in self.unlocks.single_items.items()},
            "effects": {str(item.item_id): item.effect for item in EFFECT_ITEMS},
            "speed_boosts": self.options.speed_boost_count.value,
            "infra": self.infra.slot_data(ITEM_NAME_TO_ID),
            "missions": [m.to_slot_data(LOCATION_NAME_TO_ID[m.location]) for m in self.missions],
            "tier_unlock_count": {tier: self.tier_gate_count(tier) for tier in TIERS},
            "shop": [{"location": LOCATION_NAME_TO_ID[shop_location_name(i + 1)], "price": price}
                     for i, price in enumerate(self.shop_prices)],
            "shop_free_slots": SHOP_FREE_SLOTS,
            "shop_slots_per_mission": SHOP_SLOTS_PER_MISSION,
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
            "goal": self.win_targets(),
            "starting_cash_bonus": STARTING_CASH_BONUS[self.options.starting_cash_bonus.value],
            "death_link": bool(self.options.death_link.value),
        }


def _round_price(price: float) -> int:
    """Round a price to two significant figures so shop prices read as round numbers."""
    magnitude = 10 ** max(0, int(math.log10(price)) - 1)
    return int(round(price / magnitude) * magnitude)
