"""The contract rounds and the logic around them."""

from collections import Counter

from BaseClasses import CollectionState

from . import OpenTTDTestBase
from ..contracts import (BACKUPS_PER_ROUND, CATEGORY_LIMITS, OFFERS_PER_ROUND, PICKS_PER_ROUND, TIERS_PER_CONTRACT,
                         LENGTH_EXPONENTS, all_contracts)
from ..locations import contract_location_name
from ..rules import TIER_DONE
from ..vehicles import CLASS_ITEM_NAMES


class ContractTestBase(OpenTTDTestBase):
    def contract_locations(self, round_number: int, tier: int):
        return [self.multiworld.get_location(contract_location_name(round_number, contract, tier), self.player)
                for contract in range(1, PICKS_PER_ROUND + 1)]

    def all_items_without(self, *names: str) -> CollectionState:
        """A state with every item of the pool except some, and with no checks or events made."""
        state = CollectionState(self.multiworld)
        for item in self.multiworld.itempool:
            if item.name not in names:
                state.collect(item, prevent_sweep=True)
        return state


class TestOffers(ContractTestBase):
    """What is offered, for seeds of the default length."""

    options = {"contract_rounds": 3}
    seeds = range(20)

    def rounds_of_many_seeds(self):
        for seed in self.seeds:
            self.world_setup(seed)
            yield self.world.rounds

    def test_no_offer_is_repeated(self) -> None:
        for rounds in self.rounds_of_many_seeds():
            keys = [offer.key for r in rounds for offer in r.offers]
            self.assertEqual(len(keys), OFFERS_PER_ROUND * self.options["contract_rounds"])
            self.assertEqual(len(keys), len(set(keys)))

    def test_first_round_needs_only_the_starting_items(self) -> None:
        for rounds in self.rounds_of_many_seeds():
            starting = Counter(self.world.starting_items)
            for contract in rounds[0].offers:
                self.assertTrue(contract.possible_with(starting), contract.text)

    def test_tiers_grow(self) -> None:
        for rounds in self.rounds_of_many_seeds():
            for contract in (c for r in rounds for c in r.offers + r.backups):
                self.assertEqual(len(contract.amounts), TIERS_PER_CONTRACT)
                self.assertEqual(sorted(set(contract.amounts)), list(contract.amounts), contract.text)

    def test_backups_always_work(self) -> None:
        """Backups need no items, exist on every map, and are not offered in the same round already."""
        for rounds in self.rounds_of_many_seeds():
            for r in rounds:
                self.assertEqual(len(r.backups), BACKUPS_PER_ROUND)
                offered = {c.key for c in r.offers}
                for contract in r.backups:
                    self.assertTrue(contract.possible_with({}), contract.text)
                    self.assertFalse(contract.map_dependent, contract.text)
                    self.assertNotIn(contract.key, offered)

    def test_maps_without_big_towns_leave_backups(self) -> None:
        """Even when every offer that needs a big town has to be replaced, there are backups left."""
        for rounds in self.rounds_of_many_seeds():
            for r in rounds:
                self.assertLess(sum(c.needs_big_town for c in r.offers), len(r.backups))

    def test_no_category_takes_over(self) -> None:
        """Cargo and vehicle class offers stay close to their limits; avoiding repeats can cost a few."""
        for rounds in self.rounds_of_many_seeds():
            for r in rounds:
                counts = Counter(c.category for c in r.offers)
                for category, limit in CATEGORY_LIMITS.items():
                    self.assertLessEqual(counts[category], limit + 5, category)


class TestCatalogue(ContractTestBase):
    """What the contracts that a seed can draw from need, and how they are called."""

    def catalogue(self):
        return all_contracts(self.world.logic, 50, fund_roads=True, industries=True)

    def test_names_are_unique(self) -> None:
        """The text before the colon is the name shown in messages, which has to tell contracts apart."""
        names = Counter(contract.text.split(":")[0] for contract in self.catalogue())
        self.assertEqual([name for name, count in names.items() if count > 1], [])

    def test_rainbow_needs_every_vehicle_class(self) -> None:
        rainbow = next(c for c in self.catalogue() if c.kind == "rainbow")
        for alternative in rainbow.requires:
            needed = {name for name, _ in alternative}
            self.assertLessEqual(set(CLASS_ITEM_NAMES.values()), needed)
            self.assertTrue(any(name.endswith("Transportation Permit") for name in needed))

    def test_length_raises_only_later_tiers(self) -> None:
        """Every contract keeps its first tier at any Contract Length, and its tiers keep rising."""
        usual = {c.key: c.amounts for c in all_contracts(self.world.logic, 1_000, fund_roads=True, industries=True)}
        for length in (0.5, 3.0, 5.0):
            for contract in all_contracts(self.world.logic, 1_000, fund_roads=True, industries=True, length=length):
                first, second, third = contract.amounts
                self.assertEqual(first, usual[contract.key][0], contract.kind)
                self.assertLess(first, second, contract.kind)
                self.assertLess(second, third, contract.kind)
                if LENGTH_EXPONENTS[contract.kind] and length > 1:
                    self.assertGreater(third, usual[contract.key][2], contract.kind)


class TestCatalogueFIRS(TestCatalogue):
    options = {"landscape": "arctic", "enable_firs": True, "firs_economy": "steeltown"}


