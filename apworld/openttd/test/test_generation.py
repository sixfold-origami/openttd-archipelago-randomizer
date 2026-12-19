"""Generation across the options that change the shape of the item pool and the logic."""

from Options import OptionError

from . import OpenTTDTestBase
from ..items import FIGURINE, MONEY_ITEMS
from ..locations import shop_location_name


class TestDefaults(OpenTTDTestBase):
    """The default options produce a seed that can be beaten (checked by the base class)."""


class TestToyland(OpenTTDTestBase):
    options = {"landscape": "toyland", "starting_vehicle_type": "ship"}


class TestEverythingLocked(OpenTTDTestBase):
    options = {
        "enable_bridge_unlocks": True,
        "enable_tunnel_unlocks": True,
        "enable_canal_unlocks": True,
        "enable_terraform_unlocks": True,
        "enable_rail_direction_unlocks": True,
        "enable_road_direction_unlocks": True,
        "tree_unlocks": "full",
        "starting_vehicle_type": "train",
    }


class TestFirs(OpenTTDTestBase):
    options = {"landscape": "arctic", "enable_firs": True, "firs_economy": "steeltown"}


class TestFirsHotCountry(OpenTTDTestBase):
    options = {"landscape": "tropical", "enable_firs": True, "firs_economy": "in_a_hot_country"}


class TestAllTraps(OpenTTDTestBase):
    options = {"trap_frequency": 100}


class TestSmallSeed(OpenTTDTestBase):
    options = {"contract_rounds": 1, "shop_slots": 0, "enable_stars": False, "ruin_count": 0, "trap_frequency": 0}


class TestNothingExpected(OpenTTDTestBase):
    options = {"expected_unlocks": 0}


class TestAlmostEverythingExpected(OpenTTDTestBase):
    options = {"expected_unlocks": 90, "contract_rounds": 2}


class TestLongGame(OpenTTDTestBase):
    options = {"contract_rounds": 5}


class TestStartingCoal(OpenTTDTestBase):
    options = {"starting_cargo_type": "Coal", "starting_vehicle_type": "train"}


class TestShopPriceRange(OpenTTDTestBase):
    options = {"shop_price_min": 2_000_000, "shop_price_max": 1_000_000, "starting_cash_bonus": 250_000}


class TestRandomGoal(OpenTTDTestBase):
    options = {"monument_cost": "random-high", "goal_cargo_types": "random-low", "goal_miniature_figurines": "random",
               "miniature_figurine_count": 40}


class TestHardestGoal(OpenTTDTestBase):
    options = {"goal_cargo_types": 30, "goal_miniature_figurines": 100}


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


class TestMoneyFitsOutsideTheShop(OpenTTDTestBase):
    """A shop much larger than the rest of the seed still leaves room for the money items it refuses."""

    options = {"contract_rounds": 1, "shop_slots": 200}

    def test_money_items_are_limited(self) -> None:
        money = [item for item in self.multiworld.itempool if item.name in MONEY_ITEMS]
        self.assertLessEqual(len(money), self.world.contract_tier_count() // 2)


class TestVehicleLimitBelowContracts(OpenTTDTestBase):
    """A vehicle limit lower than an Opinionated contract can ask for is refused rather than generating a seed."""
    options = {"max_trains": 100, "contract_length": 500, "starting_vehicle_type": "train"}

    def setUp(self) -> None:
        pass

    def test_refused(self) -> None:
        with self.assertRaises(OptionError):
            self.world_setup()
