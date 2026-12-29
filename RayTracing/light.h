// Point lights with shadows and beams, sun, bounce light, glow light and ambient occlusion from the depth buffer. Only OpenGL, no game code: test/lighttest.cpp runs it without the game.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <string>

#define LIGHT_GL(X) \
    X(void, glBindFramebufferEXT, GLenum, GLuint) \
    X(void, glGenFramebuffersEXT, GLsizei, GLuint*) \
    X(void, glFramebufferTexture2DEXT, GLenum, GLenum, GLenum, GLuint, GLint) \
    X(void, glGenerateMipmapEXT, GLenum) \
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
    X(GLint, glGetUniformLocation, GLuint, const char*) \
    X(void, glUniform1i, GLint, GLint) \
    X(void, glUniform1f, GLint, GLfloat) \
    X(void, glUniform2f, GLint, GLfloat, GLfloat) \
    X(void, glUniform4f, GLint, GLfloat, GLfloat, GLfloat, GLfloat) \
    X(void, glUniform3f, GLint, GLfloat, GLfloat, GLfloat) \
    X(void, glUniform4fv, GLint, GLsizei, const GLfloat*) \
    X(void, glBindBuffer, GLenum, GLuint) \
    X(void, glGenQueries, GLsizei, GLuint*) \
    X(void, glBeginQuery, GLenum, GLuint) \
    X(void, glEndQuery, GLenum) \
    X(void, glGetQueryObjectuiv, GLuint, GLenum, GLuint*) \
    X(void, glGenSamplers, GLsizei, GLuint*) \
    X(void, glBindSampler, GLuint, GLuint) \
    X(void, glSamplerParameteri, GLuint, GLenum, GLint)
#define DECL_GL(ret, name, ...) typedef ret(APIENTRY* name##_t)(__VA_ARGS__); static name##_t name;
LIGHT_GL(DECL_GL)

enum { kMaxHoles = 6 };
// What the shaders need of a GL perspective matrix (column-major, either handedness).
struct Proj {
    float inv_x, inv_y, a, b, cx, cy; // distance = b / (ndc_z - a), x = (ndc_x - cx) * distance * inv_x
    static bool from(const float* m, Proj* p) {
        if (m[3] || m[7] || m[15] || (m[11] != 1 && m[11] != -1) || !m[0] || !m[5] || !m[14]) return false; // not perspective
        *p = {1 / m[0], 1 / m[5], m[11] * m[10], m[14], m[11] * m[8], m[11] * m[9]};
        return true;
    }
    float znear() const { return b / (-1 - a); }
    float zfar() const { return b / (1 - a); }
};

enum { kMaxLights = 40 };
struct LightParams {
    float bounce, glow, occlusion; // strengths, 0 = off
    float reach, ao_reach, thickness; // game units
    float threshold; // brightness (0..1) from which a pixel counts as a light source
    int rays;
    int split; // 0 = no, 1 = right half only, 2 = below the diagonal only
    float dim, sun, sky, beams, relief; // strengths, 0 = off; sky = light from the backdrop
    float plane; // distance of the plane the worms move in, 0 = unknown
    int lights;
    // View space like in the shaders: x right, y up, z = -distance.
    float light_pos[kMaxLights][4]; // x, y, z, range
    float light_col[kMaxLights][4]; // linear colour, radius
    float land_map[4];              // land texture coordinates = (view x, y + [2], [3]) * ([0], [1])
    float time;
    float sun_dir[3], sun_col[3]; // towards the sun or the moon, and its light: see day_light()
    float fog, fog_col[3], water; // ground fog: how much, its colour, height of the sea in the match
    int holes; float hole[kMaxHoles][4]; // blown into the fog by explosions: view x, y, radius, strength
};
// Sun and moon as on the game's dial: up on the right, down on the left. day = 0..1, 0.5 = noon, 0 = midnight.
static void day_light(float day, LightParams* p) {
    const float pi = 3.14159265f;
    day -= floorf(day);
    const bool sun = day >= 0.25f && day < 0.75f;
    const float a = (sun ? day - 0.25f : day < 0.25f ? day + 0.25f : day - 0.75f) * 2 * pi, high = sinf(a); // 0 at the horizon, 1 at the top
    float x = cosf(a), y = 0.3f + 0.8f * high, z = 0.45f, n = sqrtf(x * x + y * y + z * z);
    p->sun_dir[0] = x / n; p->sun_dir[1] = y / n; p->sun_dir[2] = z / n;
    const float up = std::min(high * 4, 1.f), noon = high * high; // fades out before sun and moon swap
    const float low[3] = {1.35f, .55f, .2f}, top[3] = {1.1f, 1.02f, .9f}, moon[3] = {.5f, .75f, 1};
    for (int i = 0; i < 3; i++) p->sun_col[i] = up * (sun ? low[i] + (top[i] - low[i]) * noon : moon[i]);
    // Fog: thickest at sunrise, burnt off before noon, back at sunset, thinner at night.
    static const float when[] = {0, .18f, .26f, .33f, .42f, .62f, .72f, .8f, 1}, much[] = {.6f, .75f, 1, .7f, 0, 0, .75f, .55f, .6f};
    int k = 0;
    while (k < 7 && day >= when[k + 1]) k++;
    p->fog = much[k] + (much[k + 1] - much[k]) * (day - when[k]) / (when[k + 1] - when[k]);
    const float warm = std::max(1 - std::min(fabsf(day - .27f), fabsf(day - .73f)) / .11f, 0.f), night[3] = {.07f, .11f, .17f}, glow[3] = {.30f, .17f, .13f};
    for (int i = 0; i < 3; i++) p->fog_col[i] = night[i] + (glow[i] - night[i]) * warm;
}
struct LampDraw { float x, y, z, angle, chain, seed; int kind; }; // view space, kind = LampKind
enum LightView { kViewOff, kViewSplit, kViewDiagonal, kViewLight, kViewBeams, kViewSun, kViewOcclusion, kViewSources, kViewNormals, kViewDistance, kViewGrid, kViews };

static const char* kVertSrc = R"(#version 130
void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); })";

