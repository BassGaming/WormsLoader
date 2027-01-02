// Finds the moment in the frame when the 3D scene is finished and the HUD is still to come, and lets the mode draw there.
// The same way in as the RayTracing mod: pointers are replaced, so both work next to each other (ours runs after its light).
#include "art.h"
#include "game.h"

static Art s_art;
static void (*s_draw)(Art&);
static GLuint s_colour, s_depth, s_bound; // the scene's textures, 0 = not seen yet this frame; what is bound now
static int s_w, s_h, s_leaves, s_steps;   // how often the scene was left this frame / in the last frame
static float s_lens[3];                   // the scene's projection

typedef HRESULT(__stdcall* BindCanvas_t)(void*, BYTE*);
typedef void(APIENTRY* LoadMatrix_t)(const GLfloat*);
static BindCanvas_t o_bind_canvas;
static LoadMatrix_t o_load_matrix;

static void APIENTRY h_load_matrix(const GLfloat* m) {
    if (s_colour && s_bound == s_colour && !m[3] && !m[7] && !m[15] && fabsf(m[11]) == 1 && m[5] && m[14]) { // a perspective
        BYTE* gl = at<BYTE*>(0x194ea3c); // the engine's GL state cache, +0xec = matrix mode
        if (gl && at<GLenum>(gl, 0xec) == GL_PROJECTION) { s_lens[0] = fabsf(m[5]); s_lens[1] = m[11] * m[10]; s_lens[2] = m[14]; }
    }
    o_load_matrix(m);
}

static Vec ndc(float x, float y) {
    float world[3] = {x, y, 0}, hud[3] = {}, *point = world, *result = hud;
    __asm {
        pushad
        push result
        push point
        xor eax, eax // the game's own camera
        mov edx, 0xb5ec20
        call edx
        add esp, 8
        popad
    }
    BYTE* gui = at<BYTE*>(0x194e8a4);
    return {hud[0] / at<float>(gui, 0x1fc) * 2 - 1, hud[1] / at<float>(gui, 0x200) * 2 - 1};
}

static void draw_mode() {
    BYTE* land = at<BYTE*>(0x1950854);
    if (!at<BYTE*>(0x194e8a4) || !land || !s_lens[0]) return;
    // The camera looks square at the map, so two spots give the whole picture. Around the middle, never a worm: those fall off the map.
    const float x = at<float>(land, 0x10e0) / 2, y = at<float>(land, 0x10e4) / 2;
    const Vec a = ndc(x - 50, y - 50), b = ndc(x + 50, y + 50);
    View v = {};
    v.sx = (b.x - a.x) / 100; v.sy = (b.y - a.y) / 100;
    if (!(v.sx > 1e-5f) || !(v.sy > 1e-5f)) return;
    v.ox = (a.x + b.x) / 2 - x * v.sx; v.oy = (a.y + b.y) / 2 - y * v.sy;
    memcpy(v.lens, s_lens, sizeof s_lens);
    v.w = s_w; v.h = s_h;
    v.time = (float)fmod(api->time(), 3600); // small enough to stay smooth in the shaders
    BYTE* sky = at<BYTE*>(0x194f6ac);
    const float t = sky ? at<float>(sky, 0x240) : .5f; // 0.5 = noon
    v.day = fminf(fmaxf(.5f - 1.4f * cosf(t * 6.2832f), 0), 1);
    s_art.begin(s_colour, s_depth, v);
    s_draw(s_art);
    s_art.end();
}

static GLuint texture_of(BYTE* canvas, int off) { BYTE* i = canvas ? at<BYTE*>(canvas, off) : nullptr; return i ? at<GLuint>(i, 0x30) : 0; }

// XOglContext: make a canvas the render target, 0 = the window.
static HRESULT __stdcall h_bind_canvas(void* ctx, BYTE* canvas) {
    const GLuint colour = texture_of(canvas, 0x18), depth = texture_of(canvas, 0x1c);
    // The scene is left for the last time as often as in the frame before; then come the blur passes and the HUD.
    if (s_colour && s_bound == s_colour && colour != s_colour && ++s_leaves == s_steps && s_art.ok && at<void*>(0x195081c)) draw_mode();
    HRESULT hr = o_bind_canvas(ctx, canvas);
    if (!s_colour && colour && depth) { // the first target with colour and depth as large as the window
        RECT rc = {};
        GetClientRect(WindowFromDC(wglGetCurrentDC()), &rc);
        GLint old = 0, w = 0, h = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
        glBindTexture(GL_TEXTURE_2D, depth);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glBindTexture(GL_TEXTURE_2D, old);
        if (w && w == rc.right && h == rc.bottom) { s_colour = colour; s_depth = depth; s_w = w; s_h = h; }
    }
    s_bound = colour;
    return hr;
}

void scene_frame() {
    s_steps = s_leaves;
    s_leaves = 0; s_colour = s_depth = s_bound = 0;
    static HGLRC known;
    HGLRC ctx = wglGetCurrentContext();
    if (!ctx || ctx == known) return; // prepared at the first frame, not in the middle of a match
    known = ctx;
    std::string err = s_art.init();
    api->log("[GameModes] %s", err.empty() ? "artwork ready" : err.c_str());
}

template <class F> static bool swap_pointer(unsigned va, F mine, F* old) {
    void** p = (void**)api->exe(va);
    *old = (F)*p;
    return api->patch(p, &mine, sizeof mine) == 0;
}
void scene_init(void (*draw)(Art&)) {
    s_draw = draw;
    if (!swap_pointer(0xe22ab0, h_bind_canvas, &o_bind_canvas) || !swap_pointer(0xc8a668, h_load_matrix, &o_load_matrix))
        api->log("[GameModes] no artwork: cannot patch the game's pointers");
}
