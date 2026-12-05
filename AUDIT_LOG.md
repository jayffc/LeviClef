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
