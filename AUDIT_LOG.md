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
Validation pending for this block.

## Third pass
- Litematic.cpp previously appended into caller output and could retain stale blocks on failure. Parsing now stages a complete result and publishes only on success.
- Invalid regions previously produced silent partial builds. Reject the complete file if any region fails validation.
- Empty decoded results are rejected before dereferencing the first cell.
- Regression coverage reuses an existing output vector and verifies a truncated input clears it.

## Fourth pass
- Settings.cpp: CRLF configuration files retained a carriage return, silently disabling true boolean options and invalidating numeric values. Trim surrounding whitespace consistently for loaded settings, command keys/values and boolean reads.
- Android compilation from preceding parser audit remains to be checked.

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
