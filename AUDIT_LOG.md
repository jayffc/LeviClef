# Audit in progress

Scope includes native input, survival state machines, file parsers, build scripts and regression coverage.
Baseline is 6f1e3e9a5ac30674c5c03d19a9be3abdb5b0aba5.
No standalone linter is configured. Validation uses host ASan/UBSan tests and Android CI.

## Findings
- Gzip.cpp reserved four times the compressed input before enforcing its output limit and narrowed input size to uInt. Replace eager reservation with bounded streaming and reject unrepresentable input.
- Nbt.hpp allowed a null data pointer with nonzero length, causing parser dereferences. Treat null input as empty.
- Audit remains incomplete. Runtime verification on Android remains pending.

## Second pass
- Litematic.cpp: INT_MIN dimensions reached abs(int), which is undefined. Validate all dimensions before taking their absolute values.
- Litematic.cpp: reject empty palettes and truncated/non-long packed state arrays instead of generating fabricated air/first-palette blocks.
- Litematic.cpp: enforce the aggregate cell budget before adding each region, and bound region coordinates to avoid addition/normalization overflow.
Covered by the host validation suite.

## Third pass
- Litematic.cpp previously appended into caller output and could retain stale blocks on failure. Parsing now stages a complete result and publishes only on success.
- Invalid regions previously produced silent partial builds. Reject the complete file if any region fails validation.
- Empty decoded results are rejected before dereferencing the first cell.
- Regression coverage reuses an existing output vector and verifies a truncated input clears it.

## Fourth pass
- Settings.cpp: CRLF configuration files retained a carriage return, silently disabling true boolean options and invalidating numeric values. Trim surrounding whitespace consistently for loaded settings, command keys/values and boolean reads.
- Android compilation from preceding parser audit remains to be checked.

## Inventory rearrangement
- Full inventories previously failed before checking whether common building blocks could merge into existing partial stacks. Allow a verified-capacity merge to free the hotbar. Truly full inventories still require space.

## Full inventory recovery
- Permit bounded, verified Q-key disposal of a common block stack already in hotbar when merge capacity is exhausted.
- Require 128 identical blocks elsewhere, verify selected slot, verify exactly one item removed per key press, release the key and abort on unexpected changes.
- Android drop-key behavior remains unverified on device.

## Baritone-inspired tool validation
- Mining now derives harvest requirements from the actual target block, rather than a command item alias.
- Tool monitoring also verifies the actual selected hotbar slot and bounds-checks the recorded slot before reading it.
- Direct slot swapping and durability need additional ARM64 ABI research. No Windows addresses are used.

## Mining inventory preflight (1.6.19-dev)
- Bot.cpp previously rejected mining at command entry when the required pickaxe was only in the main inventory. Live inventory now participates in the admission check so the existing transfer routine can equip it.
- Mining now prepares room before breaking a target with a known drop, and limits preparation to one attempt per target if the inventory refills.
- SurvivalTasks.hpp now tracks ancient debris and individual log species for pickup verification. Progression tests cover the planned mining input/output pairs.
- InventoryProbe.hpp previously required room to merge every matching hotbar stack, although a single quick-move transfers one source slot. Check capacity for the largest matching single stack.
- Bot.cpp now rechecks the source count and reserve before each individual drop. Release the drop key on the following update even when the UI callback has no player pointer. Prefer disposing of the smallest eligible stack.
- Placement tests exercise partial stacks, a full ore stack, a changed source count, loss of the reserve and exclusion of diamonds. Device-level input and pickup remain to be verified.

