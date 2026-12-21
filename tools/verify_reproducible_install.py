#!/usr/bin/env python3
"""Compare two installed development-package trees byte for byte.

This checks the installed payload (headers, libraries, and CMake package
files), not build-directory logs, PDBs, object caches, or test executables.
It uses only the Python standard library and never executes build commands.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys


def scan_tree(root: Path) -> tuple[dict[str, dict[str, object]], str, int]:
    files: dict[str, dict[str, object]] = {}
    for directory, dirnames, filenames in os.walk(root, followlinks=False):
        dirnames.sort()
        current = Path(directory)
        for name in sorted(dirnames):
            if (current / name).is_symlink():
                raise ValueError(f"symlink is outside the install comparison contract: {current / name}")
        for name in sorted(filenames):
            path = current / name
            if path.is_symlink() or not path.is_file():
                raise ValueError(f"non-regular install entry is unsupported: {path}")
            relative = path.relative_to(root).as_posix()
            if "\n" in relative or "\r" in relative:
                raise ValueError(f"line-breaking path cannot be represented in a sha256 manifest: {path!r}")
            digest = hashlib.sha256()
            size = 0
            with path.open("rb") as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(block)
                    size += len(block)
            files[relative] = {"size": size, "sha256": digest.hexdigest()}
    manifest = "".join(
        f"{record['sha256']}  {relative}\n" for relative, record in sorted(files.items())
    )
    tree_digest = hashlib.sha256(manifest.encode("utf-8")).hexdigest()
    total_bytes = sum(int(record["size"]) for record in files.values())
    return files, tree_digest, total_bytes


def write_manifest(path: Path, files: dict[str, dict[str, object]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        "".join(f"{record['sha256']}  {relative}\n" for relative, record in sorted(files.items())),
        encoding="utf-8",
        newline="\n",
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--left", required=True, type=Path, help="first installed prefix")
    parser.add_argument("--right", required=True, type=Path, help="second installed prefix")
    parser.add_argument("--manifest-dir", type=Path, help="optional directory for left/right .sha256 files and report.json")
    args = parser.parse_args()
    try:
        left_root = args.left.resolve(strict=True)
        right_root = args.right.resolve(strict=True)
        if not left_root.is_dir() or not right_root.is_dir():
            raise ValueError("both comparison roots must be directories")
        left, left_digest, left_bytes = scan_tree(left_root)
        right, right_digest, right_bytes = scan_tree(right_root)
        if not left:
            raise ValueError("install trees must not be empty")
    except (OSError, ValueError) as exc:
        print(f"REPRODUCIBLE_INSTALL_ERROR {exc}", file=sys.stderr)
        return 2

    differences: list[dict[str, object]] = []
    for relative in sorted(set(left) | set(right)):
        if relative not in left:
            differences.append({"path": relative, "kind": "only_right", "right": right[relative]})
        elif relative not in right:
            differences.append({"path": relative, "kind": "only_left", "left": left[relative]})
        elif left[relative] != right[relative]:
            differences.append({"path": relative, "kind": "bytes_differ", "left": left[relative], "right": right[relative]})
    identical = not differences
    result = {
        "schema": "vibra_portable.install-reproducibility.v1",
        "identical": identical,
        "files": len(left),
        "bytes": left_bytes,
        "tree_sha256": left_digest,
        "right_files": len(right),
        "right_bytes": right_bytes,
        "right_tree_sha256": right_digest,
        "left": left,
        "right": right,
        "differences": differences,
    }
    if args.manifest_dir:
        try:
            write_manifest(args.manifest_dir / "left.sha256", left)
            write_manifest(args.manifest_dir / "right.sha256", right)
            (args.manifest_dir / "report.json").write_text(
                json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n"
            )
        except OSError as exc:
            print(f"REPRODUCIBLE_INSTALL_ERROR {exc}", file=sys.stderr)
            return 2
    if identical:
        print(
            "REPRODUCIBLE_INSTALL_TREES_IDENTICAL "
            f"files={len(left)} bytes={left_bytes} tree_sha256={left_digest}"
        )
        return 0
    print(
        "REPRODUCIBLE_INSTALL_TREES_DIFFER "
        f"left_files={len(left)} right_files={len(right)} differences={len(differences)}"
    )
    for item in differences:
        print(f"DIFF {item['kind']} {item['path']}")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
