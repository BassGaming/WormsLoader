// RayTracing: light traced through the game's depth buffer: explosions, flames and rockets as real lights, sun, bounce light (prototype).
#include <algorithm>
#include <cmath>
#include <vector>
#include "lamps.h"
#include "light.h"
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_on;
static int *s_view, *s_rays, *s_step, *s_lamp_count;
static float *s_bounce, *s_glow, *s_occlusion, *s_reach, *s_ao_reach, *s_thickness, *s_threshold, *s_dim, *s_sun, *s_sky, *s_fog, *s_beams, *s_relief, *s_lamps;

static const WL_ModInfo kInfo = {
    "RayTracing", "0.6.1", "WormsLoader",
    "New lighting: explosions, flames and rockets light up the land and cast shadows, light follows the sun and the moon, lamps hang in the caves and fog lies on the ground. Only changes your own picture. "
    "Needs a good graphics card: if the game gets slow, lower Rays per pixel or switch it off with the on / off key.",
    true, "WormsClanWars", // client-only: changes the picture, not the match
};
static const char* const kViewNames[kViews] = {"Off", "Split: left without, right with", "Diagonal: top left without, bottom right with", "Light that is added", "Light beams", "Daylight", "Occlusion", "Light sources", "Surface directions", "Distance", "Picture, light, occlusion, sources"};

struct Bind { GLuint colour, depth; int draws; };
struct Persp { float m[16]; int draws; };
static std::vector<Bind> s_binds, s_last; // render targets of this frame
static std::vector<Persp> s_persp;        // perspective matrices used for the scene this frame
static float s_matrix[16];                // the game's current projection
static GLuint s_colour, s_depth;          // the scene's textures, 0 = not seen yet this frame
static int s_w, s_h, s_leaves, s_steps;   // how often the scene target was left this frame / in the last frame
static bool s_applied;
static double s_cpu; // seconds spent in apply_effect this frame
static Proj s_proj;
static int s_lights; static float s_plane, s_day; // for the debug text
static Light s_light;
static HGLRC s_ctx;

typedef BOOL(WINAPI* Swap_t)(HDC);
typedef HRESULT(__stdcall* BindCanvas_t)(void*, BYTE*);
typedef void(APIENTRY* DrawElements_t)(GLenum, GLsizei, GLenum, const void*);
typedef void(APIENTRY* DrawArrays_t)(GLenum, GLint, GLsizei);
typedef void(APIENTRY* CallList_t)(GLuint);
typedef void(APIENTRY* LoadMatrix_t)(const GLfloat*);
static Swap_t o_Swap;
static BindCanvas_t o_BindCanvas;
static DrawElements_t o_DrawElements;
static DrawArrays_t o_DrawArrays;
static CallList_t o_CallList;
static LoadMatrix_t o_LoadMatrix;

static void count_draw() {
    if (s_binds.empty()) return;
    s_binds.back().draws++;
    if (!s_colour || s_binds.back().colour != s_colour) return;
    for (Persp& p : s_persp) if (!memcmp(p.m, s_matrix, sizeof p.m)) { p.draws++; return; }
    Proj p;
    if (s_persp.size() >= 16 || !Proj::from(s_matrix, &p)) return;
    Persp n; memcpy(n.m, s_matrix, sizeof n.m); n.draws = 1;
    s_persp.push_back(n);
}
static void APIENTRY h_DrawElements(GLenum a, GLsizei b, GLenum c, const void* d) { count_draw(); o_DrawElements(a, b, c, d); }
static void APIENTRY h_DrawArrays(GLenum a, GLint b, GLsizei c) { count_draw(); o_DrawArrays(a, b, c); }
static void APIENTRY h_CallList(GLuint a) { count_draw(); o_CallList(a); }
static void APIENTRY h_LoadMatrix(const GLfloat* m) {
    BYTE* gl = *(BYTE**)api->exe(0x194ea3c); // the engine's GL state cache, +0xec = matrix mode
    if (gl && *(GLenum*)(gl + 0xec) == GL_PROJECTION) memcpy(s_matrix, m, sizeof s_matrix);
    o_LoadMatrix(m);
}

