"""Exercise mixed plain and encoded description tables without game assets."""
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as temp:
    data = Path(temp) / "data"
    data.mkdir()
    (data / "num2itemdesctable.txt").write_text(
        "//file start\n502#\nPlain fallback\n#\n4001#\nUnknown\n#\n", encoding="ascii")
    (data / "idnum2itemdesctable.txt").write_text(
        "\ufeff//urov hgzig 20090317\n501#\nZ klgrlm nzwv uiln\n^UUUUUU_^000000\n#\n"
        "4001#\nOfp +2\nKviuvxg Wlwtv +1\nXozhh : ^777777Xziw^000000\nDvrtsg : 1\n#\n"
        "5058#\nNWVU +15\n#\n", encoding="utf-8")
    (data / "metalprocessitemlist.txt").write_text("998#\n1 Iron Ore\n#\n", encoding="ascii")
    subprocess.run([sys.argv[1], "--item-descriptions"], cwd=temp, check=True)
