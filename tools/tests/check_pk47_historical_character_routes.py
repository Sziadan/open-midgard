#!/usr/bin/env python3
"""Verify historical character routes using two retained RagexeRE executables."""

import argparse
from hashlib import sha256
from pathlib import Path
from struct import unpack_from


def open_image(path, digest):
    data = path.read_bytes()
    assert sha256(data).hexdigest() == digest, f"unexpected executable: {path}"
    pe = unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0"
    optional_size = unpack_from("<H", data, pe + 20)[0]
    optional = pe + 24
    assert unpack_from("<H", data, optional)[0] == 0x10B
    image_base = unpack_from("<I", data, optional + 28)[0]
    section_count = unpack_from("<H", data, pe + 6)[0]
    sections = []
    for index in range(section_count):
        header = optional + optional_size + index * 40
        _, rva, raw_size, file_offset = unpack_from("<IIII", data, header + 8)
        sections.append((image_base + rva, raw_size, file_offset))

    def read(address, size):
        for start, raw_size, file_offset in sections:
            if start <= address and address + size <= start + raw_size:
                offset = file_offset + address - start
                return data[offset:offset + size]
        raise ValueError(f"unmapped address {address:#x} in {path}")

    return read


def target(read, table, indices, offset):
    index = read(indices + offset, 1)[0]
    return unpack_from("<I", read(table + index * 4, 4))[0]


def call_destination(read, address):
    instruction = read(address, 5)
    assert instruction[0] == 0xE8, f"expected direct call at {address:#x}"
    displacement = unpack_from("<i", instruction, 1)[0]
    return address + 5 + displacement


def check(path, digest, *, registrations, character, world, roster, rename, result):
    read = open_image(path, digest)
    roster_length, request_length, result_length = registrations
    assert read(roster_length - 12, 17) == bytes.fromhex("6a006892000000689200000068e3080000")
    assert read(request_length - 6, 11) == bytes.fromhex("6a006a1e6a1e68fc080000")
    assert read(result_length - 6, 11) == bytes.fromhex("6a006a066a0668fd080000")

    table, indices, default = character
    for opcode in (0x0890, 0x08F4, 0x08FC):
        assert target(read, table, indices, opcode - 0x082A) == default
    table, indices, default = world
    for opcode in (0x0890, 0x08E3, 0x08F4, 0x08FC, 0x08FD):
        assert target(read, table, indices, opcode - 0x07D8) == default

    table, indices, _ = character
    branch, handler = roster
    assert target(read, table, indices, 0x08E3 - 0x082A) == branch
    assert call_destination(read, branch + 7) == handler
    assert read(handler + 6, 4) == bytes.fromhex("0fb6566e")  # character slot
    assert read(handler + 0x31, 12) == bytes.fromhex("83c6028bf8b924000000f3a5")  # 144 bytes from +2

    construction, stack_offset, frame_lookup, lookup, send_call, send = rename
    assert read(construction, 10) == bytes.fromhex("bafc08000066895424") + bytes([stack_offset])
    assert bytes([0x89, 0x44, 0x24, stack_offset + 2]) in read(construction, 0x71)
    name = read(construction, 0x71)
    for offset, register in enumerate((0x4C, 0x54, 0x44, 0x4C, 0x54, 0x44)):
        assert bytes([0x89, register, 0x24, stack_offset + 6 + 4 * offset]) in name
    assert read(frame_lookup - 17, 5) == bytes.fromhex("68fc080000")
    assert call_destination(read, frame_lookup) == lookup
    assert call_destination(read, send_call) == send

    branch, handler = result
    assert target(read, table, indices, 0x08FD - 0x082A) == branch
    assert call_destination(read, branch + 7) == handler
    assert read(handler, 10) == bytes.fromhex("8b4424048b400283f80a")  # u32 result at +2
    print(f"{path.name}: 08E3 roster and 08FC/08FD rename use character routes")
    print("  0890 and 08F4 select the default branch in both receive tables")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive_directory", type=Path, help="directory containing the two pinned executables")
    root = parser.parse_args().archive_directory
    check(
        root / "2011-11-02aRagexeRE.exe",
        "ce6258c5ced130b6e8d4a0551f9caca2490859c3f49e3ed5d73c8e2d3a665889",
        registrations=(0x5B5FC0, 0x5B614C, 0x5B615E),
        character=(0x700D50, 0x700D90, 0x700BA7),
        world=(0x6E85D0, 0x6E8778, 0x6E7D9B),
        roster=(0x700B8B, 0x6FBE80),
        rename=(0x4BFE7C, 0x0C, 0x4BFEFE, 0x425620, 0x4BFF0B, 0x425A80),
        result=(0x700B99, 0x6FBF10),
    )
    check(
        root / "2012-04-10aRagexeRE.exe",
        "d3b0d1b5d868e4733614867b19db70cbd63bf70af1e637c0b99f2d2ff5e491da",
        registrations=(0x5B8C2B, 0x5B8E23, 0x5B8E35),
        character=(0x786530, 0x786570, 0x786388),
        world=(0x76C1B4, 0x76C474, 0x76B8F2),
        roster=(0x78635E, 0x7813F0),
        rename=(0x4CA97A, 0x14, 0x4CA9FC, 0x6C81C0, 0x4CAA09, 0x6C8620),
        result=(0x78637A, 0x781500),
    )


if __name__ == "__main__":
    main()
