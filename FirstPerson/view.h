// Where the first person camera is and looks. No game code, tested by test/viewtest.cpp.
#pragma once
#include <cmath>

constexpr float kPi = 3.14159265f;

// Up or down angle of an aim direction, whichever side it points to. Not quite straight up, or the camera would lose its "up".
inline float aim_pitch(float x, float y) {
    const float most = 1.45f, p = x || y ? atan2f(y, fabsf(x)) : 0;
    return p > most ? most : p < -most ? -most : p;
}

// frustum: left, right, bottom, top at distance 1, near, far. Keeps the picture's shape. fov: degrees, top to bottom.
inline void first_person_lens(float* f, float fov) {
    const float shape = (f[1] - f[0]) / (f[3] - f[2]), top = tanf(fov * kPi / 360);
    f[0] = -(f[1] = top * shape);
    f[2] = -(f[3] = top);
    f[4] = .5f; // the game's 30 is made for a camera 600 away, a worm is only 8 high
}

// How far ahead the eye can go from (x, y) before it would be in the land. side: -1..1, how much of "ahead" goes along the map.
template <class Solid> float room_ahead(Solid solid, float x, float y, float side, float want) {
    const float gap = 1.5f; // from the eye to the land, so the near plane does not cut into it
    for (float d = 0; d <= want + gap; d += .25f) if (solid(x + side * d, y)) return d > gap ? d - gap : 0;
    return want;
}

struct View {
    float x = 0, y = 0, yaw = 0, pitch = 0;

    // The game moves worms 30 times a second and turns them at once: glide after them. dt < 0 = first frame.
    void follow(float to_x, float to_y, float to_yaw, float to_pitch, float dt) {
        const bool jump = dt < 0 || fabsf(to_x - x) + fabsf(to_y - y) > 60; // teleported
        const float move = jump ? 1 : 1 - expf(-dt * 25), turn = dt < 0 ? 1 : 1 - expf(-dt * 14);
        x += (to_x - x) * move; y += (to_y - y) * move;
        yaw += (to_yaw - yaw) * turn; pitch += (to_pitch - pitch) * turn;
    }

    // up: of the eyes above the worm's middle. ahead: far enough that the camera is not inside the worm.
    void eye(float up, float ahead, float out[3], float target[3]) const {
        out[0] = x + cosf(yaw) * ahead; out[1] = y + up; out[2] = sinf(yaw) * ahead;
        target[0] = out[0] + cosf(pitch) * cosf(yaw) * 100;
        target[1] = out[1] + sinf(pitch) * 100;
        target[2] = out[2] + cosf(pitch) * sinf(yaw) * 100;
    }

    // Corners of a rectangle that fills the picture, `away` in front of the eye: left bottom, left top, right bottom, right top.
    void screen(const float eye[3], const float* frustum, float away, float out[12]) const {
        const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
        const float ahead[3] = {cp * cy, sp, cp * sy}, right[3] = {-sy, 0, cy}, up[3] = {-cy * sp, cp, -sy * sp};
        for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++)
            out[i * 3 + k] = eye[k] + away * (ahead[k] + 1.1f * (right[k] * frustum[i >> 1] + up[k] * frustum[2 + (i & 1)])); // 1.1: a little over the edge
    }
};
