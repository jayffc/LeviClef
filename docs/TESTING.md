# Validation and diagnostics

This document describes the experimental development branch through **1.6.50-dev**.
Host tests and an Android build do not prove that an interaction worked inside
Minecraft. Keep the following evidence levels separate.

| Level | What runs | What it does not establish |
| --- | --- | --- |
| Host tests | Production C++ modules with ASan/UBSan and external boundary adapters | Real-game hooks or runtime ABI correctness |
| Simulated game | The complete bot, tick by tick, in a small model of the world, body, inventory and screens | Anything the model gets wrong about Minecraft, and hooks |
| Local binary inspection | Unique signatures, RTTI and recorded furnace virtual entry | The current state of a live game screen |
| Android build | NDK r28c, real dependency headers, arm64 linking and package validation | Installation or behavior on a phone |
| Minecraft runtime | Actual inventory, crafting, furnace, equipment and terrain interaction | Untested game versions, architectures or scenarios |

## Host tests

On the development branch:

```bash
python3 scripts/test_host.py
```

Requires Python 3, a C++20 compiler and zlib development headers. The runner builds
production modules; it does not extract functions into a separate copied
implementation. Adapters replace external engine/preloader/block-source/clock
boundaries. Native mutations are not executed from visual/stack getters.

AddressSanitizer and UndefinedBehaviorSanitizer are enabled. LeakSanitizer is
**disabled by default** because some hosted executors use ptrace. This is not a
leak-test result. A compatible host can set `ASAN_OPTIONS=detect_leaks=1`.

Coverage includes missing callbacks, request deadlines, cancellation across
screen changes/closure, empty recipe-book readiness retries, changed slot data,
reentrancy, hook installation failure, passive getter behavior, furnace updates
without selected-slot callbacks, armor-slot queries, delayed placement,
workstation supports, inventory conservation, progression, return breadcrumbs,
constructed steps, low headroom, hazards, NBT/Litematic and JSONL/packaging checks.

Reports are written under `build/host-tests/`, including `results.json` and native
bridge/diagnostic traces. Unchanged sources are not compiled again.

### Simulated game

`tests/sim` models enough of Minecraft to run the unmodified bot: collisions,
falling, swimming, mining times, drops, crafting, furnaces, hunger and a zombie.
It is not Minecraft. It finds plans that get stuck, not wrong hooks.

```bash
build/host-tests/scenarios                      # small situations, one per behavior
build/host-tests/scenarios farm_wheat           # one of them, with the bot's messages
build/host-tests/natural_worlds                 # survival tasks in two generated worlds
build/host-tests/natural_worlds iron 24         # one task in 24 worlds, as a table
build/host-tests/natural_worlds iron 13 watch   # one run, with messages and the terrain
```

Measure a change to movement, mining or planning in at least 24 worlds before
and after it. Times are game time and do not depend on the computer.

## Android build without compiling on the phone

```bash
python3 scripts/build_android.py --ndk /path/to/android-ndk-r28c --fetch-deps
```

Requires Git and NDK r28c. The script pins preloader, fmt and EnTT revisions. It
builds all production translation units and validates the arm64 shared library
and package. The generated `libpreloader.so` is a **link-time import stub only**;
it is not packaged. The launcher provides the actual runtime. Undefined symbols
owned by the mod still fail the link.

Output directory:

```text
build/android/arm64-v8a/release/
  LeviBatone.levipack
  liblevibatone.so
  build-info.json
```

`build-info.json` records the compiler, dependency revisions, source commit,
working-tree state and library hash. The package includes the mod library and
inherited package resources, not Minecraft's APK or proprietary library.

The development Actions workflow `Validate and build` runs host tests before
cross-compiling. Download its `LeviClef-dev-<sha>` artifact only from a successful
run for the intended branch/commit. The default branch may still have the older
`Build` workflow; check the branch and workflow before comparing artifacts.

## Optional inspection of an owned local game binary

On the development branch:

```bash
python3 verify/native_ui.py /local/path/libminecraftpe.so
```

The binary must match the SHA-256 in `docs/abi/furnace-arm64.json`. The verifier
uses Python's standard library. It does not distribute the game and must not
silently accept another version. New patterns need fresh ABI/signature evidence
and runtime tests. Do not commit or upload the proprietary game binary.

## Persistent diagnostics

Development events are written under the mod's own directory:

```text
data/diagnostics/events.jsonl
```

The launcher installation determines that directory's actual root; do not assume
it is in Downloads. Events also use the Android logcat tag `LeviClef`. Logs rotate
at 1 MiB and retain a previous file. A one-frame HUD screenshot is not the only
way to capture a failure.

Native events record request IDs, screen generations, queueing, reads,
crafts/transfers, cancellation and timeouts. Expired requests must not be
reused on a later screen. Bot events include station placement and route
failures. `!uistatus;` exposes current native/UI status and the latest failure.

## Runtime evidence and remaining checks

Earlier V40 feedback confirmed crafting, menus and hotbar handling without the
previous crash on the maintainer's S20 FE. That feedback also reported station
placement problems and missing safe furnace context. Later development feedback
confirmed iron insertion, output collection and iron-pickaxe crafting, followed
by reports of intermittent context failures and supply goals returning to idle.
These reports apply to their tested builds/scenarios, not every subsequent change.

Versions 1.6.2-dev through 1.6.5-dev include host regression checks and Android
cross-builds. The following complete flows still require device confirmation:

- Craft/smelt/collect a drop, then continue the same parent preparation goal.
- Equip a main-inventory replacement after tool breakage, or craft a replacement.
- Equip acquired armor, conserve the previous piece and avoid repeated swaps.
- Move torches to the hotbar and verify an actual placed torch.
- Reuse, drain, mine and collect a furnace without losing contents.
- Leave a cave to find food using breadcrumbs, safe digging and adjacent steps.
- Defend against a nearby hostile and resume the interrupted task.

## Survival transition review

| Routine | Boundary / recovery | Evidence |
| --- | --- | --- |
| Parent supply goals | Separate session, verified checkpoints, bounded retries, visible pause | Host progression tests; runtime pending |
| Inventory/tools | Owned snapshots, native transfer, conservation checks, tool-presence checks | Host/native tests and Android build |
| Crafting/smelting | Safe callback dispatch, observed outputs, actual inventory gain | Host/native tests; partial earlier device feedback |
| Food route | Shared terrain-aware executor; retain hunt checkpoint across travel | Android build; runtime pending |
| Cave return | 512 observed breadcrumbs, dimension isolation, monotonic reverse cursor | Production return-route tests |
| Step construction | Adjacent supports, one verified placement then replan | Actual World/Pathfinder tests |
| Hazards/headroom | Reject liquids, unknown supports, occupied placements and low ceiling | Actual World/Pathfinder tests |
| Unreachable targets | Rejected-target list, bounded alternatives, waypoint deadline | Android build; runtime pending |
| Stop/world changes | Cancel retained goals; reset dimension/world breadcrumbs | Host tests and Android build |

Open-sky detection requires a known clear Overworld column up to height 320;
leaf canopies are tolerated. Unknown columns are not verified surface locations.
Escape still needs loaded terrain, suitable tools/blocks and reachable support
faces. The worn-equipment cache is not a complete continuous armor-durability
monitor. Supported food collection/cooking is not complete automatic eating or
health management. Green CI is not evidence that the bot can beat the game.

## 1.6.5-dev workstation relocation regression

Walking-only support searches could pause preparation even when a suitable
station site was reachable by safe excavation or placed steps. Recovery now
tries walking first, then a wider bounded terrain-aware search using the shared
verified-action executor. A complete candidate path is required before starting
relocation; the live route is still revalidated one action at a time. Station
checkpoints survive travel and resume after arrival. Eight failed placement
sites trigger relocation before a final pause. Six relocation starts, small
per-tick search budgets and a terrain-approach timeout bound recovery.

Production World/Pathfinder tests cover a standable workstation site behind a
wall: walking and tool-free traversal reject it, suitable excavation finds a
complete route, and a lava destination is rejected. Support checks also cover
bedrock and ore floors. Real-device placement and relocation remain unconfirmed.

## 1.6.6-dev surface-first food search

Animal pursuit cannot begin until an open-sky surface column is observed. Cave
exit uses return breadcrumbs or bounded ascending waypoints independently of
nearby actor positions. After reaching the surface, food routes disable digging
and validate open-sky clearance before every committed movement edge. Empty
regions select unattempted chunk centers with X/Z goals, allowing natural terrain
height changes instead of repeating a four-direction loop at one fixed height.

Surface food travel and the stronghold approach can opt into shallow-water wading: a water cell needs solid floor
immediately below, breathable space above and no adjacent unknown/lava hazard.
Deep water, bubble columns, flowing-water identifiers and drops exceeding one
block into water remain rejected. This is not deep-water swimming support.
World/Pathfinder tests cover opt-in shallow crossings and unsafe water rejection;
region tests cover unique destinations and negative chunk coordinates. Device
verification remains necessary for actual water movement and hunting behavior.


## 1.6.7-dev progression and portal expansion

