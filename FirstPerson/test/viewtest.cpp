// Checks the first person camera's maths (run by build.bat).
#include <cstdio>
#include "../view.h"

static int s_bad;
static void near_to(const char* what, float got, float want) {
    if (fabsf(got - want) < 1e-3f) return;
    printf("viewtest: %s is %g, not %g\n", what, got, want);
    s_bad++;
}

int main() {
    near_to("aim up right", aim_pitch(1, 1), kPi / 4);
    near_to("aim up left", aim_pitch(-1, 1), kPi / 4);
    near_to("aim straight down", aim_pitch(0, -1), -1.45f);
    near_to("no aim", aim_pitch(0, 0), 0);

    float f[7] = {-.466f, .466f, -.262f, .262f, 30, 14000, 0};
    first_person_lens(f, 90);
    near_to("top", f[3], 1);
    near_to("bottom", f[2], -1);
    near_to("width", f[1], .466f / .262f);
    near_to("far", f[5], 14000);

    View v;
    float eye[3], target[3];
    v.follow(500, 300, kPi, kPi / 6, -1); // first frame: there at once, looking left and up
    v.eye(2, 7, eye, target);
    near_to("eye x", eye[0], 493);
    near_to("eye y", eye[1], 302);
    near_to("looks left", target[0] - eye[0], -100 * cosf(kPi / 6));
    near_to("looks up", target[1] - eye[1], 50);
    near_to("not sideways", target[2] - eye[2], 0);

    const float wide[4] = {-2, 2, -1, 1}; // the picture's rectangle: in the middle of the view, its left on the left
    float c[12], mid[3];
    v.screen(eye, wide, 100, c);
    for (int k = 0; k < 3; k++) mid[k] = (c[k] + c[9 + k]) / 2;
    near_to("picture ahead x", mid[0], target[0]);
    near_to("picture ahead y", mid[1], target[1]);
    near_to("picture ahead z", mid[2], target[2]);
    near_to("picture width", c[8] - c[2], -440); // looking left, right is away from the normal camera
    near_to("picture height", sqrtf((c[3] - c[0]) * (c[3] - c[0]) + (c[4] - c[1]) * (c[4] - c[1])), 220);
    if (c[4] <= c[1]) { puts("viewtest: picture upside down"); s_bad++; }

    v.follow(501, 300, 0, 0, .033f); // one step: on the way, not there
    if (!(v.x > 500 && v.x < 501 && v.yaw > 0 && v.yaw < kPi)) { puts("viewtest: does not glide"); s_bad++; }
    v.follow(900, 100, 0, 0, .033f);
    near_to("teleport x", v.x, 900);
    near_to("teleport y", v.y, 100);

    auto wall = [](float x, float) { return x >= 510; };
    near_to("free", room_ahead(wall, 500, 0, 1, 7), 7);
    near_to("away from the wall", room_ahead(wall, 509, 0, -1, 7), 7);
    near_to("before the wall", room_ahead(wall, 505, 0, 1, 7), 3.5f);
    near_to("at the wall", room_ahead(wall, 509, 0, 1, 7), 0);
    if (!s_bad) puts("viewtest: ok");
    return s_bad != 0;
}
