#!/usr/bin/env python3
"""Package LeviBatone into a LeviLauncher .levipack (zip: manifest.json + entry .so + assets)."""
import argparse
import json
import re
import sys
import os
import struct
import tempfile
import zipfile
from pathlib import Path

VALUE_PATTERN = re.compile(r'^\s*inline\s+constexpr\s+std::string_view\s+(Name|Author|Description|Version)\s*=\s*"((?:\\.|[^"\\])*)";\s*$')
REQUIRED_VALUES = ("Name", "Author", "Description", "Version")


def parse_version(path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        match = VALUE_PATTERN.match(line)
        if match:
            values[match.group(1)] = json.loads('"' + match.group(2) + '"')
    missing = [name for name in REQUIRED_VALUES if not values.get(name)]
    if missing:
        raise ValueError("Missing version metadata: " + ", ".join(missing))
    return values


def build_manifest(values: dict[str, str]) -> dict[str, object]:
    return {
        "type": "preload-native",
        "name": values["Name"],
        "author": values["Author"],
        "description": values["Description"],
        "version": values["Version"],
        "entry": "liblevibatone.so",
        "icon": "icon.png",
        "overwrite_files": ["icon.png", "resources/minecraft.ttf"],
        "overwrite_folders": [],
    }


def validate_library(path: Path) -> None:
    with path.open("rb") as source:
        header = source.read(64)
    if len(header) < 64 or header[:6] != b"\x7fELF\x02\x01":
        raise ValueError("Expected a little-endian ELF64 Android library")
    kind, machine = struct.unpack_from("<HH", header, 16)
    if kind != 3 or machine != 183:
        raise ValueError("Expected an AArch64 shared library (ET_DYN)")


def write_package(library: Path, icon: Path, font: Path, version_header: Path, output: Path) -> None:
    if not library.is_file():
        raise FileNotFoundError(f"Library not found: {library}")
    if not icon.is_file():
        raise FileNotFoundError(f"Icon not found: {icon}")
    if not font.is_file():
        raise FileNotFoundError(f"Font not found: {font}")
    if not version_header.is_file():
        raise FileNotFoundError(f"Version header not found: {version_header}")

    validate_library(library)
    license_root = Path(__file__).resolve().parents[1]
    notices = {"licenses/" + name: license_root / name for name in ("LICENSE", "COPYING.GPLv3", "NOTICE", "CREDITS.md")}
    notices["licenses/BedrockTools-MIT.txt"] = license_root / "third_party/bedrocktools/LICENSE"
    notices["licenses/AltoClef-MIT.txt"] = license_root / "third_party/altoclef/LICENSE"
    for notice in notices.values():
        if not notice.is_file():
            raise FileNotFoundError(f"License notice not found: {notice}")
    manifest = build_manifest(parse_version(version_header))
    output.parent.mkdir(parents=True, exist_ok=True)
    manifest_bytes = (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    # Verify a temporary archive first. A failed build must not destroy the last
    # importable package already present at the output path.
    handle, temporary = tempfile.mkstemp(prefix=output.name+".", suffix=".tmp", dir=output.parent)
    os.close(handle)
    temporary = Path(temporary)
    try:
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            archive.writestr("manifest.json", manifest_bytes)
            archive.write(library, "liblevibatone.so")
            archive.write(icon, "icon.png")
            archive.write(font, "resources/minecraft.ttf")
            for name, source in notices.items():
                archive.write(source, name)
        with zipfile.ZipFile(temporary, "r") as archive:
            expected = {"manifest.json", "liblevibatone.so", "icon.png", "resources/minecraft.ttf"} | set(notices)
            if set(archive.namelist()) != expected or archive.testzip() is not None:
                raise RuntimeError("Package content verification failed")
            if json.loads(archive.read("manifest.json")) != manifest:
                raise RuntimeError("Manifest verification failed")
        os.replace(temporary, output)
    finally:
        temporary.unlink(missing_ok=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--icon", required=True, type=Path)
    parser.add_argument("--font", required=True, type=Path)
    parser.add_argument("--version-header", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        write_package(args.library, args.icon, args.font, args.version_header, args.output)
    except (OSError, ValueError, RuntimeError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(f"packaged {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