Local regression coverage includes dimension-dependent next steps, existing
higher-tier equipment, hunting drop profiles, ten-obsidian frame geometry,
construction materials, protected portal cells in pathfinding, End ring geometry,
workstation-use avoidance and eye insertion verification rules, actor-result buffer release and
packaged third-party license notices. Seven production C++ test programs run
under ASan/UBSan, followed by Python packaging tests.

The read-only dimension getter evidence is recorded in
[dimension-arm64.json](abi/dimension-arm64.json). The actor-query ownership adapter
uses the game library's allocator pair, following the credited BedrockTools
reference; actor queries are disabled if its deallocator is unavailable.

Device validation is still required: frame construction on ordinary flat ground,
portal ignition and return travel, recipe/furnace regression, mob type filtering,
food consumption, full inventory recovery and End frame insertion. These tests
and the Android build do not prove a complete successful Minecraft playthrough.
This historical progression baseline did not include stronghold location or dragon combat. See the current stronghold/End checks below.


## 1.6.8-dev workstation and manual recovery

Added production-helper cases for clearing grass/snow only above supported safe
floors, rejected target exclusion, and blocked placement rays. Existing terrain,
path, native UI, inventory and packaging regressions remain in the suite.
Android cross-compilation additionally checks the Bot integration. Manual
checkpoint reconciliation and item-entity type filtering require device tests;
host coverage does not simulate a complete player inventory/controller instance.

Device regression sequence: place a bench on grass/snow-covered ground; interrupt
a failed table task by manually obtaining its requested pickaxe; verify that the
root preparation advances and collects its recorded station; mine an item near
a shallow drop and confirm the owned-item count increases. A sent craft action
without an inventory increase must remain a failure, not a completed checkpoint.


## 1.6.9-dev wrong-species recipe regression

A device report from 1.6.7 showed `wood_planks` dispatched as
`recipe_search[0] item=oak_planks result=0`, with birch logs in the hotbar. The
previous generic result matcher accepted the first plank preview regardless of
owned input species. The fix resolves the result identity from the live stock
before dispatch, and keeps generic inventory verification afterward.

The regression test runs the production resolver and production native bridge
with oak first and birch later in the book: three oak planks plus thirteen birch
logs must dispatch the birch mapped slot exactly once. Additional cases cover
stripped wood, hyphae, zero-count stacks and ambiguous legacy identifiers.
This reproduces the selection failure locally; successful device crafting still
needs confirmation. The native return value alone is not used as proof of gain.


## 1.6.12-dev consistency review

| Issue | Correction and evidence |
| --- | --- |
| Generic obsidian matched crying obsidian | Production World matching tests require exact portal material identity |
| Furnace matched blast furnace | Only furnace/lit_furnace are accepted for this station goal |
| Wood identifiers differed between inventory and mining | Named wood/hyphae and stripped forms match across the two paths |
| Missing dependency consumed task retries | Polling and execution attempts are separate; a 1,000-tick wait preserves its retry budget |
| Moving drops reset excavation/attempt limits | PickupBudget survives re-anchoring, bounded by the original pickup position |
| Portable station forgotten before mining succeeded | Record remains until the observed block disappears |
| Stop skipped cleanup when idle | Goal, pending work and break anchors are cleared unconditionally; native cancellation stays on the recorded game-tick thread |
| Equip checkpoint checked pickaxes for every item | Requested tool kind and tier are now checked |
| Redundant sky-column scans per animal | Player clearance is observed once per scan; fixture counts verify at least 300 fewer BlockSource calls for two candidates |
| Automatic torch resource use | Removed torch reserve from progression and disabled automatic placement regardless of old settings |

The production host suite runs ASan/UBSan and packaging tests. Android compilation
checks Bot integration. This review does not simulate a complete Minecraft
playthrough or establish device stability. Native UI behavior still needs device
confirmation; no unverified game ABI or new hook was introduced.


## 1.6.13-dev navigation checks

`python3 scripts/test_host.py` runs the production planner and movement executor
against a block map and controlled player positions. Tests inspect movement and
jump inputs on each tick. The phone supplies the actual movement physics.

| World change or route | Expected behavior |
| --- | --- |
| Shallow stream between two banks | Walk across during a surface hunt. Cancel the step if the water deepens, changes to flowing water or becomes lava. |
| Missing floor halfway through a four-step route | Release movement and report the exact failing pair of adjacent cells. A new route can use the other three steps. |
| Low side overhang at takeoff | Recenter before jumping if the middle is clear. Reject a blocked takeoff and wait for landing before finishing the step. |
| A pane appears at a diagonal corner | Reject the diagonal. Fences and walls also cannot serve as full-block landing surfaces. |
| One-node search budget | Return the verified first step toward the goal and mark the route complete only if its endpoint meets the goal. |
| Opt-in gap jump, ladder and portal entry | Check jump input and the live route. Portal steps check the active portal material. |
| An edge requires clearing and placing | Wait for the obstacle to disappear and then for the support to appear before moving. |

Two repeatable searches go from `(0, 0, 0)` to `(12, 0, 0)` with a 1,024-node
budget. The second fixture adds a three-block-high leaf barrier at x = 4.
Both versions reached the same endpoint in 12 moves.

| Native block-source calls | 1.6.12-dev | 1.6.13-dev |
| --- | ---: | ---: |
| Flat ground | 4,376 | 293 |
| Leaf barrier with leaf clearing enabled | 13,810 | 590 |

Each search discards its terrain cache before execution. These counts measure
world queries in the host fixture. Frame rate and battery use require device measurements.

## 1.6.14-dev regression checks

The host suite checks skipping a blocked breadcrumb, retaining earlier waypoints,
the close-range hunt goal and the 64-chunk exploration limit. A wall one cell
from the hunter rejects an animal after two terrain reads in the fixed fixture.
The structure tests cover a missing palette, oversized dimensions and the cell order of standard and legacy index arrays. The Android build checks integration of the farm and builder dispatch changes.
Harvesting and blueprint construction still require validation in a game world.

## Stronghold and End smoke test (Android)

Use a copied single-player world in the supported Bedrock/LeviLauncher version.
Import only one LeviClef build at a time. Record the package commit; the HUD
version may be shared by several builds. The test is segmented so a failure in
the Nether does not prevent checking a later feature in a separate world copy.

| Stage | Setup and command | Evidence to look for |
| --- | --- | --- |
| Eye reserve and launch | Hold an Eye of Ender outside. First try with exactly 12 eyes, then with 13 or more. Use `!strongeye auto;` and close the panel. | First run does not consume an eye; second attempts at most one throw after finding clear sky. Flight and inventory are observed separately. |
| Two bearings | After the first usable reading, use `!strongeye next;`, then launch again at the second spot. | The route stops in a lateral area. The two measured flights can yield approximate X/Z. A poor intersection should not be reported as a confirmed room. |
| Approach and room | Use `!strongeye go;`, then `!endring;` near the estimated room. | The bot does not excavate or bridge on the approach. The ring report requires all 12 loaded portal frames. Empty/unloaded results are not proof of absence. |
| Entry | Near a complete ring, run `!enterend;` with eyes available. | Observe a transition to the End. An input press or changed item count alone does not prove entry. |
| Arena | In the End, run `!endscout;`, then `!endaim bow;` near an unobstructed crystal. | The first reads local positions; the second only turns the camera. The arrow count is unchanged and no shot is sent. Zero loaded dragons is not a win. |
| Return | After defeating the dragon manually, use `!endexit;` near the active fountain. From an adjacent supported square, use `!endexit enter;`. | It takes at most one verified entry step. Handle the credits manually if shown; only an observed Overworld transition counts as success. |

If a step fails, save the final HUD caption and the matching timestamp from
`data/diagnostics/events.jsonl`. These checks do not certify an unattended
new-world run. Fortress navigation, the dragon fight on a device, and end-to-end
device validation remain open.

## End-prep progression smoke test (Android)

Run these on copied single-player worlds and read `!endprep status;` between
steps. That command is read-only: it should neither replace nor restart a goal.

| Starting state | Expected next evidence |
| --- | --- |
| Full final kit with iron gear and mixed suitable blocks, no bucket, gold boots or diamond pickaxe | Reports ready from the Overworld without requesting a Nether trip. |
| 14 eyes, six pearls and three blaze rods; other kit items already owned | Crafts powder then only the six missing eyes and finishes. |
| Missing rods, an existing nearby Nether frame and an iron pickaxe | Can reuse the frame instead of gathering diamonds for portal construction; if there is no frame, the obsidian dependency remains. |
| Arrive in the Nether before the destination chunks load | Does not start hunting before finding an active return portal. A missing bookmark pauses with a clear resume instruction. |
| Rods covered, no suitable Nether pearl target found within the bounded search | Attempts to return by the recorded portal and continue the pearl hunt in the Overworld. |
| Early Overworld with a wooden sword and little food | Can hunt passive animals before upgrading to iron. A hostile hunt does not accept the wooden sword. |
| Hunting sword breaks mid-step | Retains End prep and replans gear before trying combat again. |
| Start `!endprep` from the panel, then close it near a working station or portal | Queues without selecting a recipe or mining until gameplay is active. |
| Use a crafting table or furnace you placed manually | The bot reuses the station, but leaves it in place after the checkpoint. |
| Approach one blocked side of an active Nether portal | Uses another reachable adjacent opening without digging or bridging; pauses when no checked route remains. |
| Step manually through a portal with the goal paused | Releases the previous route and leaves the goal paused until `!resume;`. |

