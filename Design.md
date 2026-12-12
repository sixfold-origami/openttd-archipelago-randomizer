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

- Because the unlock chains are deterministic and known at generation time, "can carry cargo X by class C" is exact:
  it is `has(Progressive C, k)` where `k` is the position of the first pack in the chain that can carry X.
- **Mission tiers**: each mission gets a paired event location holding a `"<Tier> Mission Done"` event item.
  - In-game tier gate "complete N easy missions to see medium" is expressed exactly as `has("Easy Mission Done", N)`.
  - Shop slot visibility ("slot k opens after m missions") is expressed the same way.
- **Mission requirements**: cargo / vehicle-class missions require the matching carry capability; generic missions
  ("earn £X", "N stations") require any cargo capability. Harder tiers additionally require a number of packs of
  one class that can do the job, set by `expected_vehicle_packs`.
- **Stars**: star locations require `Progressive Star Visibility ≥ 1`.
- **Victory**: requires the extreme tier to be reachable plus cargo capability.

## Locations

- Missions (easy/medium/hard/extreme), shop slots, stars, ruins (later).
- Location ids are fixed per category block so the class-level registry is stable.
- The game sends checks by **location id** (it has the data package), never by name.

## Shop

- Shop slots are ordinary locations; the fill may put any player's item there.
- Labels come from `LocationScouts` (sent with `create_as_hint: 0`), showing the receiving player and item name.

## Milestone 1

Vehicles (all three modes), missions, shop with foreign items, goal, DeathLink, Linux build.
Then: stars, ruins, traps/utility, infrastructure toggles, FIRS, Windows.
