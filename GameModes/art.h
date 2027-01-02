// The pictures of the game modes, drawn into the 3D scene before the HUD: the storm of Battle Royale and the kings' crowns.
// OpenGL only, no game access: test/arttest.cpp draws them over screenshots and measures what they cost.
#pragma once
#include <cmath>
#include <string>
#include <vector>
#include <windows.h>
#include <GL/gl.h>
#include "rules.h"

#define ART_GL(X) \
    X(void, glBindFramebufferEXT, GLenum, GLuint) \
    X(void, glGenFramebuffersEXT, GLsizei, GLuint*) \
    X(void, glFramebufferTexture2DEXT, GLenum, GLenum, GLenum, GLuint, GLint) \
    X(void, glGenerateMipmapEXT, GLenum) \
    X(void, glActiveTexture, GLenum) \
    X(void, glBlendFuncSeparate, GLenum, GLenum, GLenum, GLenum) \
    X(void, glBlendEquation, GLenum) \
    X(void, glUseProgram, GLuint) \
    X(GLuint, glCreateShader, GLenum) \
    X(void, glShaderSource, GLuint, GLsizei, const char* const*, const GLint*) \
    X(void, glCompileShader, GLuint) \
    X(GLuint, glCreateProgram) \
    X(void, glAttachShader, GLuint, GLuint) \
    X(void, glLinkProgram, GLuint) \
    X(void, glGetProgramiv, GLuint, GLenum, GLint*) \
    X(void, glGetProgramInfoLog, GLuint, GLsizei, GLsizei*, char*) \
    X(GLint, glGetUniformLocation, GLuint, const char*) \
    X(void, glUniform1i, GLint, GLint) \
    X(void, glUniform1f, GLint, GLfloat) \
    X(void, glUniform2f, GLint, GLfloat, GLfloat) \
    X(void, glUniform4f, GLint, GLfloat, GLfloat, GLfloat, GLfloat) \
    X(void, glBindBuffer, GLenum, GLuint) \
    X(void, glGenSamplers, GLsizei, GLuint*) \
    X(void, glBindSampler, GLuint, GLuint) \
    X(void, glSamplerParameteri, GLuint, GLenum, GLint)
// inline, not static: scene.cpp loads them, the modes' own files draw with them.
#define ART_DECL(ret, name, ...) typedef ret(APIENTRY* name##_t)(__VA_ARGS__); inline name##_t name;
ART_GL(ART_DECL)

// From the map to the picture: ndc = o + s * position. lens: the camera's projection (y scale, depth a and b).
struct View { float ox, oy, sx, sy, lens[3]; int w, h; float time, day; }; // day: 0 night .. 1 noon

static const char kArtVert[] = R"(#version 130
out vec2 at;
void main() { at = gl_MultiTexCoord0.xy; gl_Position = vec4(gl_Vertex.xy, 0, 1); })";

