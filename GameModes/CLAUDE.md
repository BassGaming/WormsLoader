# GameModes mod

Gameplay mod (`client_only = false`, needs loader 1.5.0 / API 5). Holds every custom game mode, so that only one runs at a time and no two hook the same address (MinHook hooks an address once).
The loader draws the "Game modes" menu from `api->game_mode()`, keeps one mode chosen (`WormsLoader.ini`: `game_mode=<id>`) and locks it while `WormMan` exists (a match) and for lobby guests.

- `gamemodes.h`: `struct Mode`, everything a mode is.
- `gamemodes.cpp`: the host's choice, teams, turn start and match end, passed on to the mode being played.
- `game.h`: worms, teams, weapons, crates: what the modes need of the game.
- `scene.cpp`: finds the moment between the 3D scene and the HUD and calls the mode's `draw`.
- `art.h`: the pictures (OpenGL only): storm, golden circle, crown.
- `rules.h`: round count, the circles of Battle Royale and the weapon list of Gun Game, no game access.
- `draft.h`: what a perk vote offers, who a perk counts for, when it goes. No game access.
- `hud.h`: `Hud`, the strip of coloured chips during a match (`api->set_hud`).
- `options.h`: `Options`, a mode's numbers / lists / switches: registered once, sent as text, range-checked when read.
- `teams.h`: which side each lobby slot gets, no game access.
- `chaos.cpp`, `effects.h`: the effects with Chaos Mode, Perk Draft and Perk Vote; `gungame.cpp`: Gun Game; `royale.cpp`: Battle Royale; `king.cpp`: Protect the King. All below.
- `test/chaostest.cpp`: tests `effects.h`, `draft.h`, `teams.h` and `rules.h`; `test/arttest.cpp`: the pictures. Both run by `build.bat`.

**The choice** travels as one lobby value, `api->host_value("mode")` = `<mode id> <teams> <the mode's own settings>` or `none`. The host sends it on every frame outside a match; every PC reads it at the first turn (mode) and when the match is built (teams).
shortcut: the lock starts when the worms are created, not on the loading screen. A change by the host in the last second before the match is built could reach a guest too late for the teams; lock from the countdown on if that ever happens.

**Teams:** every mode page has a "Teams" setting: as picked in the lobby (default), everyone alone, or two teams (1 + 3 against 2 + 4). Set right before the match is built, on every PC by itself (hook `0x9eb480`). Not in clan matches, and never more than two sides in match types that only have two. The lobby screen does not show it in advance.

## Adding a game mode
1. New file `<name>.cpp` with a `const Mode <name>_mode`; add it to `gamemodes.h` and to `kModes` in `gamemodes.cpp`. The menu entry, on/off, defaults, lobby and teams come with that.
2. Setting ids are shared by all modes: start them with the mode's id (Chaos Mode's have no prefix, they come from the old ChaosMode mod).
3. All hooks are always in place: every detour checks that its mode is playing. Does a mode need an address that another mode hooks? Move that hook to `gamemodes.cpp` and add an event to `struct Mode`.
4. During a match show things with `Hud` (`hud.h`): one row per team or topic, short chips, green = good for its owner, red = hits enemies, blue = everyone, gold = weapons and votes; bright = counts right now, number = rounds left. In the menus use `set_label("GameModes", ...)`. Both are cleared before every `frame()`; markers and spotlight must be cleared in `frame(false, ...)`.

5. Pictures: `draw(Art&)` runs in the 3D scene, below the HUD, only during a match of that mode. Read positions there, not in `frame` (one frame old). Never change the match in it.

**Holding a turn:** `hold()` runs every tick of the hot seat (the countdown before a turn). While it returns true, the hot seat's tick `0x8892b0` is skipped (clock stands still, the turn can't start) and so is the worm's input `0x7de500`; its tools are off then anyway.
**Damage event:** `hurt(worm)` comes from two hooks in `chaos.cpp`: TakeDamage (blasts, fire, hits; not falls) and the Worm vtable slot `0xdf5e6c` (poison, also on a worm that is poisoned already). Poison takes its health past TakeDamage, so that hook alone never saw it.
Settings: numbers and lists belong into named groups; a group of switches only gets a count and all on / all off by itself.

