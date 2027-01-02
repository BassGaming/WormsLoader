# Decomp notes: Worms Clan Wars 01.83.31.37

Everything learned about the exe goes here, so nobody has to find it twice. Addresses only, no game code or game files (public repo).
Older findings: `WormsLoader/CLAUDE.md` ("Game facts"), and the CLAUDE.md of `TurnAlert`, `Reconnect`, `CustomItems`.

**Status column:** `static` = read from the disassembly, never run. `live` = seen working in the game. Change it when you test something.

Tool: `find.py` (strings, callers, references, disassembly; usage in the file). Needs a venv with `pefile` and `capstone`.
It labels addresses with the names from the tables below, so keep the format ``| `0xaddr` | Name |``.
Some functions start mid-instruction in its output: `func_start` guesses from padding bytes, so check the bytes before hooking.

## Weapon stats ("Story" values)
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x960b30` | StoryReader::Get | thiscall-like: ecx = reader, stack `(const char* name, float* out)`, HRESULT (>= 0 = found). Damage, blast range, crater and push values are read by name through it, at the moment they are used | static |

Names read through it: `Exp-Range`, `Exp-Timer`, `Exp-Shake`, `Exp-Event`, `Exp-Style`, `Land-Gouge-Radius`, `Push-Range-Max`, `Push-Delta-x/y`, `Push-Limit`,
`Worm-Explosion-Push`, `ArtificialExplosionPush`, `Shock-Damage`, `Shock-Limit`, `Shock-Range-Max`, `Damage-Health`, `Damage-Fall`, `Damage-Fire`, `Poison-Damage`,
`Drowning-Damage`, `Health-Buff`, `Health-Regen`, `InitialHealth`, `CharmMod-Damage-Max`, `CharmTime`, `CharmWeight`, `Hates`, `Firepunch-Impulse-x/y`, `MaxDroplets`, `Torque`, `TurnLifeSpan`.

Blast damage is `Shock-Damage`, everything else is `Damage-Health` / `-Fire` / `-Fall`; the worm's damage handler applies them separately, so scaling all of them does not multiply twice.
Return addresses that identify a read (static): worm `Shock-Damage` `0x7d905b`, `Push-Delta-x/y` `0x7d91c3`/`0x7d91d9`, `Damage-Fire` `0x7e0558`, `Damage-Fall` `0x7e06c2` (values under 1 are ignored),
`Damage-Health` `0x7e07d3`, `Poison-Damage` `0x7d942d`, `Drowning-Damage` `0x7de821`; `Exp-Range` `0x8c2953` (explosion), `0x953afd` and `0x953d4d` (objects in range), `0x803ca5` (CPU aiming); `Land-Gouge-Radius` `0x8c2b0e`; `Push-Range-Max` `0x8c2b72`.
`Shock-Range` / `Push-Range` (distance to the blast, drives the damage falloff) are written at `0x9539ee` from `[esp+0x30]`.

## Gravity and wind
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x195cf74` | MatchSpec gravity | float, `+ 0x12cc * round index` (`0x1970648`). Read every tick by worms (`0x7e1797`), payloads (`0x93c7a2`) and the CPU's aiming (`0x7ebeae`) | static |
| `0x195cf3a` / `0x195cf3b` | MatchSpec unlimited rope swings / Teleport Gun shots | byte each, `+ 0x12cc * round index`; the numbers per use are at `0x195cf3e` / `0x195cf3f`. Copied into the tool each time it is taken out (`0x91b594` -> gadget `+0x350`, `0xa30891` -> `+0x176`) | static |
| `0xed6790` | Weapon panel table | 12 bytes per weapon id: place in the panel, price, name pointer. Place -1 = not in the game: the PADDING ids and 46 Hammer | static |
| `0x1970648` | Current round index | into the match spec array; count at `0x195bcd8`, stride 0x12cc | static |
| `0x195cf50` | MatchSpec wind enabled | byte, same stride; 0 = no wind | static |
| `0x968210` | BaseTurnStats::PickWind | edi = strength 0-4, stack `(stats, direction)`. Strength 1-4 = 0.25 / 0.5 / 0.75 / 1.0, times +1 or -1. Called at turn start (`0x889dc8`) | static |
| `0x889b20` | TurnLogic::EnterHotSeat | stdcall(TurnLogic*), one call per turn; wind is already picked when it returns. Hooked by TurnAlert, and MinHook can't hook one address twice: GameModes hooks PickWind and checks for return address `0x889dcd` | static |
| `0x887a40` | TurnLogic enter turn | after the hot seat; runs the team's unlock delays down by one (`0x8a5c50` with last argument 1) and refreshes the weapon panel cache | static |
| `0x969740` | Next turn stats | destroys and recreates the turn stats object, so `*0x194f6b0` changes during a match | static |

Wind lives in the turn stats object (`*0x194f6b0`) at `+0x48` as a float. The game's maximum is 1.0; the movement code multiplies it by 150 and by the
payload's wind factor without a clamp (`0x93c6e0`), so larger values should work. The HUD shows `abs(wind) * 4` (`0xaeb1a0`), so 3.0 shows as 12.

## Turn state: `*0x194f6b0` (BaseTurnStats)
`+0x34` turn time in encrypted form (`+0x30` = decrypted copy), `+0x38` current team, `+0x3c` current worm index, `+0x48` wind, `+0x54` turn over flag, `+0x57` in-turn flag.
Encrypted values are xor-ed with `*0xed66a4`.