- The mine command used ore aliases for tool selection but retained a substring query for target selection and an unrelated pickup baseline. Canonicalize diamond and raw-metal aliases at command entry. Integration tests exercise regular/deepslate targeting, reject storage blocks and verify the tracked drop.
- World.cpp treated all stems as logs and individual species as substrings. Share the wood predicate with inventory planning, exclude crop and mushroom stems, and preserve exact species requests so the observed pickup matches the requested item.
## Navigation and settings pass
- FoodSearch.hpp, placement_test.cpp: ported the previously tested one-block dry descent fix onto the latest audit baseline so the next package does not regress cave exits.
- Bot.cpp, FoodSearch.hpp, placement_test.cpp: separate leaf-tolerant hunt target detection from the clear line required to strike. Reposition instead of indefinitely attempting to hit through cover.
- Settings.cpp, Settings.hpp, settings_test.cpp: validate values according to their setting type, trim Windows line endings, and ignore invalid entries rather than silently applying or saving them.
- Settings.cpp, settings_test.cpp: save through a temporary file and rename after writing; failed persistence leaves the previous setting in effect.
- Scope still open: runtime behavior on the S20 FE and remaining native input/survival call paths.

## Follow pass
- Bot.cpp, FollowTarget.hpp: require native player classification before using player-only accessors; ignore unusable positions before coordinate conversion.
- Bot.cpp: drop stale waypoints when a player disappears or the route has no moves, keep the follow session active for reacquisition, and honor the no-target polling delay.
- nearby_actors_test.cpp: cover absent classifiers, non-player filtering and invalid coordinates.

## Furnace pass
- Bot.cpp, Smelt22.hpp: the fuel phase previously counted a full batch after issuing one transfer from one stack. Issue one coal per transfer, fall back to the other inventory collection when a stack is exhausted, and still require received output before reporting success.
- progression_test.cpp: cover fuel split accounting and bounded inventory source fallback.

## Player telemetry and build origin
- Executor.cpp, PlayerPosition.hpp: a transient invalid view angle previously wrote non-finite movement. Neutralize input while position or rotation is unusable and resume the route without spending retry ticks.
- Bot.cpp: reject unusable local telemetry before running queued gameplay steps; clear saved position on world change and stop treating a real origin as a missing sample.
- Bot.cpp: !build anchors to the live local player position; previously a command issued from idle could use a position from a previous route or the default origin.
- navigation_test.cpp: reproduce bad telemetry during a route, require neutral input, and verify movement resumes after recovery.

## Bedrock structure decoding
- Mcstructure.hpp: validate all indices and referenced names before publishing any cell; preserve the valid empty-cell marker and verify the optional second layer without changing the primary-layer build behavior.
- Bot.cpp: reject empty, oversized and incompletely read structure files before parsing (16 MiB disk-size cap).
- test_nbt.cpp: cover native Bedrock v1 lists and v2 integer arrays, an omitted secondary layer, and invalid palette references without partial emission.

## Shared NBT reader
- Nbt.cpp, Nbt.hpp: apply one decoded-value budget to the entire tree, not just individual arrays; require enough bytes for each list's minimum element width before reserving storage.
- Nbt.cpp: avoid a redundant temporary byte-array copy, reject duplicate compound keys, and clear old output after a failed root read.
- test_nbt.cpp: cover a shared budget across a normal nested fixture, duplicate-key rejection and stale output after a failed read.

## JNI input release
- AttackInput.cpp: keep tracking a held key when its release fails; block a replacement key, mouse-use action, pointer move or hotbar selection when the incompatible prior input is still held.
- input_release_test.cpp: use a fake JNI launcher to verify failed key-up recovery and prevent overlapping input. The host runner builds this test when JDK headers are available.

## Diagnostic files
- Diagnostics.cpp: validate non-ASCII bytes when escaping JSON; replace malformed sequences and avoid splitting a valid code point at the log truncation limit so the file remains readable.
- diagnostics_test.cpp, test_host.py: read the actual JSONL as strict UTF-8 and verify both malformed bytes and a valid supplementary character.

## Optional meals and menu gating
- Bot.cpp, SurvivalTasks.hpp: prefer food already in the hotbar; do not evict tools for optional meals, invalidate the selected-tool cache when switching to food, and retain the active task if the optional transfer fails.
- Bot.cpp: pause movement and direct actions behind menus for every navigation mode, after allowing legitimate crafting/furnace UI handling.
- progression_test.cpp: cover hotbar preference, hunger thresholds and declining a transfer when no free slot is available.