Record the before/after owned counts and the last HUD line if a step stalls.
Local fixture tests and the ARM64 build do not establish that a full End
preparation run succeeds on the device.

For furnace regressions, try one with existing fuel or output; the bot must
leave those slots unchanged and pause. Then repeat from an empty furnace,
including an owned furnace stored outside the hotbar.

## Full inventory smoke test (Android)

Use a copied survival world and the default **Q** drop binding. `!discardstone off;` disables automatic disposal.

1. Fill all 36 slots, including all stacks of the target ore, with one small hotbar stack of plain stone. Start `!mine iron_ore 1;`. The bot should verify that stack, free space, and collect the ore without dropping a tool.
2. Repeat with a non-full raw iron stack. It should not throw anything before collecting into that stack.
3. Repeat with only protected items or without expendable stone in the hotbar. It should pause, then continue when you free a slot. Moving available surplus stone to the hotbar also lets it retry.
4. Repeat during `!endprep;` near the 128-block stock threshold. Do not discard a stack that would consume the reserve; retain 24 cobblestone if available for scaffolding.
5. Remap Q or interrupt selection by opening the inventory. The bot must not repeat a failed drop indefinitely. Restore your binding and free space, or disable disposal.

## 1.6.20-dev route planning

| Problem | Change | Host evidence |
| --- | --- | --- |
| Searches stopped at 512 nodes regardless of `maxNodes`, so a wide wall was a dead end | The search continues over later ticks, up to `maxNodes` (15000 by default; 5000 for modes with other targets, 2048 for follow) | A pocket that defeats a 512-node search is left and the goal is reached |
| Routes were recalculated every few steps and a detour could be forgotten | The route is kept until its goal, limits or terrain change | Reuse, changed-block and already-dug-block tests |
| Feet on slabs or soul sand never matched the planned cell | Partial blocks count as standing in the cell above | Soul sand and slab walks finish |
| Block scans read 128 cells per tick | Up to 4096 cells within 3 ms per tick | Compiled only |
| Newer plants counted as walls; sand and gravel were not footing | Updated block lists; loose ground counts only while supported | Classification tests |
| Shallow water stopped every task except food search | All ordinary routes may wade through still, one-block-deep water | Existing water tests |
| One ore beside water stopped mining; follow, getto, farm and explore repeated a blocked step | Skip the ore; remember the blocked step and try another target or direction | Compiled only |

Device checks: use `goto` with a long wall in between; walk over slabs and soul
sand; cross a shallow pond; mine near water; run `follow` and `explore` past
obstacles. Watch the frame rate while the HUD says "Looking for a longer way
around", because the search uses up to 12 ms of each tick.

## 1.6.21-dev whole-code review

| Problem found | Change | Host evidence |
| --- | --- | --- |
| `build` and farm replanting waited for a build hook that is deliberately not installed, so nothing was ever placed | Both use the observed right-click placement already used for workstations and bridges | Compiled only |
| `build` broke blocks with a single native start, which does not finish a block in survival | Uses the same held input and tool choice as mining | Compiled only |
| Real `.litematic` files store regions in a named compound, which was rejected; negative sizes were misplaced | Both layouts are read; overlapping regions keep the real block | Litematic test |
| One unreachable cell ended a whole build | The cell is skipped; eight in a row stop the build | Compiled only |
| Portals counted as solid ground, so a route could step into the End | Portals are neither footing nor open space | Navigation test |
| Redstone ore was lost once it glowed; sandstone, terracotta, soul sand and others were dug by hand | Matching and tool rules extended | Placement test |
| Harvest used the opposite block face and cut fresh replants again | Correct face; each cell is harvested once per run | Compiled only |
| A command given during a hunt, meal or transfer inherited that task's state | Movement commands clear it | Compiled only |

Device checks: hold seeds on the hotbar and run `farm`; build a small one- or
two-layer file while standing beside its area. Upper cells whose supporting face
cannot be seen from the ground are skipped: the builder does not raise scaffolds.

## 1.6.22-dev builder passes

| Before | Change | Host evidence |
| --- | --- | --- |
| The bot stopped when it stood inside the cell to fill | It walks to a nearby cell from which a supporting face is visible | Standing-place tests |
| A cell without a visible face was skipped for good | It is retried after other blocks were placed; a pass without progress ends the build | Pass tests |
| A missing material paused the whole build | Other materials are built first, then the bot waits and lists what is missing | Pass tests |
| Finished cells were walked to and took a tick each | Up to 512 finished cells are checked per tick, without walking | Compiled only |
| A 12-second fight or a failed aim cancelled the task | The task resumes, and defence is off for a few seconds | Compiled only |

Device checks: start a build while standing on its area; build a wall three or
more blocks high; run out of one material and add it later. The builder still
raises no scaffolds.

## 1.6.23-dev faster start of mining

Reported from a device: the bot plays, but takes very long to start mining.

| Cause | Change | Host evidence |
| --- | --- | --- |
| Since 1.6.20 a buried ore could use 5000 search nodes over many ticks, for each target | Mining routes head for the ore directly, with a 2048-node limit | At most 512 nodes in the navigation test |
| The block scan was limited to 4096 cells per tick, 67 ticks for radius 32 | Each distinct block is judged once per tick; up to 32768 cells within 4 ms | Scan tests |
| The nearest ore was chosen even when enclosed in rock | Enclosed ore counts as three times as far | Scan tests |
| Every block waited for a tool change, even with the tool in hand | The wait is skipped | Compiled only |
| After mining, the bot waited 25 ticks per cell for items already collected | It leaves once no item is visible | Compiled only |

The log line `V10 block gone; mined=N after Ns` gives the time per block.

## 1.6.24-dev longer stretches, sprint, veins and swimming

| Before | Change | Host evidence |
| --- | --- | --- |
| Always walked | Sprints on straight, level, dry stretches of three moves or more | Navigation test |
| A route paused every 1-4 cells | Unobstructed stretches of up to 16 moves run without a pause | Compiled only |
| Deep water or lava ended the task | Swims to the nearest visible shore and resumes; stops after 30 s or 8 falls | Shore search tests |
| Walked to each drop after every block | Up to 7 connected blocks are mined before collecting | Compiled only |
| Exploring rescanned mostly the same cells | Moves up to 24 blocks and digs towards the ore's usual height | Compiled only |
| A target in an unloaded chunk ended the task | The target is skipped | Compiled only |

Device checks: watch whether the bot sprints on open ground and slows down
before a turn; let it mine a coal vein and check that the drops are collected
at the end; walk it into a deep pond.

## 1.6.25-dev pickups, digging costs and farming

Times come from the simulated game, 24 natural worlds unless stated.

| Before | Change | Evidence |
| --- | --- | --- |
| A missed drop was looked for in up to 12 cells, over a second in each | Goes to where the item lies, waits once, gives up after about 20 s | Mining 6 iron: 13 of 16 worlds before, 24 of 24 now |
| Lost drops still counted as mined | Mines as many again, unless three pickups in a row bring nothing | Same runs |
| Digging had one fixed price in route planning | Priced by hardness and the tools owned | 3 diamonds: 295 s before (16 worlds), 221 s now |
| Unfinished routes ended at the cell nearest to the goal, often a wall | Weighs the distance left against the time spent | Stair scenario |
| Without the right tool, a blocked route ended the task | Dirt, stone and similar are cleared by hand when the drop is not needed | Walking without tools: 11 of 16 before, 23 of 24 now |
| `farm` needed one block broken by hand first, and seeds on the hotbar | Holds the normal attack input, stands in the crop, moves seeds to the hotbar | Farm scenarios |
| Farmland and village paths counted as holes one block deep | They are ground | Village path scenario |
| An unreachable place was searched for eight times | Twice, then the task ends with a message | Scenarios |
| `farm`, `follow`, `explore`, `getto` and `build` only read the inventory after another task had | They read it when they start | Farm scenarios |

Device checks: run `!farm;` on a ripe field straight after joining a world; mine a
few ores above a cave and compare the items with the number asked for; walk along
a village path.

## 1.6.26-dev combat

Evidence is the simulated game: ores to mine with monsters about nine blocks away.

| Before | Change | Evidence |
| --- | --- | --- |
| Reacted only once a monster was within reach, so it was hit first | Turns towards monsters about 6 blocks away, skeletons 14 | One zombie: 14 of 20 health lost before, none now |
| Each knockback ended the fight | Stays on guard for a second after the last monster is gone | Two zombies: no health lost |
| Stood still next to the monster | Keeps just outside its reach; walks up to skeletons | Creeper: 5 health lost; skeleton: 5 or 6 |
| Swung at whatever the game listed first | The nearest one in sight; never endermen, zombified piglins, or piglins while wearing gold | Neutral mobs scenario |
| Would have stopped for every monster on a journey | Only for those in the way | 100 blocks past six zombies in 20 s |

