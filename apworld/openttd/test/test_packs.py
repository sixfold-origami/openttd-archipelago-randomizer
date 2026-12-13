"""How vehicles and airports are sorted into packs."""

import unittest

from ..data import all_climates, load_climate
from ..infrastructure import BRIDGE_PACKS
from ..vehicles import CLASS_ITEM_NAMES, build_vehicle_unlocks

# Airport types that large planes can land at safely.
LARGE_AIRPORTS = {1, 3, 4, 7}
AIRPORT_TYPES = set(range(9))


class TestPacks(unittest.TestCase):
    def test_pack_counts(self) -> None:
        expected = {"temperate": (5, 3, 2, 4), "arctic": (4, 3, 2, 4), "tropic": (4, 3, 2, 4), "toyland": (4, 3, 2, 3)}
        for landscape, counts in expected.items():
            unlocks = build_vehicle_unlocks(load_climate(landscape))
            self.assertEqual(tuple(unlocks.pack_count(t) for t in ("train", "road", "ship", "aircraft")), counts, landscape)

    def test_temperate_packs(self) -> None:
        chains = build_vehicle_unlocks(load_climate("temperate")).chains
        self.assertEqual([len(pack) for pack in chains["Progressive Rail Vehicle"]], [4, 6, 4, 2, 4])
        self.assertEqual([len(pack) for pack in chains["Progressive Road Vehicle"]], [11, 11, 12])
        self.assertEqual([len(pack) for pack in chains["Progressive Ship"]], [3, 4])
        self.assertEqual([len(pack) for pack in chains["Progressive Aircraft"]], [4, 12, 10, 9])

    def test_every_vehicle_is_in_one_pack(self) -> None:
        for climate in all_climates():
            unlocks = build_vehicle_unlocks(climate)
            packed = [e.key for packs in unlocks.chains.values() for pack in packs for e in pack]
            self.assertEqual(sorted(packed), sorted(e.key for e in climate.engines if not e.is_wagon))

    def test_road_and_ship_packs_cover_the_same_cargo(self) -> None:
        """No road or ship pack is useless for a cargo that another pack of its class can carry."""
        for climate in all_climates():
            unlocks = build_vehicle_unlocks(climate)
            for vehicle_type in ("road", "ship"):
                cargoes = [frozenset().union(*(e.cargoes for e in pack)) for pack in unlocks.chains[CLASS_ITEM_NAMES[vehicle_type]]]
                self.assertEqual(len(set(cargoes)), 1, (climate.landscape, vehicle_type))

    def test_aircraft_can_land(self) -> None:
        """Every aircraft is unlocked no earlier than an airport it can use."""
        for climate in all_climates():
            unlocks = build_vehicle_unlocks(climate)
            self.assertEqual(set(unlocks.airports), AIRPORT_TYPES)
            first_large = min(unlocks.airports[a][1] for a in LARGE_AIRPORTS)
            for engine in climate.engines_of_type("aircraft"):
                copies = unlocks.unlock_of[engine.key][1]
                self.assertGreaterEqual(copies, first_large if engine.is_large else 1, engine.name)

    def test_every_bridge_is_in_one_pack(self) -> None:
        self.assertEqual(sorted(bridge for pack in BRIDGE_PACKS for bridge in pack), list(range(13)))


class TestExportedData(unittest.TestCase):
    def test_every_cargo_can_be_moved(self) -> None:
        """Every cargo of every climate comes from somewhere and is wanted somewhere."""
        for climate in all_climates():
            produced = {label for industry in climate.industries for label in industry.produces}
            accepted = {label for industry in climate.industries for label in industry.accepts}
            for label, cargo in climate.cargoes.items():
                self.assertTrue(cargo.town_produced or label in produced, (climate.landscape, label))
                self.assertTrue(cargo.town_effect != 0 or label in accepted, (climate.landscape, label))
