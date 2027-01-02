# WormsLoader

A mod loader for **Worms Clan Wars** (Steam), with a few mods and fixes for online play.

It works only with the current Steam version of the game (build 01.83.31.37). With any other version the game starts normally and no mods load.

## Install

1. Download `WormsLoader-<version>-Install.zip` from the [latest release](https://github.com/BassGaming/WormsLoader/releases/latest) (updates itself in the game) or the zip from [Nexus Mods](https://www.nexusmods.com/wormsclanwars/mods/1) (you download updates by hand). Both play together. On GitHub, don't take "Source code (zip)": it doesn't contain the mod.
2. Open the game folder: in Steam, right-click **Worms Clan Wars** → **Manage** → **Browse local files**. This is the folder with `WormsClanWars.exe`.
3. Close the game, then extract the zip into that folder. Afterwards `dinput8.dll` and the `Mods` folder sit next to `WormsClanWars.exe`.
4. Start the game. The main menu now has a **Mods** button.

## What's included

| Mod | What it does | Default |
|---|---|---|
| **MatchStartFix** (built in) | Fixes online lobbies where everyone is ready but the match never starts. Only the host needs it. | on |
| **Reconnect** | Keeps an online match running through an internet drop, by default up to 2 minutes instead of about 25 seconds (the longest setting in the lobby counts for everyone). If someone's game crashes, the others wait that long too. | on |
| **SkipIntro** | Skips the legal screen, the intro movies and the "press any key" screen. Mutes the game until the main menu, because before that it ignores your volume settings. | on |
| **GameModes** | New ways to play. Click **Game modes** on the main menu, turn one on and start a match; one mode at a time, and it can't be changed during a match. The lobby host picks, and everyone in the lobby needs the mod. **Chaos Mode**: a new random effect every round (low gravity, tornado, giant worms, one weapon for everyone, a hot potato bomb and 59 more, some picked by vote). **Battle Royale**: start with a small kit, loot crates and stay out of the storm that closes in step by step. **Gun Game**: everyone starts with the Bazooka, and every hit brings the next, stronger weapon, in another order each match. **Perk Draft**: before your turn you pick a perk for yourself or against your enemies. **Perk Vote**: all players vote on perks that count for everyone and add up. **Protect the King**: one worm per team wears the crown, and when it dies the whole team dies. Modes can also set up the teams. Replaces the old ChaosMode mod. | off |
| **RayTracing** | New lighting: explosions, fire and rockets light up the land and cast shadows, the light follows the sun and the moon, lamps hang in the caves and fog lies on the ground at dawn and at night. Only changes your own picture. Needs a good graphics card. Numpad * switches it on and off. | on |
| **LostAchievements** | Unlocks the two Steam achievements that can no longer be earned because Team17's servers are gone: "Best. Clan. Ever." and "Confidence Boost". Tick the box on its page in the Mods menu; this can't be undone. | off |
| **TurnAlert** | Flashes the taskbar button when your turn starts in an online match while you are in another window. | on |
| **FpsCap** | Frame-rate cap, adjustable in the Mods menu. | on, 144 fps |
| **Borderless** | Borderless fullscreen window: no screen flicker when you alt-tab. Turn it on in the Mods menu and restart the game. | off |

Click **Mods** on the main menu, or press **Insert** on any screen (also in lobbies and matches), to see each mod's description and change its settings. You can change the key on the WormsLoader page of that menu. Settings are saved in `Mods\<Name>\settings.ini`.

To remove a single mod, delete its folder from `Mods`.

## Updates

From version 1.1.0 on, WormsLoader asks GitHub for new versions each time the game starts. If something is out of date, a large message appears on the main menu for about 20 seconds.

- **Update now** downloads only the mods that changed. Restart the game afterwards.
- To update a single mod, open it in the Mods menu. If WormsLoader itself is out of date, it is updated along with it.
- New mods from this project appear under **New mods** in the Mods menu, each with a download button (from version 1.2.0 on).
- You can ignore the message and keep playing. Your settings are kept either way.

**Nexus Mods version:** Nexus Mods doesn't allow auto-updaters, so this version shows the same message but can't download anything. Get the new zip by hand and extract it over the old files; your settings are kept. The Mods menu shows "(Nexus Mods version)" on the WormsLoader page.

Version 1.0.0 has no updater: install the newest zip by hand once.

## Playing online

- **Everyone in the lobby needs the same mods.** Reconnect and GameModes change how the match runs, so a player with a different mod set (or without WormsLoader) can't join a WormsLoader host. A message shows which mods differ and offers the update if there is one. During a lobby, **Mods → Lobby mod check** lists everyone's mods and versions. SkipIntro, FpsCap, Borderless, LostAchievements, RayTracing and TurnAlert only change your own screen, so they don't matter.
- Easiest: everyone installs the same release zip.
- Ranked and clan-ranked matches still need Team17's servers, which no longer work. Play unranked matches.

## Uninstall

Delete `dinput8.dll` from the game folder. The game then runs unmodded. You can also delete the `Mods` folder and the `WormsLoader*.log` files.

## Troubleshooting

- **No Mods button:** check that `dinput8.dll` is next to `WormsClanWars.exe`, and open `WormsLoader.log` in the game folder. "unknown build" means your game version isn't supported.
- **Another mod also uses `dinput8.dll`:** only one of them can be installed.
- Bug reports: open an issue and attach `WormsLoader.log`. If you have restarted the game since, attach `WormsLoader.1.log` instead: the last 10 sessions are kept, 1 is the newest.

## For developers

Requires Visual Studio 2019 Build Tools (C++), CMake and Python 3.

```
build.bat                                # Win32 Release -> build\out, runs the self-tests
powershell -File install.ps1 -GameDir "<game folder>"
powershell -File release.ps1              # GitHub release -> build\release, Nexus Mods zip -> build\nexus
```

The mod API is a single header, [`WormsLoader/include/wormsloader.h`](WormsLoader/include/wormsloader.h). [`Example/`](Example) is a template mod showing every setting type and a hotkey. Each folder's `CLAUDE.md` holds the technical notes.

Uses [Dear ImGui](https://github.com/ocornut/imgui) and [MinHook](https://github.com/TsudaKageyu/minhook). Worms is a trademark of Team17; this project is not affiliated with Team17.