Device checks: mine at night with a sword on the hotbar and watch the health bar;
walk past an enderman; check that the bot returns to the ore after a fight.

## 1.6.27-dev swimming

| Before | Change | Evidence |
| --- | --- | --- |
| Deep water was an obstacle, so an island or a long river ended the task | Routes cross it at the surface when walking round takes clearly longer | River, low bank, island and mining scenarios |
| A `goto` target in a lake was unreachable | Swims there, then to the nearest shore | Walking tasks: 23 of 24 natural worlds before, 24 of 24 now |
| A task that ended in deep water let the player sink | Stays at the surface and swims ashore | Lake and open sea scenarios |
| The escape only looked for a shore a few blocks away | Follows the shortest way out along the surface | Lake scenario, unit test |
| Every step beside water cost as much as beside lava | Only slightly more than elsewhere | Compiled only |

Simulated water follows Java Edition physics. Device checks, on a copy of a world:
`!goto` across a river at least three blocks deep; `!goto` into the middle of a
lake, and wait until the bot is ashore; watch the air bubbles.

## 1.6.28-dev building and defence

`build` had never run in the simulated game before. Times are simulated seconds.

| Before | Change | Evidence |
| --- | --- | --- |
| The third row of a wall was never placed | Climbs on blocks of its own, up to ten, and digs them up again | Wall 5x3: 10 of 15 blocks before, all in 11 s now; wall 6x8 in 80 s |
| Crossed the site for the next cell of the list | Everything in reach first, then the closest cell | House 9x8x7 with two floors: all 292 blocks in 326 s; the first version with scaffolds had not finished it after 900 s |
| Searched up to four separate routes for one cell | One search for all places at once; a dead end is recognized | Building scenarios |
| Waited 0.25 s before every block | Only after changing the item | Solid block of 125: 87 s before, 57 to 65 s now |
| Placing came before defending, and a fight ended after nine seconds with the camera "lost" | Defends first; keeps aiming; one second instead of three without defence | Wall attacked by pairs of zombies: died before, unhurt now |

Device checks, on a flat test world with a small plan: a wall four blocks high with
ten dirt on the hotbar. Watch whether each jump puts exactly one block under the
player and whether all of them are gone at the end.

## 1.6.29-dev building on natural ground

A hut of 71 blocks, built where the player stands in generated worlds with hills,
trees and flowers. Complete without a wrong block: 4 of 24 worlds with 1.6.28,
48 of 48 now, in 109 s on average.

| Before | Change | Evidence |
| --- | --- | --- |
| A break aimed at the cell of a flower could hit the block behind it, for all tasks | Aims at the plant itself | Flower scenario, unit test |
| Leaves in front of the door shut the bot in | Routes of `build` may dig, but never finished blocks | Tree scenario, unit test |
| Earth in a corner was hidden by the new walls | Digs out the site first, from the top | Hillside scenario |
| A cell hidden by leaves, flowers or earth above it was given up | Clears them once, the closest first | Tree, flower and hillside scenarios |
| A block lost after its layer was finished stayed missing | Compares the building with the plan at the end | Natural worlds |
| `.litematic` files with several regions were not built layer by layer | Sorted like `.mcstructure` files | Compiled only |

Device check: a small hut on uneven ground with flowers and a tree next to it.

## 1.6.30-dev late buttons and chests

On a device a button may reach the game some ticks after the bot pressed it. The
simulated game can delay them: `SIM_LAG=3 build/host-tests/scenarios`.

| Before | Change | Evidence |
| --- | --- | --- |
| With a branch overhead and buttons 0.2 s late no jump placed its block | Presses sooner after two failed jumps | Unit test with a delay of 0 to 4 ticks |
| `build` dug up a chest that stood in the space of the plan | Leaves chests, furnaces and similar blocks alone and says where | Chest scenario |
| Three failed jumps at one place ended all climbing for the rest of a building | Tries another place; only three different ones in a row end it | Hut in natural worlds, 0.2 s late: 38 of 40 before, 40 of 40 now |

With buttons up to 3 ticks (0.15 s) late all 59 scenarios pass. The survival tasks
in natural worlds pass with 4 ticks as well (120 of 120 runs), but then a fight
against two zombies at once still costs 14 of 20 health.

## 1.6.31-dev sand, gravel and the place for the crafting table

| Before | Change | Evidence |
| --- | --- | --- |
| No route could dig below sand or gravel. In a river bed the bot shut itself in and `mine` gave up after six minutes | Digs what comes down too, up to five blocks, but not where water or lava could follow and not above its own head | World 56, sand pit and gravel scenarios, unit tests |
| Would have started on an ore while sand was still falling in front of it, and then skipped it for good | Waits until it has settled | Iron in world 4: 120 s without the wait, 47 s with it |
| Where no table or furnace could stand, every place nearby got a search of its own, each cut off after 4 or 8 ms. Shallow water counted as a wall | A single search for the nearest place that will do, continued in the next tick | `craft_` scenarios: on leaves 37 s before, 17 s now; in shallow water and behind a wall it failed before, 19 s now |
| Three searches for the way to a portal were cut off after 8 ms as well | 30 ms | Not simulated |

The time limit also made the host test `placement` fail now and then (3 of 12
runs with sanitizers); its result no longer depends on the speed of the machine.

Five tasks in 36 worlds that were not used during development: 179 of 180 before
this version, the failure being world 56; 180 of 180 with it.

Device check: `!mine` or `!goto` through a gravel pocket or below a desert, with
the health bar in view. `!supply wooden_pickaxe 1` with logs, standing in shallow
water.

## 1.6.32-dev presses that never reached the game

Report from a device: the bot walks to a block, stops in front of it and never
breaks it. Walking writes the game's movement state directly; breaking, placing,
slot keys and menu input go through LeviLauncher's `PojavControlsMod`. Since
launcher version 1.7.3 (9 December 2026) its library drops all of these without an
error unless `setEnabled(true)` was called, which the launcher does only for its
own Pojav Controls. This was read from the launcher's source and library, not yet
confirmed on the device that sent the report.

- Every press now turns that input on first. It goes off again 30 ticks after the
  last press, two seconds after the world is left or paused, when the mod is
  disabled, and never while the player uses the launcher's Pojav Controls.
- `tests/input_release_test.cpp` runs the bridge against a launcher that drops
  presses, one without the switch and one whose switch fails.
- The scenarios `mine_dead_button` and `mine_button_comes_back` run the whole bot
  with presses that are lost. It used to stand in front of each block for 32 s and
  gave up after eight; now it stops after about 24 s and says what to do.
- `!uistatus;` ends with `started=` (launcher input initialized) and `input=`
  (`on`, `off`, or `always` for a launcher without the switch). The diagnostic log
  has an `input` event for every change.

To check on a device: with Pojav Controls off, `!mine oak_log 3;` must break the
first log; about two seconds after the task ends the touch buttons must be back.

## 1.6.33-dev preparing for the Nether from nothing

`netherprep` with an empty inventory, in natural worlds with animals and monsters:

| | 1.6.32-dev | 1.6.33-dev |
| --- | --- | --- |
| Everything from nothing | 0 of 8 worlds | 46 of 48 worlds, 26 minutes of game time on average |
| With 24 cooked meat at the start | not measured | 24 of 24 worlds |
| `endprep` with the supplies and ten obsidian, until arrival in the Nether | portal never finished, even on flat ground | 48 of 48 worlds, 36 s on average |

The two worlds that fail end with the player shot by skeletons before it has any
armor.

| Before | Change | Evidence |
| --- | --- | --- |
| Hunts followed waypoints of their own and got stuck in caves, at water and behind leaves | Hunts use the routes of `goto`, look around on the way and leave prey alone that cannot be got at | `hunt_` scenarios, natural worlds |
| A table or furnace that was hidden, out of reach or in use ended the preparation | Walks back to it, digs a place for a new one or uses another | `craft_`, `smelt_` scenarios, natural worlds |
| A full bag of wool, seeds and bones ended the preparation | Throws junk away behind itself and does not collect it again | `drops_junk_for_room`, unit tests |
| Stood next to a creeper until it blew up | Hits it for half a second, then runs out of its reach or sight | `runs_from_creeper`, unit tests |
| Kept digging while an archer out of reach shot at it | Hides, or builds cover, and leaves the ores there alone for a while | `archer_out_of_reach`, unit tests |
| The frame of the portal got stuck half way up | It is a small building now, with room dug out where needed | `portal_` scenarios, natural worlds |
| `lightnether`, `enternether`, `returnoverworld`, `activateend` and `enterend` refused to work as the first command | They read the inventory by themselves | `portal_light_and_enter` |
| Waited forever in a portal it had just come out of | Steps out and in again | `portal_light_and_enter` |

```bash
build/host-tests/natural_worlds nether_prep 48   # about a minute
build/host-tests/natural_worlds portal 48        # a few seconds
```

In this version the simulated Nether is a flat plain without monsters. Hunting blazes
and endermen there and the way back were first tried for 1.6.34-dev, see below.

