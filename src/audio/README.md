# Local music

## Gamepad browser

Open **Pause → Music**. Music Select uses the street image and display type of the
game menus. The red underline indicates the focused item. A check mark indicates a
queued track and the playback arrow shows which track is currently playing.
Up and down scroll the list, with hold acceleration. Left and right change volume.
The controller shortcuts for each tab, including the previous and next track, are
listed in the [player guide](../../scripts/play-en.txt).

The game's active logical bindings drive both the actions and the button artwork.
On entry the screen waits for held controls to be released. Files and Playlist have
separate cursors. Returning to a folder restores focus by path, even after a refresh.
The browser starts in the OS music folder, then tries the conventional Music
directory on Linux and finally the home directory. Options → Locations includes
Windows drives and the Linux filesystem root. Filenames keep their spelling.
Built-in labels and messages follow the language selected in the main menu.

Play now queues and plays the file. Add to playlist queues it without interrupting
playback. Queued files can be located in Playlist with the same action. Adding
a folder asks before scanning subfolders. The scan ignores directory symlinks
and Windows junctions. Back cancels an active scan. The playlist and volume
last for the session. Playback advances at EOF and stops on a decoder or device
error. The player can move to the next track if one is available.

## Integration

Attach the model after `psxrecomp_add_title()` with the same SDL3 target as the host.

```cmake
include(src/audio/local_music.cmake)
backstreet_target_local_music(psx-runtime SDL3::SDL3)
```

The host creates one `LocalMusic` after SDL audio initialization and keeps it alive
across menu visits. `src/port/music_navigation.cpp` calls `update()` on the UI
thread, applies completed scans and consumes menu actions. `music_screen.cpp`
renders lists, prompts and dialogs. `music_deck.cpp` draws the two VU meters
from separate stereo RMS windows aligned to the audio queue, before volume gain.

`bb_port_vblank()` polls `isPlaying()`. Only audible playback fades down the
game's background music. Movies and sound effects keep their own mix. The
signal uses actual PCM consumption by the unpaused SDL stream at nonzero
volume, including an estimate for the last device buffer. It expires when
the stream stalls. Disconnect the player before closing SDL audio.

The built-in decoders support MP3, WAV, FLAC, and Ogg Vorbis. Windows uses wide paths for native decoding. Configure retrieves the two SHA-256-pinned source files for miniaudio 0.11.26 and its bundled stb_vorbis 1.22. For an offline configure, set `-DBACKSTREET_MINIAUDIO_SOURCE_DIR=/path/to/decoder-sources` to a directory containing the pinned `miniaudio.h` and `extras/stb_vorbis.c`. Include `THIRD_PARTY_NOTICES.txt` with release distributions.

## Optional FFmpeg

Pass an absolute path to a trusted, locally installed or bundled FFmpeg executable with `setFfmpegExecutable(path)`. Pass an empty path to disable the fallback. The browser probes the executable asynchronously and shows the extra formats supported by that build. M4A uses AAC or ALAC, raw AAC uses ADTS, Opus uses an Ogg container, WMA uses ASF, and AIFF support depends on the included codecs. The native Ogg Vorbis decoder still gets the first chance to open `.ogg` and `.oga` files.

For an audio-only FFmpeg build, include the `fd` input and `pipe` output protocols, the desired `mov`, `aac`, `ogg`, `asf`, and `aiff` demuxers and matching decoders, and the `f32le` muxer with `pcm_f32le` encoding for the current Linux and Windows targets. The game passes a checked, open regular file to FFmpeg as seekable standard input through `fd:`. The path never becomes a command argument. MOV external references are disabled, and Windows UNC paths and mapped network drives are excluded from the fallback. The only output is PCM over a private stdout pipe. If distributing FFmpeg, include the notices and fulfill the terms of the specific build being distributed.

## Music Assistant speaker (Sendspin)

`SendspinPlayer` is the facade `src/port` uses. It exposes a value snapshot and
a few requests and keeps the library headers out of the port. One worker thread
owns a [sendspin-cpp](https://github.com/Sendspin/sendspin-cpp) client with the
player, controller, metadata and artwork roles. While the feature is off the
thread sleeps and nothing touches the network.

The connection is client-initiated. `sendspin_discovery.cpp` sends a one-shot
mDNS query for `_sendspin-server._tcp.local.` on every IPv4 interface and the
client dials the answer, so the game listens on no port. Pairing uses the
dynamic six-digit code. `sendspin_store.cpp` keeps `music-assistant.ini` and
`music-assistant.keys` (mode 0600 on Linux) in the port's preference folder.

`sendspin_output.cpp` owns a separate SDL3 stream. It reports when each block
will be heard, which is what keeps grouped speakers together, and feeds the VU
meters. FLAC and PCM are offered. Opus is left out. When a local track starts,
the client sends `client/leave`; when a stream starts, the local playlist is
paused.

Configure fetches the pinned sources listed in `sendspin.cmake`. For an offline
configure set `-DBACKSTREET_SENDSPIN_SOURCE_DIR=/path` to a directory holding
`sendspin-cpp`, `ArduinoJson`, `micro-flac` (with its submodule),
`IXWebSocket` and `noise-c` at those revisions.

For development only, `BB_SENDSPIN_URL=ws://host:port/sendspin` replaces the
search, so a throwaway server can be tested without touching a real one.

## HTPC smoke check

With the BGM hook wired, use the gamepad to add a folder containing short files you own in MP3, WAV, FLAC, and Ogg Vorbis. Start playback, close the menu, and take a shot. The local track should continue, the game BGM should be suppressed, and the ball sounds should remain audible. Reopen the menu and verify that Pause, zero music volume, Stop, and the final track ending each restore game BGM. Resume or restart between steps and verify the queue advances through the four formats.
