# Combined patch for Generals and Zero Hour

This branch is a **modified version** of [GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode) by TheSuperHackers,
which is based on the source code released by Electronic Arts. It was modified in December 2026.

It is neither the original game nor a build of that project, and it is not affiliated with or endorsed by Electronic Arts.
You need your own copy of the game. The license is the same as before, see [LICENSE.md](LICENSE.md).

Large parts of the changes were written with AI (Claude).

## What it adds

| Change | Branch |
|---|---|
| Units keep moving smoothly at the refresh rate of the monitor | `feature/high-refresh-rate` |
| The camera zooms out further. Contains pull request 3813 of the project | `feature/camera-zoom-out` |
| Up to 99 units in a production queue | `feature/production-queue` |
| Builders are released after a build order, and the next idle one is selected | `feature/builder-selection` |
| Faster route searches that also use other processor cores | `feature/pathfinding` |
| Job system and skinning on all processor cores | `feature/job-system` |
| Up to 4 GB of memory instead of 2 GB | `feature/large-address-aware` |
| No crash or black screen when GenTool is installed. GenTool itself is not used | `feature/skip-gentool` |
| A log of display and memory problems, `DiagnosticLog.txt` in the user data folder | `feature/memory-and-logging` |
| Step by step comparison of replays | `feature/simulation-trace` |
| No endless display resets in fullscreen | Pull request 3656 of the project |

## Settings

In `Options.ini` in the user data folder of the game.

| Setting | Default | Values |
|---|---|---|
| `RenderFpsLimit` | `auto` | `auto` (rate of the monitor), a number from 30, `unlimited`, or `0` (tied to the game speed like the original) |
| `CameraZoomOutLimit` | `200` | 100 to 400 percent of the normal height. Players in online matches always get 100 |
| `ProductionQueueLimit` | `30` | 9 to 99. Online matches always use 9 |
| `DeselectBuilderAfterOrder` | `yes` | `yes` or `no`, also in the options menu |
| `SelectNextBuilderAfterOrder` | `yes` | `yes` or `no`, also in the options menu |

## Good to know

- **Online matches are not tested.** Use the same build on every PC. Playing with people who use the original game may not work.
- The original game cannot play replays of new skirmish matches from this version.
- It builds with Visual Studio 2022, VC6 and MinGW-w64, all for 32 bit. Only the Visual Studio 2022 version was played.
