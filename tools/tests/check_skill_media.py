"""Offline media and ground/impact packet checks for the audited GRF pair."""

import argparse
import csv
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile


def preview(client, assets, folder, skill, **settings):
    output = folder / f"{skill}.bmp"
    env = dict(os.environ, OPEN_MIDGARD_DATA_DIR=str(folder),
               RO_HEAL_PREVIEW_ASSETS=str(assets), RO_HEAL_PREVIEW_PLAYER="1",
               RO_HEAL_PREVIEW_SKILL_METADATA="1", RO_HEAL_PREVIEW_OUT=str(output))
    env.update(settings)
    if skill:
        env["RO_HEAL_PREVIEW_SKILL_EFFECT"] = str(skill)
    else:
        env.update(RO_SKILL_AUDIT_DETAILS="1", RO_CHECK_SKILL_MEDIA="1",
                   RO_HEAL_PREVIEW_STATUS_IDS="1")
    with subprocess.Popen([str(client)], env=env) as process:
        try:
            code = process.wait(timeout=60)
        except subprocess.TimeoutExpired:
            process.kill()
            raise
        log = assets / "log" / f"debug_midgard_{process.pid}.log"
        if code:
            raise RuntimeError(f"Preview exited with {code}, see {log}")
    # Windows reuses PIDs and the logger appends to existing files.
    text = log.read_text(errors="replace").rpartition("x64 milestone build:")[2]
    if not skill:
        return text
    if f"[ArchPreview] skill={skill} ok=1" not in text:
        raise RuntimeError(f"Packet failed for {skill}, see {log}")
    if skill == 2552 and text.count("[SkillFx] decoded") != 1:
        raise RuntimeError(f"Rich's Coin should play once even with both Lua and static mappings, see {log}")
    if skill == 2212 and (text.count("[SkillWave] name='hell_in.wav'") != 1
                          or text.count("[SkillFx] decoded") != 2):
        raise RuntimeError(f"Hell Inferno should play one pair of layers and one sound, see {log}")
    if skill == 2210 and "skill=2210 effect=-1/216" not in text:
        raise RuntimeError(f"Drain Life hit did not launch Blood Drain, see {log}")
    return output.read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("client", "modern", "legacy"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    client = args.client.resolve()
    report = Path(__file__).resolve().parents[1] / "rathena/review/skill-testing/skill-audit.csv"
    with report.open(encoding="utf-8-sig", newline="") as stream:
        ids = [row["ID"] for row in csv.DictReader(stream)]
    if len(set(ids)) != 689 or len(ids) != 689:
        raise RuntimeError("Incomplete audit")
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        (folder / "open-midgard.ini").write_text(
            "[Graphics]\nWidth=800\nHeight=600\nWindowMode=0\n[Renderer]\nBackend=3\n")
        for root, counts in [(args.modern, (473, 726, 314)), (args.legacy, (0, 0, 0))]:
            log = preview(client, root.resolve(), folder, 0)
            totals = re.findall(r"\[MediaAudit\] active=(\d+) clips=(\d+) waves=(\d+) errors=(\d+)", log)
            if not totals or tuple(map(int, totals[-1])) != (*counts, 0):
                raise RuntimeError(f"Unexpected media audit for {root}: {totals}")
            if re.findall(r"\[SkillInventory\] (\d+)\|", log)[-len(ids):] != ids:
                raise RuntimeError(f"Catalogue changed for {root}")
            if root == args.modern:
                for skill, label in [(2042, "Canto Candidus"), (2045, "Praefatio"), (2047, "Lauda Agnus"),
                                     (2048, "Lauda Ramus"), (2237, "Detonator"), (2247, "Camouflage")]:
                    if f"[SkillBubble] id={skill} text='{label} !!'" not in log:
                        raise RuntimeError(f"Incorrect overhead name for {skill}")
            if "[StatusIdPreview] passed=1" not in log:
                raise RuntimeError(f"Status replay failed for {root}")
        root = args.modern.resolve()
        baseline = preview(client, root, folder, 9999, RO_PREVIEW_SAMPLE_MS="125")
        for skill in (2202, 2204, 2211, 2215, 2218, 2022, 2047, 2449, 5213, 5220,
                      5233, 5268, 5291, 5355, 5460, 6005, 2213, 2446):
            delay = {2211: 700, 2213: 650, 5213: 110, 2204: 220}.get(skill, 125)
            env = {"RO_PREVIEW_SAMPLE_MS": str(delay)}
            if skill in (2449, 2213, 2446):
                env["RO_PREVIEW_GROUND_PACKET"] = "1"
            elif skill not in (2047, 5268):
                env["RO_PREVIEW_DAMAGE_PACKET"] = "1"
            pixels = preview(client, root, folder, skill, **env)
            if len(pixels) != len(baseline) or pixels == baseline:
                raise RuntimeError(f"No visible change for skill {skill}")
        # Server-owned field lifecycle, nonzero drain endpoints, paired
        # primary announcements and immediate recasts with damage preserved.
        for skill in (2302, 2464, 2480, 5264, 5446, 5234, 5407, 5460):
            env = {"RO_PREVIEW_SAMPLE_MS": "125"}
            if skill == 2302:
                env["RO_PREVIEW_SERVER_UNIT"] = "1"
            elif skill not in (2464, 2480):
                env["RO_PREVIEW_PAIRED_SKILL"] = "1"
            if preview(client, root, folder, skill, **env) == baseline:
                raise RuntimeError(f"No visible change for skill {skill}")
        fields = {202:2044, 207:2302, 208:2303, 214:2253, 215:2254, 217:2239, 218:2414,
                  219:2418, 230:2482, 231:2485, 261:2567, 266:5216, 267:5217,
                  269:5221, 270:5218, 271:5222, 272:5227, 273:5229, 275:5267, 276:5279,
                  277:5321, 278:5340, 279:5341, 280:5342, 281:5343, 282:5370, 283:5371,
                  284:5372, 293:5445}
        for job, skill in fields.items():
            pixels = preview(client, root, folder, skill, RO_PREVIEW_FIELD_JOB=str(job),
                             RO_PREVIEW_SAMPLE_MS="2150" if job == 202 else "250")
            if pixels == baseline:
                raise RuntimeError(f"No rendered unit {job} for skill {skill}")
            # At 250 ms these three fields have symmetric floor layers. The
            # preview projects the target at screen center. Ignore BMP headers.
            if skill in (5217, 5321, 5445):
                offset = struct.unpack_from("<I", pixels, 10)[0]
                height = abs(struct.unpack_from("<i", pixels, 22)[0])
                stride = (len(pixels) - offset) // height
                rows = [y for y in range(height)
                        if pixels[offset+y*stride:offset+(y+1)*stride]
                        != baseline[offset+y*stride:offset+(y+1)*stride]]
                if not rows or abs((rows[0]+rows[-1]+1-height)/2) > 12:
                    raise RuntimeError(f"Ground effect {skill} is off the target tile")
        # No-damage skill packets, projectiles, and charm-power status packets.
        for skill in (2205, 2207, 2209, 2230, 2259, 2264, 2333, 2350, 2381, 2423,
                      2461, 5404, 1667, 1668, 1669, 1670):
            pixels = preview(client, root, folder, skill, RO_PREVIEW_SAMPLE_MS="125")
            if len(pixels) != len(baseline) or pixels == baseline:
                raise RuntimeError(f"No visible change for kRO effect {skill}")
        # Classic allocator IDs from the modern Lua tables. Include a delayed
        # first visible frame, an overlapping static mapping and ground-only IDs.
        for skill in (2421, 2425, 2552, 2574, 2576, 2577, 2582, 2586, 2590, 2600, 2607, 2610,
                      3006, 3007, 3009, 3019, 3022, 3023, 3024, 3026, 3027, 3029, 5050, 5051, 5053):
            delay = 620 if skill == 3022 else 250 if skill >= 3019 and skill != 3023 else 125
            if preview(client, root, folder, skill, RO_PREVIEW_SAMPLE_MS=str(delay)) == baseline:
                raise RuntimeError(f"No visible change for Lua or native skill {skill}")
        # The charm packet can report zero before the release result. The preview
        # checks for both projectile and impact, then verifies consumption.
        preview(client, root, folder, 3019, RO_PREVIEW_CHARMS="1", RO_PREVIEW_SAMPLE_MS="100")
        # Warlock ground unit, body state, empty cast completion, cast icons
        # and all five independent elemental slots (including refresh/removal).
        for skill in (2210, 2212, 2216, 2201, 2203, 12204, 12206, 363, 364, 365, 366, 367):
            pixels = preview(client, root, folder, skill, RO_PREVIEW_SAMPLE_MS="250")
            if len(pixels) != len(baseline) or pixels == baseline:
                raise RuntimeError(f"No visible change for Warlock preview {skill}")
        if preview(client, root, folder, 2220, RO_PREVIEW_DAMAGE_PACKET="1",
                   RO_PREVIEW_SAMPLE_MS="250") != baseline:
            raise RuntimeError("Tetra Vortex replayed the display-only hit")
        # The preview checks layer counts on application, refresh and early removal.
        for status in (645, 756, 760, 917, 1041, 1150, 1173, 1176, 1178, 1190, 1197, 1201, 1208, 1210, 1211, 1212,
                       1230, 1231, 1232, 1233, 1234, 1236, 1237, 1245, 1250, 1252, 1256, 1258,
                       1354, 1364, 1365, 1366, 1377, 1383,
                       1384, 1385, 1386, 1387, 1388, 1389, 1390, 1392, 1395):
            preview(client, root, folder, status, RO_PREVIEW_SAMPLE_MS="125")
        print("Both archives, 67 rendered packets, 29 ground units, 13 Warlock checks and 43 status lifecycles passed")


if __name__ == "__main__":
    main()
