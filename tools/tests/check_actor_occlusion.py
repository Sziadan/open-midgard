"""Render the production character pass against opaque geometry at three zoom levels."""
import argparse
from itertools import product
import os
from pathlib import Path
import subprocess
from PIL import Image

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--client", type=Path, default=root / "build-mingw-preset/open-midgard.exe")
parser.add_argument("--assets", type=Path, default=Path("D:/Spel/OldRO"))
args = parser.parse_args()
out = args.client.resolve().parent / "actor-occlusion"
out.mkdir(exist_ok=True)
(out / "open-midgard.ini").write_text(
    "[Graphics]\nWidth=800\nHeight=600\nSSAO=0\nRenderScale=100\nTextureUpscale=1\n"
    "WindowMode=0\n[Renderer]\nBackend=3\n")
base_env = {k:v for k,v in os.environ.items() if not k.startswith(("RO_HEAL_PREVIEW_", "RO_ACTOR_OCCLUSION_"))}
base_env.update(OPEN_MIDGARD_DATA_DIR=str(out), RO_HEAL_PREVIEW_ASSETS=str(args.assets.resolve()),
                RO_HEAL_PREVIEW_PLAYER="1")


def check_actor(actor, job, distance, pitch):
    env = base_env.copy()
    if job is not None:
        env["RO_HEAL_PREVIEW_MONSTER"] = str(job)
    if actor == "remote":
        env["RO_ACTOR_OCCLUSION_REMOTE_PC"] = "1"
    # At steep pitch a plane eight units from the feet intersects the upright
    # character. Place the flat foreground surface ahead of the entire sprite.
    foreground = -20 if pitch == 65 else -8
    surfaces = [("plane", 8), ("plane", foreground), ("wall", 4), ("wall", -4)]
    if actor == "npc":
        # Leave room for the floor shadow behind the feet.
        surfaces.extend([("drape", 2), ("drape", -4)])
    for surface_type, separation in surfaces:
        env.pop("RO_ACTOR_OCCLUSION_WALL", None)
        env.pop("RO_ACTOR_OCCLUSION_DRAPE", None)
        if surface_type != "plane":
            env[f"RO_ACTOR_OCCLUSION_{surface_type.upper()}"] = "1"
        frame = out / f"depth-{actor}-{distance}-{pitch}-{surface_type}-{separation}.bmp"
        if frame.exists():
            frame.unlink()
        env.update(RO_HEAL_PREVIEW_OUT=str(frame), RO_ACTOR_OCCLUSION_TEST=f"{distance},{separation},{pitch}")
        subprocess.run([str(args.client.resolve())], env=env, check=True, timeout=45,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        with Image.open(frame) as image:
            image = image.convert("RGB")
            w,h = image.size
            surface = image.getpixel((w//4, h//4))
            assert surface == (54, 84, 114), "opaque surface missing"
            # Check every pixel, including the shadow below the feet.
            pixels = sum(rgb != surface for rgb in image.getdata())
            print(f"actor={actor} pitch={pitch} distance={distance} {surface_type}={separation} visible_pixels={pixels}", flush=True)
            if separation == 8:
                assert pixels > 30, "reference character missing"
                reference = image.tobytes()
            elif separation > 0:
                assert image.tobytes() == reference, f"{surface_type} behind the actor clipped the sprite"
            else:
                assert pixels == 0, "sprite visible through foreground geometry"


def check_morocc_tent(distance):
    # Continental Official at Morocc (176,103), facing direction 3. Loading
    # the GND is essential: it supplies the live billboard scale.
    env = dict(base_env, RO_HEAL_PREVIEW_MAP="morocc", RO_HEAL_PREVIEW_GROUND="1",
               RO_HEAL_PREVIEW_POS="82.5,0,-282.5", RO_HEAL_PREVIEW_MONSTER="754",
               RO_HEAL_PREVIEW_MONSTER_ROTATION="315")
    for pitch in (35, 40, 45, 50):
        frame = out / f"morocc-tent-{distance}-{pitch}.bmp"
        frame.unlink(missing_ok=True)
        env.update(RO_HEAL_PREVIEW_OUT=str(frame), RO_ACTOR_OCCLUSION_TEST=f"{distance},0,{pitch}")
        subprocess.run([str(args.client.resolve())], env=env, check=True, timeout=45,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        with Image.open(frame) as image:
            # Compare opaque hair and face pixels across camera angles. At
            # 35 degrees the cloth is above the eyes, giving a clear reference.
            scale = 220 / distance
            box = (round(400-12*scale), round(300-144*scale),
                   round(400+12*scale), round(300-117*scale))
            face = image.convert("RGB").crop(box)
            assert len(set(face.getdata())) > 12, "missing NPC"
            if pitch == 35:
                reference = face.tobytes()
                background = image.tobytes()
            else:
                assert image.tobytes() != background, "missing map or fixed camera"
                assert face.tobytes() == reference, f"tent clips face at {distance=} {pitch=}"
            print(f"Morocc tent {distance=} {pitch=} clear", flush=True)


def check_object_fade():
    # This wall ends inside the player at x=385 (~10%) or x=390 (~24%).
    # Check its color away from the character to verify whole-object fading.
    for actor, edge, offset, faded in (
            ("local", 385, -4, False), ("local", 390, -4, True),
            ("local", 800, -4, True), ("local", 800, 4, False),
            ("remote", 800, -4, False), ("npc", 800, -4, False),
            ("monster", 800, -4, False)):
        frame = out / f"fade-{actor}-{edge}-{offset}.bmp"
        frame.unlink(missing_ok=True)
        env = dict(base_env, RO_HEAL_PREVIEW_OUT=str(frame), RO_ACTOR_OCCLUSION_WALL="1",
                   RO_ACTOR_OCCLUSION_TEST=f"180,{offset},45", RO_ACTOR_OCCLUSION_OBJECT_EDGE=str(edge))
        if actor != "local":
            env["RO_HEAL_PREVIEW_MONSTER"] = {"remote":"8", "npc":"112", "monster":"1002"}[actor]
        if actor == "remote":
            env["RO_ACTOR_OCCLUSION_REMOTE_PC"] = "1"
        subprocess.run([str(args.client.resolve())], env=env, check=True, timeout=45,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        with Image.open(frame) as image:
            rgb = image.convert("RGB")
            color = rgb.getpixel((100, 100))
            print(f"fade {actor=} {edge=} {offset=} {color=}", flush=True)
            expected = (45, 63, 81) if faded else (54, 84, 114)
            assert all(abs(a-b) <= 1 for a,b in zip(color, expected)), "incorrect object opacity"
            if edge == 800 and offset < 0:
                visible = sum(p != color for p in rgb.getdata())
                assert visible > 1000 if faded else visible == 0


check_object_fade()
for distance in (220, 400, 700):
    check_morocc_tent(distance)

for actor, job in (("remote", 8), ("npc", 112), ("monster", 1002), ("local", None)):
    for distance, pitch in product((180, 400, 700), (25, 45, 65) if job is None else (45,)):
        check_actor(actor, job, distance, pitch)
