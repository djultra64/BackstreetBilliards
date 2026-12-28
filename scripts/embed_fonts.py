#!/usr/bin/env python3
"""Embed the fonts and the port's own artwork in portable translation units."""
import sys
from pathlib import Path

# TrueType, OpenType and JPEG.
SIGNATURES = (b"\0\1\0\0", b"OTTO", b"\xff\xd8\xff")


def main():
    output, header, namespace, *resources = sys.argv[1:]
    with Path(output).open("w", encoding="ascii", newline="\n") as source:
        source.write(f'#include "{header}"\nnamespace {namespace} {{\n')
        for arg in resources:
            name, path = arg.split("=", 1)
            content = Path(path).read_bytes()
            if not name.isidentifier() or not content.startswith(SIGNATURES):
                raise ValueError(f"Invalid resource: {arg}")
            source.write(f"static const unsigned char {name}Bytes[] = {{\n")
            for i in range(0, len(content), 32):
                source.write(",".join(map(str, content[i:i+32])) + ",\n")
            source.write(f"}};\nconst std::span<const unsigned char> {name} = {name}Bytes;\n")
        source.write("}\n")


if __name__ == "__main__":
    main()
