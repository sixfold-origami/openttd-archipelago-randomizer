"""Player options."""

from dataclasses import dataclass

from Options import (Choice, DeathLink, NamedRange, OptionCounter, OptionGroup, PerGameCommonOptions, Range,
                     TextChoice, Toggle)

from .items import TRAP_ITEMS, UTILITY_ITEMS

# Option keys of the per-class counters, by vehicle type.
CLASS_OPTION_KEYS = {"train": "trains", "road": "road", "ship": "ships", "aircraft": "aircraft"}


class VehicleUnlockMode(Choice):
    """How vehicles are unlocked.

    Progressive Per Class gives one progressive item each for rail, road, ships and aircraft, and every copy
    unlocks the next vehicles of that class in historical order; Individual makes every vehicle its own item.
    Train wagons are always available. Vehicles added by NewGRFs unlock with the base game vehicle of their class
    that is closest to them in introduction date."""
    display_name = "Vehicle Unlock Mode"
    option_progressive_per_class = 0
    option_individual = 1
    default = 0


class ProgressiveYearShuffle(OptionCounter):
    """Only used when Vehicle Unlock Mode is Progressive Per Class.
    Loosens the historical order of each class's unlocks: every vehicle can arrive as if it had been introduced
    up to this many years earlier or later than it really was. 0 keeps the strict historical order.
    Each class has its own value because their vehicles are spaced differently: trains arrive every 6 to 7
    years, aircraft every 2 to 3, and road vehicles in three bursts of about one a year."""
    display_name = "Progressive Year Shuffle"
    valid_keys = frozenset(["trains", "road", "ships", "aircraft"])
    min = 0
    max = 50
    default = {"trains": 18, "road": 5, "ships": 5, "aircraft": 10}

    def years_for(self, vehicle_type: str) -> int:
        """The shuffle for one vehicle class (train, road, ship or aircraft), falling back to the default."""
        key = CLASS_OPTION_KEYS[vehicle_type]
        return self.value.get(key, self.default[key])


class ProgressiveItemCountPreset(Choice):
    """How many copies of each progressive vehicle item there are, when Vehicle Unlock Mode is Progressive Per Class.

    Base Game gives one copy per base game vehicle of the class. Cargolock gives 5 rail, 4 road, 4 aircraft and
    3 ship copies, as in the OpenTTD Cargolock randomizer, and Custom uses Progressive Item Counts. With fewer
    copies than vehicles, each copy unlocks several vehicles at once."""
    display_name = "Progressive Item Count Preset"
    option_base_game = 0
    option_cargolock = 1
    option_custom = 2
    default = 0

    CARGOLOCK = {"trains": 5, "road": 4, "ships": 3, "aircraft": 4}


class ProgressiveItemCounts(OptionCounter):
    """How many copies of each class's progressive vehicle item there are, when the preset is Custom.

    A count above the number of base game vehicles in the class is lowered to that number."""
    display_name = "Progressive Item Counts"
    valid_keys = frozenset(CLASS_OPTION_KEYS.values())
    min = 1
    max = 500
    default = {"trains": 20, "road": 20, "ships": 7, "aircraft": 20}


class MissionCount(Range):
    """How many missions the seed contains, split across the easy, medium, hard and extreme tiers."""
    display_name = "Mission Count"
    range_start = 20
    range_end = 400
    default = 80


class MissionTierUnlockCount(Range):
    """How many missions of a tier must be completed before the next tier's missions open. 0 opens every tier
    from the start."""
    display_name = "Mission Tier Unlock Count"
    range_start = 0
    range_end = 20
    default = 5


class ShopSlots(Range):
    """How many purchasable slots the shop has. Some slots are open from the start, and more open with each
    completed mission until the whole shop is open once a quarter of the missions are done. Raised
    automatically when the seed has more items than locations."""
    display_name = "Shop Slots"
    range_start = 0
    range_end = 1000
    default = 40


class EnableStars(Toggle):
    """Scatter stars over the map that can be collected by clicking them. Each star is a location.
    Three Progressive Star Visibility items make stars easier to spot: first yellow, then bright magenta,
    and finally the Stars tab lists where every star on the map is. Stars are never required before the
    first Star Visibility item has been found."""
    display_name = "Enable Stars"
    default = 0


class StarCount(Range):
    """How many star locations the seed contains."""
    display_name = "Star Count"
    range_start = 5
    range_end = 500
    default = 50


class MaxActiveStars(Range):
    """How many stars can be on the map at once. New stars appear each month until this many are out."""
    display_name = "Max Active Stars"
    range_start = 1
    range_end = 50
    default = 10


