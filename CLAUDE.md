# worms_ca — Worms Clan Wars modding

Everything for Worms Clan Wars (Steam, build 01.83.31.37, 32-bit, `H:\Games\SteamLibrary\steamapps\common\Worms Clan Wars`).
Public repo: GitHub `BassGaming/WormsLoader`; players install from its releases.

## Folder → what it is (read only the CLAUDE.md of the folder you work on)
| Folder | What | Details |
|---|---|---|
| `WormsLoader/` | The mod loader (`dinput8.dll` proxy), mod API, overlay Mods menu, network layer, relay server | `WormsLoader/CLAUDE.md` |
| `Reconnect/` | Mod: survive short connection losses in online matches | `Reconnect/CLAUDE.md` |
| `Example/` | Mod template: every setting type + one hotkey | `Example/CLAUDE.md` |
| `Borderless/` | Mod: borderless fullscreen window, no display mode switch | `Borderless/CLAUDE.md` |
| `FpsCap/` | Mod: frame-rate cap (slider + input box) | `FpsCap/CLAUDE.md` |
| `FirstPerson/` | Shelved experiment, not built and not released: camera at the eyes of the worm on turn | `FirstPerson/CLAUDE.md` |
| `LostAchievements/` | Mod: unlock the two Steam achievements that need the dead Team17 servers | `LostAchievements/CLAUDE.md` |
| `SkipIntro/` | Mod: skip the Team17 legal screen, intro movies and title screen | `SkipIntro/CLAUDE.md` |
| `TurnAlert/` | Mod: flash the taskbar when your online turn starts | `TurnAlert/CLAUDE.md` |
| `GameModes/` | Mod: all custom game modes, one at a time, picked by the lobby host. Chaos Mode (a new random effect every round), Battle Royale (shrinking storm), Protect the King, Gun Game (a stronger weapon after every hit), Perk Draft and Perk Vote (players pick effects that add up) | `GameModes/CLAUDE.md` |
| `CustomItems/` | Mod: new weapons (stock-crash bazooka; so far the chart model + asset pipeline) | `CustomItems/CLAUDE.md` |
| `RayTracing/` | Mod: explosions, fire, rockets and lamps on the map as real lights, sun and moon that follow the day cycle, backdrop light, bounce light, debug views | `RayTracing/CLAUDE.md` |
| `DepthView/` | Dev tool: shows the game's depth buffers on screen | `DepthView/CLAUDE.md` |
| `tools/` | `xom.py`: read/write the game's XOM bundles (.bdl/.xom) | docstring in the file |
| `Trace/` | Dev tool: call counter over every exe function, for RE | `Trace/CLAUDE.md` |
| `decomp/` | Reverse engineering notes (addresses, structs) + `find.py` lookup tool | `decomp/README.md` |

