#!/usr/bin/env python3
"""Verify party, shortcut, item-list and EXP routes in retained clients."""

import argparse
from pathlib import Path
from struct import unpack_from

from check_pk47_historical_character_routes import call_destination, open_image
from check_pk47_historical_recruitment_window import dispatch


def verify_june_2009(directory):
    read = open_image(
        directory / "date-pinned-server" / "2009-06-24bRagexeRE_patched.exe",
        "b1e4068033954201a42b0d50c902eb0635e71623d7f8eba29a8db160886505dc",
    )
    switch = read(0x5C835A, 24)
    assert switch[:17] == bytes.fromhex("0fbfc083c08d3d680700000f877d9b0000")
    assert switch[17:20] == bytes.fromhex("ff2485")
    table = unpack_from("<I", switch, 20)[0]
    for opcode, branch, reader in (
        (0x07D8, 0x5D1ED8, 0x5C7D70),
        (0x07D9, 0x5D1B6F, 0x5C7180),
    ):
        assert unpack_from("<I", read(table + 4 * (opcode - 0x73), 4))[0] == branch
        assert call_destination(read, branch + 9) == reader

    # Party EXP is a dword. Pickup and division are separate bytes.
    assert read(0x5C7D7E, 3) == bytes.fromhex("8b4802")
    assert read(0x5C7D87, 3) == bytes.fromhex("8a5006")
    assert read(0x5C7D92, 3) == bytes.fromhex("8a4807")
    # Copy 63 dwords from byte 2, then two seven-byte shortcut slots.
    assert read(0x5C7193, 5) == bytes.fromhex("b93f000000")
    assert read(0x5C719D, 5) == bytes.fromhex("8d7302f3a5")
    assert read(0x5C71AC, 46) == bytes.fromhex(
        "b8847f7f008d8bfe0000008bd18bf083c00783c1078b3a3d927f7f00"
        "893e668b7a0466897e048a52068856067cdd"
    )
    print("2009-06-24b: 07D8 party options and 07D9 38-slot shortcut readers verified.")


def verify_november_2011(directory):
    read = open_image(
        directory / "2011-11-02aRagexeRE.exe",
        "ce6258c5ced130b6e8d4a0551f9caca2490859c3f49e3ed5d73c8e2d3a665889",
    )
    route, _ = dispatch(read, 0x6E749B)
    for opcode, branch, reader, registration, wire in (
        (0x07D8, 0x6E79DC, 0x6CE000, 0x5B4CC4, "6a016a086a0868d8070000"),
        (0x07D9, 0x6E7940, 0x6CD810, 0x5B4CD6, "6a01680c010000680c01000068d9070000"),
        (0x07E3, 0x6E79FE, 0x6CE380, 0x5B4D90, "6a016a066a0668e3070000"),
        (0x07F6, 0x6E7A0F, 0x6CE5D0, 0x5B4EE6, "6a016a0e6a0e68f6070000"),
    ):
        assert route(opcode) == branch
        assert call_destination(read, branch + 7) == reader
        assert read(registration, len(bytes.fromhex(wire))) == bytes.fromhex(wire)

    assert read(0x6CE01B, 3) == bytes.fromhex("8b4802")
    assert read(0x6CE024, 4) == bytes.fromhex("0fb65006")
    assert read(0x6CE034, 4) == bytes.fromhex("0fb64007")
    assert read(0x6CD821, 8) == bytes.fromhex("8d7302b93f000000")
    for address, instruction in (
        (0x6CD83A, "8b83fe000000"),
        (0x6CD860, "8b8305010000"),
        (0x6CD879, "0fb6930b010000"),
        (0x6CE416, "395d02"),
        (0x6CE45C, "837d0202"),
        (0x6CE62F, "3b4602"),
        (0x6CE638, "66837e0c01"),
        (0x6CE644, "0fb7460a"),
        (0x6CE64E, "8b4e06"),
        (0x6CE65F, "8b4e06"),
    ):
        code = bytes.fromhex(instruction)
        assert read(address, len(code)) == code, f"unexpected reader at {address:#x}"
    print("2011-11-02a: 07D8, 07D9, 07E3 and 07F6 framing, map routing and field reads verified.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive_directory", type=Path)
    args = parser.parse_args()
    verify_june_2009(args.archive_directory)
    verify_november_2011(args.archive_directory)
