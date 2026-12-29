#!/usr/bin/env python3
"""Build the private SLUS-00659 port from a local disc, with pinned dependencies."""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PINS = {
    "psxrecomp": "229ab6d9ba693bf2f021b5cdce28e8b18abe57a7",
    "recomp-ui": "809838c623b526032a841ad6513312cf32e4c4ed",
}
ENGINE = ROOT / "psxrecomp"
DISC = ROOT / "game/Backstreet Billiards"
TRACK_SHA = "226cc5953454710b12015ab3ffff1989e59ca10282a53dce5c44df23a30a8cc2"
CHD_SHA = "3d61f512e206657aaa33d986c533ae169707a4829911d740a5fe77b07a43b8a7"


def run(*cmd, cwd=ROOT):
    print("+", subprocess.list2cmdline(list(map(str, cmd))), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def verify(path, digest):
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != digest:
            raise SystemExit(f"Unexpected disc image at {path}. Expected the US SLUS-00659 dump.")


def dependency(name, pin):
    dest = ROOT / name
    if not dest.exists():
        run("git", "clone", "--no-checkout", "--depth=1", "--single-branch",
            f"https://github.com/RetroPortingToolKit/{name}.git", dest)
        if subprocess.run(["git", "cat-file", "-e", pin + "^{commit}"], cwd=dest,
                          capture_output=True).returncode:
            run("git", "fetch", "--depth=1", "--no-tags", "origin", pin, cwd=dest)
        run("git", "checkout", "--detach", pin, cwd=dest)
    if not (dest / ".git").exists():
        raise SystemExit(f"{dest} must be a checkout of {name} at {pin}")
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=dest, text=True).strip()
    if head != pin:
        raise SystemExit(f"Keep your changes in {dest} and select commit {pin} before building.")
    run("git", "submodule", "update", "--init", "--recursive", "--depth", "1",
        "--jobs", "4", cwd=dest)


def remove_old_menu_hook():
    # A previously patched 0.3 SDK still calls the removed shortcut from main.cpp.
    source = ENGINE / "runtime/src/main.cpp"
    data = source.read_bytes()
    declaration = b'extern "C" int bb_input_menu_chord();\n'
    call = (b"    if (const int title_chord = bb_input_menu_chord(); title_chord >= 0)\n"
            b"        return title_chord;\n")
    if data.count(declaration) == 1 and data.count(call) == 1:
        source.write_bytes(data.replace(declaration, b"").replace(call, b""))


def patch_engine():
    # Apply in an explicit order. Some patches touch the same source file.
    base = ROOT / "patches"
    remove_old_menu_hook()
    for file in ("engine/overlay-floor", "engine/diagnostics-opt-out", "engine/music-bus",
                 "engine/title-host", "input/psxrecomp-controller", "input/psxrecomp-prompts",
                 "engine/menu-service", "engine/native-gameplay", "engine/startup",
                 "engine/save-messages", "engine/recomplauncher"):
        if file == "engine/native-gameplay":
            run(sys.executable, base / "cadence/apply.py", ENGINE)
        patch = base / (file + ".patch")
        if subprocess.run(["git", "apply", "--reverse", "--check", patch],
                          cwd=ENGINE, capture_output=True).returncode:
            run("git", "apply", "--check", patch, cwd=ENGINE)
            run("git", "apply", patch, cwd=ENGINE)


def main():
    if sys.version_info < (3, 11):
        raise SystemExit("Python 3.11 or newer is required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=["linux", "windows"],
                        default="windows" if os.name == "nt" else "linux")
    parser.add_argument("--disc", type=Path, default=DISC / "Backstreet Billiards.cue")
    parser.add_argument("--jobs", "-j", type=int, default=min(8, os.cpu_count() or 1))
    parser.add_argument("--prepare-only", action="store_true", help="Check out and patch both SDKs")
    parser.add_argument("--reuse-generated", action="store_true",
                        help="Use the SLUS-00659 C sources from a previous build of this revision")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("Expected at least one job")
    if os.name == "nt" and args.target == "linux":
        parser.error("Build the Linux target on Linux")
    for name, pin in PINS.items():
        dependency(name, pin)
    patch_engine()
    if args.prepare_only:
        return
    os.environ.setdefault("CMAKE_GENERATOR", "Ninja")
    os.environ["CMAKE_BUILD_PARALLEL_LEVEL"] = str(args.jobs)
    if not args.reuse_generated:
        disc = args.disc.resolve(strict=True)
        if disc.suffix.lower() == ".cue":
            verify(disc.with_suffix(".bin"), TRACK_SHA)
        elif disc.suffix.lower() == ".bin":
            verify(disc, TRACK_SHA)
        else:
            parser.error("Generate from the original US BIN/CUE. The packaged runtime accepts the CHD.")
        run(sys.executable, ENGINE / "tools/title.py", "generate",
            "--project-root", ROOT, "--disc", disc, "--jobs", str(args.jobs))
    if not (ROOT / "build/generated/game/AOT_STATIC_AUDIT.json").is_file():
        raise SystemExit("Generate the static overlays first")
    build = ROOT / "build" / ("release" if args.target == "linux" else "windows")
    options = ["-DPSXRECOMP_ROOT=" + ENGINE.resolve().as_posix(),
               "-DRECOMP_UI_ROOT=" + (ROOT / "recomp-ui").resolve().as_posix(),
               "-DCMAKE_BUILD_TYPE=Release", "-DPSX_BUILD_MODE=release", "-DPSX_DEBUG_TOOLS=OFF",
               "-DPSXRECOMP_REQUIRE_GAME_C=ON", "-DBUILD_TESTING=OFF", "-DPSX_STATIC_RUNTIME=ON"]
    if args.target == "windows" and os.name != "nt":
        options += ["-DCMAKE_TOOLCHAIN_FILE=" + (ROOT / "cmake/windows-mingw.cmake").as_posix(),
                    "-DCMAKE_EXE_LINKER_FLAGS=-static -static-libstdc++ -static-libgcc"]
    if args.target == "linux":
        options += ["-DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=ON",
                    "-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc -fuse-ld=lld"]
    run("cmake", "-S", ROOT, "-B", build, *options)
    run("cmake", "--build", build, "--config", "Release", "--parallel", str(args.jobs),
        "--target", "psx-runtime")


if __name__ == "__main__":
    main()