// Light is added up in linear colour (square of the picture's values). Tracing runs at half size: its pixel p looks at picture pixel p * 2.
static const char* kCommonSrc = R"(#version 130
uniform sampler2D depth; uniform sampler2D src; uniform sampler2D aux;
uniform vec4 proj; uniform vec2 centre; uniform vec2 size; uniform vec4 rect; uniform int mode; uniform int rays;
uniform float bounce; uniform float glow; uniform float occlusion;
uniform float reach; uniform float ao_reach; uniform float thickness; uniform float threshold;
uniform float dim; uniform float sun; uniform float sky; uniform vec3 sun_dir; uniform vec3 sun_col; uniform float beams; uniform float relief; uniform float plane;
uniform int lights; uniform vec4 light_pos[40]; uniform vec4 light_col[40];
uniform sampler2D land; uniform vec4 land_map; uniform float time;
uniform sampler2D aux2;
uniform float fog; uniform vec3 fog_col; uniform float water; uniform int holes; uniform vec4 hole[6];
float raw_depth(ivec2 p) { return texelFetch(depth, clamp(p, ivec2(0), ivec2(size) - 1), 0).r; }
float dist(ivec2 p) { return proj.w / (raw_depth(p) * 2.0 - 1.0 - proj.z); }
// View space: x right, y up, the camera looks along -z.
vec3 pos(ivec2 p) { float d = dist(p); return vec3(((vec2(p) + 0.5) / size * 2.0 - 1.0 - centre) * proj.xy * d, -d); }
vec3 normal(ivec2 p) { // of the two neighbours per axis the one closer in depth, so edges stay sharp
    vec3 c = pos(p), l = c - pos(p - ivec2(1, 0)), r = pos(p + ivec2(1, 0)) - c, d = c - pos(p - ivec2(0, 1)), u = pos(p + ivec2(0, 1)) - c;
    if (p.x == 0) l = r; if (p.x == int(size.x) - 1) r = l;
    if (p.y == 0) d = u; if (p.y == int(size.y) - 1) u = d;
    return normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(d.z) < abs(u.z) ? d : u));
}
float max3(vec3 c) { return max(c.r, max(c.g, c.b)); }
// How far a pixel counts as a light source, c = its picture colour. In a match only what is far behind the worms: bright land is just paint.
float glowing(vec3 c, ivec2 p) {
    if (plane > 0.0 && raw_depth(p) < 1.0 && dist(p) < plane * 1.15) return 0.0;
    return smoothstep(threshold, threshold + 0.2, max3(c));
}
// How far a pixel keeps its brightness: glowing things, and the flames themselves.
float kept(vec3 c, ivec2 p) {
    float g = glowing(c, p), hot = 0.0;
    if (g > 0.0 || max3(c) < 0.75) return g;
    vec3 v = pos(p);
    for (int i = 0; i < lights; i++) hot = max(hot, 1.0 - smoothstep(0.5, 2.0, length(v.xy - light_pos[i].xy) / light_col[i].w));
    return hot * smoothstep(0.75, 0.95, max3(c));
}
// How much land there is at a spot of the worms' plane, 0..1. xy = view space. Known for the whole map, not only what is on screen.
float land_at(vec2 xy) {
    vec2 uv = (xy + land_map.zw) * land_map.xy;
    return uv.y > 1.0 ? 0.0 : textureLod(land, uv, 0.0).r;
}
float land_between(vec2 a, vec2 b, float jitter) { // in game units
    float sum = 0.0;
    for (int s = 0; s < 10; s++) sum += land_at(mix(a, b, (float(s) + jitter) / 10.0));
    return sum * 0.1 * length(b - a);
}
float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
// Which pixel shows this spot, and how far behind the picture's surface it is. false = outside the picture.
bool look(vec3 q, out ivec2 at, out float behind) {
    vec2 uv = (q.xy / (-q.z * proj.xy) + centre) * 0.5 + 0.5;
    if (q.z >= 0.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) return false;
    at = ivec2(uv * size);
    behind = -q.z - dist(at);
    return true;
}
// 1 = the way is free. solid = how thick things are taken to be.
float free_way(vec3 o, vec3 dir, float len, float jitter, float bias, float solid) {
    for (int s = 0; s < 14; s++) {
        ivec2 at; float behind;
        if (!look(o + dir * len * (float(s) + jitter) / 14.0, at, behind)) break;
        if (behind > bias && behind < solid) return 0.0;
    }
    return 1.0;
}
// A light as a surface sees it. The terrain is a flat slab: a light level with it, or inside it, would light nothing, so it moves to the front.
vec3 light_at(int i, vec3 surface) {
    vec3 l = light_pos[i].xyz;
    if (surface.z - l.z < 60.0) l.z = max(l.z, surface.z + 4.0 + light_col[i].w * 0.6);
    return l;
}
float falloff(int i, float d2) {
    float r2 = light_col[i].w * light_col[i].w, w = d2 / (light_pos[i].w * light_pos[i].w);
    w = max(1.0 - w * w, 0.0);
    return r2 / (d2 + r2) * w * w;
}
)";

static const char* kCopySrc = R"(
void main() { gl_FragColor = texelFetch(src, ivec2(gl_FragCoord.xy), 0); })";

// The light sources, half size: rgb = linear light, a = brightness * distance, so mipmaps keep the sources' mean distance.
static const char* kSourcesSrc = R"(
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy) * 2;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; i++) {
        ivec2 q = min(p + ivec2(i & 1, i >> 1), ivec2(size) - 1);
        if (raw_depth(q) >= 1.0) continue;
        vec3 c = texelFetch(src, q, 0).rgb;
        c *= c * glowing(c, q);
        sum += vec4(c, max3(c) * dist(q)) * 0.25;
    }
    gl_FragColor = sum;
})";

// The backdrop as a light: moon, aurora, volcano, a burning hut, whatever is drawn there. a = how much of it is backdrop.
static const char* kSkySrc = R"(
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy) * 2;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; i++) {
        ivec2 q = min(p + ivec2(i & 1, i >> 1), ivec2(size) - 1);
        if (raw_depth(q) < 1.0 && dist(q) < plane * 1.15) continue;
        vec3 c = texelFetch(src, q, 0).rgb;
        sum += vec4(c * c, 1.0) * 0.25;
    }
    gl_FragColor = sum;
})";

