#!/usr/bin/env python3
# Backstreet Billiards PC port by djultra64.
"""Write a private C++ header with the table lettering of a local SLUS-00659 disc.

The game has no character table for "Player 1", "practice" or "free": they are
whole phrases drawn beforehand in a 4-bit texture. This script cuts individual
letters from two textures and completes the alphabet with its own drawings
in the same style. The header holds game artwork: keep it in the build folder
and never publish it. See src/scenes/HUD_FONT.md.
"""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import sys

SECTOR = 2352
SYNC = b"\0" + b"\xff" * 10 + b"\0"

# Texture: first sector, offset in the stage pack, size, SHA-256.
ATLASES = {
    "hud": (1660, 1932, 32832, "653667a0c5922accc2781b381771c97831795d43a1a8e0a655ea882a36c8e602"),
    "names": (1676, 1996, 16448, "ab3790a3ec3b041449060d8e6b1f93ecbaaccc54cad86ce79f6a62f91a24821f"),
}

# Letters taken from the disc: texture, first column, last column, row of the
# capital height. Seven rows reach the baseline; DESCENDING ones use three more.
DISC = {
    "A": ("hud", 39, 46, 228), "B": ("names", 84, 91, 5), "C": ("names", 129, 135, 5),
    "D": ("names", 44, 51, 21), "E": ("names", 245, 251, 104), "F": ("hud", 2, 8, 240),
    "G": ("names", 49, 56, 5), "H": ("names", 113, 120, 37), "I": ("names", 235, 238, 96),
    "K": ("names", 248, 255, 96), "L": ("names", 155, 161, 37), "M": ("names", 164, 172, 5),
    "N": ("names", 3, 10, 53), "O": ("names", 2, 9, 21), "P": ("hud", 4, 10, 197),
    "R": ("names", 4, 11, 37), "S": ("names", 82, 88, 37), "T": ("names", 82, 89, 21),
    "W": ("names", 203, 212, 5), "Y": ("hud", 31, 38, 216),
    "a": ("hud", 15, 21, 165), "b": ("hud", 53, 58, 37), "c": ("hud", 23, 28, 165),
    "d": ("names", 34, 39, 5), "e": ("names", 9, 14, 5), "f": ("hud", 212, 216, 197),
    "g": ("names", 20, 26, 37), "h": ("hud", 99, 105, 165), "i": ("hud", 36, 39, 165),
    "j": ("hud", 84, 87, 149), "k": ("hud", 81, 88, 165), "l": ("hud", 195, 198, 197),
    "m": ("names", 72, 81, 53), "n": ("hud", 48, 54, 228), "o": ("names", 41, 46, 5),
    "p": ("hud", 1, 7, 165), "r": ("hud", 9, 13, 165), "s": ("hud", 121, 126, 165),
    "t": ("hud", 30, 34, 165), "u": ("hud", 16, 22, 240), "v": ("names", 19, 25, 53),
    "w": ("hud", 24, 33, 21), "x": ("names", 57, 63, 53), "y": ("names", 100, 106, 5),
    "0": ("hud", 160, 167, 240), "1": ("hud", 168, 175, 240), "2": ("hud", 176, 183, 240),
    "3": ("hud", 184, 191, 240), "4": ("hud", 192, 199, 240), "5": ("hud", 200, 207, 240),
    "6": ("hud", 208, 215, 240), "7": ("hud", 216, 223, 240), "8": ("hud", 224, 231, 240),
    "9": ("hud", 232, 239, 240), "-": ("hud", 240, 247, 240), "+": ("hud", 248, 255, 240),
    "/": ("hud", 25, 28, 176), ".": ("hud", 51, 52, 176), "'": ("hud", 97, 98, 176),
    '"': ("hud", 105, 109, 176), "(": ("hud", 241, 243, 96), ")": ("hud", 252, 254, 96),
}
DESCENDING = "gjpqy"