// ---- lights of the match: only reads the game's memory --------------------------------------------
template <class T> static T& at(DWORD va) { return *(T*)va; } // no ASLR
template <class T> static T& at(BYTE* p, int off) { return *(T*)(p + off); }
struct Vec { float x, y; };
struct Lamp { Vec pos; float r, g, b, radius, range; };
struct Blast { Vec pos; float size; double time; bool fresh; };
static Blast s_blasts[16];
static int s_blast_n;
static std::vector<Lamp> s_lamps_now;

// Every explosion passes here once, not in the game's simulations. The function's start can't be hooked: ChaosMode has it.
static void __cdecl on_blast(const Vec* where, float range, const char* effect) {
    s_blasts[s_blast_n++ % 16] = {*where, range, api->time(), true};
    if (s_blast_n <= 20) api->log("[RayTracing] explosion at %.0f %.0f, range %.1f, %s", where->x, where->y, range, effect ? effect : "-");
}
static __declspec(naked) void blast_stub() {
    __asm {
        pushfd
        pushad
        push dword ptr [ebp + 0x14]
        push dword ptr [esp + 0x50]     // Exp-Range, [esp + 0x28] in the game's function
        push ebx
        call on_blast
        add esp, 12
        popad
        popfd
        mov ecx, [ebx]                  // the two instructions the jump replaced
        mov [esp + 0x38], ecx
        push 0x8c2bc6
        ret
    }
}

// Where a spot of the match is in view space, false = off the picture. margin in game units.
static bool to_view(Vec p, float margin, float out[3]) {
    float ndc[2][2];
    BYTE* gui = at<BYTE*>(0x194e8a4);
    if (!gui) return false;
    for (int i = 0; i < 2; i++) { // the distance follows from how far apart two spots 20 units apart look
        float world[3] = {p.x + (i ? 10.f : -10.f), p.y, 0}, hud[3] = {}, *point = world, *result = hud;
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
        ndc[i][0] = hud[0] / at<float>(gui, 0x1fc) * 2 - 1;
        ndc[i][1] = hud[1] / at<float>(gui, 0x200) * 2 - 1;
    }
    float apart = fabsf(ndc[1][0] - ndc[0][0]) * fabsf(s_proj.inv_x);
    if (!(apart > 1e-4f)) return false;
    float d = 20 / apart;
    out[0] = ((ndc[0][0] + ndc[1][0]) / 2 - s_proj.cx) * s_proj.inv_x * d;
    out[1] = ((ndc[0][1] + ndc[1][1]) / 2 - s_proj.cy) * s_proj.inv_y * d;
    out[2] = -d;
    return fabsf(out[0]) < fabsf(s_proj.inv_x) * d + margin && fabsf(out[1]) < fabsf(s_proj.inv_y) * d + margin;
}
static bool body_pos(BYTE* object, Vec* out) { // worms, payloads and flames
    WORD body = at<WORD>(object, 0x2c);
    if (body == 0xffff) return false;
    *out = at<Vec>(at<BYTE*>(0x194f6c8) + body * 0xa4, 0xa0240);
    return true;
}

// ---- the land and the lamps on it -----------------------------------------------------------------
static bool __stdcall solid(float x, float y) { // the game's own test, changes nothing
    BYTE* land = at<BYTE*>(0x1950854) + 0x28;
    int hit;
    __asm {
        push esi
        push edi
        push ebx
        mov esi, land
        push y
        push x
        mov eax, 0x7973c0
        call eax
        mov hit, eax
        pop ebx
        pop edi
        pop esi
    }
    return hit != 0;
}
enum { kLandW = 512, kLandH = 256 };
static BYTE s_land[kLandW * kLandH];
static float s_map_w, s_map_h;
static Lamps<bool(__stdcall*)(float, float)> s_lamp;
static bool s_placed;