Device check, in a test world: `!lightnether;` next to a frame of ten obsidian, then
`!enternether;`. After that `!endprep;` with ten obsidian in the inventory, and watch
the frame being built.

## 1.6.50-dev two places the bot could not leave

Found in a whole game with 1.6.49 (world 313): near the blazes the pickaxe in the hotbar broke. Three more lay in the
bag, but in the shelter the bot hewed at its stone wall with the sword, gave up after eight seconds and began anew,
for ever. It now gets the next pickaxe into the hotbar (`nether_pickaxe_breaks_in_the_shelter`).

Whole games in worlds never used before, with 1.6.49: 311 and 312 ended with the credits after 7155 and 6846
seconds with two and no deaths, 313 stood still as described.
With the pickaxe corrected 313 and 315 ended with the credits after 10746 and 7581 seconds with one and no deaths.
314 opened the End portal and then stood still in its room: five cooked meals were missing, the coal for them lay
outside, and except on the way to the portal the bot did not dig through the bricks of a stronghold. Within 48 blocks
of the portal it opened it now does so for its own errands too (`leaves_the_portal_room_for_coal`; the code before
fails both new scenarios). 314 played again from the start: the credits after 6855 seconds, no deaths. 313 and 315
were not played again after this second correction. All 228 scenarios pass. None of this ran in Minecraft.

## 1.6.49-dev day and night, and the eyes in the frames

Found by reading the recorded games: of 128 deaths most were at night on the surface, on the way back to
lost things or while hunting.

| Fault | Correction | Test |
|---|---|---|
| Without armor it walked back through the night and died again | It waits for the day in a closed hole, unless the place is within 32 blocks | `waits_for_the_day_without_armor`, `night_grave` bench |
| It did not know day from night | The darkness of the sky, read from the dimension; zombies and skeletons under the open sky where that cannot be read | `night_test`, `tells_the_night_by_its_monsters` |
| Things drifting on a lake were given up | It swims to them | `swims_after_its_things` |
| It looked for endermen all day | The rest of the outfit first, then the night in a shelter | `waits_for_the_night_to_hunt_pearls`, `progression_test`, `night_pearls` bench |
| With `!hunt` it did not know that it wore armor, and hid from every archer | It looks at what is worn first | `night_pearls` bench |
| Interrupted in the portal room it counted only the eyes in the bag, and went to the Nether for more | The eyes in the frames count | `counts_the_eyes_in_the_frames` |
| Behind its own walls in that room it found no way out | It may dig what it placed there | `gets_out_of_its_walls_in_the_portal_room` |
| It went back and forth between two places from which the frame could not be seen after all | It remembers the places that did not serve | `stronghold` bench, world 3 |

Benches, before (1.6.48) and after, in the same worlds:

- `night_grave`, 32 worlds, a death at night 280 blocks from the spawn point: 30 got their things back with 10 more
  deaths, now all 32 with none. It takes 1287 instead of 968 seconds, as it waits for the day.
- `night_pearls`, 24 worlds, 25 minutes each: 11, now 14 got the six pearls, and 98, now 44 km walked.
- `stronghold`, 24 worlds: 23, and 24 with digging allowed throughout that room, which broke
  `portal_among_leaves` and was narrowed. World 3, the one that failed, was run again with the final code and opens the portal.

Whole games (worlds 304 to 306, known ones), before the three corrections in the portal room: all three ended with
the credits after 11919, 5684 and 9449 seconds with two deaths; 1.6.48 took 11593, 6362 and 8516 seconds, also with two. So
the game as a whole did not get faster there. In world 304 the eyes in the frames were not counted, which cost over an
hour. Played again with the eyes counted, the way from the kit to the portal room took 10 instead of 81 minutes, but
the game took 17056 seconds with four deaths: the hunt for blazes took 111 minutes instead of 50. Single games vary that much.

On the phone: the message at nightfall tells whether the sky can be read. Where it says "going by the monsters
outside", the place of that byte in 1.26.60 is not the one expected here.

## 1.6.48-dev throwing away only where it works

Reported from a phone: 1.6.47 still threw things and got them back. The rule is a new one, asked for by
the player: never while mining or on the way. The holes of 1.6.46 and 1.6.47 are gone.

| Rule | Test |
|---|---|
| Nothing is thrown on the way or while mining, whatever lies beside it | `keeps_everything_on_the_way`, `keeps_everything_while_mining` |
| In the Nether into lava, and not at all without lava | `empties_the_bag_into_the_lava_of_the_nether`, `keeps_everything_in_the_nether_without_lava` |
| On the surface while hunting | `empties_the_bag_while_hunting` |
| At the lava for the obsidian | `empties_the_bag_where_obsidian_is_made` |
| No slot for the ore in reach or for what is made: up to the surface once, all of it, then back | `empties_the_bag_for_the_ore`, `climbs_out_to_empty_the_bag`, `gets_at_the_junk_below` |
| Ctrl+Q throws one thing or nothing | `throws_one_at_a_time_when_it_must`, `throws_without_the_control_key` |
| It may not go up: a few throws, then a message | `never_throws_for_ever_in_a_tunnel` |
| A few throws in vain and it stops for five minutes | `leaves_lava_it_cannot_reach` |

Whole games (worlds 304 to 306, played before with 1.6.47, so not new ones): all three ended with the
credits, after 11593, 6362 and 8516 seconds, with two deaths together. 281 of 3438 things thrown away
came back, none in a loop. The bot went up to empty the bag four times in the three games. The last
change after that, throwing away from the mouth of the tunnel, was tested in the scenarios only.

On the phone: with a nearly full bag, `!mine diamond_ore 4;` must not throw anything on the way down.

## 1.6.47-dev throwing away in narrow tunnels

Reported from a phone: on the way through a narrow tunnel things were thrown ahead and behind,
came back, and it never ended. In the simulator most came back in three places: on stairs,
beside a closed hole that the route then passed (things are picked up through walls), and in a
passage where no hole can be dug.

| Fault | Correction | Test |
|---|---|---|
| No level ground on stairs, so things went to the feet | A niche in the wall, or a hole in the step behind | `throws_things_into_the_wall_of_the_stairs` |
| The way down led past the hole and everything came back | The hole is where the next steps cannot reach, and routes keep away from that reach | the same |
| Without a place for a hole it threw and collected for ever | It goes on with a full bag, and stops when half of it comes back | `goes_on_when_nothing_can_be_thrown` |
| One thing at a time took over a minute per stop | Whole stacks with Ctrl+Q, checked by the result | `throws_one_at_a_time_when_it_must`, `throws_without_the_control_key`, `input_release_test` |
| While mining it dug a new hole for every stack | It stays at the hole until enough slots are free | `throws_things_into_the_wall_of_the_stairs` |

Three whole games (worlds 304 to 306): nothing came back in two of them, 0 of 2648 things. In the third
555 of 1670 did, stacks lying near a later way, none of them in a loop. In 40 stops for throwing the bot
was not hit once. That third game took 6.5 hours with seven deaths, one of them at the bottom of a narrow shaft
where it went back and forth between fighting and digging; this is older and still open.

Not known from here: whether Bedrock on a phone accepts Ctrl+Q from the launcher. The code for Ctrl (17)
is the one LeviLauncher's own `KeyMapper` uses.

On the phone: let the bag fill up on the way down to `!mine diamond_ore 4;`. The message "Ctrl+Q throws the
whole stack" or "one at a time" tells which of the two works.

## 1.6.46-dev things thrown away stay away

The simulator now counts what is thrown away and picked up again. In three whole games
(worlds 304 to 306) of 1.6.45-dev it picked up 2897 of 6460 things again, 45 of 100. Now it is
599 of 3755, 16 of 100. With a throw half as strong 79 of 100 came back. What still comes back is mostly
dug up again right beside a hole, or thrown on the ground because the bag was full.

| Fault | Correction | Test |
|---|---|---|
| Things landed a step away and were collected again | They go into lava or water nearby | `throws_things_into_lava`, `throws_things_into_water`, `full_bag_beside_lava` |
| Neither lava nor water around, or a tunnel one block wide | A hole two deep, closed afterwards, if need be with a block from the bag | `throws_things_into_a_hole`, `throws_things_into_a_hole_in_a_tunnel`, `closes_the_hole_with_a_block_from_the_bag` |
| How far a phone throws is not known | The first piece is watched; when it falls short a hole is used | `throws_only_half_as_far` |
| It cleaned up again and again, one small stack at a time | Only when it is worth it, and then until twelve slots are free | `tidies_the_bag` |
| Grass on top hid the ground, and it gave the hole up | Only on bare ground; it waits for such a place while there is room | `throws_nothing_down_in_the_meadow` |
| A tool for the hole needed a free slot itself | It digs with what is at hand | `digs_the_hole_with_what_is_at_hand` |
| In the middle of a recipe the throwing went on for ever | The hole is dug there as well | `digs_the_hole_while_something_is_made` |

On the phone: fill the bag with granite, tuff and the like near lava or a lake and give any task. Look
whether the things reach the lava or water, and whether a hole dug elsewhere is closed again.

