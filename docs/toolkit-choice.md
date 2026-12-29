# Backstreet Billiards · Choosing the PS1 toolkit

December 28, 2026 · Technical evaluation by djultra64

**We chose [RetroPortingToolKit's PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp/tree/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7) with [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui/tree/809838c623b526032a841ad6513312cf32e4c4ed) and OpenGL for this port.** The priority is that the cushions stay steady when the camera moves, the balls keep their shape and the shot lands where the guide points.

## What each option offers

| Tool | Evidence and decision |
| --- | --- |
| [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/README.md#status) | Includes PGXP, widescreen support, OpenBIOS, memory cards and tools for several games. Its [execution model](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/docs/EXECUTION_MODEL.md) recompiles the main program to C, compiles and caches code loaded during play, and keeps a fallback interpreter. It is in beta. |
| [RecompOne](https://github.com/BlackLabelHQ/RecompOne) | Second choice. It uses C# and .NET 10 under the [MIT license](https://github.com/BlackLabelHQ/RecompOne/blob/master/LICENSE). [MediEvil](https://github.com/BlackLabelHQ/MediEvilRecomp/releases) demonstrates PGXP and widescreen. Its authors [document adaptation work of their own](https://github.com/BlackLabelHQ/MediEvilRecomp#how-was-this-made). We preferred to start from PSXRecomp's shared, verifiable features. |
| [PS1Recomp](https://github.com/PS1Recomp/ps1-recomp/blob/49c4a5164149a0b0eeaf1299f7cffa56d5ee1df1/README.md#status) | Its PsyQ analyzer and deterministic replays are useful. It lists one validated game, *Crash Bandicoot*, and incomplete MDEC video decoding. [nihirunoherr's project of the same name](https://github.com/nihirunoherr/PS1Recomp) describes itself as a proof of concept. |
| [ps-recomp](https://github.com/plaught-armor/ps-recomp/blob/main/docs/games.md) | Its PS1 list documents a *Breath of Fire IV* port and the introduction of *Metal Gear Solid*. Less evidence for our graphics goal. |
| [PsyCross](https://github.com/OpenDriver2/PsyCross) and [OpenPETE](https://github.com/tyscorp/openpete) | PsyCross offers PGXP-Z for projects with Psy-Q compatible code. OpenPETE has a renderer made for the *Spyro* trilogy. Both are useful references if the rendering is replaced later. |

The choice assumes free distribution. PSXRecomp uses [PolyForm Noncommercial 1.0.0](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/LICENSE) with [additional permissions](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/PERMISSIONS.md) that rule out charging for access, content or early access. If the framework ever needs a permissive license, reconsider RecompOne. The game's resources are outside these licenses.

## Initial evaluation

PSXRecomp's recompiler [`229ab6d`](https://github.com/RetroPortingToolKit/psxrecomp/commit/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7) was built on Linux x86-64 with GCC 16.2 and CMake 3.31.6. The recomp-ui documentation was reviewed at [`809838c`](https://github.com/RetroPortingToolKit/recomp-ui/commit/809838c623b526032a841ad6513312cf32e4c4ed). The build script pins both revisions.

- **All 39 selected tests passed.** Seven cover code generation, PGXP and discarding objects at the edges. The other 32 cover 3D projection, precision, interface, backgrounds and resolution. Those 32 were built separately and ran without a window, adding the explicit `libm` link in two tests. To run `pgxp_baseline_products`, `libc.a` and `libm.a` were provided in a temporary directory, so the test recognized the standard C and math functions without changes to the framework.
- In an **extra one-vertex test**, the integer coordinate went through 5 positions and PGXP kept the 17 samples spaced ¼ pixel apart. The geometry processor (GTE) state visible to the game matched in all of them. The measurement ends before drawing. During play, the benefit depends on how many vertices can be traced from their projection.
- The alternatives were compared from their documents and published ports. The tests with the Backstreet Billiards disc used PSXRecomp.

<details>
<summary>How subpixel motion was measured</summary>

The [GTE test harness](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/runtime/tests/test_gte_register_access.cpp) was used with identity rotation, center (160, 120), focal length 256 and depth 1024. For each X from 0 to 16, `gte_rtps` ran with and without correction. The full `GTEState` was compared, the projection in register 14 was saved with `gte_precision_store_word` and read with `pgxp_get_precise_vertex`, without using the position cache. Every read returned `PGXP_SRC_DATAFLOW`. At step 7, for example, the game received X = 161 and the renderer could get X = 161.75.

</details>

## Decision for Backstreet Billiards

In the USA release `SLUS-00659`, the initial executable hands control to `CAROM2.EXE`. The project
identifies that second program and generates its code ahead of time. The engine's fallback
interpreter stays available. Startup uses OpenBIOS and the player's CHD.

The first version used [PGXP and texture perspective](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/docs/ENHANCEMENTS.md).
Since 0.2.0, the port's own engine gets the geometry in 3D coordinates before it is projected.
PSXRecomp keeps the clock, the game logic and the reading of the original data. The 16:9 and 21:9
views are available. [High frame rate presentation](../patches/cadence/README.md) uses the
trajectories the game calculates and a camera rendered in real time.

The [test record](validation.md) has the Linux and Windows results and the limits of the checks.
