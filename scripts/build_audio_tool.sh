#!/usr/bin/env bash
# Optional, standalone decoder for the extra local file formats.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
cache=${BB_FFMPEG_CACHE:-"$here/../build/ffmpeg"}
target=${1:-linux}
version=8.1.4
sha256=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
src=ffmpeg-$version
archive=$src.tar.xz
case "$target" in
    linux)   cross=(); exe=ffmpeg ;;
    windows) cross=(--enable-cross-compile --arch=x86_64 --target-os=mingw32
                    --cross-prefix=x86_64-w64-mingw32- --extra-ldflags=-static)
             exe=ffmpeg.exe ;;
    *) echo 'Expected linux or windows' >&2; exit 2 ;;
esac
mkdir -p "$cache/$target"
cd "$cache"
cache=$PWD
if [[ ! -f $archive ]]; then
    curl --fail --location --retry 3 -o "$archive.tmp" "https://ffmpeg.org/releases/$archive"
    mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' "$sha256" "$archive" | sha256sum --check -
if [[ ! -f $src/configure ]]; then tar -xJf "$archive"; fi
cd "$cache/$target"
# Native MP3, WAV, FLAC and Vorbis support lives in the title. This program
# receives one already-open input and emits only stereo float PCM on stdout.
"$cache/$src/configure" "${cross[@]}" --disable-everything --disable-autodetect \
    --enable-small --disable-debug --disable-doc --disable-network --disable-shared \
    --enable-static --disable-avdevice --disable-swscale --disable-programs --enable-ffmpeg \
    --enable-protocol=fd,pipe --enable-demuxer=mov,aac,ogg,asf,aiff \
    --enable-parser=aac,aac_latm,opus --enable-muxer=pcm_f32le --enable-encoder=pcm_f32le \
    --enable-decoder=aac,alac,opus,wmav1,wmav2,wmapro,wmalossless,wmavoice \
    --enable-decoder=pcm_s8,pcm_s16be,pcm_s24be,pcm_s32be,pcm_f32be,pcm_f64be,pcm_s16le,pcm_s24le,pcm_s32le \
    --enable-filter=aformat,anull,aresample,atrim,asetpts
make -j "${JOBS:-6}" "$exe"
cp "$cache/$src/COPYING.LGPLv2.1" "$cache/$target/FFmpeg-LGPL-2.1.txt"
printf 'Built %s\n' "$PWD/$exe"
