"""Compare Vulkan map frames with/without batching in the same process."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--client", type=Path, default=root / "build-mingw-preset/open-midgard.exe")
parser.add_argument("--assets", type=Path, default=Path("D:/Spel/OldRO"))
args = parser.parse_args()
base = {k: v for k, v in os.environ.items()
        if not k.startswith(("RO_HEAL_PREVIEW_", "RO_ACTOR_OCCLUSION_"))}
for scene, pos, zoom, scale, translucent in (
    ("prontera", "-12.5,0,120", 750, 150, False),
    ("prontera", "-12.5,0,120", 750, 150, True),
    ("prontera", "-12.5,0,120", 350, 100, False),
    ("morocc", "82.5,0,-282.5", 400, 100, False),
    ("morocc", "82.5,0,-282.5", 400, 100, True),
    ("izlude", "400,0,0", 500, 100, False),
    ("alberta", "450,0,0", 500, 100, False),
    ("geffen", "0,0,0", 500, 100, False),
    ("payon", "0,0,0", 500, 100, False),
):
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder)
        reference, batched = out / "reference.bmp", out / "batched.bmp"
        (out / "open-midgard.ini").write_text(
            "[Graphics]\nWidth=1280\nHeight=720\nWindowMode=0\n"
            f"RenderScale={scale}\nSSAO=1\nAntiAliasing=2\n"
            "TextureUpscale=2\nTextureUpscaleAlgorithm=1\n[Renderer]\nBackend=3\n")
        env = dict(base, OPEN_MIDGARD_DATA_DIR=folder,
                   RO_HEAL_PREVIEW_ASSETS=str(args.assets.resolve()),
                   RO_ACTOR_OCCLUSION_TEST=f"{zoom},0,45",
                   RO_HEAL_PREVIEW_MAP=scene, RO_HEAL_PREVIEW_GROUND="1",
                   RO_HEAL_PREVIEW_POS=pos, RO_HEAL_PREVIEW_OUT=str(batched),
                   RO_HEAL_PREVIEW_REFERENCE_OUT=str(reference))
        if scene in ("geffen", "payon"):
            env["RO_HEAL_PREVIEW_STREAM_MAP"] = "1"
        if translucent:
            env["RO_HEAL_PREVIEW_TRANSLUCENT"] = "1"
        subprocess.run([str(args.client.resolve())], env=env, check=True, timeout=60)
        with Image.open(reference) as before, Image.open(batched) as after:
            assert before.size == after.size == (1280, 720)
            assert before.convert("RGB").getcolors(64) is None, "blank reference frame"
            diff = ImageChops.difference(before.convert("RGB"), after.convert("RGB"))
            assert not diff.getbbox(), (scene, zoom, diff.getbbox(), diff.getextrema())
        print(f"PASS: {scene} zoom={zoom} renderScale={scale} translucent={translucent} identical RGB")
