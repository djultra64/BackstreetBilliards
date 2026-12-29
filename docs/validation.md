# Backstreet Billiards 0.5.5 test record

Updated December 29, 2026 · PC port by djultra64

## Starting from RecompLauncher in 0.5.5

The AppImage has `BackstreetBilliards` at its root, a link to `AppRun`. RecompLauncher looks for it
by the name in its profile. The image was unpacked and started through that link on Linux: the game
started and wrote its data to the launcher's folder. It was not tested inside RecompLauncher.

## Native Windows in 0.5.4

The ZIP was opened on Windows 11 with an RTX 2060. The game drew about 3400 frames in 32
seconds and closed with code 0. Nobody looked at the picture or played a match.

## Menu hints in 0.5.3

Select and Back stay steady, smaller and at the bottom right. Three moments of the main menu
and the Options screen were checked in a Linux session.

## Filters, sounds and buttons in 0.5.2

December 29, 2026, in a Linux session on the test PC with no visible windows.

- **Filters.** The same picture was captured with all four filters in the menu, at the table and
  in the story. Before, the menu and the story always used the same enhancement. Now the four can
  be told apart. The change is subtle at the table because many surfaces are redrawn in high
  resolution.
- **Apply.** The filter chosen in Display was saved and changed the picture at once.
- **Sounds.** In Display, moving, changing a value, confirming and going back called the game's
  sound routine. The audio output was not listened to.
- **Language.** With no saved language and the system in Spanish, the game opened in English.
- **Back with B.** The default mapping changed. It was not tested with a physical controller.

## AppImage, logs and achievements in 0.5.0

December 29, 2026. The tests ran on the Linux test PC without showing windows on its screen.

- **AppImage.** It started both mounted and unpacked, with the working directory in another folder
  and without `APPIMAGE`. The checksums of all unpacked files were the same before and after, and
  everything the game wrote stayed in the data folder. The executable needs glibc 2.35 at most.
- **Choosing the disc (0.5.1).** 0.5.0 closed without a message if it could not find the disc. Now
  it opens a file window. The CHD was chosen in the KDE window and the game reached the title. It
  also started with a simulated Zenity, and did not ask again the next time.
- **Windows.** The package started with Proton 10 and got into the game. It wrote its data and log
  to a path with accented letters and did not change its own folder. It was not tested on native
  Windows.
- **Logs.** With 15 old logs and one recent, ten sessions were left after starting.
- **Achievements.** The library accepted the 20 rules and the three leaderboards. The values the
  game uses in each case were written to memory and each rule fired once. A loss did not give the
  victory achievement. With a simulated launcher the game connected and loaded the test list.
  Still to do: earn each achievement by playing, and test with RecompLauncher.
- The profile passed the official schema again.

## Motion and languages in 0.4.0

Technical mode was measured in a Linux diagnostic session, with a 1280×720 window, the table at
1707×960, MSAA 4× and the 120 Hz setting. The renderer's counter told the game's own scenes apart
from the extra views. The capture intervals start and end between frames.

| Section | Duration | Game frames drawn | Extra views |
| --- | ---: | ---: | ---: |
| Opening camera orbit | 2.205 s | 132 | 132 |
| Cue motion with the power meter active | 2.408 s | 145 | 145 |
| Still view before choosing the power | 1.505 s | 91 | 0 |

The [Nine Ball test](../src/native/camera.md) compared the same movements before and after the
change at 1080p. The game's memory matched byte for byte at eleven checkpoints, including a full
shot.

The engine could prepare every scene in the Technical intervals. Changing the cue tilt with a
controller was also checked. The figures describe the renderer on the Linux test PC. The ROG Ally X
display has yet to be measured.

All six languages were selected from Options. The display settings, controls, start of the story,
saving, power meter, pause and the three Music tabs were reviewed. With virtual Xbox, PlayStation
and Switch controllers, the south button advanced the dialogue and the prompt showed A, Cross and B
respectively. Pressing Back and the left stick click together left the main menu in place.

In the Linux and Windows packages (the latter under Wine), the keyboard reached the last row of the
main menu, quitting was confirmed and the process ended correctly.

Starting 0.4.0 was tested on a native Windows PC before the last editor change. The game created
its OpenGL context on the RTX 2060, finished the first load in 7.75 s and ended with code 0. The
window was hidden and audio was off. This check does not measure how smooth it looks on screen.

The 18 Demonstration lessons were reviewed in Spanish, and lessons 2 to 18 in the other five
languages. On Linux, the Trick Shot editor showed the 16 balls, the eight positions and the loading
notice in Spanish. The catalog check covers columns, keys and buttons. Each Story dialogue still
has to be reviewed in context in each language.

## Menu, Cochabamba and RecompLauncher

The nine rows of the main menu were checked in Spanish, along with the position of the last row
inside the black stroke. The city behind the two large windows was reviewed in two views of the
Nine Ball opening orbit in Cochabamba. The new view uses the same background plane for both and
keeps the full frame of the right window.

The profile passed RecompLauncher's official schema with JSON Schema Draft 7. The local track
matched `game.toml` (456553776 bytes, CRC32 `9c7177e7`). The TAR.GZ and the ZIP have the profile at
the root, the platform's program and OpenBIOS. Both files' checksums were verified, as was the
absence of disc images, saves, preferences and pairing keys.

On Linux, the profile's arguments were reproduced with an external CHD, a path with spaces,
`APPDIR` set and `APPIMAGE` absent. The first load finished and the saves were created in
`recompdata/saves`. Another run without the launcher's arguments or variables used the CHD in
`disc/` and `saves/`. Both used a hidden window and ended with code 0. The Windows integration was
built and inspected in the ZIP. It was not tested in the RecompLauncher app, in Proton or on a
Steam Deck.