// Result: rgb = light that arrives, a = how open the spot is (1 = nothing near). src = picture, aux = light sources.
static const char* kTraceSrc = R"(
void main() {
    ivec2 h = ivec2(gl_FragCoord.xy), p = min(h * 2, ivec2(size) - 1);
    if (raw_depth(p) >= 1.0) { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    float d = dist(p);
    vec3 n = normal(p), surface = pos(p);
    float bias = 0.1 + d * 0.001;
    vec3 o = surface + n * bias;

    // Rays through the depth buffer: what they hit gives its colour, and shade if it is near.
    const int STEPS = 12;
    vec3 hit = vec3(0.0);
    float hidden = 0.0;
    for (int i = 0; i < rays; i++) {
        float a = 6.2831853 * hash(vec3(h, i * 3)), z = hash(vec3(h, i * 3 + 1)) * 2.0 - 1.0, j = hash(vec3(h, i * 3 + 2));
        vec3 dir = normalize(n * 1.001 + vec3(sqrt(1.0 - z * z) * vec2(cos(a), sin(a)), z)); // cosine distribution
        float before = 0.0;
        for (int s = 0; s < STEPS; s++) {
            float f = (float(s) + j) / float(STEPS), t = reach * f * f; // small steps first
            ivec2 at;
            float behind;
            if (!look(o + dir * t, at, behind)) break;
            if (behind > bias) { // went behind something since the last step: narrow down where
                float near = before, far = t;
                for (int b = 0; b < 4; b++) {
                    float mid = (near + far) * 0.5, m;
                    ivec2 there;
                    if (look(o + dir * mid, there, m) && m > bias) { far = mid; behind = m; at = there; } else near = mid;
                }
            }
            if (behind > bias && behind < thickness) { // still far behind there: the ray passes behind the object
                vec3 c = texelFetch(src, at, 0).rgb;
                hit += c * c * (1.0 - glowing(c, at)); // light sources are added below
                hidden += max(1.0 - t / ao_reach, 0.0);
                break;
            }
            before = t;
        }
    }

    // Light sources around this spot, in 4 rings of 8 patches. The mipmap averages each patch, so small sources don't flicker.
    // They count as floating a little in front of the surface: the terrain is flat, a glow level with it would light nothing.
    const float LIFT = 6.0;
    vec3 lit = vec3(0.0);
    vec2 uv0 = (vec2(p) + 0.5) / size, per_unit = 0.5 / (proj.xy * d);
    float turn = hash(vec3(h, 99.0));
    for (int k = 0; k < 4; k++) {
        float outer = reach * exp2(float(k - 3)), inner = k == 0 ? 0.0 : outer * 0.5, r = (outer + inner) * 0.5;
        float area = (outer * outer - inner * inner) / 8.0; // divided by pi, like the light below
        float lod = log2(max(r * 0.785 * per_unit.x * size.x * 0.5, 1.0));
        for (int j = 0; j < 8; j++) {
            float a = (float(j) + turn + float(k) * 0.5) * 0.78539816;
            vec2 uv = uv0 + vec2(cos(a), sin(a)) * r * per_unit;
            if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
            vec4 g = textureLod(aux, uv, lod);
            float e = max3(g.rgb);
            if (e < 1e-4) continue;
            float sd = g.a / e;
            vec3 v = vec3((uv * 2.0 - 1.0 - centre) * proj.xy * sd, -sd + LIFT) - surface;
            float d2 = dot(v, v);
            lit += g.rgb * area * max(dot(n, v), 0.0) / sqrt(d2) / (d2 + LIFT * LIFT);
        }
    }

    // Explosions, flames, rockets: one shadow ray each, to a random spot of the light, so shadows get soft with distance.
    vec3 direct = vec3(0.0);
    for (int i = 0; i < lights; i++) {
        vec3 to = light_at(i, surface) - surface;
        float d2 = dot(to, to);
        if (d2 > light_pos[i].w * light_pos[i].w) continue;
        float facing = max(dot(n, to) / sqrt(d2) + 0.15, 0.0) / 1.15;
        if (facing == 0.0) continue;
        vec3 k = vec3(h, 200 + i * 3);
        to += (vec3(hash(k), hash(k + vec3(0, 0, 1)), hash(k + vec3(0, 0, 2))) - 0.5) * light_col[i].w * 0.6;
        float len = length(to), stop = len - light_col[i].w * 0.6; // whatever burns must not shade itself
        float free = stop > 0.0 ? free_way(o, to / len, stop, hash(k + vec3(7, 0, 0)), bias, d > plane * 1.15 ? light_pos[i].w : 25.0) : 1.0;
        if (plane > 0.0 && d < plane * 1.15) free *= exp(-land_between(surface.xy, light_pos[i].xy, hash(k)) / 16.0); // light seeps a little into the ground
        direct += light_col[i].rgb * facing * falloff(i, d2) * free;
    }

    // Light of the backdrop: 8 directions, near and far on the screen. It reaches the edges of the land and fades within.
    vec3 around = vec3(0.0);
    if (sky > 0.0 && plane > 0.0 && d < plane * 1.15) {
        for (int j = 0; j < 8; j++) {
            float a = (float(j) + turn) * 0.78539816;
            vec2 dir = vec2(cos(a), sin(a));
            float way = exp(-land_between(surface.xy, surface.xy + dir * 45.0, fract(turn * 7.0 + float(j) * 0.37)) / 14.0) * (0.75 + 0.5 * max(dot(n.xy, dir), 0.0));
            for (int k = 0; k < 2; k++) {
                float far = k == 0 ? 0.09 : 0.24; // of the picture's height
                vec2 uv = uv0 + dir * vec2(size.y / size.x, 1.0) * far;
                if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
                around += textureLod(aux2, uv, log2(far * size.y * 0.3)).rgb * way;
            }
        }
        around /= 16.0;
        around = max(mix(vec3(dot(around, vec3(0.3, 0.6, 0.1))), around, 2.0), 0.0) * sky * 4.0; // the tint matters more than the brightness
    }
    gl_FragColor = vec4(hit / float(rays) * bounce + lit * glow + direct + around, 1.0 - hidden / float(rays));
})";

