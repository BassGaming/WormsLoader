# RayTracing mod

Client-only, on by default, for players since 0.6.0. Explosions, flames and projectiles as real lights with shadows and beams, daylight that fades below ground, bounce light, sun and moon that follow the game's day cycle, light from the backdrop, all from the depth buffer.
Keys (rebindable): numpad * effect on / off, numpad . next and numpad 0 previous debug view (off, split, diagonal split, light that is added, beams, daylight, occlusion, light sources, surface directions, distance, four at once).

`light.h`: the effect, OpenGL only. Light is added up in linear colour (picture value squared). Tracing and blur run at half size.
1. Copy of the picture (a pass can't read what it writes).
2. Light sources: pixels brighter than `threshold`, with mipmaps. Alpha = brightness * distance, so a mipmap knows the mean distance of its sources.
3. Trace: `rays` cosine rays of 12 steps; a hit gives bounce colour and occlusion. A ray that ends up behind something is narrowed down to where it crossed: a real surface is then close, a thin object is not (`thickness`), which keeps halos small. Then 32 fixed mipmap samples of the light sources, counted as floating 6 units in front of the surface: the terrain is flat, light level with it would do nothing. No shadow test for them.
   Then up to 40 point lights: one shadow ray each. The land is a flat slab, so a light level with it is moved in front of it for the shading (`light_at`).
   Backdrop light (`kSkySrc`, `sky`): a mipmapped picture of everything behind the worms' plane, read in 8 directions near and far; the land map fades it below the surface. So aurora, volcano or a burning hut need no code of their own. Only what is on screen counts.
4. Beams pass: light in the air along the view ray, cut by whatever is nearer than the light on the way to it on screen. Alpha = daylight: a shadow ray to the sun, and for the worms' plane how much ground lies towards the sun (24 steps, 90 units).
5. Two blur passes each, then upsampled by distance and applied; alpha untouched (the game's composite uses it). Relief: brightness of the paint counts as height for the point lights. Light is added as `1 - (1 - base) * exp(-light)`, so it never clips.
Pixel glow only counts for what is far behind the worms (distance > plane * 1.15). Bright land is paint; cutting out spheres around worms (0.3.0) left a visible circle on it.
Land map: 512 x 256 texture of the whole map in world space, 1 = solid. Daylight, daylight shafts in caves, mist (only in caves) and light through the ground use it, so they don't depend on what is on screen.
Sun and moon (`day_light`): one arc each, up on the right, over the top at 0.5 / 0, down on the left; light fades to 0 before they swap at 0.25 and 0.75. Orange when low, moon weaker and blue. The arc is simplified: the painted sun takes a different path per theme (curves in `decomp/README.md`).
Ground fog (beams pass, `fog`): made from the land map at the spot where the view ray crosses the worms' plane, so it stays put when the camera moves. Hugs land and sea, gathers in hollows, lit by sun or moon, lamps and the mean colour of the backdrop. Amount and colour over the day in `day_light` (most at sunrise, none 0.42..0.62), each day a bit different; explosions blow holes that close in 9 s. Nothing near the land may depend on what is on screen or on an exact depth test against `plane`: both made the 0.5.0 mist vanish and return with the camera.
Relief is for the land and the wall behind it only: on crates and worms it looked oversharpened.
Lamps are drawn before all this as shapes worked out per pixel (`kLampSrc`), with real depth.

`lamps.h`: where lamps go and how they fall, no game code. Hanging lanterns and mushrooms under a roof (2/3 of them), posts under the sky, 55 units apart, chosen by position only, so everyone gets the same ones. They come off when the land at `hold_x/y` goes or something hits them; bounce, then lie there with 60% light; drown in water. Only a picture: nothing writes to the game.
Every GL state it changes is put back, because the engine caches state. Only the light sources may use the mipmap sampler: other textures read as black with it, without an error.

`raytracing.cpp`: finds the inputs in the game.
- Scene = first render target of the frame with colour and depth as large as the window.
- Projection = the perspective matrix with the most draw calls while the scene is bound (glLoadMatrixf with the engine's matrix mode `*0x194ea3c + 0xec` = GL_PROJECTION).
- Runs when the scene target is left for the last time, counted in the previous frame (step 3 of 3 in a match); the HUD comes later. Setting `step` overrides it.
- Replaces pointers, no MinHook: vtable entry `0xe22ab0` (canvas bind `0x6cac50`), imports `0xc8a668` glLoadMatrixf, `0xc8a624` glDrawElements, `0xc8a63c` glDrawArrays, `0xc8a6a8` glCallList, `0xc8a01c` SwapBuffers. So it works next to DepthView.
- Lights (`find_lights`, only reads): projectiles from the payload pools, flames from FlameMan, both by body position; explosions through a jump at `0x8c2bc0` in the middle of ExplosionMan::Explode, because ChaosMode hooks its start and simulations don't get there. Position to view space with `0xb5ec20`, distance from how far apart two spots look. No match (WormMan 0) = only bounce light and occlusion.
- Time of day: `*(float*)(*0x194f6ac + 0x240)`, 0.5 = noon; no sky object = noon.
- Land: `0x7973c0` is the game's own point test. Whole map at match start, then 4 rows per frame, and the area of an explosion for 0.3 s. Lamps are placed 0.5 s after a new match is seen (new WormMan, or the match clock runs backwards).
- `WormsLoader.log`: every new order of render targets with a 3D scene once (max 12): colour/depth texture x draw calls, how often the scene was left, near / far. Once a minute in a match (`log_pace`): frame times with the effect on and OFF, the faster half against the slowest 2% (game CPU, swap = waiting for the GPU or FpsCap, this mod's CPU and GPU, draw calls), GPU time per pass. Once per match: distance of the map's corners; they must be equal, the land map counts on a camera square to the map.

Test: `build\Release\lighttest.exe` (in `build.bat`) checks lamp placement and falling, and runs the shaders on a made-up floor, wall, plate and glowing square. `lighttest.exe demo.ppm` draws a made-up match (before, morning, noon, evening, night with aurora, night with an explosion; hills, a cave with a shaft, lamps) to judge changes without the game. The test also renders the fog from five cameras and compares the same spots of the map. Prints the cost: 1.5 ms without and 2.4 ms with 32 lights at 2560x1440 with 8 rays on an RX 9070 XT; that scene is simple, a match may cost more.
Install only this folder, see `DepthView/CLAUDE.md`.
Limits: shadows and bounce light only know what is on screen; lamps are drawn in both halves of the split views.

0.1.0 (occlusion only) worked in a match, HUD untouched, but was rejected: "everything gets a dark halo". The terrain is a flat slab in the depth buffer, so occlusion only finds outlines. It looked good on moving leaves and props sunk into the ground.
0.2.0 (bounce + glow) worked, but: worms glowed, explosions gave no light, "no wow effect".
0.3.0 (point lights, beams, daylight, relief): works live, day and night, "way better". Explosion jump and flames work. The log lists the first 20 explosions with range and effect name.
0.4.0 (lamps, land map, cave mist and daylight shafts): works live, "now it looks really good". Explosions and lost ground bring lamps down, shots pass through; that is as wanted.
0.5.0 (day cycle, backdrop light, diagonal split, previous view): works live. Crates looked too harsh, the mist over the ground was loved but came and went with the camera.
0.6.0 (steady ground fog, softer crates, frame pacing log): fog and light swung around with the camera once the first worm had fallen off the map, because the camera was measured from that worm.
0.6.1: measured from the middle of the map.
Frame pacing live: median 3.9 ms (FpsCap at 250), slowest 2% 11 to 22 ms, of which the game's own CPU time is nearly all; this mod takes 0.2 ms CPU and 1.4 ms GPU. With the effect off the slowest 2% were 12 to 13 ms, also the game's CPU, but only 35 s in each of two minutes were measured.
