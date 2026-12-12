# OpenTTD

## What does randomization do to this game?

At the start of the game, the player can only transport 1 cargo type, and only has access to a subset of the vehicles.
Additional "Transportation Permits" must be found in the world, which unlock the ability to transport new cargo types.
More vehicles can be unlocked by finding "vehicle packs" for each vehicle class (road, rail, sea, air).

Optionally, other infrastructure capabilities (tunnels, bridges, canals, rail directions, etc.) can be randomized and must be found in the multiworld.

Checks are primarily found by completing **contracts**, which are generated randomly as part of the seed.
Periodically, the player will be presented with 15 contracts, from which they must select 5.
Each contract has 3 tiers associated with it, which scale in size.
Completing each tier gives a check.
Contract examples include things like transporting a total amount of cargo to specific places, servicing at least X stations, etc.

There is also an in-game shop which contains Archipelago items for purchase, with more of the shop opening up as you complete contracts.

Filler items are a mix of helpful utilities (cash, demand boosts, town and industry boosts) and traps (recessions, strikes, disasters, etc.), whose frequency can be tuned in the YAML.

## What is the goal?

OpenTTD has no traditional "win" state, so completing the archipelago requires that the player construct the "Best Transport Company in the World" monument, which can be done in any town or city through the local authority window.
In addition to costing money, the monument has the following requirements:
- Completing a certain number of contract objectives of any tier
- Completing a certain number of contract objectives of tier 3
- Delivering at least X of the different cargo varieties
- Optionally, and on by default, the player must collect a percentage of the "Miniature Train Figurines" from the multiworld (which serve no purpose other than to fulfil this goal)

The exact values required depend on the YAML, with sensible defaults.