## Blueprint placement
- Bot.cpp, BuildPlacement.hpp: verify the actual held material before placing a blueprint cell or removing a block that would need replacement. Pause on the player's own cell instead of trying to place into the player's body.
- Bot.cpp: stop walking toward the old waypoint as soon as the current build cell comes into reach; the existing goal-completion handler remains in place.
- progression_test.cpp: cover namespace normalization, wrong/unknown selected item, and a player occupying the target cell.

## Eating near interactive blocks
- UseSafety.hpp, Bot.cpp: don't send an automatic food-use press toward a door, trapdoor, gate, button or other known interactable; unknown targets are not admitted.
- Ray18.hpp: distinguish a clean miss from an ambiguous corner or invalid pose so automatic eating doesn't mistake uncertainty for a clear target.
- placement_test.cpp: cover common interactables, unknown targets and the distinction between a clear ray and a corner tie.

## Surface hunt across streams
- FoodSearch.hpp, Bot.cpp: preserve a verified surface route while crossing safe, sky-exposed shallow water even when the middle has no adjacent dry tile. Do not grant surface status on an unverified, covered or deeper crossing.
- placement_test.cpp: cover the middle of a multi-block stream, covered water and a deeper landing.

## Farm replant validation
- Bot.cpp, FarmReplant.hpp: recognize farmland by its actual block name even when pathfinding treats it as passable. Replant basic crops only on their verified soil and only with the matching seed or crop in the player's selected slot.
- placement_test.cpp: cover farmland, soul sand, Bedrock beetroot and skipping unsupported crop placements.

## Mining tool verification
- Bot.cpp, InventoryProbe.hpp: after the tool switch settles, verify the actual selected slot when observed before applying mining input. Retain the previous slot-content check for snapshots that do not expose a selected slot; retry boundedly on mismatch or unavailable inventory.
- Bot.cpp: protect optional food transfers from evicting items if the hotbar fills before it is opened.
- progression_test.cpp: cover an adequate tool in an unselected slot, an empty selected slot, and the compatibility fallback.

## Movement command validation
- Bot.cpp, Bot.hpp: validate arguments and load a requested blueprint into a temporary vector before resetting the live movement/supply state. A typo or failed file load no longer stops the previous task immediately.
- Bot.cpp: match the normalized getToBlock alias and reject extra arguments for commands that cannot use them.

## Structure file selection
- Bot.cpp, StructureFile.hpp: open only regular files resolved within the configured structures directory; preserve in-folder subdirectories and enforce the byte cap before allocating. Determine the format from the actual final extension.
- test_nbt.cpp: cover nested valid files, absolute names, directories, missing files and an over-limit read without retaining bytes from the previous result.

## Progression goal: beat Minecraft
- Added a passive Eye of Ender survey milestone, inspired by AltoClef's stronghold locator. It samples manually thrown eyes in the Overworld and estimates X/Z only when two separated, forward bearings intersect reliably enough.
- Added host tests for observation timeout, good bearings, parallel bearings and backward intersections. Live Bedrock eye visibility and the entire stronghold-to-dragon route are not yet device-verified or autonomous.

## Controlled Eye of Ender launch and approach
- Added a one-shot, opt-in eye throw on clear sky with verified held item and a twelve-eye portal reserve. It does not retry or consume eyes merely because no flight was observed.
- Stronghold estimates are retained in the world session. The bot can walk to the approximate area without digging or building. The goal ignores Y and stops within twelve blocks on both horizontal axes.
- Host checks cover the reserve, the horizontal goal and the retained estimate. On-device input, routing, room discovery, and dragon combat remain unverified.

## Portal room survey
- Added a bounded, read-only `endring` survey below the current area. It checks 128 candidate centers per gameplay tick and saves a room only after observing all twelve frames.
- Existing activation can reuse a nearby saved center, but only after rechecking the live frames. Missing or unloaded blocks are not treated as proof that a stronghold is absent.
- Verify the actual held flint and steel or Eye of Ender immediately before portal use, and refresh the End frame/inventory baseline at that point rather than at the earlier selection.

