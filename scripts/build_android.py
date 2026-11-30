#!/usr/bin/env python3
"""Build the actual arm64 mod with the Android NDK; no phone/Termux required."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
DEPS = {
    'preloader': ('https://github.com/LiteLDev/preloader-android.git', 'cc08b40a31471d3e2dedb267f5f17b28da2b0604'),
    'fmt': ('https://github.com/fmtlib/fmt.git', '40626af88bd7df9a5fb80be7b25ac85b122d6c21'),
    'entt': ('https://github.com/skypjack/entt.git', '1dcd7aab6548786f7672ff578639188bd2f0d837'),
}

def run(args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, text=True, **kwargs)

def captured(args):
    return run(args, capture_output=True).stdout.strip()

def dependencies(directory, fetch):
    for name, (url, commit) in DEPS.items():
        target = directory/name
        if not (target/'.git').exists():
            if not fetch:
                raise RuntimeError(f'Missing {target}; pass --fetch-deps to fetch pinned dependencies')
            target.mkdir(parents=True, exist_ok=True)
            run(['git', 'init', target], capture_output=True)
            run(['git', '-C', target, 'remote', 'add', 'origin', url])
            run(['git', '-C', target, 'fetch', '--depth', '1', 'origin', commit])
            run(['git', '-C', target, 'checkout', '--detach', 'FETCH_HEAD'])
        actual = captured(['git', '-C', target, 'rev-parse', 'HEAD'])
        if actual != commit:
            raise RuntimeError(f'{target} is {actual}; expected pinned revision {commit}')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ndk', type=Path, default=os.environ.get('ANDROID_NDK_HOME') or os.environ.get('ANDROID_NDK_ROOT'))
    parser.add_argument('--deps-dir', type=Path, default=ROOT/'.cache/build-deps')
    parser.add_argument('--fetch-deps', action='store_true')
    parser.add_argument('--output', type=Path, default=ROOT/'build/android/arm64-v8a/release')
    parser.add_argument('--jobs', type=int, default=2)
    args = parser.parse_args()
    if not args.ndk:
        parser.error('--ndk or ANDROID_NDK_HOME is required')
    host = {'Linux': 'linux-x86_64', 'Darwin': 'darwin-x86_64'}.get(platform.system())
    if host is None:
        parser.error('Run this script on Linux/macOS; use build.sh on Termux')
    tools = args.ndk.resolve()/'toolchains/llvm/prebuilt'/host/'bin'
    compiler = tools/'aarch64-linux-android26-clang++'
    if not compiler.is_file():
        parser.error(f'Android compiler not found: {compiler}')
    args.deps_dir = args.deps_dir.resolve()
    args.output = args.output.resolve()
    dependencies(args.deps_dir, args.fetch_deps)
    args.output.mkdir(parents=True, exist_ok=True)
    common = [compiler, '-std=c++20', '-fPIC', '-O2', '-fno-rtti', '-fexceptions',
              '-fvisibility=hidden', '-fvisibility-inlines-hidden', '-ffunction-sections', '-fdata-sections',
              '-DFMT_HEADER_ONLY=1', '-DENTT_PACKED_PAGE=128', '-DENTT_SPARSE_PAGE=2048']
    for include in [ROOT/'include', ROOT/'src', args.deps_dir/'preloader/include',
                    args.deps_dir/'fmt/include', args.deps_dir/'entt/src']:
        common += ['-I', include]
    sources = sorted(p for p in (ROOT/'src').rglob('*.cpp') if not p.name.startswith('test_'))
    def compile_one(source):
        obj = args.output/'objects'/source.relative_to(ROOT/'src').with_suffix('.o')
        obj.parent.mkdir(parents=True, exist_ok=True)
        print(f'Compiling {source.relative_to(ROOT)}', flush=True)
        run(common + ['-c', source, '-o', obj])
        return obj
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        objects = list(pool.map(compile_one, sources))
    # Link against a build-time import stub, never a fake game implementation.
    # Only declared preloader namespace imports are allowed through this stub;
    # --no-undefined still catches unresolved LeviClef/application symbols.
    unresolved = captured([tools/'llvm-nm', '--undefined-only', '-j', *objects]).splitlines()
    imports = sorted({s.strip() for s in unresolved if s.startswith(('_ZN2pl', '_ZNK2pl', '_ZN2ll', '_ZNK2ll'))})
    if not imports:
        raise RuntimeError('No preloader imports found; inspect the build configuration')
    stub_source = args.output/'preloader-imports.S'
    stub_source.write_text('.text\n' + ''.join(f'.global {s}\n.type {s}, %function\n{s}:\n brk #0\n' for s in imports))
    stub = args.output/'libpreloader.so'
    run([compiler, '-shared', '-fPIC', '-Wl,-soname,libpreloader.so', stub_source, '-o', stub])
    library = args.output/'liblevibatone.so'
    run([compiler, '-shared', *objects, '-L', args.output, '-Wl,--no-as-needed', '-lpreloader',
         '-Wl,--as-needed', '-llog', '-lz', '-ldl', '-landroid', '-Wl,--no-undefined',
         '-Wl,--gc-sections', '-Wl,-z,max-page-size=16384', '-Wl,-soname,liblevibatone.so', '-o', library])
    header = captured([tools/'llvm-readelf', '-h', library])
    if 'AArch64' not in header:
        raise RuntimeError('Built library is not arm64')
    dynamic = captured([tools/'llvm-readelf', '-d', library])
    if '[libpreloader.so]' not in dynamic:
        raise RuntimeError('Missing runtime dependency on the real preloader')
    run([sys.executable, ROOT/'scripts/package_levipack.py', '--library', library,
         '--icon', ROOT/'assets/levibatone.png', '--font', ROOT/'resources/minecraft.ttf',
         '--version-header', ROOT/'include/levibatone/Version.hpp', '--output', args.output/'LeviBatone.levipack'])
    metadata = {
        'target': 'android-arm64-v8a', 'api': 26,
        'compiler': captured([compiler, '--version']).splitlines()[0],
        'dependencies': {name: commit for name, (_, commit) in DEPS.items()},
        'commit': captured(['git', '-C', ROOT, 'rev-parse', 'HEAD']),
        'working_tree_dirty': bool(captured(['git', '-C', ROOT, 'status', '--porcelain'])),
        'library_sha256': hashlib.sha256(library.read_bytes()).hexdigest(),
        'source_count': len(sources), 'preloader_import_count': len(imports),
        'validation': 'Cross-compiled and linked; not a Minecraft runtime test',
    }
    (args.output/'build-info.json').write_text(json.dumps(metadata, indent=2)+'\n')
    print(f'Android build verified: {library}')
    return 0

if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f'error: {error}', file=sys.stderr)
        raise SystemExit(1)