## Worms and ammo
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x195081c` | WormMan instance | pointer, created per match (`0x7d24f7`) and cleared after it (`0x7d23db`); `+0x20` worm count (max 16), `+0x24` current worm, `+0x2c` array of Worm* | static |
| `0x1950770` | TeamLogic instance | pointer | static |
| `0x8a3e10` | TeamLogic::SetAmmo | stdcall `(teamlogic, team, weapon id, ammo)`; 0xff = infinite, otherwise max 9 | static |
| `0x8a3fe0` | TeamLogic::GetAmmo | stdcall `(teamlogic, team, weapon id)` | static |
| `0x8a3b40` | TeamLogic::SetDelay | stdcall `(teamlogic, team, weapon id, turns)`; 0 = usable now | static |
| `0x8a3d10` | TeamLogic::GetDelay | stdcall `(teamlogic, team, weapon id)`; non-zero = still locked | static |
| `0x7da080` | Worm::SetEquip | stdcall `(worm, weapon id)`; see WormsLoader/CLAUDE.md | live |
| `0x7d65b0` | Worm::RequestEquip | edi = worm, esi = id; only if ammo > 0 and delay = 0, then writes worm `+0x1c8` | static |
| `0x7de3a0` | Worm::TakeDamage | Worm vtable slot 37; thiscall `(int damage, bool shock)`, negative = heal; does nothing when flags `+0x1d4`, `+0x1d6` or `+0x1d7` are set (meaning unknown). Records the damage, does not subtract health | static |
| `0x7d8c90` | Worm: tag a hit | Worm vtable slot `+0x58` (`0xdf5e6c`), thiscall(hit: `+4` story id, `+8` archive). Called from `0x957b10` for every hit and from the poison tick (returns to `0x7d93b6`). Story has the tag `Poisonous` and the worm isn't immune (`+0x1d4`, `+0x1d9`) or poisoned yet: stores a copy of the story in worm `+0x348` (-1 = not poisoned). Then adds tags: team, worm, `Phantom`, `Active`, `Blasted`, `On-Ground` | static |
| `0x7d9370` | Worm: poison tick | stdcall(worm), for all worms from `0x7d2680`. Writes `Poison-Damage` straight into the recorded damage `+0x44`, NOT through TakeDamage; leaves 1 health unless `CanDieOfPoisoning`. Total in `+0x20c` | static |
| `0x957a70` | Deliver a hit to an entity | eax = story id, stack `(avatar)`: vtable `+0x58` (tags), then `+0x64` (damage handler); with byte `*0x194f6c8 + 0xb82a0` set only an estimate through `+0x5c`. All weapons end up here (explosions `0x953a8a`, poison gas `0x8dc33e`) | static |
| `0x965dc0` | Story has tag | eax = name, stack `(archive, story id)` ret 8 -> al | static |
| `0x8dc160` | PoisonPayload: gas touches things | per contact: story copy + tag `Poisonous`, then `0x957a70` | static |
| `0x7d9010` | Worm::ShockDamage | blast damage for one worm, `out[0]` = damage (hooked by CustomItems) | live |
| `0x957f50` | Worm::ApplyPendingDamage | thiscall; subtracts pending damage (`+0x40` shock, `+0x44` other) from the health, to 0 at the lowest, then clamps to `+0x3c` (-1 = no maximum). Runs after the turn from `0x7d9750`. Drowning and falling off the map call SetHealth(0) instead | static |
| `0x7d4a10` | Worm::SetHealth | thiscall(unsigned), vtable `+0x74` | static |
| `0x7e0320` | Worm damage handler | thiscall(story id), vtable slot 25: ShockDamage, then fire, fall and other damage | static |
| `0x899420` | HUD damage number | eax = HudMan, stack `(position*, number, team colour)` | static |
| `0x5889c0` | LogicalRand | the synchronised random generator, 0..1 in st0; asserts that game logic is running. Without the assert: esi = `0x1a01350`, call `0x472e60` | static |
| `0x53fbb0` | Weapon data: read bool | ecx = name, edx = `*(0x19b7290 + 4*id)`, stack `byte* out` (caller cleans). `CanHoldInCave` = usable on cave maps; byte `0x196fc7c` = the map is a cave | static |
| `0x938390` | PayloadMan::DropRandom | stdcall `(*0xf33c10, const int* type, int count)`: drops crates at random places. Types: 0 health, 1 weapon, 2 utility, 3 coin, 4 vital, 5 barrel. The game's own per-turn spawner is `0x886650` (at most 5) | static |

Worm fields: `+0x1bc` index into the worm stats. Physics body: `*0x194f6c8 + word(worm+0x2c) * 0xa4`, position x, y at `+0xa0240` (y up), velocity at `+0xa0248`, collision box at `+0xa0204`.
A worm that fell off the map is never stopped: its body keeps falling for the rest of the match (y = -139043 seen, about 680 per second), state `+0x1a8` = 0x400, health 0 (live). Don't use a worm's position without checking.
Worm fields: `+0x48` team, `+0x1a0` bit 0 = it is this worm's turn, `+0x38` = health in encrypted form (`+0x34` = decrypted copy), vtable `+0x74` = called by the
game's own set-health script function (`0x7d0810`). In ammo tables, game modes 3 and 4 (`*0x194f5d0`, clan matches) share ammo per clan.

## Explosions
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x8c27d0` | ExplosionMan::Explode | reads `Exp-Range`, `Land-Gouge-Radius`, `Push-Range-Max` through StoryReader::Get | static |
| `0x953ab0` | Explosion push loop | reads `Exp-Range` again for the objects in range | static |
| `0x8c2bc0` | Explode, real explosions only | 6 bytes, not reached in simulations (`0x1950810`): ebx = position, `[esp+0x28]` = Exp-Range, `[esp+0x18]` = Push-Range-Max, `[ebp+0x14]` = effect name. RayTracing jumps out here | live |
| `0x1950754` | FlameMan instance | pointer; `+0x20` 64 Flame*. Burning = byte `+0xa5` & 1 and `+0x64` = 2; body handle `+0x2c` | live |

