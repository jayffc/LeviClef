# Contributing to LeviClef

Bug reports, reproducible tests, device feedback and focused pull requests are
welcome. LeviClef is an experimental fork, not a complete AltoClef port.

## Report a problem

Open an issue with the exact Minecraft, LeviLauncher and HUD mod versions, the
command, expected/actual results, last failure text and any manual intervention.
For navigation, include terrain shape, hazards and available tools/building blocks.
Attach relevant JSONL events or a short video if available. Never upload Minecraft
APKs, proprietary game libraries, credentials or unrelated personal information.
See [the user guide](docs/USAGE.md) and [diagnostics](docs/TESTING.md).

## Develop against the current code

The default branch is `leviclef-20261129-232203`. Experimental implementation work
currently lives in `improve/survival-1.6.2-dev` and [PR #1](https://github.com/jayffc/LeviClef/pull/1).
Check the PR before starting related work to avoid duplicating or overwriting fixes.

```bash
git clone https://github.com/jayffc/LeviClef.git
cd LeviClef
git switch improve/survival-1.6.2-dev
git switch -c fix/describe-the-problem
python3 scripts/test_host.py
python3 scripts/build_android.py --ndk /path/to/android-ndk-r28c --fetch-deps
```

Host validation requires Python 3, a C++20 compiler and zlib development headers.
The cross-build requires NDK r28c and Git. Build scripts pin dependency revisions.
Output: `build/android/arm64-v8a/release/LeviBatone.levipack` and `build-info.json`.
The package excludes proprietary game binaries.

## Submit a focused change

1. Describe a concrete failure and the intended resulting behavior.
2. Add a meaningful regression case for changed behavior. Test production modules;
   do not copy/extract implementation functions into a test and validate the copy.
3. Replace only external boundaries such as the engine, preloader, block source
   and clock. Keep address/undefined behavior sanitizers enabled for host tests.
4. For native changes, cross-compile and record ABI/signature evidence. Never
   dispatch mutations from a getter while engine callers retain stack references.
5. Explain what ran on the host, what compiled for Android and what was actually
   confirmed in Minecraft. Do not describe mocked tests or green CI as device proof.
6. Open a pull request against the appropriate implementation branch. Include
   limitations and any manual test still needed. Keep unverified runtime changes
   in a draft rather than presenting them as a stable release.

## Attribution and licensing

Preserve LICENSE, COPYING.GPLv3, NOTICE, CREDITS.md and upstream attribution.
Third-party components retain their licenses. Document new references accurately;
consulting a project is different from executing its tooling or copying its code.
See [repository protection setup](docs/REPOSITORY_SETUP.md) for maintainer guidance.
