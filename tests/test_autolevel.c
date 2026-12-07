#include "autolevel.h"
#include "brightmap.h"
#include <stdio.h>
#include <stdlib.h>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); failures++; } } while (0)

int main(void)
{
    char msg[128];

    /* Seed: the master curve through the range, same light levels */
    AmbientCurve master = { { { 10, 40 }, { 100, 70 }, { 1000, 100 } }, 3 }, own;
    AutoLevel_Seed(&master, 0, 60, &own);
    CHECK(own.count == 3, "seed keeps every point");
    CHECK(own.points[0].lux == 10 && own.points[0].level == 24, "seed 10 lx through 0-60");
    CHECK(own.points[2].level == 60, "seed top through 0-60");
    /* An empty master curve stands for the default curve */
    AmbientCurve empty = { { { 0, 0 } }, 0 }, def;
    Ambient_DefaultCurve(&def);
    AutoLevel_Seed(&empty, 0, 100, &own);
    CHECK(own.count == def.count, "seed from the default curve");
    for (int lux = 0; lux <= 2000; lux += 50) {
        snprintf(msg, sizeof(msg), "seed matches the master at %d lx", lux);
        AutoLevel_Seed(&master, 30, 90, &own);
        CHECK(Ambient_LevelFor(&own, lux) - BrightMap_Level(Ambient_LevelFor(&master, lux), 30, 90) <= 1 &&
              BrightMap_Level(Ambient_LevelFor(&master, lux), 30, 90) - Ambient_LevelFor(&own, lux) <= 1, msg);
    }

    /* Target: own curve when it has points, the range otherwise */
    AutoLevel_Seed(&master, 0, 100, &own);
    Ambient_Learn(&own, 10, 15);
    CHECK(AutoLevel_Target(&own, 40, 0, 100, 10) == 15, "own curve wins");
    CHECK(AutoLevel_Target(NULL, 40, 0, 60, 10) == 24, "no own curve: range");
    CHECK(AutoLevel_Target(&empty, 40, 0, 60, 10) == 24, "empty own curve: range");

    /* Shift keeps the difference and scales with the range */
    CHECK(AutoLevel_Shift(20, 50, 60, 0, 100) == 30, "shift up by 10 on 0-100");
    CHECK(AutoLevel_Shift(20, 50, 60, 0, 50) == 25, "shift up by 10 on 0-50");
    CHECK(AutoLevel_Shift(95, 50, 80, 0, 100) == 100, "shift clamps at 100");
    CHECK(AutoLevel_Shift(3, 50, 20, 0, 100) == 0, "shift clamps at 0");
    CHECK(AutoLevel_Shift(42, 50, 50, 0, 100) == 42, "no move, no shift");

    /* Fade: every item arrives on the last step, steps of at most 1 */
    int from[3] = { 85, 20, 60 }, to[3] = { 40, 10, 60 };
    AutoFade f;
    AutoFade_Start(&f, 3, from, to);
    CHECK(f.steps == 45, "steps = largest distance");
    int prev[3] = { 85, 20, 60 }, ok = 1, n = 0;
    while (AutoFade_Next(&f)) {
        n++;
        for (int i = 0; i < 3; i++) {
            int v = AutoFade_Level(&f, i);
            if (abs(v - prev[i]) > 1) ok = 0;
            if ((to[i] < from[i] && v > prev[i]) || (to[i] > from[i] && v < prev[i])) ok = 0;
            prev[i] = v;
        }
    }
    CHECK(ok, "fade moves at most 1 per step, never backwards");
    CHECK(n == 45 && AutoFade_Done(&f), "fade takes 45 steps");
    CHECK(prev[0] == 40 && prev[1] == 10 && prev[2] == 60, "fade ends at the targets");
    /* Upwards as well */
    int up0[2] = { 10, 30 }, up1[2] = { 13, 90 };
    AutoFade_Start(&f, 2, up0, up1);
    AutoFade_Next(&f);
    CHECK(AutoFade_Level(&f, 1) == 31 && AutoFade_Level(&f, 0) == 10, "first step up");
    while (AutoFade_Next(&f)) {}
    CHECK(AutoFade_Level(&f, 0) == 13 && AutoFade_Level(&f, 1) == 90, "fade up ends at the targets");
    /* Nothing to move */
    AutoFade_Start(&f, 2, up1, up1);
    CHECK(AutoFade_Done(&f) && !AutoFade_Next(&f), "no distance: done at once");

    if (failures == 0) printf("test_autolevel: all passed\n");
    return failures ? 1 : 0;
}
