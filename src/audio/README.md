# Local music

After `psxrecomp_add_title()`, attach the module to the game target that owns the pinned recomp-ui Dear ImGui implementation. Pass the same SDL3 target as the runtime.

```cmake
include(src/audio/local_music.cmake)
set(bb_music_sdl SDL3::SDL3)
if(PSX_STATIC_RUNTIME AND TARGET SDL3::SDL3-static)
    set(bb_music_sdl SDL3::SDL3-static)
endif()
backstreet_target_local_music(psx-runtime "${RECOMP_UI_ROOT}" "${bb_music_sdl}")
```

Construct one `backstreet::audio::LocalMusic` from `local_music.h` after SDL audio initialization and keep it alive across menu visits. Call `drawPanel()` inside the existing ImGui window and frame, where it can use the remaining content height. Enable ImGui keyboard and gamepad navigation on that context and let the host SDL3 backend deliver input. The panel uses the backend's existing navigation actions and inherits the host font's glyph coverage.

Call `setLanguage(spanish)` with the front end's current locale and update it when the locale changes. English is the default. The panel renders the controls and their status messages in the selected language. System and decoder diagnostics can also supply their own text.

Poll `isPlaying()` from the game BGM hook while the object is alive. Apply the result to the game's BGM path and keep the game SFX mix active. The signal is based on decoded PCM consumption by the unpaused SDL stream at nonzero music volume. It expires when the stream stalls and includes an estimate for the last device buffer. Keep the object alive until game audio readers have stopped polling, and destroy it before SDL audio shutdown. `stop()` is available on the UI thread for an asynchronous stop.

The browser starts in the OS Music folder with a home-folder fallback. Locations gives access to Windows drives and the Linux filesystem root. Selecting a file adds it. Adding a folder includes subfolders and skips directory symlinks and Windows junctions. Open Playlist to play a specific track or clear the queue. The queue and volume last for the game session. Playback advances at EOF and stops on a decoder or device error, with Next available when there are later tracks.

The built-in decoders support MP3, WAV, FLAC, and Ogg Vorbis. Windows uses wide paths for native decoding. Configure retrieves the two SHA-256-pinned source files for miniaudio 0.11.26 and its bundled stb_vorbis 1.22. For an offline configure, set `-DBACKSTREET_MINIAUDIO_SOURCE_DIR=/path/to/decoder-sources` to a directory containing the pinned `miniaudio.h` and `extras/stb_vorbis.c`. Include `THIRD_PARTY_NOTICES.txt` with release distributions.

## Optional FFmpeg

Pass an absolute path to a trusted, locally installed or bundled FFmpeg executable with `setFfmpegExecutable(path)`. Pass an empty path to disable the fallback. The browser probes the executable asynchronously and shows the extra formats supported by that build. M4A uses AAC or ALAC, raw AAC uses ADTS, Opus uses an Ogg container, WMA uses ASF, and AIFF support depends on the included codecs. The native Ogg Vorbis decoder still gets the first chance to open `.ogg` and `.oga` files.

For an audio-only FFmpeg build, include the `fd` input and `pipe` output protocols, the desired `mov`, `aac`, `ogg`, `asf`, and `aiff` demuxers and matching decoders, and the `f32le` muxer with `pcm_f32le` encoding for the current Linux and Windows targets. The game passes a checked, open regular file to FFmpeg as seekable standard input through `fd:`. The path never becomes a command argument. MOV external references are disabled, and Windows UNC paths and mapped network drives are excluded from the fallback. The only output is PCM over a private stdout pipe. If distributing FFmpeg, include the notices and fulfill the terms of the specific build being distributed.

## HTPC smoke check

With the BGM hook wired, use the gamepad to add a folder containing short files you own in MP3, WAV, FLAC, and Ogg Vorbis. Start playback, close the menu, and take a shot. The local track should continue, the game BGM should be suppressed, and the ball sounds should remain audible. Reopen the menu and verify that Pause, zero music volume, Stop, and the final track ending each restore game BGM. Resume or restart between steps and verify the queue advances through the four formats.