## How the loader works (summary)
- The game imports `DINPUT8.dll`; our `dinput8.dll` in the game folder is loaded instead and forwards `DirectInput8Create` to the system DLL. (`opengl32.dll` in the game folder is ReShade — don't touch it.)
- It detects the game from the exe name and the build from PE timestamp + image size (`kGames` table in `WormsLoader/src/loader.h`; only Worms Clan Wars so far). Each mod names its game in `WL_ModInfo.game` (`"WormsClanWars"`, or `"*"` for a mod that uses no exe addresses); mods for another game are skipped. Unknown game or build → no mods load, game runs vanilla.
- It loads `<game>\Mods\<Name>\<Name>.dll` for every folder, sorted by name. Each mod exports `WL_GetModInfo` and `WL_ModInit(const WL_Api*)`, and optionally `WL_ModEarlyInit` (runs at the exe entry point, before the game reads its options). The whole API is `WormsLoader/include/wormsloader.h`.
- A **Mods** button (ImGui overlay) shows on the main menu; the menu key (default Insert, rebindable) opens the same menu on every screen. **Game modes** next to it shows the modes of the `GameModes` mod. The Mods screen lists the mods; a mod's page shows its description, settings and rebindable hotkeys. Settings are saved to `Mods\<Name>\settings.ini`.
- Online: the lobby host publishes its mod-set hash in Steam lobby data. Joiners with a different set are refused, because the game is deterministic lockstep and different mods would desync. Every player publishes their mod list, so everyone sees who has what. Mods flagged `client_only` don't count.
- Log: `<game>\WormsLoader.log`; the 10 sessions before it are `WormsLoader.1.log` (newest) to `WormsLoader.10.log` (loader 1.4.1+).

## Adding a mod
A new game mode is not a mod of its own: see `GameModes/CLAUDE.md`.
1. Copy `Example/` to `<Name>/`, set `name` in `WL_ModInfo` to `<Name>`, and decide `client_only` and `game`.
2. Add `wl_mod(<Name>)` to the root `CMakeLists.txt`.
3. Write `<Name>/CLAUDE.md` (what it hooks, exe addresses, how to test) and add a row to the table above.
4. The DLL's file details (Properties > Details) are filled in by `wl_details` in the root `CMakeLists.txt`; it reads the version from `kInfo` in `<Name>/<name>.cpp`. Author is BassGaming. Blank details set off virus scanners.
5. Bump `version` whenever behaviour that other players see changes; the version is part of the mod-set hash.

## Build / install / test
```
build.bat                 # VS 2019 BuildTools, Win32 Release -> build\out ; runs wl_selftest + relay test
powershell -File install.ps1             # copy dinput8.dll + Mods\* into the game folder
powershell -File install.ps1 -Uninstall  # remove dinput8.dll -> vanilla game
```
Launch: `steam://rungameid/233840`. The game must be closed while installing.

Display options live in `CommonData\local.cfg` (`/W`, `/H`, `/WIN` = windowed, otherwise exclusive fullscreen); the game rewrites it from Video Settings. The Borderless mod works with either mode.

## Release
1. Bump `version` of every changed mod, and `kLoaderVersion` (`WormsLoader/src/loader.h`) if the loader changed. Players are only offered a component whose version went up. `release.ps1` ships a component whose version is already published exactly as published (the lobby check compares file hashes), so a change without a bump is left out.
2. `powershell -File release.ps1` builds, tests and fills `build\release`; it prints the `gh release create` command (tag = loader version; for a mod-only release pick another new tag).
3. Every release must hold ALL files of `build\release`, unchanged mods too: the updater reads only the latest release.
4. The same run writes `build\nexus\WormsLoader-<version>-Nexus.zip` for Nexus Mods (loader built with `WL_NEXUS`, no download code). Upload it by hand right after the GitHub release: Nexus players are told about an update as soon as the GitHub release exists. Never upload the GitHub zip (`WormsLoader-<version>-Install.zip`) there, never put the Nexus zip in a GitHub release.
5. A new mod for players gets a line `Name|description` in `mods.txt`. Players who don't have it see it under "New mods" in the Mods menu with a download button (loader 1.2.0+).

## Reverse engineering
- **Hard rule (user):** look in `decomp/README.md` before searching the exe, and write every finding from the game code there in the same task (functions, structs, flags, vtables, dead ends), marked `static` or `live`, also the ones the feature didn't need. Nobody should have to search for the same function twice.
- No ASLR: image base 0x400000, so exe VAs are absolute (`api->exe(va)`).
- No Ghidra installed. Ad-hoc RE has been done with Python `pefile` + `capstone`; a venv with these gets recreated as needed.
- Screen names hash with the game's djb2-xor (`djb2x` in `WormsLoader/src/loader.h`).
- Injected input (SendInput/SetCursorPos) does NOT move the game's cursor; finding cursor-related memory needs the user's real mouse (corner snapshots + F9 worked).
- Startup options (`/WIN`, `/NOMOVIES`, `/NOPLAYABLEINTRO`, ...) are parsed around `0x9e09aa`; they come from `Default.cfg`, `CommonData\local.cfg` and the command line.
