# FirstPerson mod (shelved 2027-01-02)

**Not built, not released** (not in `CMakeLists.txt`, `mods.txt` or the player README). The user tried 0.1.2: "It works but it is pretty bad", not worth going on with. The code stays for what it found out about the camera and the finished picture.

Client-only, off by default. Puts the camera at the eyes of the worm whose turn it is; it turns with the worm and follows the aim up and down. V (rebindable) switches it, setting `fov`.

`view.h`: where the eye is and where it looks, gliding between the game's 30 steps a second. No game code; `test/viewtest.cpp` checks it.
`firstperson.cpp`: three pointer patches, no MinHook (addresses in `decomp/README.md`, "Camera"):
- `0xdf3ebc`, vtable entry of the camera update `0x8537a0`. The game's camera continues from its last place, so its state (`+0x14` .. `+0x147`) is put back before the update and saved again after it; then the scene camera gets ours. Near plane 0.5 instead of 30.
- The call at `0x9dd6f6` of `0x7821d0` (camera values for the finished picture): blur and colours divide by the camera's distance from z = 0, so they get fixed values. Also puts everything back if the camera update stops (match left).
- The finished picture hangs on a rectangle in the world at z = 0 (SmokeEffect, `decomp/README.md`). First person turns its corners to our camera (`turn_picture`, every frame) and puts them back (`picture_back`). Without that the picture is black, or cut at the worms' row while turning (0.1.0 and 0.1.1, live). Smoke that the game paints flat on that rectangle is left out meanwhile.
- The call at `0x896069` in HudReticle: the crosshair goes to the middle of the picture. HudReticle itself is hooked by GameModes, so the call is redirected instead.

The eye is `ahead` (setting, 7) in front of the worm's middle, less where land is in the way. 0.1.0 had 2.6: the models in `SuperBundle.bdl` reach 2.3 (Soldier) to 4.6 (Heavy) forward, so that was in the worm's face. Don't shrink or hide the worm through its model scale: shots may start from its bones (not checked), that would desync.
Known limit: right at a wall there is no room, so the worm itself can fill the picture.

Worm on turn = turn stats `+0x3c`, alive, flag `+0x1a0 & 1`. Nobody on turn (between turns, after a death): the game's camera. It also shows the turns of other players and the CPU from their worm.
RayTracing and GameModes count on a camera that faces the map, so their lamps, fog, sun, storm and crown are in the wrong place in first person. To fix that, leave them out (`find_lights`, `draw_mode`) while `|dx| + |dy| > |dz| / 2` between the scene camera's position `+0x120` and look-at `+0x12c`. Built once, not kept.

`WormsLoader.log`: one `[FirstPerson]` line per turn (at most 30) with the worm, the angles and the game's camera.
Test, if it is picked up again: add `wl_mod(FirstPerson)` and `add_executable(viewtest FirstPerson/test/viewtest.cpp)` to the root `CMakeLists.txt`, run `viewtest.exe`, install only this folder, see `DepthView/CLAUDE.md`.