## Worm tuning (size, jump, speed)
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x19dafc8` | Worm stat name table | order: WormScale, WalkSpeed, Mass, DefaultHealthMultiplier, DefaultResurrectedHealth, RetreatTimeModifier, JumpX, JumpY, BackflipXCap, BackflipX, BackflipY, MaxFallDamageAmount, MinImpactDamageVelocity, MaxImpactDamageVelocity, JetpackFuelMultiplier, CollisionBoxWidth, CollisionBoxHeight, TurnDelay, JumpDelay, WormJumpingRestitution, WormRestitution, StepUpHeight, StepUpHeightLookAheadMultiplier, JumpAfterTouch, BackflipAfterTouch, Elasticity, WormPushY, Max-Walkable-Slope, Friction, Drag, WormInteractionRadius, UnderwaterFriction, MinWaterDislodgeFlow (32), WaterFlowCoefficient, WaterPushForceCap, PushWaterCoefficient, NumNinjaRopeSwings, NinjaRopeAutoHopX, NinjaRopeAutoHopY, NinjaRopeAutoHopAfterTouch, NinjaRopeAutoHopDelay (40), JetPackManoeuverabilityMultiplier, ParachuteManoeuverabilityMultiplier, BlowtorchDurationMultiplier, DrillDurationMultiplier, RecoverMaxVerticalAngle (45), RecoverMinImpactSpeed, StableThresholdSpeed, SlideMaxSlideableSlope, SlideMinDeceleration (49), SlideMaxDeceleration (50), SlideMaxSlopeForSlowDown, SlideMaxSlideDuration, SlideMinSlideSpeed (53), SlideMaxSlideSpeed, SlideInitialSpeedMultiplier (55), SlideInitialSpeedMultiplierFromRope, SlideMinImpactSpeedFromRope, SlideMaxImpactSpeed (58), SlideMaxImpactAngle (59), SlidingFriction (60), SlidingDrag (61), SlidingMass, SlidingFrictionRampUpTime, WormAngle, WalkAnimSpeedTweak (65), WalkAnimThrustTweak, CrushThreshold, CrushScale, CrushDamageCap (69); number = position | static |
| `0x7bcbe0` | WormStats::LoadWorm | stdcall `(wormstats, worm index, out)`; reads those names per worm through StoryReader::Get into a property array at WormStats `+0x368` (0x10 per entry). Called when a worm is set up (`0x7da720`). WormStats instance: `*0x1950828` | static |

Live value of a stat: float at `*0x1950828 + 0x368 + 4*(16*stat + worm index)`, stat = position in the name table. The model reads WormScale every frame (`0x7ce6e3`), so writing it resizes the worm at once.
Worm models (`SuperBundle.bdl`: Soldier, Scout, Scientist, Heavy; rest pose, scale 1, +z = forward): skin up to 2.6 to 4.8 sideways and 2.3 to 4.6 forward of the middle, so more than the collision box (2 x 4 half).
Worm model update `0x7ce680`, stdcall(poser = `worm+0x3dc`, body handle and more; facing among them), called only at `0x7e1e14`: sets position, scale (slot `+0x54`) and facing of the model (static).
The collision box is only set at creation (`0x7d7c9c`: width and height times scale): `0x95ab60` (eax = float[2] size, stack = body handle `worm+0x2c`, ret 4), then `0x95a3a0` (eax = handle) for a worm in play. NOT `0x95a300`: both refresh the body, but `0x95a300` clears body flag `+0x70 & 0x20` (= simulated) and `0x95a3a0` sets it. Clearing it froze every worm for the rest of the match (live).

### Walking and sliding (static, 2026-12-30)
Order in the worm tick `0x7e1700`: gadget tick `0x7d82e0`, input `0x7de500`, state tick `0x7ddf00`.
| Address | Name | Notes |
|---|---|---|
| `0x7de500` (end) | Input by state | 1 Stable -> `0x7db810` (starts walking, then `0x7db490`) and `0x7db320` (jump); 2 Walking -> `0x7db490`; 8 Jumping -> `0x7d6f60` |
| `0x7db490` | Walk input | eax = worm. Every tick: worm `+0x1b0` = 0, then WalkSpeed * `*0x19dadec` * stick if a key is held. **`+0x1b0` is the distance per tick**, so a walking worm has no inertia and no friction. Other direction: state 4 Turning until `+0x1b4` (TurnDelay), it doesn't move meanwhile. Needs flag `+0x1a1 & 0x80` (may walk); with `+0x1a3 & 4` a tool does the walking and it returns at once |
| `0x7db320` | Jump input | stdcall(worm); from Stable and from Walking |
| `0x7d3970` | Walk stick | eax = worm -> st0, -1 .. 1 |
| `0x7dd3c0` | State tick Walking | moves by `+0x1b0`; back to Stable if that is nearly 0. Adds the way to `+0x2d4` |
| `0x7da9b0` | Move along the ground | stdcall(worm, float dx, float -StepUpHeight, float StepUpHeight) ret 0x10; handles steps and slopes. eax 0, 1, 2; 0 with dx 0 = nothing below, the caller lets the worm fall |
| `0x7d6db0` | Worm start walking | only caller is the gadget tick (`0x7d85bd`): tools that make the worm walk, NOT the walk keys |
| `0x7de040` | Landing: what next | eax = worm, stack contact: Sliding (`0x7d5d00`: impact speed and angle against SlideMaxImpactSpeed / SlideMaxImpactAngle), Recovering (`0x7d5ee0`), else speed 0 and Stable. Slide speed = speed * SlideInitialSpeedMultiplier, at most SlideMaxSlideSpeed, in `+0x224` |
| `0x7df050` / `0x7dc740` / `0x7d8b20` | Sliding: start / tick / is it over | with the tweak PhysicsWormSliding the body gets SlidingFriction, SlidingDrag, SlidingMass; without it the Slide* decelerations count. Which one the game's data uses: not read |

## The game's own mission script functions
Handy because each one shows the native call behind a game action. They take a script argument object, so call the native function, not these.
| Address | Name | Notes | Status |
|---|---|---|---|
| `0x994f40` | Script SetAmmo | -> `0x8a4c90` -> SetAmmo | static |
| `0x994dc0` | Script SetDelay | -> `0x8a4550` -> SetDelay | static |
| `0x996970` | Script ForceEquip | -> `0x7cfff0` -> RequestEquip | static |
| `0x996d90` | Script SetWormHealth | -> `0x7d0810` | static |
| `0x996cb0` | Script ApplyWormDamage | -> `0x7d64e0` | static |
| `0x9981a0` | Script SpawnRandomPayloads | -> `0x9387f0`, arguments `payload`, `number` | static |
| `0x997160` | Script SpawnWater | -> `0x8cd340` | static |

Many more exist: `find.py str HookThunk` lists them (SpawnPayload, SetTurnTime, SurrenderTeam, SpawnPhysicsObject, ...).

## Projectiles (payloads), all static
| Address | Name | Notes |
|---|---|---|
| `0x936f10` | Launch payload | stdcall(owner, Drop*) ret 8: reads `PayloadID` from the weapon data, takes a free payload from the pool (`0x936b80`), calls its vtable `+0xa0` (launch). 10 gadget callers; in a simulation (`0x1950810`) goes to `0x7ffe80` instead |
| `0x93e130` | Payload::Launch (base) | thiscall(payload, Drop*) ret 4: loads every parameter from the weapon data. Sub classes call it first |
| `0x93d570` | Payload impact (base) | thiscall(payload, contact) ret 4, vtable `+0xf0`. See "Payload impact and sticking" below |
| `0x939db0` | PayloadID name -> enum | cdecl(name), 0x2b = unknown |
| `0x937410` / `0x937520` / `0x938020` | Spawn payload / barrel / crate at a position | `0x937520` is stdcall(PayloadMan, float pos[2]) ret 8 |
| `0x889550` | Sudden death water rise | stdcall(TurnLogic*); `0x81c310` (edi = `*0x19507c4`, stack float) raises the level, stored at turn stats `+0x50` |
| `0x885290` | Set turn time | stdcall(ms); turn stats `+0x34`, XOR-ed with `*0xed66a4` |
| `0x9c83a0` | DudMineChance | returns the tweak value, only caller `0x8e205f` (mine creation) |

Drop: `+0x00` story id, `+0x0c` weapon data, `+0x10` payload stage, `+0x1c` position x, y, `+0x30` velocity x, y.
Payload: `+0x2c` body handle, `+0x5c` flags: 1 in play, 8 explodes on impact, 0x10 sticky, 0x20 sticky with gravity, 0x40 vertical bounce; `+0x64` story id, `+0xe4`/`+0xe8` weapon data / its payload section.

## Worm movement, death and position, all static
| Address | Name | Notes |
|---|---|---|
| `0x7d6600` | Worm teleport | stdcall(worm, bool y is the feet, float x, float y) ret 0x10; also stops the worm. Used by the game's own teleports |
| `0x7e0f30` | Worm death blast | thiscall(worm): builds the story `Gadget NullGadget Payload WormDeathBlast` and calls ExplosionMan::Explode at the worm. Another payload name in the string = another explosion |
| `0x8c27d0` | ExplosionMan::Explode | stdcall(`*0x1950750`, float pos[2], story id, const char* effect name, int, int) ret 0x18 |
| `0x7d6db0` | Worm start walking | esi = worm; WalkSpeed stat times +-1 (vtable `+0x7c` = facing, 0 = left) into worm `+0x1b0` |
| `0x7d4750` | Worm copy jump values | JumpX `+0x3b8`, JumpY `+0x3bc`, BackflipX `+0x3c0`, BackflipY `+0x3c4`, once at worm setup, multiplied by Mass. Change these fields for other jumps, not the stats |
| `0x7e1700` | Worm tick | copies the Drag, Friction and UnderwaterFriction stats into the physics body every tick, so changing those stats works at once |
| `0x7d82e0` | Worm gadget tick | stdcall(worm, key): runs the held gadget (`0x93a1e0`) and applies what it asks for (walk, jump, push) |
| `0x8981d0` / `0x896190` | HudPowerBar / HudReticle draw | thiscall ret 4; display only |

Projectile base classes: vtable slot of a payload `+0xa0` launch, `+0xa4` tick, `+0xb4` detonate, `+0xa8` recycle. TimeBombPayload (grenades) launch `0x8d3630`: Drop `+0x50` = fuse in ms (-1 = none).

### Payload impact and sticking (static, 2026-12-30)
- **Contact** (argument of the impact): `+0x00` x, y where the payload is when it hits (exploding ones are placed there), `+0x08` surface normal, `+0x10` hit strength (below `*0xd834e4` no sound), `+0x14` flags (`0x100` = still touching / overlapping, `0x10` = damps the spin), `+0x24` handle of the other body (u16, compare with a worm's `+0x2c`; `0xffff` = none), `+0x28` other avatar.
- **Payload fields:** `+0x5d` flags: 4 = had its first hard hit, 8 = just launched, ignores what it touches with flag `0x100`. `+0x60` payload type. `+0x98` ticks without touching; at 10 `0x93b7c0` clears `0x5d & 8` (via `+0xf4` = `0x93b7b0`). `+0xb0` wind factor and `+0xb4` gravity factor, copied from the weapon data at launch and read every tick (`0x93c6e0`): both 0 = it floats where it is.
- **Body** (`World + 0xa01f0 + 0xa4 * handle`): `+0x08` restitution, `+0x14` half box, `+0x50` position, `+0x58` speed, `+0x64` spin, `+0x74` second copy of the position. After writing a position into both, call `0x953390` (esi = World `*0x194f6c8`, di = handle): it puts the body into the collision grid.
- **How two bodies react:** `int *(World + 0x77d68 + 0x12c * other + 4 * *0xf2f710)` = 0, 1, 4 collide, **2 = no impact at all**; 1 and 4 obey the "just launched" flag; 4 is the one the game treats as a worm in cluster, banana and water bomb. `*0xf2f710` = index of `PayloadSensorMask`, only set at run time. `0x470c20` is the same lookup with checks. Mask names: `find.py str SensorMask`.
- **The game's own sticky flag `0x5c & 0x10`** (script `BounceBehaviour` Sticky) only sets speed, spin and restitution to 0 at a hit, and gravity to 0 only if the normal points down (ceilings). On walls and worms the payload slides off. It also stops the "first hard hit", so a holy hand grenade with it never starts its countdown. `0x20` (StickyWithGravity) is the same without the gravity part.
- **First hard hit:** `0x93d570` compares the squared speed before and after; a loss of more than `*0xd1ab18` calls vtable `+0xb8` once: base `0x93c220`, time bombs `0x8d3340` (shows the countdown), **holy hand grenade `0x8e4410` and poison bomb `0xaa5580` start their fuse there (`BlastDelay`)**, mine `0x8e2110`.
- **Classes with an impact of their own** (`+0xf0`; these don't all pass `0x93d570`): cluster `0x8eaf50` and banana `0x8ee380` never call the base (byte `+0x118` 0 = fragment, explodes; 1 = the bomb, bounces by physics alone), dragon ball `0x8e8840`, homing `0x8e3670`, bunker buster `0x8eb6a0`, donkey `0x8eab60`, armageddon `0x8ee850`, animals `0x8ef030`, mole `0x8e09e0`, old lady `0x8dece0`, super sheep `0x8d41e0`; water bomb `0x8d2a90`, water strike `0x8d24d0` and flame `0x8e5060` call the base first.

| Class vtable | Launch `+0xa0` | Tick `+0xa4` | Recycle `+0xa8` | Detonate `+0xb4` | First hit `+0xb8` |
|---|---|---|---|---|---|
| BasePayload `0xdec40c` | `0x93e130` | `0x93b640` | `0x93e030` | `0x93fd20` | `0x93c220` |
| ProjectilePayload `0xdf19dc` | `0x8db9b0` | `0x93b640` | `0x8db990` | `0x8dbcc0` | `0x93c220` |
| TimeBomb `0xdf2044`, Grenade `0xdf0e3c`, EMP `0xdf0aa4` | `0x8d3630` | `0x8d33d0` | `0x8d35a0` | `0x8dbcc0` | `0x8d3340` |
| Cluster `0xdf03cc` / Banana `0xdeff14` | `0x8eb040` / `0x8ee470` | `0x8d33d0` | `0x8d35a0` | `0x8dbcc0` | `0x8d3340` |
| HolyHandGrenade `0xdf0f54` | `0x8e4620` | `0x93b640` | `0x8e4170` | `0x8e4680` | `0x8e4410` |
| PoisonBomb `0xde7e7c` | `0xaa5900` | `0xaa51d0` | `0xaa58b0` | `0xaa5bf0` | `0xaa5580` |
| Dynamite `0xdf085c` | `0x8e8190` | `0x8d33d0` | `0x8e7e60` | `0x8e8320` | `0x8d3340` |
| Mine `0xdf1184` | `0x8e2300` | `0x93b640` | `0x8e2260` | `0x8dbcc0` | `0x8e2110` |
| Bazooka `0xdf002c` | `0x8ee190` | `0x93b640` | `0x8db990` | `0x8dbcc0` | `0x93c220` |
| Homing `0xdf106c` | `0x8e3ad0` | `0x93b640` | `0x8e3a90` | `0x8dbcc0` | `0x93c220` |
| Petrol `0xdf1694` | `0x8de250` | `0x93b640` | `0x8db990` | `0x8dbcc0` | `0x93c220` |
| WaterBomb `0xdf215c` | `0x8d28a0` | `0x93b640` | `0x8db990` | `0x8d2bd0` | `0x93c220` |
| Animal `0xdefc9c`, Sheep `0xdf1c0c` | `0x8f0500` / `0x8d7240` | `0x8eee80` / `0x8d65d0` | `0x8f0080` / `0x8d6ed0` | `0x8f0790` / `0x8d7280` | `0x93c220` |

Per-tick payload update: `0x93beb0`(payload, now) calls vtable `+0xcc`, `+0xd0`, `+0xec`, then the display ones `+0xd4` .. `+0xe4` outside simulations. Values from the weapon script by name: `0x93ca60` (float; eax = out, ecx = name, stack payload), `0x93cad0` (bool), `0x93c980` (int).

## Input, HUD, map and match end, all static unless noted
| Address | Name | Notes |
|---|---|---|
| `0x9af560` / `0x9af5d0` | Input event value / channel | eax = event pointer; float at event `+0x1c`, channel at `+0x14`. Channel number from its name: `0x9e7250` cdecl("WalkLeftRight"), table filled after the mods load |
| `0xb5ec20` | World to GUI position | cdecl(float world[3], float out[3]), eax = camera (0 = the game's). Result: 0,0 = BOTTOM LEFT corner, y up, size = floats `*0x194e8a4` `+0x1fc` / `+0x200` (subtract half for a centred position, like the worm name tags at `0x842000`). `0xb5ee00` = same plus al = on screen |
| `0x895fb0` | HudReticle update | thiscall ret 4, like HudPowerBar `0x8981d0`: byte `+5` wanted, `+6` current visibility |
| `0x7968a0` | Carve crater | eax = land + 0x28, stack x, y, radius, ret 0xc; al = NOTHING was removed. Only explosions use it, and they cut a second time with `0x798cb0` |
| `0x7aed10` | Find free spot on the map | stdcall(land `*0x1950854`, float out[3], body handle*); tries up to 32 random places by moving that body there; out[0] <= 0 = none |
| `0x937e70` | Spawn weapon payload | stdcall(PayloadMan, weapon id, payload type, float pos[2], byte) ret 0x14; the map's start mines use (25, 19) |
| `0x8e1ff0` | Mine placed by the map (pre-launch, slot `+0xac`) | sets the 4 s arming delay flag and rolls dud: match spec byte `0x195cf38` (+ stride) = duds on, chance `0x9c83a0` |
| `0x7e0050` | Push worm | ecx = worm, eax = float push[2]; lets go of the ground |
| `0x46e500` | Set body speed | ecx = body, eax = float speed[2] |
| `0x885290` callers | | turn time returns to `0x888a77`, retreat time to `0x88846c`, hot seat to `0x889c3b`, grace period to `0x886b3a` |
| `0x7d23db` | WormMan destroyed | `*0x195081c = 0`. Live: in a rematch a new WormMan exists before the next frame |

Body `+0x14` holds HALF the width and height (the worm stats CollisionBoxWidth/Height too); the position is the middle. Live: worm about 2 x 4 half, map about 1000 wide, normal gravity -200.
Crash `0x6b4de1` (write access violation) appears in dumps from before ChaosMode existed; cause unknown.

## Found while fixing Big worms and Opposite day (static)
- `0x7d6e80` Worm on/off (esi = worm, stack: on, also body): worm `+0x54 & 1`, body flag through `0x95a3a0` / `0x95a300`.
- `0x953450` stdcall(PhysicsMan `*0x194f6c8`, body index, sensor `*0xf2f700`, mask 0x7bbff) ret 0x10: al = the body overlaps land or another object where it is now. `0x7aed10` tests its random spots with it.
- `0x7d9010` Worm::ShockDamage is only called through the vtable (`0xdf5e70`, from `0x7e039f` and `0x957bc7`). It sets results <= 0 to 0 (`0x7d90eb`), so blast damage has to be negated after it returns.
- Match HUD, bottom right: turn timer, match time and wind take the last 16% of the width from about 70% of the height down (store screenshots).

## Found while fixing Double tap, Solid ground, Bouncy castle and Minefield (static)
**Worm states** (`+0x1a8`, table built at `0x7e1190`): 8 Jumping, 0x10 Falling, 0x20 Blasted, 0x40 Sliding, 0x80 Recovering, 0x100 Drowning, 0x200 Dying, 0x400 Dead, 0x800 KnockedOut, 0x1000 OnGadget, 0x2000 Surrendering, 0x4000 Resurrection, 0x8000 Electrocution, 0x10000 WaterPush; 1 = idle, 2 = walking (names of these two not read). `+0x1ac` = substate, `+0x1a2 & 0x80` = may fall.

| Address | Name | Notes |
|---|---|---|
| `0x7d6ac0` | Worm set state | eax = worm, stack state, ret 4. The game uses 0x10 when a worm walks off an edge |
| `0x7dea80` | Worm landing | stdcall(worm, float impact speed) ret 8, only caller `0x7df6e5`: sends Damage-Fall and, for the active worm, sets `*(*0x1914ec4 + 0x28) = 3` = hurt, which ends the turn even at 0 damage |
| `0x7d3e10` | Fall speed | stdcall(float height) ret 4 -> st0. Highest point of the fall: worm `+0x388` |
| `0x7ded40` | Worm gets / loses control | stdcall(worm, bool) ret 8. The push `0x7e0050` calls it with 0, so pushing the active worm takes the control away |
| `0x9394b0` | Make payload pool | stdcall(PayloadMan `*0xf33c10`, type, count, recycle, class name) ret 0x14. Pool = PayloadMan `+0x24 + 12 * type`: {recycle, begin, end}. All made in `0x939910` |
| `0x936b80` | Take payload from pool | none free: with recycle it removes the oldest and reuses it, without it fails (no shot) |
| `0x7973c0` | Is there land at a point | esi = land `*0x1950854` + 0x28, stdcall(float x, float y) ret 8, eax = 1 solid. Changes nothing. Outside the map: 1 on cave maps (land + 0x111c & 2), else 0. Land is kept as solid spans per column | static |
| `0x798cb0` | Carve crater, second cut | eax = land + 0x28, stack x, y, radius. Explosions call it at `0x8c2f5f` unless the radius is <= 1e-5; 9 other callers (tools etc.), so change the value Land-Gouge-Radius instead |

Payload types (`0x939be0` = names): 1 Bazooka, 2 HomingMissile, 3 Grenade, 4 Cluster, 5 Banana, 6 DragonBall, 7 Sheep, 8 HolyHandGrenade, 9 SuperSheep, 0xa Petrol, 0xd Napalm, 0xe Armageddon, 0xf Buffalo, 0x10 SentryGun, 0x11 Donkey, 0x12 BunkerBuster, 0x13 Mine, 0x14 Dynamite, 0x15 AirStrike, 0x16 OldLady, 0x17 Skunk, 0x18 Mole, 0x19 Electromagnet, 0x1a FlameThrower, 0x1b Poison, 0x1c BoggyB, 0x1d WaterBomb, 0x1e WaterStrike, 0x1f-0x23 crates (health, weapon, utility, coin, vital), 0x24 Barrel, 0x25 PlugHole, 0x26 Explosion, 0x27 PoisonBomb, 0x28 WormCharm, 0x29 MegaMortar, 0x2a BovineStrike.
Pool sizes: 1 with recycling for bazooka, homing missile, grenade, holy grenade, dynamite, petrol, sheep, super sheep, buffalo, donkey, bunker buster, old lady, skunk, mole, water bomb, poison bomb, dragon ball. Others: mine 32 (no recycling), sentry gun 8, cluster and banana 6, air strike 5.
Drop `+0x62` = the player controls this shot: `0x936f10` then stores its handle at PayloadMan `+0x20`.

**Mine** (vtable `0xdf1184`): state `+0x100`: 0 arming, 1 armed, 2 fuse burning, 3 EMP, 4 placed by the map, 5 dud. `0x937e70` gives state 4: harmless until `+0x110` (4000 ms), then armed. An armed mine lights its fuse as soon as a worm is in the trigger body `+0xf8`. Fuse `+0x118` = match spec byte `0x195cf39` seconds (0xff = random) unless the drop has one. `+0x114 & 1` = dud.
Mine tick `0x8e3400` -> `0x8e31c0`(mine, now). Trigger test `0x8e1d40` (Scout worms don't set mines off). A burnt down fuse: `0x8e2fc0` turns the mine into a dud or detonates it. `0x588a30`(4) = the random fuse of 0 to 3 s, so a normal mine may go off at once.
**Time limit of every payload** (static; fits the live logs): `+0x94` = Drop `+0x14` (launch time) + HardTimeOut from the weapon data, -1 = none. `0x93b4a0` compares it with the match time every tick; when it is over, vtable `+0xf8` runs: mines detonate (`0x8e1a20`), others vanish (`0x93b3a0`). A mine's first hard hit (`0x8e2110`) sets it to -1.
**`0x937e70` leaves Drop `+0x14` at 0** (`0xb7f3b0` clears the drop), so the limit counts from the start of the match: fine in round 1, but later a spawned payload is over it at once and blows up or vanishes in the next tick (live 2026-12-30: 25 mines gone after 0.2 s in round 6). After spawning add the match time to `+0x94` and write it to `+0x74` (launch time, also used to recycle the oldest).

## Anti-aliasing and Cg shaders (static)
`/AA` is only `None` or `Fxaa` (option at `0xd6c458`, written at `0xa513eb`); there is no MSAA. FXAA is a fullscreen Cg fragment shader (`Root.FXAA.Frag`).
Cg profiles are ARB assembly programs (`GL_VERTEX_PROGRAM_ARB` / `GL_FRAGMENT_PROGRAM_ARB`; fragment is GLSL on one vendor path), so `glUseProgram(0)` does not turn them off.

| Address | Name | Notes |
|---|---|---|
| `0xb177b0` | FXAA setup | builds the fullscreen pass; instance pointer `0x194f458` |
| `0x6cb0d0` | Fragment profile on | context `+0x2e0` profile, `+0x2e5` enabled flag; off = `0x6cb110` |
| `0x6cb150` | Vertex profile off | context `+0x2dc` profile, `+0x2e4` enabled flag |
| `0x6cb1d0` | Pick fragment profile | latest Cg profile, or GLSL (0x1b60) when the vendor check returns 2 |

## Found for ChaosMode 1.1.0 (static)
**Turn logic:** tick `0x889f90` (stdcall TurnLogic*, key), state `+0x3c`: 8 hot seat, 0xb in turn (`0x8884e0`), 0xd damage applied mid-turn (`0x8891e0`), 0xe retreat (`0x8877d0`), 0xf settling (`0x889a20`), 0x19 leaving play. `*(TurnLogic + 0x34) + 0x28` = 3: turn over.
Turn stats (`*0x194f6b0`): `+0x38` team, `+0x3c` worm index, `+0x50` water level, `+0x58` gadget busy, `+0x59` someone hurt, `+0x5a` active worm hurt, `+0x5b` fired.
Worm states (`+0x1a8`) below 8: 1 Stable, 2 Walking, 4 Turning.

| Address | Name | Notes |
|---|---|---|
| `0x8875f0` | Leave turn | stdcall(TurnLogic*) ret 4, 5 callers; goes to state 0xf, which waits until `0x886050` (esi = TurnLogic) says nothing moves. Recorded damage is applied after that |
| `0x7d9750` | Worm: apply recorded damage | Worm vtable `+0x8c`, calls `0x957f50` |
| `0x7cf240` | Next dying worm | stdcall(WormMan*) -> worm index or -1: on the map (`+0x54` bit 0), 0 health, state bits 8 and 9 clear. Asked at the end of every turn after the damage (`0x8890e0`) and again after each death; `0x7d9e70` then blows that worm up. Setting health to 0 before it is enough to kill a worm the normal way. Hooked by GameModes (static) |
| `0xee4f84` | Team colours | 5 x RGBA bytes, index = `*(0x195b350 + 0x24c * team)` (static) |
| `0x7d4a10` | Worm::SetHealth | thiscall(worm, int) |
| `0x7d3450` | Activate the worm at the hot seat | runs before PickWind |
| `0x967fd0` + `0x7d3330` | Worm Select | first: edi = worm index, stack turn stats, sets `+0x3c`; second: eax = WormMan, makes that worm the active one |
| `0x7e0320` | Worm event handler | reads the story: Shock-Limit, Damage-Fall, Damage-Health, Lightning, resurrection (from `0x7e092e`) |
| TakeDamage return addresses | | `0x7e0420` / `0x7e043a` blast, `0x7e05b7` fire, `0x7e06f1` fall, `0x7e0804` Damage-Health |
| `0x7d6d00` | Resurrection start | esi = dead worm: `+0x1d8` = 1, state 1, then 0x4000. The game then gives health, `0x7d6e80` (on), teleport, vtable `+0x74` (0), `0x884a80` (stdcall `*0x1914ec8`), `0x7d6840` (eax = worm, sensors), `0x821990` (eax = `*0x19507ac`) |
| `0x7d88f0` | Dead state enter | the body stays, as the gravestone |
| `0x8d1700` | Anything still moving? | stdcall(`*0x194f734`): list of up to 32 kinds of activity |
| `0x9a6b10` | Team name | ecx = team, stack XString* out, caller cleans |
| `0x7b69c0` | Send "Select" (weapon choice) | esi = id (one byte), stack 1 = stamp 33 ms ahead, caller cleans. Nothing happens offline (`*0x19db2dc` = 0) or if the player on turn isn't at this PC (`*0x19db2f8` `+0x30` = 0) |
| `0x7b6220` | Read "Select" | edi = int* id, al = got one that is due. Polled every tick by HudEquipPanel `0x89f190`. Ids above 0x46 are only logged as `[unknown equip]` |
| `0x7b60f0` / `0x7b6870` | Read the second panel message / send purchase | |
| `0x8dbcc0` / `0x93fd20` | Payload detonate / its explosion | the payload is still at its place when `0x8c27d0` runs |
| `0x8e21a0` / `0x8e2fc0` | Mine: light the fuse / burning | state 2 ends at `+0x104` (match time `*0x194f618` `+0x2c`) |
| `0x90c6a0` | Armageddon launch | random x = rnd * land `+0x10e0`, y = land `+0x10e4` + 240 (land = `*0x1950854`: width, height) |
| `0x91f580` | Lightning strike | hits through a sensor, no ExplosionMan |

Payload types: 1 Bazooka, 2 Homing, 3 Grenade, 4 Cluster, 5 Banana, 6 DragonBall, 7 Sheep, 8 HolyHandGrenade, 9 SuperSheep, 10 Petrol, 13 Napalm, 14 Armageddon, 15 Buffalo, 16 SentryGun, 17 Donkey, 18 BunkerBuster, 19 Mine, 20 Dynamite, 21 AirStrike, 22 OldLady, 23 Skunk, 24 Mole, 25 Electromagnet, 26 FlameThrower, 27 Poison, 28 BoggyBGrenade, 29 WaterBomb, 30 WaterStrike, 31-35 crates (health, weapon, utility, coin, vital), 36 Barrel, 37 PlugHole, 38 Explosion, 39 PoisonBomb, 40 WormCharm, 41 MegaMortar, 42 BovineStrike.
`0x937e70` always launches stage 0 of a weapon (Drop `+0x10` = 0), so cluster fragments can't be spawned with it.

## Rendering, depth and ray tracing (static, except where marked)
The render pipeline is a list of named surfaces, canvases and passes ("Define Surface / Canvas / Pass", parser `0x63c5a5`, writer `0x63f7a0`). Objects name their passes, e.g. `Main:Landscape,ForegroundShadow:Shadow`. The script itself was not found in the bundles.
Shader source is readable Cg text in `ShaderProgLibrary.xom` / `PostProcessShaderLib.xom`. `/AmbientOcclusion` is not SSAO: in the shader text it only samples an `ambientmap` texture on the landscape.

| Address | Name | Notes |
|---|---|---|
| `0x6cac50` | Bind canvas (live) | stdcall(XOglContext*, canvas) ret 8, canvas 0 = the window. Canvas `+0x18` colour image, `+0x1c` depth image. Hooked by DepthView |
| `0xe22ab0` | Vtable entry of `0x6cac50` | its only reference: patch it when MinHook already has the function |
| `*0x194ea3c` | GL state cache | `+0xec` matrix mode, `+0xf0` last matrix loaded; `0x6dc960` = cached glLoadMatrixf (cdecl, float[16]) |
| `0x6cad35` | Canvas bind: attach depth | depth is a 2D TEXTURE (glFramebufferTexture2DEXT, GL_DEPTH_ATTACHMENT), name = depth image `+0x30`; colour attach just before, at `0x6cacfe` |
| `0x1950f5c` | glFramebufferTexture2DEXT pointer | 5 calls, all in the canvas code (6th reference `0x6d7f2c` probably fills the pointer): one hook sees every colour and depth texture |
| `0x7870f1` | Final composite setup | binds `ScreenDepth`, `BlurDepth`, `IlluminationMap` as shader textures; uniforms (FrontRearDepth, campos, LightDir, DOFFrontDepth) set in `0x7865e0` |
| `0x819650` | Depth canvas setup | surfaces `AASurfaceDepth`, `OffscreenBackColourOnly`, pass `DepthForWaterPass:BlitWaterDepth` |
| `0xc8a624` / `0xc8a63c` | Imports glDrawElements / glDrawArrays | 17 / 16 call sites: capture geometry here. Skinned meshes are skinned in the vertex shader (35 bone matrices, `skinMatrixs`), so their captured vertices are in the rest pose |

The exe is not large address aware: 2 GB for everything, so keep big ray tracing buffers in GPU memory only.
Checked live with a test program outside the game (RX 9070 XT, driver 26.5.2): AMD's 32-bit Vulkan driver has no ray tracing extensions (the 64-bit one has). D3D12 DXR 1.1 does work in a 32-bit process, and OpenGL reads its result without a copy through a shared resource (`GL_EXT_memory_object_win32`, handle type 0x958A, dedicated).
Depth textures at 2560x1440 (live, in the menus, all GL_DEPTH24_STENCIL8): 2560x1440 with colour, 2560x1440 depth only, 1280x720 and 640x360 with colour, 1024x1024 depth only (probably the shadow map). The scene depth is the first one bound in a frame (DepthView buffer 1): terrain and worms, still intact at SwapBuffers, in menus and matches.
Order of a frame (live, menu): blur targets, scene colour + depth cleared, small target 14/15, shadow map (depth only, same number of draws as the scene), scene drawn, depth-only full size, scene twice more, blurs, composite, then window + HUD. Scene camera: near 30, far 14000; the terrain is about 600 to 1100 away.
Light direction: theme values `LightDirectionX/Y/Z` (names at `0xce040c`..`0xce042c`, used at `0x81aeb7`..`0x81af69`), shader uniform `LightDir` set in `0x7936f1` (landscape) and `0x7865e0` (composite) (static).

## Day and night cycle (static)
- `*(float*)(*0x194f6ac + 0x240)` = time of day 0..1 (0.5 = noon, 0 = midnight). `0x4113e0` returns it; written at `0x87a5df` and `0x87a667`; `0x818a6e` multiplies it by the length of the theme clip, `0xaeb1a5` reads it in the HUD code. The HUD dial's shader value is `DaytimeNum` (`0xaeba3d`).
- The clip is `DayNightAnimClip` in `DataPC/Bundles/<Theme>Theme.bdl` (83.33 s in all five themes). Layout: float length, name, u32 curve count, then per curve 2 bytes `01 01`, u16 0, u16 key index, 8 more bytes, u32 frame count, frames of 6 floats (4 tangents, time in seconds, value). Key table before it: 4 flag bytes (last = component, colours 0/1/2 = R/G/B) + varint string index.
- Useful curves (prefix `Sky4Overlays`, `Sky4Overlays23`, `Sky_Japan` or `Sky_MAT`): `MoonsunoffsetColorR/G` = where the disc is (texture offset), `MoonsunblendNum` = sun or moon, `SkyblendNum` = 1 by day, `StarsblendNum`; `Aurora_strength1Num/2Num` on Viking (1.2 at midnight, 0 at noon). Sun lights shine about 0.25..0.75, moon lights the rest. The disc's path differs per theme.
- Crash reports with `0x6b4de1` look like the program's exit; they exist from before RayTracing. Cause unknown. The crashing code drops a reference (`dec [ecx+4]`) on an object whose memory is no longer writable, called from the shutdown function `0x55e100` (static + 4 dumps of 2026-12-29). The same exit crash can also show up as `0x53f594`, one call deeper (return address `0x6b4dee`; dump of 2026-12-30 01:15).
- Crash in `fmodex.dll+0xba3b9` (write access violation, FMOD sound engine): two dumps of 2026-12-29 (22:48 and 23:13, 8.5 and 13 min after the start), once under FMOD's per-frame update, once under game code calling into FMOD through `0x9c9b17`. Not at exit. Cause unknown, the logs were overwritten.

## Teams of a match (static)
The game calls a side an "alliance". The lobby keeps a table of its players (slots); every PC builds the match from its own copy.
Slot table `0x1958020`: byte number of teams, byte number of alliances, from `+4` one record of 0xf8 bytes per slot: `+0x34` alliance (0-3), `+0x35` is CPU, `+0x38` name.

| Address | Name | Notes |
|---|---|---|
| `0x9eb480` | Count alliances | no arguments; writes `0x1958021` from the slots. Called right before a match is built: `0x9f128b` (lobby), `0xa4c112` (local match), `0x9ef0a6` (neither, no direct caller). Hooked by GameModes |
| `0x9f1230` | Build match spec | called by `0xa7c1e0` (network lobby) and `0xa4c142` (local) |
| `0x9ec250` | Slots to match alliances | count `0x195bc74`, from `0x195bc7c` 0x18 bytes per alliance: number of teams, team indexes |
| `0x9eb550` | First free alliance | for a new player; two sides if `*0x194f5e0` = 1, else four |
| `0x9ee5c0` | Set slot | stdcall-like (slot, record*) |

## Battle Royale crash of 2026-12-30 21:44 (live dump, fixed)
Jump to address 0, return address `GameModes.dll+0x9ac1` = `glUseProgram` in `Art::storm`, first frame of the match. Not the game: `art.h` declared the OpenGL pointers `static`, so every .cpp had its own; `scene.cpp` loaded its copies, `royale.cpp` and `king.cpp` drew with empty ones. Now `inline`. Protect the King had the same bug. `arttest` is one .cpp and could not see it.

## Hot seat and the network turn (static)
The hot seat is the countdown before a turn, TurnLogic state 8, also entered when its time is 0.

| Address | Name | Notes |
|---|---|---|
| `0x8892b0` | Hot seat tick | esi = TurnLogic, no stack arguments, one caller (`0x88a0a4`). `0x8859c0` counts the turn clock down by 33 ms, then turn stats `+0x54` ("start now", set by the player's first input at `0x7de553`, `0x7db391`, `0x7db4f7`) starts the turn. Skipping it freezes both. Hooked by GameModes |
| `0x7de500` | Worm input handler | thiscall(worm), one caller in the worm tick (`0x7e1c0d`); walking, jumping, fuses. Also active in the hot seat. Hooked by GameModes |
| `0x7d82e0` | Worm's gadget tick | stdcall(worm, key) ret 8; callers `0x7e19b9`, `0x7e1bf6` |
| `0x7b6d20` | Announce the next player | called by `0x889950`, before the hot seat (state 7 waits, state 8 is the hot seat). So "Select" and "Input" messages already belong to the new player in the hot seat |
| `0x7b81d0` | End the network turn | called when the turn is left (`0x886b0f`) |
| `*0x19165c8` | Network turn step | `0x7b8130` -> `0x7b8110` (wait for sync) -> `0x7b80a0` (sets the player on turn `*0x19db2f8`) -> `0x7b7f50` (at this PC) or `0x7b7a10` (remote) |
| `0x195bc74` | Alliances of the match | count; from `0x195bc7c` 0x18 bytes each: number of teams, team indexes |
| `0x195b344 + 0x24c * team` | CPU name | XString, length at `-8`; empty for a human team |

## The finished picture (SmokeEffect, 2027-01-02)
Not a full screen pass: a rectangle IN THE WORLD at z = 0, x -1024..2048, y -1024..1024, drawn with the scene camera. Seen from the side it vanishes and the window stays black; the cut runs along the worms' row (live, two screenshots). Its shader (`PostProcessShaderLib.xom`, readable Cg) reads the picture by screen position and the smoke by texture coordinate; y < 0 there = no smoke. Turning its corners to the camera brought the picture back (live, FirstPerson 0.1.2), so it has no transform of its own.
SmokeEffect = `*0x1950874`: `+0x84` corners (4 x float3), `+0x60` smoke coordinates (4 x float2), `+0x88` shape, its `+0x48` geometry. Uniforms, 4 floats at their `+0x20`: `+0x98` campos (w = blur per depth), `+0xa4` LightDir (w = sharp depth), `+0xb4` FrontRearDepth, `+0xa0` screenres, `+0x9c` waveanim.
Vertex data: `+0x2c` of the set = shared buffer (word `+4` users, `+0x18` size, word `+0x1c` version, data from `+0x20`); `0x59be10` cdecl(&buffer, count, size, flags) gives a private copy; byte `+0xb` |= 2 = changed.

| Address | Name | Notes | Status |
|---|---|---|---|
| `0x7826a0` | Make the rectangle | stdcall(SmokeEffect); only once, `0x195087c` = `0xed6278` afterwards | static |
| `0x7836b0` | Smoke coordinates of the rectangle | edi = SmokeEffect; from the rectangle `0xee6a24` | static |
| `0x7821d0` | Camera values for the picture | thiscall(SmokeEffect, camera) ret 4, only call `0x9dd6f6`, every frame after `0x783890`. Sharp depth = 1 - 20 / z, blur = 8000 / (z + 100) unless `*0x1950870` > 0: infinite for a camera at z = 0 | static |
| `0x786000` | Make shape and shader | stdcall(SmokeEffect, node) | static |

No glScissor in the exe's imports (dead end when looking for the cut).

## Camera (2027-01-02; found for FirstPerson, whose 0.1.2 moved the camera live)
All camera classes keep their names in the exe (`Trace/re/vtables.json`): CameraMan (`*0x195079c`, queue of requests) -> `+0x170` BadCameraMan -> 11 cameras at `+0x40` (Tracking, Local, FreeView, Target, Replay..., `+0x228` = index of the active one).
**Scene camera** (XCamera, vtable `0xe0f7dc`): `*(*0x194e8a4 + 0x3c)`, the same object as BadCameraMan `+0x20`. Everything drawn and `0xb5ec20` use it.
Fields: `+0x14` view matrix, `+0x54` its inverse, `+0x94` projection, `+0xd4` its inverse, `+0x104` frustum (left, right, bottom, top at distance 1, near, far, byte orthographic), `+0x120` position, `+0x12c` look-at, `+0x138` up, `+0x144` / `+0x145` / `+0x146` view / inverse / inverse projection out of date.
Slots, all stdcall(camera, ...): `+0x14` view, `+0x18` inverse view, `+0x20` projection, `+0x28` / `+0x2c` get / set frustum, `+0x30` / `+0x34` / `+0x38` set position / look-at / up, `+0x3c` / `+0x40` / `+0x44` get them, `+0x50` world to screen.

| Address | Name | Notes | Status |
|---|---|---|---|
| `0x8537a0` | Camera update | BadCameraMan vtable `+0x28` (`0xdf3ebc`, its only reference), stdcall(BadCameraMan, time) ret 8. Runs all cameras, blends and writes the scene camera; copies its old position to turn stats `+0x78` first. FirstPerson replaces the vtable entry | static |
| `0x853080` | Write the scene camera | last step of the update, blends from one camera to the next | static |
| `0x84d5d0` | Camera moves towards its goal | BaseCamera vtable `+0xd4`; speeds from the data tree `Camera` (`PositionBlendSpeed`, `LookAtBlendSpeed`) | static |
| `0x84f090` | Set scene camera | stdcall(BadCameraMan, XCamera), after the window was made anew | static |
| `0x7a32c0` | New window size | rebuilds the canvases and the scene camera, keeps position and look-at | static |
| `0x9e0ed0` | Scene camera defaults | near 30, far 14000, 0.2623 = half height at distance 1 (29 degrees) | static |
| `0x957c50` | Worm facing | vtable `+0x7c`, returns worm `+0x50`: 0 = left | static |
| `0x895e80` | HudReticle set | position `+0x28`, aim direction `+0x34` (x, y, z). HudReticle = HudMan (`*0x1950780`) `+0xfc`, all HUD parts from `+0xf8` in the order of the `kHudComponent_` names | static |
| `0x896069` | HudReticle: where is the gun on screen | call of `0xb5ec20`; then adds length `+0x20` * grow * aim direction. FirstPerson redirects this call | static |

## Achievements (found for LostAchievements)
Steam ids = the names in the exe (`0xdf675c`...): TarasInAPinkle, GroupUp, HighAndDry, NotAgain, TempleTerror, Mesmerised, WormForTheJob, LikingTheTaste, VeryMoreish, ManVsWorms, BestClanEver, ConfidenceBoost, SittingPretty, ShowOff (ids 0-13 of the checker factory, in this order). Same ids in Steam's schema, all settable by the client.
`ISteamUserStats` v011 slots used by the game: `+0x1c` SetAchievement, `+0x28` StoreStats (both live, called by LostAchievements), `+0x58` / `+0x5c` and up = leaderboards. `BestClanEver_Checker` vtable `0xdf68fc`, `ConfidenceBoost_Checker` `0xdf690c`; a checker holds its name at `+8`.
The checkers' constructors (`0x4cc340`, `0x4cc3c0`) have no direct callers (dead end): the objects are built inline.

| Address | Name | Notes | Status |
|---|---|---|---|
| `0x518320` | Steam: award achievements | takes `AchievementName` from the request, looks the Steam id up in `AchievementsDefs`, then SetAchievement (`0x518742`) and StoreStats (`0x51874d`). The only place that sets one; only call `0x516b0d` | static |
| `0xb7ecd0` | Make achievement checker | stdcall(id 0-14) | static |
| `0xadfe30` | Check achievement | cdecl(checker, data); manager `*0x19db8a0`, vtable `+8` | static |
