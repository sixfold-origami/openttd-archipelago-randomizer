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


class TestTierGates(OpenTTDTestBase):
    options = {"mission_tier_unlock_count": 5}

    def test_medium_needs_easy_completions(self) -> None:
        """With every item but no completed easy missions, the medium tier stays shut."""
        state = self.multiworld.get_all_state()
        state.prog_items[self.player]["Easy Mission Completed"] = 0
        self.assertFalse(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))
        state.prog_items[self.player]["Easy Mission Completed"] = 5
        self.assertTrue(self.multiworld.get_location("Medium Mission 1", self.player).can_reach(state))
