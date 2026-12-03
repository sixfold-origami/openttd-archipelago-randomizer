"""Generation across the options that change the shape of the item pool and the logic."""

from . import OpenTTDTestBase


class TestDefaults(OpenTTDTestBase):
    """The default options produce a seed that can be beaten (checked by the base class)."""


class TestWideYearShuffle(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "progressive_per_class",
               "progressive_year_shuffle": {"trains": 50, "road": 50, "ships": 50, "aircraft": 50}}


class TestCargolockCounts(OpenTTDTestBase):
    options = {"progressive_item_count_preset": "cargolock"}


class TestIndividual(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "individual"}


class TestNoCargosanity(OpenTTDTestBase):
    options = {"cargosanity": False}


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
