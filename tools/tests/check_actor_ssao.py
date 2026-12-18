"""Exercise actor exclusion and world SSAO through the production Vulkan renderer."""
import argparse
import os
from pathlib import Path
import subprocess

from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--client", type=Path, default=root / "build-mingw-preset/open-midgard.exe")
parser.add_argument("--assets", type=Path, default=Path("D:/Spel/OldRO"))
args = parser.parse_args()
out = args.client.resolve().parent / "ssao-actor-test"
out.mkdir(exist_ok=True)
base = {k: v for k, v in os.environ.items() if not k.startswith(("RO_HEAL_PREVIEW_", "RO_ACTOR_OCCLUSION_"))}


def render(subject, quality):
    frame = out / f"{subject}-{quality}.bmp"
    frame.unlink(missing_ok=True)
    (out / "open-midgard.ini").write_text(
        f"[Graphics]\nWidth=800\nHeight=600\nSSAO={int(quality >= 0)}\n"
        f"SSAOQuality={max(0, quality)}\nSSAOStrength=100\nTextureUpscale=1\n"
        "RenderScale=150\nAntiAliasing=2\nWindowMode=0\n[Renderer]\nBackend=3\n")
    env = dict(base, OPEN_MIDGARD_DATA_DIR=str(out), RO_HEAL_PREVIEW_ASSETS=str(args.assets.resolve()),
               RO_HEAL_PREVIEW_OUT=str(frame), RO_HEAL_PREVIEW_PLAYER="1", RO_ACTOR_OCCLUSION_TEST="220,8,45")
    if subject == "map":
        env.update(RO_HEAL_PREVIEW_MAP="morocc", RO_HEAL_PREVIEW_GROUND="1",
                   RO_HEAL_PREVIEW_POS="82.5,0,-282.5", RO_ACTOR_OCCLUSION_TEST="220,0,45")
    elif subject != "local":
        env["RO_HEAL_PREVIEW_MONSTER"] = {"remote": "8", "npc": "112", "monster": "1002"}[subject]
        if subject == "remote":
            env["RO_ACTOR_OCCLUSION_REMOTE_PC"] = "1"
    subprocess.run([str(args.client.resolve())], env=env, check=True, timeout=45,
                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    with Image.open(frame) as image:
        return image.convert("RGB")


for actor in ("local", "remote", "npc", "monster"):
    reference = render(actor, -1)
    assert len(set(reference.getdata())) > 30, f"missing {actor} sprite"
    for level in range(4):
        # The flat backing plane has no physical contact shadows.
        delta = ImageChops.difference(reference, render(actor, level))
        assert not delta.getbbox(), (actor, level, delta.getbbox(), delta.getextrema())
    print(f"{actor}: all four qualities match SSAO off", flush=True)

# Check away from the character so disabling the entire pass cannot pass.
scene = render("map", -1)
shaded = render("map", 3)
region = (0, 0, scene.width // 3, scene.height)
delta = ImageChops.subtract(scene.crop(region), shaded.crop(region))
assert sum(max(rgb) > 2 for rgb in delta.getdata()) > 100, "missing map shading"
print("Morocc scenery still receives SSAO")
