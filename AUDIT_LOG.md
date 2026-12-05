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
