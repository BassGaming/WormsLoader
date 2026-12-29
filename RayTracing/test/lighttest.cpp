// Runs the shaders on a made-up depth buffer (a floor meeting a wall, a plate in front of the wall, sky above) and checks the numbers.
#include "../light.h"
#include "../lamps.h"
#include <cmath>
#include <cstdio>
#include <vector>
static float kDemo[4] = {0.25f, 0.8f, 1, 1.5f}; // dim, sun, beams, relief
#define CHECK(x) do { if (!(x)) { printf("lighttest FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

// A made-up match for looking at: hills with a cave and a hole in its roof, a wall behind it, worms, lamps, an explosion.
static const float kMapW = 1000, kMapH = 500;
static bool demo_land(float x, float y) {
    if (y < 0 || x < 0 || x >= kMapW || y >= kMapH) return false;
    auto in = [&](float cx, float cy, float rx, float ry) { float a = (x - cx) / rx, b = (y - cy) / ry; return a * a + b * b + .12f * sinf(x * .15f) * cosf(y * .17f) < 1; };
    if (y > 300 + 22 * sinf(x * .021f) + 10 * sinf(x * .057f + 1)) return false;
    if (in(470, 215, 75, 32) || in(560, 200, 45, 24) || in(700, 220, 50, 28)) return false; // caves
    if (fabsf(x - 440 - (y - 230) * .25f) < 11 && y > 215) return false;                       // shaft to the sky
    return !in(590, 325, 26, 26);                                                              // crater
}
static int demo(Light& light, const char* file) { // file null = checks the fog with a moving camera
    const int W = 1600, H = 900;
    const float m[16] = {2.14451f, 0, 0, 0, 0, 3.81246f, 0, 0, 0, 0, -1.0043f, -1, 0, 0, -60.128f, 0};
    Proj p; Proj::from(m, &p);
    float D = 460, camx = 535, camy = 255;
    std::vector<float> d(W * H);
    std::vector<unsigned char> c(W * H * 4), out(W * H * 3), mask(512 * 256);
    for (int y = 0; y < 256; y++) for (int x = 0; x < 512; x++) mask[y * 512 + x] = demo_land((x + .5f) / 512 * kMapW, (y + .5f) / 256 * kMapH) ? 255 : 0;
    light.land(mask.data(), 512, 256, 0, 256);
    auto rnd = [](int x, int y) { unsigned v = x * 374761393u + y * 668265263u; v = (v ^ v >> 13) * 1274126177u; return ((v ^ v >> 16) & 255) / 255.f; };
    auto stones = [&](float X, float Y, float size) {
        int by = (int)floorf(Y / size * 1.6f), bx = (int)floorf(X / size + .5f * (by & 1));
        float fx = X / size + .5f * (by & 1) - bx, fy = Y / size * 1.6f - by, e = fmin(fmin(fx, 1 - fx), fmin(fy, 1 - fy));
        return (.45f + .25f * rnd(bx, by)) * (.45f + .55f * fmin(e * 6, 1.f));
    };
    Lamps<bool (*)(float, float)> lamps;
    lamps.place(demo_land, kMapW, kMapH, 0, 28);
    FILE* f = nullptr;
    if (file) { if (fopen_s(&f, file, "wb")) return 1; fprintf(f, "P6 %d %d 255\n", W, H * 6); }
    GLuint fbo; glGenFramebuffersEXT(1, &fbo);
    float spots[][2] = {{420, 0}, {480, 0}, {520, 0}, {590, 0}, {640, 0}, {680, 0}};
    for (auto& s : spots) { s[1] = 345; while (!demo_land(s[0], s[1])) s[1]--; s[1] += 5; } // just above the ground
    float air[6][6] = {};
    const float views[6][4] = {{460, 535, 255, 0}, {460, 600, 255, 0}, {460, 500, 330, 0}, {700, 535, 255, 0}, {460, 535, 255, .012f}, {460, 535, 255, 0}}; // distance, camera, error of the plane; the last one at noon
    for (int k = 0; k < 6; k++) { // before, morning, noon, evening, night with an aurora, night with an explosion
        float times[] = {.5f, .28f, .5f, .72f, .9f, .1f};
        if (!file) { D = views[k][0]; camx = views[k][1]; camy = views[k][2]; for (float& t : times) t = k == 5 ? .5f : .27f; }
        const bool night = file && k > 3;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float nx = ((x + .5f) / W * 2 - 1) * p.inv_x, ny = ((y + .5f) / H * 2 - 1) * p.inv_y, z = 0, r, g, b;
            float X = nx * D + camx, Y = ny * D + camy, F = X - nx * 10, G = Y - ny * 10, S = ny * 1.6f + .45f;
            r = .55f + .4f * S; g = .7f + .3f * S; b = .95f;
            if (file && (k == 1 || k == 3)) { r = .62f + .2f * S; g = .5f + .12f * S; b = .42f; }
            if (night) { r = .08f; g = .10f; b = .28f; float q = (nx - .25f) * (nx - .25f) + (ny - .19f) * (ny - .19f); if (q < .0016f) { r = .5f; g = 1; b = 1; }
                if (k == 4) { float u = ny - .13f - .03f * sinf(nx * 14), v = expf(-u * u * 900) * (.6f + .4f * sinf(nx * 60)) * fmin(fmax(.3f - nx * 3, 0.f), 1.f); r += .1f * v; g += .95f * v; b += .45f * v; } }
            if (ny * 1500 < 90 + 45 * sinf(nx * 1500 * .012f)) { z = 1500; r = .42f; g = .55f; b = .5f; if (night) r *= .4f, g *= .4f, b *= .6f; }
            if (Y < 285 + 18 * sinf(X * .03f + 2)) { z = D + 25; float v = stones(X * 1.05f, Y * 1.05f, 14) * .75f; r = v * .8f; g = v * .75f; b = v * .72f; } // wall behind the caves
            if (demo_land(F, G)) { z = D - 10; float v = stones(F, G, 9) + .04f * rnd(x / 2, y / 2); r = v; g = v * .72f; b = v * .48f; if (!demo_land(F, G + 4)) r *= 1.4f, g *= 1.7f, b *= 1.3f; }
            const float worms[3][2] = {{430, 192}, {575, 183}, {520, 188}};
            for (auto& w : worms) {
                float dx = (X - w[0]) / 2.4f, dy = (Y - w[1]) / 4.2f, q = 1 - dx * dx - dy * dy;
                if (q > 0 && (!z || z > D - 3)) { z = D - 3 * sqrtf(q); float v = .6f + .35f * sqrtf(q); r = v; g = v * .72f; b = v * .62f; }
            }
            d[y * W + x] = z ? (p.a + p.b / z + 1) / 2 : 1;
            unsigned char* o = &c[(y * W + x) * 4];
            o[0] = (unsigned char)(255 * fmin(r, 1.f)); o[1] = (unsigned char)(255 * fmin(g, 1.f)); o[2] = (unsigned char)(255 * fmin(b, 1.f)); o[3] = 255;
        }
        GLuint t[2]; glGenTextures(2, t);
        glBindTexture(GL_TEXTURE_2D, t[0]); glTexImage2D(GL_TEXTURE_2D, 0, 0x88F0 /*DEPTH24_STENCIL8, like the game*/, W, H, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
        glBindTexture(GL_TEXTURE_2D, t[1]); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, c.data());
        LightParams q = {1.5f, 4, .5f, 40, 8, 3, .75f, 8, false};
        q.dim = kDemo[0]; q.sun = kDemo[1]; q.sky = 1; q.beams = kDemo[2]; q.relief = kDemo[3]; q.plane = D * (file ? 1 : 1 + views[k][3]); q.time = 12;
        day_light(times[k], &q);
        q.land_map[0] = 1 / kMapW; q.land_map[1] = 1 / kMapH; q.land_map[2] = camx; q.land_map[3] = camy;
        auto lamp = [&](float x, float y, float range, float r, float g, float b, float size) {
            float at[4] = {x - camx, y - camy, -D, range}, col[4] = {r, g, b, size};
            memcpy(q.light_pos[q.lights], at, 16); memcpy(q.light_col[q.lights++], col, 16);
        };
        if (file && k == 5) { q.holes = 1; const float hole[4] = {680 - camx, 325 - camy, 45, 1}; memcpy(q.hole[0], hole, 16); }
        if (file && k == 5) lamp(590, 318, 200, 14, 5.5f, 1.2f, 18);
        std::vector<LampDraw> shapes;
        for (const MapLamp& l : lamps.all) {
            if (!file) break; // only the fog
            const LampLight& e = kLampLights[l.kind];
            shapes.push_back({l.x - camx, l.y - camy, -D, l.angle, l.chain, l.seed, l.kind});
            lamp(l.x, l.y, e.range, e.r, e.g, e.b, e.radius);
        }
        if (k || !file) { light.lamps(t[0], t[1], W, H, p, shapes.data(), (int)shapes.size(), 12); light.run(t[0], t[1], W, H, p, q, true); }
        std::vector<unsigned char> got(W * H * 4);
        glBindTexture(GL_TEXTURE_2D, t[1]);
        if (!file) { // the light in the air at the same spots of the map
            glBindFramebufferEXT(0x8D40, fbo);
            glFramebufferTexture2DEXT(0x8D40, 0x8CE0, GL_TEXTURE_2D, t[1], 0);
            light.debug(kViewBeams, W, H, fbo);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got.data());
            for (int i = 0; i < 6; i++) {
                int px = (int)(((spots[i][0] - camx) / D / p.inv_x + 1) / 2 * W), py = (int)(((spots[i][1] - camy) / D / p.inv_y + 1) / 2 * H), n = 0;
                for (int y = py - 6; y <= py + 6; y++) for (int x = px - 6; x <= px + 6; x++) if (x >= 0 && y >= 0 && x < W && y < H) { air[k][i] += got[(y * W + x) * 4]; n++; }
                air[k][i] = n > 100 ? air[k][i] / n : -1; // -1 = not in the picture
            }
            glBindFramebufferEXT(0x8D40, 0);
            glDeleteTextures(2, t);
            continue;
        }
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got.data());
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) memcpy(&out[(y * W + x) * 3], &got[((H - 1 - y) * W + x) * 4], 3);
        fwrite(out.data(), 1, out.size(), f);
        if (k == 4) for (bool near_by : {false, true}) { // cost of each pass in this scene, times 2.56 for 2560x1440
            if (near_by) { q.plane = 0; q.lights = 0; }
            for (int i = 0; i < 20; i++) { light.run(t[0], t[1], W, H, p, q, true); glFinish(); }
            const float* g = light.gpu_ms;
            printf("cost at 2560x1440, %s: %.2f ms (trace %.2f, blur %.2f, beams %.2f, apply %.2f, rest %.2f)\n", near_by ? "no match" : "match with lamps",
                   g[5] * 2.56f, g[2] * 2.56f, g[3] * 2.56f, g[6] * 2.56f, g[4] * 2.56f, (g[0] + g[1] + g[8]) * 2.56f);
        }
    }
    if (!file) {
        float fog = 0, noon = 0; int seen = 0;
        for (int i = 0; i < 6; i++) {
            printf("fog at %.0f %.0f:", spots[i][0], spots[i][1]);
            for (int k = 0; k < 6; k++) printf(" %.0f", air[k][i]);
            printf("\n");
            fog += air[0][i]; noon += air[5][i];
            for (int k = 1; k < 5; k++) if (air[k][i] >= 0) { seen++; CHECK(fabs(air[k][i] - air[0][i]) < 12 + air[0][i] * .2f); } // stays where it is
        }
        CHECK(seen > 15 && fog > 6 * 40 && noon < fog * .35f);
        return 0;
    }
    fclose(f);
    printf("demo: %d lamps, gl error %d\n", (int)lamps.all.size(), glGetError());
    return 0;
}

