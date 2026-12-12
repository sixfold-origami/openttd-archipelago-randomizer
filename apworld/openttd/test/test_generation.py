"""Generation across the options that change the shape of the item pool and the logic."""

from . import OpenTTDTestBase
from ..items import FIGURINE, MONEY_ITEMS
from ..locations import shop_location_name


class TestDefaults(OpenTTDTestBase):
    """The default options produce a seed that can be beaten (checked by the base class)."""


class TestWideYearShuffle(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "progressive_per_class",
               "progressive_year_shuffle": {"trains": 50, "road": 50, "ships": 50, "aircraft": 50}}


class TestCargolockCounts(OpenTTDTestBase):
    options = {"progressive_item_count_preset": "cargolock"}


class TestIndividual(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "individual"}


class TestNoCargolock(OpenTTDTestBase):
    options = {"cargolock": False}


class TestToyland(OpenTTDTestBase):
    options = {"landscape": "toyland", "starting_vehicle_type": "ship"}


class TestEverythingLocked(OpenTTDTestBase):
    options = {
        "enable_rail_direction_unlocks": True,
        "enable_road_direction_unlocks": True,
        "tree_unlocks": "full",
        "starting_vehicle_type": "train",
    }


class TestFirs(OpenTTDTestBase):
    options = {"landscape": "arctic", "enable_firs": True, "firs_economy": "steeltown"}


class TestFirsHotCountry(OpenTTDTestBase):
    options = {"landscape": "tropical", "enable_firs": True, "firs_economy": "in_a_hot_country",
               "progressive_item_count_preset": "cargolock"}


class TestAllTraps(OpenTTDTestBase):
    options = {"trap_frequency": 100}


class TestSmallSeed(OpenTTDTestBase):
    options = {"mission_count": 20, "shop_slots": 0, "enable_stars": False, "ruin_count": 0, "trap_frequency": 0}


class TestNothingExpected(OpenTTDTestBase):
    options = {"crossings_expected_from": "never",
               "terraform_expected_from": "never", "canals_expected_from": "never",
               "expected_vehicle_unlocks": {"easy": 0, "medium": 0, "hard": 0, "extreme": 0}}


class TestEverythingExpectedEarly(OpenTTDTestBase):
    options = {"crossings_expected_from": "medium",
               "terraform_expected_from": "medium", "canals_expected_from": "medium",
               "expected_vehicle_unlocks": {"easy": 0, "medium": 30, "hard": 60, "extreme": 80}}


class TestStartingCoal(OpenTTDTestBase):
    options = {"starting_cargo_type": "Coal", "starting_vehicle_type": "train"}


class TestShopPriceRange(OpenTTDTestBase):
    options = {"shop_price_min": 2_000_000, "shop_price_max": 1_000_000, "starting_cash_bonus": 250_000}


class TestRandomGoal(OpenTTDTestBase):
    options = {"monument_cost": "random-high", "goal_company_value": "random-low", "goal_town_population": "off",
               "goal_vehicle_count": "random-middle", "goal_cargo_delivered": "off", "goal_yearly_profit": 500_000,
               "goal_missions_completed": "random-high", "goal_miniature_figurines": "random",
               "miniature_figurine_count": 40}


class TestRuins(OpenTTDTestBase):
    options = {"ruin_count": 15}


class TestShopRejectsOwnMoney(OpenTTDTestBase):
    options = {"shop_slots": 10}

    def test_shop_item_rule(self) -> None:
        """Shop slots refuse the player's own money items but accept their other items."""
        shop = self.multiworld.get_location(shop_location_name(1), self.player)
        for name in MONEY_ITEMS:
            self.assertFalse(shop.item_rule(self.world.create_item(name)), name)
        self.assertTrue(shop.item_rule(self.world.create_item(FIGURINE)))
