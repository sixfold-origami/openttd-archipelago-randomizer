"""Rules that encode specific design decisions."""

from BaseClasses import CollectionState

from . import OpenTTDTestBase
from ..missions import REQ_ANY, REQ_CARGO, REQ_CLASS
from ..vehicles import CLASS_ITEM_NAMES


class TestStarsNeedVisibility(OpenTTDTestBase):
    options = {"enable_stars": True, "star_count": 10}

    def test_stars_locked_until_first_visibility(self) -> None:
        self.assertFalse(self.can_reach_location("Star 1"))
        self.collect_by_name("Progressive Star Visibility")
        self.assertTrue(self.can_reach_location("Star 1"))


class TestTierGates(OpenTTDTestBase):
    options = {"mission_tier_unlock_count": 5}

    def test_medium_needs_easy_completions(self) -> None:
        """With every item but no completed easy missions, the medium tier stays shut."""
        state = self.multiworld.get_all_state()
        state.prog_items[self.player]["Easy Mission Completed"] = 0
        self.assertFalse(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))
        state.prog_items[self.player]["Easy Mission Completed"] = 5
        self.assertTrue(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))


class TestStartingPacks(OpenTTDTestBase):
    options = {"starting_vehicle_packs": 3, "starting_vehicle_type": "train"}

    def test_start_with_packs_of_the_chosen_class(self) -> None:
        packs = [item for item in self.world.starting_items if item in CLASS_ITEM_NAMES.values()]
        self.assertEqual(packs, [CLASS_ITEM_NAMES["train"]] * 3)


class TestExpectedPacks(OpenTTDTestBase):
    options = {"landscape": "temperate", "expected_vehicle_packs": {"easy": 1, "medium": 1, "hard": 2, "extreme": 4}}

    def _state_with(self, **packs: int) -> CollectionState:
        """Everything collected, but only the given number of packs of each vehicle class."""
        state = self.multiworld.get_all_state()
        for vehicle_type, item in CLASS_ITEM_NAMES.items():
            state.prog_items[self.player][item] = packs.get(vehicle_type, 0)
        return state

    def test_packs_must_be_of_one_class(self) -> None:
        rule = self.world.logic.fleet_rule(2, (REQ_ANY,))
        self.assertFalse(rule(self._state_with(train=1, road=1, ship=1, aircraft=1)))
        self.assertTrue(rule(self._state_with(ship=2)))

    def test_packs_must_be_of_a_class_that_carries_the_cargo(self) -> None:
        rule = self.world.logic.fleet_rule(2, (REQ_CARGO,), "COAL")
        self.assertFalse(rule(self._state_with(aircraft=4, road=1)))
        self.assertTrue(rule(self._state_with(road=2)))

    def test_small_classes_expect_all_their_packs(self) -> None:
        rule = self.world.logic.fleet_rule(4, (REQ_CLASS, "ship"))
        self.assertFalse(rule(self._state_with(ship=1, train=5)))
        self.assertTrue(rule(self._state_with(ship=2)))


class TestCargolockChains(OpenTTDTestBase):
    options = {"cargolock": True, "landscape": "temperate", "starting_vehicle_type": "train"}

    def test_goods_need_an_input(self) -> None:
        """Goods only count as deliverable once a factory, sawmill or refinery input can be delivered."""
        logic = self.world.logic
        state = self.multiworld.get_all_state()
        for name in ("Wood", "Oil", "Livestock", "Grain", "Steel"):
            state.prog_items[self.player]["Can Deliver " + name] = 0
        self.assertFalse(logic.deliverable_rule("GOOD")(state))
        state.prog_items[self.player]["Can Deliver Wood"] = 1
        self.assertTrue(logic.deliverable_rule("GOOD")(state))

    def test_cargo_needs_its_item(self) -> None:
        logic = self.world.logic
        state = self.multiworld.get_all_state()
        self.assertTrue(logic.deliverable_rule("WOOD")(state))
        state.prog_items[self.player]["Wood Transportation Permit"] = 0
        self.assertFalse(logic.deliverable_rule("WOOD")(state))

    def test_start_with_a_cargo(self) -> None:
        self.assertTrue(set(self.world.starting_items) & set(self.world.cargo_items))


