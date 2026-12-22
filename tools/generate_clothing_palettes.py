"""Rebuild Open Midgard's clothing dyes from an extracted OldRO data directory.

Run python tools/generate_clothing_palettes.py D:/Spel/OldRO/data
Requires the classic indexed SPR 2.1 bodies and original clothing PAL files.
"""
import argparse
from collections import Counter
from pathlib import Path
import struct
import zlib

ARCHIVE = Path(__file__).resolve().parents[1] / "assets" / "data_hp.grf"
JOBS = """
초보자 검사 마법사 궁수 성직자 상인 도둑 기사 프리스트 위저드 제철공 헌터 어세신
페코페코_기사 크루 몽크 세이지 로그 연금술사 바드 무희 페코페코_크루 슈퍼노비스 건너 닌자
태권소년 권성 소울링커 로드나이트 하이프리스트 하이위저드 화이트스미스 스나이퍼
어세신크로스 페코로나 팔라딘 챔피온 프로페서 스토커 크리에이터 크라운 집시 페코팔라
""".split()
# CSession uses different stems for some sprites and their palettes.
BODIES = {
    "크루": "크루세이더", "페코페코_크루": "신페코크루세이더",
    "크라운": "클라운", "하이프리스트": "하이프리", "어세신크로스": "어쌔신크로스",
    "페코팔라": "페코팔라딘", "페코로나": "페코페코_기사_h",
}
# Main fabric and trim midtones, in server ID order starting at 8.
DYES = [
    ("bd3044", "e2ac53"),  # Crimson
    ("792243", "c0a1c9"),  # Burgundy
    ("e56863", "ffca87"),  # Coral
    ("c05a29", "68413d"),  # Copper
    ("dfa127", "82412d"),  # Amber
    ("8aa23c", "ded18a"),  # Lime
    ("326247", "be9950"),  # Forest
    ("16a477", "e0c765"),  # Emerald
    ("63ceae", "38899a"),  # Mint
    ("147884", "e09650"),  # Teal
    ("3ba9da", "d7effa"),  # Sky
    ("3459b4", "d7b465"),  # Sapphire
    ("243459", "91adca"),  # Midnight
    ("6951ba", "e4ad76"),  # Violet
    ("ad91de", "6b558b"),  # Lavender
    ("b1398b", "edafbc"),  # Orchid
    ("ee91b3", "fff0cf"),  # Sakura
    ("e8dac0", "b58a4a"),  # Ivory
    ("98a8bd", "466183"),  # Silver
    ("353345", "b6394c"),  # Obsidian
]


def asset(root, name):
    # Some Windows extractions interpret the original CP949 bytes as Western.
    path = root / name
    if not path.exists():
        path = root / name.encode("cp949").decode("cp1252")
    return path


def usage(sprite):
    if sprite[:4] != b"SP\x01\x02":
        raise ValueError(f"Expected SPR 2.1, got {sprite[:4]!r}")
    frames, = struct.unpack_from("<H", sprite, 4)
    counts = Counter()
    pos = 8
    for _ in range(frames):
        size, = struct.unpack_from("<H", sprite, pos + 4)
        pos += 6
        end = pos + size
        while pos < end:
            index = sprite[pos]
            if index:
                counts[index] += 1
                pos += 1
            else:
                pos += 2  # Skip the transparent run length.
    return counts


def clothing_ramps(stock, counts):
    # Ignore isolated palette corrections. Only consider eight-shade ramps
    # where the stock dyes visibly change at least half the shades.
    ramps = []
    for start in range(8, 248, 8):
        changed = 0
        for i in range(start, start + 8):
            if any(abs(p[c] - stock[0][c]) > 15 for p in stock[1:]
                   for c in range(i * 4, i * 4 + 3)):
                changed += 1
        if changed >= 4:
            ramps.append(start)
    return sorted(ramps, key=lambda r: sum(counts[i] for i in range(r, r + 8)), reverse=True)


def tint(base, ramps, colors):
    result = bytearray(base)
    for start, color in zip(ramps, colors):
        mid = bytes.fromhex(color)
        for i in range(start * 4, (start + 8) * 4, 4):
            r, g, b = base[i:i + 3]
            y = (3 * r + 6 * g + b) / 2550
            if y < 0.06 or y > 0.98:
                continue
            # Keep shading from the sprite, interpolating through the dye
            # midtone. Leave alpha, transparent index and outlines intact.
            for c, channel in enumerate(mid):
                value = channel * y * 2 if y <= .5 else channel + (255 - channel) * (2 * y - 1)
                result[i + c] = round(.90 * value + .10 * base[i + c])
    return bytes(result)


def palettes(root):
    for job in JOBS:
        sexes = "남" if job in ("바드", "크라운") else "여" if job in ("무희", "집시") else "남여"
        for sex in sexes:
            stem = f"{job}_{sex}"
            body = BODIES.get(job, job)
            sprite = asset(root, f"sprite/인간족/몸통/{sex}/{body}_{sex}.spr").read_bytes()
            stock = [asset(root, f"palette/몸/{stem}_{n}.pal") for n in range(5)]
            originals = [p.read_bytes() for p in stock if p.exists()]
            if len(originals) < 2 or any(len(p) != 1024 for p in originals):
                raise ValueError(f"Missing or invalid originals for {stem}")
            counts = usage(sprite)
            ramps = clothing_ramps(originals, counts)
            base = sprite[-1024:]
            visible = set()
            for n, colors in enumerate(DYES, 8):
                dye = tint(base, ramps, colors)
                visible.add(b"".join(dye[i*4:i*4+3] for i in counts))
                yield f"data\\palette\\몸\\{stem}_{n}.pal".encode("cp949"), dye
            if len(visible) != len(DYES):
                raise ValueError(f"Indistinguishable dyes for {stem}")


def repack(source, dyes):
    # Preserve compressed payloads for all other GRF v2 entries.
    offset, seed, count, version = struct.unpack_from("<4I", source, 30)
    if version != 0x200 or seed:
        raise ValueError("Expected Open Midgard GRF v2")
    table = zlib.decompress(source[46 + offset + 8:])
    data, index = bytearray(), bytearray()

    def append(name, payload, size, original, flags):
        index.extend(name + b"\0" + struct.pack("<IIIBI", size, len(payload), original, flags, len(data)))
        data.extend(payload)

    pos = 0
    kept = 0
    for _ in range(count - 7):
        end = table.index(0, pos)
        name = table[pos:end]
        size, aligned, original, flags, start = struct.unpack_from("<IIIBI", table, end + 1)
        pos = end + 18
        if name not in dyes:
            append(name, source[46 + start:46 + start + aligned], size, original, flags)
            kept += 1
    for name, dye in sorted(dyes.items()):
        payload = zlib.compress(dye, 9)
        append(name, payload, len(payload), len(dye), 1)
    packed = zlib.compress(index, 9)
    header = source[:30] + struct.pack("<4I", len(data), 0, kept + len(dyes) + 7, version)
    return header + data + struct.pack("<II", len(packed), len(index)) + packed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    args = parser.parse_args()
    dyes = dict(palettes(args.data))
    archive = repack(ARCHIVE.read_bytes(), dyes)
    temp = ARCHIVE.with_suffix(".grf.tmp")
    temp.write_bytes(archive)
    temp.replace(ARCHIVE)
    print(f"Packed {len(dyes)} dyes into {ARCHIVE}")