// Result: rgb = light that hangs in the air in front of the spot, a = sun (0 = in shadow).
static const char* kBeamsSrc = R"(
float noise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    #define N(x, y, z) hash(i + vec3(x, y, z) + 50.0)
    return mix(mix(mix(N(0, 0, 0), N(1, 0, 0), f.x), mix(N(0, 1, 0), N(1, 1, 0), f.x), f.y), mix(mix(N(0, 0, 1), N(1, 0, 1), f.x), mix(N(0, 1, 1), N(1, 1, 1), f.x), f.y), f.z);
}
void main() {
    ivec2 h = ivec2(gl_FragCoord.xy), p = min(h * 2, ivec2(size) - 1);
    vec2 uv = (vec2(p) + 0.5) / size;
    float j = hash(vec3(h, 7.0)), lit = 1.0;
    bool empty = raw_depth(p) >= 1.0;
    vec3 surface = pos(p), rd = normalize(surface), air = vec3(0.0);
    float len = empty ? 1e5 : length(surface);

    // Where the view ray crosses the worms' plane, or meets something just before it. Everything that hangs in the air is worked out
    // from the land map at this spot, not from what is on screen or exactly how deep it is: so it stays in place when the camera moves.
    vec2 here = (uv * 2.0 - 1.0 - centre) * proj.xy * (empty ? plane : min(-surface.z, plane));
    vec2 drift = (here + land_map.zw) * 0.035;
    float inside = land_at(here), in_air = (1.0 - smoothstep(0.3, 0.9, inside)) * (empty ? 1.0 : smoothstep(plane * 0.8, plane * 0.92, -surface.z));
    float cave = 0.0; // land around this spot, near and far: fog drifts in caves, the open sky stays clear
    if (plane > 0.0) for (int s = 0; s < 16; s++) { float a = (float(s) + j) * 0.39269908; cave += land_at(here + vec2(cos(a), sin(a)) * (s % 2 == 0 ? 35.0 : 70.0)); }
    float deep = smoothstep(0.55, 0.8, cave / 16.0);
    cave = smoothstep(0.35, 0.75, cave / 16.0);
    float mist = noise(vec3(drift + vec2(time * 0.12, 0.0), time * 0.1)) * 0.65 + noise(vec3(drift * 2.3 - vec2(time * 0.1, 0.0), 9.0 + time * 0.07)) * 0.35;
    mist = mix(0.35, 0.35 + 1.3 * mist, cave);
    vec2 up_sun = normalize(sun_dir.xy);
    if (fog > 0.0 && plane > 0.0 && in_air > 0.0) { // ground fog: hugs the land and the sea, gathers in hollows
        vec2 world = here + land_map.zw;
        float above = world.y - water, bank = above > 0.0 ? max(1.0 - above / 24.0, 0.0) * 0.8 : 0.0, left = 0.0, right = 0.0, open = 1.0;
        for (int s = 0; s < 8; s++) {
            float t = (float(s) + j) / 8.0;
            bank = max(bank, land_at(here - vec2(0.0, t * 26.0)) * (1.0 - t));
            left = max(left, land_at(here + vec2(-55.0 * t, 2.0)) * (1.0 - t * 0.6));
            right = max(right, land_at(here + vec2(55.0 * t, 2.0)) * (1.0 - t * 0.6));
            open *= 1.0 - 0.6 * land_at(here + up_sun * (4.0 + 90.0 * t));
        }
        float puffs = noise(vec3(world.x * 0.02 - time * 0.05, world.y * 0.06 + time * 0.02, time * 0.05)) * 0.6 + noise(vec3(world.x * 0.055 + time * 0.07, world.y * 0.12, 20.0 + time * 0.09)) * 0.4;
        bank *= bank * (0.5 + 1.1 * min(left, right)) * (0.25 + 1.5 * smoothstep(0.25, 0.8, puffs)) * (1.0 - 0.5 * deep) * in_air * fog;
        for (int i = 0; i < holes; i++) bank *= 1.0 - hole[i].w * (1.0 - smoothstep(0.45, 1.0, length(here - hole[i].xy) / hole[i].z));
        vec4 far = textureLod(aux2, vec2(0.5), 11.0); // the whole backdrop: an aurora or a burning house colours the fog
        vec3 col = mix(fog_col, far.rgb / max(max3(far.rgb), 1e-3) * max3(fog_col), 0.5 * smoothstep(0.0, 0.25, far.a));
        air += bank * (col + sun_col * open * 0.14) * 1.7;
        mist += bank * 1.2; // lamps and explosions light it up
    }

    for (int i = 0; i < lights && beams > 0.0; i++) {
        vec3 l = light_pos[i].xyz;
        float along = dot(l, rd), r = light_col[i].w, range = light_pos[i].w;
        vec3 off = l - rd * along;
        float h2 = dot(off, off);
        if (h2 > range * range) continue;
        float hh = sqrt(h2 + r * r * 0.5), w = 1.0 - h2 / (range * range);
        float sum = (atan((len - along) / hh) + 1.5708) / hh; // light scattered between the eye and the surface
        // How much of the way to the light is open: everything nearer than the light cuts the beam.
        vec2 luv = (l.xy / (-l.z * proj.xy) + centre) * 0.5 + 0.5;
        float open = 0.0;
        for (int s = 0; s < 20; s++) {
            vec2 q = mix(uv, luv, (float(s) + j) / 20.0);
            if (any(lessThan(q, vec2(0.0))) || any(greaterThanEqual(q, vec2(1.0)))) { open += 1.0; continue; }
            open += dist(ivec2(q * size)) < -l.z - 1.5 - r * 0.6 ? 0.0 : 1.0;
        }
        open /= 20.0;
        air += light_col[i].rgb * r * sum * w * w * open * open * open * 0.07 * mist;
    }

    vec3 to_sun = sun_dir;
    float shine = min(max3(sun_col), 1.0);
    if (sun > 0.0 && !empty) {
        vec3 n = normal(p);
        float bias = 0.3 + -surface.z * 0.001;
        if (dot(n, to_sun) > 0.05) { // what faces away is dark in the picture already
            vec3 dir = normalize(to_sun + (vec3(hash(vec3(h, 1.0)), hash(vec3(h, 2.0)), hash(vec3(h, 3.0))) - 0.5) * 0.12);
            lit = mix(1.0, free_way(surface + n * bias, dir, 120.0, j, bias, 40.0), shine);
        }
    }
    if (sun > 0.0 && plane > 0.0 && !empty && -surface.z < plane * 1.15) {
        // The land is solid in the world of the worms: daylight falls in from the sun's side and fades within the ground.
        float ground = 0.0, total = 0.0;
        vec2 up = normalize(to_sun.xy * vec2(0.8, 1.0)) * 110.0;
        for (int s = 0; s < 24; s++) {
            float t = (float(s) + j) / 24.0, k = t * (1.0 - t * 0.6);
            ground += land_at(surface.xy + up * t * t) * k; total += k;
        }
        lit = max(lit, 0.35) * max(exp(-3.0 * pow(ground / total, 1.5)), 0.16);
    }
    if (beams > 0.0 && sun > 0.0 && cave > 0.0 && in_air > 0.0) { // daylight in the air of caves, where it finds a hole in the roof
        float roof = 0.0, open = 1.0;
        for (int s = 0; s < 28; s++) {
            float solid = land_at(here + up_sun * 160.0 * (float(s) + j) / 28.0);
            open *= 1.0 - solid * 0.75;
            roof += solid;
        }
        air += sun_col * open * mix(deep, cave, min(fog, 1.0)) * in_air * 0.6 * mist * sun; // outside caves only in foggy hours
    }
    float scenery = empty ? 0.0 : smoothstep(plane * 1.15, plane * 1.4, -surface.z);
    if (beams > 0.0 && plane > 0.0 && scenery > 0.0) { // bright sky towards the sun streaks over the scenery. Not near the land: it changes with what is on screen
        vec2 step = vec2(to_sun.x * size.y / size.x, to_sun.y) * 0.6 / 24.0;
        vec3 sum = vec3(0.0);
        for (int s = 0; s < 24; s++) {
            vec2 q = uv + step * (float(s) + j);
            if (any(lessThan(q, vec2(0.0))) || any(greaterThanEqual(q, vec2(1.0)))) break;
            ivec2 at = ivec2(q * size);
            if (raw_depth(at) < 1.0 && dist(at) < plane * 1.3) continue;
            vec3 c = texelFetch(src, at, 0).rgb;
            sum += c * c * smoothstep(0.55, 0.95, max3(c)) * (1.0 - float(s) / 24.0) * smoothstep(0.0, 0.15, min(min(q.x, q.y), min(1.0 - q.x, 1.0 - q.y))); // fades before the sky leaves the picture
        }
        air += sum / 12.0 * sun_col * 0.2 * sun * scenery;
    }
    gl_FragColor = vec4(air * beams, lit);
})";

static const char* kBlurSrc = R"(
void main() { // mode 0 = horizontal, 1 = vertical; spots at another distance don't mix
    ivec2 p = ivec2(gl_FragCoord.xy), dir = mode == 0 ? ivec2(1, 0) : ivec2(0, 1), last = (ivec2(size) + 1) / 2 - 1;
    float c = dist(p * 2), w = 1.0;
    vec4 sum = texelFetch(src, p, 0);
    for (int i = -5; i <= 5; i++) {
        if (i == 0) continue;
        ivec2 q = clamp(p + dir * i, ivec2(0), last);
        float k = exp(-float(i * i) / 14.0 - abs(dist(q * 2) - c) / 1.5);
        sum += texelFetch(src, q, 0) * k; w += k;
    }
    gl_FragColor = sum / w;
})";

