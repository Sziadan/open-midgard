#!/usr/bin/env python3
"""Check request field origins in the retained April 2012 RagexeRE executable."""

import argparse
from pathlib import Path

from check_pk47_historical_character_routes import call_destination, open_image, target


def check(path):
    read = open_image(path, "d3b0d1b5d868e4733614867b19db70cbd63bf70af1e637c0b99f2d2ff5e491da")

    def instruction(address, encoding):
        expected = bytes.fromhex(encoding)
        assert read(address, len(expected)) == expected, f"unexpected instruction at {address:#x}"

    def call(address, destination):
        assert call_destination(read, address) == destination, f"unexpected call at {address:#x}"

    # Map dispatch for the normal roster and the four recruitment inputs.
    assert target(read, 0x76B934, 0x76BB64, 0x00FB - 0x0073) == 0x7696C9
    call(0x7696D0, 0x757020)
    for opcode, branch, handler in (
        (0x08E8, 0x76B223, 0x767A90),
        (0x08EC, 0x76B256, 0x757E90),
        (0x08F2, 0x76B234, 0x754230),
        (0x08F3, 0x76B212, 0x754150),
    ):
        assert target(read, 0x76C1B4, 0x76C474, opcode - 0x07D8) == branch
        call(branch + 7, handler)

    # Recruitment listing key, then the selected value shared by three sends.
    instruction(0x767B0F, "83 c6 25")  # First 08E8 row plus 0x20.
    instruction(0x767C60, "8b 56 e0")  # First dword of the row.
    instruction(0x767C73, "89 94 24 e0 00 00 00")
    instruction(0x757FF8, "8b 46 02")  # Single-record 08EC form.
    instruction(0x5C85B5, "8d b8 90 00 00 00")  # Local record key.
    instruction(0x4EAD7A, "8b 0b 89 8f dc 00 00 00")
    for field_at, encoding, op_at, load, opcode, send_at in (
        (0x4FA8A5, "8b 96 dc 00 00 00", 0x4FA8AF, "b9", 0x08EF, 0x4FA8D3),
        (0x4FA7D5, "8b 8e dc 00 00 00", 0x4FA7DF, "b8", 0x08F1, 0x4FA803),
        (0x4FA82C, "8b 96 dc 00 00 00", 0x4FA836, "b9", 0x08FB, 0x4FA85A),
    ):
        instruction(field_at, encoding)
        instruction(op_at, load + opcode.to_bytes(4, "little").hex())
        call(send_at, 0x6C8620)

    # Filter key read from the 08F3 record and taken from the selected tree row.
    instruction(0x7541EB, "8b 0f")
    instruction(0x5C71AC, "8d 4e 30")
    instruction(0x4F9442, "83 c1 30")
    instruction(0x4F978D, "ba f0 08 00 00")
    instruction(0x4F979B, "8b 47 0c")
    call(0x4F97B8, 0x6C8620)

    # Volunteer key stored by 08F2 and later copied from the selected row.
    instruction(0x754240, "8b 50 02")
    call(0x75424A, 0x5C8E70)
    instruction(0x5C8EAC, "8b ac 24 98 00 00 00")
    call(0x5C8FB4, 0x5C8C90)
    call(0x4F9A3B, 0x5C6210)
    instruction(0x5C623A, "8b 71 24")
    instruction(0x4F9A4C, "8d 8e bc 01 00 00")
    instruction(0x4C8EC7, "8b 08")
    instruction(0x4F9F7F, "8b 8e bc 01 00 00")
    instruction(0x4F9F89, "b8 f9 08 00 00")
    call(0x4F9FAD, 0x6C8620)

    # Party member AID starts each 00FB row and lands at +4 in FRIEND_INFO.
    instruction(0x7570EE, "8d 6e 1c")
    instruction(0x757194, "8b 54 24 14")
    instruction(0x7571A4, "89 54 24 4c")
    call(0x7571E2, 0x7B1A40)
    instruction(0x7B1A6E, "8b 87 b8 21 00 00")
    call(0x4EA4A0, 0x7A67C0)
    instruction(0x7A67C0, "8b 81 bc 21 00 00")
    call(0x4EA4BC, 0x7ACBE0)
    instruction(0x7ACC0A, "8b 89 b8 21 00 00")
    call(0x7ACC67, 0x530970)
    instruction(0x5309A1, "8b 4f 04 89 4e 04")
    instruction(0x4EA4D2, "8b 4d 04 3b 0d ec eb 99 00")  # Exclude own AID.
    instruction(0x4EA526, "8d 45 04")
    instruction(0x4EA697, "8b 4f 0c 89 08")
    instruction(0x4EA6BA, "ba f5 08 00 00")
    instruction(0x4EA6C5, "8d 0c 85 04 00 00 00")
    instruction(0x4EA6CE, "66 89 4b 02")
    call(0x4EA6D9, 0x6C8620)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    check(args.executable)
    print("April 2012 recruitment field anchors verified for six requests")