// Lamps: sensible places, the same on every computer, and they come down when hit or when their ground goes.
static bool s_blown;
static bool test_land(float x, float y) { return demo_land(x, y) && !(s_blown && y > 150); }
static int lamp_test() {
    Lamps<bool (*)(float, float)> a, b;
    a.place(test_land, kMapW, kMapH, 0, 28); b.place(test_land, kMapW, kMapH, 0, 28);
    int kinds[3] = {};
    CHECK(a.all.size() > 8 && a.all.size() <= 28 && a.all.size() == b.all.size());
    for (size_t i = 0; i < a.all.size(); i++) {
        const MapLamp& l = a.all[i];
        kinds[l.kind]++;
        CHECK(!test_land(l.x, l.y) && test_land(l.hold_x, l.hold_y) && l.x == b.all[i].x && l.y == b.all[i].y);
        for (size_t k = 0; k < i; k++) CHECK(hypotf(l.x - a.all[k].x, l.y - a.all[k].y) >= 55);
    }
    printf("lamps: %d hanging, %d on posts, %d mushrooms\n", kinds[0], kinds[1], kinds[2]);
    CHECK(kinds[0] && kinds[1] && kinds[2]);
    for (int i = 0; i < 300; i++) a.step(test_land, 0.01f, 0);
    for (const MapLamp& l : a.all) CHECK(!l.loose); // nothing happens: nothing falls
    for (size_t i = 0; i < a.all.size(); i++) if (a.all[i].kind == kHanging) { // one hit: only this one falls, and lies on the ground afterwards
        a.hit(a.all[i].x + 3, a.all[i].y, 12, 0, 0, 60);
        for (int k = 0; k < 1000; k++) a.step(test_land, 0.01f, 0);
        CHECK(a.all.size() == b.all.size() && a.all[i].rests && a.all[i].y < b.all[i].y - 5 && !test_land(a.all[i].x, a.all[i].y));
        int loose = 0; for (const MapLamp& l : a.all) loose += l.loose;
        CHECK(loose == 1);
        break;
    }
    s_blown = true; // the land above 150 goes: all come down onto what is left, or drown
    for (int k = 0; k < 1500; k++) a.step(test_land, 0.01f, 0);
    s_blown = false;
    for (const MapLamp& l : a.all) CHECK(l.loose && l.rests && l.y < 156);
    return 0;
}