## Pictures
`art.h` is used by several files: its OpenGL pointers must be `inline`, not `static`. With `static` every file had its own empty set and the first storm or crown crashed the game (user, 2026-12-30; found in the dump, fixed, `arttest_other.cpp` checks it).
`scene.cpp` gets into the frame like RayTracing: pointers `0xe22ab0` (canvas bind) and `0xc8a668` (glLoadMatrixf) are replaced, no MinHook, so both mods and DepthView work together. GameModes loads first, so RayTracing's light runs first and ours is drawn on top of the lit picture.
Everything is worked out per pixel, no image files: sharp at every zoom. The storm uses one noise texture made at start; the crown is a small ray-marched model with 4 samples per pixel.
The user wants artwork that fits the game, no thin lines or plain shapes. Judge changes on screenshots without the game: `arttest.exe in.ppm out.ppm <day 0..1> <storm|crown> [zoom]`.
Cost at 2560x1440 on an RX 9070 XT (arttest prints it): storm 0.05 ms, 4 crowns 0.07 ms, nothing on screen 0.
Depth decides how thick the storm looks: thin over land and worms, thick over the backdrop, nothing in front of props before the map.

**From the old ChaosMode mod** (up to 1.1.1): its `settings.ini` is copied once, then its folder is deleted (`WL_ModInit`; only its own files, a folder with anything else in it stays). The loader skips `Mods\ChaosMode` when GameModes is installed, so its DLL is never locked then.

