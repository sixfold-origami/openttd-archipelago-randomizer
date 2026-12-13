"""Rules that encode specific design decisions."""

from . import OpenTTDTestBase
from ..vehicles import CLASS_ITEM_NAMES


class TestStarsNeedVisibility(OpenTTDTestBase):
    options = {"enable_stars": True, "star_count": 10}

    def test_stars_locked_until_first_visibility(self) -> None:
        self.assertFalse(self.can_reach_location("Star 1"))
        self.collect_by_name("Progressive Star Visibility")
        self.assertTrue(self.can_reach_location("Star 1"))


class TestStartingPacks(OpenTTDTestBase):
    options = {"starting_vehicle_packs": 3, "starting_vehicle_type": "train"}

    def test_start_with_packs_of_the_chosen_class(self) -> None:
        packs = [item for item in self.world.starting_items if item in CLASS_ITEM_NAMES.values()]
        self.assertEqual(packs, [CLASS_ITEM_NAMES["train"]] * 3)


class TestCargolockChains(OpenTTDTestBase):
    options = {"landscape": "temperate", "starting_vehicle_type": "train"}

    def _can_deliver(self, cargo: str, *permits: str) -> bool:
        items = {CLASS_ITEM_NAMES["train"]: 1, **{f"{name} Transportation Permit": 1 for name in permits}}
        return any(all(items.get(name, 0) >= count for name, count in alternative)
                   for alternative in self.world.logic.deliver_alternatives(cargo))

    def test_goods_need_an_input(self) -> None:
        """Goods only count as deliverable once a factory, sawmill or refinery input can be delivered."""
        self.assertFalse(self._can_deliver("GOOD", "Goods"))
        self.assertFalse(self._can_deliver("GOOD", "Goods", "Coal"))
        self.assertTrue(self._can_deliver("GOOD", "Goods", "Wood"))
        self.assertFalse(self._can_deliver("GOOD", "Goods", "Steel"))
        self.assertTrue(self._can_deliver("GOOD", "Goods", "Steel", "Iron Ore"))

    def test_cargo_needs_its_item(self) -> None:
        self.assertTrue(self._can_deliver("WOOD", "Wood"))
        self.assertFalse(self._can_deliver("WOOD", "Coal"))

    def test_start_with_a_cargo(self) -> None:
        self.assertTrue(set(self.world.starting_items) & set(self.world.cargo_items))


class TestShopSchedule(OpenTTDTestBase):
    options = {"contract_rounds": 3, "shop_slots": 60}

    def test_shop_fully_open_with_the_last_round(self) -> None:
        needed = [self.world.shop_tiers_needed(i) for i in range(len(self.world.shop_prices))]
        self.assertEqual(needed[0], 0)
        self.assertEqual(max(needed), 20)
        self.assertEqual(needed, sorted(needed))


class TestRandomStartingCargo(OpenTTDTestBase):
    options = {"starting_vehicle_type": "train"}

    def starting_permits(self, seeds: int) -> set:
        permits = set()
        for seed in range(seeds):
            self.world_setup(seed)
            permits.update(set(self.world.starting_items) & set(self.world.cargo_items))
        return permits

    def test_any_primary_cargo_can_be_first(self) -> None:
        """Every primary cargo has a chance, except Valuables: without a big town there is no bank to bring them to."""
        expected = {self.world.logic.cargo_item(label) for label in self.world.logic.primary_cargoes}
        self.assertEqual(self.starting_permits(150), expected - {"Valuables Transportation Permit"})


class TestStartingCargoWithoutIndustries(TestRandomStartingCargo):
    options = {"starting_vehicle_type": "train", "industry_density": "fund_only"}

    def test_any_primary_cargo_can_be_first(self) -> None:
        """Only what towns produce can be carried on a map without industries."""
        self.assertEqual(self.starting_permits(50), {"Passengers Transportation Permit", "Mail Transportation Permit"})


class TestStartingCargo(OpenTTDTestBase):
    options = {"starting_cargo_type": "coal", "starting_vehicle_type": "road_vehicle"}

    def test_start_with_chosen_cargo(self) -> None:
        self.assertIn("Coal Transportation Permit", self.world.starting_items)
        road = self.world.logic.carry_alternatives("road", "COAL")
        owned = set(self.world.starting_items)
        self.assertTrue(any(all(item in owned for item, _ in alt) for alt in road))


class TestFillerWeights(OpenTTDTestBase):
    options = {"filler_weights": {"Civic Honours": 1}, "trap_frequency": 0, "shop_slots": 200}

    def test_only_weighted_filler(self) -> None:
        fillers = {i.name for i in self.multiworld.itempool if i.player == self.player and i.name in
                   {"Cash Injection £50,000", "Civic Honours", "Industry Boost"}}
        self.assertEqual(fillers, {"Civic Honours"})


class TestFigurineGoal(OpenTTDTestBase):
    options = {"goal_miniature_figurines": 60, "miniature_figurine_count": 20, "goal_contract_tiers": "off"}

    def test_figurines_in_pool_and_needed(self) -> None:
        figurines = [i for i in self.multiworld.itempool if i.player == self.player and i.name == "Miniature Train Figurine"]
        self.assertEqual(len(figurines), 20)
        state = self.multiworld.get_all_state()
        self.assertTrue(self.multiworld.get_location("Victory", self.player).can_reach(state))
        state.prog_items[self.player]["Miniature Train Figurine"] = 11
        self.assertFalse(self.multiworld.get_location("Victory", self.player).can_reach(state))


class TestGoalPercentages(OpenTTDTestBase):
    options = {"goal_contract_tiers": 25, "goal_miniature_figurines": 100, "miniature_figurine_count": 10,
               "goal_vehicle_count": "off"}

    def test_percentages_resolve(self) -> None:
        goal = self.world.goal
        self.assertEqual(goal["contract_tiers"], round(self.world.contract_tier_count() * 0.25))
        self.assertEqual(goal["figurines"], 10)
        self.assertEqual(goal["vehicle_count"], 0)