class EnableFIRS(Toggle):
    """Replace the industries and cargo with FIRS (Firs Industry Replacement Set), which ships with the game.
    FIRS is not available on Toyland maps; there the option is ignored."""
    display_name = "Enable FIRS Industries"
    default = 0


class FIRSEconomy(Choice):
    """Which FIRS economy to use when FIRS is enabled.
    Temperate Basic, Arctic Basic and Tropic Basic are simplified chains suited to their climates.
    Steeltown is a heavy-industry economy built around steel. In A Hot Country is a tropical economy of
    plantations and mines."""
    display_name = "FIRS Economy"
    option_temperate_basic = 0
    option_arctic_basic = 1
    option_tropic_basic = 2
    option_steeltown = 3
    option_in_a_hot_country = 4
    default = 0


class EnableRailDirectionUnlocks(Toggle):
    """Lock every track piece of every rail type (straight NE-SW, straight NW-SE and the four curves) behind its
    own item. Mostly a challenge for the determined: you will spend a while unable to build curves."""
    display_name = "Enable Rail Direction Unlocks"
    default = 0


class EnableRoadDirectionUnlocks(Toggle):
    """Lock building road and tram pieces along each axis behind its own item."""
    display_name = "Enable Road Direction Unlocks"
    default = 0


class EnableSignalUnlocks(Toggle):
    """Lock signals behind Progressive Signals: block signals, then pre-signals, then path signals, then
    one-way path signals. Signals Expected From says when train missions expect them."""
    display_name = "Enable Signal Unlocks"
    default = 1


class EnableBridgeUnlocks(Toggle):
    """Lock bridges behind Progressive Bridge, which unlocks the bridge types one at a time from the simplest
    up. Crossings Expected From says when missions expect a bridge or a tunnel."""
    display_name = "Enable Bridge Unlocks"
    default = 1


class EnableTunnelUnlocks(Toggle):
    """Lock tunnels behind a Tunnel Construction item."""
    display_name = "Enable Tunnel Unlocks"
    default = 1


class EnableCanalUnlocks(Toggle):
    """Lock canals, ship locks and aqueducts behind a Canal Construction item. Canals Expected From says when
    ship missions expect it."""
    display_name = "Enable Canal Unlocks"
    default = 1


class ExpectedFrom(Choice):
    """The first mission tier whose missions may need a piece of infrastructure in logic, or never.

    Easy leaves very few checks open at the start, which can make a solo seed fail to generate."""
    option_easy = 0
    option_medium = 1
    option_hard = 2
    option_extreme = 3
    option_never = 4
    default = 4


class SignalsExpectedFrom(ExpectedFrom):
    """From which mission tier train missions expect Progressive Signals, when signals are locked.

    Never means signals are never needed in logic."""
    display_name = "Signals Expected From"
    default = 1


class CrossingsExpectedFrom(ExpectedFrom):
    """From which mission tier missions expect a bridge or a tunnel, when either is locked.

    The goal expects one too, unless this is Never."""
    display_name = "Crossings Expected From"
    default = 2


class TerraformExpectedFrom(ExpectedFrom):
    """From which mission tier missions expect Terraforming, when it is locked.

    The goal expects it too, unless this is Never."""
    display_name = "Terraforming Expected From"
    default = 3


class CanalsExpectedFrom(ExpectedFrom):
    """From which mission tier ship missions expect Canal Construction, when canals are locked.

    Never means canals are never needed in logic."""
    display_name = "Canals Expected From"
    default = 2


class ExpectedVehicleUnlocks(OptionCounter):
    """The percentage of all vehicle unlock items you are expected to have before each mission tier is in logic.

    A mission for one vehicle class also expects this percentage of that class's items. The goal and the most
    expensive shop slots use the extreme value, and ruins use the medium value. An easy value above 0 leaves
    very few checks open at the start, which can make a solo seed fail to generate."""
    display_name = "Expected Vehicle Unlocks"
    valid_keys = frozenset(["easy", "medium", "hard", "extreme"])
    min = 0
    max = 100
    default = {"easy": 0, "medium": 15, "hard": 35, "extreme": 55}


class EnableAirportUnlocks(Toggle):
    """Lock each airport type behind its own item. Aircraft only count in logic once an airport they can use
    is unlocked: helicopters can use any, planes need a runway, and large planes need more than a small or
    commuter airport."""
    display_name = "Enable Airport Unlocks"
    default = 1