static const char kStormFrag[] = R"(#version 130
uniform sampler2D depth, noise;
uniform vec4 lens, now, next; // now, next: centre, radius, strength
uniform vec2 box; // half size of a rectangle within the safe area, now.z is the distance around it; 0 = a circle
uniform float time, day;
in vec2 at; // position on the map
float hash(vec2 p) { p = fract(p * vec2(.1031, .1130)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
void main() {
    vec2 q = at - now.xy, e = at - next.xy;
    vec2 k = abs(q) - box;
    float d = length(max(k, 0.)) + min(max(k.x, k.y), 0.) - now.z, ring = length(e) - next.z;
    float px = max(abs(dFdx(at.x)), 1e-3), thick = max(1., px * .9);
    bool storm = d > -26., dash = abs(ring) < 14. * thick && next.w > 0.;
    if (!storm && !dash) discard;
    // How far behind the worms' plane the picture is here: props in front of it cover the storm, land and worms stay readable.
    float z = texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r * 2. - 1., behind = lens.z / min(z - lens.y, -1e-6) - lens.x;
    float front = smoothstep(-90., -45., behind), back = smoothstep(6., 60., behind);
    vec3 col = vec3(0); float a = 0.; // premultiplied
    if (storm) {
        vec2 drift = time * vec2(.0030, .0010);
        vec2 w = textureLod(noise, at * .0011 + drift * .6, 1.).rg;
        vec2 uv = at * .00155 + (w.r - .5) * vec2(.07, -.06) - drift;
        vec2 c = texture(noise, uv).rg;
        float puff = c.g, lit = clamp(.40 + (puff - texture(noise, uv + vec2(-.011, .017)).g) * 2.3, 0., 1.);
        float s = d + (puff - .55) * 40. + (w.r - .5) * 10.; // the edge follows the puffs
        float body = smoothstep(0., 7., s), bank = smoothstep(95., 10., d), deep = smoothstep(40., 300., d);
        vec3 dark = mix(vec3(.060, .055, .17), vec3(.34, .13, .42), day), mid = mix(vec3(.20, .17, .42), vec3(.66, .32, .66), day), top = mix(vec3(.56, .60, .95), vec3(1., .74, .80), day);
        vec3 cloud = mix(mix(dark, mid, smoothstep(.1, .8, puff) * (.35 + .65 * lit)), top, lit * smoothstep(.1, .7, puff) * (1. - .55 * deep));
        // Sheet lightning within the clouds, a new place every 1.6 s.
        float beat = floor(time / 1.6), f = fract(time / 1.6), dir = hash(vec2(beat, 7.)) * 6.283;
        if (hash(vec2(beat, 3.)) > .45) {
            vec2 to = vec2(cos(dir), sin(dir)), l = q - box * clamp(to * 1.6, -1., 1.) - to * (now.z + 40. + 90. * hash(vec2(beat, 5.)));
            cloud += vec3(.62, .55, 1.) * exp(-dot(l, l) / 5200.) * exp(-f * 7.) * (.55 + .45 * cos(f * 70.)) * (.35 + puff);
        }
        a = body * mix(mix(.52, .70, bank), mix(.80, .96, bank), back) * (.80 + .20 * puff);
        // Light from within glows through the thin edge and spills a little onto what lies before it.
        float rim = exp(-max(s, 0.) / 7.) * smoothstep(0., 3., s), spill = exp(-max(-d, 0.) / 9.) * (1. - body) * smoothstep(-26., -12., d);
        vec3 hue = mix(vec3(.56, .36, 1.), vec3(1., .42, .72), clamp(w.r * .7 + .35 * day, 0., 1.));
        cloud = mix(cloud, mix(hue, vec3(1., .88, .96), rim * rim * .85), rim * .9);
        float sa = spill * .42;
        a *= now.w; sa *= now.w;
        col = cloud * a + hue * sa * (1. - a); a = 1. - (1. - a) * (1. - sa * .5);
        // Sparks rising along the edge.
        vec2 g = (at - vec2(sin(time * .7 + at.y * .05) * 2., time * 7.)) / 11., cell = floor(g);
        float h = hash(cell), sz = (.05 + .07 * h) * thick;
        vec2 o = fract(g) - .3 - .4 * vec2(h, hash(cell + 9.));
        float spark = exp(-dot(o, o) / (sz * sz) * 2.5) * step(.70, h) * (.5 + .5 * sin(time * (3. + 5. * h) + h * 40.)) * smoothstep(26., 4., abs(d - 4.));
        col += mix(hue, vec3(1., .80, .75), .55) * spark * now.w;
    }
    if (dash) { // the next circle: golden dashes that wander round it
        float n = max(floor(6.2832 * next.z / 24.), 6.), f = (fract(atan(e.y, e.x) / 6.2832 * n + time * .22) - .5) * 6.2832 * next.z / n;
        float sd = length(vec2(max(abs(f) - 5.2, 0.), ring)) - 1.6 * thick;
        float fill = smoothstep(px * .7, -px * .7, sd), line = smoothstep(px * .7, -px * .7, sd - .8 * thick), glow = exp(-max(sd, 0.) / (2.6 * thick)) * .40;
        vec3 gold = mix(vec3(.96, .58, .12), vec3(1., .93, .58), smoothstep(-1.2, 1.2, (at.y - next.y > 0. ? ring : -ring) / thick));
        float la = max(line * .75, glow * .5) * next.w;
        vec3 under = mix(vec3(1., .66, .18) * glow, vec3(.24, .11, .03) * line * .75, line) * next.w;
        col = col * (1. - la) + under; a = 1. - (1. - a) * (1. - la);
        fill *= next.w;
        col = mix(col, gold, fill); a = mix(a, 1., fill);
    }
    gl_FragColor = vec4(col, a) * front;
})";

static const char kCrownFrag[] = R"(#version 130
uniform vec4 team, pose; // team colour; turn, tilt, strength, size of a pixel
uniform float time, day;
in vec2 at; // -1.7 .. 1.7
int kind; // what map() is nearest to: 0 gold, 1 cap, 2 gem, 3 pearl
mat2 rot(float a) { float c = cos(a), s = sin(a); return mat2(c, -s, s, c); }
float map(vec3 p) {
    float r = length(p.xz), t = atan(p.z, p.x) / 6.2832 * 5., f = fract(t) - .5; // five points, f = 0 at a point
    float R = .74 + .17 * p.y, arc = f * 6.2832 / 5. * R;
    float h = .02 + .62 * pow(1. - abs(f) * 2., 1.35);
    float wall = max(max(abs(r - R) - .05, p.y - h), -p.y - .5) * .62;
    float low = length(vec2(r - .665, p.y + .47)) - .085, high = length(vec2(r - .725, p.y + .10)) - .055;
    float gold = min(wall, min(low, high));
    float cap = (length(p * vec3(1., 1.22, 1.) - vec3(0, -.02, 0)) - .60) * .8;
    float pearl = length(vec3(arc, p.y - .70, r - .86)) - .125;
    float gem = (length(vec3(arc, (p.y + .285), (r - .72) * 1.4)) - .105) * .75;
    float d = min(min(gold, cap), min(pearl, gem));
    kind = d == gold ? 0 : d == cap ? 1 : d == gem ? 2 : 3;
    return d;
}
vec3 sky(vec3 d) { // what the gold mirrors: bright above, a dark horizon, warm ground
    vec3 up = mix(vec3(.62, .78, 1.), vec3(1., .97, .86), day), low = mix(vec3(.16, .13, .22), vec3(.44, .25, .10), day);
    return mix(low, up, smoothstep(-.15, .55, d.y)) + .9 * smoothstep(.80, .97, dot(d, normalize(vec3(-.45, .65, .62))));
}
vec4 look(vec2 uv) {
    vec3 o = vec3(uv, 3.), v = vec3(0, 0, -1);
    mat2 tilt = rot(.24), turn = rot(pose.x);
    o.yz = tilt * o.yz; v.yz = tilt * v.yz; o.xz = turn * o.xz; v.xz = turn * v.xz;
    float t = 1.6, near = 1.;
    for (int i = 0; i < 44 && t < 4.6; i++) {
        vec3 p = o + v * t;
        float d = map(p);
        near = min(near, d);
        if (d < .004) {
            int k = kind;
            vec2 h = vec2(.006, 0);
            vec3 n = normalize(vec3(map(p + h.xyy), map(p + h.yxy), map(p + h.yyx)) - vec3(map(p - h.xyy), map(p - h.yxy), map(p - h.yyx)));
            n.xz = n.xz * turn; n.yz = n.yz * tilt; // back to the picture's space: the light stays while the crown turns
            vec3 l = normalize(vec3(-.45, .65, .62)), m = reflect(vec3(0, 0, -1), n);
            float lit = .5 + .5 * dot(n, l), shine = pow(max(dot(m, l), 0.), 28.), edge = pow(1. - max(n.z, 0.), 3.);
            float inside = k == 0 && dot(p.xz, normalize(p.xz)) < .70 + .17 * p.y && p.y > -.05 ? .55 : 1.;
            vec3 c;
            if (k == 0) c = mix(vec3(.60, .27, .03), vec3(1., .76, .16), smoothstep(.15, .75, lit) * inside) * (.70 + .50 * sky(m)) + vec3(1., .92, .62) * shine;
            else if (k == 1) c = team.rgb * (.28 + .85 * lit * lit) + team.rgb * edge * .5;
            else if (k == 2) c = team.rgb * (.35 + .7 * lit) + vec3(1) * pow(max(dot(m, l), 0.), 12.) * .9 + team.rgb * .35;
            else c = vec3(1., .95, .86) * (.50 + .55 * lit) + vec3(1) * shine * .6;
            return vec4(min(c * mix(.98, 1.06, day), 1.), 1);
        }
        t += d;
    }
    return vec4(vec3(.17, .07, .02), 1) * smoothstep(.075, .055, near); // a dark outline like the game's own signs have
}
void main() {
    vec2 uv = rot(pose.y) * at, dx = vec2(pose.w, 0), dy = dx.yx;
    vec4 c = vec4(0);
    if (dot(uv, uv) < 1.75) c = (look(uv + dx * .125 + dy * .375) + look(uv - dx * .125 - dy * .375) + look(uv + dx * .375 - dy * .125) + look(uv - dx * .375 + dy * .125)) / 4.;
    float r = length(at), halo = exp(-r * r * 1.5) * .38 * (1. - r / 1.7) * (.85 + .15 * sin(time * 2.1));
    vec3 col = c.rgb + vec3(1., .72, .25) * max(halo, 0.) * (1. - c.a) * mix(1., .75, day);
    float beat = fract(time * .37), life = smoothstep(0., .08, beat) * smoothstep(.26, .1, beat); // a glint now and then
    vec2 s = abs(uv - vec2(.42, .52));
    col += vec3(1., .97, .85) * life * (exp(-(s.x * 26. + s.y * 4.5)) + exp(-(s.y * 26. + s.x * 4.5)) + exp(-dot(s, s) * 60.) * .6);
    gl_FragColor = vec4(col, max(c.a, halo * .5)) * pose.z;
})";

