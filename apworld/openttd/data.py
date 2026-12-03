"""Static game data (engines, cargoes and industries per climate), as exported by the game's `ap_dump_game_data`
command."""

from __future__ import annotations

import functools
import json
import pkgutil
from dataclasses import dataclass
from typing import Dict, FrozenSet, List, Optional, Tuple

# Index matches the Landscape option and the game's LandscapeType.
LANDSCAPES: Tuple[str, ...] = ("temperate", "arctic", "tropic", "toyland")

VEHICLE_TYPES: Tuple[str, ...] = ("train", "road", "ship", "aircraft")

# Rail types that a wagon of the key type can be pulled on, keyed by the wagon's rail type.
WAGON_COMPATIBLE_LOCO_RAILTYPES: Dict[str, FrozenSet[str]] = {
    "RAIL": frozenset({"RAIL", "ELRL"}),
    "ELRL": frozenset({"ELRL"}),
    "MONO": frozenset({"MONO"}),
    "MGLV": frozenset({"MGLV"}),
}

RAILTYPE_NAMES: Dict[str, str] = {
    "RAIL": "Rail",
    "ELRL": "Electric",
    "MONO": "Monorail",
    "MGLV": "Maglev",
}

EngineKey = Tuple[str, int, int]


@dataclass(frozen=True)
class Cargo:
    """One cargo type as it exists in a particular climate."""

    label: str
    name: str
    is_freight: bool
    town_effect: int
    town_produced: bool


@dataclass(frozen=True)
class Industry:
    """One industry type: what it produces, and what it needs delivered to produce it.

    Processing industries only produce from cargo delivered to them; the others produce on their own, even
    when they also accept cargo.
    """

    name: str
    produces: FrozenSet[str]
    accepts: FrozenSet[str]
    processing: bool


@dataclass(frozen=True)
class Engine:
    """One buildable vehicle model.

    Engines are identified by `key`, which the game can resolve without looking at any localised text.
    """

    type: str
    grfid: int
    local_id: int
    name: str
    intro_date: int
    intro_year: int
    capacity: int
    cargoes: FrozenSet[str]
    is_wagon: bool
    railtype: Optional[str]
    is_tram: bool
    is_helicopter: bool
    is_large: bool

    @property
    def key(self) -> EngineKey:
        return (self.type, self.grfid, self.local_id)

    @property
    def is_locomotive(self) -> bool:
        return self.type == "train" and not self.is_wagon

    @property
    def item_name(self) -> str:
        """The unique Archipelago item name that unlocks this engine on its own."""
        # Vanilla reuses each wagon name for the rail, monorail and maglev variants.
        if self.is_wagon and self.railtype not in (None, "RAIL"):
            return f"{self.name} ({RAILTYPE_NAMES.get(self.railtype, self.railtype)})"
        return self.name

    def carries(self, cargo: str) -> bool:
        """Whether the engine has its own cargo hold that can take `cargo`."""
        return self.capacity > 0 and cargo in self.cargoes


@dataclass(frozen=True)
class ClimateData:
    """Every engine, cargo and industry available in one climate."""

    landscape: str
    cargoes: Dict[str, Cargo]
    engines: Tuple[Engine, ...]
    industries: Tuple[Industry, ...]

    def engines_of_type(self, vehicle_type: str, include_wagons: bool = False) -> List[Engine]:
        return [e for e in self.engines if e.type == vehicle_type and (include_wagons or not e.is_wagon)]

    @property
    def wagons(self) -> List[Engine]:
        return [e for e in self.engines if e.is_wagon]

    def cargo_name(self, label: str) -> str:
        cargo = self.cargoes.get(label)
        return cargo.name if cargo is not None else label


def _parse_engine(raw: dict) -> Engine:
    railtypes = raw.get("railtypes") or []
    return Engine(
        type=raw["type"],
        grfid=int(raw["grfid"]),
        local_id=int(raw["local_id"]),
        name=raw["name"],
        intro_date=int(raw["intro_date"]),
        intro_year=int(raw["intro_year"]),
        capacity=int(raw["capacity"]),
        cargoes=frozenset(raw["cargoes"]),
        is_wagon=bool(raw.get("is_wagon", False)),
        railtype=railtypes[0] if railtypes else None,
        is_tram=bool(raw.get("is_tram", False)),
        is_helicopter=bool(raw.get("is_helicopter", False)),
        is_large=bool(raw.get("is_large", False)),
    )


@functools.lru_cache(maxsize=None)
def load_climate(landscape: str) -> ClimateData:
    """Load the exported data for one climate from the package (works inside a zipped .apworld)."""
    raw_bytes = pkgutil.get_data(__name__, f"data/{landscape}.json")
    if raw_bytes is None:
        raise FileNotFoundError(f"missing game data for {landscape}")
    raw = json.loads(raw_bytes)
    cargoes = {c["label"]: Cargo(c["label"], c["name"], bool(c["is_freight"]), int(c["town_effect"]),
                                 bool(c["town_produced"])) for c in raw["cargoes"]}
    engines = tuple(_parse_engine(e) for e in raw["engines"])
    industries = tuple(Industry(i["name"], frozenset(i["produces"]), frozenset(i["accepts"]), bool(i["processing"]))
                       for i in raw["industries"])
    return ClimateData(landscape, cargoes, engines, industries)


# FIRS economies by the value of FIRS's economy parameter; FIRS does not support Toyland.
FIRS_ECONOMIES: Tuple[str, ...] = ("Temperate Basic", "Arctic Basic", "Tropic Basic", "Steeltown", "In A Hot Country")


def data_name(landscape: str, firs_economy: Optional[int]) -> str:
    """Name of the exported data set for a climate, with FIRS loaded at an economy or without it."""
    return landscape if firs_economy is None else f"{landscape}_firs_{firs_economy}"


def all_climates() -> List[ClimateData]:
    """Every exported data set, vanilla and FIRS, so registries cover every possible seed."""
    names = []
    for landscape in LANDSCAPES:
        names.append(landscape)
        if landscape != "toyland":
            names.extend(data_name(landscape, economy) for economy in range(len(FIRS_ECONOMIES)))
    return [load_climate(name) for name in names]