# Drawn for this port, with the three intensities the game uses: a, o, #.
# Optional number: first row, counted from the capital height.
DRAWN = {
    "J": (0, "..o###", "...o#.", "...o#.", "...o#.", "a#.o#.", "#a.##.", "a###a."),
    "Q": (0, ".a####a.", ".#o..o#.", "o#a..a#o", "##....##", "o#a#aa#o", ".#oo##..", ".a####a.",
          "....a##o"),
    "U": (0, "###..###", ".#a..a#.", ".#a..a#.", ".#a..a#.", ".#a..a#.", ".##aa##.", ".ao##oa."),
    "V": (0, "###..###", "o#a..a#.", "a#o..o#.", ".##..#a.", ".o#ao#..", ".a###a..", "..##o..."),
    "X": (0, "###a.###", "a#o..o#.", ".o#ao#..", "..###a..", ".o#a#o..", ".#o..##.", "###.a###"),
    "Z": (0, "#######", "#o..a#o", "a..a##.", "..a##a.", ".a##a.a", "o#a..o#", "#######"),
    "z": (2, "o####", "#.o#a", ".o#a.", "a#o.#", "####o"),
    ",": (6, "#o", "a#", "o."),
    ":": (3, "#o", "..", "..", "#o"),
    ";": (3, "#o", "..", "..", "#o", "a#", "o."),
    "!": (0, "##", "##", "#o", "#o", "#a", "..", "#o"),
    "?": (0, "o####a", "#o.a#o", "a..a#o", "..o#o.", "..#o..", "......", "..#o.."),
    "[": (0, "##o", "#o.", "#o.", "#o.", "#o.", "#o.", "##o"),
    "]": (0, "o##", ".o#", ".o#", ".o#", ".o#", ".o#", "o##"),
    "%": (0, "o#o..#a", "#.#.a#.", "o#o.#a.", "...o#..", "..a#.o#o", "..#a.#.#", ".a#..o#o"),
}
LEVELS = {".": 0, "a": 76, "o": 196, "#": 255}
ACCENTS = {"acute": (".o#", "o#."), "tilde": ("o##.#", "#.##o"), "diaeresis": ("#o.#o",)}
COMPOSED = {
    "á": ("a", "acute"), "é": ("e", "acute"), "í": ("i", "acute"), "ó": ("o", "acute"),
    "ú": ("u", "acute"), "ñ": ("n", "tilde"), "ü": ("u", "diaeresis"),
    "Á": ("A", "acute"), "É": ("E", "acute"), "Í": ("I", "acute"), "Ó": ("O", "acute"),
    "Ú": ("U", "acute"), "Ñ": ("N", "tilde"), "Ü": ("U", "diaeresis"),
}

CAP_TOP = 3        # Rows kept above the capitals for their accents.
CAP_HEIGHT = 7
X_HEIGHT_ROW = 2   # First row of a lowercase body, from the capital height.
HEIGHT = CAP_TOP + CAP_HEIGHT + 3
LINE_HEIGHT = 16   # The game stacks these phrases in 16-row cells.
SPACE_ADVANCE = 3
PIXEL_ASPECT = 0.625  # 512x240 shown at 4:3: width of a texel over its height.