// src = copy of the picture, aux = smoothed light and aux2 = beams at half size. mode 1 = only the right half, 2 = only below the diagonal, with a line between.
static const char* kApplySrc = R"(
float bright(ivec2 p) { return dot(texelFetch(src, clamp(p, ivec2(0), ivec2(size) - 1), 0).rgb, vec3(0.3, 0.6, 0.1)); }
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 c = texelFetch(src, p, 0);
    gl_FragColor = c;
    float x = gl_FragCoord.x - floor(size.x * 0.5);
    if (mode == 2) x = (gl_FragCoord.x - gl_FragCoord.y * size.x / size.y) / length(vec2(1.0, size.x / size.y));
    if (mode > 0 && abs(x) < 1.5) { gl_FragColor = vec4(0.0); return; }
    if (mode > 0 && x < 0.0) return;
    vec4 light = vec4(0.0), air = vec4(0.0);
    float w = 0.0, d = dist(p);
    vec2 f = vec2(p & 1) * 0.5;
    for (int i = 0; i < 4; i++) { // the 4 half-size spots around this pixel, those at its own distance count
        ivec2 o = ivec2(i & 1, i >> 1), q = min(p / 2 + o, (ivec2(size) + 1) / 2 - 1);
        float k = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) * (exp(-abs(dist(q * 2) - d)) + 1e-4);
        light += texelFetch(aux, q, 0) * k; air += texelFetch(aux2, q, 0) * k; w += k;
    }
    light /= w; air /= w;
    float g = kept(c.rgb, p);
    vec3 lin = c.rgb * c.rgb, add = air.rgb;
    vec3 tone = mix(vec3(0.95, 1.0, 1.1), sun_col / max(dot(sun_col, vec3(0.3, 0.6, 0.1)), 0.05), 0.75 * min(max3(sun_col), 1.0));
    vec3 day = mix(vec3(0.75, 0.9, 1.2), tone, air.a) * air.a; // in the sun or the moon its colour, cool in the shade
    vec3 keep = mix(1.0 - dim, 1.0, g) * mix(vec3(1.0), raw_depth(p) < 1.0 ? day : vec3(1.0), sun * (1.0 - g));
    if (raw_depth(p) < 1.0) {
        vec3 albedo = lin / max(max3(lin), 0.25); // the surface's own colour, guessed from the lit picture
        keep *= pow(light.a, 2.0 * occlusion);
        // The land and the wall behind it. Crates, worms and tools are real shapes with fine paint: relief makes them look oversharpened.
        float bumps = plane > 0.0 && d < plane * 1.15 ? relief * max(land_at(pos(p).xy), smoothstep(1.008, 1.014, d / plane)) : 0.0;
        if (bumps > 0.02) { // painted cracks and stones: bright paint counts as high, dark as deep
            vec2 slope = vec2(bright(p + ivec2(2, 0)) - bright(p - ivec2(2, 0)), bright(p + ivec2(0, 2)) - bright(p - ivec2(0, 2)));
            vec3 n = normal(p), v = pos(p), bumpy = normalize(n - vec3(clamp(slope, -0.4, 0.4) * bumps * 3.0, 0.0));
            float shine = min(max3(sun_col), 1.0) * air.a * min(sun * 1.3, 1.0); // sun and moon show it too, so shadows on the stones turn with the day
            keep *= mix(1.0, clamp((max(dot(bumpy, sun_dir), 0.0) + 0.25) / (max(dot(n, sun_dir), 0.0) + 0.25), 0.5, 1.7), shine * (1.0 - g));
            float flat_sum = 0.02, bumpy_sum = 0.02;
            for (int i = 0; i < lights; i++) {
                vec3 to = light_at(i, v) - v;
                float d2 = dot(to, to);
                if (d2 > light_pos[i].w * light_pos[i].w) continue;
                float e = max3(light_col[i].rgb) * falloff(i, d2) / sqrt(d2);
                flat_sum += e * max(dot(n, to), 0.0);
                bumpy_sum += e * max(dot(bumpy, to), 0.0);
            }
            light.rgb *= min(bumpy_sum / flat_sum, 3.0);
        }
        add += albedo * light.rgb * (1.0 - g);
    }
    gl_FragColor.rgb = sqrt(1.0 - (1.0 - min(lin * keep, 1.0)) * exp(-add)); // never clips
})";

// Debug pictures into rect (x, y, width, height).
static const char* kDebugSrc = R"(
void main() {
    vec2 uv = (gl_FragCoord.xy - rect.xy) / rect.zw;
    ivec2 p = ivec2(uv * size);
    vec3 c;
    if (mode == 0) c = texelFetch(src, p, 0).rgb;
    else if (mode == 1) c = sqrt(texelFetch(src, p / 2, 0).rgb);
    else if (mode == 6) c = vec3(texelFetch(src, p / 2, 0).a);
    else if (mode == 2) c = vec3(pow(texelFetch(src, p / 2, 0).a, occlusion));
    else if (mode == 5) c = vec3(dist(ivec2(gl_FragCoord.xy) * 2)); // for read(): the pixel the tracer looks at
    else if (raw_depth(p) >= 1.0) c = vec3(0.0, 0.0, 0.35);
    else if (mode == 3) c = normal(p) * 0.5 + 0.5;
    else { // stretched to the nearest and farthest of 24 x 24 samples
        float lo = 1e30, hi = 0.0;
        for (int y = 0; y < 24; y++) for (int x = 0; x < 24; x++) {
            ivec2 q = ivec2((vec2(x, y) + 0.5) / 24.0 * size);
            if (raw_depth(q) < 1.0) { float d = dist(q); lo = min(lo, d); hi = max(hi, d); }
        }
        c = vec3(1.0 - 0.92 * clamp((dist(p) - lo) / max(hi - lo, 1e-6), 0.0, 1.0));
    }
    gl_FragColor = vec4(c, 1.0);
})";

