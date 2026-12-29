// DepthView: shows the depth textures the game renders with, full screen. Developer tool for ray tracing / screen effects.
#include <windows.h>
#include <GL/gl.h>
#include <vector>
#include "wormsloader.h"

static const WL_Api* api;
static bool* s_show;
static int s_pick;

static const WL_ModInfo kInfo = {
    "DepthView", "0.1.0", "WormsLoader",
    "Developer tool: shows the game's depth buffers instead of the picture. White = near, black = far, blue = nothing drawn.",
    true, "WormsClanWars", // client-only: only draws over the finished frame
};

struct Depth { GLuint tex; int w, h; bool colour; unsigned frame; };
static std::vector<Depth> s_depths; // in the order the game first used them
static unsigned s_frame;
static HGLRC s_ctx;

typedef BOOL(WINAPI* Swap_t)(HDC);
typedef HRESULT(__stdcall* BindCanvas_t)(void* ctx, BYTE* canvas);
static Swap_t o_Swap;
static BindCanvas_t o_BindCanvas;

#define GL_FN(ret, name, ...) typedef ret(APIENTRY* name##_t)(__VA_ARGS__); static name##_t name;
#define GL_FNS(X) \
    X(void, glBindFramebufferEXT, GLenum, GLuint) \
    X(void, glActiveTexture, GLenum) \
    X(void, glUseProgram, GLuint) \
    X(GLuint, glCreateShader, GLenum) \
    X(void, glShaderSource, GLuint, GLsizei, const char* const*, const GLint*) \
    X(void, glCompileShader, GLuint) \
    X(GLuint, glCreateProgram) \
    X(void, glAttachShader, GLuint, GLuint) \
    X(void, glLinkProgram, GLuint) \
    X(void, glGetProgramiv, GLuint, GLenum, GLint*) \
    X(void, glGetProgramInfoLog, GLuint, GLsizei, GLsizei*, char*) \
    X(void, glGenSamplers, GLsizei, GLuint*) \
    X(void, glBindSampler, GLuint, GLuint) \
    X(void, glSamplerParameteri, GLuint, GLenum, GLint)
GL_FNS(GL_FN)

// The depth range in use is a thin slice of 0..1, so the vertex shader samples a grid and the picture is stretched to it.
static const char* kVert = R"(#version 130
uniform sampler2D depth;
out vec2 uv; flat out vec2 range;
void main() {
    float lo = 1.0, hi = 0.0;
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
        float d = textureLod(depth, (vec2(x, y) + 0.5) / 32.0, 0.0).r;
        if (d < 1.0) { lo = min(lo, d); hi = max(hi, d); }
    }
    range = vec2(lo, hi);
    uv = gl_Vertex.xy * 0.5 + 0.5;
    gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0);
})";
static const char* kFrag = R"(#version 130
uniform sampler2D depth;
in vec2 uv; flat in vec2 range;
void main() {
    float d = textureLod(depth, uv, 0.0).r;
    float v = 1.0 - clamp((d - range.x) / max(range.y - range.x, 1e-6), 0.0, 1.0);
    gl_FragColor = d >= 1.0 ? vec4(0.0, 0.0, 0.35, 1.0) : vec4(vec3(0.08 + 0.92 * v), 1.0);
})";

static GLuint s_prog, s_sampler;

