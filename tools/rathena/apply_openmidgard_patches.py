#!/usr/bin/env python3
"""Apply the OpenMidgard source patches to an rAthena tree.

The core patches were taken from rAthena commit b8a07a165e807fe9e250c31696ea586ed776c706
(2026-03-09). A newer tree still applies when the surrounding lines are unchanged.
The rAthena directory does not have to be a git clone. Git itself is required,
because the script uses git apply.

Examples:
  python tools/rathena/apply_openmidgard_patches.py C:/src/rathena
  python tools/rathena/apply_openmidgard_patches.py C:/src/rathena --check
  python tools/rathena/apply_openmidgard_patches.py C:/src/rathena --reverse
  python tools/rathena/apply_openmidgard_patches.py C:/src/rathena --only blacksmith stylist
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

BASE_COMMIT = "b8a07a165e807fe9e250c31696ea586ed776c706"
BASE_WHEN = "2026-03-09"

PATCHES = (
    "01-packet-version.patch",
    "02-sakexe-packet-db.patch",
    "03-legacy-character-info.patch",
    "04-character-info-serializer.patch",
    "05-block-character.patch",
    "06-map-client-packets.patch",
    "07-multi-hit-miss.patch",
    "08-homunculus-property-packet.patch",
    "09-homunculus-menu.patch",
)


OPTIONAL_PATCHES = {
    "blacksmith": "optional/10-blacksmith.patch",
    "stylist": "optional/11-stylist.patch",
    "buff-timers": "optional/12-buff-timers.patch",
}


def patch_dir() -> Path:
    return Path(__file__).resolve().parent / "patches"


def run_git_apply(root: Path, patch: Path, *, check: bool, reverse: bool) -> subprocess.CompletedProcess[str]:
    command = ["git"]
    if patch.parent.name == "optional":
        # A Windows checkout or an extracted archive can use either EOL.
        # Avoid rewriting every untouched line according to global Git config.
        header = patch.read_bytes().splitlines()[1]
        if not header.startswith(b"--- a/"):
            raise ValueError(f"Expected a unified diff in {patch}")
        target = root / header[6:].decode("ascii")
        crlf = target.is_file() and b"\r\n" in target.read_bytes()
        command.extend(["-c", "core.autocrlf=" + ("true" if crlf else "false"),
                        "-c", "core.eol=" + ("crlf" if crlf else "lf")])
    command.extend(["apply", "--whitespace=nowarn"])
    if check:
        command.append("--check")
    if reverse:
        command.append("--reverse")
    command.append(str(patch))
    # An extracted rAthena directory can itself live inside another repo.
    # Otherwise git apply silently skips paths outside that repo's prefix.
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(root.parent))
    return subprocess.run(command, cwd=root, capture_output=True, text=True, env=env)


def classify(root: Path, patch: Path) -> tuple[str, str]:
    forward = run_git_apply(root, patch, check=True, reverse=False)
    if forward.returncode == 0:
        return "pending", ""
    reverse = run_git_apply(root, patch, check=True, reverse=True)
    if reverse.returncode == 0:
        return "applied", ""
    detail = (forward.stderr or forward.stdout or "patch does not match").strip()
    return "conflict", detail


def describe_base(root: Path) -> None:
    print(f"Patches were made against rAthena {BASE_COMMIT[:12]} ({BASE_WHEN}).")
    if not (root / ".git").exists():
        print("This directory is not a git clone, so that revision was not checked.")
        return
    found = subprocess.run(
        ["git", "cat-file", "-e", f"{BASE_COMMIT}^{{commit}}"],
        cwd=root,
        capture_output=True,
        text=True,
    )
    if found.returncode == 0:
        print("That revision is in this clone.")
    else:
        print("That revision is not in this clone. Apply still works when the surrounding lines match.")


def require_tree(root: Path, patches: tuple[str, ...]) -> Path:
    root = root.resolve()
    if not (root / "src" / "map" / "clif.cpp").is_file() or not (root / "src" / "custom" / "defines_pre.hpp").is_file():
        raise SystemExit(f"{root} does not look like an rAthena source root.")
    if shutil.which("git") is None:
        raise SystemExit("git was not found on PATH. Install Git and run this again.")
    missing = [name for name in patches if not (patch_dir() / name).is_file()]
    if missing:
        raise SystemExit("Missing patch files: " + ", ".join(missing))
    return root


def main() -> int:
    parser = argparse.ArgumentParser(description="Apply the OpenMidgard rAthena source patches.")
    parser.add_argument("rathena_root", type=Path, help="Path to the rAthena source root")
    parser.add_argument("--only", nargs="+", choices=OPTIONAL_PATCHES,
                        help="Process only the selected optional patches, skipping the core patches")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="Report what would change, and do not write files")
    mode.add_argument("--reverse", action="store_true", help="Remove patches that are already applied")
    args = parser.parse_args()

    patches = PATCHES if not args.only else tuple(OPTIONAL_PATCHES[key] for key in dict.fromkeys(args.only))
    root = require_tree(args.rathena_root, patches)
    if not args.only:
        describe_base(root)
    print(f"Target: {root}")

    states: list[tuple[str, str, str]] = []
    for name in patches:
        status, detail = classify(root, patch_dir() / name)
        states.append((name, status, detail))
        print(f"{name}: {status}")
        if detail:
            for line in detail.splitlines():
                print(f"  {line}")

    conflicts = [name for name, status, _ in states if status == "conflict"]
    if conflicts:
        print("Stopped without changing files. Resolve the mismatches above and run again.")
        return 1

    if args.check:
        pending = sum(status == "pending" for _, status, _ in states)
        applied = sum(status == "applied" for _, status, _ in states)
        print(f"Check passed. {pending} can be applied, {applied} already present.")
        return 0

    if args.reverse:
        changed = 0
        for name, status, _ in states:
            if status != "applied":
                continue
            result = run_git_apply(root, patch_dir() / name, check=False, reverse=True)
            if result.returncode != 0:
                print((result.stderr or result.stdout).strip())
                print(f"Reverse failed on {name}. Earlier patches in this run may already have been removed.")
                return 1
            changed += 1
            print(f"Removed {name}")
        if changed == 0:
            print("No changes. None of the patches were present.")
        else:
            print(f"Removed {changed} patches.")
        return 0

    changed = 0
    for name, status, _ in states:
        if status != "pending":
            continue
        result = run_git_apply(root, patch_dir() / name, check=False, reverse=False)
        if result.returncode != 0:
            print((result.stderr or result.stdout).strip())
            print(f"Apply failed on {name}. Earlier patches in this run may already have been written.")
            return 1
        changed += 1
        print(f"Applied {name}")
    if changed == 0:
        print("No changes. Every patch is already present.")
    else:
        print(f"Applied {changed} patches.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