class Art {
public:
    bool ok = false;

    std::string init() { // once per GL context: "" or what went wrong
        *this = Art();
#define ART_LOAD(ret, name, ...) name = (name##_t)wglGetProcAddress(#name); if (!name) return #name " missing";
        ART_GL(ART_LOAD)
        const char* frag[2] = {kStormFrag, kCrownFrag};
        for (int i = 0; i < 2; i++) {
            GLuint p = glCreateProgram();
            const char* src[2] = {kArtVert, frag[i]};
            for (int k = 0; k < 2; k++) {
                GLuint s = glCreateShader(k ? 0x8B30 /*FRAGMENT_SHADER*/ : 0x8B31 /*VERTEX_SHADER*/);
                glShaderSource(s, 1, &src[k], nullptr);
                glCompileShader(s);
                glAttachShader(p, s);
            }
            glLinkProgram(p);
            GLint linked = 0;
            glGetProgramiv(p, 0x8B82 /*LINK_STATUS*/, &linked);
            if (!linked) {
                char msg[700] = "";
                glGetProgramInfoLog(p, sizeof msg, nullptr, msg);
                return "shader " + std::to_string(i) + ": " + msg;
            }
            prog_[i] = p;
        }
        glGenFramebuffersEXT(1, &fbo_);
        glGenSamplers(2, sampler_);
        glSamplerParameteri(sampler_[0], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_[0], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(sampler_[1], GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glSamplerParameteri(sampler_[1], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        make_noise();
        ok = true;
        return "";
    }

    // Everything between begin and end is drawn into the colour texture. The engine caches GL state, so end puts all of it back.
    void begin(GLuint colour, GLuint depth, const View& v) {
        v_ = v;
        glGetIntegerv(0x8CA6 /*FRAMEBUFFER_BINDING*/, &old_fbo_);
        glGetIntegerv(0x8B8D /*CURRENT_PROGRAM*/, &old_prog_);
        glGetIntegerv(0x84E0 /*ACTIVE_TEXTURE*/, &old_unit_);
        glPushAttrib(GL_ALL_ATTRIB_BITS);
        for (int i = 1; i >= 0; i--) {
            glActiveTexture(0x84C0 + i);
            glGetIntegerv(0x8919 /*SAMPLER_BINDING*/, &old_sampler_[i]);
            glBindSampler(i, sampler_[i]);
            glBindTexture(GL_TEXTURE_2D, i ? noise_ : depth);
        }
        for (GLenum e : {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_ALPHA_TEST, GL_CULL_FACE}) glDisable(e);
        glDepthMask(0);
        glColorMask(1, 1, 1, 0); // the game's next passes use the alpha
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glEnable(GL_BLEND);
        glBlendEquation(0x8006 /*FUNC_ADD*/);
        glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glBindFramebufferEXT(0x8D40, fbo_);
        glFramebufferTexture2DEXT(0x8D40, 0x8CE0 /*COLOR_ATTACHMENT0*/, GL_TEXTURE_2D, colour, 0);
        glDrawBuffer(0x8CE0);
        glViewport(0, 0, v.w, v.h);
    }
    void end() {
        glUseProgram(old_prog_);
        for (int i = 0; i < 2; i++) glBindSampler(i, old_sampler_[i]);
        glBindFramebufferEXT(0x8D40, old_fbo_); // first: the draw buffer in the attributes belongs to this framebuffer
        glPopAttrib();
        glActiveTexture(old_unit_);
    }

    // The storm outside now, and the circle it closes to. strength of next: 0 = not shown. box: see the shader.
    void storm(const Circle& now, const Circle& next, float next_strength, float box_x = 0, float box_y = 0) {
        const float l = (-1 - v_.ox) / v_.sx, r = (1 - v_.ox) / v_.sx, b = (-1 - v_.oy) / v_.sy, t = (1 - v_.oy) / v_.sy;
        const Circle pic = {(l + r) / 2, (b + t) / 2, hypotf(r - l, t - b) / 2 + 20};
        auto safe = [&](float x, float y) { // the safe area is convex: all corners in it = all of the picture
            const float kx = fabsf(x - now.x) - box_x, ky = fabsf(y - now.y) - box_y;
            return hypotf(fmaxf(kx, 0), fmaxf(ky, 0)) + fminf(fmaxf(kx, ky), 0) - now.r < -30;
        };
        const bool clear = safe(l, b) && safe(r, b) && safe(l, t) && safe(r, t);
        if (clear && (next_strength <= 0 || !inside({next.x, next.y, next.r + pic.r}, pic.x, pic.y))) return; // nothing of it on screen
        use(0);
        const GLuint p = prog_[0];
        glUniform1i(glGetUniformLocation(p, "depth"), 0);
        glUniform1i(glGetUniformLocation(p, "noise"), 1);
        glUniform4f(glGetUniformLocation(p, "lens"), v_.lens[0] / v_.sy, v_.lens[1], v_.lens[2], 0); // distance of the worms' plane first
        glUniform4f(glGetUniformLocation(p, "now"), now.x, now.y, now.r, 1);
        glUniform2f(glGetUniformLocation(p, "box"), box_x, box_y);
        glUniform4f(glGetUniformLocation(p, "next"), next.x, next.y, next.r, next_strength);
        quad(-1, -1, 1, 1, l, b, r, t);
    }

    // x, y: middle of the crown on the map; lift: further up, in parts of the picture's height.
    void crown(float x, float y, float lift, unsigned rgb, float tilt = 0, float strength = 1) {
        const float half = fmaxf(8.5f * v_.sy, .046f) * 1.7f, wide = half * v_.h / v_.w; // never too small to see
        const float cx = v_.ox + v_.sx * x, cy = v_.oy + v_.sy * y + lift * 2;
        if (fabsf(cx) > 1 + wide || fabsf(cy) > 1 + half) return;
        use(1);
        const GLuint p = prog_[1];
        glUniform4f(glGetUniformLocation(p, "team"), (rgb & 255) / 255.f, (rgb >> 8 & 255) / 255.f, (rgb >> 16 & 255) / 255.f, 1);
        glUniform4f(glGetUniformLocation(p, "pose"), .7f * sinf(v_.time * .9f + x), tilt, strength, 3.4f / (half * v_.h));
        quad(cx - wide, cy - half, cx + wide, cy + half, -1.7f, -1.7f, 1.7f, 1.7f);
    }

private:
    GLuint prog_[2] = {}, fbo_ = 0, sampler_[2] = {}, noise_ = 0;
    GLint old_fbo_ = 0, old_prog_ = 0, old_unit_ = 0, old_sampler_[2] = {};
    View v_ = {};

    void use(int i) {
        glUseProgram(prog_[i]);
        glUniform1f(glGetUniformLocation(prog_[i], "time"), v_.time);
        glUniform1f(glGetUniformLocation(prog_[i], "day"), v_.day);
    }
    static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1) {
        const float p[4][4] = {{x0, y0, u0, v0}, {x1, y0, u1, v0}, {x1, y1, u1, v1}, {x0, y1, u0, v1}};
        glBegin(GL_QUADS);
        for (auto& c : p) { glTexCoord2f(c[2], c[3]); glVertex2f(c[0], c[1]); }
        glEnd();
    }

    // Clouds in a texture that repeats without a seam: red = soft noise, green = heaps of balls. A few lookups instead of dozens of noise steps per pixel.
    void make_noise() {
        const int N = 512;
        std::vector<BYTE> t(N * N * 2);
        auto grid = [](int x, int y, int cells) {
            unsigned v = (x % cells) * 374761393u + (y % cells) * 668265263u + cells * 69069u;
            v = (v ^ v >> 13) * 1274126177u;
            return ((v ^ v >> 16) & 1023) / 1023.f;
        };
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            float soft = 0, size = .5f;
            for (int cells = 6; cells <= 192; cells *= 2, size /= 2) {
                float fx = x * cells / (float)N, fy = y * cells / (float)N;
                int ix = (int)fx, iy = (int)fy;
                fx -= ix; fy -= iy;
                fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
                float a = grid(ix, iy, cells), b = grid(ix + 1, iy, cells), c = grid(ix, iy + 1, cells), d = grid(ix + 1, iy + 1, cells);
                float n = (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
                soft += n * size;
            }
            float puffs = 0;
            const float part[] = {.60f, .27f, .13f};
            for (int k = 0, cells = 9; k < 3; k++, cells = cells * 5 / 2) { // height of the highest ball here, one ball per cell
                float fx = x * cells / (float)N, fy = y * cells / (float)N, best = 0;
                int ix = (int)fx, iy = (int)fy;
                for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) {
                    int cx = (ix + i + cells) % cells, cy = (iy + j + cells) % cells;
                    float dx = ix + i + grid(cx, cy, cells) - fx, dy = iy + j + grid(cy + 7, cx + 3, cells) - fy;
                    best = fmaxf(best, 1 - (dx * dx + dy * dy) / 1.1f);
                }
                puffs += sqrtf(best) * part[k];
            }
            t[(y * N + x) * 2] = (BYTE)(fminf(fmaxf((soft - .5f) * 1.7f + .5f, 0), 1) * 255);
            t[(y * N + x) * 2 + 1] = (BYTE)(fminf(fmaxf((puffs - .35f) / .6f, 0), 1) * 255);
        }
        GLint buf = 0, old = 0;
        glGetIntegerv(0x88EF /*PIXEL_UNPACK_BUFFER_BINDING*/, &buf);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glBindBuffer(0x88EC /*PIXEL_UNPACK_BUFFER*/, 0);
        for (GLenum e : {GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS}) glPixelStorei(e, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glGenTextures(1, &noise_);
        glBindTexture(GL_TEXTURE_2D, noise_);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x822B /*RG8*/, N, N, 0, 0x8227 /*RG*/, GL_UNSIGNED_BYTE, t.data());
        glGenerateMipmapEXT(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, old);
        glPopClientAttrib();
        glBindBuffer(0x88EC, buf);
    }
};
