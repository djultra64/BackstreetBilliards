#!/usr/bin/env python3
"""Stage a portable PC build. All game media must come from the player."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
from urllib.request import urlopen
import zipfile

from build import CHD_SHA, ENGINE, ROOT, verify

PRODUCT = "BackstreetBilliards"
VERSION = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
UI = ROOT / "recomp-ui"
APPIMAGE = ROOT / "packaging/appimage"
RUNTIME_URL = "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
RUNTIME_SHA = "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"


def copy(src, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dest)


def notices(stage, build):
    folder = stage / "licenses"
    shutil.copytree(ENGINE / "runtime/licenses", folder)
    for name in ("LICENSE", "PERMISSIONS.md", "THIRD_PARTY_ATTRIBUTION.md"):
        copy(ENGINE / name, folder / ("psxrecomp-" + name))
    for file in (ENGINE / "external/shared-cores").glob("*/LICENSE*"):
        if file.is_file():
            copy(file, folder / file.parent.name / file.name)
    copy(UI / "LICENSE", folder / "recomp-ui-LICENSE")
    copy(UI / "src/third_party/imgui/LICENSE.txt", folder / "Dear-ImGui-LICENSE.txt")
    copy(UI / "assets/common/fonts/NOTICE.md", folder / "Fonts-NOTICE.md")
    copy(ROOT / "src/port/fonts/OFL.txt", folder / "BreeSerif-OFL.txt")
    for notice in (ROOT / "src/port/fonts").glob("*-OFL.txt"):
        copy(notice, folder / notice.name)
    for group in ("fonts", "assets", "static", "windows"):
        if group != "windows" or build.name == "windows":
            shutil.copytree(ENGINE / "tools/release/licenses" / group, folder / group)
    achievements = build / "_deps/recomp_achievements-src"
    copy(achievements / "LICENSE", folder / "RecompAchievements-LICENSE.txt")
    copy(achievements / "sdk/third_party/rcheevos/LICENSE", folder / "rcheevos-LICENSE.txt")
    copy(achievements / "sdk/third_party/cjson/LICENSE", folder / "cJSON-LICENSE.txt")
    copy(ROOT / "src/audio/THIRD_PARTY_NOTICES.txt", folder / "Audio-NOTICES.txt")
    copy(ROOT / "src/native/THIRD_PARTY_NOTICES.txt", folder / "FidelityFX-FSR-NOTICES.txt")
    sdl = build / "_deps/sdl3-src"
    if (sdl / "LICENSE.txt").is_file():
        copy(sdl / "LICENSE.txt", folder / "SDL3-LICENSE.txt")
        copy(sdl / "src/hidapi/LICENSE-bsd.txt", folder / "HIDAPI-LICENSE.txt")
    elif os.environ.get("PSX_SDL3_SOURCE_DIR"):
        copy(Path(os.environ["PSX_SDL3_SOURCE_DIR"]) / "LICENSE.txt", folder / "SDL3-LICENSE.txt")
    else:
        raise SystemExit("Set PSX_SDL3_SOURCE_DIR to the SDL3 source checkout for its notice.")


def archive_owner(info):
    # Keep the build machine's account out of the package metadata.
    info.uid = info.gid = 0
    info.uname = "djultra64"
    info.gname = ""
    return info


def archive(stage, target):
    # Store the manifest and executable at the archive root on both systems.
    if target == "linux":
        path = stage.parent / (stage.name + ".tar.gz")
        with tarfile.open(path, "x:gz", compresslevel=2) as out:
            for entry in sorted(stage.iterdir()):
                out.add(entry, arcname=entry.name, filter=archive_owner)
    else:
        path = stage.parent / (stage.name + ".zip")
        with zipfile.ZipFile(path, "x", compresslevel=5) as out:
            for file in sorted(stage.rglob("*")):
                if file.is_file():
                    encoding = zipfile.ZIP_STORED if file.suffix == ".xz" else zipfile.ZIP_DEFLATED
                    out.write(file, file.relative_to(stage).as_posix(), compress_type=encoding)
    print(path)


def appimage_runtime():
    path = ROOT / "build/appimage/runtime-x86_64"
    if not path.is_file():
        path.parent.mkdir(parents=True, exist_ok=True)
        with urlopen(RUNTIME_URL, timeout=60) as response:
            path.write_bytes(response.read())
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != RUNTIME_SHA:
        raise SystemExit(f"Unexpected AppImage runtime at {path}")
    return data


def appimage(stage):
    """Pack the staged folder as a type-2 AppImage: the pinned runtime, then a SquashFS image."""
    path = stage.parent / (stage.name + ".AppImage")
    folder = stage.parent / "AppDir"
    shutil.copytree(stage, folder / "usr/bin", ignore=shutil.ignore_patterns("recomplauncher.json"))
    copy(APPIMAGE / "runtime-LICENSE.txt", folder / "usr/bin/licenses/AppImage-runtime-LICENSE.txt")
    copy(stage / "recomplauncher.json", folder / "recomplauncher.json")
    for name in ("AppRun", "backstreet-billiards.desktop"):
        copy(APPIMAGE / name, folder / name)
    (folder / "AppRun").chmod(0o755)
    # RecompLauncher unpacks the image and looks for a program named in recomplauncher.json.
    (folder / PRODUCT).symlink_to("AppRun")
    for name in ("backstreet-billiards.png", ".DirIcon"):
        copy(ROOT / "packaging/icon/psxrecomp.png", folder / name)
    image = stage.parent / "payload.squashfs"
    subprocess.run(["mksquashfs", folder, image, "-root-owned", "-noappend", "-no-xattrs",
                    "-comp", "zstd", "-quiet", "-no-progress"], check=True)
    with path.open("xb") as out, image.open("rb") as payload:
        out.write(appimage_runtime())
        shutil.copyfileobj(payload, out)
    path.chmod(0o755)
    image.unlink()
    shutil.rmtree(folder)
    print(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=["linux", "windows"])
    parser.add_argument("--chd", type=Path, help="Verify a local US image without including it")
    parser.add_argument("--ffmpeg-cache", type=Path, default=ROOT / "build/ffmpeg")
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--archive", action="store_true")
    args = parser.parse_args()
    windows = args.target == "windows"
    system = "Windows" if windows else "Linux"
    suffix = ".exe" if windows else ""
    build = ROOT / "build" / ("windows" if windows else "release")
    stage = args.out.resolve() / f"{PRODUCT}-{VERSION}-{system}-x86_64"
    if stage.exists():
        parser.error(f"Already exists. Choose a fresh --out directory to protect saved games in {stage}.")
    if args.chd:
        verify(args.chd, CHD_SHA)
    decoder = args.ffmpeg_cache / args.target
    track = "Backstreet Billiards (USA).chd"
    copy(build / (PRODUCT + suffix), stage / (PRODUCT + suffix))
    copy(build / "psx_game_version.txt", stage / "psx_game_version.txt")
    copy(build / (PRODUCT + ".execution.json"), stage / (PRODUCT + ".execution.json"))
    for name in ("assets", "bios", "mods/bundled"):
        # Pre-0.2 development builds may have a stale copy of the now
        # embedded Bree Serif alongside the SDK's own font assets.
        ignore = shutil.ignore_patterns("BreeSerif-Regular.ttf") if name == "assets" else None
        shutil.copytree(build / name, stage / name, ignore=ignore)
    for package in ("bb.high-refresh", "bb.music-menu", "bb.native-widescreen"):
        if not (stage / "mods/bundled" / package / "1.0.0/manifest.toml").is_file():
            raise SystemExit(f"Missing package {package}")
    notices(stage, build)
    copy(decoder / ("ffmpeg" + suffix), stage / "tools" / ("ffmpeg" + suffix))
    copy(decoder / "FFmpeg-LGPL-2.1.txt", stage / "licenses/FFmpeg-LGPL-2.1.txt")
    copy(ROOT / "scripts/build_audio_tool.sh", stage / "licenses/FFmpeg/build_audio_tool.sh")
    copy(args.ffmpeg_cache / "ffmpeg-8.1.4.tar.xz", stage / "licenses/FFmpeg/ffmpeg-8.1.4.tar.xz")
    copy(ROOT / "scripts/play-en.txt", stage / "play-en.txt")
    config = (build / "game.toml").read_text(encoding="utf-8")
    config, n = re.subn(r'^disc = "[^"]+"$', f'disc = "disc/{track}"', config, flags=re.M)
    if n != 1:
        raise SystemExit("No unique disc path in game.toml")
    (stage / "game.toml").write_text(config, encoding="utf-8")
    # Keep the standalone disc path as a fallback. Easy Setup supplies its
    # own path on every launch. A release must never contain either copy.
    manifest = ROOT / "recomplauncher.json"
    profile = json.loads(manifest.read_text(encoding="utf-8"))
    programs = profile["start"]["program"]
    if PRODUCT + suffix not in programs or f"{PRODUCT}-x86_64.AppImage" not in programs:
        raise SystemExit("RecompLauncher profile is missing this platform's executable")
    copy(manifest, stage / manifest.name)
    for file in stage.rglob("*"):
        path = file.relative_to(stage)
        if path.parts[0] in {"saves", "disc", "recompdata"} or file.name in {
            "settings.toml", "state.toml", "disc.cfg", "input.ini", "keybinds.ini",
        } or (file.suffix.lower() in {".bin", ".chd", ".cue", ".iso", ".mcd", ".keys"}
              and path.as_posix() != "bios/openbios.bin"):
            raise SystemExit(f"Unexpected player data in package: {path}")
    if not windows:
        for executable in (stage / PRODUCT, stage / "tools/ffmpeg"):
            executable.chmod(0o755)
    print(stage)
    if args.archive:
        archive(stage, args.target)
        if not windows:
            appimage(stage)


if __name__ == "__main__":
    main()
