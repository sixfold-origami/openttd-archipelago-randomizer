# OpenTTD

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
The YAML also controls when the logic expects you to have certain infrastructure, such as bridges or canals, and how many vehicle unlocks you should have for each mission tier, although the defaults should be sensible.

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
