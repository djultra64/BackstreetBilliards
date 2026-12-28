#!/usr/bin/env python3
"""Embed the original font files in one portable translation unit."""
import sys
from pathlib import Path


def main():
    output, *fonts = sys.argv[1:]
    with Path(output).open("w", encoding="ascii", newline="\n") as source:
        source.write('#include "input/font_data.hpp"\nnamespace billiards::hud::data {\n')
        for arg in fonts:
            name, path = arg.split("=", 1)
            content = Path(path).read_bytes()
            if not name.isidentifier() or content[:4] not in (b"\0\1\0\0", b"OTTO"):
                raise ValueError(f"Invalid font resource: {arg}")
            source.write(f"static const unsigned char {name}Bytes[] = {{\n")
            for i in range(0, len(content), 32):
                source.write(",".join(map(str, content[i:i+32])) + ",\n")
            source.write(f"}};\nconst Font {name} = {name}Bytes;\n")
        source.write("}\n")


if __name__ == "__main__":
    main()
