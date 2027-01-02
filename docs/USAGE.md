# User guide

This guide describes the experimental development branch through **1.6.50-dev**.
The default branch may contain earlier behavior. Check the installed HUD version
before comparing a bug report with this guide.

## 1. Install and update

Use Minecraft Bedrock **1.26.60 for Android arm64** with a compatible LeviLauncher
native runtime. Other versions are not verified. Back up your world and start
with a disposable test world because mining and building modify terrain.

Download an actual `.levipack`, or extract `LeviBatone.levipack` from a successful
development Actions artifact. Close Minecraft before importing an update through
LeviLauncher's mod manager. Enable only one LeviBatone/LeviClef package and restart
the game. Verify the version in the HUD; the panel can retain its original name.

A source-code ZIP is not a package. A `.so` is the native library inside the
package, not the file to import through this workflow. There is no requirement
to compile in Termux just to try an already-built package.

## 2. Submit a command

1. Open the mod panel and leave **Show HUD** enabled for feedback.
2. Type one command into **Command**, including the leading `!` and trailing `;`.
3. Close the mod panel and let the bot operate the game. An open launcher panel
   can prevent normal gameplay input.
4. Watch the task label and feedback. Stop before issuing a different goal.

Example: `!craft stick 8;` requests a total of eight owned sticks, obtaining
supported dependencies first. It does not request eight extra sticks if you already
have enough. To repeat an identical command, clear the command field first.

**STOP** / `!stop;` cancels the active and retained supply goal. Repeating
`!netherprep;` is not supposed to be necessary after every completed subtask.
If this happens, report the transition and diagnostic text instead of assuming
the entire preparation goal completed.

## 3. Start with small goals

Run these separately, waiting for each result:

```text
!invauto on;
!inventory 1;
!craft wood_planks 4;
!craft wooden_pickaxe 1;
```

`invauto on` enables live inventory reads and automatic tool handling when the
runtime layout is available. Supply commands normally try to initialize this
automatically. If inventory reading fails, stop and report the exact message;
manually declaring stock is not a substitute for verified owned items.

For the full inventory, use `!inventory 1;` through `!inventory 8;`. Pages show up
to five slots each. Slots 1–9 are the hotbar; the remaining slots are the main
inventory. `!count stick;` reads owned inventory items, not blocks placed in the
world. It is not a complete worn-equipment report.

## 4. Command reference

| Command | Arguments and behavior |
| --- | --- |
| `!stop;` / `!cancel;` | Cancel tasks and release bot input |
| `!inventory 2;` / `!inv 2;` | Inspect an inventory page, 1–8 |
| `!count iron_ingot;` | Count an item ID in the owned inventory |
| `!invauto on;` / `!invauto off;` | Enable/disable live inventory automation; stop first |
| `!craft stick 8;` | Supported recipe, desired total quantity 1–64 |
| `!smelt iron_ingot 3;` | Supported furnace output, desired total quantity 1–64 |
| `!supply stone_pickaxe 1;` | Resolve supported dependencies toward a desired total, 1–64 |
| `!craftplan iron_pickaxe 1;` | Display the next planned dependency; does not run the full supply goal |
| `!mine coal_ore 8;` | Mine the named block; direct mining is not a complete survival plan |
| `!goto 100 64 -20;` | Travel toward an exact block position |
| `!goto 100 -20;` | Travel toward X/Z coordinates without a fixed Y |
| `!getto crafting_table;` | Walk to the nearest loaded block with that name |
| `!farm;` | Harvest the crops nearby at any growth stage and replant them with owned seeds |
| `!build house.litematic;` | Build a `.litematic` or `.mcstructure` file from the mod's data folder, starting at your position and using owned blocks. Climbs on spare blocks for high parts; does not turn stairs or doors |
| `!follow;` / `!follow name;` | Follow the nearest player, or the one whose name contains that text |
| `!explore;` | Walk in widening directions until stopped |
| `!status;` | Show the current task, health and food as far as the bot can read them, goal and route |
| `!settings;` / `!set followRadius 5;` | List or change settings |
| `!food 16;` | Request 1–64 cooked meat items; default 16 |
| `!diamonds 3;` | Request the supported diamond resource route; default 3 |
| `!netherprep;` / `!nether;` | Supported Nether supply preparation |
| `!nethermineprep;` | Nether preparation with an obsidian supply target |
| `!endprep;` | Supported End supply preparation |
| `!endprep status;` | Report live End kit counts and the next step without replacing the active task |
| `!netheriteprep;` | Netherite upgrade material preparation |
| `!torches on;` / `!torches off;` | Compatibility command: automatic lighting remains disabled |
| `!torch;` | Queue a single torch placement test while idle |
| `!nativeui;` | Read native bridge status |
| `!nativeui on;` / `!nativeui off;` | Enable/disable the experimental native bridge; stop first |
| `!uistatus;` | Read current interface diagnostics and the last failure |
| `!debug;` | Queue player/block diagnostics |