// One lamp as a shape worked out per pixel, drawn into the scene with real depth, so it hides behind land and casts shadows.
// lamp = view position, kind; lamp2 = angle, chain, seed, radius of the square.
static const char* kLampSrc = R"(
uniform vec4 lamp; uniform vec4 lamp2;
float noise1(float x) { float i = floor(x), f = fract(x); return mix(hash(vec3(i, 1.0, 5.0)), hash(vec3(i + 1.0, 1.0, 5.0)), f * f * (3.0 - 2.0 * f)); }
float rod(vec3 p, vec3 a, vec3 b, float r) { vec3 k = p - a, l = b - a; return length(k - l * clamp(dot(k, l) / dot(l, l), 0.0, 1.0)) - r; }
float disc(vec3 p, float r, float h) { vec2 d = abs(vec2(length(p.xz), p.y)) - vec2(r, h); return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - 0.08; }
vec2 add(vec2 a, float d, float m) { return d < a.x ? vec2(d, m) : a; }
// x = distance, y = material: 1 metal, 2 lit glass, 3 wood, 4 stem, 5 lit cap
vec2 shape(vec3 p) {
    vec2 r = vec2(1e5, 0.0);
    if (lamp.w > 1.5) {
        for (int i = 0; i < 4; i++) {
            float f = float(i), h = i == 0 ? 3.4 : 1.3 + 1.3 * hash(vec3(lamp2.z * 40.0, f, 3.0)), w = i == 0 ? 1.9 : 0.8 + 0.3 * h * 0.8;
            vec3 b = vec3(i == 0 ? 0.0 : (f - 2.0) * 2.1 + 0.4, -2.2, i == 0 ? 0.0 : 0.9), t = b + vec3((f - 1.5) * 0.25, h, 0.0);
            r = add(r, rod(p, b, t, 0.28 + 0.06 * h), 4.0);
            vec3 q = p - t; q.y *= 1.35;
            r = add(r, max(length(q) - w, -q.y - 0.15) * 0.75, 5.0);
        }
        return r;
    }
    vec3 q = p; q.y -= 0.1;
    float a = atan(q.z, q.x); a = mod(a + 0.785398, 1.570796) - 0.785398;
    vec3 k = vec3(cos(a) * length(q.xz), q.y, sin(a) * length(q.xz));
    r = add(r, rod(q, vec3(0, -0.9, 0), vec3(0, 0.6, 0), 1.25), 2.0);
    r = add(r, disc(q + vec3(0, 2.2, 0), 1.7, 0.25), 1.0);
    r = add(r, disc(q - vec3(0, 1.7, 0), 1.75 - 0.6 * clamp(q.y - 1.5, 0.0, 1.0), 0.3), 1.0);
    r = add(r, disc(q - vec3(0, 2.3, 0), 0.7, 0.35), 1.0);
    r = add(r, rod(k, vec3(1.6, -2.1, 0), vec3(1.6, 1.6, 0), 0.14), 1.0);
    vec3 o = q - vec3(0, 3.2, 0);
    r = add(r, length(vec2(length(o.xy) - 0.55, o.z)) - 0.14, 1.0);
    if (lamp.w < 0.5 && lamp2.y > 0.0) { // links, every other one turned
        vec3 c = q - vec3(0, 3.7, 0);
        float n = clamp(floor(c.y / 0.85), 0.0, ceil(lamp2.y / 0.85));
        c.y -= (n + 0.5) * 0.85;
        if (mod(n, 2.0) > 0.5) c.xz = c.zx;
        c.y -= clamp(c.y, -0.2, 0.2);
        r = add(r, length(vec2(length(c.xy) - 0.32, c.z)) - 0.13, 1.0);
    }
    if (lamp.w > 0.5) {
        r = add(r, rod(p, vec3(2.9, -9.5, 0), vec3(2.6, 4.6, 0), 0.5 - 0.02 * p.y), 3.0);
        r = add(r, rod(p, vec3(3.3, 4.0, 0), vec3(-0.5, 4.4, 0), 0.34), 3.0);
        r = add(r, rod(p, vec3(2.6, 1.8, 0), vec3(1.0, 4.1, 0), 0.22), 3.0);
    }
    return r;
}
void main() {
    vec2 ndc = (gl_FragCoord.xy / size) * 2.0 - 1.0;
    vec3 rd = normalize(vec3((ndc - centre) * proj.xy, -1.0)), o = -lamp.xyz;
    float ca = cos(lamp2.x), sa = sin(lamp2.x), t = length(lamp.xyz) - lamp2.w - 1.0, end = t + lamp2.w * 2.0 + 2.0;
    mat3 turn = mat3(ca, -sa, 0.0, sa, ca, 0.0, 0.0, 0.0, 1.0);
    o = turn * o; vec3 dir = turn * rd;
    vec2 h;
    for (int i = 0; i < 70; i++) {
        h = shape(o + dir * t);
        if (h.x < 0.02 || t > end) break;
        t += h.x * 0.9;
    }
    if (h.x > 0.12) discard;
    vec3 p = o + dir * t;
    vec2 e = vec2(0.03, 0.0);
    vec3 n = normalize(vec3(shape(p + e.xyy).x - shape(p - e.xyy).x, shape(p + e.yxy).x - shape(p - e.yxy).x, shape(p + e.yyx).x - shape(p - e.yyx).x));
    float up = 0.55 + 0.45 * dot(n, normalize(vec3(-0.4, 0.8, 0.5))), edge = pow(1.0 - max(dot(n, -dir), 0.0), 3.0), flick = 0.93 + 0.07 * sin(time * 9.0 + lamp2.z * 60.0);
    vec3 c;
    if (h.y < 1.5) c = vec3(0.42, 0.29, 0.16) * up + vec3(0.5, 0.35, 0.15) * edge;
    else if (h.y < 2.5) c = mix(vec3(1.0, 0.75, 0.35), vec3(1.0, 1.0, 0.9), exp(-dot(p.xy + vec2(0, 0.3), p.xy + vec2(0, 0.3)) * 1.4)) * flick;
    else if (h.y < 3.5) c = vec3(0.5, 0.32, 0.17) * up * (0.8 + 0.3 * noise1(p.y * 3.0 + p.x * 9.0)) + vec3(0.2, 0.12, 0.05) * edge;
    else if (h.y < 4.5) c = vec3(0.75, 0.85, 0.8) * up;
    else c = mix(vec3(0.1, 0.75, 0.85), vec3(0.75, 1.0, 0.95), smoothstep(0.62, 0.7, sin(p.x * 3.1 + lamp2.z * 9.0) * sin(p.y * 3.7) * sin(p.z * 2.9 + 1.0) + 0.5)) * (0.75 + 0.35 * up);
    gl_FragColor = vec4(c, 1.0);
    float d = -rd.z * t; // distance along the view axis
    gl_FragDepth = (proj.z + proj.w / d) * 0.5 + 0.5;
})";