static int scan_land(int x0, int x1, int y0, int y1) { // cells of the land map, returns how many are solid
    x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, (int)kLandW); y1 = std::min(y1, (int)kLandH);
    if (x0 >= x1 || y0 >= y1) return 0;
    int n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        bool s = solid((x + .5f) / kLandW * s_map_w, (y + .5f) / kLandH * s_map_h);
        s_land[y * kLandW + x] = s ? 255 : 0;
        n += s;
    }
    s_light.land(s_land, kLandW, kLandH, y0, y1 - y0);
    return n;
}

static BYTE* match_worms() { return at<BYTE*>(0x194f6c8) && at<BYTE*>(0x194f6b0) && at<BYTE*>(0x1950854) ? at<BYTE*>(0x195081c) : nullptr; }

// Every payload in play: fn(type, payload, position).
template <class F> static void each_payload(F fn) {
    BYTE* man = at<BYTE*>(0xf33c10);
    Vec p;
    for (int type = 1; man && type < 0x2b; type++) {
        BYTE **it = at<BYTE**>(man, 0x24 + 12 * type + 4), **end = at<BYTE**>(man, 0x24 + 12 * type + 8);
        if (!it || end < it || end - it > 64) continue;
        for (; it < end; it++) if (*it && at<BYTE>(*it, 0x5c) & 1 && body_pos(*it, &p)) fn(type, *it, p);
    }
}

// Once per frame. The lamps are only a picture: nothing here writes to the game.
static void update_map() {
    static BYTE* match;
    static int clock;
    static double since, before;
    static int row;
    const double now = api->time();
    const float dt = (float)std::min(now - before, 0.05);
    before = now;
    BYTE *worms = match_worms(), *match_clock = at<BYTE*>(0x194f618);
    const int t = match_clock ? at<int>(match_clock, 0x2c) : 0;
    if (worms != match || t < clock) { match = worms; since = now; s_placed = false; s_lamp.all.clear(); } // also a rematch at the same address
    clock = t;
    if (!worms || !s_light.ok) return;
    BYTE* land = at<BYTE*>(0x1950854);
    float water = std::max(at<float>(at<BYTE*>(0x194f6b0), 0x50), 0.f);
    if (!s_placed) {
        s_map_w = at<float>(land, 0x10e0); s_map_h = at<float>(land, 0x10e4);
        if (now - since < 0.5 || !(s_map_w > 50 && s_map_w < 20000 && s_map_h > 50 && s_map_h < 20000)) return;
        int cells = scan_land(0, kLandW, 0, kLandH);
        if (cells < kLandW * kLandH / 100) { since = now; return; } // the land is not there yet
        s_lamp.place(solid, s_map_w, s_map_h, water, *s_lamp_count);
        s_placed = true;
        int kinds[3] = {};
        for (const MapLamp& l : s_lamp.all) kinds[l.kind]++;
        api->log("[RayTracing] map %.0f x %.0f, water %.0f, land %d%%: %d hanging lamps, %d posts, %d mushrooms, placed in %.1f ms", s_map_w, s_map_h, water,
                 cells * 100 / (kLandW * kLandH), kinds[0], kinds[1], kinds[2], (api->time() - now) * 1000);
        return;
    }
    scan_land(0, kLandW, row, row + 4); // all of it about 4 times a second: worms dig too
    row = (row + 4) % kLandH;
    for (Blast& b : s_blasts) {
        if (!b.time || now - b.time > 0.3) continue;
        const float sx = kLandW / s_map_w, sy = kLandH / s_map_h;
        scan_land((int)((b.pos.x - b.size) * sx), (int)((b.pos.x + b.size) * sx) + 1, (int)((b.pos.y - b.size) * sy), (int)((b.pos.y + b.size) * sy) + 1);
        if (b.fresh) { b.fresh = false; s_lamp.hit(b.pos.x, b.pos.y, std::max(b.size * .6f, 10.f), 0, 0, 90); }
    }
    each_payload([](int, BYTE* payload, Vec p) { // a shot that flies into a lamp
        Vec v = at<Vec>(at<BYTE*>(0x194f6c8) + at<WORD>(payload, 0x2c) * 0xa4, 0xa0248);
        if (v.x * v.x + v.y * v.y < 900) return;
        for (const MapLamp& l : s_lamp.all)
            if (!l.loose && fabsf(l.x - p.x) < 4 && fabsf(l.y - p.y) < 4) { s_lamp.hit(l.x, l.y, 3, v.x * .4f, v.y * .4f, 0); break; }
    });
    s_lamp.step(solid, dt, water);
}

