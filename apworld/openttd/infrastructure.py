"""Infrastructure that can be locked behind items: track and road directions, signals, bridges, tunnels,
canals, airports, terraforming, town actions and trees."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from BaseClasses import ItemClassification

INFRA_ITEM_ID_BASE = 2_000

# Rail types by label, with the name used in item names; the game identifies them by label.
RAILTYPES: List[Tuple[str, str]] = [("RAIL", "Rail"), ("ELRL", "Electrified Rail"), ("MONO", "Monorail"), ("MGLV", "Maglev")]
# Track pieces in the order of the game's Track enum.
TRACKS: List[str] = ["NE-SW", "NW-SE", "North Curve", "South Curve", "West Curve", "East Curve"]
# Road and tram axes in the order of the game's Axis enum.
AXES: List[str] = ["NE-SW", "NW-SE"]

# Signal types unlocked by each copy of Progressive Signals, as the game's SignalType values.
SIGNAL_LEVELS: List[List[int]] = [[0], [1, 2, 3], [4], [5]]
SIGNAL_ITEM = "Progressive Signals"

BRIDGE_COUNT = 13
BRIDGE_ITEM = "Progressive Bridge"

TUNNEL_ITEM = "Tunnel Construction"
TERRAFORM_ITEM = "Terraforming"
CANAL_ITEM = "Canal Construction"

# Airports by the game's airport type, with whether planes, large planes and helicopters can use them.
@dataclass(frozen=True)
class Airport:
    name: str
    game_type: int
    planes: bool
    large_planes: bool


AIRPORTS: List[Airport] = [
    Airport("Small Airport", 0, True, False),
    Airport("City Airport", 1, True, True),
    Airport("Heliport", 2, False, False),
    Airport("Metropolitan Airport", 3, True, True),
    Airport("International Airport", 4, True, True),
    Airport("Commuter Airport", 5, True, False),
    Airport("Helidepot", 6, False, False),
    Airport("Intercontinental Airport", 7, True, True),
    Airport("Helistation", 8, False, False),
]

# Town actions grouped into items, as the game's TownAction values.
TOWN_ACTION_GROUPS: List[Tuple[str, List[int]]] = [
    ("Town Publicity (Advertising and Statues)", [0, 1, 2, 4]),
    ("Town Development (Fund Buildings and Roads)", [5, 3]),
    ("Town Influence (Exclusive Rights and Bribes)", [6, 7]),
]

# Plantable trees by the game's tree type, named after the sprite on their button in the tree window.
TREES: List[Tuple[int, str]] = [
    (0, "Oak"), (1, "Copper Beech"), (2, "Laburnum"), (3, "Birch"), (4, "Elm"), (5, "Scots Pine"),
    (6, "Cloud Pine"), (7, "Horse Chestnut"), (8, "Cypress"), (9, "Mulberry"), (10, "Apple Tree"), (11, "Willow"),
    (12, "Spruce"), (13, "Fir"), (14, "Juniper"), (15, "Mountain Ash"), (16, "Lodgepole Pine"), (17, "Larch"),
    (18, "Rowan"), (19, "Douglas Fir"),
    (20, "Kapok"), (21, "Moringa"), (22, "Breadfruit"), (23, "Paperbark"), (24, "Young Palm"), (25, "Eucalyptus"),
    (26, "Coconut Palm"), (27, "Cactus"), (28, "Date Palm"), (29, "Royal Palm"), (30, "Banana Tree"), (31, "Teak"),
    (32, "Umbrella Tree"), (33, "Candyfloss Tree"), (34, "Balloon Tree"), (35, "Top Hat Tree"), (36, "Corkscrew Tree"),
    (37, "Toadstool Tree"), (38, "Cone Tree"), (39, "Lollipop Tree"), (40, "Tinsel Tree"),
]
TREE_SETS: List[Tuple[str, List[int]]] = [
    ("Broadleaf Trees", [0, 1, 2, 3, 4, 7, 9, 10, 11]),
    ("Temperate Conifers", [5, 6, 8]),
    ("Arctic Conifers", [12, 13, 14, 16, 17, 19]),
    ("Arctic Broadleaf Trees", [15, 18]),
    ("Rainforest Trees", [20, 21, 22, 23, 24, 25, 26]),
    ("Desert Cacti", [27]),
    ("Palms and Tropical Trees", [28, 29, 30, 31]),
    ("Sweet Trees", [33, 34, 39]),
    ("Peculiar Trees", [32, 35, 36, 37, 38, 40]),
]
# Tree type ranges per climate, as (first, count), matching the game's tables.
TREES_BY_LANDSCAPE: List[Tuple[int, int]] = [(0, 12), (12, 8), (20, 12), (32, 9)]


def rail_track_item(railtype_index: int, track: int) -> str:
    return f"{RAILTYPES[railtype_index][1]} Track: {TRACKS[track]}"


def road_item(tram: bool, axis: int) -> str:
    return f"{'Tram Track' if tram else 'Road'}: {AXES[axis]}"


def tree_item(name: str) -> str:
    return f"{name} Saplings"


def tree_set_item(name: str) -> str:
    return f"{name} Saplings"


def _registry() -> Dict[str, Tuple[int, ItemClassification]]:
    items: Dict[str, Tuple[int, ItemClassification]] = {}
    progression, useful, filler = ItemClassification.progression, ItemClassification.useful, ItemClassification.filler
    for r in range(len(RAILTYPES)):
        for t in range(len(TRACKS)):
            items[rail_track_item(r, t)] = (INFRA_ITEM_ID_BASE + r * 8 + t, progression)
    for axis in range(len(AXES)):
        items[road_item(False, axis)] = (INFRA_ITEM_ID_BASE + 40 + axis, progression)
        items[road_item(True, axis)] = (INFRA_ITEM_ID_BASE + 42 + axis, useful)
    items[SIGNAL_ITEM] = (INFRA_ITEM_ID_BASE + 50, progression)
    items[BRIDGE_ITEM] = (INFRA_ITEM_ID_BASE + 51, progression)
    items[TUNNEL_ITEM] = (INFRA_ITEM_ID_BASE + 52, progression)
    items[TERRAFORM_ITEM] = (INFRA_ITEM_ID_BASE + 53, progression)
    items[CANAL_ITEM] = (INFRA_ITEM_ID_BASE + 54, progression)
    for airport in AIRPORTS:
        items[airport.name] = (INFRA_ITEM_ID_BASE + 60 + airport.game_type, progression)
    for i, (name, _) in enumerate(TOWN_ACTION_GROUPS):
        items[name] = (INFRA_ITEM_ID_BASE + 70 + i, useful)
    for i, (name, _) in enumerate(TREE_SETS):
        items[tree_set_item(name)] = (INFRA_ITEM_ID_BASE + 80 + i, filler)
    for game_type, name in TREES:
        items[tree_item(name)] = (INFRA_ITEM_ID_BASE + 100 + game_type, filler)
    return items


INFRA_ITEMS: Dict[str, Tuple[int, ItemClassification]] = _registry()


@dataclass
class InfraPlan:
    """Which infrastructure is locked in one seed, and the items that unlock it."""

    rail_directions: bool = False
    road_directions: bool = False
    signals: bool = False
    bridges: bool = False
    tunnels: bool = False
    airports: bool = False
    terraform: bool = False
    canals: bool = False
    town_actions: bool = False
    trees: str = "off"  # "off", "sets" or "full"
    landscape: int = 0
    counts: Dict[str, int] = field(default_factory=dict)

    def __post_init__(self) -> None:
        counts: Dict[str, int] = {}
        if self.rail_directions:
            for r in range(len(RAILTYPES)):
                for t in range(len(TRACKS)):
                    counts[rail_track_item(r, t)] = 1
        if self.road_directions:
            for axis in range(len(AXES)):
                counts[road_item(False, axis)] = 1
                counts[road_item(True, axis)] = 1
        if self.signals:
            counts[SIGNAL_ITEM] = len(SIGNAL_LEVELS)
        if self.bridges:
            counts[BRIDGE_ITEM] = BRIDGE_COUNT
        if self.tunnels:
            counts[TUNNEL_ITEM] = 1
        if self.terraform:
            counts[TERRAFORM_ITEM] = 1
        if self.canals:
            counts[CANAL_ITEM] = 1
        if self.airports:
            for airport in AIRPORTS:
                counts[airport.name] = 1
        if self.town_actions:
            for name, _ in TOWN_ACTION_GROUPS:
                counts[name] = 1
        first, count = TREES_BY_LANDSCAPE[self.landscape]
        climate_trees = set(range(first, first + count))
        if self.trees == "sets":
            for name, members in TREE_SETS:
                if climate_trees.intersection(members):
                    counts[tree_set_item(name)] = 1
        elif self.trees == "full":
            for game_type, name in TREES:
                if game_type in climate_trees:
                    counts[tree_item(name)] = 1
        self.counts = counts

    def track_items(self, railtype_label: Optional[str]) -> Dict[str, int]:
        """Everything needed to lay a usable line of a rail type, or nothing when tracks are not locked."""
        if not self.rail_directions or railtype_label is None:
            return {}
        index = next((i for i, (label, _) in enumerate(RAILTYPES) if label == railtype_label), None)
        if index is None:
            return {}
        return {rail_track_item(index, t): 1 for t in range(len(TRACKS))}

    def road_items(self, tram: bool) -> Dict[str, int]:
        if not self.road_directions:
            return {}
        return {road_item(tram, axis): 1 for axis in range(len(AXES))}

    def airports_for(self, helicopter: bool, large: bool) -> Optional[List[str]]:
        """Airports an aircraft can use, or None when airports are not locked."""
        if not self.airports:
            return None
        if helicopter:
            return [a.name for a in AIRPORTS]
        return [a.name for a in AIRPORTS if a.planes and (a.large_planes or not large)]

    def slot_data(self, item_ids: Dict[str, int]) -> dict:
        def ids(names):
            return [item_ids[n] for n in names if n in self.counts]

        return {
            "rail_tracks": {str(item_ids[rail_track_item(r, t)]): [RAILTYPES[r][0], t]
                            for r in range(len(RAILTYPES)) for t in range(len(TRACKS))} if self.rail_directions else {},
            "road_pieces": {str(item_ids[road_item(tram, axis)]): [tram, axis]
                            for tram in (False, True) for axis in range(len(AXES))} if self.road_directions else {},
            "signals": {"item": item_ids[SIGNAL_ITEM], "levels": SIGNAL_LEVELS} if self.signals else None,
            "bridges": {"item": item_ids[BRIDGE_ITEM], "order": list(range(BRIDGE_COUNT))} if self.bridges else None,
            "tunnel_item": item_ids[TUNNEL_ITEM] if self.tunnels else 0,
            "terraform_item": item_ids[TERRAFORM_ITEM] if self.terraform else 0,
            "canal_item": item_ids[CANAL_ITEM] if self.canals else 0,
            "airports": {str(item_ids[a.name]): a.game_type for a in AIRPORTS} if self.airports else {},
            "town_actions": {str(item_ids[name]): actions for name, actions in TOWN_ACTION_GROUPS} if self.town_actions else {},
            "trees": ({str(item_ids[tree_set_item(name)]): members for name, members in TREE_SETS if tree_set_item(name) in self.counts}
                      if self.trees == "sets" else
                      {str(item_ids[tree_item(name)]): [game_type] for game_type, name in TREES if tree_item(name) in self.counts}
                      if self.trees == "full" else {}),
        }