First Battle Royale match (2026-12-30, offline, 6 rounds): no crash or error in the log, storm confirmed by the user. Protect the King works (user, same day).
First online evening (2027-01-02, 2 players, host's log only): Battle Royale 9 rounds, Protect the King, Gun Game up to the Poison Gun and Perk Draft 8 rounds with 16 votes, no errors or failed sends.
**Not yet verified in the game:** hook `0x9eb480`, teams, Gun Game past the Poison Gun and the poison hook. Perk Draft worked well in a first offline match (user, 2026-12-30: 2 teams, 10 rounds, votes, removing and body swap in the log). Not run since: the perk limits, the new strip, sticky. Never run at all: Perk Vote. The menu was clicked through in a test window with a fake game.

# Battle Royale
Round = every living team one turn. At the first turn every team gets Bazooka, Grenade and Prod without end, 4 Ninja Ropes, 1 Teleport Gun (id 63, not the Teleport), 1 Jet Pack, 1 Worm Select, Skip Go and Surrender, nothing else; unlock delays go to 0. Rope and Teleport Gun have no limit of swings / shots per use (match settings `0x195cf3a`, `0x195cf3b`, put back in `over`).
Why so much: with one Bazooka and one Grenade the user often had to skip turns and could not get away from the start (first real match, 2026-12-30).
Crates: 2 + 3 per team at the start, then 1 + 1 per living team each round (3 of 5 weapons, 1 utility, 1 health); the game picks the places.
Storm: 3 quiet rounds, then a step in round 4 and every 2nd round after it; the golden circle shows 2 rounds ahead where it closes in. One step per round was too fast (user): with 4 worms per team the storm was nearly closed before every worm had moved once. Radius after each step: 38, 28, 20, 14, 9, 5.5% of the map's width as radius, always within the last one, around a spot where a worm can stand. All these numbers are the defaults, see the settings. Outside: 5 health per turn after the first step, 5 more with each, 30 at most; recorded at turn end (`0x8875f0`), taken off by the game itself.
In the quiet rounds the picture shows it along the edges of the map (left, right, top), although it hurts nobody yet (user's wish).
On screen the storm needs 4 s to close in, the rules use the new circle at once.

# Protect the King
At the first turn `rnd()` picks one living worm per team (allied teams each have their own king). `0x7cf240` (next dying worm) is hooked: before the game looks for one, every worm of a team whose king is dead gets 0 health, so the game blows them up one by one as usual. Covers drowning too, at the end of that turn.
Crown: team colour, floats above the name tag, never smaller than about 45 of 1080 pixels; tumbles off when the king dies.

Settings: who wears the crown, extra health, whole team dies or drops to 1 health.

# Gun Game
One weapon at a time, without end; the others have no ammo. `make_ladder` draws the list with `rnd()` at the first turn: Bazooka, then four tiers from weak to strong, no weapon twice, only what the map allows.
A step forward needs damage to an enemy in your own turn (or a kill, or just a turn), one at most per turn; hurting only your own team is a step back. Counted when the game looks for dying worms (`deaths`), so drowned worms count as kills. Through the list = every enemy gets 0 health.
First match (2026-12-30): the second weapon was "Hammer" (46), which the game has in its table but not in its weapon panel. `flags()` in `game.h` now hides it from every mode.
First online match (2027-01-02): nobody could get past the Poison Gun, because only direct damage counted (user). Poison Gun, Poison Bomb and Skunk count since; not yet retested. Every hit that counts is in the log (`[GunGame] team`).
Water weapons are never in the list (`kTier` in `rules.h`): they do no damage. Put one there only together with an event for being pushed.

# Perk Draft and Perk Vote
Both use the effects of `chaos.cpp` (`s_kind`: Chaos, Personal, Global). A perk stays, and several run at once.
- **Perk Draft** (`draft`): the player on turn picks. Good perks (`kGood`) are live in the owner's (or allies') turns, bad ones (`kBad`) in the enemies' turns. Effects that make no sense for a single turn are in neither. Bad perks that can also help (`kBoth`: Weapon roulette, Forced weapon, Swap meet, Recoil, Explosive steps) come up in the vote for the enemies or for yourself, never both in one vote; the option is then the effect + `kSelf` and `Perk::bad` is false. Damage roulette is a good perk: it averages 1.5x damage.
- **The strip** lists behind each team what counts in that team's turns, whoever picked it (`Draft::applies`), the bad ones red. Not by owner: that was unreadable (user, 2026-12-30).
- **Perk Vote** (`vote`): every round (or turn) everyone votes, the perk is live for all.
- Removing is always random, no second vote (user's wish). Draft: two options, a bad perk that hits you or a good one of an enemy, each only offered if there is one. Vote: one option, any active perk. The strip shows what went for 8 s.
- Two perks of the same `kClash` line are never live together, the older one counts. `kAgain` lists what starts anew every round (Draft: every turn).
- **Strong perks run out** (switch "Strong perks run out", on by default): `kOneRound` / `kTwoRounds` in `draft.h`, the shorter of this and "Rounds a perk lasts" wins; the card says how long. In the draft it is counted in the owner's turns, so a good perk works in 1 or 2 own turns and a bad one hits every enemy equally often, whoever goes first. Why: Body swap and Health swap for a whole match ruined it (user, 2026-12-30). Mirror world, Magnet shells and Butterfingers have no limit (user's wish).
  shortcut: Perk Vote counts whole rounds; with a vote every turn a perk picked late in a round is cut short. Count turns if that bothers anyone.
- Order: `perk_turn` opens the vote at turn start -> `hold_vote` holds the hot seat -> `close_vote` -> `apply_perks` changes `s_live` and does the turn start work of the effects.
- Online: the PC on turn sends the result as "Select" with id `0x58 + option + 16 (final) + 32 (every second vote)`. `hold_vote` reads the messages itself, a weapon choice that arrives meanwhile is kept (`s_late`). Other players' votes travel as `api->publish("perk_vote")`. No message in time: the leader at the limit, else `rnd()`, the same on every PC.
- Offline all human players vote on one keyboard, one after the other. CPU teams pick at random after 1.5 s.
- Keys 1 to 8, one set for both modes. Cards: `api->set_cards`.

# Chaos Mode

A random effect is active, and a new one starts once every team still alive has had a turn, or every turn (setting `change`).
The current effect shows in the strip at the top left. All settings are the host's: `change`, `explain` (explanation next to the effect name) and one switch per effect. They travel as `change explain effect-bits`. The switch order is the `Effect` enum, `kText` holds name and explanation, `kGroups` the category on the settings page (every effect in exactly one, checked at compile time).

- `effects.h`: the round rules (no repeats, mystery, double trouble, vote and jinx), no game access. The `Effects` bits are full: 64 effects, a 65th needs a wider type and a new settings string. `test/chaostest.cpp` checks them, run by `build.bat`.
- `chaos.cpp`: the effects.

**Lockstep rule:** change match state only from game logic (turn start, damage, explosion hooks) and use only `rnd()` (the game's synchronised generator). Never `on_frame`, `rand()` or the clock, or online matches desync.

| Hook | Address | Used for |
|---|---|---|
| PickWind, only when it returns to `0x889dcd` | `0x968210` | turn start: new round, tornado, forced weapon (in `gamemodes.cpp`) |
| StoryReader::Get, by return address | `0x960b30` | damage, blast size and push |
| Blast distance (mid-function) | `0x9539ee` | bigger blasts also hurt further out |
| Worm::ShockDamage, via its vtable slot `0xdf5e70` | `0x7d9010` | opposite day (CustomItems hooks the function itself) |
| Hit reaches a worm, via its vtable slot `0xdf5e6c` | `0x7d8c90` | poison counts as a hit (Gun Game) |
| Worm::TakeDamage | `0x7de3a0` | vampire, bounty, shared pain |
| ApplyPendingDamage | `0x957f50` | invincibility. Barrels and mines use it too: check the Worm vtable |
| Launch from a gadget | `0x936f10` | double tap, shotgun wedding, butterfingers, boomerang |
| Payload::Launch / grenade launch | `0x93e130` / `0x8d3630` | rubber ammo, sticky / short fuse |
| Payload impact | `0x93d570`, cluster `0x8eaf50`, banana `0x8ee380` | rubber ammo, sticky |
| Worm landing | `0x7dea80` | bouncy castle: no damage, no turn end; the bounce starts in the next tick, state Falling keeps the control |
| Make payload pool | `0x9394b0` | 3 objects for weapons that have one, else a second shot removes the first |
| WormMan tick | `0x7d3650` | bouncy castle, hot potato, wind back after a boomerang shot |
| Worm start walking / input value | `0x7d6db0` / `0x9af560` | glued boots (tools only) / mirror world |
| Worm input | `0x7de500` (in `gamemodes.cpp`) | `walk_input()`: ice rink, glued boots for the walk keys |
| Set turn time | `0x885290` | panic turn |
| Carve crater / dud chance | `0x7968a0` / `0x9c83a0` | solid ground (plus crater radius 0 in StoryReader::Get, for the second cut) / minefield |
| HUD power bar / crosshair | `0x8981d0` / `0x895fb0` | blind aim |
| Leave turn | `0x8875f0` | turn end: lava, healing zone, king, lightning, meteors (in `gamemodes.cpp`) |
| ExplosionMan::Explode | `0x8c27d0` | cluster everything, half-size blasts of bomblets and jump mines |
| Read the "Select" message | `0x7b6220` | recall and votes, see below |
| WormMan destroyed (mid-function) | `0x7d23db` | end of a match; a rematch starts too fast for `on_frame` to see the gap (in `gamemodes.cpp`) |

The story text of the worm death blast (`0x7e0f83`) is patched to our buffer, for volatile worms.
Fog of war and the BOMB / BOUNTY marker are drawn by the loader (`set_spotlight`, `set_marker`) from `on_frame`, display only. Up to 1.1.0 they sat half a screen too far up and right (user, live); 1.1.1 converts from the game's corner origin, not yet seen in the game.
Hot potato: the bomb stays for 4 rounds (every team one turn = 1 round, also with a new effect every turn) while other effects come and go; one bomb at a time.

**Sticky:** the game's own flag lets things slide off, so `stick()` holds every weapon of `kThrown` where it first hits: no gravity, no wind, no speed. On a worm it follows the worm; when the land behind it is gone or the worm dies, it falls and can stick again. Not yet seen in the game; the log has a `sticks to` line for each.

**Active effects:** `s_rounds.effect` is what the label shows, `s_rounds.on` what it stands for (two for double trouble, the hidden one for mystery), `s_live` what counts right now. `is()` reads `s_live`. A jinx (`s_rounds.target`) begins its effect at the victim's turn start and ends it at the next one. `kClash` lists what double trouble never combines.

**Player input (recall, votes):** a key press must reach every PC in the same tick. The PC of the player on turn sends the game's own "Select" message (weapon choice, synchronised by time) with an unused id: `0x48` recall, `0x49 + choice + 3 * (team + 1)` the current vote result. Every PC, the sender included, carries it out in the tick its time stamp is due. Voters who aren't on turn publish their vote as lobby data (`api->publish`); only the PC on turn reads it, so its delay can't desync. Nobody voted: `rnd()` decides. Keys: R, 7 8 9, 0 (rebindable).

Everything else is direct calls and values, see `decomp/README.md`. `0x889b20` (turn start) and `0x7da080` (SetEquip) are hooked by other mods: an address can only be hooked once.

Values: gravity x0.35, wind +-3 (game maximum 1), damage x1.5, blast x2, push x3, roulette x0-3, fall damage x3, worms x2, 9 crates, 10 barrels or 25 mines (85% duds, for the rest of the match, at least 60 away from every worm, 32 on the map at most) per round, water +12 per turn, jumps x3, turn 15 s.
1.1.0: recoil 110, shots turn 8% per tick within 250 (map about 1000 wide), 3 bomblets (air strike missiles) at half size, tether at least 120, roulette every 90 ticks, meteors 4 (Armageddon's), lava 10 HP to everyone below it per turn, zone 30 HP within 30, king 15 HP, lightning = a grenade blast without a lightning picture.
Limits: recoil and magnet only see weapons that launch something, not shotgun or bat. Sudden scare keeps the real health aside (`s_real_hp`). Pacifist pays at the next turn start, because shots can still land after the turn.
Forced weapon: one extra copy per team, all other weapons get an unlock delay; ammo and delays are put back afterwards. On cave maps only weapons the game allows there.

## Test
Compile `chaos.cpp` with `/DCHAOS_TEST=0`: a new effect every turn, all of them in order from that number, and `[Chaos]` lines with every changed value, worm health, position, size and ammo in `WormsLoader.log`.
Verified live by the logged values (2026-12-26, local match): low gravity, invincibility, forced weapon, crater size, big worms, tornado, roulette, vampire. The user played all of the first 14 and reported big worms (froze every worm for good) and opposite day (0 damage) as broken; both fixed since, not retested.
Second user test (2026-12-26, all effects): big worms works, no crash. Broken: solid ground, bouncy castle, double tap (second shot removed the first), swap meet (kept hitting the same places), minefield (mines went off right after they appeared). All five changed since, not retested; the minefield cause was their time limit, see below.
The normal build logs swaps, the number of shots per weapon for double tap / shotgun wedding, and the state changes of the mines for 20 s.
First online match (2026-12-26, 2 players, 15 rounds, v1.0.0): in sync the whole match, no drops. Solid ground works (user). Double tap and shotgun wedding: the log shows 2 and 3 shots for grenade and bazooka.
Explosive steps and Minefield blew up at once (user, 2026-12-30): a spawned payload's time limit counted from the start of the match. `spawn()` corrects it, for meteors and bomblets too.
Ice rink did nothing (same report): two of its three stats were the wrong ones, and walking ignores friction. `walk_input()` now gives the worm on turn inertia, 8% per tick; landings keep their speed, at most 3 per tick.
**Not yet verified:** the two fixes above, the fixes to bouncy castle, swap meet and minefield (none came up), and the reset for a rematch.
**1.1.0 (22 effects, weapon roulette to jinx): built and the round rules are tested.** First online match (2026-12-26, 2 players, 9 rounds): played to the results screen, no drops or errors; body swap worked (user); recoil (as mystery) and health swap came up but nobody could judge them. The other 18 and the vote message have not run yet. Riskiest: body swap (the game never lets a team play another team's worm), zombies (its own revive code, called from outside), meteors and bomblets (payloads without their gadget), the vote message online.