int main(int argc, char** argv) {
    HWND w = CreateWindowA("STATIC", "lighttest", WS_POPUP, 0, 0, 64, 64, 0, 0, 0, 0);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR pf = {sizeof pf, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pf), &pf);
    wglMakeCurrent(dc, wglCreateContext(dc));
    if (!wglGetProcAddress("glGenSamplers")) { printf("lighttest skipped: no OpenGL 3.3 here\n"); return 0; }
    if (lamp_test()) return 1;
    LightParams morning = {}, noon = {}, evening = {}, midnight = {}, a = {}, b = {}; // sun and moon: right, top, left, no jump when they swap
    day_light(.3f, &morning); day_light(.5f, &noon); day_light(.7f, &evening); day_light(0, &midnight); day_light(.2499f, &a); day_light(.2501f, &b);
    CHECK(morning.fog > .8f && noon.fog == 0 && evening.fog > .4f && midnight.fog > .4f && fabs(a.fog - b.fog) < .01f);
    CHECK(morning.sun_dir[0] > .5f && fabs(noon.sun_dir[0]) < .01f && evening.sun_dir[0] < -.5f && noon.sun_dir[1] > .8f && fabs(midnight.sun_dir[0]) < .01f);
    CHECK(morning.sun_col[0] > morning.sun_col[2] * 1.5f && midnight.sun_col[2] > midnight.sun_col[0] && a.sun_col[2] < .01f && b.sun_col[0] < .01f);
    Light light;
    std::string err = light.init();
    if (!err.empty()) { printf("lighttest FAILED: %s\n", err.c_str()); return 1; }

    const int W = 640, H = 360;
    const float n = 2, f = 1000, py = 1.7f, px = py * H / W;
    // Picture coordinates: y up. The green square glows, the plate hangs 20 in front of the wall.
    auto plate = [&](int x, int y) { return x >= 60 && x < 100 && y >= 200 && y < 240; };
    auto green = [&](int x, int y) { return x >= 470 && x < 490 && y >= 200 && y < 220; };
    for (float hand : {-1.f, 1.f}) { // OpenGL style and the mirrored kind
        float m[16] = {px, 0, 0, 0, 0, py, 0, 0, 0, 0, -hand * -(f + n) / (f - n), hand, 0, 0, -2 * f * n / (f - n), 0};
        Proj p;
        CHECK(Proj::from(m, &p));
        CHECK(fabs(p.znear() - n) < 0.01 && fabs(p.zfar() - f) < 5);
        float ortho[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        Proj none;
        CHECK(!Proj::from(ortho, &none));

        // Floor 20 below the camera, wall at distance 100 up to 30 above it.
        std::vector<float> d(W * H), dist(W * H);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float slope = ((y + .5f) / H * 2 - 1) / py, z = 100;
            if (slope < 0 && -20 / slope < z) z = -20 / slope;
            bool sky = slope * 100 > 30;
            if (plate(x, y)) z = 80;
            dist[y * W + x] = sky ? f : z;
            d[y * W + x] = sky ? 1 : ((p.a + p.b / z) + 1) / 2;
        }
        GLuint t[2];
        glGenTextures(2, t);
        glBindTexture(GL_TEXTURE_2D, t[0]);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6 /*DEPTH_COMPONENT24*/, W, H, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
        const int corner = (int)((-0.2f * py + 1) / 2 * H); // the wall meets the floor here
        std::vector<unsigned char> c(W * H * 4), before;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { // red floor, grey wall
            unsigned char* q = &c[(y * W + x) * 4];
            if (green(x, y)) { q[0] = 60; q[1] = 255; q[2] = 60; }
            else if (y < corner) { q[0] = 170; q[1] = 20; q[2] = 20; }
            else q[0] = q[1] = q[2] = 100;
            q[3] = 200;
        }
        before = c;
        auto run = [&](LightParams par) {
            glBindTexture(GL_TEXTURE_2D, t[1]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, before.data());
            light.run(t[0], t[1], W, H, p, par, true);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, c.data());
        };
        auto at = [&](int x, int y) { return &c[(y * W + x) * 4]; };

        glEnable(GL_DEPTH_TEST);
        run({0, 0, 0, 40, 10, 3, 0.75f, 16, false}); // everything off: the picture stays as it is
        for (size_t i = 0; i < c.size(); i++) CHECK(abs(c[i] - before[i]) <= 1);
        GLint bound = 0, prog = 1, sampler = 1;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glGetIntegerv(0x8B8D, &prog);
        glGetIntegerv(0x8919, &sampler);
        CHECK(bound == (GLint)t[1] && prog == 0 && sampler == 0 && glIsEnabled(GL_DEPTH_TEST)); // state put back

        run({0, 0, 1, 40, 10, 3, 0.75f, 16, 1}); // occlusion only, split
        float v[5];
        for (int y : {20, corner - 30, corner + 4, corner + 60}) {
            light.read(W / 2, y, v);
            CHECK(fabs(v[4] / dist[(y & ~1) * W + W / 2] - 1) < 0.002); // real distances from the depth values
        }
        auto open = [&](int x, int y) { light.read(x, y, v); return v[3]; };
        float at_corner = open(W / 2, corner + 2), wall = open(W / 2, corner + 60), beside_plate = open(104, 220);
        printf("open: corner %.2f, wall %.2f, wall beside the plate %.2f, sky %.2f\n", at_corner, wall, beside_plate, open(W / 2, H - 5));
        CHECK(at_corner < 0.85f && wall > 0.98f && beside_plate > 0.95f && open(W / 2, H - 5) > 0.999f);
        CHECK(at(W / 4, corner + 2)[0] == 100);                                               // split: left untouched
        CHECK(at(W * 3 / 4, corner + 2)[0] < 92 && at(W * 3 / 4, corner + 2)[3] == 200);      // right darker, alpha kept

        run({1.5f, 0, 0, 40, 10, 3, 0.75f, 16, false}); // bounce only: the red floor tints the foot of the wall
        printf("bounce: wall at the floor %d %d %d, wall higher up %d %d %d\n", at(200, corner + 3)[0], at(200, corner + 3)[1], at(200, corner + 3)[2], at(200, corner + 80)[0], at(200, corner + 80)[1], at(200, corner + 80)[2]);
        CHECK(at(200, corner + 3)[0] > at(200, corner + 3)[1] + 8 && at(200, corner + 80)[0] < at(200, corner + 3)[0] - 15 && at(200, corner + 148)[0] <= 101); // fades, nothing beyond the reach

        run({0, 4, 0, 40, 10, 3, 0.75f, 16, false}); // glow only: green light on the flat wall around the square
        printf("glow: 8 px away %d %d, 40 px away %d %d, far away %d %d\n", at(498, 210)[0], at(498, 210)[1], at(530, 210)[0], at(530, 210)[1], at(250, 210)[0], at(250, 210)[1]);
        CHECK(at(498, 210)[1] > at(498, 210)[0] + 15 && at(498, 210)[1] > at(530, 210)[1] && at(530, 210)[1] > at(530, 210)[0]);
        CHECK(at(250, 210)[1] <= 101 && abs(at(480, 210)[0] - 60) <= 1); // far away nothing, the source itself unchanged

        // The same square on land in a match is paint: no light from it.
        auto view = [&](int x, int y, float z, float* out) { // a pixel at a distance, in view space
            out[0] = ((x + .5f) / W * 2 - 1 - p.cx) * p.inv_x * z; out[1] = ((y + .5f) / H * 2 - 1 - p.cy) * p.inv_y * z; out[2] = -z;
        };
        LightParams par = {0, 4, 0, 40, 10, 3, 0.75f, 16, false};
        par.plane = 95;
        run(par);
        CHECK(at(498, 210)[1] <= 101);

        // A small orange light left of the plate: wall lit on the free side, shadow of the plate on the other.
        par = {0, 0, 0, 40, 10, 3, 0.75f, 16, false};
        par.lights = 1;
        view(50, 220, 78, par.light_pos[0]); par.light_pos[0][3] = 80;
        par.light_col[0][0] = 40; par.light_col[0][1] = 20; par.light_col[0][2] = 10; par.light_col[0][3] = 4;
        run(par);
        printf("light: free side %d %d %d, behind the plate %d, far away %d\n", at(20, 220)[0], at(20, 220)[1], at(20, 220)[2], at(112, 220)[0], at(400, 220)[0]);
        CHECK(at(20, 220)[0] > at(20, 220)[2] + 20 && at(20, 220)[0] > at(112, 220)[0] + 20 && at(400, 220)[0] == 100);
        par.beams = 1; // light in the air shows on the sky too, but not through the plate
        view(80, 220, 95, par.light_pos[0]);
        run(par);
        printf("beams: sky above the light %d, plate in front of it %d\n", at(50, H - 40)[0], at(80, 220)[0]);
        CHECK(at(50, H - 40)[0] > at(400, H - 40)[0]);

        run({0, 0, 1, 40, 10, 3, 0.75f, 16, 2}); // diagonal: only below it
        CHECK(at(400, corner + 2)[0] < 92 && at(100, corner + 2)[0] == 100); // right of it, left of it, at the same height

        GLuint fbo; // debug pictures: surface directions of floor (up) and wall (towards the camera)
        glGenFramebuffersEXT(1, &fbo);
        glBindFramebufferEXT(0x8D40, fbo);
        glFramebufferTexture2DEXT(0x8D40, 0x8CE0, GL_TEXTURE_2D, t[1], 0);
        for (int view = kViewLight; view < kViews; view++) light.debug(view, W, H, fbo);
        light.debug(kViewNormals, W, H, fbo);
        unsigned char q[4];
        glReadPixels(W / 2, corner - 30, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q);
        CHECK(abs(q[0] - 128) < 4 && q[1] > 250 && abs(q[2] - 128) < 4);
        glReadPixels(W / 2, corner + 60, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q);
        CHECK(abs(q[0] - 128) < 4 && abs(q[1] - 128) < 4 && q[2] > 250);
        glBindFramebufferEXT(0x8D40, 0);
        CHECK(glGetError() == 0);
    }

    if (argc > 1) return demo(light, argv[1]);

    if (demo(light, nullptr)) return 1;
    // Cost at the user's resolution. Not checked, only printed.
    GLuint big[2];
    glGenTextures(2, big);
    std::vector<float> d(2560 * 1440, 0.99f);
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, big[i]);
        if (i) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2560, 1440, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        else glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6, 2560, 1440, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
    }
    float m[16] = {px, 0, 0, 0, 0, py, 0, 0, 0, 0, -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0};
    Proj p; Proj::from(m, &p);
    for (bool lamps : {false, true}) {
    LightParams par = {1.5f, 4, 0.5f, 40, 8, 3, 0.75f, 8, 0, 0.35f, 0.5f, 1, 1, 1, 100};
    if (lamps) for (; par.lights < 32; par.lights++) {
        float at[4] = {par.lights * 4.f - 30, 0, -100, 60}, col[4] = {2, 1, .5f, 5};
        memcpy(par.light_pos[par.lights], at, sizeof at); memcpy(par.light_col[par.lights], col, sizeof col);
    }
    light.run(big[0], big[1], 2560, 1440, p, par, true); glFinish();
    LARGE_INTEGER a, b, fr;
    QueryPerformanceFrequency(&fr); QueryPerformanceCounter(&a);
    for (int i = 0; i < 100; i++) light.run(big[0], big[1], 2560, 1440, p, par, true);
    glFinish(); QueryPerformanceCounter(&b);
    printf("2560x1440, 8 rays, %d lights: %.2f ms per frame\n", par.lights, (b.QuadPart - a.QuadPart) * 10.0 / fr.QuadPart);
    }
    printf("lighttest ok\n");
}
