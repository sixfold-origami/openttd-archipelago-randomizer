# OpenTTD Archipelago Randomizer

This is an [Archipelago](https://archipelago.gg/) randomizer implementation and APWorld for [OpenTTD](https://www.openttd.org/).

## What does randomization do to this game?

Every transportation vehicle starts locked.
Vehicle items unlock new vehicles: either progressively in roughly historical order, or one item per vehicle.

Optionally (and enabled by default), cargo types can be randomized.
Cargo items, called "Transportation Permits", unlock the ability to transport new cargo types.
Vehicles won't load a cargo until you've found the appropriate item.

Optionally, other infrastructure capabilities (tunnels, bridges, canals, airport types, rail directions, etc.) can be randomized and must be found in the multiworld.

Checks are primarily found by completing **missions**, which are generated randomly as part of the seed.
Mission examples include things like transporting a total amount of cargo to specific places, having at least X stations, etc.
There is also an in-game shop which contains Archipelago items for purchase, with more of the shop opening up as you complete missions.

Filler items are a mix of helpful utilities (cash, demand boosts, town and industry boosts) and traps (recessions, strikes, disasters, etc.), whose frequency can be tuned in the YAML.
The YAML also controls when the logic expects you to have certain infrastructure, such as signals or bridges, and how many vehicle unlocks you should have for each mission tier, although the defaults should be sensible.

## What is the goal?

OpenTTD has no traditional "win" state, so completing the archipelago requires that the player construct the "Best Transport Company in the World" monument, which can be done in any town or city through the local authority window.
In addition to costing money, the monument can have any of the following requirements (all of which are on by default):
- Company value
- World population
- Active vehicles
- Total cargo delivered
- Yearly profit
- Completed missions
- Collecting a percentage of the "Miniature Train Figurines" (which serve no purpose other than to fulfil this goal)

The exact values required are configurable, with sensible defaults.

## Setup

### For Hosts

Download the `.apworld` from the [releases page](https://github.com/sixfold-origami/openttd-archipelago-randomizer/releases) and copy it into your custom worlds folder, as normal.

Optionally, download the `OpenTTD.yaml` template, or generate it yourself using Archipelago's YAML generation features.

### For Players

Instead of a mod or NewGRF, this OpenTTD Archipelago is implemented by forking the original (open source) game and modifying the game logic directly.
As a result, "OpenTTD Archipelago" can be installed alongside your normal OpenTTD install without interfering with it.

1. Download the OpenTTD Archipelago build for your platform from the [releases page](https://github.com/sixfold-origami/openttd-archipelago-randomizer/releases) and either unpack or install it.
	1. Windows has both an installer `.exe` and a self-contained `.zip` as options. If using the installer, simply run the installer. If using the zip, simply extract the zip to any folder and run `openttd.exe`.
	2. Linux has both a generic `.tar.xz` and an `AppImage`.
2. Start it, open **Archipelago** from the main menu, enter the server address, slot name and password, and connect.
3. The game creates the world for your seed and keeps its own save for that slot, so reconnecting resumes it automatically.

### NewGRFs

Any NewGRFs you've enabled in OpenTTD Archipelago are kept when the game creates your world.
Any NewGRF that only adds new vehicles should Just Work™.
Vehicles from NewGRFs unlock alongside the base game vehicle closest to them in introduction date, but do not count towards logic.

FIRS is supported as an option, but must be enabled through the YAML (since the logic needs to know which cargos exist to implement cargolocking).
Please file an [issue](https://github.com/sixfold-origami/openttd-archipelago-randomizer/issues) if you want other NewGRFs added.

## Features

- **Vehicle randomization** locks transportation vehicles, which are unlocked either progressively per class (rail, road, ships, aircraft) or as individual items.
- **Cargolocking** locks the ability to transport each type of cargo.
- **Infrastructure randomization** makes it so that different capabilities must also be found to be unlocked (rail and road directions, signals, bridges, tunnels, canals, airports, terraforming, and town actions).
- **Tree randomization** (off by default) causes every cosmetic tree to be its own item. Because it is funny.
- **Missions** across four tiers can be completed to find checks.
- **A shop** containing items from across the multiworld for purchase.
- A flexible and intentional **goal system**:
	- Victory is triggered by a final large purchase.
	- Additional victory conditions must be met in addition to this, spanning various things that a good transport company would have.
- Optional **stars** system for extra locations. Stars spawn on the map and must be hunted for and clicked.
- Optional **ruins** as extra locations. Ruins spawn on the map and cargo must be delivered to them to "explore" them. (Sends a check.)
- Support for **basic NewGRFs**, as long as they only add vehicles.
- Options to enable [**FIRS**](https://grf.farm/firs/5.2.0/html/economies.html).
- Configurable **utility items**, such as cash injections, industry boosts, reliability boosts, etc.
- Configurable **traps**, such as base game disasters, breakdown crises, product recalls, etc.
- Configurable **logic expectations** for fine tuning, with sensible defaults.

## Differences from Other Implementations

This archipelago implementation is based off [solida1987/openttd-archipelago](https://github.com/solida1987/openttd-archipelago/) and [kbab13reel/openttd-archipelago](https://github.com/kbab13reel/openttd-archipelago) (the cargolock implementation), although it is not a direct fork of either.

We thank `solida1987` and `kbab13reel` for their work!

Major changes between this implementation and the original `solida` implementation are:
- OpenTTD is updated to 15.3 instead of 15.2.
- First-class support for Linux.
- Some bug fixes and UI improvements.
- An external launcher is no longer needed: just launch OpenTTD Archipelago and enter connection settings through the UI, like other games.
- Logic and progression improvements have been made, so OpenTTD progression items can actually be found in other players' worlds.
- Vehicles can now optionally be unlocked "progressively", which grants them in roughly historical order instead of fully random. (Full random is still supported as an option.)
- The stars system has been reworked: "Progressive star visibility" items are included in the pool to make stars easier to find over time. Stars are only in logic if at least one visibility item has been found. Stars are also off by default.
- Cargolocking has been added as an option.
- Progressive speed boosts, wagon unlocks and per-role vehicle unlocks have been removed.
- Colby, demigods, and the God of Wackens are not implemented.

Major changes between this implementation and the cargolock implementation are:
- Stars and ruins have been added.
- All four climates are available.
- FIRS is available.
- More options for vehicle unlocking (see above). To play with the original cargolock settings, use the `cargolock` option for `progressive_item_count_preset`.
- More infrastructure capabilities can be randomized, including signals, airports, rail/road directions, and town actions.
- A more detailed goal and victory system.

## AI Disclosure

LLM coding agents were used for the development of this project.
- All documentation was hand authored by me.
- Game design and direction was handled by me.
- Code implementation was handled by the LLM.