def read_atlas(disc, name):
    lba, offset, size, digest = ATLASES[name]
    data = bytearray()
    for sector in range(lba, lba + (offset + size + 2047) // 2048):
        disc.seek(sector * SECTOR)
        raw = disc.read(SECTOR)
        if len(raw) != SECTOR or raw[:12] != SYNC or raw[15] != 2:
            raise ValueError("this is not a raw 2352-byte track of a PlayStation disc")
        data += raw[24:24 + 2048]
    tim = bytes(data[offset:offset + size])
    if hashlib.sha256(tim).hexdigest() != digest:
        raise ValueError("the table lettering does not match Backstreet Billiards USA (SLUS-00659)")
    clut_size = struct.unpack_from("<I", tim, 8)[0]
    colors = struct.unpack_from("<16H", tim, 20)
    words, rows = struct.unpack_from("<HH", tim, 8 + clut_size + 8)
    pixels = tim[8 + clut_size + 12:]
    alpha = [level(color) for color in colors]
    stride = words * 2
    return [[alpha[index] for byte in pixels[y * stride:(y + 1) * stride]
             for index in (byte & 15, byte >> 4)] for y in range(rows)]


def level(color):
    """Ink of a palette entry. The brightest channel also reads the red phrases."""
    light = max(color & 31, color >> 5 & 31, color >> 10 & 31)
    if light < 6:  # Transparent, or the dark edge around each phrase.
        return 0
    return LEVELS["a" if light < 20 else "o" if light < 31 else "#"]


def trim(rows):
    used = [x for x in range(len(rows[0])) if any(row[x] for row in rows)]
    if not used:
        raise ValueError("empty letter")
    return [row[used[0]:used[-1] + 1] for row in rows]


def place(rows, top):
    """Put a drawing in a full cell; top counts from the capital height."""
    width = max(map(len, rows))
    cell = [[0] * width for _ in range(HEIGHT)]
    for y, row in enumerate(rows):
        cell[CAP_TOP + top + y][:len(row)] = row
    return trim(cell)


def paint(lines):
    return [[LEVELS[mark] for mark in line] for line in lines]


def accented(base, name, capital):
    cell = [row[:] for row in base]
    if not capital:  # Also removes the dot of the i.
        for y in range(CAP_TOP + X_HEIGHT_ROW):
            cell[y] = [0] * len(cell[y])
    mark = paint(ACCENTS[name])
    gap = max(0, len(mark[0]) - len(cell[0]))
    cell = [[0] * (gap // 2) + row + [0] * (gap - gap // 2) for row in cell]
    left = (len(cell[0]) - len(mark[0]) + 1) // 2
    # One empty row between the letter and its accent.
    top = CAP_TOP + (0 if capital else X_HEIGHT_ROW) - 1 - len(mark)
    for y, row in enumerate(mark):
        cell[top + y][left:left + len(row)] = row
    return trim(cell)


def build(disc):
    atlases = {name: read_atlas(disc, name) for name in ATLASES}
    font = {}
    for char, (name, first, last, top) in DISC.items():
        rows = CAP_HEIGHT + (3 if char in DESCENDING else 0)
        font[char] = place([row[first:last + 1] for row in atlases[name][top:top + rows]], 0)
    for char, (top, *lines) in DRAWN.items():
        font[char] = place(paint(lines), top)
    font["q"] = [row[::-1] for row in font["p"]]
    for char, source in (("¿", "?"), ("¡", "!")):
        body = font[source][CAP_TOP:CAP_TOP + CAP_HEIGHT]
        font[char] = place([row[::-1] for row in reversed(body)], X_HEIGHT_ROW)
    for char, (base, accent) in COMPOSED.items():
        font[char] = accented(font[base], accent, char.isupper())
    return font


def header(font):
    width = max(len(cell[0]) for cell in font.values())
    out = [
        "// Backstreet Billiards PC port by djultra64.",
        "// Generated by scripts/extract_hud.py from the local game disc. Do not publish.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace billiards::hud {",
        "",
        f"inline constexpr int kWidth = {width};",
        f"inline constexpr int kHeight = {HEIGHT};",
        f"inline constexpr int kLineHeight = {LINE_HEIGHT};",
        f"inline constexpr int kCapTop = {CAP_TOP};",
        f"inline constexpr int kCapHeight = {CAP_HEIGHT};",
        f"inline constexpr int kBaseline = {CAP_TOP + CAP_HEIGHT}; // First row below the capitals.",
        f"inline constexpr int kSpaceAdvance = {SPACE_ADVANCE};",
        f"inline constexpr float kPixelAspect = {PIXEL_ASPECT}f; // Texel width / height.",
        "",
        "struct Letter {",
        "    std::uint32_t code;",
        "    std::uint8_t advance;",
        "    std::uint8_t ink[kWidth * kHeight];",
        "};",
        "",
        "// Sorted by code.",
        "inline constexpr Letter letters[] = {",
    ]
    for char in sorted(font):
        cell = font[char]
        out.append(f"    {{0x{ord(char):04X}, {len(cell[0]) + 1}, {{")
        for row in cell:
            out.append("        " + "".join(f"{ink}," for ink in row + [0] * (width - len(row))))
        out.append("    }},")
    out += ["};", "", "} // namespace billiards::hud", ""]
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bin", type=Path, required=True, help="data track (.bin) of SLUS-00659")
    parser.add_argument("--out", type=Path, required=True, help="private C++ header to write")
    args = parser.parse_args()
    try:
        with args.bin.open("rb") as disc:
            text = header(build(disc))
        args.out.parent.mkdir(parents=True, exist_ok=True)
        partial = args.out.with_name(args.out.name + ".tmp")
        partial.write_text(text, encoding="ascii", newline="\n")
        os.replace(partial, args.out)
    except (OSError, ValueError) as error:
        sys.exit(f"extract_hud: {error}")


if __name__ == "__main__":
    main()
