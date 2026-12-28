#!/usr/bin/env python3
"""Check the widescreen sites against your own disc image.

Usage: python3 -I check_sites.py DISC.bin game.toml

A wrong word is an error only in the boot program; in CAROM2.EXE, which loads
later, the recompiler skips the site without a message. This reports it.
"""
import struct
import sys
import tomllib

SLTI_RIGHT, SLTI_LEFT = 0x28420101, 0x2842FF00


def read_file(image, name):
    def sectors(lba, size):
        out = b""
        for n in range((size + 2047) // 2048):
            image.seek((lba + n) * 2352 + 24)  # MODE2/2352, form 1
            out += image.read(2048)
        return out[:size]

    root = sectors(16, 2048)[156:190]
    lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
    directory, at = sectors(lba, size), 0
    while at < len(directory):
        length = directory[at]
        if not length:
            at = (at // 2048 + 1) * 2048
            continue
        entry = directory[at:at + length]
        if entry[33:33 + entry[32]].split(b";")[0] == name:
            return sectors(struct.unpack_from("<I", entry, 2)[0],
                           struct.unpack_from("<I", entry, 10)[0])
        at += length
    raise SystemExit(f"{name.decode()} is not in the disc root")


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    with open(sys.argv[2], "rb") as f:
        config = tomllib.load(f)
    with open(sys.argv[1], "rb") as f:
        exe = read_file(f, b"CAROM2.EXE")
    base = struct.unpack_from("<I", exe, 0x18)[0]

    def word(address):
        return struct.unpack_from("<I", exe, 0x800 + address - base)[0]

    cull = config["widescreen"]["cull"]
    sites = [(a, SLTI_RIGHT) for a in cull["slti_sites"]]
    sites += [(a, SLTI_LEFT) for a in cull["slti_lower_sites"]]
    sites += [(s["address"], int(s["expected"], 16))
              for s in cull["masked_reject"] + config["mod_immediate"]["sites"]]
    bad = [f"{a}: expected {want:08X}, found {word(int(a, 16)):08X}"
           for a, want in sites if word(int(a, 16)) != want]
    bad += [f"{a}: not blez/bgtz v0" for a in cull["nclip_exact_sites"]
            if word(int(a, 16)) >> 16 not in (0x1840, 0x1C40)]
    print("\n".join(bad) or f"{len(sites) + len(cull['nclip_exact_sites'])} sites match")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