## 1.6.45-dev less looking around

Eight whole simulated games of 1.6.44-dev were taken apart to see where the time goes.

| Fault | Correction | Test |
|---|---|---|
| 974 s per game went into looking for gravel, for its flint | The same piece is put down and dug again | `gets_flint_out_of_the_same_gravel` |
| Endermen, spiders and chickens it passed on a hunt were hunted for later | It takes them along | `takes_a_pearl_along_on_another_hunt`, `leaves_an_enderman_by_the_lava_alone` |
| It walked back unarmed, twice, into the monsters that had killed it, for a stone pickaxe | Nothing of value lost: it makes new tools where it woke up | `does_not_go_back_for_stone_tools` |
| It cleared a place for the portal beside a pool, and the lava ran in | Such places come last, and it looks further away first, three times at most | `portal_keeps_away_from_lava` |
| `!set useSpear false;` of 1.6.44-dev answered "unknown setting" | It is known, and so is every other setting the code reads or the guide names | `tests/test_settings_known.py` |
| With the dragon dead it gave up one step before the exit, a foot on the corner of the rim | It knows the inner cells of the exit, too, and gets down beside a leftover block | `gets_into_the_exit_after_a_shove` |
| In the shelter at the spawner it struck blazes, but never went for the rods while a blaze was beside any of them | It gets those that lie free | whole games (natural world 303) |
| Beef, mutton and chicken were cooked one kind after another | Each kind gets a furnace at the same stop | `cooks_every_kind_of_meat_at_once` |
| After the Nether it gathered for half an hour without looking at its food, and starved while hurt | With fewer than seven meals it gets those for the End first | whole games |

On the phone: with a shovel and a few pieces of gravel in the bag, `!supply flint 2;`. The bot
has to put the gravel down beside itself and dig it, over and over. If it stops with
"Flint: gravel cannot be put down here", send the last lines on the screen.

## 1.6.44-dev running water, fights and the search for ores and mobs

Reports from a phone: the bot gets stuck in running water; it stands still in a fight without
cover and dies; it goes back and forth while it looks for ores and mobs.

The simulated water had no current, which hid the first one. It now pushes like the game's.

| Fault | Correction | Test |
|---|---|---|
| The current carried the bot out of reach of the block it was digging, over and over | It steps against the current, and does not start at the very edge of its reach | `mines_beside_a_spring` |
| `flowing_water` was no water to swim or wade in | Both names count | `water_named_flowing`, `wades_a_stream`, `up_a_stream`, `out_of_a_waterfall`, `down_a_river_with_falls` |
| After 20 seconds a fight counted as lost, however well it went, and the bot ignored the monsters | It goes on as long as it strikes | `sword_against_zombies` |
| It stood in front of an archer whose body it could see but not hit, until it died | Blows that throw nothing back are noticed; then it leaves | seen in a whole simulated game |
| It hid from an archer, came out and was shot, over and over | The second time it leaves | `archer_on_a_pillar` |
| Nothing kept monsters at a distance | A spear, from 2 to 4 blocks | `spear_keeps_zombies_off`, `spear_that_does_nothing`, `makes_a_spear_along_the_way`, `no_recipe_for_a_spear` |
| The search for ore turned at every stop and came back over the same rock | Straight on into new ground | `looks_for_ore_straight_on` |
| A hunt turned around for every animal that came a little nearer | It stays with the one it goes after, unless another is less than half as far | measured in whole games |
| It put on armor and emptied the bag while an archer shot at it | The fight comes first | `fights_before_it_tidies_up` |
| An archer that steps back was followed at a crouch behind the shield, for ever | After a short while at a run | `fights_before_it_tidies_up` |
| After one flight that found no way, the bot never ran again above ground: the pause before the next one did not pass. It stood there and was hit until it died | The pause passes everywhere, and whoever is hit three times on one spot without hitting back leaves | `runs_again_after_a_flight_that_failed` |
| With bare hands after a death it went for several archers | It runs from them | `runs_from_archers_unarmed` |
| For a minute after every fight it ate a steak at 17 of 20 hunger, hurt or not | A meal has to fit, unless a bad wound needs it; the best fitting one first | `no_steak_for_a_small_hunger`, `progression` |
| After leaving an archer it walked away from the trees it knew, on and on | Back to them once it was away for 15 seconds | `wakes_up_after_a_death_in_the_hole` |
| It went into the Nether with 16 meals, or 4 where animals are rare, and came back for food in the middle of the hunt for rods | 36, at least 28, or 14 where animals are rare; with rods in the bag it stays to the last meal but one | `progression` |
| The sword broke on an enderman, and the hunt waited for another one | On with the next best weapon | `sword_breaks_on_an_enderman` |
| Through the open portal while still gathering: `beatgame` looked for supplies in the End and walked into the void | On to the dragon | `falls_into_the_end_unprepared` |
| Four furnaces around the player closed it in | The last way out stays open | `does_not_wall_itself_in_with_furnaces` |
| One diamond pickaxe wore out on the way | Three are made | `three_diamond_pickaxes` |

The reach and the damage of the spear come from public descriptions and have not been measured on a phone.

Device check: `!mine coal_ore 4;` next to running water. Then, with a stone sword and
`!supply stone_spear 1;`, let a zombie come: the bot must thrust before it is close, and the zombie must be thrown back.

## 1.6.43-dev the way to a fortress

Report from a phone: the bot does not find the fortress in the Nether and wanders about.

The simulated Nether had its fortress 60 to 140 blocks from the portal, which hid the trouble. It
now follows Bedrock Edition: one structure in every square of 30 by 30 chunks, starting in one of
the first 26 by 26, a fortress in one of three and a bastion in the others. This rule comes from
public descriptions of the game, not from its code.

| Fault | Correction | Test |
|---|---|---|
| Walked widening squares, over ground where no fortress can be | A map of the chunks seen, and the place with the best chance for the way (`NetherMap.hpp`) | `nether_finds_fortress`, `nether_far_fortress`, unit tests |
| Bastions told it nothing | One rules out its whole square | `nether_finds_fortress`, unit tests |
| Avoided its own tracks and so walked in circles, up to two minutes in open ground | On the way to a place only what failed on this way is avoided | `nether_search_does_not_circle` |
| Gave up at about 560 blocks | Goes on up to 1600 blocks | `nether_far_fortress` |
| Forgot the fortress after a death | Kept until the world is left | unit tests |
| `!beatgame;` stood still for ever when the way to "another place" took over a minute: the task was refused while that walk still ran | The walk ends first | `goes_on_when_the_other_place_is_far` |
| Without a pickaxe only dirt counted for climbing up to the frames of the End portal | Any building block, it can stay there | `stronghold_filled_without_a_pickaxe` |

From the portal to the first sight of a fortress, in 24 simulated worlds with real distances:

| | 1.6.42-dev | 1.6.43-dev |
|---|---|---|
| Found within two and a half hours | 20 of 24 | 24 of 24 |
| Mean time where found | 1380 s | 583 s |
| Longest | 4767 s | 1551 s |

Device check: `!endprep;` or `!hunt blaze_rod 6;` in the Nether. The bot reports how many chunks it
has seen and where it goes next. At a bastion it must say so and turn away from that part.

## 1.6.42-dev health out of the player's own list, and melons on the way

Report from a phone: the health was still guessed, and the bot walked past melons in a forest.

The lookup of 1.6.34 took the list of attributes for a linked map. In 1.26.60 it is two plain
arrays side by side, one with the numbers of the attributes and one with their values, and they
are a component of the player (`AttributesComponent`, id `0xfd3b0613`). The bot already reaches
another component of the player that way to steer it, and that works on the phone.

| Fault | Correction | Test |
|---|---|---|
| The health was searched in a list that does not exist | Read from the component; a list counts only if the names of both the health and the hunger are in it | `player_attributes`, and `player_component` with the real component library and 700 other creatures |
| One refused way of reading memory made everything fail | A second way, through a pipe, that also survives bad addresses | `player_attributes` |
| Melons were only used at 8 of 20 hunger with nothing to eat | Taken along on the way while there are fewer than three meals in the bag | `takes_melons_along`, `takes_melons_along_while_supplying`, `turns_aside_for_melons_on_its_way`, `leaves_melons_alone_with_food_in_the_bag` |
| Nothing beyond 24 blocks was seen | Melons, hay and trees on the ground are seen up to 56 blocks away, and it goes straight there | `sees_melons_from_afar` |
| `!mine melon` also went for the stems, `!mine melancia` for nothing | Common Portuguese and short names | `knows_melons_by_name` |
| Cocoa on jungle trunks counted as open; frames, wall corals, stems and the new red shrub as full blocks; lanterns, heads, candles and shelves as floor | Checked all 1,493 block names of the game | `finds_its_way_through_a_jungle`, `block_class` |

A second report from the phone: at the lava the bot only takes aim, leaves, and does that for
ever. In the simulated game a touch took effect at once, and lava that had run somewhere kept
the name `flowing_lava`. Neither is true for the game. With both corrected, seven of the eight
obsidian scenarios failed in just the way that was reported.