## End reconnaissance
- Added a read-only `endscout` command for local Ender Dragon and crystal observations. It rejects unusable positions and reports the nearest position instead of declaring victory from an empty actor query.
- Host checks cover range limits, missing and unusable actors, and nearest-distance selection. Native End actor visibility and combat still need in-game work.

## Stronghold travel and throw bounds
- Expire queued eye input after 20 seconds and refuse a second launch when another eye is already nearby. This avoids spending an eye long after the original command or confusing two flights.
- Allow the dry-land walking route to cross verified shallow water without enabling digging, bridging, or deep-water swimming.

## End crystal aim assist
- Added opt-in camera aim for a nearby unobstructed End crystal while the player stays near the starting spot. Rechecks the target each tick, stops when blocked or lost, and never fires.
- Host fixtures cover clear targets, a crystal too close, and a crystal behind iron bars. Arrow arc and a complete dragon fight are not implemented or claimed.

## Crystal bow aim model
- Added `endaim bow` as a non-firing full-draw camera aid. It estimates a low arc from the vanilla Bedrock player-arrow data and rejects blocked candidate arcs. Drag, spread and live impact still need device validation.
- Host tests distinguish a clear direct line from a blocked arc and ensure vertical/invalid setups do not produce a solution.
- Reference: https://github.com/Mojang/bedrock-samples/blob/main/behavior_pack/entities/arrow.json

## End exit evidence
- Added `endexit` to detect a locally observed active exit portal signature in the End, without treating an End gateway or an absent dragon as a win. A pre-existing portal does not prove a kill in this run.
- Added fixtures for the gateway, unsupported portal blocks, and observed adjacent portal/bedrock geometry. Real fountain geometry and the credits transition remain device checks.

## Second survey waypoint
- Added `strongeye next` to walk roughly 64 blocks sideways from the most recent bearing, using the non-destructive approach policy. Repeated requests alternate sides; candidates beyond world bounds are rejected.
- Host tests cover perpendicular offsets, alternate sides and invalid/border bearings. The second throw remains a separate explicit action.

## Eye launch camera alignment
- A queued automatic eye launch first searches for a clear upward camera direction and aligns with bounded input. It cancels if the player moves, no safe orientation is available, or the request expires; it still verifies held eye and inventory reserve immediately before the one press.
- This removes manual camera alignment on the supported path. The in-game throw and observed eye actor remain device tests.

## Optional verified return step
- `endexit enter` opts into one adjacent step into an already observed active exit. It rechecks the adjacent route live, allows the player to handle any credits, and reports success only after a requested entry is followed by an observed Overworld transition.
- Host fixtures cover a verified adjacent step, a distant portal, and a blocked entry. Device readiness of the fountain/credits interaction still needs validation.

## End preparation planner
- End preparation now separates Nether prerequisites from the final End kit. It counts crafted eyes, blaze powder and rods before requiring a trip, hunts remaining pearls in the Overworld when appropriate, and prioritizes return once Nether ingredients are covered.
- The final kit reuses iron-or-better gear, includes a 16-meal reserve, and totals usable building stocks instead of asking for 128 cobblestone regardless of items already owned.
- Added regression cases for a complete lean inventory, partially completed eyes, mixed powder/rods, pearls-only needs and return with a depleted kit.
- Added `endprep status` for inventory progress and the current/next step without interrupting the active task.

## End preparation portal recovery
- After arriving in the Nether for End prep, wait for a live, active return portal before hunting. Find an active frame in preference to an earlier unlit ring, and do not use a stale destination bookmark as proof of a new arrival.
- If no Nether return portal is known, retain the End goal and ask for a nearby portal instead of starting an indefinite search for replacement obsidian.
- Do not block a supply step by attempting to recover a portable furnace without any suitable owned tool. Keep the station tracked until compatible recovery is possible.
- Starting or resuming an End-prep hunt inside the Nether also requires a verified return bookmark. Prefer that bookmark during the return instead of switching to an unrelated nearby portal.

## End-prep pearl search fallback
- When a bounded Nether pearl search runs out and blaze supplies are covered, continue the same End-prep goal through the recorded return portal rather than pausing permanently. Other hunts and missing rods keep the original behavior.
- Retain the pearl route preference across `resume`; display paused crafting/smelting in `endprep status`, and pause unsupported steps instead of retrying them repeatedly.