Use English Minecraft IDs such as `raw_iron`, `iron_ingot`, `crafting_table`,
`cooked_beef` and `torch`. The generic `wood_log` and `wood_planks` resource goals
can match supported wood variants. Not every game recipe is implemented.
The legacy `progress` alias currently starts the diamond route; use the explicit
preparation commands above to avoid ambiguity.

## 5. Survival preparation

### Nether preparation

```text
!netherprep;
```

The planner works through tool milestones, cooked food, combat/armor
supplies and other supported resources. Current targets include an iron sword,
shield, iron armor, three diamond pickaxes (since 1.6.44-dev, so that there is a spare one when
the first wears out), bucket, flint and steel, golden boots and building blocks. Existing higher-tier pickaxes satisfy earlier tool milestones.
It requests a batch of 16 logs when wood drops below eight plank equivalents,
and does not request a torch reserve. Automatic torch placement is disabled,
including when an older configuration enabled it.

**Flint since 1.6.45-dev.** One piece of gravel in ten holds flint, and the others come back
as gravel. The bot now gathers only as many pieces as it needs flint, puts one down beside
itself and digs it again until the flint comes out, instead of looking for ten times as much
gravel. It needs a shovel and a level place, and says "Flint: ..." when that does not work
where it stands; it then looks for more gravel as before. `!set siftGravel false;` turns it off.

**Along the way since 1.6.45-dev.** During `!endprep;` and `!beatgame;` a hunt also takes what is
needed later when it stands within 24 blocks: chickens for feathers, and, with three pieces of
armor, an iron sword and little health lost, endermen and spiders. It leaves them alone where one
could fall into lava within ten blocks. `!set huntAside false;` turns it off.

**Iron since 1.6.40-dev.** The bot gathers all the iron it still needs, and the coal for it,
with the stone pickaxe in one go: 36 iron from an empty inventory, two of it for a second
sword. Then it stops in one place, puts up to four furnaces there, fills them all, empties
the first one as soon as it is done, and makes the pickaxe, sword, shield, armor, bucket and
lighter there. Meat in the bag cooks along. It mines about 24 stone for the extra furnaces,
and takes them with it afterwards. When a tool wears out it makes another one and goes on,
also during `!mine`.

`netherprep` prepares supplies; `nethermineprep` also requests obsidian.
`endprep` starts with the same supplies and then builds or reuses a Nether portal
and travels between dimensions. This does not include locating a fortress.

**Obsidian since 1.6.35-dev.** The bot makes the ten obsidian for the portal itself. It
needs a diamond pickaxe and a bucket, which `endprep` gets first. It fills the bucket
with water, looks for lava on the way down, digs two holes side by side at a safe
distance from it, pours the water into one and carries lava to the other. The lava
hardens there and is mined, one piece at a time. `!mine obsidian 10;` and
`!supply obsidian 10;` do the same. Water and lava that the bot has passed are
remembered until you leave the world. Ten obsidian in your inventory still save time.
Only a spring fills the bucket, not lava that has run somewhere; since 1.6.42-dev the bot
tells them apart, and after eight touches in vain it stops and says so. Fill the bucket with
lava by hand then and use `!resume;`.

### Food

```text
!food 16;
```

The bot makes a sword of wood, searches for farm animals up to 64 blocks away, hunts for
raw meat and cooks it in a furnace with coal. Raw meat it has is cooked before it hunts
on when it is hungry or hurt. Animals and terrain must be available in loaded
regions; the bot cannot create them. Peaceful difficulty removes hostile mobs,
not farm animals. Easy difficulty can still spawn hostile mobs.

**Since 1.6.40-dev:**

- It uses **melons** and **hay bales**: it breaks melons for their slices and bakes bread
  from hay. It remembers those it has passed and goes back to them, up to 120 blocks,
  before it looks for animals farther away.
- It eats what is no loss first: rotten flesh while there are fewer than eight meals, then
  slices, apples, carrots and berries, then cooked food. Badly hurt it eats the best first.
