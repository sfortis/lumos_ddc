#include "autolevel.h"
#include "brightmap.h"
#include <stdlib.h>

static int Clamp100(int v)
{
    return v < 0 ? 0 : (v > 100 ? 100 : v);
}

void AutoLevel_Seed(const AmbientCurve *master, int lo, int hi, AmbientCurve *out)
{
    AmbientCurve def;
    if (master->count == 0) {
        Ambient_DefaultCurve(&def);
        master = &def;
    }
    /* BrightMap_Level never goes down as the master goes up, so the copy
       stays a valid curve. */
    out->count = master->count;
    for (int i = 0; i < master->count; i++) {
        out->points[i].lux = master->points[i].lux;
        out->points[i].level = BrightMap_Level(master->points[i].level, lo, hi);
    }
}

int AutoLevel_Target(const AmbientCurve *own, int masterLevel, int lo, int hi, double lux)
{
    if (own && own->count > 0)
        return Ambient_LevelFor(own, lux);
    return BrightMap_Level(masterLevel, lo, hi);
}

int AutoLevel_Shift(int level, int from, int to, int lo, int hi)
{
    return Clamp100(level + BrightMap_Level(to, lo, hi) - BrightMap_Level(from, lo, hi));
}

void AutoFade_Start(AutoFade *f, int count, const int *from, const int *to)
{
    if (count < 0) count = 0;
    if (count > AUTOFADE_MAX) count = AUTOFADE_MAX;
    f->count = count;
    f->steps = 0;
    f->t = 0;
    for (int i = 0; i < count; i++) {
        f->from[i] = Clamp100(from[i]);
        f->to[i] = Clamp100(to[i]);
        int d = abs(f->to[i] - f->from[i]);
        if (d > f->steps)
            f->steps = d;
    }
}

int AutoFade_Done(const AutoFade *f)
{
    return f->t >= f->steps;
}

int AutoFade_Next(AutoFade *f)
{
    if (AutoFade_Done(f))
        return 0;
    f->t++;
    return 1;
}

int AutoFade_Level(const AutoFade *f, int i)
{
    if (i < 0 || i >= f->count)
        return 0;
    if (f->steps == 0 || f->t >= f->steps)
        return f->to[i];
    int d = f->to[i] - f->from[i];
    /* Rounded to the nearest level, the same way in both directions. */
    int num = d * f->t;
    int half = f->steps / 2;
    return f->from[i] + (num >= 0 ? (num + half) / f->steps : -((-num + half) / f->steps));
}