static void find_lights(LightParams* par, std::vector<LampDraw>* shapes) {
    BYTE *worms = match_worms(), *flames = at<BYTE*>(0x1950754);
    s_lamps_now.clear();
    if (!worms || !s_placed) { par->glow = par->sun = par->dim = par->beams = par->sky = 0; return; } // menus: nothing tells where the ground is
    const double now = api->time();
    const float seconds = (float)fmod(now, 1000), flicker = 1 + 0.12f * sinf(seconds * 31) + 0.08f * sinf(seconds * 47);
    par->time = seconds;
    BYTE* sky_man = at<BYTE*>(0x194f6ac); // the sky animation, the dial and this all follow the same number
    s_day = sky_man ? at<float>(sky_man, 0x240) : 0.5f;
    if (!(s_day >= 0 && s_day <= 1)) s_day = 0.5f;
    day_light(s_day, par);
    static float before_day, thick = 1; // every day has its own fog; changes at noon, when there is none
    if (before_day < 0.5f && s_day >= 0.5f) thick = 0.6f + 0.7f * rand() / RAND_MAX;
    before_day = s_day;
    par->fog *= *s_fog * thick;
    par->water = std::max(at<float>(at<BYTE*>(0x194f6b0), 0x50), 0.f);
    float v[3] = {};
    Vec p;
    // The middle of the map tells where the camera is. Not a worm: one that fell off the map keeps falling, and 100000 units away
    // the slightest tilt of the camera swings all the light around.
    const Vec middle = {s_map_w / 2, s_map_h / 2};
    to_view(middle, 0, v);
    par->plane = -v[2]; // 0 = no camera
    par->land_map[0] = 1 / s_map_w; par->land_map[1] = 1 / s_map_h; par->land_map[2] = middle.x - v[0]; par->land_map[3] = middle.y - v[1];
    static BYTE* told;
    if (par->plane && told != worms) { // is the camera square to the map? The light counts on it
        float a[3], b[3], c[3];
        to_view({0, 0}, 1e9f, a); to_view({s_map_w, 0}, 1e9f, b); to_view({0, s_map_h}, 1e9f, c);
        api->log("[RayTracing] distance of the map's corners: left %.1f, right %.1f, top %.1f", -a[2], -b[2], -c[2]);
        told = worms;
    }
    if (par->plane) for (int i = 1; i <= 16 && par->holes < kMaxHoles; i++) { // explosions blow the fog away, newest first; it creeps back
        const Blast& b = s_blasts[(unsigned)(s_blast_n - i) % 16];
        const float age = (float)(now - b.time), size = std::max(b.size, 12.f) * 1.8f;
        if (!b.time || age < 0 || age > 9 || !to_view(b.pos, size, v)) continue;
        const float hole[4] = {v[0], v[1], size * (1 - expf(-age * 5)) + 1, 1 - std::max(age - 2, 0.f) / 7};
        memcpy(par->hole[par->holes++], hole, sizeof hole);
    }
    if (!par->plane) { par->glow = par->sun = par->dim = par->beams = par->sky = 0; return; }
    each_payload([](int type, BYTE*, Vec p) {
        switch (type) {
        case 0x01: case 0x02: case 0x12: case 0x15: case 0x29: s_lamps_now.push_back({p, 8, 3, .7f, 4, 90}); break; // rockets and bombs
        case 0x0a: case 0x0d: case 0x14: case 0x1a: s_lamps_now.push_back({p, 6, 2, .4f, 3, 70}); break;            // petrol, napalm, dynamite, flame thrower
        case 0x0e: s_lamps_now.push_back({p, 12, 4, .8f, 9, 170}); break;                                             // armageddon
        case 0x08: s_lamps_now.push_back({p, 6, 4.5f, 1.5f, 4, 90}); break;                                           // holy hand grenade
        case 0x06: case 0x19: s_lamps_now.push_back({p, 1.2f, 3.5f, 8, 5, 100}); break;                              // dragon ball, electromagnet
        }
    });
    const size_t first = s_lamps_now.size(); // flames next to each other become one light
    for (int i = 0; flames && i < 0x40; i++) {
        BYTE* f = at<BYTE*>(flames, 0x20 + 4 * i);
        if (!f || !(at<BYTE>(f, 0xa5) & 1) || at<int>(f, 0x64) != 2 || !body_pos(f, &p)) continue;
        size_t k = first;
        for (; k < s_lamps_now.size(); k++) {
            Lamp& l = s_lamps_now[k];
            float dx = l.pos.x - p.x, dy = l.pos.y - p.y;
            if (dx * dx + dy * dy > 144) continue;
            l.radius = std::min(l.radius + .5f, 7.f); l.range = std::min(l.range + 8, 130.f);
            break;
        }
        if (k == s_lamps_now.size()) s_lamps_now.push_back({p, 5, 1.7f, .3f, 3, 60});
    }
    for (Lamp& l : s_lamps_now) { l.r *= flicker; l.g *= flicker; l.b *= flicker; }
    for (const Blast& b : s_blasts) {
        float age = (float)(now - b.time);
        if (!b.time || age < 0 || age > 1.5f) continue;
        float power = 16 * expf(-age * 3.2f) * (1.5f - age) / 1.5f, size = std::max(6.f, std::min(b.size * .5f, 25.f)); // white-hot first, then orange, then red
        s_lamps_now.push_back({b.pos, power, power * (.25f + .45f * expf(-age * 6)), power * (.05f + .4f * expf(-age * 12)), size, size * 13});
    }
    auto strength = [](const Lamp& l) { return l.r * l.radius * l.radius; };
    std::sort(s_lamps_now.begin(), s_lamps_now.end(), [&](const Lamp& a, const Lamp& b) { return strength(a) > strength(b); });
    for (const MapLamp& l : s_lamp.all) { // last: fire matters more if there are too many
        const LampLight& e = kLampLights[l.kind];
        float k = (l.rests ? .6f : 1) * (1 + .05f * sinf(seconds * 9 + l.seed * 60)), swing = l.kind == kHanging && !l.loose ? l.sway * sinf(seconds * 2.2f + l.seed * 40) : 0;
        const float rope = l.kind == kHanging ? l.chain + 4 : 0;
        Vec at = {l.x + sinf(swing) * rope, l.y + (1 - cosf(swing)) * rope};
        s_lamps_now.push_back({at, e.r * k, e.g * k, e.b * k, e.radius, e.range});
        if (to_view(at, 25, v)) shapes->push_back({v[0], v[1], v[2], l.angle + swing, l.loose ? 0 : l.chain, l.seed, l.kind});
    }
    for (const Lamp& l : s_lamps_now) {
        if (par->lights >= kMaxLights) break;
        if (*s_lamps <= 0 || !to_view(l.pos, l.range, v)) continue;
        const float pos[4] = {v[0], v[1], v[2], l.range}, col[4] = {l.r * *s_lamps, l.g * *s_lamps, l.b * *s_lamps, l.radius};
        memcpy(par->light_pos[par->lights], pos, sizeof pos);
        memcpy(par->light_col[par->lights++], col, sizeof col);
    }
}

