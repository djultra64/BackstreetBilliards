#!/usr/bin/env python3
"""Applies the cadence patches to a writable copy of PSXRecomp 229ab6d.

Usage: python3 apply.py <psxrecomp directory>

Works before or after the port's other patches, and on a copy that already has
some of these. Every patch is checked first, so a mismatch changes nothing.
"""
import os
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent


def git_apply(root, patch, *options):
    # Without the ceiling, git would resolve paths against a repository around root.
    environment = dict(os.environ, GIT_CEILING_DIRECTORIES=str(root.parent))
    return subprocess.run(["git", "apply", "--ignore-whitespace", *options, str(patch)],
                          cwd=root, env=environment, capture_output=True, text=True)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = pathlib.Path(sys.argv[1]).resolve()
    if not (root / "runtime/src/presentation_gpu.inc").is_file():
        sys.exit(f"cadence: {root} is not a PSXRecomp tree")
    pending = []
    for patch in sorted(HERE.glob("*.patch")):
        if git_apply(root, patch, "--check", "--reverse").returncode == 0:
            print(f"cadence: {patch.name} already applied")
            continue
        check = git_apply(root, patch, "--check")
        if check.returncode != 0:
            sys.exit(f"cadence: {patch.name} does not fit this tree; nothing was changed\n"
                     f"{check.stderr}")
        pending.append(patch)
    for patch in pending:
        result = git_apply(root, patch)
        if result.returncode != 0:
            sys.exit(f"cadence: {patch.name} failed\n{result.stderr}")
        print(f"cadence: {patch.name} applied")


if __name__ == "__main__":
    main()
