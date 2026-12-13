# Contract list

## Cargo

- {CARGO} Courrier: Deliver X cargo
	- One contract variant for each cargo type
	- Make the first tier very low, so it's basically just "deliver this once"
	- Tier two can be something that requires a few train runs or so
	- Tier three can be about triple that
- Service Request: Deliver from/to specific industry locations on the map
	- Two variants, one for taking from, one for delivering to
	- These should always have a few location options to choose from, say up to 3
- Specialized Delivery: Deliver X cargo type with Y vehicle class
	- Scale the exact delivery numbers based on the classes; some have inherently higher or lower throughput
	- Similar design constraints to the "{CARGO} Courrier" contract, but these would be expected to have numbers on the slightly low side, since it's inherently more constrained than courrier
- Longhaul: Transport cargo a total distance (overall)
	- Any cargo counts for this
	- This should scale both with the amount of cargo transported and the total distance along the path

## Vehicle classes

- Caravan: Have at least X vehicles traveling from the same source to the same destination simultaneously
	- Scale with number of vehicles
- Opinionated: Have at least X active vehicles from Y class
- Empire: Have at least X of a certain station type (train/bus/truck/dock/airport)
- Transit Hub: Have a single station with at least X vehicle stops in a year
	- One of these for each vehicle class
- Silk Road: Have a single route make at least X dollars in gross revenue in a single month
	- Having multiple vehicles with shared orders all count towards the same total
	- Split by vehicle class
- Odyssey: Have a ship travel at least X km through a canal
	- Slowly grows over time
- Over the River: Have a train travel at least X km through a tunnel or over a bridge
	- Slowly grows over time
- Through the Wood: Have a road vehicle travel at least X km through a tunnel or over a bridge
	- Slowly grows over time
- Smooth Brained: Have a train make a delivery without going through a single signal
	- Scale with amount delivered
- Puddle Hopper: Make a large number of short distance flights
	- The distance here should be somewhere around the average distance between adjacent towns
	- The idea is that you can set up two airports in most pairs of adjacent towns on the map and it will work
	- Scale with total number of flights done. This number can be kinda high tbh.
- Across the Lake: Make a large number of short boat trips
	- Basically same design as Puddle Hopper
	- Probably need the distance to be a bit longer to make this possible
- Rainbow: Have a trip where the cargo transfers between each class of transportation at least once (rail, road, sea, air)
	- Scale with amount delivered this way

## Make money lmao

- In the Black: Gross operational profit in a year
- Good Returns: Operational profit margin in a year
- Big Spender: Gross revenue in a year
- Household Name: Service at least X towns

## Ratings and local authority

- Boom Town: Getting a specific town/city to certain population targets
	- This should be based in part on the town/city's starting population, just so that it doesn't take forever
- Efficient Service: Keep a station at a certain rating for a certain amount of time
	- Any station counts
	- You don't need to keep a streak, it's just total time
	- Time is the scaling factor
- Beloved: Keep at least one local authority rating above a certain level for a certain amount of time
	- You don't need to keep a streak, it's just total time
	- Time is the scaling factor
- Villified: Make a town/city hate you for at least 6 months
	- Tier 1 is one town/city, tier 2 is 2 towns/cities, tier 3 is 3 towns/cities
- Michelin Star: Spend at least X dollars on advertising
	- Total spent
	- Tier 1 should be achievable with a single campaign of any size
	- Tier 2 is a few campaigns of medium or bigger
	- Teir 3 is a handful of big campaigns on top of that
- Narcissism: Build a statue of the company owner in towns
	- Tier 1: 1 town
	- Tier 2: 5 towns
	- Tier 3: 15 towns
	- Having tier 3 be every town is extremely funny, but ungodly expensive. It also causes this to change difficulty based on map size, which is a bit awkward.

## Other

- Earthshattering: Do a certain amount of terraforming
	- Each cell affected is one point, moving it up or down by one level is one point.
	- Phrase this in terms of kilometers or something
- Shinkansen: Have a passenger line that travels above a certain speed for at least a certain number of kilometers
	- Tier based on total km traveled
	- As with others, tier 1 should be very easy, 2 some effort but not a ton, 3 a moderate effort
- High Five: have two vehicles pass each other going opposite directions on adjacent rails
	- Allow this at perpendicular bridge crossings too, fuck it
	- For planes/boats, they just need to be near each other
	- For road vehicles, the must be on the same road
	- For trains, the tracks must be adjacent
- Footgun: Fund road resurfacing in a town/city where you have at least one bus or truck station
- Bucket Brigade: Transfer at least X total cargo to a station
	- This uses the "transfer" drop off option
- Hot Potato: Have a journey with at least 6 transfers
	- Scale with the amount of cargo that goes through the route
- Coast to Coast: Make a delivery that's a distance of at least 80% of the side length of the map away from its origin
	- Scale with amount of cargo delivered at this distance
