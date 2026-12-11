# Planning

There was an original implementation that I have a lot of opinions about...

## Keep

There's a lot that I like about solida's implementation:
- Having a list of reasonably generic goals for "winning" is very good!
- Using a long list of missions for checks is great
- Unlocking vehicles as items is also good!
- Implementing the AP client by just forking the original OpenTTD is actually a pretty good idea
	- It keeps saves and config separate from any other install
	- We can add whatever custom game logic and UI we want without having to go through the normal scripting system
- The utility items and speed boosts are good
- Ruins are cool as an option
- The traps are good
- There are a variety of settings in the yaml that are, for aught that I can tell, just taken from the original OpenTTD generation/scenario settings. We should also include these, since we'll be handling map generation (at least in the initial implementation). Everything in the following sections of the yaml can just be kept:
	- Economy & Finance
	- Vehicles & Infrastructure
	- Towns & Environment
	- Disasters & Accidents
- We should keep built-in support for NewGRFs for now. Down below I mention that it would be nice if users can bring their own, but to start, just make sure we have FIRS included as an option
- The following settings should also basically be ripped as-is:
	- `starting_vehicle_type`
	- `starting_vehicle_count`
	- `win_difficulty`
	- `win_custom_*`
	- `shop_price_tier`
	- `starting_cash_bonus`

## Drop

There are some things we should not include from the original implementation:
- Colby
- Demigods
- All the God of Wackens stuff
- I think the `multiplayer_mode` setting can also be dropped because we're dropping all the things that are incompatible with multiplayer
- `community_vehicle_names`
- Needing a separate launcher is _bad_
	- Do not do this
	- No it is not more convenient

## Definite Changes

There are a handful of specific things I definitely want to change:
- First party linux support (we were able to hack around it with some effort, but this shouldn't be necessary!)
- Adding a search bar and some basic filters to the missions menu would go a long way
- The shop should be able to contain other items from the AP multiworld. When I played, it only had my own items.
	- Having shop visibility tied to missions completed was neat though
- The in-game AP text client would be better if it used the canonical colors, but I don't know how hard this actually would be to implement
- The stars mechanic has a problem: if another player hints a critical item and it's at star #41, the optimal play is for you to drop everything and play the Where's Waldo Slot Machine until you find it. This sucks!
	- Stars are a neat feature because they give you a minigame to play while you wait for your lines to make money, so I like having them as an option
	- (Note that I already made a change in the original impl to make the stars easier to see by color, but a bit smaller. We should revert this before making changes.)
	- Instead of being able to buy star reveals, there should be 3 "progressive star visibility" items in the item pool:
		- Level 0 (start of game): Stars have a black border and are transparent on the inside, like they were in the original.
		- Level 1: Stars are a slightly dull yellow on the inside with a darker yellow border. Use the colors from the ad-hoc modification I made
		- Level 2: Stars are bright magenta, with a slightly darker magenta border
		- Level 3: The star menu can reveal any star still on the map (like the paid reveals from the original)
	- There should never be a progression item in logic until the OpenTTD player has recieved at least one star visibility item. (Not sure how expressable this is in the archipelago logic though...)
- The original has a bug where certain items don't get recieved if the user isn't using the UK localization. It checks for english localization, but certain items fail if you use en_US because of spelling differences
	- We should ideally fix this by not relying on exact string matching for item names... Not sure how viable that is though.
- We should add a setting for "Progressive Vehicles" and enable it by default
	- Each vehicle class (road, sea, air, rail) would have a separate "progressive vehicle" item
	- Each progresive vehicle recieved unlocks one new vehicle from that category, in timeline order
	- This lets you keep the steady improvement in capabilities from the vanilla game. It's kinda awkward that in full rando, you can get a vehicle from the far distant future of 2002 and it completely outclasses anything else you might find.
	- Disabling it fully randomizes all the vehicles, like the original implementation

## Progression

The progression system and logic seem kinda fucked in the original implementation
- The fact that you have to enable all randomization for everything in order to use sphere progression is... not great
- I like having multiple toggles for enabling unlocking for certain mechanics
- The `victory_vehicle_requirement` and `*_tier_vehicle_multipler` settings are massive design smells
	- Why is this a config parameter
	- Figuring out what the player needs for victory to be achievable is literally your job
- Not requiring bridges/tunnels to be in logic for medium missions, but requiring them for hard missions is a bizzare choice
	- This is especially strange, given that most of the missions in the harder tiers are things like large numbers of stations or concurrent vehicles
- It is unclear to me if the original implementation includes any progression logic at all

## Experimental Ideas

There are some things that I think are neat ideas, but need more research and design first:
- Having some sections of the map be gated off until an appropriate AP item is found. Something like a "regional building permit", although we should pick the name based on something more realistic. (I don't know enough about law or construction to know what the best name would be.)
- Progressive station size is a cool idea, although I'm not sure how easy this would be to enforce...
- Supporting arbitrary NewGRFs (The Japan Set for example) would be cool but probably somewhere between "very hard" and "impossible"
- Supporting custom scenarios in a seamless way would be very nice, but possibly tricky
	- This would let us cut a ton of world generation and economy settions from the yaml, which would be nice
	- Plan (from investigating the code):
		- Hard requirement: climate and FIRS economy must match the slot, since logic, cargo items and missions come from that data set
		- Risks: industries must exist (cargo logic assumes the climate's industry types are on the map), and town missions are capped from YAML map size/town count
		- Stars, ruins and mission targets are already placed at runtime, so they work on any map
		- Step 1, custom generation + heightmaps (small-medium): instead of auto-generating, open the normal world generation window prefilled from the slot, with climate and NewGRFs locked; hook into the "create the world" flow in `ap_session.cpp`
		- Step 1 also needs: a check at game start that climate/FIRS still match, and a game-side cap that lowers town-mission targets to the real town count (fixes the town risk for every source)
		- Step 2, scenarios (medium): load a chosen scenario instead of generating, run the same validation (refuse on climate/FIRS mismatch), warn about cargo with no producing industry
		- Add a YAML option like `world_source: generated / custom / scenario` so seed authors opt into the risk
- Having a better or more interesting mission list is on the table
	- The original implemntation had a lot of missions of the flavor of "make your network bigger idk", which didn't provide as much opinionation as I would like
- ~~Having a clear condition for getting at least X maguffins (strawberries, golden pegs, etc.)~~ Done
- ~~Cargolock was praised for having good balance config options, so probably do a rigorous comparison at some point~~ Done
