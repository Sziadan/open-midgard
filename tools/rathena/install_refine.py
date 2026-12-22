"""Install the optional Open Midgard smiths into an rAthena checkout."""
import argparse
from pathlib import Path
from apply_openmidgard_patches import NPC_PATCHES, classify, patch_dir, run_git_apply


def install(root):
    root = root.resolve()
    path = root / "npc/merchants/refine.txt"
    patch = patch_dir() / NPC_PATCHES["blacksmith"]
    status, detail = classify(root, patch)
    if status != "pending":
        raise SystemExit(detail or "Blacksmith patch already installed")
    backup = path.with_suffix(".txt.pre-open-midgard.bak")
    with backup.open("xb") as stream:
        stream.write(path.read_bytes())
    result = run_git_apply(root, patch, check=False, reverse=False)
    if result.returncode:
        raise SystemExit(result.stderr)
    print(f"Installed seven smiths in {path}. Original saved to {backup}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    install(parser.parse_args().root)