// The scene target is about to be left for the last time this frame: the next passes blur and combine it, then the HUD comes.
static void apply_effect() {
    const double t0 = api->time();
    const Persp* best = nullptr;
    for (const Persp& p : s_persp) if (!best || p.draws > best->draws) best = &p;
    if (!best || !Proj::from(best->m, &s_proj)) return;
    LightParams par = {*s_bounce, *s_glow, *s_occlusion, *s_reach, *s_ao_reach, *s_thickness, *s_threshold, *s_rays, *s_view == kViewSplit ? 1 : *s_view == kViewDiagonal ? 2 : 0,
        *s_dim, *s_sun, *s_sky, *s_beams, *s_relief};
    std::vector<LampDraw> shapes;
    find_lights(&par, &shapes);
    if (*s_on) s_light.lamps(s_depth, s_colour, s_w, s_h, s_proj, shapes.data(), (int)shapes.size(), par.time);
    s_lights = par.lights; s_plane = par.plane;
    s_light.run(s_depth, s_colour, s_w, s_h, s_proj, par, *s_on);
    s_applied = true;
    s_cpu += api->time() - t0;
}

static GLuint image_tex(BYTE* canvas, int off) { BYTE* i = canvas ? *(BYTE**)(canvas + off) : nullptr; return i ? *(GLuint*)(i + 0x30) : 0; }