class EnableTerraformUnlocks(Toggle):
    """Lock raising, lowering and levelling land behind a Terraforming item. Terraforming Expected From says
    when missions expect it."""
    display_name = "Enable Terraform Unlocks"
    default = 1


class EnableTownActionUnlocks(Toggle):
    """Lock town actions behind three items: publicity (advertising and statues), development (funding
    buildings and road reconstruction) and influence (exclusive rights and bribes)."""
    display_name = "Enable Town Action Unlocks"
    default = 1


class TreeUnlocks(Choice):
    """Lock planting trees.
    Off: plant any tree.
    Sets: unlock groups of related trees.
    Full: every tree is its own item. Enjoy your birch saplings."""
    display_name = "Tree Unlocks"
    option_off = 0
    option_sets = 1
    option_full = 2
    default = 0


class RuinCount(Range):
    """How many ruins the seed contains. Ruins appear near towns and are excavated by delivering the cargo
    they ask for to a station that covers them. Each ruin is a location. 0 turns ruins off."""
    display_name = "Ruin Count"
    range_start = 0
    range_end = 200
    default = 15


class MaxActiveRuins(Range):
    """How many ruins can be on the map at once."""
    display_name = "Max Active Ruins"
    range_start = 1
    range_end = 10
    default = 4


class RuinCargoTypesMin(Range):
    """The fewest different cargoes a ruin asks for."""
    display_name = "Ruin Cargo Types (Min)"
    range_start = 1
    range_end = 4
    default = 2


class RuinCargoTypesMax(Range):
    """The most different cargoes a ruin asks for."""
    display_name = "Ruin Cargo Types (Max)"
    range_start = 1
    range_end = 4
    default = 3


class TrapFrequency(Range):
    """The percentage of filler items that are replaced by traps."""
    display_name = "Trap Frequency"
    range_start = 0
    range_end = 100
    default = 10


class TrapWeights(OptionCounter):
    """How often each trap is picked when a filler item becomes a trap.

    0 turns a trap off. The disaster traps are the game's own disasters, which only strike when they find a
    target."""
    display_name = "Trap Weights"
    valid_keys = frozenset(item.name for item in TRAP_ITEMS)
    min = 0
    max = 100
    default = {item.name: item.weight for item in TRAP_ITEMS}


class RecessionMonths(Range):
    """How many months a Recession lasts."""
    display_name = "Recession Months"
    range_start = 1
    range_end = 24
    default = 3


class RecessionPaymentPercent(Range):
    """The percentage of the normal cargo payment that is paid during a Recession."""
    display_name = "Recession Payment Percent"
    range_start = 50
    range_end = 95
    default = 70


class MaintenanceSurgePercent(Range):
    """By how many percent a Maintenance Surge raises operating costs."""
    display_name = "Maintenance Surge Percent"
    range_start = 1
    range_end = 100
    default = 4


class MaintenanceSurgeMonths(Range):
    """How many months a Maintenance Surge lasts."""
    display_name = "Maintenance Surge Months"
    range_start = 1
    range_end = 24
    default = 3


class FuelShortageDays(Range):
    """How many days a Fuel Shortage lasts."""
    display_name = "Fuel Shortage Days"
    range_start = 1
    range_end = 365
    default = 30


class BreakdownCrisisMonths(Range):
    """How many months a Breakdown Crisis lasts."""
    display_name = "Breakdown Crisis Months"
    range_start = 1
    range_end = 24
    default = 3


class IndustryStrikeMonths(Range):
    """How many months an Industry Strike lasts."""
    display_name = "Industry Strike Months"
    range_start = 1
    range_end = 24
    default = 3


class ProductRecallPercent(Range):
    """The percentage of the vehicles you could buy that a Product Recall takes off the market."""
    display_name = "Product Recall Percent"
    range_start = 1
    range_end = 100
    default = 50


class ProductRecallMonths(Range):
    """How many months a Product Recall lasts."""
    display_name = "Product Recall Months"
    range_start = 1
    range_end = 24
    default = 6


class HighDemandMonths(Range):
    """How many months a High Demand Period lasts. A High Demand Period and a Recession cancel each other out."""
    display_name = "High Demand Months"
    range_start = 1
    range_end = 24
    default = 6


class HighDemandPaymentPercent(Range):
    """The percentage of the normal cargo payment that is paid during a High Demand Period."""
    display_name = "High Demand Payment Percent"
    range_start = 110
    range_end = 300
    default = 150


class IndustryBoostMonths(Range):
    """How many months an Industry Boost keeps an industry at its highest production."""
    display_name = "Industry Boost Months"
    range_start = 1
    range_end = 24
    default = 3


