"""Run the Windows Vulkan chat preview with and without retained overlay frames."""
import argparse
import os
from pathlib import Path
import re
import statistics
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--client", type=Path, default=root / "build-mingw-preset/open-midgard.exe")
parser.add_argument("--assets", type=Path, required=True, help="Local RO runtime containing data.grf")
parser.add_argument("--items", type=int, default=0, choices=range(101), metavar="0..100",
                    help="Seed this many rows in each of inventory and cart")
parser.add_argument("--window", choices=("chat", "guild", "friends", "party", "basic", "status"),
                    default="chat", help="Additional window to open over chat")
args = parser.parse_args()
assets = args.assets.resolve()
if not (assets / "data.grf").is_file():
    parser.error("Provide a runtime containing data.grf")
env = {k: v for k, v in os.environ.items() if not k.startswith(("RO_HEAL_PREVIEW_", "RO_ACTOR_OCCLUSION_"))}
with tempfile.TemporaryDirectory(prefix="open-midgard-qt-") as directory:
    out = Path(directory)
    (out / "open-midgard.ini").write_text(
        "[Graphics]\nWidth=800\nHeight=600\nSSAO=0\nRenderScale=100\nTextureUpscale=1\n"
        "WindowMode=0\n[Renderer]\nBackend=3\n[Debug]\nLogInfo=1\nRenderPerf=1\n")
    env.update(OPEN_MIDGARD_DATA_DIR=directory, RO_HEAL_PREVIEW_ASSETS=str(assets),
               RO_HEAL_PREVIEW_PLAYER="1", RO_HEAL_PREVIEW_CHAT="1", RO_HEAL_PREVIEW_CHAT_ITEMS=str(args.items))
    env["RO_HEAL_PREVIEW_CHAT_WINDOW"] = args.window
    for retained in (False, True):
        frame = out / f"chat-{int(retained)}.bmp"
        env.update(RO_HEAL_PREVIEW_OUT=str(frame), RO_HEAL_PREVIEW_CHAT_BENCH=str(int(retained)))
        with subprocess.Popen([str(args.client.resolve())], env=env, cwd=out,
                              creationflags=subprocess.CREATE_NO_WINDOW) as child:
            try:
                status = child.wait(timeout=60)
            except subprocess.TimeoutExpired:
                child.kill()
                raise
            if status or not frame.is_file():
                raise RuntimeError(f"Chat preview failed with exit code {status}")
        # The preview switches to its asset directory before initializing Qt.
        log = (assets / f"debug_hp_{child.pid}.log").read_text(errors="replace")
        if "rendered=1 typed=1" not in log.split("[ChatPreview]")[-1]:
            raise RuntimeError("Qt rendering or Unicode input failed")
        times = re.findall(r"gameplayNative=120 update=([0-9.]+)ms render=([0-9.]+)ms", log)[-2:]
        reused = re.findall(r"retained=(\d+)/120 native gameplay frames", log)[-2:]
        if len(times) != 2 or len(reused) != 2:
            raise RuntimeError("Missing performance counters")
        hits = sum(map(int, reused))
        if bool(hits) != retained:
            raise RuntimeError(f"Unexpected retention count {hits} with retention {retained}")
        update, render = zip(*times)
        print(f"window={args.window} items={args.items} retained={retained} reused={hits}/240 "
              f"mean update={statistics.mean(map(float, update)):.4f}ms "
              f"render={statistics.mean(map(float, render)):.4f}ms")