// XOglContext: make a canvas the render target, 0 = the window.
static HRESULT __stdcall h_BindCanvas(void* ctx, BYTE* canvas) {
    GLuint colour = image_tex(canvas, 0x18), depth = image_tex(canvas, 0x1c);
    if (s_colour && !s_binds.empty() && s_binds.back().colour == s_colour && colour != s_colour) {
        int step = *s_step ? *s_step : s_steps ? s_steps : 1;
        if (++s_leaves == step && s_light.ok && (*s_on || *s_view)) apply_effect();
    }
    HRESULT hr = o_BindCanvas(ctx, canvas);
    if (!s_colour && colour && depth) { // the scene is the first target with colour and depth as large as the window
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
    s_binds.push_back({colour, depth, 0});
    return hr;
}

// Every new order of render targets goes to the log once: shows where in the frame the effect runs.
static void log_frame() {
    static int logged;
    if (logged >= 12 || !s_colour || s_persp.empty()) return;
    bool same = s_binds.size() == s_last.size();
    for (size_t i = 0; same && i < s_binds.size(); i++) same = s_binds[i].depth == s_last[i].depth && (!s_binds[i].depth || s_binds[i].colour == s_last[i].colour); // blur targets swap places every frame
    if (same) return;
    s_last = s_binds;
    logged++;
    std::string t;
    for (const Bind& b : s_binds) t += " " + std::to_string(b.colour) + "/" + std::to_string(b.depth) + "x" + std::to_string(b.draws);
    api->log("[RayTracing] frame (colour/depth x draws):%.800s", t.c_str());
    api->log("[RayTracing] scene %u/%u %dx%d, left %d times, applied %d", s_colour, s_depth, s_w, s_h, s_leaves, s_applied);
    for (const Persp& p : s_persp) {
        Proj q;
        Proj::from(p.m, &q);
        api->log("[RayTracing] projection x%d draws: near %g far %g, x %g y %g, centre %g %g", p.draws, q.znear(), q.zfar(), p.m[0], p.m[5], q.cx, q.cy);
    }
}

// Once a minute in a match: how even the frames are, with the effect and without, and what the slow ones wait for.
struct Frame { float all, game, swap, mine, gpu; int draws; }; // seconds. game = the CPU between two swaps, swap = waiting for the GPU (and FpsCap)
static void log_pace(const Frame& now, bool on) {
    static std::vector<Frame> frames[2];
    static double next;
    if (now.all < 1) frames[on].push_back(now);
    if (!next) next = api->time() + 60;
    if (api->time() < next && frames[0].size() + frames[1].size() < 60000) return;
    next = api->time() + 60;
    for (int k = 1; k >= 0; k--) {
        std::vector<Frame>& f = frames[k];
        if (f.size() > 300) {
            std::sort(f.begin(), f.end(), [](const Frame& a, const Frame& b) { return a.all < b.all; });
            auto mean = [&](size_t from, size_t to, char* out, size_t size) {
                double s[6] = {}; int n = 0;
                for (size_t i = from; i < to; i++) {
                    s[0] += f[i].all; s[1] += f[i].game; s[2] += f[i].swap; s[3] += f[i].mine; s[5] += f[i].draws;
                    if (f[i].gpu >= 0) { s[4] += f[i].gpu; n++; }
                }
                const double m = 1000.0 / (to - from);
                sprintf_s(out, size, "%.1f ms (game %.1f, swap %.1f, this mod: CPU %.2f, GPU %.2f; %.0f draws)", s[0] * m, s[1] * m, s[2] * m, s[3] * m, n ? s[4] * 1000 / n : 0, s[5] * m / 1000);
            };
            char half[160], slow[160];
            const size_t n = f.size();
            mean(0, n / 2, half, sizeof half); mean(n - n / 50, n, slow, sizeof slow);
            api->log("[RayTracing] effect %s, %d frames, %.1f / %.1f / %.1f ms at 50 / 90 / 99%%", k ? "on" : "OFF", (int)n, f[n / 2].all * 1000, f[n * 9 / 10].all * 1000, f[n * 99 / 100].all * 1000);
            api->log("[RayTracing]   faster half: %s", half);
            api->log("[RayTracing]   slowest 2%%: %s", slow);
        }
        f.clear();
    }
    const float* g = s_light.gpu_ms;
    api->log("[RayTracing]   GPU now: trace %.2f, blur %.2f, beams %.2f, apply %.2f, rest %.2f ms; %d lights, time of day %.2f", g[2], g[3], g[6], g[4], g[0] + g[1] + g[8], s_lights, s_day);
}

static BOOL WINAPI h_Swap(HDC dc) {
    char text[200] = "";
    HGLRC ctx = wglGetCurrentContext();
    if (ctx && ctx != s_ctx) {
        s_ctx = ctx;
        std::string err = s_light.init();
        api->log("[RayTracing] %s", err.empty() ? "shaders ready" : err.c_str());
    }
    else if (ctx && *s_view) {
        static float centre[5];
        static double next;
        if (!s_light.ok) sprintf_s(text, "Ray tracing: not available, see WormsLoader.log");
        else if (!s_applied) sprintf_s(text, "Ray tracing: no 3D scene found here\nscene left %d times", s_leaves);
        else {
            RECT rc = {};
            GetClientRect(WindowFromDC(dc), &rc);
            s_light.debug(*s_view, rc.right, rc.bottom);
            if (api->time() > next) { s_light.read(s_w / 2, s_h / 2, centre); next = api->time() + 0.25; }
            sprintf_s(text, "%s\neffect %s, %d lights, time of day %.2f, worms at distance %.0f, centre %.0f\nnear %.4g, far %.4g, step %d of %d", kViewNames[*s_view],
                      *s_on ? "on" : "OFF", s_lights, s_day, s_plane, centre[4], s_proj.znear(), s_proj.zfar(), *s_step ? *s_step : s_leaves, s_leaves);
        }
    }
    static char last[200];
    if (strcmp(text, last)) { strcpy_s(last, text); api->set_label("RayTracing", text, 0.7f); }
    log_frame();
    const double t0 = api->time();
    if (ctx && *s_on) update_map();
    s_cpu += api->time() - t0;
    s_steps = s_leaves;
    s_leaves = 0; s_colour = s_depth = 0; s_applied = false;
    int draws = 0;
    for (const Bind& b : s_binds) draws += b.draws;
    s_binds.clear(); s_persp.clear();
    static double left;
    Frame f = {0, (float)(t0 - left), 0, (float)s_cpu, *s_on && s_light.ok ? s_light.gpu_ms[5] / 1000 : 0, draws};
    const double t1 = api->time();
    s_cpu = 0;
    BOOL done = o_Swap(dc);
    left = api->time();
    f.swap = (float)(left - t1);
    f.all = f.game + f.swap;
    if (s_placed && match_worms()) log_pace(f, *s_on);
    return done;
}

template <class F> static bool swap_pointer(unsigned va, F mine, F* old) {
    void** at = (void**)api->exe(va);
    *old = (F)*at;
    return api->patch(at, &mine, sizeof mine) == 0;
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_on = api->setting_bool("enabled", "Ray traced light", true);
    s_lamps = api->setting_float("lamps", "Fire and explosions\nHow strongly explosions, flames and rockets light up the land.", 1, 0, 4);
    s_lamp_count = api->setting_int("lamp_count", "Lamps on the map\nHow many are placed when a match starts, most of them in caves. They fall when hit or when their ground goes. 0 = none.", 28, 0, 32);
    s_beams = api->setting_float("beams", "Light beams\nLight that hangs in the air. Land and worms cut into it.", 1, 0, 4);
    s_sun = api->setting_float("sun", "Darkness below ground\nDaylight comes from above and fades within the land. 0 = off.", 0.8f, 0, 1);
    s_sky = api->setting_float("sky", "Light from the backdrop\nMoon, aurora, volcano, fire: what shines in the background tints the land.", 1, 0, 4);
    s_fog = api->setting_float("fog", "Ground fog\nAt sunrise, sunset and night. Explosions blow holes into it. 0 = none.", 1, 0, 3);
    s_dim = api->setting_float("dim", "Dusk\nDarkens the whole picture, so lights stand out more.", 0.25f, 0, 0.9f);
    s_relief = api->setting_float("relief", "Relief\nPainted stones and cracks catch the light of fire and explosions.", 1.5f, 0, 5);
    s_glow = api->setting_float("glow", "Glow light\nHow strongly bright, glowing things light up what is around them.", 4, 0, 20);
    s_threshold = api->setting_float("threshold", "Glow starts at\nBrightness from which something counts as glowing. See the debug view Light sources.", 0.75f, 0.3f, 1);
    s_bounce = api->setting_float("bounce", "Bounce light\nHow strongly surfaces pass their colour on to their neighbours.", 1.5f, 0, 10);
    s_reach = api->setting_float("reach", "Light reach\nIn game units. A worm is about 8 tall.", 40, 5, 200);
    s_occlusion = api->setting_float("occlusion", "Occlusion\nDarkens spots with something close by. 0 = off.", 0.5f, 0, 5);
    s_ao_reach = api->setting_float("ao_reach", "Occlusion reach", 8, 1, 60);
    s_thickness = api->setting_float("thickness", "Object thickness\nThe game doesn't tell how thick things are. Higher gives wider dark edges around worms.", 3, 0.5f, 30);
    s_rays = api->setting_int("rays", "Rays per pixel\nMore is smoother and slower.", 8, 1, 32);
    s_view = api->setting_enum("view", "Debug view", kViewOff, kViewNames, kViews);
    s_step = api->setting_int("step", "Point in the frame\n0 = automatic. Try 1, 2, 3 if the effect is missing or darkens the HUD.", 0, 0, 12);
    api->hotkey("toggle", "Effect on / off", VK_MULTIPLY, [](void*) { *s_on = !*s_on; }, nullptr);
    api->hotkey("view", "Next debug view", VK_DECIMAL, [](void*) { *s_view = (*s_view + 1) % kViews; }, nullptr);
    api->hotkey("view_back", "Previous debug view", VK_NUMPAD0, [](void*) { *s_view = (*s_view + kViews - 1) % kViews; }, nullptr);
    // Pointers instead of MinHook hooks: DepthView hooks the same functions, and one address can only be hooked once.
    bool ok = swap_pointer(0xe22ab0, h_BindCanvas, &o_BindCanvas) // XOglContext vtable, its only reference
        && swap_pointer(0xc8a668, h_LoadMatrix, &o_LoadMatrix)    // the rest are imports of the exe
        && swap_pointer(0xc8a624, h_DrawElements, &o_DrawElements)
        && swap_pointer(0xc8a63c, h_DrawArrays, &o_DrawArrays)
        && swap_pointer(0xc8a6a8, h_CallList, &o_CallList)
        && swap_pointer(0xc8a01c, h_Swap, &o_Swap);
    BYTE* blast = (BYTE*)api->exe(0x8c2bc0); // in ExplosionMan::Explode, after its values are read
    BYTE jump[6] = {0xe9, 0, 0, 0, 0, 0x90};
    *(DWORD*)(jump + 1) = (DWORD)((BYTE*)blast_stub - (blast + 5));
    if (memcmp(blast, "\x8b\x0b\x89\x4c\x24\x38", 6) || api->patch(blast, jump, 6)) api->log("[RayTracing] no light from explosions: unknown code");
    if (!ok) api->log("[RayTracing] cannot patch the game's pointers");
}