class FillerWeights(OptionCounter):
    """How often each utility item is picked when filling out the item pool.

    0 turns an item off, but at least one must stay on."""
    display_name = "Filler Weights"
    valid_keys = frozenset(item.name for item in UTILITY_ITEMS)
    min = 0
    max = 100
    default = {item.name: item.weight for item in UTILITY_ITEMS}


class Cargosanity(Toggle):
    """Lock every cargo behind its own item: vehicles will not load a cargo until it is unlocked. You start
    with a cargo your starting vehicles can carry."""
    display_name = "Cargosanity"
    default = 1


class OpenTTDDeathLink(DeathLink):
    """When one of your vehicles is destroyed, everyone with Death Link enabled is notified, and when someone
    else dies, one of your vehicles is destroyed."""


class StartingVehicleType(Choice):
    """Which vehicle type you start with.
    'any' picks randomly from all transport types.
    For all options, Starting Vehicle Count controls how many vehicles you receive."""
    display_name = "Starting Vehicle Type"
    option_any           = 0
    option_train         = 1
    option_road_vehicle  = 2
    option_aircraft      = 3
    option_ship          = 4
    default = 0


class StartingCargoType(TextChoice):
    """Which cargo your starting vehicles carry, by its name as it appears in game, such as Coal.

    Random picks one, preferring passengers when they are about as cheap to start with as anything else. The
    cargo must be produced without other cargo, so goods and the like cannot be chosen. With cargosanity you
    start with this cargo's item."""
    display_name = "Starting Cargo Type"
    option_random_cargo = 0
    alias_any = 0
    default = 0


class StartingVehicleCount(Range):
    """How many starting vehicles to receive.
    For 'any', vehicles are drawn from all transport types.
    For a specific type, all vehicles come from that type."""
    display_name = "Starting Vehicle Count"
    range_start = 1
    range_end   = 5
    default     = 2


class GoalAmount(NamedRange):
    """An amount the goal asks for, or off.

    With `percent` set, the value is a percentage of a total that the world supplies, such as the number of
    missions."""
    special_range_names = {"off": 0}
    range_start = 1
    percent = False

    def resolve(self, total: int = 0) -> int:
        """The amount for this seed; 0 means the requirement is off."""
        if self.value > 0 and self.percent:
            return max(1, round(total * self.value / 100))
        return self.value


class GoalCompanyValue(GoalAmount):
    """The company value, in pounds, you must have when you build the monument. Off removes this requirement."""
    display_name = "Goal: Company Value"
    range_start = 1_000_000
    range_end = 50_000_000
    default = 10_000_000


class GoalTownPopulation(GoalAmount):
    """The total population of all towns on the map when you build the monument.

    The game lowers it to 10,000 per town on the map, so a small map can still reach it."""
    display_name = "Goal: Town Population"
    range_start = 10_000
    range_end = 500_000
    default = 150_000


class GoalVehicleCount(GoalAmount):
    """How many vehicles you must have running when you build the monument."""
    display_name = "Goal: Vehicle Count"
    range_start = 10
    range_end = 280
    default = 120


class GoalCargoDelivered(GoalAmount):
    """How many units of cargo you must have delivered in total before you build the monument."""
    display_name = "Goal: Cargo Delivered"
    range_start = 100_000
    range_end = 20_000_000
    default = 6_000_000


class GoalYearlyProfit(GoalAmount):
    """The profit, in pounds, you must have made over the last four quarters when you build the monument."""
    display_name = "Goal: Yearly Profit"
    range_start = 100_000
    range_end = 30_000_000
    default = 10_000_000


class GoalMissionsCompleted(GoalAmount):
    """The percentage of the seed's missions you must complete before you can build the monument."""
    display_name = "Goal: Missions Completed Percentage"
    range_end = 100
    default = 60
    percent = True


class GoalMiniatureFigurines(GoalAmount):
    """The percentage of the Miniature Train Figurines you must find before you can build the monument.

    Figurines do nothing else, and are spread throughout the multiworld."""
    display_name = "Goal: Miniature Train Figurines Percentage"
    range_end = 100
    default = 50
    percent = True


class MiniatureFigurineCount(Range):
    """How many Miniature Train Figurines are in the item pool, when the goal asks for them."""
    display_name = "Miniature Figurine Count"
    range_start = 1
    range_end = 500
    default = 30


