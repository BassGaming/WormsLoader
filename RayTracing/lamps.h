// Lamps strewn over the map: where they go, and how they fall. No game code: test/lighttest.cpp runs it on a made-up map.
// They are only a picture on this computer. Worms and projectiles don't notice them.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

enum LampKind { kHanging, kPost, kMushrooms };
struct LampLight { float r, g, b, radius, range; };
static const LampLight kLampLights[] = {{5, 2.1f, .5f, 4.5f, 85}, {5, 2.1f, .5f, 4.5f, 85}, {.35f, 2.6f, 3.2f, 4, 65}}; // by kind
struct MapLamp {
    LampKind kind;
    float x, y;           // middle of the light
    float hold_x, hold_y; // spot in the land that carries it
    float chain, seed;
    bool loose = false, rests = false;
    float vx = 0, vy = 0, angle = 0, spin = 0, sway = 0.05f;
};

// Solid = bool(float x, float y): is there land? y points up.
template <class Solid> class Lamps {
public:
    std::vector<MapLamp> all;

    // The same map gives the same lamps on every computer.
    void place(Solid solid, float width, float height, float water, int count) {
        all.clear();
        std::vector<MapLamp> found[2]; // under a roof, under the sky
        for (float x = 12; x < width - 12; x += 7) {
            bool below = solid(x, water + 8);
            float floor = below ? 0 : -1e9f;
            for (float y = water + 8; y < height + 20; y += 1) {
                bool now = y < height && solid(x, y);
                if (now && !below && y - floor > 20 && floor > 0 && solid(x - 2, y + 2) && solid(x + 2, y + 2) && air(solid, x, y - 8, 4)) {
                    float room = y - floor, chain = std::min(3 + 7 * rnd(x, y), room - 20);
                    found[0].push_back({kHanging, x, y - chain - 4, x, y + 1.5f, chain, rnd(y, x)});
                }
                if (!now && below) {
                    floor = y;
                    float roof = y;
                    while (roof < height && roof < y + 120 && !solid(x, roof)) roof += 2;
                    bool flat = solid(x - 2.5f, y - 2) && solid(x + 2.5f, y - 2) && !solid(x - 2.5f, y + 1.5f) && !solid(x + 2.5f, y + 1.5f);
                    if (flat && roof - y > 16) {
                        bool cave = roof < height && roof < y + 120;
                        if (cave) found[0].push_back({kMushrooms, x, y + 2, x, y - 1.5f, 0, rnd(x, y)});
                        else found[1].push_back({kPost, x, y + 9, x, y - 1.5f, 0, rnd(x, y)});
                    }
                }
                below = now;
            }
        }
        for (int open = 0; open < 2; open++) { // caves first, they are dark
            auto& f = found[open];
            std::sort(f.begin(), f.end(), [](const MapLamp& a, const MapLamp& b) { return a.seed != b.seed ? a.seed < b.seed : a.x < b.x; });
            for (const MapLamp& l : f) {
                if ((int)all.size() >= (open ? count : count * 2 / 3)) break;
                bool free = true;
                for (const MapLamp& o : all) if (dist2(l, o.x, o.y) < 55 * 55) free = false;
                if (free) all.push_back(l);
            }
        }
    }

    // Something hit or blew up at x, y: lamps closer than radius come off, others only swing.
    void hit(float x, float y, float radius, float push_x, float push_y, float blast) {
        for (MapLamp& l : all) {
            float d = sqrtf(dist2(l, x, y)), k = 1 - d / radius;
            if (d < radius * 4) l.sway = std::min(l.sway + 0.35f * (1 - d / (radius * 4)), 0.6f);
            if (k <= 0) continue;
            l.loose = true; l.rests = false;
            float away = d > 0.1f ? blast * (0.4f + k) / d : 0;
            l.vx += push_x + (l.x - x) * away;
            l.vy += push_y + (l.y - y) * away + blast * 0.3f;
            l.spin = (l.vx > 0 ? -1.f : 1.f) * (2 + 5 * l.seed);
        }
    }

    void step(Solid solid, float dt, float water) {
        for (MapLamp& l : all) {
            l.sway += (0.05f - l.sway) * std::min(dt * 0.8f, 1.f);
            if (!l.loose && !solid(l.hold_x, l.hold_y)) { l.loose = true; l.spin = l.seed * 4 - 2; }
            if (l.rests && !solid(l.x, l.y - 3)) l.rests = false;
            if (!l.loose || l.rests) continue;
            l.vy -= 200 * dt; // the game's gravity
            int steps = 1 + (int)(sqrtf(l.vx * l.vx + l.vy * l.vy) * dt);
            for (int i = 0; i < steps && !l.rests; i++) {
                float nx = l.x + l.vx * dt / steps, ny = l.y + l.vy * dt / steps, ox = 0, oy = 0;
                for (int k = 0; k < 12; k++) { // which side the land is on
                    float a = k * 0.5235988f, cx = cosf(a), cy = sinf(a);
                    if (solid(nx + cx * 2.2f, ny + cy * 2.2f)) { ox -= cx; oy -= cy; }
                }
                float n = sqrtf(ox * ox + oy * oy);
                if (n < 0.01f) { l.x = nx; l.y = ny; continue; }
                ox /= n; oy /= n;
                float in = l.vx * ox + l.vy * oy;
                if (in < 0) {
                    l.vx = (l.vx - in * ox) * 0.75f - in * 0.35f * ox;
                    l.vy = (l.vy - in * oy) * 0.75f - in * 0.35f * oy;
                    l.spin *= 0.6f;
                    if (oy > 0.4f && l.vx * l.vx + l.vy * l.vy < 200) { l.rests = true; l.vx = l.vy = l.spin = 0; }
                }
                else { l.x = nx; l.y = ny; }
            }
            l.angle += l.spin * dt;
        }
        all.erase(std::remove_if(all.begin(), all.end(), [&](const MapLamp& l) { return l.y < water - 3; }), all.end()); // drowned
    }

private:
    static float rnd(float a, float b) { unsigned v = (unsigned)(int)a * 374761393u + (unsigned)(int)b * 668265263u; v = (v ^ v >> 13) * 1274126177u; return ((v ^ v >> 16) & 0xffff) / 65536.f; }
    static float dist2(const MapLamp& l, float x, float y) { return (l.x - x) * (l.x - x) + (l.y - y) * (l.y - y); }
    static bool air(Solid& s, float x, float y, float r) { return !s(x - r, y) && !s(x + r, y) && !s(x, y - r) && !s(x, y + r); }
};
