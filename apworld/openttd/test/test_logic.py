"""Rules that encode specific design decisions."""

from . import OpenTTDTestBase


class TestStarsNeedVisibility(OpenTTDTestBase):
    options = {"enable_stars": True, "star_count": 10}

    def test_stars_locked_until_first_visibility(self) -> None:
        self.assertFalse(self.can_reach_location("Star 1"))
        self.collect_by_name("Progressive Star Visibility")
        self.assertTrue(self.can_reach_location("Star 1"))


class TestLargePlanesNeedLargeAirports(OpenTTDTestBase):
    options = {"enable_airport_unlocks": True, "vehicle_unlock_mode": "individual", "starting_vehicle_type": "train"}

    def test_large_plane_needs_large_airport(self) -> None:
        logic = self.world.logic
        large = next(e for e in self.world.unlocks.climate.engines if e.type == "aircraft" and e.is_large)
        alternatives = [dict(a) for a in logic.engine_alternatives("aircraft") if large.item_name in dict(a)]
        self.assertTrue(alternatives)
        for alternative in alternatives:
            self.assertNotIn("Small Airport", alternative)
            self.assertNotIn("Commuter Airport", alternative)
            self.assertNotIn("Heliport", alternative)


class TestYearShuffleBounds(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "progressive_per_class",
               "progressive_year_shuffle": {"trains": 0, "road": 3, "aircraft": 10}}

    def test_engines_stay_near_their_year(self) -> None:
        """An engine never comes before another introduced more than twice its class's shuffle range later."""
        years = {"Progressive Rail Vehicle": 0, "Progressive Road Vehicle": 3, "Progressive Aircraft": 10,
                 "Progressive Ship": 5}  # Ships are left out of the options, so they use the default.
        for item, tiers in self.world.unlocks.chains.items():
            chain = [engine for tier in tiers for engine in tier]
            limit = 2 * years[item] * 365.25 + 1
            for i, earlier in enumerate(chain):
                for later in chain[i + 1:]:
                    self.assertLess(earlier.intro_date - later.intro_date, limit, item)

    def test_shuffle_changes_order(self) -> None:
        """Across the chains, at least one pair is out of strict historical order."""
        for seed in range(5):
            self.world_setup(seed)
            chains = [[engine for tier in tiers for engine in tier] for tiers in self.world.unlocks.chains.values()]
            swapped = any(a.intro_date > b.intro_date for chain in chains for a, b in zip(chain, chain[1:]))
            if swapped:
                return
        self.fail("five seeds in a row kept strict historical order")


class TestTierGates(OpenTTDTestBase):
    options = {"mission_tier_unlock_count": 5}

    def test_medium_needs_easy_completions(self) -> None:
        """With every item but no completed easy missions, the medium tier stays shut."""
        state = self.multiworld.get_all_state()
        state.prog_items[self.player]["Easy Mission Completed"] = 0
        self.assertFalse(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))
        state.prog_items[self.player]["Easy Mission Completed"] = 5
        self.assertTrue(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))


class TestItemCounts(OpenTTDTestBase):
    options = {"progressive_item_count_preset": "custom",
               "progressive_item_counts": {"trains": 3, "road": 500, "ships": 1, "aircraft": 4}}

    def test_counts_are_capped_and_tiers_even(self) -> None:
        climate = self.world.unlocks.climate
        expected = {"Progressive Rail Vehicle": 3, "Progressive Road Vehicle": len(climate.engines_of_type("road")),
                    "Progressive Ship": 1, "Progressive Aircraft": 4}
        for item, tiers in self.world.unlocks.chains.items():
            self.assertEqual(len(tiers), expected[item], item)
            sizes = [len(tier) for tier in tiers]
            self.assertLessEqual(max(sizes) - min(sizes), 1, item)
            self.assertEqual(self.world.unlocks.item_counts()[item], expected[item])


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
    options = {"terraform_expected_from": "never", "crossings_expected_from": "medium",
               "enable_canal_unlocks": True, "canals_expected_from": "never"}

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
