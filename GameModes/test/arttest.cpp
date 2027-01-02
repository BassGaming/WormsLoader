// Draws the game modes' pictures and checks them: nothing within the safe circle, storm outside, GL state put back, cost.
// arttest.exe <in.ppm> <out.ppm> <day 0..1> <storm|calm|crown> [zoom]: draws over a screenshot, to judge changes without the game.
#include "../art.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define CHECK(x) do { if (!(x)) { printf("arttest FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(int argc, char** argv) {
    HWND wnd = CreateWindowA("STATIC", "arttest", WS_POPUP, 0, 0, 64, 64, 0, 0, 0, 0);
    HDC dc = GetDC(wnd);
    PIXELFORMATDESCRIPTOR pf = {sizeof pf, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pf), &pf);
    wglMakeCurrent(dc, wglCreateContext(dc));
    if (!wglGetProcAddress("glGenSamplers")) { printf("arttest skipped: no OpenGL 3.3 here\n"); return 0; }
    Art art;
    std::string err = art.init();
    if (!err.empty()) { printf("arttest FAILED: %s\n", err.c_str()); return 1; }
    bool art_ready_in_other_file();
    CHECK(art_ready_in_other_file());

    int W = 2560, H = 1440;
    std::vector<BYTE> pic(W * H * 4, 128);
    const bool demo = argc >= 5;
    if (demo) {
        FILE* f = nullptr;
        if (fopen_s(&f, argv[1], "rb") || fscanf_s(f, "P6 %d %d 255", &W, &H) != 2) { printf("cannot read %s\n", argv[1]); return 1; }
        fgetc(f);
        pic.assign(W * H * 4, 0);
        for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fread(&pic[(y * W + x) * 4], 1, 3, f);
        fclose(f);
    }
    const float zoom = argc > 5 ? (float)atof(argv[5]) : 1; // map units: the picture is 1000 wide
    View v = {-1, -1, 2 / 1000.f * zoom, 2 / 1000.f * zoom * W / H, {3.81246f, 1.0043f, -60.128f}, W, H, 41.3f, demo ? (float)atof(argv[3]) : .5f};
    const float plane = v.lens[0] / v.sy; // the land at the worms' plane; the top right quarter is far away
    std::vector<float> d(W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) d[y * W + x] = y > H / 2 && x > W / 2 ? 1 : ((v.lens[1] + v.lens[2] / plane) + 1) / 2;
    GLuint t[2];
    glGenTextures(2, t);
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6 /*DEPTH_COMPONENT24*/, W, H, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d.data());
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    GLint state[2][4];
    auto read_state = [](GLint* s) { glGetIntegerv(GL_BLEND, s); glGetIntegerv(GL_TEXTURE_BINDING_2D, s + 1); glGetIntegerv(0x8B8D, s + 2); glGetIntegerv(0x8CA6, s + 3); };

    typedef void(APIENTRY * Gen_t)(GLsizei, GLuint*); typedef void(APIENTRY * Begin_t)(GLenum, GLuint); typedef void(APIENTRY * End_t)(GLenum); typedef void(APIENTRY * Get_t)(GLuint, GLenum, GLuint*);
    GLuint query, ns = 0;
    ((Gen_t)wglGetProcAddress("glGenQueries"))(1, &query);
    auto timed = [&](auto draw, int times) { // GPU milliseconds
        ((Begin_t)wglGetProcAddress("glBeginQuery"))(0x88BF, query);
        for (int i = 0; i < times; i++) draw();
        ((End_t)wglGetProcAddress("glEndQuery"))(0x88BF);
        ((Get_t)wglGetProcAddress("glGetQueryObjectuiv"))(query, 0x8866, &ns);
        return ns / 1e6 / times;
    };
    const Circle now = {520, 300, 270}, next = {600, 330, 130};
    if (demo) {
        art.begin(t[1], t[0], v);
        if (!strcmp(argv[4], "storm")) art.storm(now, next, 1);
        else if (!strcmp(argv[4], "calm")) art.storm({500, 185, 60}, {600, 330, 190}, 1, 380, 280);
        else {
            const float at[][2] = {{537, 324}, {820, 398}, {259, 184}, {484, 304}, {350, 250}, {222, 217}};
            const unsigned colour[] = {0xff5a5aff, 0xffff6440, 0xff00e1ff, 0xff0ec057};
            for (int i = 0; i < 4; i++) art.crown(at[i][0], at[i][1], .088f, colour[i]);
        }
        art.end();
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic.data());
        FILE* f = nullptr;
        if (fopen_s(&f, argv[2], "wb")) return 1;
        fprintf(f, "P6 %d %d 255\n", W, H);
        for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fwrite(&pic[(y * W + x) * 4], 1, 3, f);
        fclose(f);
        return 0;
    }
    read_state(state[0]);
    double storm = 0, crowns = 0, none = 0;
    for (int k = 0; k < 2; k++) { // the first round only warms up
        storm = timed([&] { art.begin(t[1], t[0], v); art.storm(now, next, 1); art.end(); }, 20);
        crowns = timed([&] { art.begin(t[1], t[0], v); for (int i = 0; i < 4; i++) art.crown(150.f + 200 * i, 300, 0, 0xff5a5aff); art.end(); }, 20);
        none = timed([&] { art.begin(t[1], t[0], v); art.storm({500, 280, 900}, {5000, 280, 90}, 1); art.end(); }, 20);
    }
    read_state(state[1]);
    CHECK(!memcmp(state[0], state[1], sizeof state[0]) && !glGetError());
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pic.data());
    art.begin(t[1], t[0], v); art.storm(now, next, 1); art.end();
    std::vector<BYTE> out(W * H * 4);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
    int touched = 0, bare = 0, many = 0, alpha = 0;
    for (int y = 0; y < H; y += 4) for (int x = 0; x < W; x += 4) {
        const BYTE* p = &out[(y * W + x) * 4];
        const float X = (x + .5f) / W * 1000, Y = (y + .5f) / W * 1000, far_ = hypotf(X - now.x, Y - now.y) - now.r, ring = fabsf(hypotf(X - next.x, Y - next.y) - next.r);
        const bool same = p[0] == 128 && p[1] == 128 && p[2] == 128;
        if (far_ < -30 && ring > 16 && !same) touched++;
        if (far_ > 60) { many++; if (same) bare++; }
        if (p[3] != 128) alpha++;
    }
    CHECK(!touched && !alpha && many > 1000 && bare < many / 50);
    // The calm storm: along the edges of a rectangle, nothing in the middle, open below; out of sight it isn't drawn at all.
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pic.data());
    art.begin(t[1], t[0], v); art.storm({500, 185, 60}, next, 0, 380, 280); art.end();
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
    auto changed = [&](int X, int Y) { return out[(Y * W / 1000 * W + X * W / 1000) * 4] != 128; };
    CHECK(changed(15, 250) && changed(985, 250) && !changed(100, 5) && !changed(100, 450) && !changed(500, 250) && !changed(880, 450));
    CHECK(changed(300, 555) || changed(500, 555) || changed(700, 555));
    printf("arttest ok; GPU at %dx%d: storm %.3f ms, 4 crowns %.3f ms, storm out of sight %.3f ms\n", W, H, storm, crowns, none);
}
