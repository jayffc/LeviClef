# LeviClef

Experimental Minecraft Bedrock survival automation for **Android arm64**, loaded
through **LeviLauncher**. Maintained by [@jayffc](https://github.com/jayffc), based
on [LeviBatone](https://github.com/sang765/levibatone), with task-planning inspiration
from [AltoClef](https://github.com/gaucho-matrero/altoclef).

LeviClef works toward resource and equipment goals: it plans dependencies, mines,
crafts, uses workstations and verifies inventory changes. **It does not currently
beat Minecraft automatically.**

## Start here

- [Installation, commands and examples](docs/USAGE.md)
- [Testing, diagnostics and known limitations](docs/TESTING.md)
- [Contributing](CONTRIBUTING.md)
- [Repository protection setup](docs/REPOSITORY_SETUP.md)
- [Credits](CREDITS.md) · [Original documentation](README.upstream.md)

## Compatibility and development status

| Item | Current target / status |
| --- | --- |
| Game | Minecraft Bedrock **1.26.60**, Android **arm64-v8a** |
| Loader | LeviLauncher with its compatible native mod runtime |
| Default branch | `leviclef-20261129-232203`; earlier V40-based code |
| Experimental development | `improve/survival-1.6.2-dev`; latest package version **1.6.39-dev** |
| Development review | [Pull request #1](https://github.com/jayffc/LeviClef/pull/1) |
| Validation | Host tests and Android cross-compilation; game validation remains necessary |

The development branch name is historical; check the version shown in the HUD,
not the branch name, to identify an installed build. Native signatures and memory
layouts are game-version-specific. Other game versions and architectures are not
verified. Samsung DeX is optional.

Features described as **development** below refer to the development branch and
are not automatically present in the default branch. A successful build is not a
claim that every interaction has passed a real Minecraft test.

## Install without compiling on your phone

1. Obtain a `.levipack` from a trusted project build. For development builds, open
   [Actions](https://github.com/jayffc/LeviClef/actions), select a successful
   **Validate and build** run for the development branch, and download its
   `LeviClef-dev-<commit>` artifact. If no successful run/artifact exists, there is
   no downloadable CI package from that run. Fork owners may need to enable Actions.
2. Extract the artifact ZIP. Import **`LeviBatone.levipack`**, not the ZIP or `.so`.
3. Close Minecraft, import the package in LeviLauncher's mod manager and enable it.
4. Keep only one LeviBatone/LeviClef implementation enabled. Start a test world.
5. Open the mod panel and check the HUD version. The inherited panel/package name
   can still say **LeviBatone**.

The original package identity is retained for compatibility. Downloading the
repository's source ZIP does not produce an installable mod.

## First commands

Enter **one command at a time** in the mod panel's **Command** field. Start with
`!` and end with `;`, then close the panel so the game can receive input.

```text
!invauto on;
```

Once that command succeeds, try a small crafting goal:

```text
!craft wood_planks 4;
```

To begin survival preparation:

```text
!netherprep;
```

Use **STOP** or `!stop;` to cancel. Before starting a different goal, stop the current
one. To submit the same command again, clear the field before typing it again;
unchanged consecutive field values can be ignored.

| Command | Purpose |
| --- | --- |
| `!stop;` | Cancel the current task, including a retained paused supply goal |
| `!inventory 1;` | Read inventory page 1; pages 1–8 cover the 36 slots |
| `!count iron_ingot;` | Read the owned inventory count |
| `!craft stone_pickaxe 1;` | Plan resources and craft toward one stone pickaxe |
| `!smelt iron_ingot 3;` | Plan ingredients, furnace and coal for three iron ingots |
| `!mine coal_ore 8;` | Request direct mining of eight coal ore blocks |
| `!food 16;` | Work toward a reserve of 16 cooked meat items |
| `!netherprep;` | Gather the currently supported Nether preparation supplies |
| `!endprep;` | Gather the currently supported End preparation supplies |
| `!netheriteprep;` | Gather upgrade materials; applying the smithing upgrade is manual |
| `!torches off;` | Automatic lighting is disabled in current development builds |
| `!uistatus;` | Show native UI diagnostics and the latest interface failure |

Craft/smelt/supply goals use a desired **total owned quantity**, not an additional
stack. Direct `mine` counts blocks, which may drop a different quantity of items.
Use item IDs such as `iron_ingot`, not translated display names.

## What development builds attempt to automate

- Dependency planning for tools, crafting tables, furnaces, food and preparation
  supplies; reuse and recovery of portable workstations.
- Native crafting and furnace transfers, verified against observed slots and
  inventory gains rather than treating an input event as success.
- Hotbar rearrangement using owned inventory items, tool replacement and early
  equipment transfer attempts. A full hotbar requires free main-inventory space.
- Wood collection in batches; survival goals no longer request or place torches.
- Routes that dig, place blocks and swim, for hunting as well as for travelling.
- Building a Nether portal, making the obsidian from lava and water, lighting it and
  going through.
- Defense against nearby monsters during active tasks, without hitting endermen
  or zombified piglins.

These are implementation goals with local regression coverage, **not guarantees
of successful survival**. See [the detailed guide](docs/USAGE.md) for prerequisites
and [validation evidence](docs/TESTING.md) for what was actually checked.

Development 1.6.7 adds dimension-aware End preparation, bounded Nether portal
construction/activation/travel, hunting supported loot and nearby End portal
activation. These additions have local tests and an Android cross-build, but
have not yet been verified in Minecraft on a device. Locating fortresses and
strongholds and the Ender Dragon fight are automated in the simulated game only.
Unsupported item acquisition and applying smithing upgrades still require manual work. Native automatic meals use the local hunger attribute on supported Android builds.

## Build and contribute

The following commands belong to the **development branch**:

```bash
git clone https://github.com/jayffc/LeviClef.git
cd LeviClef
git switch improve/survival-1.6.2-dev
python3 scripts/test_host.py
python3 scripts/build_android.py --ndk /path/to/android-ndk-r28c --fetch-deps
```

Host tests require Python 3, a C++20 compiler and zlib development headers. The
Android build requires NDK r28c and Git; dependency revisions are pinned by the
build script. See [CONTRIBUTING.md](CONTRIBUTING.md) for bug reports, pull requests
and the rules for testing native changes.

## License and attribution

The base is licensed under **LGPL-3.0**; preserve [LICENSE](LICENSE),
[COPYING.GPLv3](COPYING.GPLv3), [NOTICE](NOTICE) and [CREDITS.md](CREDITS.md).
Third-party components retain their own licenses. References and inspiration do
not imply endorsement or authorship of the original projects. Development is
AI-assisted, with device feedback from the maintainer. Do not upload Minecraft
APKs or proprietary game libraries to this repository.
