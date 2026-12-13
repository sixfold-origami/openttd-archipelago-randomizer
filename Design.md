# Design

Working design notes for the new implementation. `Planning.md` holds the goals; this file holds the decisions.

## Repository layout

- `game/` — vendored upstream OpenTTD (release tag in `tools/openttd-upstream-version`), plus our changes.
  - `game/src/archipelago/` — all AP game code lives here; vanilla files only get small hook calls.
  - `game/src/3rdparty/{apclientpp,wswrap,websocketpp,asio}` — vendored header-only AP client stack.
- `apworld/openttd/` — the Archipelago world.
- `tools/` — upstream update script, data extraction, packaging.

Updating OpenTTD: `tools/update-openttd.sh <tag>` applies the upstream diff between tags onto `game/` with a 3-way merge.

## AP client

- apclientpp, wrapped in a small static library compiled as C++17 (websocketpp 0.8 does not compile as C++20).
  The wrapper exposes only std types, so no OpenTTD TU ever includes websocketpp/asio.
- `poll()` is called from the game loop; all callbacks run on the main thread, so no locking around game state.
- Connection details are entered in an in-game window and remembered in the AP config file. No launcher.

## Identity: never match on strings

- Every item's effect is described in slot_data by **id**, not name. AP item names are display labels only.
- Engines are identified by `(vehicle type, grfid, internal id)`. For vanilla engines grfid is 0 and the internal
  id is the index in the original engine table, which is what `EngineOverrideManager` already uses.
- This removes the en_GB / en_US failure entirely.

## Items

- **Vehicles**: one progressive item per class (`Progressive Rail Vehicle`, `... Road Vehicle`, `... Ship`, `... Aircraft`).
  Each copy unlocks the next pack of that class:
  - Rail: steam, diesel, electric, monorail, maglev. Only temperate has electric engines.
  - Road: three generations, split at 1950 and 1985.
  - Ships: two generations, split at 1960.
  - Aircraft: propeller planes, then jets split at 1979 and 2000. Toyland has no planes after 2000.
  - Airports come with the aircraft packs, and every plane arrives with an airport it can use.
  - Vehicles from NewGRFs join the pack of the vanilla vehicle of their class closest in introduction date.
  - slot_data carries each chain as an ordered list of packs of engine keys; the game unlocks the first N packs once it has received N copies.
- Wagons are free by default (`enable_wagon_unlocks: false`); unlocked engines are buildable regardless of date and never expire.
- Progressive Star Visibility ×3, utility items, speed boosts, traps: as in Planning.md.

## Logic

All placement goes through AP's normal fill with real access rules. No `place_locked_item` of our own progression.

- Because the unlock chains are deterministic and known at generation time, what a contract needs is exact. It is kept as
  a list of alternative item sets, e.g. {Progressive Rail Vehicle x1, Coal Transportation Permit x1}. The same lists
  drive the access rules, the choice of contracts and the missing items shown in game.
- **Contracts** (`contracts.py`): every round offers 15, the player accepts 5, and each has 3 tiers.
  - All offers are drawn in `generate_early`, before the fill. Nothing is offered twice in a seed.
  - Each round has a *kit*: the starting items plus a random set of unlocks, growing evenly to `expected_unlocks` percent
    for the last round. A round only offers what its kit makes possible, which bounds how many items it can demand.
  - At most 6 offers about one cargo and 5 about one vehicle class, unless that would force a repeat.
  - Locations are slots ("Round 2 Contract 3 Tier 1"), because the player decides which contracts fill them. So a round is
    in logic when all 15 offers are possible, `10 * (round - 1)` tiers are done and its share of unlocks is found.
  - Tier n needs the event of tier n-1. Tiers are never blocked in game; the amounts make them complete in order.
  - The map does not exist at generation time, so each round carries 3 backups that work on any map with any items. The
    game swaps one in when an offer has no industry for its cargo. Only backups may repeat.
- **In game** (`ap_contracts.cpp`): progress is stored per accepted contract and starts at zero, except for contracts about
  how things are right now (vehicles running, stations, towns served), which existing vehicles and stations count for.
  - How cargo has travelled (times transferred, vehicle classes used, signals passed) is kept on each cargo packet in
    `ap_cargo.h`, as it survives transfers and splitting there. Packets with different histories are not merged.
    Savegames store the fields by name, so saves without them still load.
  - Short trips are measured against the map: up to the average distance from a town to its 3 nearest for flights, and
    1.5 times that for boats.
  - A station is in service when cargo was picked up or dropped off there recently. The game only rates pickups.
- New kinds of contracts raise the slot data version, so older games refuse such seeds. The game still accepts versions
  from `AP_SLOT_DATA_OLDEST_VERSION` on.
- **Shop**: slots open in even steps with completed tiers, and all are open when the last round opens.
- **Stars**: star locations require `Progressive Star Visibility ≥ 1`.
- **Victory**: the monument needs 10 contract tiers per round (as if to open one more round), a sixth as many third tiers,
  `goal_cargo_types` kinds of cargo delivered, and optionally figurines. Logic also asks for the last round's share of
  unlocks, so it can be paid for. Cargo that needs a bank is not counted on, as the map may not have one.

## Locations

- Contract tiers, shop slots, stars, ruins (later).
- Location ids are fixed per category block so the class-level registry is stable.
- The game sends checks by **location id** (it has the data package), never by name.

## Shop

- Shop slots are ordinary locations; the fill may put any player's item there.
- Labels come from `LocationScouts` (sent with `create_as_hint: 0`), showing the receiving player and item name.

## Milestone 1

Vehicles (all three modes), missions, shop with foreign items, goal, DeathLink, Linux build.
Then: stars, ruins, traps/utility, infrastructure toggles, FIRS, Windows.
