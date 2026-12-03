#!/usr/bin/env python3
"""Verify the battlefield packet registration sequence across retained clients."""

import argparse
from pathlib import Path
from struct import pack

from check_pk47_historical_character_routes import call_destination, open_image, target


def expect(read, address, encoding):
    expected = bytes.fromhex(encoding)
    assert read(address, len(expected)) == expected, f"unexpected bytes at {address:#x}"


def check_2010(path):
    read = open_image(path, "2afc5d2038e7083db65875e90d1222533756d18f691a0af4422f60625223013c")
    # This compiler inlines construction of the three packet table entries.
    expect(read, 0x599CE9, "83 c8 ff 89 44 24 10 b9 08 00 00 00")
    expect(read, 0x599CF9, "c7 44 24 0c eb 07 00 00")
    expect(read, 0x599D12, "b8 08 00 00 00 8b c8 8d 54 24 0c 89 44 24 10")
    expect(read, 0x599D26, "89 4c 24 18 50 8b ce c7 44 24 14 ec 07 00 00")
    expect(read, 0x599D3A, "b8 0a 00 00 00 8b c8 89 4c 24 14")
    expect(read, 0x599D51, "c7 44 24 14 ed 07 00 00 89 44 24 18")
    for address in (0x599D0D, 0x599D35, 0x599D5D):
        assert call_destination(read, address) == 0x592FE0
    return read


def check_sequence(path, digest, start, join_opcode, register):
    read = open_image(path, digest)
    for index, (flag, size, minimum, opcode) in enumerate((
        (1, -1, 8, 0x07EB),
        (0, 8, 8, join_opcode),
        (1, 10, 10, 0x07ED),
        (0, 6, 6, 0x07EE),
    )):
        address = start + 18 * index
        arguments = bytes((0x6A, flag, 0x6A, minimum, 0x6A, size & 0xFF))
        expected = arguments + b"\x68" + pack("<I", opcode) + b"\x8b\xce"
        assert read(address, len(expected)) == expected, f"unexpected registration at {address:#x}"
        assert call_destination(read, address + 13) == register
    return read


def check(originals, comparisons):
    november_2010 = check_2010(originals / "2010-11-24aRagexeRE.exe")
    november_2011 = check_sequence(
        originals / "2011-11-02aRagexeRE.exe",
        "ce6258c5ced130b6e8d4a0551f9caca2490859c3f49e3ed5d73c8e2d3a665889",
        0x5B4E20, 0x0890, 0x5B1240,
    )
    april_10 = check_sequence(
        originals / "2012-04-10aRagexeRE.exe",
        "d3b0d1b5d868e4733614867b19db70cbd63bf70af1e637c0b99f2d2ff5e491da",
        0x5B7A8B, 0x08A2, 0x5B4040,
    )
    check_sequence(
        comparisons / "2012-04-18aRagexeRE.exe",
        "fbe7c6a59c0b1b9635b8ab042af3ae19ed4117e465efa780b72a4a9f1968f0a9",
        0x5BA30B, 0x0363, 0x5B68C0,
    )
    # List, join result, cancel result, and battlefield state traffic falls through.
    for read, table, indices, default in (
        (november_2010, 0x60777C, 0x6078EC, 0x606F7B),
        (november_2011, 0x6E85D0, 0x6E8778, 0x6E7D9B),
        (april_10, 0x76C1B4, 0x76C474, 0x76B8F2),
    ):
        for opcode in (0x07EB, 0x07ED, 0x07EF, 0x07F1, 0x07F2):
            assert target(read, table, indices, opcode - 0x07D8) == default


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("originals", type=Path, help="directory containing the pinned 2010–2012 clients")
    parser.add_argument("comparisons", type=Path, help="directory containing the pinned April 18 client")
    args = parser.parse_args()
    check(args.originals, args.comparisons)
    print("Battlefield registration order and map receive defaults verified")
