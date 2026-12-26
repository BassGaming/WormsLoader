# ChaosMode mod

Gameplay mod (`client_only = false`, needs loader 1.4.0 / API 4). A random effect is active, and a new one starts once every team still alive has had a turn, or every turn (setting `change`).
"Chaos Mode" and the current effect show in the bottom right (`api->set_label`). All settings are the lobby host's: on/off (off by default since 1.0.1), `change`, `explain` (explanation next to the effect name) and one switch per effect. They travel as one string, `on change explain effect-bits` (`api->host_value("chaos")`), read once at the first turn of the match. The switch order is the `Effect` enum, `kText` holds name and explanation, `kGroups` the category on the settings page (every effect in exactly one, checked at compile time).

- `effects.h`: the round rules (no repeats, mystery, double trouble, vote and jinx), no game access. The `Effects` bits are full: 64 effects, a 65th needs a wider type and a new settings string. `test/chaostest.cpp` checks them, run by `build.bat`.
- `chaosmode.cpp`: the effects.

**Lockstep rule:** change match state only from game logic (turn start, damage, explosion hooks) and use only `rnd()` (the game's synchronised generator). Never `on_frame`, `rand()` or the clock, or online matches desync.

| Hook | Address | Used for |
|---|---|---|
| PickWind, only when it returns to `0x889dcd` | `0x968210` | turn start: new round, tornado, forced weapon |
| StoryReader::Get, by return address | `0x960b30` | damage, blast size and push |
| Blast distance (mid-function) | `0x9539ee` | bigger blasts also hurt further out |
| Worm::ShockDamage, via its vtable slot `0xdf5e70` | `0x7d9010` | opposite day (CustomItems hooks the function itself) |
| Worm::TakeDamage | `0x7de3a0` | vampire, bounty, shared pain |
| ApplyPendingDamage | `0x957f50` | invincibility. Barrels and mines use it too: check the Worm vtable |
| Launch from a gadget | `0x936f10` | double tap, shotgun wedding, butterfingers, boomerang |
| Payload::Launch / grenade launch | `0x93e130` / `0x8d3630` | rubber ammo / short fuse, sticky |
| Payload impact | `0x93d570` | rubber ammo |
| Worm landing | `0x7dea80` | bouncy castle: no damage, no turn end; the bounce starts in the next tick, state Falling keeps the control |
| Make payload pool | `0x9394b0` | 3 objects for weapons that have one, else a second shot removes the first |
| WormMan tick | `0x7d3650` | bouncy castle, hot potato, wind back after a boomerang shot |
| Worm start walking / input value | `0x7d6db0` / `0x9af560` | glued boots / mirror world |
| Set turn time | `0x885290` | panic turn |
| Carve crater / dud chance | `0x7968a0` / `0x9c83a0` | solid ground (plus crater radius 0 in StoryReader::Get, for the second cut) / minefield |
| HUD power bar / crosshair | `0x8981d0` / `0x895fb0` | blind aim |
| Leave turn | `0x8875f0` | turn end: lava, healing zone, king, lightning, meteors |
| ExplosionMan::Explode | `0x8c27d0` | cluster everything, half-size blasts of bomblets and jump mines |
| Read the "Select" message | `0x7b6220` | recall and votes, see below |
| WormMan destroyed (mid-function) | `0x7d23db` | end of a match; a rematch starts too fast for `on_frame` to see the gap |

The story text of the worm death blast (`0x7e0f83`) is patched to our buffer, for volatile worms.
Fog of war and the BOMB / BOUNTY marker are drawn by the loader (`set_spotlight`, `set_marker`) from `on_frame`, display only. Up to 1.1.0 they sat half a screen too far up and right (user, live); 1.1.1 converts from the game's corner origin, not yet seen in the game.
Hot potato: the bomb stays for 4 rounds (every team one turn = 1 round, also with a new effect every turn) while other effects come and go; one bomb at a time.

**Active effects:** `s_rounds.effect` is what the label shows, `s_rounds.on` what it stands for (two for double trouble, the hidden one for mystery), `s_live` what counts right now. `is()` reads `s_live`. A jinx (`s_rounds.target`) begins its effect at the victim's turn start and ends it at the next one. `kClash` lists what double trouble never combines.

**Player input (recall, votes):** a key press must reach every PC in the same tick. The PC of the player on turn sends the game's own "Select" message (weapon choice, synchronised by time) with an unused id: `0x48` recall, `0x49 + choice + 3 * (team + 1)` the current vote result. Every PC, the sender included, carries it out in the tick its time stamp is due. Voters who aren't on turn publish their vote as lobby data (`api->publish`); only the PC on turn reads it, so its delay can't desync. Nobody voted: `rnd()` decides. Keys: R, 7 8 9, 0 (rebindable).

Everything else is direct calls and values, see `decomp/README.md`. `0x889b20` (turn start) and `0x7da080` (SetEquip) are hooked by other mods: an address can only be hooked once.

Values: gravity x0.35, wind +-3 (game maximum 1), damage x1.5, blast x2, push x3, roulette x0-3, fall damage x3, worms x2, 9 crates, 10 barrels or 25 mines (85% duds, for the rest of the match, at least 60 away from every worm, 32 on the map at most) per round, water +12 per turn, jumps x3, turn 15 s.
1.1.0: recoil 110, shots turn 8% per tick within 250 (map about 1000 wide), 3 bomblets (air strike missiles) at half size, tether at least 120, roulette every 90 ticks, meteors 4 (Armageddon's), lava 10 HP to everyone below it per turn, zone 30 HP within 30, king 15 HP, lightning = a grenade blast without a lightning picture.
Limits: recoil and magnet only see weapons that launch something, not shotgun or bat. Sudden scare keeps the real health aside (`s_real_hp`). Pacifist pays at the next turn start, because shots can still land after the turn.
Forced weapon: one extra copy per team, all other weapons get an unlock delay; ammo and delays are put back afterwards. On cave maps only weapons the game allows there.

## Test
Compile `chaosmode.cpp` with `/DCHAOS_TEST=0`: a new effect every turn, all of them in order from that number, and `[Chaos]` lines with every changed value, worm health, position, size and ammo in `WormsLoader.log`.
Verified live by the logged values (2026-12-26, local match): low gravity, invincibility, forced weapon, crater size, big worms, tornado, roulette, vampire. The user played all of the first 14 and reported big worms (froze every worm for good) and opposite day (0 damage) as broken; both fixed since, not retested.
Second user test (2026-12-26, all effects): big worms works, no crash. Broken: solid ground, bouncy castle, double tap (second shot removed the first), swap meet (kept hitting the same places), minefield (mines went off right after they appeared). All five changed since, not retested; the minefield cause (mines next to worms) is a guess.
The normal build logs swaps, the number of shots per weapon for double tap / shotgun wedding, and the state changes of the mines for 20 s.
First online match (2026-12-26, 2 players, 15 rounds, v1.0.0): in sync the whole match, no drops. Solid ground works (user). Double tap and shotgun wedding: the log shows 2 and 3 shots for grenade and bazooka.
**Not yet verified:** the fixes to bouncy castle, swap meet and minefield (none came up), and the reset for a rematch.
**1.1.0 (22 effects, weapon roulette to jinx): built and the round rules are tested.** First online match (2026-12-26, 2 players, 9 rounds): played to the results screen, no drops or errors; body swap worked (user); recoil (as mystery) and health swap came up but nobody could judge them. The other 18 and the vote message have not run yet. Riskiest: body swap (the game never lets a team play another team's worm), zombies (its own revive code, called from outside), meteors and bomblets (payloads without their gadget), the vote message online.