class MonumentCost(Range):
    """What the Best Transport Company in the World monument costs, in pounds.

    Building it in any town wins the game, but it cannot be built until every other goal requirement is met."""
    display_name = "Monument Cost"
    range_start = 100_000
    range_end = 20_000_000
    default = 5_000_000


class ShopPriceMin(Range):
    """The lowest price a shop slot can have, in pounds.

    Prices are drawn between the minimum and maximum, leaning towards the cheap end, and sorted so the shop
    opens with its cheapest slots."""
    display_name = "Shop Price Minimum"
    range_start = 1_000
    range_end = 1_000_000_000
    default = 10_000


class ShopPriceMax(Range):
    """The highest price a shop slot can have, in pounds.

    If it is below the minimum, the two are swapped."""
    display_name = "Shop Price Maximum"
    range_start = 1_000
    range_end = 1_000_000_000
    default = 500_000


class StartingCashBonus(Range):
    """Extra cash, in pounds, given to your company when the game starts, on top of any loan you take."""
    display_name = "Starting Cash Bonus"
    range_start = 0
    range_end = 100_000_000
    default = 0


class StartYear(Range):
    """The starting year for the game world. Default is 1950."""
    display_name = "Start Year"
    range_start = 1
    range_end   = 5_000_000
    default     = 1950


class MapSizeX(Choice):
    """Width of the generated map. Minimum 512 — smaller maps don't have enough towns and industries for named missions."""
    display_name = "Map Width"
    option_512  = 3
    option_1024 = 4
    option_2048 = 5
    option_4096 = 6
    default = 3  # 512

    @property
    def map_bits(self) -> int:
        return self.value + 6


class MapSizeY(Choice):
    """Height of the generated map. Minimum 512 — smaller maps don't have enough towns and industries for named missions."""
    display_name = "Map Height"
    option_512  = 3
    option_1024 = 4
    option_2048 = 5
    option_4096 = 6
    default = 3  # 512

    @property
    def map_bits(self) -> int:
        return self.value + 6


class Landscape(Choice):
    """The climate / landscape type for the game world."""
    display_name  = "Landscape"
    option_temperate = 0
    option_arctic    = 1
    option_tropical  = 2
    option_toyland   = 3
    default = 0


class LandGenerator(Choice):
    """Which terrain generator to use."""
    display_name        = "Land Generator"
    option_original     = 0
    option_terragenesis = 1
    default = 1


class TerrainType(Choice):
    """How mountainous the landscape is."""
    display_name       = "Terrain Type"
    option_very_flat   = 0
    option_flat        = 1
    option_hilly       = 2
    option_mountainous = 3
    option_alpinist    = 4
    default = 1


class SeaLevel(Choice):
    """Amount of water on the map."""
    display_name     = "Sea Level"
    option_very_low  = 0
    option_low       = 1
    option_medium    = 2
    option_high      = 3
    default = 1


class Rivers(Choice):
    """Amount of rivers generated on the map."""
    display_name  = "Rivers"
    option_none     = 0
    option_few      = 1
    option_moderate = 2
    option_many     = 3
    default = 2


class Smoothness(Choice):
    """How smooth or rough the terrain is (TerraGenesis only)."""
    display_name       = "Smoothness"
    option_very_smooth = 0
    option_smooth      = 1
    option_rough       = 2
    option_very_rough  = 3
    default = 1


class VarietyDistribution(Choice):
    """How varied the terrain height distribution is."""
    display_name     = "Variety Distribution"
    option_none      = 0
    option_very_low  = 1
    option_low       = 2
    option_medium    = 3
    option_high      = 4
    option_very_high = 5
    default = 0


class NumberOfTowns(Choice):
    """How many towns are generated at game start."""
    display_name     = "Number of Towns"
    option_very_low  = 0
    option_low       = 1
    option_normal    = 2
    option_high      = 3
    default = 2


class IndustryDensity(Choice):
    """Number of industries generated at game start."""
    display_name     = "Industry Density"
    option_fund_only = 0
    option_minimal   = 1
    option_very_low  = 2
    option_low       = 3
    option_normal    = 4
    option_high      = 5
    default = 4


class TownNames(Choice):
    """Town name generator style."""
    display_name          = "Town Names"
    option_english        = 0
    option_french         = 1
    option_german         = 2
    option_american       = 3
    option_latin          = 4
    option_silly          = 5
    option_swedish        = 6
    option_dutch          = 7
    option_finnish        = 8
    option_polish         = 9
    option_slovak         = 10
    option_norwegian      = 11
    option_hungarian      = 12
    option_austrian       = 13
    option_romanian       = 14
    option_czech          = 15
    option_swiss          = 16
    option_danish         = 17
    option_turkish        = 18
    option_italian        = 19
    option_catalan        = 20
    default = 0