| Fault | Correction | Test |
|---|---|---|
| One tick after the touch the bot already went back to its workshop, long before the bucket could be full | It stays until the result is known, at most two seconds | `cast_obsidian_in_a_slow_game` |
| Lava at rest that only ran there is called `lava` as well, but fills no bucket; the bot went back to the same cell for ever | Cells in the same state are the same object: four alike in a square are springs, and what the bucket refused twice is left alone | `cast_obsidian_past_a_rivulet` |
| Nothing ended a hopeless try | After eight touches in vain it stops and says so | `cast_obsidian_with_a_dead_bucket` |
| Water just poured is called `flowing_water` for a moment, and counted as gone | Both names count | all of them |
| A touch at the very edge of a block, while still sliding, put the block one cell too far | The place must also be right for where the sliding ends | `build_without_scaffold`, one tick behind |
| An ore that could not be dug out from one place was skipped for good; the bot stood in front of it, left and came back half a minute later | Whatever is in reach counts, and before leaving it looks again at what it skipped | `mine_coal_buried`: 16 instead of 45 seconds |

`SIM_LAG=2 build/host-tests/bot_sim` runs every scenario with the game two ticks behind. What
still fails there is mostly chance (the dragon throws the bot off the edge), and with four
ticks one building.

Device check: after the start the message `Health is read from the game: N of 20` must come at
once, with the same number as the hearts, also after a fall. Then walk into a jungle or next to
melons with nothing to eat in the bag and start `!mine oak_log 8;`. For the lava: diamond
pickaxe, bucket, sword and food, then `!supply obsidian 2;`; the bucket must be full of lava
before the bot turns away.

## 1.6.41-dev health that is read, or at least not made up

Report from a phone: with full hearts the bot kept saying `Badly hurt`. The lookup by name in
the player's list of attributes has never been confirmed on a device. Where it fails the bot goes
by an estimate from the movement of the body, and there every jump of the player's own thumb
counted as a blow of five points. Fifteen seconds of jumping before `!goto` rebuilt the report.

| Fault | Correction | Test |
|---|---|---|
| A jump, or a step onto snow, counted as a blow | A blow needs a monster near that could have dealt it, and the lift of a jump never counts | `jumping_is_no_wound`, `blows_count_without_the_health` |
| While hungry the estimate never went down | It fades within 20 seconds a point | same |
| Only one way to the real health | The attribute is also searched for by name among the fixed objects of the game library, and the game itself is asked for its value | `attribute_search` unit test |
| Nothing told which of the two it was | One message after the start, and the details in `!status;` | none |

Device check: start a world and read the message about the health. `Health is read from the
game` must show the same number as the hearts. If it says that the health cannot be read, the
text in brackets tells how far the search came.

## 1.6.40-dev food, rest and one stop for all iron

Tools now wear out in the simulated game, as they do in Minecraft. Before that change the
numbers of 1.6.39 below were too good: with wearing tools the same 1.6.39 code failed one of
its first six worlds.

| `beatgame` from an empty inventory, tools wear out | Credits reached | Mean time of those | Deaths |
|---|---|---|---|
| 1.6.39, worlds 1 to 6 | 5 of 6 | 271 min | 24 |
| 1.6.40, the same six worlds | 6 of 6 | 120 min | 2 |
| 1.6.40, all 24 worlds in which faults were looked for | 23 of 24 | 135 min | 25 |
| 1.6.40, eight worlds that were never used before | 8 of 8 | 142 min | 12 |

A small change of the code changes the course of every game: the two builds before this one
reached the credits in 24 and in 20 of the same 24 worlds. World 61 ran into the limit of
eight hours of game time while it hunted blazes.

| Fault | Correction | Test |
|---|---|---|
| It ran until it was hungry, stopped healing and ate what it had just found | It walks while there are fewer than three meals, and takes food in the middle of a long task | `runs_with_food_in_the_bag`, `walks_when_there_is_nothing_to_eat`, `gets_food_in_the_middle_of_a_long_task` |
| It knew no melons or hay | It breaks them for food, bakes bread, and walks back up to 120 blocks to those it has seen | `eats_melons`, `bakes_bread_from_straw`, `goes_back_to_the_melons_it_passed` |
| Raw meat was eaten although it could be cooked | Raw only when nothing else is left | `cooks_instead_of_eating_it_raw` |
| It healed in the open | It digs three blocks down, closes the lid, heals and climbs out | `digs_in_to_recover`, `digs_in_without_a_block_in_the_bag` |
| It waited four minutes in the hole with only raw meat, which it would not eat | Waiting and eating follow the same rule | `does_not_wait_in_the_hole_for_nothing` |
| Every iron thing was a trip of its own | One trip for all iron and coal, one stop with up to four furnaces | `makes_all_iron_things_in_one_go`, `smelts_in_several_furnaces` |
| A furnace set in front of another one made both useless | It places them so that every one can be reached | `furnaces_do_not_hide_each_other` |
| A worn-out tool ended the task | It makes another one and goes on | `goes_on_mining_when_the_pickaxe_breaks` |
| After a death in the hole it went on "resting" where it woke up, blind to everything: seven deaths in two minutes | A stop or a death ends the rest, and so does being anywhere else | `wakes_up_after_a_death_in_the_hole`, `stops_in_the_hole_when_told_to` |
| It ate while digging the hole and went on with the food in its hand | The hole is closed first | `closes_the_hole_before_it_eats` |
| A transfer that failed left the inventory screen open, and everything waited for it | The screen closes first | `goes_on_when_the_old_boots_have_no_place` |
| A full bag with only good things on the hotbar waited for the player | It gives up a stone tool, the furnace or the table, which are soon made again | `gives_up_a_shovel_to_empty_the_bag` |
| Above the room of the open End portal it found no way in | It may dig through the walls there as well | `goes_back_down_to_the_open_portal` |
| When it got its things back after a death, the whole game could end there | It goes on with `beatgame` | `zero` bench, world 5 |

What still costs the most time: ender pearls, blaze rods and flint. What still kills it most
often: blazes and skeletons.

Device check in a test world: `!mine iron_ore 4;` next to melons with an empty stomach, then
take damage until it digs in, and see whether it closes the lid, eats and climbs out. Then
`!netherprep;`, where it should place several furnaces at once.

## 1.6.39-dev the whole game in one go

`build/host-tests/natural_worlds zero 16` plays `!beatgame;` from an empty inventory to the
credits: a natural Overworld with a stronghold, a Nether with a fortress, the End. The
simulated player wakes up at the start again after a death, and what it carried lies where
it died. In Minecraft someone has to press Respawn.

| The same 16 worlds, `beatgame` from nothing | Credits reached |
|---|---|
| 1.6.38 | 0 |
| More food, stops tried again, rest and shelter in the Overworld | 9 |
| 1.6.39, which also goes back for its things after a death | 16 |

Eight more worlds that were never used before: 8 of 8. Over all 24 it took 108 to 280 minutes
of game time, 148 on average. In 16 of them the bot never died, in the others one to four
times, 15 deaths in all. Of the games played with the builds just before, 5 of 20, 2 of 16 and
1 of 17 stopped, each time for a new reason that is fixed now. Expect more such reasons.

| Fault found on the way | Correction | Test |
|---|---|---|
| Any pause ended the game, though the next attempt a few blocks away often works | A halted step is tried again after ten seconds, then in other places, seven at most | `craft_in_a_narrow_hole` |
| A death ended it too | Back to the place, by way of the portal if need be, with stone tools if it is far or deep | `comes_back_for_its_things`, `makes_tools_before_the_long_way_back`, `starts_over_when_nothing_is_left` |
| With a stack of the same thing on the hotbar and in the bag, tidying brought it over and over and nothing else ran | What the hotbar has already is not brought | `progression_test` |
| A full bag with nothing but good things on the hotbar waited for the player | A second sword, a little coal or five meals make the first slot free | `food_makes_room_when_all_else_is_precious`, `makes_room_from_the_bag_to_craft` |
| A recipe that failed three times left the inventory screen open, and everything waited for it | It closes the screen and goes on | `makes_room_from_the_bag_to_craft` |
| A monster in a hole beside the way was walked around for hours | After the fourth time on the same spot it goes past | `zero` bench, world 23 |
| Looking for wood deep below, it tunnelled away from every tree | It climbs to the surface first | `climbs_out_to_look_for_wood` |
| Too hungry to heal in the Nether | 28 cooked meals first, and more kinds of food | `zero` bench |
| New armor was made although it wore some already | It looks once at what is worn | `sees_the_armor_worn` |
| After a death it stood on more things than it can carry, and whatever it threw away was replaced at once | Armor goes on first, which frees the hotbar; otherwise it walks back the way it came | `dresses_first_when_its_hands_are_full`, `leaves_a_heap_it_cannot_carry` |
| The stone pickaxe was thrown away while the better one was still in the bag | A tool stays until its better is on the hotbar | `leaves_a_heap_it_cannot_carry` |
| Whatever else stands still in silence | Taken up anew after two minutes without a step or a message | `zero` bench |

