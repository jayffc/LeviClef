# Improvement plan

Ordered by effect in the game. "Done" means implemented with host tests and an
Android build; none of it is confirmed on a device until noted in TESTING.md.

| # | Problem | Plan | Status |
| --- | --- | --- | --- |
| 1 | The bot never sprints except in gap jumps | Sprint on straight, level, dry stretches | Done in 1.6.24 |
| 2 | Mining and `goto` routes stop every 1-4 blocks | Walk the whole unobstructed stretch, up to 16 moves | Done in 1.6.24 |
| 3 | Falling into deep water or lava ends the task | Swim to the nearest shore and resume; stop after 30 s or 8 falls | Done in 1.6.24 |
| 4 | Drops are collected after every single block | Mine up to 7 connected blocks, then collect | Done in 1.6.24 |
| 5 | Exploring rescans mostly the same terrain | Move 24 blocks and dig towards each ore's height | Done in 1.6.24 |
| 6 | A block in an unloaded chunk ends the task | Skip that block | Done in 1.6.24 |
| 7 | 21 settings had no effect; help did not fit the HUD | Remove them; six help lines | Done in 1.6.24 |
| 12 | No way to see the whole bot run before a device test | Simulated game in the host tests | Done in 1.6.25 |
| 13 | Drops left behind or waited for too long | Walk to the item itself; mine again what was lost | Done in 1.6.25 |
| 14 | Route planning did not know how long digging takes | Hardness and owned tools set the price | Done in 1.6.25 |
| 15 | `farm` needed a block broken by hand first | Use the same held input as mining | Done in 1.6.25 |
| 16 | Combat starts late and is interrupted by knockback | Engage earlier and keep fighting while the monster is near | Done in 1.6.26 |
| 17 | Deep water is walked around, never crossed | Swim at the surface as part of a route | Done in 1.6.27 |
| 18 | `build` leaves out everything above two blocks | Climb on blocks of its own and remove them again | Done in 1.6.28 |
| 20 | `build` leaves gaps on slopes, among flowers and under trees | Clear the site first; dig out of the way what blocks it | Done in 1.6.29 |
| 19 | Placing a block came before defending | Fight first; no pause while a monster is close | Done in 1.6.28 |
| 21 | Nothing below sand or gravel could be dug, so the bot got stuck in it | Dig what comes down as well, unless water could follow | Done in 1.6.31 |
| 22 | No crafting table where the bot stood (shallow water, leaves, behind a wall): the recipe failed, or took 20 s longer | One search for the nearest place that will do, spread over ticks instead of cut off after 8 ms | Done in 1.6.31 |
| 23 | With LeviLauncher 1.7.3 or later the bot reached a block and never broke it: the launcher dropped its button | Turn the launcher's input on for each press; stop with an explanation if presses are still lost | Done in 1.6.32 |
| 24 | `netherprep` never got through from nothing: hunts stuck, tables out of reach, a full bag, creepers and archers | Hunt with the routes of `goto`; walk back to a station or make another; throw junk away; run or hide from what cannot be fought | Done in 1.6.34: 90 of 96 simulated worlds, 0 of 8 before 1.6.33 |
| 25 | The Nether portal was never finished: half a frame, then no route | Build it with `build`, where it takes the least work | Done in 1.6.33: 48 of 48 simulated worlds |
| 26 | The portal needs ten obsidian, and the bot can only find it | Make it from a lava pool with a water bucket, without falling in | Done, see 31 |
| 27 | Blazes, endermen, the way to a fortress and the way back had never been tried | Add them to the simulated game first, then fix what it shows | Done in 1.6.34: 40 of 48 simulated worlds, 16 of 24 when the health cannot be read |
| 28 | Without armor a skeleton can kill the bot | Shield up while closing in; get a chestplate before the other iron | Open: the six worlds of 96 that fail |
| 29 | In the Nether a fireball can throw the bot off a ledge | Keep away from edges while blazes are near; add ghasts to the simulated game | Open |
| 30 | The stronghold has to be found by hand | Combine the `strongeye` steps into one search, dig to the room, fill the frames | Done in 1.6.36 |
| 31 | The portal takes 10 obsidian, and the bot only looks for ready-made ones | Carry lava to a hole beside a water source and mine it there, away from the lava | Done in 1.6.35 |
| 32 | A full bag stopped the task until the player made room | Throw junk away in good time, also from the rest of the bag | Done in 1.6.35 |
| 33 | Nothing fights the dragon | Add the End, crystals and the dragon to the simulated game first | Done in 1.6.37: 34 of 36 simulated worlds |
| 35 | It walked from block to block, stopped at every step and stood still to think | Run in straight lines, jump before the step, plan the way on while running | Done in 1.6.38: 200 m in 45 s instead of 65 s |
| 36 | It stood still to search, and took the closest ore even if it was inside solid rock | Remember what it has seen, search while walking, compare several ores | Done in 1.6.38: three diamonds in 81 s instead of 205 s |
| 37 | It only noticed monsters once they were beside it, and stopped for every archer | Walk around them, leave them behind, run from creepers in time | Done in 1.6.38, see the night runs in TESTING |
| 38 | The whole game had never been played in one go, and one pause or death ended it | Play it from an empty inventory to the credits in many simulated worlds; try a failed step again elsewhere; go back for the things after a death | Done in 1.6.39: 24 of 24 simulated worlds |
| 39 | It ran itself hungry, could not heal, ate what it had just found and started over; it did not know melons | Take melons and hay on the way, remember where they grow, bake bread, cook before hunting on, walk instead of run when food is short | Done in 1.6.40 |
| 40 | It rested in the open to heal | Dig in three blocks down with a lid, and climb out again | Done in 1.6.40 |
| 41 | Iron was fetched and melted in small portions, one furnace at a time | All iron and coal first with the stone pickaxe, then one stop with up to four furnaces | Done in 1.6.40: 12 separate melts became one |
| 42 | A task stopped when the tool wore out | Make another one and go on where it worked | Done in 1.6.40 |
| 43 | A hunt for pearls or blaze rods can take hours in a bad place | Give up a bad place sooner and look in another kind of place | Open: one of 32 simulated games did not finish for it |
| 44 | At the lava the bot took aim, left and came back for ever | Wait for the bucket, tell springs from lava that ran there, give up aloud | Done in 1.6.42 |
| 45 | An ore skipped from one place was lost for the whole task | Look again before leaving | Done in 1.6.42 |
| 47 | The search for a fortress wandered and gave up | Go by how the game lays out the Nether, and remember what was seen | Done in 1.6.43: 24 of 24 simulated worlds, 583 s on average |
| 48 | Running water carried the bot away from its work | Step against the current; both names of water | Done in 1.6.44 |
| 49 | The bot stood still in a fight without cover | Notice blows in vain, leave archers it cannot reach, rest between walls, a spear to keep monsters off | Done in 1.6.44; the bow is still only used against the dragon |
| 50 | The search for ores and mobs went back and forth | Keep the direction, and stay with one animal | Done in 1.6.44 |
| 51 | Flint for the arrows took a quarter of an hour of looking for gravel | Put the same gravel down and dig it again | Done in 1.6.45 |
| 52 | Pearls, string and feathers each had a hunt of their own | Take them along on any hunt | Done in 1.6.45 |
| 53 | On a height in the Nether the bot builds bridges a hundred blocks long | Look for a way down first | Open |
| 54 | What it throws away lands at its feet and comes back | Into lava, water or a hole that is closed | Done in 1.6.46 |
| 55 | In narrow tunnels and on stairs it throws and collects for ever | A hole out of reach of the way ahead, whole stacks, or on with a full bag | Done in 1.6.47 |
| 56 | It still throws and collects on the way to a goal | Never while mining or walking: only into lava in the Nether, on the surface while hunting, and at the lava for obsidian | Done in 1.6.48 |
| 57 | By day the bot walked for miles after endermen that come out at night | Know day from night; do the rest first, then wait for the night in a shelter | Done in 1.6.49; reading the sky needs a device check |
| 58 | Interrupted while filling the End portal, the bot went for twelve new eyes | Count the eyes already in the frames; dig out of its own walls in that room | Done in 1.6.49 |
| 59 | In the portal room it went back and forth between two places beside a frame | Remember the places that did not serve | Done in 1.6.49 |
| 61 | The pickaxe broke in the shelter near the blazes, and the bot sat there for ever | Get the next one out of the bag | Done in 1.6.50 |
| 62 | With the End portal open the bot could not leave the stronghold to cook its meals | Dig through the bricks near its own open portal | Done in 1.6.50 |
| 60 | The hunt for blazes takes 50 to 110 minutes of a game and most of the deaths | Look at how it approaches the spawner and when it falls back | Open |
| 46 | After a death without its things the bot goes on nearly unarmed and dies again | Wait for the day in a closed hole before going back, over the surface | Done in 1.6.49 |
| 34 | A charge can throw the bot off the bridge to the End island | Cross faster or behind cover | Open |
| 8 | Player health was unknown, so the bot could not retreat | Read it from the player's own list of attributes, and go by an estimate only where that fails | The list is read as it is laid out in 1.26.60 since 1.6.42 (the first way, 1.6.34, looked for a linked list that is not there); needs a device check |
| 9 | `farm` cannot see whether a crop is ripe | Needs a verified block-state read | Blocked: device analysis |
| 10 | `build` ignores the direction of stairs, doors and logs | Needs a verified block-state read | Blocked: device analysis |
| 11 | `Bot.cpp` holds about 4000 lines of state machine | Move one task at a time into tested headers | Ongoing |