- Since 1.6.44-dev it does not waste a meal on a small hunger: unhurt it eats only what fits
  the bar as a whole, a steak from 12 of 20 on, and of several meals the one that fits best. With a
  small wound two points may go to waste; only with 8 of 20 health lost, 5 in the Nether and
  the End, it eats whatever closes the wound soonest. After every fight it used to eat a
  steak at 17 of 20, hurt or not.
  It does not touch golden apples.
- Since 1.6.42-dev it takes **melons along before it is hungry**: with fewer than three meals in
  the bag it turns aside for melons within 24 blocks, takes about four of them and goes on.
  This works during `!mine`, `!explore`, `!farm`, `!supply` and the preparations (up to 16 meals
  there, hay too), and during `!goto` for those within 14 blocks. It sees melons, hay and trees
  on the ground up to 56 blocks away. `!mine melon;` or `!mine melancia;` goes for them at once.
- It **walks instead of running** in the Overworld while it has fewer than three meals and
  the hunger bar is below nine of ten: from there on wounds do not heal.
  Running costs a point of hunger every 40 blocks, walking next to nothing. It still runs
  from monsters. `!set saveFood false;` turns this off.
- During `!mine`, `!explore` and `!farm` it gets food first when it is hungry (8 of 20 or
  less) with nothing to eat, walks back to where it was, and goes on. The same setting
  turns this off.