static void setup_gl() { // once per GL context
    s_prog = 0;
#define LOAD(ret, name, ...) name = (name##_t)wglGetProcAddress(#name); if (!name) { api->log("[DepthView] %s missing", #name); return; }
    GL_FNS(LOAD)
    GLuint prog = glCreateProgram();
    const char* src[2] = {kVert, kFrag};
    for (int i = 0; i < 2; i++) {
        GLuint s = glCreateShader(i ? 0x8B30 /*FRAGMENT_SHADER*/ : 0x8B31 /*VERTEX_SHADER*/);
        glShaderSource(s, 1, &src[i], nullptr);
        glCompileShader(s);
        glAttachShader(prog, s);
    }
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, 0x8B82 /*LINK_STATUS*/, &ok);
    if (!ok) {
        char msg[512] = "";
        glGetProgramInfoLog(prog, sizeof msg, nullptr, msg);
        api->log("[DepthView] shader: %s", msg);
        return;
    }
    // A sampler object, so the texture's own settings (shadow maps have compare mode on) stay untouched.
    glGenSamplers(1, &s_sampler);
    glSamplerParameteri(s_sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(s_sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    s_prog = prog;
}

static void draw(HDC dc, GLuint tex) {
    RECT rc;
    GetClientRect(WindowFromDC(dc), &rc);
    GLint fbo = 0, prog = 0, unit = 0, sampler = 0;
    glGetIntegerv(0x8CA6 /*FRAMEBUFFER_BINDING*/, &fbo);
    glGetIntegerv(0x8B8D /*CURRENT_PROGRAM*/, &prog);
    glGetIntegerv(0x84E0 /*ACTIVE_TEXTURE*/, &unit);
    glBindFramebufferEXT(0x8D40, 0);
    glActiveTexture(0x84C0 /*TEXTURE0*/);
    glGetIntegerv(0x8919 /*SAMPLER_BINDING*/, &sampler);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    for (GLenum e : {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_ALPHA_TEST, GL_BLEND, GL_CULL_FACE}) glDisable(e);
    glColorMask(1, 1, 1, 1);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDrawBuffer(GL_BACK);
    glViewport(0, 0, rc.right, rc.bottom);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindSampler(0, s_sampler);
    glUseProgram(s_prog); // sampler uniform defaults to unit 0
    glBegin(GL_TRIANGLES);
    glVertex2f(-1, -1); glVertex2f(3, -1); glVertex2f(-1, 3);
    glEnd();
    glUseProgram(prog);
    glBindSampler(0, sampler);
    glPopAttrib();
    glActiveTexture(unit);
    glBindFramebufferEXT(0x8D40, fbo);
}

// XOglContext: make this canvas (colour +0x18, depth +0x1c, GL texture name at image +0x30) the render target. 0 = the window.
static HRESULT __stdcall h_BindCanvas(void* ctx, BYTE* canvas) {
    HRESULT hr = o_BindCanvas(ctx, canvas);
    BYTE* image = canvas ? *(BYTE**)(canvas + 0x1c) : nullptr;
    GLuint tex = image ? *(GLuint*)(image + 0x30) : 0;
    if (!tex) return hr;
    for (Depth& d : s_depths) if (d.tex == tex) { d.frame = s_frame; return hr; }
    Depth d = {tex, 0, 0, *(void**)(canvas + 0x18) != nullptr, s_frame};
    GLint old = 0, format = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &d.w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &d.h);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    glBindTexture(GL_TEXTURE_2D, old);
    s_depths.push_back(d);
    api->log("[DepthView] depth texture %u: %dx%d, format %x, %s", tex, d.w, d.h, format, d.colour ? "with colour" : "depth only");
    return hr;
}

static BOOL WINAPI h_Swap(HDC dc) {
    HGLRC ctx = wglGetCurrentContext();
    if (ctx && ctx != s_ctx) { s_ctx = ctx; s_depths.clear(); setup_gl(); }
    char text[96] = "";
    if (*s_show && ctx && s_prog) {
        std::vector<Depth*> used; // this frame
        for (Depth& d : s_depths) if (d.frame == s_frame) used.push_back(&d);
        if (used.empty()) sprintf_s(text, "Depth: none on this screen");
        else {
            int i = s_pick % (int)used.size();
            draw(dc, used[i]->tex);
            sprintf_s(text, "Depth %d of %d\n%dx%d, %s", i + 1, (int)used.size(), used[i]->w, used[i]->h, used[i]->colour ? "with colour" : "depth only");
        }
    }
    static char last[96];
    if (strcmp(text, last)) { strcpy_s(last, text); api->set_label("DepthView", text, 0.7f); }
    s_frame++;
    return o_Swap(dc);
}

extern "C" __declspec(dllexport) const WL_ModInfo* WL_GetModInfo() { return &kInfo; }

extern "C" __declspec(dllexport) void WL_ModInit(const WL_Api* a) {
    api = a;
    s_show = api->setting_bool("show", "Show the depth buffer", false);
    api->hotkey("toggle", "Show / hide the depth buffer", VK_ADD, [](void*) { *s_show = !*s_show; }, nullptr);
    api->hotkey("next", "Next depth buffer", VK_SUBTRACT, [](void*) { s_pick++; }, nullptr);
    if (api->hook(api->exe(0x6cac50), (void*)h_BindCanvas, (void**)&o_BindCanvas)) { api->log("[DepthView] cannot hook the canvas bind"); return; }
    // The exe's own import of gdi32!SwapBuffers: runs before the loader draws its menu, so the menu stays visible on top.
    void** import = (void**)api->exe(0xc8a01c);
    o_Swap = (Swap_t)*import;
    void* mine = (void*)h_Swap;
    if (api->patch(import, &mine, sizeof mine)) api->log("[DepthView] cannot patch SwapBuffers");
}
