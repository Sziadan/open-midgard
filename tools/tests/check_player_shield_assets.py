#!/usr/bin/env python3
"""Check that the shield overlay suffixes resolve in a GRF 0x200 archive."""

import argparse
import codecs
from pathlib import Path
import re
import struct
import zlib


def archive_names(path):
    with path.open("rb") as archive:
        header = archive.read(46)
        assert header.startswith(b"Master of Magic"), f"invalid GRF header: {path}"
        offset, count_base, count_total, version = struct.unpack_from("<IIII", header, 30)
        assert version == 0x200, f"expected GRF 0x200: {path}"
        archive.seek(offset + 46)
        size, expanded_size = struct.unpack("<II", archive.read(8))
        table = zlib.decompress(archive.read(size))
    assert len(table) == expanded_size, f"incomplete GRF index: {path}"

    names = set()
    start = 0
    for _ in range(count_total - count_base - 7):
        end = table.index(0, start)
        names.add(table[start:end])
        start = end + 18
    return names


def check(path):
    source = (Path(__file__).resolve().parents[2] / "src/world/GameActor.cpp").read_text(encoding="utf-8")
    names = archive_names(path)
    for name in ("Guard", "Buckler", "Shield", "MirrorShield"):
        declaration = re.search(rf'\bkShieldToken{name} = "([^"\n]+)";', source)
        assert declaration, f"shield token missing: {name}"
        suffix = codecs.decode(declaration[1], "unicode_escape").encode("latin1")
        for sex in ("남", "여"):
            prefix = f"data\\sprite\\방패\\검사\\검사_{sex}_".encode("cp949")
            for extension in (b"act", b"spr"):
                assert prefix + suffix + b"." + extension in names, (
                    f"missing {name} {extension.decode()} asset for Swordsman ({sex})"
                )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    check(args.archive)
    print("All 16 Swordsman shield overlay ACT and SPR entries verified")