The startup, table and menu sections below were measured with 0.2.0. Those about Story, Music
Assistant and saved games belong to 0.3.0.

## Startup

The Linux test PC first built Linux x86-64 on Ubuntu 24.04 and then Windows x86-64 with MinGW-w64.
Both packages were extracted to separate folders with their own save directories, OpenBIOS and the
CHD of the USA release `SLUS-00659`. The [earlier test record](validation-0.1.0.md) has the
comparison between the CHD and the original BIN track.

The following intervals were measured on that PC with a Radeon RX 9070 XT. Diagnostic measurements
begin when the process starts, and release measurements when it enters `main`. They end when the
title accepts Start. Reading the memory cards after pressing Start is not included.

| Cold run | Time to Start |
| --- | ---: |
| Linux diagnostic build, before optimizing | 42.846 s |
| Same setup, without reading the whole CHD to resolve the modules | 32.362 s |
| Same setup, with the early phase accelerated | 5.808 s |
| Final Linux package | 4.719 s |
| Final Windows package, Proton 10 Wine on Linux | 4.844 s |

These are single observations. The time depends on the processor, storage and system. Wine's
internal clock leaves out the startup of the compatibility environment. The Windows PC was busy, so
Windows checks for this version were limited to Wine.

The three diagnostic captures reached the same title state at VBlank 1970, with mode 1, counter
241, animation 7 and brightness 128. In the accelerated run, 360 VBlanks passed after the title
between about 8.951 and 14.965 s, which keeps the NTSC pace. The Linux package answered Start by
moving to mode 2. On Windows under Wine, the memory card screen and the Mode Select menu were also
seen.

The original module check took 10.508 s to decompress and process every sector of the disc. The
included modules are declarative and do not depend on that full read. The SDK now uses its path for
modules that do not depend on the content. The serial check uses BOOT in `SYSTEM.CNF` and keeps the
fallback search if the expected identification is missing. The packaging script still verifies the
full CHD.

The [startup acceleration](../patches/engine/startup.patch) lets the boot program, the video and the
initialization of `CAROM2.EXE` run. During that interval the HD loading sign is shown and the
accelerated audio output is discarded. The emulator keeps updating the sound processor and the disc
reader. The [title detector](../src/scenes/scenes.cpp) returns control to the usual clock before the
first confirmation. Acceleration also ends when a state is loaded, when another mode starts or when
the 2100 VBlank limit runs out. `BB_FULL_INTRO=1` shows the original introduction. With
`PSX_LAUNCHER_BOOT_TIMING=1`, the engine logs the `host:first_load_complete` mark when it leaves
acceleration.

## Table, camera and power

On Linux, 21 samples of the same shot were compared at the original rate, at 120 Hz in 16:9 and at
120 Hz in 21:9. The three 8736-byte records matched. Their SHA-256 was
`6b14ca5185bf08b2088e5d8b12674cb99849054fea4bfbb71cf7c4b48b3c299d`.

During a section of Trick Shot, 288 presentations were counted in 2.402 s: 144 from the simulation
and 144 extra. That is about 119.9 presentations per second. The figure describes that section on
the Linux test PC. The [trajectory samples](../src/native/trajectory.md) are calculated from the
shot and its contacts. If the engine cannot verify a segment, it keeps the game's position. Replays
use their own clock.

The [confirmed power](../src/native/gauge.md) matched the value shown on the normal rise (30), the
hard fall (56), for both Banking players (28 and 8) and in Trick Shot (20). Independent camera
rotation, centering with the right stick and the active controller's glyphs were reviewed.

## Menus and music

Captures of the title, Mode Select, opponent selection, options, memory cards, pause and notices
were compared with the disc's resources. The port keeps the logo and the photographs. Type is drawn
at the output resolution from embedded fonts. Screens it does not recognize keep the game's own
drawing.

Virtual SDL controllers for Xbox, PlayStation and Switch were used. In Music Select, the checks
covered entering from Pause, choosing files and subfolders, restoring the cursor, changing tabs,
adding without duplicates, pausing and the volume. Clearing a list was also canceled, returning to
the same Pause row. A stereo test signal showed different levels on the two meters. These checks
used virtual audio.

## Story mode

The opening, the map, the scenes with their commands (Look, Talk, Cue, Item, Move and Save), the
portraits, the options, the save messages, the shop and the text before the boss were compared with
the original drawing. Captures were made at 1920×1080, 2560×1080 and 1440×1080 on the Linux test PC,
with both **Story picture** options. If a screen uses a primitive the port cannot represent, the
game's drawing is kept. The Game Over screen was opened by writing the mode to memory. The screens
for a cleared Technical or Trick Shot use the same routine and were not opened. The story was not
played to the end.

**Pool hall frame** was also reviewed at 1280×800. Saving inside the story was completed with the
messages that no longer mention the Memory Card.

## Music Assistant and saved games

Discovery, pairing, reconnection, the current track, the controls, the volume and switching between
sources were checked against a test Sendspin server, with virtual audio. A real Music Assistant
server was not tested, nor the sound, nor staying in sync with other speakers in a group.

The game was saved from the story and from **Save Data**, and the save was loaded after a restart.
The error messages (corrupt data or no space) were not triggered.

0.5.4 fixed the playback clock for Sendspin music. A test program, with the audio server asking for
blocks of 2048 samples, measured 544 jumps of more than 5 ms before the change and none after, with
a largest error of 0.5 ms. The test used silence and did not go through Music Assistant.

Not every combination of table and game type was tried, and the three physical controller families
were not tested. The refresh rate and latency of the ROG Ally X display are outside these
measurements.