What still kills it most often: blazes and their fire while it builds or leaves the shelter,
and skeletons at night before it has armor. The simulated game has no ghasts.

Device check in a test world: `!supply iron_pickaxe 1;`, let a monster kill you on the way and
press Respawn. The bot should say where you died, walk back, pick everything up and go on. Then
`!beatgame;` from an empty inventory, and report the last messages where it stops.

## 1.6.38-dev walking, searching and monsters

The simulated game now makes arrows miss a target that crosses fast, lets zombies and
skeletons sink, and can show ground that is not loaded as air. The bench prints what the
time went into: running, walking, digging, placing, screens and standing idle.

| Task in the same generated worlds, average time | 1.6.37 | 1.6.38 |
|---|---|---|
| `goto`, 200 m | 65 s | 45 s |
| Eight coal | 42 s | 34 s |
| Six iron | 51 s | 36 s |
| Three diamonds | 205 s | 81 s |
| Iron pickaxe from nothing | 156 s | 149 s |
| `endprep` from an empty inventory to the Nether | 47 minutes (8 worlds) | 39 minutes (12 of 12 worlds) |
| `goto` at night, stone sword and no armor | 98 s, alive in 32 of 36 | 52 s, alive in 34 of 36 |
| `stronghold` | 5 minutes, 35 of 36 | 278 s, 12 of 12 |
| Blaze rods, pearls and back from the Nether | 40 of 48 worlds | 20 of 24 worlds |
| `dragon exit` | 369 s, 69 of 72 | 316 s, 65 of 72 |

| Fault found on the way | Correction | Test |
|---|---|---|
| Runs ended beside the next move instead of in its cell, so corners and steps cost the speed | Straight lines with a jump before the step | `strideTests` |
| The closest ore won even when it was inside solid rock | Several candidates in one route search | `oreMapTests`, `mines_the_ore_in_the_open_first` |
| Ground that has not been sent yet looks like air and could be remembered as empty | A piece of nothing but air only counts with something at the bottom of the world below it | `coal`, `iron` and `diamond` with `SIM_ABSENT_AIR=1` |
| A creeper thrown back by a blow kept hissing unnoticed | It counts as lit a little before the limit | `walks_around_creeper` |
| In deep water the bot switched between swimming and fighting in every other tick | It only fights what is within reach there | `night_goto` bench |
| It stepped back into a Nether portal before its body had left it | It waits until the whole body is outside | `portal_light_and_enter` |
| It slid onto the rim of the exit portal and gave up | It counts as inside and goes on to the middle | `dragon` bench |

The dragon fight is quicker but was lost a little more often, within what chance explains:
three times on the bridge to the island, four times in the middle to endermen, breath and falls.

Device check in a test world: `!goto` over hilly ground (it should run and jump up steps
without stopping), `!mine iron_ore 4;` in a cave, and a walk at night. If it bumps into
things or hangs at a corner, `!set runStraight false;` and report the place.

## 1.6.37-dev the dragon

The simulated game now has the End: the island, ten pillars with crystals (two of them
caged), endermen that mind being looked at, and a dragon that circles, spits, charges,
lands, breathes and pushes. Sizes, health and damage come from the published game data;
how long it sits, whom it charges at and how hard it pushes are assumed.

| Task in unseen worlds, iron armor and 64 arrows | Result |
|---|---|
| `dragon exit` from the arrival platform to the credits | 34 of 36 worlds, 6 minutes on average |
| The same when the game differs: other width, push, lag, breath, arrows, more endermen, health sometimes unknown | 17 of 24 worlds |

Both failures of the first row are on the bridge to the island, within half a minute. One
scenario goes from the finished End supplies through stronghold and dragon to the credits
with a single `beatgame`; no run has gone there from an empty inventory.

| Fault found on the way | Correction | Test |
|---|---|---|
| With tools and blocks in all nine hotbar places the bot never ate and died slowly | A second stack of the same blocks makes room for food | `nether_test.cpp`, `dragon_falls_and_the_bot_stays` |
| At the edge of a pit it stepped to and fro between two cells | It drops to the bottom first | `dragon` bench |

Device check, in a copy of a test world, in the End: `!dragon;`. Watch whether the arrows
hit the crystals, whether the bot leaves the purple clouds and whether its blows count
while the dragon sits.

## 1.6.36-dev the stronghold and its portal

The simulated game now has Eyes of Ender that fly, fall down again or break, a stronghold
with open lava pools and a silverfish spawner in its portal room, frames that take eyes,
and an End portal that leads to an empty End.

| Task in unseen generated worlds | Result |
|---|---|
| `stronghold` with 20 eyes and iron armor, until the portal is open | 35 of 36 worlds, 5 minutes on average |

The one that fails is killed by a skeleton on the way. The search was measured on its own:
no run has gone from an empty inventory to the open portal in one go. The portal lies 300
to 700 blocks from the start there; in Minecraft it can be much farther. How the real game
draws the flight of an eye, pushes the player and names the blocks of the room is only
assumed.

## 1.6.35-dev obsidian from lava and water, and a tidy bag

The simulated game now has buckets that take liquid from sources only, liquids that dry
up without a source, and lava that water turns to obsidian or cobblestone.

| Task in unseen generated worlds | Before | Now |
|---|---|---|
| `endprep` with the supplies but no obsidian, until arrival in the Nether | never | 35 of 36 worlds, 13 minutes on average |
| `endprep` with nothing at all, until arrival in the Nether | never | 34 of 36 worlds, 43 minutes on average |

The three that fail are killed by monsters. An earlier build also lost one world of 36 to
lava, in a fight beside it, so keep an eye on the bot there. Nothing stopped because of a
full bag. The measurement also showed the bot swapping two kinds of block on a full hotbar
for ever while building the portal; the scenario `portal_with_a_full_hotbar` covers it.

```bash
build/host-tests/natural_worlds obsidian 36       # about a minute
build/host-tests/natural_worlds from_nothing 36   # about two minutes
```

Device check, in a test world with a diamond pickaxe, a bucket, food and a sword:
`!supply obsidian 2;`. Watch whether the bucket fills at the first touch, whether the
water goes into the hole and whether the lava turns to obsidian there. Then fill the bag
with rotten flesh and granite and use `!goto` to a place 60 blocks away.

## 1.6.34-dev blazes, endermen and the way back

The simulated game now has a Nether with netherrack hills, lava seas, chasms, a
fortress with a blaze spawner, endermen, skeletons, wither skeletons and zombified
piglins. Ghasts, piglins and hoglins are missing, so a real one is harder in that
respect. It is a model: **none of this has been tried inside Minecraft.**

`endprep` from the portal on, with the supplies, up to four hours of game time, with the
fortress 200 to 450 blocks away, in worlds that were not used while the code was written:

| | Health can be read | Health cannot be read (a slightly older build) |
| --- | --- | --- |
| Rods and pearls, and back in the Overworld | 40 of 48 worlds, 74 minutes on average | 16 of 24 worlds |
| Died | 8 worlds | 7 worlds |
| Stopped earlier | 1 world, before the portal was finished | 1 world, no fortress found |

One of the eight died after it was back. Most deaths: burning below several blazes, and
archers.

`netherprep` from nothing now succeeds in 90 of 96 worlds, 26 minutes of game time on
average. In the other six the player is killed before it has armor. The portal:
48 of 48 worlds.

| Before | Change | Evidence |
| --- | --- | --- |
| Rods were hunted only where a blaze happened to be in sight | Looks for the fortress in rings, recognizes its bricks, digs in and bridges chasms | `nether_finds_fortress`, `nether_bridge`, unit tests |
| Stood in the open among blazes | Builds a small shelter near the spawner, runs from too many, leaves fire at once | `nether_ten_rods`, `leaves_fire`, unit tests |
| Went on fighting when badly hurt | Reads the health, or estimates it, and recovers behind walls | `nether_recovers_behind_walls`, `nether_health_unknown`, `attribute_search` unit tests |
| Did not find the way back | Remembers its way from the portal and takes it back, `returnoverworld` as well | `nether_bridge`, unit tests |
| Waited forever when hurt and without food | Goes home for food first | `nether_starving` |
| An animal in front of the table or furnace got the touch meant for it, until the recipe failed | Touches another spot of it, over the animal's head first | `craft_with_a_sheep_in_between` |
| With a full bag the game shows no recipe, and crafting failed | Makes room before it crafts | `craft_with_a_full_bag` |
| Gave up looking for a fortress after 20 minutes | Goes on as long as there is new ground, about 560 blocks around | `nether_far_fortress` |
| Lost its footing on the edge of a block, over lava | Goes back to the middle of the block before it plans or builds | `nether_from_a_rim` |
| Struck an enderman with lava behind it and was thrown in | Strikes first only on firm ground, and moves there in a fight | `edgeTests` |
| Got stuck under falling gravel | Digs its head free first | `mine_below_gravel` |

Device checks, in a test world:

1. `!status;` must show the same health as the hearts, also after a fall.
2. In the Nether, with a shield, a sword, food and 128 blocks: `!hunt blaze_rod 3;`,
   then `!returnoverworld;`.
