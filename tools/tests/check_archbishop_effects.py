"""Offline Windows render check. Pass the built exe followed by game directories."""

import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile


SKILLS = (2038, 2040, 2041, 2042, 2043, 2045, 2046, 2047, 2048,
          2050, 2051, 2052, 2053, 2054, 2057, 2515, 5011)
CAST_AND_STATUSES = (12038, 350, 472, 716)


def render(exe, assets, folder, skill):
    output = folder / f"{skill}.bmp"
    env = dict(os.environ, OPEN_MIDGARD_DATA_DIR=str(folder),
               RO_HEAL_PREVIEW_ASSETS=str(assets), RO_HEAL_PREVIEW_PLAYER="1",
               RO_HEAL_PREVIEW_SKILL_METADATA="1", RO_HEAL_PREVIEW_SKILL_EFFECT=str(skill),
               RO_HEAL_PREVIEW_OUT=str(output))
    with subprocess.Popen([str(exe)], env=env) as process:
        try:
            code = process.wait(timeout=60)
        except subprocess.TimeoutExpired:
            process.kill()
            raise
        if code:
            raise RuntimeError(f"{assets} skill {skill} exited with {code}")
    log = assets / "log" / f"debug_midgard_{process.pid}.log"
    text = log.read_text(errors="replace").rpartition("x64 milestone build:")[2]
    if skill == 2515 and text.count(r"[SkillWave] name='effect\priest_suffragium.wav'") != 1:
        raise RuntimeError(f"Expected one Secrament sound, see {log}")
    results = re.findall(r"\[ArchPreview\] skill=(\d+) ok=(\d+) modern=(\d+) total=(\d+)",
                         text)
    if not results or results[-1][:2] != (str(skill), "1"):
        raise RuntimeError(f"Packet or cleanup failure for {skill}, see {log}")
    if skill != 9999 and int(results[-1][3]) == 0:
        raise RuntimeError(f"No attached effect for {skill}, see {log}")
    bmp = output.read_bytes()
    return bmp[struct.unpack_from("<I", bmp, 10)[0]:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    parser.add_argument("assets", type=Path, nargs="+")
    args = parser.parse_args()
    for assets in args.assets:
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "open-midgard.ini").write_text(
                "[Graphics]\nWidth=800\nHeight=600\nWindowMode=0\n[Renderer]\nBackend=3\n")
            baseline = render(args.client.resolve(), assets.resolve(), folder, 9999)
            for skill in SKILLS + CAST_AND_STATUSES:
                pixels = render(args.client.resolve(), assets.resolve(), folder, skill)
                if len(pixels) != len(baseline) or pixels == baseline:
                    raise RuntimeError(f"{assets} skill {skill} failed visibility check")
            print(f"{assets} passed 17 skill results, Judex cast and three aura checks", flush=True)


if __name__ == "__main__":
    main()