class Light {
public:
    // Once per GL context. Returns "" or what went wrong.
    std::string init() {
        *this = Light();
#define LOAD_GL(ret, name, ...) name = (name##_t)wglGetProcAddress(#name); if (!name) return #name " missing";
        LIGHT_GL(LOAD_GL)
        const char* src[kPrograms] = {kCopySrc, kSourcesSrc, kTraceSrc, kBlurSrc, kApplySrc, kDebugSrc, kBeamsSrc, kLampSrc, kSkySrc};
        for (int i = 0; i < kPrograms; i++) {
            GLuint prog = glCreateProgram();
            const char* vs[1] = {kVertSrc};
            const char* fs[2] = {kCommonSrc, src[i]};
            for (int k = 0; k < 2; k++) {
                GLuint s = glCreateShader(k ? 0x8B30 /*FRAGMENT_SHADER*/ : 0x8B31 /*VERTEX_SHADER*/);
                if (k) glShaderSource(s, 2, fs, nullptr); else glShaderSource(s, 1, vs, nullptr);
                glCompileShader(s);
                glAttachShader(prog, s);
            }
            glLinkProgram(prog);
            GLint linked = 0;
            glGetProgramiv(prog, 0x8B82 /*LINK_STATUS*/, &linked);
            if (!linked) {
                char msg[700] = "";
                glGetProgramInfoLog(prog, sizeof msg, nullptr, msg);
                return "shader " + std::to_string(i) + ": " + msg;
            }
            prog_[i] = prog;
        }
        glGenFramebuffersEXT(1, &fbo_);
        glGenTextures(kTextures, tex_);
        glGenTextures(1, &land_);
        glGenQueries(kRing * kPasses, timer_[0]);
        // Sampler objects: the game's own texture settings stay untouched. Number 2 is for the light sources' mipmaps.
        glGenSamplers(kUnits, sampler_);
        for (int i = 0; i < kUnits; i++) {
            glSamplerParameteri(sampler_[i], GL_TEXTURE_MIN_FILTER, i == 2 ? GL_LINEAR_MIPMAP_LINEAR : i == 4 ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(sampler_[i], GL_TEXTURE_MAG_FILTER, i == 2 || i == 4 ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(sampler_[i], GL_TEXTURE_WRAP_S, 0x812F /*CLAMP_TO_EDGE*/);
            glSamplerParameteri(sampler_[i], GL_TEXTURE_WRAP_T, 0x812F);
        }
        ok = true;
        return "";
    }

    // Works out the light from the depth and colour textures and changes the colour (alpha stays: the game uses it).
    void run(GLuint depth, GLuint colour, int w, int h, const Proj& proj, const LightParams& par, bool apply) {
        Saved s(this);
        next_timers();
        depth_ = depth; colour_ = colour; proj_ = proj; par_ = par;
        if (w != w_ || h != h_) {
            w_ = w; h_ = h;
            for (int i = 0; i < kTextures; i++) {
                glBindTexture(GL_TEXTURE_2D, tex_[i]);
                glTexImage2D(GL_TEXTURE_2D, 0, 0x881A /*RGBA16F*/, i == kCopy ? w : half(w), i == kCopy ? h : half(h), 0, GL_RGBA, GL_FLOAT, nullptr);
            }
        }
        pass(0, kCopy, colour, 0, 0);
        pass(1, kSources, tex_[kCopy], 0, 0);
        glActiveTexture(0x84C0); glBindTexture(GL_TEXTURE_2D, tex_[kSources]);
        glGenerateMipmapEXT(GL_TEXTURE_2D);
        pass(8, kSky, tex_[kCopy], 0, 0);
        glActiveTexture(0x84C0); glBindTexture(GL_TEXTURE_2D, tex_[kSky]);
        glGenerateMipmapEXT(GL_TEXTURE_2D);
        pass(2, kRaw, tex_[kCopy], tex_[kSources], 0);
        pass(3, kBlurred, tex_[kRaw], 0, 0);
        pass(3, kSmooth, tex_[kBlurred], 0, 1);
        pass(6, kRaw, tex_[kCopy], tex_[kSources], 0);
        pass(3, kBlurred, tex_[kRaw], 0, 0);
        pass(3, kBeams, tex_[kBlurred], 0, 1);
        if (!apply) return;
        glColorMask(1, 1, 1, 0);
        target(colour, w, h);
        draw(4, tex_[kCopy], tex_[kSmooth], par.split, 0, 0, w, h);
    }

    // The land as seen by the light: rows of width bytes, 255 = solid, row 0 = the bottom of the map.
    void land(const BYTE* rows, int width, int height, int first, int count) {
        Saved s(this);
        GLint buf = 0;
        glGetIntegerv(0x88EF /*PIXEL_UNPACK_BUFFER_BINDING*/, &buf);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glBindBuffer(0x88EC /*PIXEL_UNPACK_BUFFER*/, 0);
        for (GLenum e : {GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS, GL_UNPACK_SWAP_BYTES}) glPixelStorei(e, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glActiveTexture(0x84C0);
        glBindTexture(GL_TEXTURE_2D, land_);
        if (width != land_w_ || height != land_h_) {
            land_w_ = width; land_h_ = height; first = 0; count = height;
            glTexImage2D(GL_TEXTURE_2D, 0, 0x8229 /*R8*/, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, rows);
        }
        else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, width, count, GL_RED, GL_UNSIGNED_BYTE, rows + first * width);
        glPopClientAttrib();
        glBindBuffer(0x88EC, buf);
    }

    // Draws the lamps into the scene, before run().
    void lamps(GLuint depth, GLuint colour, int w, int h, const Proj& proj, const LampDraw* l, int n, float time) {
        if (!n) return;
        Saved s(this);
        const int old_w = w_, old_h = h_;
        w_ = w; h_ = h; proj_ = proj; par_.time = time; depth_ = 0; par_.lights = 0;
        target(colour, w, h);
        glFramebufferTexture2DEXT(0x8D40, 0x8D00 /*DEPTH_ATTACHMENT*/, GL_TEXTURE_2D, depth, 0);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(1); glDepthRange(0, 1);
        glColorMask(1, 1, 1, 0);
        glEnable(GL_SCISSOR_TEST);
        for (int i = 0; i < n; i++) {
            const float r = l[i].kind == 1 ? 11.f : 5 + l[i].chain, d = -l[i].z - r;
            if (d < 1) continue;
            const float cx = (l[i].x / (-l[i].z * proj.inv_x) + proj.cx + 1) / 2 * w, cy = (l[i].y / (-l[i].z * proj.inv_y) + proj.cy + 1) / 2 * h;
            const float rx = r / (d * fabsf(proj.inv_x)) / 2 * w, ry = r / (d * fabsf(proj.inv_y)) / 2 * h;
            if (cx + rx < 0 || cx - rx > w || cy + ry < 0 || cy - ry > h) continue;
            glScissor((int)(cx - rx), (int)(cy - ry), (int)(rx * 2) + 2, (int)(ry * 2) + 2);
            glUseProgram(prog_[7]);
            glUniform4f(glGetUniformLocation(prog_[7], "lamp"), l[i].x, l[i].y, l[i].z, (float)l[i].kind);
            glUniform4f(glGetUniformLocation(prog_[7], "lamp2"), l[i].angle, l[i].chain, l[i].seed, r);
            draw(7, 0, 0, 0, 0, 0, w, h);
        }
        glFramebufferTexture2DEXT(0x8D40, 0x8D00, GL_TEXTURE_2D, 0, 0);
        w_ = old_w; h_ = old_h;
    }

    // Draws a debug picture into the window (or fbo) of w x h.
    void debug(int view, int w, int h, GLuint fbo = 0) {
        if (!w_ || view <= kViewDiagonal) return;
        Saved s(this);
        glBindFramebufferEXT(0x8D40, fbo);
        if (!fbo) glDrawBuffer(GL_BACK);
        auto show = [&](int v, int x, int y, int ww, int hh) {
            GLuint tex = v == kViewGrid ? colour_ : tex_[v == kViewSources ? kSources : v == kViewBeams || v == kViewSun ? kBeams : kSmooth];
            int mode = v == kViewGrid ? 0 : v == kViewOcclusion ? 2 : v == kViewNormals ? 3 : v == kViewDistance ? 4 : v == kViewSun ? 6 : 1;
            glViewport(x, y, ww, hh);
            draw(5, tex, 0, mode, x, y, ww, hh);
        };
        if (view != kViewGrid) { show(view, 0, 0, w, h); return; }
        int x = w / 2, y = h / 2;
        show(kViewGrid, 0, y, x, h - y); // the finished picture
        show(kViewLight, x, y, w - x, h - y);
        show(kViewOcclusion, 0, 0, x, y);
        show(kViewSources, x, 0, w - x, y);
    }

    // {red, green, blue light, openness, distance} at a pixel. Waits for the GPU: debug only.
    void read(int x, int y, float out[5]) {
        for (int i = 0; i < 5; i++) out[i] = 0;
        if (!w_) return;
        Saved s(this);
        GLint buf = 0;
        glGetIntegerv(0x88ED /*PIXEL_PACK_BUFFER_BINDING*/, &buf);
        if (buf) return;
        float d[4];
        target(tex_[kSmooth], half(w_), half(h_));
        glReadPixels(x / 2, y / 2, 1, 1, GL_RGBA, GL_FLOAT, out);
        target(tex_[kBlurred], half(w_), half(h_)); // free to use here
        draw(5, 0, 0, 5, 0, 0, half(w_), half(h_));
        glReadPixels(x / 2, y / 2, 1, 1, GL_RGBA, GL_FLOAT, d);
        out[4] = d[0];
    }

    bool ok = false;
    float gpu_ms[9] = {}; // GPU time per program, of a frame a few frames ago; [5] = all of them, < 0 = not known

private:
    enum { kRing = 6, kPasses = 12 };
    GLuint timer_[kRing][kPasses] = {};
    int timer_prog_[kRing][kPasses] = {}, timers_[kRing] = {}, ring_ = 0;
    void next_timers() { // reads the oldest results, never waits for the GPU
        ring_ = (ring_ + 1) % kRing;
        const int n = timers_[ring_];
        timers_[ring_] = 0;
        for (float& t : gpu_ms) t = 0;
        gpu_ms[5] = -1;
        GLuint done = n > 0, ns;
        if (n) glGetQueryObjectuiv(timer_[ring_][n - 1], 0x8867 /*RESULT_AVAILABLE*/, &done);
        if (!done) return;
        gpu_ms[5] = 0;
        for (int i = 0; i < n; i++) {
            glGetQueryObjectuiv(timer_[ring_][i], 0x8866 /*RESULT*/, &ns);
            gpu_ms[timer_prog_[ring_][i]] += ns / 1e6f; gpu_ms[5] += ns / 1e6f;
        }
    }
    enum { kCopy, kSources, kRaw, kBlurred, kSmooth, kBeams, kSky, kTextures, kPrograms = 9, kUnits = 5 };
    GLuint prog_[kPrograms] = {}, tex_[kTextures] = {}, fbo_ = 0, land_ = 0, sampler_[kUnits] = {}, depth_ = 0, colour_ = 0;
    int w_ = 0, h_ = 0, land_w_ = 0, land_h_ = 0;
    Proj proj_ = {};
    LightParams par_ = {};
    static int half(int v) { return (v + 1) / 2; }

    struct Saved { // the engine caches GL state, so everything is put back
        GLint fbo = 0, prog = 0, unit = 0, sampler[kUnits] = {};
        Saved(Light* l) {
            glGetIntegerv(0x8CA6 /*FRAMEBUFFER_BINDING*/, &fbo);
            glGetIntegerv(0x8B8D /*CURRENT_PROGRAM*/, &prog);
            glGetIntegerv(0x84E0 /*ACTIVE_TEXTURE*/, &unit);
            glPushAttrib(GL_ALL_ATTRIB_BITS);
            for (int i = kUnits - 1; i >= 0; i--) {
                glActiveTexture(0x84C0 + i);
                glGetIntegerv(0x8919 /*SAMPLER_BINDING*/, &sampler[i]);
                glBindSampler(i, l->sampler_[i]);
            }
            for (GLenum e : {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_ALPHA_TEST, GL_BLEND, GL_CULL_FACE}) glDisable(e);
            glDepthMask(0);
            glColorMask(1, 1, 1, 1);
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
        ~Saved() {
            glUseProgram(prog);
            for (int i = 0; i < kUnits; i++) glBindSampler(i, sampler[i]);
            glBindFramebufferEXT(0x8D40, fbo); // first: the draw buffer in the attributes belongs to this framebuffer
            glPopAttrib();
            glActiveTexture(unit);
        }
    };

    void target(GLuint tex, int w, int h) {
        glBindFramebufferEXT(0x8D40, fbo_);
        glFramebufferTexture2DEXT(0x8D40, 0x8CE0 /*COLOR_ATTACHMENT0*/, GL_TEXTURE_2D, tex, 0);
        glDrawBuffer(0x8CE0);
        glReadBuffer(0x8CE0);
        glViewport(0, 0, w, h);
    }
    void pass(int prog, int to, GLuint src, GLuint aux, int mode) {
        int w = to == kCopy ? w_ : half(w_), h = to == kCopy ? h_ : half(h_);
        target(tex_[to], w, h);
        draw(prog, src, aux, mode, 0, 0, w, h);
    }
    void draw(int prog, GLuint src, GLuint aux, int mode, int x, int y, int w, int h) {
        GLuint p = prog_[prog];
        auto loc = [p](const char* n) { return glGetUniformLocation(p, n); };
        glUseProgram(p);
        const GLuint tex[kUnits] = {depth_, src, aux, prog == 4 ? tex_[kBeams] : prog == 2 || prog == 6 ? tex_[kSky] : 0, land_};
        for (int i = kUnits - 1; i >= 0; i--) { glActiveTexture(0x84C0 + i); glBindTexture(GL_TEXTURE_2D, tex[i]); }
        glBindSampler(2, sampler_[prog == 2 || prog == 6 ? 2 : 1]); // only the light sources have mipmaps: with a mipmap filter any other texture reads as black
        glBindSampler(3, sampler_[prog == 2 || prog == 6 ? 2 : 1]);
        glUniform1i(loc("src"), 1);
        glUniform1i(loc("aux"), 2);
        glUniform1i(loc("aux2"), 3);
        glUniform1i(loc("lights"), par_.lights);
        glUniform3f(loc("sun_dir"), par_.sun_dir[0], par_.sun_dir[1], par_.sun_dir[2]);
        glUniform3f(loc("sun_col"), par_.sun_col[0], par_.sun_col[1], par_.sun_col[2]);
        glUniform3f(loc("fog_col"), par_.fog_col[0], par_.fog_col[1], par_.fog_col[2]);
        glUniform1i(loc("holes"), par_.holes);
        if (par_.holes) glUniform4fv(loc("hole"), par_.holes, par_.hole[0]);
        glUniform1i(loc("land"), 4);
        glUniform4f(loc("land_map"), par_.land_map[0], par_.land_map[1], par_.land_map[2], par_.land_map[3]);
        if (par_.lights) { glUniform4fv(loc("light_pos"), par_.lights, par_.light_pos[0]); glUniform4fv(loc("light_col"), par_.lights, par_.light_col[0]); }
        glUniform4f(loc("proj"), proj_.inv_x, proj_.inv_y, proj_.a, proj_.b);
        glUniform2f(loc("centre"), proj_.cx, proj_.cy);
        glUniform2f(loc("size"), (float)w_, (float)h_);
        glUniform4f(loc("rect"), (float)x, (float)y, (float)w, (float)h);
        glUniform1i(loc("mode"), mode);
        glUniform1i(loc("rays"), par_.rays);
        const struct { const char* name; float v; } f[] = {{"bounce", par_.bounce}, {"glow", par_.glow}, {"occlusion", par_.occlusion},
            {"reach", par_.reach}, {"ao_reach", par_.ao_reach}, {"thickness", par_.thickness}, {"threshold", par_.threshold},
            {"dim", par_.dim}, {"sun", par_.sun}, {"sky", par_.sky}, {"beams", par_.beams}, {"relief", par_.relief}, {"plane", par_.plane}, {"time", par_.time}, {"fog", par_.fog}, {"water", par_.water}};
        for (auto& u : f) glUniform1f(loc(u.name), u.v);
        const bool timed = prog != 5 && prog != 7 && timers_[ring_] < kPasses;
        if (timed) { timer_prog_[ring_][timers_[ring_]] = prog; glBeginQuery(0x88BF /*TIME_ELAPSED*/, timer_[ring_][timers_[ring_]++]); }
        glBegin(GL_TRIANGLES);
        glVertex2f(-1, -1); glVertex2f(3, -1); glVertex2f(-1, 3);
        glEnd();
        if (timed) glEndQuery(0x88BF);
    }
};
