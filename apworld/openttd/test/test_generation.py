"""Generation across the options that change the shape of the item pool and the logic."""

from . import OpenTTDTestBase


class TestDefaults(OpenTTDTestBase):
    """The default options produce a seed that can be beaten (checked by the base class)."""


class TestWideYearShuffle(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "progressive_per_class",
               "progressive_year_shuffle": {"trains": 50, "road": 50, "ships": 50, "aircraft": 50}}


class TestPerRole(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "progressive_per_role"}


class TestIndividualWithWagons(OpenTTDTestBase):
    options = {"vehicle_unlock_mode": "individual", "enable_wagon_unlocks": True}


class TestToyland(OpenTTDTestBase):
    options = {"landscape": "toyland", "starting_vehicle_type": "ship"}


class TestEverythingLocked(OpenTTDTestBase):
    options = {
        "enable_rail_direction_unlocks": True,
        "enable_road_direction_unlocks": True,
        "enable_wagon_unlocks": True,
        "tree_unlocks": "full",
        "starting_vehicle_type": "train",
    }


class TestFirs(OpenTTDTestBase):
    options = {"landscape": "arctic", "enable_firs": True, "firs_economy": "steeltown"}


class TestSmallSeed(OpenTTDTestBase):
    options = {"mission_count": 20, "shop_slots": 0, "enable_stars": False, "ruin_count": 0, "trap_count": 0,
               "speed_boost_count": 0}
