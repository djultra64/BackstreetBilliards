# Recomp Achievements

`achievements.cpp` connects the game to
[Recomp Achievements](https://github.com/elripalda/RecompAchievements). It reads the game's RAM once
per VBlank. It only works when RecompLauncher starts the game.

`recomp-achievements.json` is the proposed list: 20 achievements, three time leaderboards and the
"Now playing" line. RecompLauncher hosts it, so it is not in the packages. To publish it:

1. Claim the project at <https://recomplauncher.com/dev>.
2. Change `game` to the ID the catalog gives it. The current value is a placeholder.
3. Upload the list in the [List Builder](https://recomplauncher.com/achievements/make). The
   RecompLauncher team reviews it before turning it on.

To test it without the launcher:

```sh
RL_ACH_TEST=src/achievements/recomp-achievements.json RL_ACH_TEST_LOG=/tmp/achievements.log ./BackstreetBilliards
```

## Game memory

Addresses are offsets in the RAM of `SLUS-00659`.

| Address | Contents |
| --- | --- |
| `0e1bd8` | Mode: 5 match, 7 Story win, 10 trick shots, 17 ending, 19 all 36 shots, 20 Technical cleared |
| `0e1c6c` | Story stage, 0 to 11. Every route goes through 0, one of 1 to 4, one of 5 to 7, and 8 to 11 |
| `0e1aec` | Main menu option. 0 is Story |
| `0e12b4` | Game type |
| `0e12b8`, `0e1dc8`, `0e1d90` | Phase (12 is the result), notice (12 is a player 1 win) and next mode |
| `0c57ec` | Opponent. 0 is a person |
| `0bdb24` to `0bdb28` | One bit per cleared trick shot |
| `0e155c`, `0e1da4`, `0e1b34` | Speed course, stages cleared and total time in hundredths of a second |

Loading a memory card calls `rl_ach_save_loaded`. Restoring a save state marks the rest of the
session as Casual.