class InfiniteMoney(Toggle):
    """Allow spending despite negative balance (cheat mode)."""
    display_name = "Infinite Money"
    default = 0


class Inflation(Toggle):
    """Enable inflation over time."""
    display_name = "Inflation"
    default = 0


class MaxLoan(Range):
    """Maximum initial loan available to the player, in pounds."""
    display_name = "Maximum Initial Loan (£)"
    range_start = 100_000
    range_end   = 500_000_000
    default     = 300_000


class InfrastructureMaintenance(Toggle):
    """Monthly maintenance fee for owned infrastructure."""
    display_name = "Infrastructure Maintenance"
    default = 0


class VehicleCosts(Choice):
    """Running cost multiplier for vehicles."""
    display_name  = "Vehicle Running Costs"
    option_low    = 0
    option_medium = 1
    option_high   = 2
    default = 1


class ConstructionCost(Choice):
    """Construction cost multiplier."""
    display_name  = "Construction Costs"
    option_low    = 0
    option_medium = 1
    option_high   = 2
    default = 1


class EconomyType(Choice):
    """Economy volatility type."""
    display_name    = "Economy Type"
    option_original = 0
    option_smooth   = 1
    option_frozen   = 2
    default = 1


class Bribe(Toggle):
    """Allow bribing the local authority."""
    display_name = "Allow Bribing"
    default = 1


class ExclusiveRights(Toggle):
    """Allow buying exclusive transport rights."""
    display_name = "Exclusive Rights"
    default = 1


class FundBuildings(Toggle):
    """Allow funding new buildings in towns."""
    display_name = "Fund Buildings"
    default = 1


class FundRoads(Toggle):
    """Allow funding local road reconstruction."""
    display_name = "Fund Roads"
    default = 1


class GiveMoney(Toggle):
    """Allow giving money to other companies."""
    display_name = "Give Money to Competitors"
    default = 1


class TownCargoScale(Range):
    """Scale cargo production of towns (percent)."""
    display_name = "Town Cargo Scale (%)"
    range_start = 15
    range_end   = 500
    default     = 100


class IndustryCargoScale(Range):
    """Scale cargo production of industries (percent)."""
    display_name = "Industry Cargo Scale (%)"
    range_start = 15
    range_end   = 500
    default     = 100


class MaxTrains(Range):
    """Maximum number of trains per company."""
    display_name = "Max Trains"
    range_start = 0
    range_end   = 65535
    default     = 500


class MaxRoadVehicles(Range):
    """Maximum number of road vehicles per company."""
    display_name = "Max Road Vehicles"
    range_start = 0
    range_end   = 65535
    default     = 500


class MaxAircraft(Range):
    """Maximum number of aircraft per company."""
    display_name = "Max Aircraft"
    range_start = 0
    range_end   = 65535
    default     = 200


class MaxShips(Range):
    """Maximum number of ships per company."""
    display_name = "Max Ships"
    range_start = 0
    range_end   = 65535
    default     = 300


class MaxTrainLength(Range):
    """Maximum length for trains in tiles."""
    display_name = "Max Train Length (tiles)"
    range_start = 1
    range_end   = 64
    default     = 7


class StationSpread(Range):
    """How many tiles apart station parts may be and still join."""
    display_name = "Station Spread (tiles)"
    range_start = 4
    range_end   = 64
    default     = 12


class RoadStopOnTownRoad(Toggle):
    """Allow drive-through road stops on roads owned by towns."""
    display_name = "Road Stops on Town Roads"
    default = 1


class RoadStopOnCompetitorRoad(Toggle):
    """Allow drive-through road stops on roads owned by competitors."""
    display_name = "Road Stops on Competitor Roads"
    default = 1


class CrossingWithCompetitor(Toggle):
    """Allow level crossings with roads or rails owned by competitors."""
    display_name = "Level Crossings with Competitors"
    default = 1


class RoadSide(Choice):
    """Which side of the road vehicles drive on."""
    display_name = "Drive Side"
    option_left  = 0
    option_right = 1
    default = 1


class TownGrowthRate(Choice):
    """How fast towns grow."""
    display_name     = "Town Growth Rate"
    option_none      = 0
    option_slow      = 1
    option_normal    = 2
    option_fast      = 3
    option_very_fast = 4
    default = 2


class FoundTown(Choice):
    """Whether players can found new towns."""
    display_name          = "Town Founding"
    option_forbidden      = 0
    option_allowed        = 1
    option_custom_layout  = 2
    default = 0


