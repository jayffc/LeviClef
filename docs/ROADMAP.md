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
| 8 | Player health is unknown, so the bot cannot retreat | Needs a verified health read for 1.26.60 | Blocked: device analysis |
| 9 | `farm` cannot see whether a crop is ripe | Needs a verified block-state read | Blocked: device analysis |
| 10 | `build` raises no scaffolds and ignores orientation | Scaffolding first; orientation needs block states | Open |
| 11 | `Bot.cpp` holds about 4000 lines of state machine | Move one task at a time into tested headers | Ongoing |
