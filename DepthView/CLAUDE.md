# DepthView (developer tool)

Client-only, not for players (not in `mods.txt`). Draws a depth texture of the game over the finished frame: first step towards ray tracing / screen effects.
Keys: numpad + shows / hides it, numpad - goes to the next depth buffer. Setting `show` does the same as numpad +.
White = near, black = far, blue = nothing drawn there. Contrast is stretched to the range in the picture (32x32 samples), so grey values are not distances and can shift between frames.

- Hooks the canvas bind `0x6cac50` (stdcall ctx, canvas): depth image = canvas `+0x1c`, colour image `+0x18`, GL texture name at image `+0x30`. Only textures bound in the current frame are offered.
- Replaces the exe's import of gdi32!SwapBuffers (`0xc8a01c`): draws before the loader's overlay, so the Mods menu and the label stay on top.
- Shows what a texture holds at the END of the frame. If a pass clears or reuses it earlier, copy it at the bind that follows instead.
- `WormsLoader.log` lists every depth texture once: size, GL format, with colour or depth only.

Test: install only this folder (`build\out\Mods\DepthView` to `<game>\Mods\`): installing rebuilt copies of the other mods changes their file hashes, which the lobby check compares.
Status: live, hooks work and the shader compiles, 5 depth textures. Checked by the user in every menu and in a match: buffer 1 shows terrain and worms cleanly at the end of the frame, so no earlier copy is needed.