class TestShopSchedule(OpenTTDTestBase):
    options = {"mission_count": 80, "shop_slots": 40}

    def test_shop_fully_open_after_a_quarter(self) -> None:
        needed = [self.world.shop_missions_needed(i) for i in range(len(self.world.shop_prices))]
        self.assertEqual(needed[0], 0)
        self.assertEqual(max(needed), 20)
        self.assertEqual(needed, sorted(needed))


class TestInfraExpectations(OpenTTDTestBase):
    options = {"enable_bridge_unlocks": True, "enable_tunnel_unlocks": True,
               "enable_canal_unlocks": True, "enable_terraform_unlocks": True,
               "terraform_expected_from": "never", "crossings_expected_from": "medium",
               "canals_expected_from": "never"}

    def test_unexpected_infra_is_not_progression(self) -> None:
        self.assertFalse(self.world.create_item("Terraforming").advancement)
        self.assertFalse(self.world.create_item("Canal Construction").advancement)
        self.assertTrue(self.world.create_item("Tunnel Construction").advancement)

    def test_crossing_needed_from_medium(self) -> None:
        state = self.multiworld.get_all_state()
        for name in ("Progressive Bridge", "Tunnel Construction"):
            state.prog_items[self.player][name] = 0
        medium = next(m for m in self.world.missions if m.tier == "medium")
        easy = next(m for m in self.world.missions if m.tier == "easy")
        self.assertFalse(self.multiworld.get_location(medium.location, self.player).can_reach(state))
        self.assertTrue(self.multiworld.get_location(easy.location, self.player).can_reach(state))


class TestStartingCargo(OpenTTDTestBase):
    options = {"starting_cargo_type": "coal", "cargolock": True, "starting_vehicle_type": "road_vehicle"}

    def test_start_with_chosen_cargo(self) -> None:
        self.assertIn("Coal Transportation Permit", self.world.starting_items)
        road = self.world.logic.carry_alternatives("road", "COAL")
        owned = set(self.world.starting_items)
        self.assertTrue(any(all(item in owned for item, _ in alt) for alt in road))


class TestCargoByVehicleMissions(OpenTTDTestBase):
    options = {"mission_count": 400}

    def test_missions_name_a_class_that_can_carry_the_cargo(self) -> None:
        missions = [m for m in self.world.missions if m.kind == "cargo_by_vehicle"]
        self.assertTrue(missions)
        for m in missions:
            self.assertTrue(self.world.logic.vehicle_alternatives(m.vehicle_type, m.cargo), m.text)
            self.assertNotIn("{", m.text)


class TestFillerWeights(OpenTTDTestBase):
    options = {"filler_weights": {"Civic Honours": 1}, "trap_frequency": 0, "shop_slots": 200}

    def test_only_weighted_filler(self) -> None:
        fillers = {i.name for i in self.multiworld.itempool if i.player == self.player and i.name in
                   {"Cash Injection £50,000", "Civic Honours", "Industry Boost"}}
        self.assertEqual(fillers, {"Civic Honours"})


class TestFigurineGoal(OpenTTDTestBase):
    options = {"goal_miniature_figurines": 60, "miniature_figurine_count": 20, "goal_missions_completed": "off"}

    def test_figurines_in_pool_and_needed(self) -> None:
        figurines = [i for i in self.multiworld.itempool if i.player == self.player and i.name == "Miniature Train Figurine"]
        self.assertEqual(len(figurines), 20)
        state = self.multiworld.get_all_state()
        self.assertTrue(self.multiworld.get_location("Victory", self.player).can_reach(state))
        state.prog_items[self.player]["Miniature Train Figurine"] = 11
        self.assertFalse(self.multiworld.get_location("Victory", self.player).can_reach(state))


class TestGoalPercentages(OpenTTDTestBase):
    options = {"goal_missions_completed": 25, "goal_miniature_figurines": 100, "miniature_figurine_count": 10,
               "goal_vehicle_count": "off"}

    def test_percentages_resolve(self) -> None:
        goal = self.world.goal
        self.assertEqual(goal["missions"], round(len(self.world.missions) * 0.25))
        self.assertEqual(goal["figurines"], 10)
        self.assertEqual(goal["vehicle_count"], 0)