class AllowTownRoads(Toggle):
    """Allow towns to build their own roads."""
    display_name = "Towns Build Roads"
    default = 1


class Disasters(Toggle):
    """Enable random disasters (floods, UFOs, etc.)."""
    display_name = "Disasters"
    default = 0


class PlaneCrashes(Choice):
    """Frequency of plane crashes."""
    display_name   = "Plane Crashes"
    option_none    = 0
    option_reduced = 1
    option_normal  = 2
    default = 2


class VehicleBreakdowns(Choice):
    """Likelihood of vehicle breakdowns."""
    display_name   = "Vehicle Breakdowns"
    option_none    = 0
    option_reduced = 1
    option_normal  = 2
    default = 1

@dataclass
class OpenTTDOptions(PerGameCommonOptions):
    vehicle_unlock_mode: VehicleUnlockMode
    progressive_year_shuffle: ProgressiveYearShuffle
    progressive_item_count_preset: ProgressiveItemCountPreset
    progressive_item_counts: ProgressiveItemCounts
    cargosanity: Cargosanity
    mission_count: MissionCount
    mission_tier_unlock_count: MissionTierUnlockCount
    shop_slots: ShopSlots
    enable_stars: EnableStars
    star_count: StarCount
    max_active_stars: MaxActiveStars
    enable_firs: EnableFIRS
    firs_economy: FIRSEconomy
    enable_rail_direction_unlocks: EnableRailDirectionUnlocks
    enable_road_direction_unlocks: EnableRoadDirectionUnlocks
    enable_signal_unlocks: EnableSignalUnlocks
    enable_bridge_unlocks: EnableBridgeUnlocks
    enable_tunnel_unlocks: EnableTunnelUnlocks
    enable_airport_unlocks: EnableAirportUnlocks
    enable_canal_unlocks: EnableCanalUnlocks
    signals_expected_from: SignalsExpectedFrom
    crossings_expected_from: CrossingsExpectedFrom
    terraform_expected_from: TerraformExpectedFrom
    canals_expected_from: CanalsExpectedFrom
    expected_vehicle_unlocks: ExpectedVehicleUnlocks
    enable_terraform_unlocks: EnableTerraformUnlocks
    enable_town_action_unlocks: EnableTownActionUnlocks
    tree_unlocks: TreeUnlocks
    ruin_count: RuinCount
    max_active_ruins: MaxActiveRuins
    ruin_cargo_types_min: RuinCargoTypesMin
    ruin_cargo_types_max: RuinCargoTypesMax
    filler_weights: FillerWeights
    trap_frequency: TrapFrequency
    trap_weights: TrapWeights
    recession_months: RecessionMonths
    recession_payment_percent: RecessionPaymentPercent
    maintenance_surge_percent: MaintenanceSurgePercent
    maintenance_surge_months: MaintenanceSurgeMonths
    fuel_shortage_days: FuelShortageDays
    breakdown_crisis_months: BreakdownCrisisMonths
    industry_strike_months: IndustryStrikeMonths
    product_recall_percent: ProductRecallPercent
    product_recall_months: ProductRecallMonths
    high_demand_months: HighDemandMonths
    high_demand_payment_percent: HighDemandPaymentPercent
    industry_boost_months: IndustryBoostMonths
    death_link: OpenTTDDeathLink
    starting_vehicle_type: StartingVehicleType
    starting_cargo_type: StartingCargoType
    starting_vehicle_count: StartingVehicleCount
    monument_cost: MonumentCost
    goal_company_value: GoalCompanyValue
    goal_town_population: GoalTownPopulation
    goal_vehicle_count: GoalVehicleCount
    goal_cargo_delivered: GoalCargoDelivered
    goal_yearly_profit: GoalYearlyProfit
    goal_missions_completed: GoalMissionsCompleted
    goal_miniature_figurines: GoalMiniatureFigurines
    miniature_figurine_count: MiniatureFigurineCount
    shop_price_min: ShopPriceMin
    shop_price_max: ShopPriceMax
    starting_cash_bonus: StartingCashBonus
    start_year: StartYear
    map_size_x: MapSizeX
    map_size_y: MapSizeY
    landscape: Landscape
    land_generator: LandGenerator
    terrain_type: TerrainType
    sea_level: SeaLevel
    rivers: Rivers
    smoothness: Smoothness
    variety: VarietyDistribution
    number_towns: NumberOfTowns
    industry_density: IndustryDensity
    town_names: TownNames
    infinite_money: InfiniteMoney
    inflation: Inflation
    max_loan: MaxLoan
    infrastructure_maintenance: InfrastructureMaintenance
    vehicle_costs: VehicleCosts
    construction_cost: ConstructionCost
    economy_type: EconomyType
    bribe: Bribe
    exclusive_rights: ExclusiveRights
    fund_buildings: FundBuildings
    fund_roads: FundRoads
    give_money: GiveMoney
    town_cargo_scale: TownCargoScale
    industry_cargo_scale: IndustryCargoScale
    max_trains: MaxTrains
    max_roadveh: MaxRoadVehicles
    max_aircraft: MaxAircraft
    max_ships: MaxShips
    max_train_length: MaxTrainLength
    station_spread: StationSpread
    road_stop_on_town_road: RoadStopOnTownRoad
    road_stop_on_competitor_road: RoadStopOnCompetitorRoad
    crossing_with_competitor: CrossingWithCompetitor
    road_side: RoadSide
    town_growth_rate: TownGrowthRate
    found_town: FoundTown
    allow_town_roads: AllowTownRoads
    disasters: Disasters
    plane_crashes: PlaneCrashes
    vehicle_breakdowns: VehicleBreakdowns


