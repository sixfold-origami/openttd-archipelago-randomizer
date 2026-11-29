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
        for item, chain in self.world.unlocks.chains.items():
            limit = 2 * years[item] * 365.25 + 1
            for i, earlier in enumerate(chain):
                for later in chain[i + 1:]:
                    self.assertLess(earlier.intro_date - later.intro_date, limit, item)

    def test_shuffle_changes_order(self) -> None:
        """Across the chains, at least one pair is out of strict historical order."""
        for seed in range(5):
            self.world_setup(seed)
            swapped = any(a.intro_date > b.intro_date
                          for chain in self.world.unlocks.chains.values() for a, b in zip(chain, chain[1:]))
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
