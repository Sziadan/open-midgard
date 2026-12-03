#!/usr/bin/env python3
"""Check the recruitment window boundaries and the unrelated 08F4 effect route."""

import argparse
from pathlib import Path
from struct import unpack_from

from check_pk47_historical_character_routes import open_image, target


def dispatch(read, address):
    code = read(address, 30)
    assert code[0] == 0x2D and code[5] == 0x3D and code[10:12] == b"\x0f\x87"
    assert code[16:19] in (b"\x0f\xb6\x80", b"\x0f\xb6\x88", b"\x0f\xb6\x90")
    assert code[23:26] in (b"\xff\x24\x85", b"\xff\x24\x8d", b"\xff\x24\x95")
    first = unpack_from("<I", code, 1)[0]
    last = first + unpack_from("<I", code, 6)[0]
    default = address + 16 + unpack_from("<i", code, 12)[0]
    indices = unpack_from("<I", code, 19)[0]
    table = unpack_from("<I", code, 26)[0]

    def route(opcode):
        assert first <= opcode <= last, f"{opcode:#x} is outside the checked switch"
        return target(read, table, indices, opcode - first)

    return route, default


def check(directory):
    for name, digest, registration, switch, default, routes in (
        ("2012-02-14b", "77177508b3cf7387cedc17c624ef4d42122e99db7a6d5011bd0c6b78a6267ab4",
         0x59C2F3, 0x73FC03, 0x7409B0, (0x7409B0,) * 4),
        ("2012-02-29a", "4bceff7fed45cbffe54f7abc2a5de628f2caf6c18bbba9c436093338ed4e05ac",
         0x5A0D83, 0x747443, 0x748261, (0x747C01, 0x747C12, 0x747BF0, 0x747C23)),
        ("2012-05-25a", "65470f78bfaa46e85953d0782a17fd4795b6043af85030918fb19a00d05b57b7",
         0x5BF1B0, 0x773366, 0x773B8A, (0x77373C, 0x77374D, 0x77372B, 0x77375E)),
        ("2012-06-05a", "9f0e586c65e7264f8c2ac9041942c1c9d1f316524dce1d59baab3875e6b505c4",
         0x5BA8F0, 0x76B422, 0x76BDC0, (0x76BDC0,) * 4),
    ):
        path = directory / f"{name}RagexeRE.exe"
        read = open_image(path, digest)
        assert read(registration - 18, 11) == bytes.fromhex("6a 00 6a 08 6a ff 68 f3 08 00 00")
        assert read(registration, 11) == bytes.fromhex("6a 00 6a 06 6a 06 68 f4 08 00 00")
        assert read(registration + 18, 11) == bytes.fromhex("6a 01 6a 04 6a ff 68 f5 08 00 00")
        route, fallback = dispatch(read, switch)
        assert route(0x08F4) == fallback == default
        assert tuple(route(opcode) for opcode in (0x08E8, 0x08F2, 0x08F3, 0x08F6)) == routes
        data = path.read_bytes()
        has_recruitment_routes = all(address != default for address in routes)
        for window in (b"UIPartyRecruitCallWnd", b"UIPartyRecruitCutWnd"):
            assert (b".?AV" + window + b"@@\0" in data) == has_recruitment_routes

    # The same integer appears in a separate effect switch, which uses a sound asset.
    may = open_image(directory / "2012-05-25aRagexeRE.exe",
                     "65470f78bfaa46e85953d0782a17fd4795b6043af85030918fb19a00d05b57b7")
    effect, default = dispatch(may, 0x77BC6B)
    assert default == 0x77E48A and effect(0x08F4) == 0x77D2F0
    assert may(0x77D315, 5) == bytes.fromhex("68 30 91 88 00")
    asset = b"effect\\enervation.wav\0"
    assert may(0x889130, len(asset)) == asset


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="directory containing the four date-pinned clients")
    args = parser.parse_args()
    check(args.archive)
    print("Recruitment route boundaries, 08F4 defaults, and effect ID verified")