option_groups = [
    OptionGroup("Randomizer", [
        VehicleUnlockMode, ProgressiveYearShuffle, ProgressiveItemCountPreset, ProgressiveItemCounts, Cargosanity,
        MissionCount, MissionTierUnlockCount, ShopSlots, ShopPriceMin, ShopPriceMax,
        StartingVehicleType, StartingCargoType, StartingVehicleCount, StartingCashBonus,
    ]),
    OptionGroup("Goal", [
        MonumentCost, GoalCompanyValue, GoalTownPopulation, GoalVehicleCount, GoalCargoDelivered, GoalYearlyProfit,
        GoalMissionsCompleted, GoalMiniatureFigurines, MiniatureFigurineCount,
    ]),
    OptionGroup("Logic", [
        ExpectedVehicleUnlocks, SignalsExpectedFrom, CrossingsExpectedFrom, TerraformExpectedFrom, CanalsExpectedFrom,
    ]),
    OptionGroup("Items", [FillerWeights, HighDemandMonths, HighDemandPaymentPercent, IndustryBoostMonths]),
    OptionGroup("Infrastructure", [
        EnableRailDirectionUnlocks, EnableRoadDirectionUnlocks, EnableSignalUnlocks, EnableBridgeUnlocks,
        EnableTunnelUnlocks, EnableCanalUnlocks, EnableAirportUnlocks, EnableTerraformUnlocks, EnableTownActionUnlocks, TreeUnlocks,
    ]),
    OptionGroup("Stars", [EnableStars, StarCount, MaxActiveStars]),
    OptionGroup("Ruins", [RuinCount, MaxActiveRuins, RuinCargoTypesMin, RuinCargoTypesMax]),
    OptionGroup("Traps", [
        TrapFrequency, TrapWeights, RecessionMonths, RecessionPaymentPercent, MaintenanceSurgePercent,
        MaintenanceSurgeMonths, FuelShortageDays, BreakdownCrisisMonths, IndustryStrikeMonths, ProductRecallPercent,
        ProductRecallMonths,
    ]),
    OptionGroup("Industries", [EnableFIRS, FIRSEconomy]),
    OptionGroup("World Generation", [
        StartYear, MapSizeX, MapSizeY, Landscape, LandGenerator, TerrainType, SeaLevel, Rivers, Smoothness,
        VarietyDistribution, NumberOfTowns, IndustryDensity, TownNames,
    ]),
    OptionGroup("Economy & Finance", [
        InfiniteMoney, Inflation, MaxLoan, InfrastructureMaintenance, VehicleCosts, ConstructionCost, EconomyType,
        Bribe, ExclusiveRights, FundBuildings, FundRoads, GiveMoney, TownCargoScale, IndustryCargoScale,
    ]),
    OptionGroup("Vehicles & Infrastructure", [
        MaxTrains, MaxRoadVehicles, MaxAircraft, MaxShips, MaxTrainLength, StationSpread, RoadStopOnTownRoad,
        RoadStopOnCompetitorRoad, CrossingWithCompetitor, RoadSide,
    ]),
    OptionGroup("Towns & Environment", [TownGrowthRate, FoundTown, AllowTownRoads]),
    OptionGroup("Disasters & Accidents", [Disasters, PlaneCrashes, VehicleBreakdowns]),
]