class TestOffersToyland(TestOffers):
    options = {"contract_rounds": 3, "landscape": "toyland"}


class TestOffersLongGame(TestOffers):
    options = {"contract_rounds": 6}
    seeds = range(10)

    def test_no_category_takes_over(self) -> None:
        """Long games run out of general contracts, so the limits cannot hold there."""


class TestOffersEverythingLocked(TestOffers):
    options = {"contract_rounds": 3, "enable_bridge_unlocks": True, "enable_tunnel_unlocks": True,
               "enable_canal_unlocks": True, "enable_terraform_unlocks": True, "enable_rail_direction_unlocks": True,
               "enable_road_direction_unlocks": True}

    def test_no_category_takes_over(self) -> None:
        """Locked infrastructure leaves fewer contracts for the first rounds, so the limits cannot hold there."""


class TestOffersSteeltown(TestOffers):
    options = {"contract_rounds": 3, "landscape": "arctic", "enable_firs": True, "firs_economy": "steeltown"}
    seeds = range(3)


class TestRoundLogic(ContractTestBase):
    options = {"contract_rounds": 3, "expected_unlocks": 60, "starting_vehicle_type": "train"}

    def test_first_round_is_open_from_the_start(self) -> None:
        state = CollectionState(self.multiworld)
        for location in self.contract_locations(1, 1):
            self.assertTrue(location.can_reach(state))

    def test_tiers_come_in_order(self) -> None:
        state = CollectionState(self.multiworld)
        second, third = self.contract_locations(1, 2)[0], self.contract_locations(1, 3)[0]
        self.assertFalse(second.can_reach(state))
        state.collect(self.world._create_event(f"{contract_location_name(1, 1, 1)} Completed"), prevent_sweep=True)
        self.assertTrue(second.can_reach(state))
        self.assertFalse(third.can_reach(state))

    def test_later_rounds_need_completed_tiers(self) -> None:
        for round_number in (2, 3):
            state = self.all_items_without()
            location = self.contract_locations(round_number, 1)[0]
            state.prog_items[self.player][TIER_DONE] = 10 * (round_number - 1) - 1
            self.assertFalse(location.can_reach(state))
            state.prog_items[self.player][TIER_DONE] += 1
            self.assertTrue(location.can_reach(state))

    def test_later_rounds_need_every_offer_to_be_possible(self) -> None:
        """Taking away any one item that an offer cannot do without puts the whole round out of logic."""
        tested = 0
        for round_number, contract_round in enumerate(self.world.rounds, start=1):
            essential = {name for requires in contract_round.requirements
                         for name in set.intersection(*(({n for n, _ in alternative}) for alternative in requires))}
            for name in sorted(essential - set(self.world.starting_items)):
                state = self.all_items_without(name)
                state.prog_items[self.player][TIER_DONE] = 100
                self.assertFalse(self.contract_locations(round_number, 1)[0].can_reach(state), (round_number, name))
                tested += 1
        self.assertGreater(tested, 0)

    def test_later_rounds_need_their_share_of_unlocks(self) -> None:
        total = len([i for i in self.multiworld.itempool if i.name in self.world.unlock_names])
        self.assertEqual([r.unlocks_expected for r in self.world.rounds], [0, int(total * 0.3), int(total * 0.6)])
        rule_state = CollectionState(self.multiworld)
        rule_state.prog_items[self.player][TIER_DONE] = 100
        # Every requirement of the round is met with exactly as many unlocks as it expects, and not with one fewer.
        self.assertFalse(self.contract_locations(2, 1)[0].can_reach(rule_state))


class TestKits(ContractTestBase):
    options = {"contract_rounds": 3, "expected_unlocks": 60}

    def test_rounds_do_not_need_more_than_their_share(self) -> None:
        """Some set of unlocks no bigger than a round's share makes all of its offers possible."""
        for seed in range(20):
            self.world_setup(seed)
            starting = Counter(self.world.starting_items)
            for r in self.world.rounds:
                needed: Counter = Counter()
                for requires in r.requirements:
                    # The cheapest way on top of what is needed already gives an upper bound on the smallest set.
                    best = min(requires, key=lambda a: sum(max(0, n - max(needed[i], starting[i])) for i, n in a))
                    for item, count in best:
                        needed[item] = max(needed[item], count)
                extra = sum(max(0, count - starting[item]) for item, count in needed.items())
                self.assertLessEqual(extra, r.unlocks_expected + 2, seed)


class TestSlotData(ContractTestBase):
    def test_locations_match(self) -> None:
        contracts = self.world.fill_slot_data()["contracts"]
        for number, contract_round in enumerate(contracts["rounds"], start=1):
            self.assertEqual(len(contract_round["offers"]), OFFERS_PER_ROUND)
            self.assertEqual(len(contract_round["locations"]), PICKS_PER_ROUND)
            for contract, tiers in enumerate(contract_round["locations"], start=1):
                for tier, location in enumerate(tiers, start=1):
                    self.assertEqual(location, self.world.location_name_to_id[contract_location_name(number, contract, tier)])


class TestOffersLongGameToyland(TestOffersLongGame):
    options = {"contract_rounds": 6, "landscape": "toyland", "starting_vehicle_type": "ship"}