The hunt walks, digs and climbs like `goto`, so it also finds its way out of a cave;
see [Hunting since 1.6.33-dev](#hunting-since-1633-dev).
During active tasks the native mod checks hunger before selecting cooked meat. Nether preparation
requests food below four cooked portions. An explicit food goal uses the requested
quantity. Owned raw meat can be cooked before acquiring a hunting sword.

### End and netherite

`!endprep;` checks existing eyes, blaze powder and rods before planning a Nether
trip. It prepares Nether equipment only when more rods are needed. If only pearls
are missing and you are in the Overworld, it can search there without opening a
portal. The finished kit is 16 eyes, iron-or-better sword and armor, shield, bow,
64 arrows, 16 cooked meat portions and 128 suitable blocks (mixed stacks count).
A diamond sword and gold boots are not required when all Nether ingredients are
already covered. Hostile mobs must be enabled for relevant drops. What the bot does
in the Nether is described in [The Nether since 1.6.34-dev](#the-nether-since-1634-dev).
`!stronghold;` then finds the End portal and opens it, see
[The stronghold since 1.6.36-dev](#the-stronghold-since-1636-dev),
and `!dragon exit;` ends the game, see [The dragon since 1.6.37-dev](#the-dragon-since-1637-dev).
The bot verifies a return portal before a Nether hunt. If a bounded pearl search
runs out after securing blaze supplies, it can return and search in the Overworld.
`!endprep status;` reports the kit and current/forecast step without restarting it.

### The stronghold since 1.6.36-dev

`!beatgame;` (or `!zerar;`) does everything up to the end of the game: the same as
`!endprep;`, then `!stronghold;`, then through the portal, the dragon and the way home.
Since 1.6.39-dev it starts from an empty inventory and carries on by itself, see
[Carrying on since 1.6.39-dev](#carrying-on-since-1639-dev).

`!stronghold;` needs at least 13 Eyes of Ender (20 are better), a pickaxe and some
building blocks; wear armor. The bot

1. throws an eye from open ground, walks about 100 blocks aside and throws another.
   It picks up eyes that do not break and never throws the last twelve;
2. walks to where the two flights cross and looks through the ground there for the
   frames of an End portal. If there is none, it throws once more and looks around;
3. digs down to the portal room, breaks the silverfish spawner and fills the frames.
   Frames above its eyes it reaches from a small tower of its own blocks.

By itself it stops with "The End portal is open". Going through is your decision, because
the way back leads past the dragon: `!enterend;` steps in.

The bot digs through stronghold walls on the way. The room has open lava, and
silverfish push, so stay close to the screen there. Not every stronghold has a portal;
if the bot says so, go about a thousand blocks away and use `!stronghold;` again.

### The dragon since 1.6.37-dev

`!dragon;` works in the End only. Bring iron armor or better, a sword, a bow with 64
arrows, a pickaxe, 16 cooked meals and about 128 building blocks. The bot

1. bridges from the arrival platform to the island. **This is the most dangerous part:**
   a charge of the dragon can throw the player into the void;
2. shoots the crystals it can hit from the ground. The two behind iron bars stay and keep
   healing the dragon a little, which only makes the fight longer;
3. shoots at the dragon while it flies, and strikes from the basin of the exit portal
   when it sits, where its breath and wings hardly reach;
4. steps out of the breath, and digs itself into a hole to eat and heal when it is hurt.

It looks at the ground while walking so as not to anger endermen. After the win it stays;
`!dragon exit;` also walks into the exit portal, which shows the credits and ends the
game. `!beatgame;` always does that. Close the credits yourself if they stay open.

### Carrying on since 1.6.39-dev

**After a death.** Press Respawn; the bot cannot do that. It then walks back to where it
died, through the Nether portal if need be, picks up what lies there, puts the armor on
and goes on with the task. If the place is far off or deep down it makes a pickaxe and a
sword of stone first. It gives the things up after two more deaths on the way back, when
they fell into lava or the void, or when they lie in the End, and starts over. The portals
stay known, and an End portal that is open needs no more eyes. It needs to read your health for this; `!status;`
shows whether it can.

Since 1.6.49-dev it does not walk back at night without armor, unless the place is within 32
blocks: it digs itself in, waits until it is day, for eight minutes at the most, and then goes,
over the surface where the place lies under open sky. What drifts on a lake it fetches by swimming.

### Day and night since 1.6.49-dev

"Night has fallen, as the game says" means that the bot reads how dark the sky is. "Going by the
monsters outside" means that it cannot, and goes by zombies and skeletons under the open sky.
Endermen hardly ever walk about by day, so `!endprep;` and `!beatgame;` then see to the rest of the
outfit for the End first. When only pearls are missing, and for `!hunt ender_pearl 6;`, it waits in a
closed hole until it is night. `!set waitForNight false;` goes looking by day, as before.

**After a pause.** When a preparation stops, the bot tries the same step again after ten
seconds, then walks to other places nearby and tries it there, seven times at most. If it
says "Cannot get on without help", put right what the last messages say and use `!resume;`.

Since 1.6.45-dev it does not walk back when only stone tools and the like were lost. `!set carryOn false;` turns both off. `!stop;` ends everything, also while it is dead.

**Food.** It eats more kinds of food, raw meat when there is nothing else, and collects 36
cooked meals before the Nether (28 before 1.6.44-dev). It does not go in with fewer than 28, or 14 where
it finds no more animals, and once it has blaze rods it stays until the last meal but one. It looks once at what you wear before it makes armor.

**Rest.** Badly hurt it also rests in the Overworld. Since 1.6.40-dev it digs three blocks
straight down for that, puts a block above its head, eats and heals in there, and comes up
again on what it dug out. It takes a few steps to a place where the ground is firm. Where it
cannot dig in, it builds walls if it has 16 equal blocks.

`!netheriteprep;` requests upgrade materials including the smithing upgrade
template. It distinguishes Nether debris collection from Overworld preparation;
unsupported template acquisition and applying smithing upgrades remain manual.
Netherite is optional for beating the game.

### Portal and recovery commands (1.6.7 experimental)

| Command | Behavior |
| --- | --- |
| `!progress;` | Show next resource steps using the current dimension |
| `!resume;` | Retry the retained paused preparation goal |
| `!hunt blaze_rod 6;` | Obtain a total of six rods from supported nearby actors |
| `!hunt ender_pearl 12;` | Obtain a total of twelve pearls; other supported drops include feather, leather, string and bone |
| `!lightnether;` | Ignite a nearby complete ten-obsidian frame using owned flint and steel |
| `!enternether;` | Ignite if needed and attempt to enter a nearby Nether portal |
| `!returnoverworld;` | Return through the Nether portal you came by, from any distance as long as the bot has seen you use it, otherwise through a nearby one |
| `!stronghold;` | Find the End portal with Eyes of Ender, dig to it and open it |
| `!beatgame;` or `!zerar;` | The whole game: `!endprep;`, `!stronghold;`, `!enterend;` and `!dragon exit;` |
| `!strongeye;` | Observe one manually thrown Eye of Ender for a stronghold bearing |
| `!strongeye auto;` | Turn toward clear sky and throw once from dry ground while holding an eye; keep twelve eyes in reserve |
| `!strongeye go;` | Walk toward the saved estimated area without digging or building |
| `!strongeye next;` | Walk sideways to a second survey spot after one usable bearing |
| `!endring;` | Survey loaded blocks for a complete End portal ring, without moving or digging |
| `!activateend;` | Fill a nearby complete stronghold portal ring using owned eyes |
| `!enterend;` | Activate if needed, then attempt entry |
| `!dragon;` | In the End: destroy crystals, fight the dragon and stay there |
| `!dragon exit;` | The same, then leave through the exit portal to the credits |
| `!endscout;` | Report nearby loaded dragon and crystal observations once in the End; no combat |
| `!endaim;` | Turn toward a clear crystal at 8 to 30 blocks; no shooting |
| `!endaim bow;` | Aim along an approximate full-draw arrow arc; no shots or verified impacts |
| `!endexit;` | Look for a nearby active exit portal; does not enter or infer a kill |
| `!endexit enter;` | Take one safe adjacent step into an observed exit and check for the Overworld; never dismiss credits |

Commands require an idle bot and live inventory access. Supply goals use portal
steps internally and recover portable workstations before leaving. A missing
Nether frame is built like a small `!build`, within about seven blocks of the
player and where it takes the least work: ten obsidian, cobblestone for the four
corners and some more to climb on. The bot digs away earth, rock and leaves that are
in the way, but keeps clear of water and lava and does not dig up planks, bricks,
glass, chests and the like. After three failed attempts at the frame it pauses.
Protect the world yourself before testing experimental terrain changes.

A portal you have just come out of works again only after you leave it once. The
bot steps out and in again by itself.

Transitions are accepted only after the observed dimension changes to the
expected destination. End activation requires a complete twelve-frame ring and
nine actual portal blocks; issued input alone is not completion. Portal locations
are retained in memory during the current world session, not across restarts.
Arriving in the Nether without a known or nearby portal may need manual travel.
The experimental `!strongeye;` survey records a manually thrown eye. Close the panel and stand still for the throw. Capture a second eye at least 32 blocks to the side for an approximate X/Z; confirm it manually. `!strongeye reset;` clears the bearings. The opt-in `auto` command queues one throw for up to 20 seconds and does not retry. It will not throw if an eye is already nearby. `go` uses the last estimate to walk to within 12 blocks on both horizontal axes. Neither command confirms the room; `!stronghold;` does all of this by itself. The bot does not fight the dragon.

## 6. Inventory, equipment and workstations

Development builds attempt to move useful owned items from the main inventory
to the hotbar, store weaker/spare hotbar items when necessary, equip acquired
armor pieces and replace broken tools while retaining a preparation goal.
A sent native transfer is not considered proof: inventory/equipment observations
must confirm the result. These interactions still need real-device testing.

For example, `!mine diamond 1;` searches for regular or deepslate diamond ore
and tracks diamonds collected. A generic `wood_log` search includes Nether wood
and stripped logs. A specific `spruce_log` request searches for that exact log.

The bot checks all 36 slots for room to collect a tracked mining or hunting drop.
Since 1.6.48-dev it never stops to throw things away while it mines or walks to a goal: a full
bag just takes nothing more. It empties the bag, thoroughly, in these places only:

- **in the Nether**, into lava, on the way to the blazes for example;
- **on the surface while hunting**, into lava or water nearby, otherwise on open ground;
- **at the lava where it makes obsidian**, before it pours water there.

There it starts when at least four slots can be freed, or one if five or fewer are free, and
throws away, in this order:

1. spider eyes, poisonous potatoes, rotten flesh once there are eight meals, andesite, diorite, granite, tuff,
   calcite, dripstone and basalt, also when you had them before;
2. flowers, seeds, saplings, leaves, wool, leather, bones, gunpowder, raw copper, sand,
   gravel and the like, and wooden or stone tools next to a better one;
3. surplus stone, dirt and netherrack;
4. raw meat, only when the bag is full.

What you owned of 2 and 4 when the task began stays. Only when the bag is full and the
task would stand still does it also throw away your own junk of 2, and as a last resort
one stack of building blocks from the hotbar. Whatever the task needs stays. **Put wool,
saplings or granite that you want to keep in a chest first.**
It verifies the selected stack and keeps at least 128 building
blocks in total. Supply goals also protect the cobblestone scaffold reserve.

**When something has no slot at all.** On the way a full bag does not matter. Only when the ore is
within reach and has no slot, or what is being made has none, does it go up to the surface, empty the
whole bag there and return to the task, at most once in five minutes. Where there is no way up (the
End, a stronghold), or with `!set carryOn false;`, it throws one stack on the spot, and stops with a
message if that keeps coming back.

**It cannot go on for ever.** Four throws in a row that free nothing, or half of what it threw on the
ground coming back, and it throws nothing more on purpose for five minutes and goes on with the bag as it is.
Lava and water are used up to 15 blocks away, never from right next to lava. `!set dumpInLiquid false;`
turns that off, `!set tidyInventory false;` the emptying on its own account. It throws whole stacks with
Ctrl+Q, or one at a time where that does not work; `!set dropStacks false;` turns Ctrl+Q off.

When it cannot free space, it waits and checks again after you free a slot.
Use `!discardstone off;` to disable all automatic disposal. Merging remains available.
Replacing worn armor still requires space for the old piece.

Crafting tables and furnaces are reused and recovered where supported. Furnace
recovery drains its contents before mining it; breaking a furnace needs a suitable
pickaxe. Do not assume a placed station is already back in the inventory until
pickup is verified. Native furnace actions require a safe observed callback;
missing context causes bounded reopen attempts and then a pause.
A furnace that holds other items is left alone, and so is a table or furnace that
cannot be reached; the bot places another one. It leaves the furnace screen when a
monster comes close and goes on smelting afterwards.

## 7. Pauses and troubleshooting

| Symptom / message | Meaning and next step |
| --- | --- |
| `supply paused ...` | The parent goal is retained but a prerequisite/action failed. Read `!uistatus;` and record the failure before restarting. |
| `native recipe not observed` | The native recipe entry was not observed. Confirm the installed game/mod version and collect diagnostics. |
| `no safe native furnace context` | The furnace callback/context was not confirmed; the bot does not force an unsafe transfer. |
| `no empty inventory slot` | The requested rearrangement cannot safely store an item. Free a main-inventory slot manually. |
| `native transfer ... not observed` | A transfer was not confirmed in the expected collection. Do not assume the item moved. |
| Repeated blocked food routes | Record the coordinates, nearby hazards, available tools/blocks and the latest route failure. |
| HUD says `idle` during unfinished preparation | Report the exact preceding subtask and version. This differs from a completed preparation goal or an explicit pause. |
| The bot walks up to a block and only stands there | LeviLauncher 1.7.3 and later ignore the bot's button while their own Pojav Controls are off. 1.6.32-dev turns that input on by itself; with an older version, turn on Pojav Controls in the launcher's mods. |
| `Stopped: the game does not receive the bot's button` | Turn on Pojav Controls in LeviLauncher's mods and repeat the command. Report the line with `input=` below the message. |
| The touch buttons disappear while the bot works | Expected on current launchers; they return about two seconds after the last press. STOP and the mod panel stay available. |
| `Obsidian paused` | The message says what is missing. Go near lava or water, or fill the bucket by hand, and use `!resume;`. |
| `the bucket stayed empty at the lava` | The game took the touch for something else, or never got it. It tries other places; please report this line if it comes again and again. |
| `Hunt paused: nothing gained for a long time` | There is no suitable animal or monster nearby. Walk to another area and use `!resume;`. |
| A command has no effect | Check syntax, clear repeated text, stop a conflicting task and close the mod panel. |

In development builds, persistent events are written to
`data/diagnostics/events.jsonl` below the mod's own directory and to Android
logcat under the `LeviClef` tag. The launcher determines the actual root path;
there is no single universal Downloads path for these logs. Events rotate at
1 MiB and retain one previous file. See [TESTING.md](TESTING.md).

## 8. Report a useful bug

Include the Minecraft version, LeviLauncher version, HUD mod version, starting
command, expected result, actual result, last failure text and whether you
intervened manually. Add a short screenshot/video or relevant log excerpt when
possible. For movement failures, describe the ceiling, floor, water/lava and the
available building blocks. Do not upload game APKs, proprietary libraries,
account credentials or unrelated personal logs.

### Hunting since 1.6.33-dev

`!food`, `!hunt` and the preparations look for animals or monsters within 32 blocks.
With none in sight the bot keeps walking in one direction and looks around on the
way, also up and out of a cave. It walks with the same routes as `goto`: it may dig,
place blocks and swim. An animal it cannot get at is left alone for two minutes.
After a long time without any gain the hunt pauses.


### The Nether since 1.6.34-dev

In the Nether, `!endprep;` and `!hunt blaze_rod 6;` look for a fortress. Since
1.6.43-dev the bot goes by the way the game lays out the Nether: every square of 480 by 480
blocks has either a fortress or a bastion. It remembers which ground it has seen, walks to
where a fortress is most likely to come into sight, and leaves out the rest of a square as
soon as it sees a bastion there ("a bastion at X Z, so no fortress in this part"). It goes on
up to 1600 blocks from where the search began; the nearest fortress can well be 400 to 800
blocks away. What it has seen is remembered until you leave the world. The bot recognizes the dark bricks and
spawners in the loaded blocks, walks there, digs its way in and bridges chasms with
its own blocks. For blaze rods it builds a small shelter of blocks within sight of the
spawner, strikes through the opening and fetches the rods in between. In the open it
runs from more blazes than it can handle.

Bring plenty of blocks, because the shelter and the bridges use them up.
A shield helps a lot. The bot moves both to the hotbar before a hunt.

Hurt, it puts blocks around itself, eats and waits until it has healed. When it is too
hungry to heal and has nothing left to eat, it goes back through the portal for food
first, if a preparation is running; a plain `!hunt` pauses.

The bot remembers its way from the portal and takes the same way back. `!returnoverworld;`
does that as well, also after `!stop;`, until you leave the world.

Fireballs next to a ledge, lava and several blazes at once can still kill it. **Leave
what you do not want to lose at home**, and watch the first hunt.

### Workstation and pickup recovery in 1.6.8-dev

The workstation search can clear disposable grass/fern/snow cover above an
existing safe floor, with normal breaking permissions and bounded attempts.
It checks visibility before walking to an alternative placement position. This
does not permit placement into unknown terrain, fluids or the player's cells.
Missing owned benches and hotbar transfer failures are distinguished from terrain.

If a craft checkpoint was blocked and you manually acquire the required tool,
the live inventory can complete that checkpoint before another support search.
A nearby crafting table supplied during a failed table task can restart that
checkpoint. The associated station is recorded for recovery before later travel;
station records survive task pauses, but clear when leaving the world/dimension.
A paused root also resumes when its remembered required item is subsequently
verified in inventory. An explicit `!stop;` still cancels the root. Use `!resume;`
for other retained pauses.

A native craft with no observed gain gets one fresh-screen retry only if the
entire owned stock is unchanged and an inventory slot is free. Any ingredient
loss or other ambiguous stock change causes a diagnostic pause. The inventory
must still verify the result; this is not a guarantee that every native recipe
will execute successfully. The diagnostic includes the item and before/after
counts.

After mining, the bot walks to the item it sees near the block. The query uses the
existing native actor API and never reads a guessed dropped-stack layout, so an
unrelated drop can be picked up first; only an increase in the requested owned
item confirms the pickup. It gives a drop up on a long way round or after about
20 seconds, and mines the same number again (since 1.6.25-dev). A full inventory
can prevent pickup.


### Exact plank recipes in 1.6.9-dev

Generic `wood_planks` is a planning goal, not a native recipe identity. Before
opening the inventory the bot resolves it to a concrete plank result using an
owned log/stem/wood/hyphae stack. For example, owning three oak planks and thirteen
birch logs selects `birch_planks`, even if the recipe book lists oak first.
Recipe previews are not treated as proof that ingredients are available.

Stripped forms and current named vanilla wood types are recognized. Ambiguous
legacy `log`/`log2` identifiers cause an explicit pause instead of guessing oak.
The owned total still verifies the generic goal after crafting. No new native
hook, UI coordinate action or inventory write was introduced for this fix.


### Resource use and recovery in 1.6.12-dev

Survival preparation no longer crafts or replenishes torches and does not place
them automatically. Old torch settings and `torches on` do not override this.
Explicit diagnostic/manual torch commands remain available when deliberately
requested.

A missing expected item is polled periodically without spending an execution
retry. Portable workstation
records are kept until their removal is observed. Checkpoint completion checks
the requested tool type. Stopping clears pending state even if the HUD was idle.


### Navigation in 1.6.13-dev

A bot starting a jump beside an overhang first moves toward the center of its
takeoff block if that gives it enough room. When part of a route becomes
obstructed, the next search can avoid that specific step. Blocks in the main
inventory are moved to the hotbar when the next step actually requires building.

### Walking and searching since 1.6.38-dev

Over open ground the bot runs in a straight line to the farthest place of its route it
can reach, up and down single steps as well, and works out the way on while it runs. It
still goes from block to block beside drops, lava, water and anything it has to dig or
to place. `!set runStraight false;` brings the old way of walking back.

It looks for ores, logs, obsidian and ancient debris while it is under way and remembers
where they are until you leave the dimension. `mine` compares up to twelve of them and
goes to the one it reaches soonest: an ore in a cave wall before a closer one inside
solid rock. Below ground it looks in larger steps, 24 blocks at a time.

It also digs the next blocks of a tunnel from where it stands, if the arm reaches them,
except below sand and gravel.

### Defense since 1.6.26-dev

Since 1.6.38-dev the bot looks around for monsters on the way as well. In the Overworld it
walks around them, around creepers with the most room, and leaves those behind that it can
outrun. It no longer stops to hide from an archer it can run past, unless it is badly hurt.
In deep water it only hits what is within reach and swims on.

While a task is active the bot turns towards a monster about six blocks away,
hits it as soon as it comes within reach and keeps just outside its reach. It
walks up to skeletons it can see within 14 blocks. On a journey it only stops for
monsters in its way. It never attacks endermen or zombified piglins, nor piglins
while it wears gold armor. It uses the best sword, axe or pickaxe on the hotbar.
After 15 seconds without a blow, or when it cannot reach the monster, it continues the task
and does not defend itself for one second, or longer after several such fights in a
row, up to ten seconds. `!set v21Combat false;` turns the defense off.

Since 1.6.33-dev it runs from a creeper that is about to blow up. When it cannot get
at an archer it hides, or puts blocks in front of itself, and then leaves the ores
near that place alone for three minutes. For a minute after a fight it eats earlier
to heal.
**A skeleton can kill it as long as it has no armor**, so keep an eye on the health bar
during the first half hour.

Since 1.6.44-dev it fights in more ways:

- **Spear.** With a spear on the hotbar it thrusts at monsters 2 to 4 blocks away, which throws
  them back, and takes the sword for those that come closer. `!supply stone_spear 1;` makes one;
  the big supply goals make it along the way, once a crafting table is open anyway. If four
  thrusts in a row move nothing, it goes back to the sword and says so.
  `!set useSpear false;` turns the spear off.
- **It leaves sooner.** Against two monsters at once it runs at 9 of 20 health, against three at 11.
- **Archers.** Unarmed it runs from them. If it is shot at again after hiding, it leaves the area instead of coming out
  and hiding again. When its blows do not get through, it leaves as well.
- **Resting.** Where it can neither dig in nor wall itself in, it goes to a place with
  walls on two or three sides instead of waiting in the open.

Since 1.6.42-dev the bot takes the health from the player's own list of attributes in the
game, the same place that the hearts are drawn from. It says so once after the start:
`Health is read from the game: 20 of 20`. If it says `Health cannot be read here (...)` after a
minute instead, it goes by an estimate, counts a blow only with a monster near, and does not
notice when you die. Please pass on the text in brackets then.

Since 1.6.34-dev the bot looks up its health in the game's list of attributes. `!status;`
shows the number. If it says `not readable here`, the bot goes by an estimate: it
counts the blows it notices. Please report a number that differs from the hearts.

### Swimming in 1.6.27-dev

`goto`, `mine`, `getto` and `follow` routes may cross deep, still water when
walking round takes clearly longer; `explore` does so once four directions have
failed on land. The bot holds jump to keep its head above the water, and can only
climb out onto a bank one block above the surface. It never dives. Since 1.6.44-dev it also crosses
running water, and steps against the current while it digs, places or waits in it. It does not mine, fight or eat while afloat.

If a task ends in deep water, for example because a `goto` target lies in a lake,
the bot swims to the nearest shore. With no shore in sight it stays at the surface
until you use `!stop;`, which hands you the controls. `!set allowSwim false;` keeps
routes out of deep water.

### Building since 1.6.28-dev

`!build` places everything it can reach before it walks, and continues with the
closest cell of the layer. For a part it cannot reach from the ground it looks
straight down, jumps and puts blocks under itself, up to ten high. From up there
it also builds the next layers of the wall, then digs its blocks up again on the
way down and takes them along.

Keep some spare blocks for climbing: dirt is best, because it needs no tool.
Cobblestone, netherrack and similar stone count only with a pickaxe, and wooden
planks are used last. Without any, the build goes on with the rest and then shows
`Build waiting for: 3 dirt to climb on`. `!set buildScaffold false;` keeps the bot
on the ground, as in older versions.

The bot first digs out the whole space of the plan from the top, together with
anything that stands there, so check the place before you start. Only chests,
furnaces and similar blocks are left alone; the plan stays open at that spot. On the way it may
dig earth, stone and leaves around the site, but not cobblestone, sandstone or
terracotta outside of the plan. At the end it compares the building with the plan
and repairs what is missing.

The bot interrupts building to defend itself. It does not open doors, so leave the
door out of the plan if rooms still have to be finished from inside. Stairs, doors
and logs keep the direction the game gives them.

### Automatic meals on Android

The native mod reads the hunger attribute in Bedrock 1.26.60.04_RC3 ARM64.
During eligible active tasks it can select cooked chicken or mutton at 14/20
or below and cooked beef or pork at 12/20 or below, and either one at 17/20 or below
in the minute after a fight. An unknown build or
unavailable reading skips the meal. Only LeviClef needs to be enabled.
Disable the older Auto Food behavior pack if you previously installed it.