## End-prep equipment polish
- Select the best available armor per slot directly. Gold boots are preferred when heading to, or already in, the Nether, but stop overriding stronger boots in the final Overworld End kit.
- End prep only promotes an owned tool when the current mining/hunting step can use it, and skips armor upgrades while returning from the Nether.
- Covered gold boots during the trip, iron boots afterward, and avoiding irrelevant tool transfers in the regression suite.

## Food before the iron grind
- Nether prep now addresses a low food reserve after gathering initial wood, before the full pickaxe/iron sequence. Basic passive hunting can use a wooden sword; hostile hunts still require at least iron.
- Arrow feather collection uses the same passive-hunt weapon rule. Added progression tests for food on a fresh kit, feather gathering, and rejection of a wooden sword for hostile pearl hunts.
- Verify the actual held sword after the slot switch and periodically while hunting. If the required sword is lost during End prep, keep the original goal and replan gear rather than assuming the old selection still works.

## Reusing a portal and mixed Nether blocks
- End prep can skip making a diamond pickaxe when a nearby Overworld Nether frame is verified. If no frame is available, the obsidian route still requires the proper pickaxe.
- Nether travel counts mixed building stacks. The construction stage still checks its specific scaffold materials before building.
- Host tests compare the same inventory with and without a verified frame.
- Documented a segmented S20 FE smoke test and added a checkpoint replay from 14 to 20 eyes using owned rods and pearls.

## Progression round after 8bfc994
- `Bot.cpp` previously planned supply commands from the panel before refreshing nearby station and portal terrain. Queue the goal and plan only in gameplay with fresh inventory and terrain; reject overlapping starts. Expose queued/equipping/gathering/waiting states in `endprep status`.
- `Bot.cpp` treated any opened crafting table or furnace as bot-owned. Only register a station after the bot actually requests placement and observes the expected block, and attempt recovery only if nearby, safe and idle. A missed optional station pickup does not wait for an inventory gain before proceeding.
- `Progress21.hpp` could hunt hostile mobs on the Overworld-only path while out of meals, or ask for unattainable coal/furnace inputs in the Nether. Refill the immediate meal reserve before hostile End-prep hunts and bound Nether smelting to observed fuel and station availability.
- `Bot.cpp` and `NetherPortal.hpp` could treat a transient unavailable dimension or a different pointer as a completed transition and execute an old path in the destination. Compare dimension IDs, retain the last known ID while loading, release old inputs, and verify destination before continuing the original plan. Manual portal use does not auto-resume an unrelated paused goal.
- `Bot.cpp` used a synthetic Nether portal jump aimed at a fixed opening from up to two blocks away. Generate adjacent entries on both sides of both openings, distinguishing ground-level walking from a short step up. Only use a bounded walking-only approach if no entry is currently adjacent.
- `Bot.cpp` assumed an existing furnace was empty, transferred before checking, then tried to drain arbitrary items. Verify all three slots before a batch; pause before transfers if occupied, and drain only expected batch items. Promote an owned furnace to the hotbar before placement, and register it for recovery only after completion.

## Full-bag collection
- Mining and hunts previously continued without usable inventory capacity. Check for empty slots or a compatible unfilled stack before gathering; retain the task while waiting.
- On inventory pressure, select only an eligible plain stone stack in the hotbar, preserving the planned building reserve. Tick the default drop binding only after a fresh selected-slot verification. Confirm the exact item decrease and usable space; pause safely if no move is confirmed. Avoid steering pickup toward the discarded rocks.

## Consolidated inventory and End progression
- Combined the End-prep and inventory-pressure branch with the mining fixes. A single discard state machine owns the drop key; it revalidates inventory and the selected stack and respects `discardstone off`.
- Both mining and hunting can use a verified stack merge before disposal. The bot retains at least 128 building blocks across stacks, protects the current target and restricts disposal to three stone types. Manual slot clearing remains recoverable.
- Combined tool validation uses the actual mined block and retains the bounded held-slot verification before the first mining input.
