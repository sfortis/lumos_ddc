#include "ambient.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const AmbientPoint kDefaultPoints[] = {
    { 0, 20 }, { 10, 40 }, { 100, 70 }, { 1000, 100 }
};

static double LogLux(double lux)
{
    return log10((lux < 0 ? 0 : lux) + AMBIENT_LUX_OFFSET);
}

/* Lux beyond this is no room light (direct sunlight is about 100 000). */
#define AMBIENT_LUX_MAX 1e6

static double ClampLux(double lux)
{
    if (!(lux >= 0)) return 0;   /* also NaN */
    return lux > AMBIENT_LUX_MAX ? AMBIENT_LUX_MAX : lux;
}

static int ClampLevel(int v)
{
    return v < 0 ? 0 : (v > 100 ? 100 : v);
}

void Ambient_DefaultCurve(AmbientCurve *c)
{
    c->count = (int)(sizeof(kDefaultPoints) / sizeof(kDefaultPoints[0]));
    memcpy(c->points, kDefaultPoints, sizeof(kDefaultPoints));
}

int Ambient_LevelFor(const AmbientCurve *c, double lux)
{
    AmbientCurve def;
    if (c->count == 0) {
        Ambient_DefaultCurve(&def);
        c = &def;
    }
    const AmbientPoint *p = c->points;
    int n = c->count;
    if (lux <= p[0].lux)
        return p[0].level;
    if (lux >= p[n - 1].lux)
        return p[n - 1].level;
    double x = LogLux(lux);
    for (int i = 1; i < n; i++) {
        if (lux <= p[i].lux) {
            double x0 = LogLux(p[i - 1].lux), x1 = LogLux(p[i].lux);
            double t = (x1 > x0) ? (x - x0) / (x1 - x0) : 1.0;
            double v = p[i - 1].level + t * (p[i].level - p[i - 1].level);
            return ClampLevel((int)floor(v + 0.5));
        }
    }
    return p[n - 1].level;
}

static void RemoveAt(AmbientCurve *c, int i)
{
    memmove(&c->points[i], &c->points[i + 1], (size_t)(c->count - i - 1) * sizeof(AmbientPoint));
    c->count--;
}

/* Insert keeping the points sorted by lux. The caller makes room. */
static void InsertSorted(AmbientCurve *c, double lux, int level)
{
    int i = c->count;
    while (i > 0 && c->points[i - 1].lux > lux) {
        c->points[i] = c->points[i - 1];
        i--;
    }
    c->points[i].lux = lux;
    c->points[i].level = level;
    c->count++;
}

void Ambient_Learn(AmbientCurve *c, double lux, int level)
{
    lux = ClampLux(lux);   /* the same range Ambient_Parse reads back */
    level = ClampLevel(level);
    if (c->count == 0)
        Ambient_DefaultCurve(c);

    double x = LogLux(lux);
    for (int i = c->count - 1; i >= 0; i--) {
        const AmbientPoint *p = &c->points[i];
        int sameLight = fabs(LogLux(p->lux) - x) < AMBIENT_SAME_LIGHT;
        int contradicts = (p->lux < lux && p->level > level) || (p->lux > lux && p->level < level);
        if (sameLight || contradicts)
            RemoveAt(c, i);
    }
    if (c->count >= AMBIENT_MAX_POINTS) {
        int nearest = 0;
        double best = 1e9;
        for (int i = 0; i < c->count; i++) {
            double d = fabs(LogLux(c->points[i].lux) - x);
            if (d < best) { best = d; nearest = i; }
        }
        RemoveAt(c, nearest);
    }
    InsertSorted(c, lux, level);
}

int Ambient_Parse(const char *text, AmbientCurve *c)
{
    c->count = 0;
    const char *s = text;
    while (s && *s) {
        char *end;
        double lux = strtod(s, &end);
        if (end == s || *end != ':')
            break;
        s = end + 1;
        long level = strtol(s, &end, 10);
        if (end == s)
            break;
        s = end;
        /* Learn applies the same rules a manual change would, so a hand-edited
           line that contradicts itself still ends up as a rising curve. */
        if (lux >= 0 && lux <= 1e6 && level >= 0 && level <= 100) {
            if (c->count == 0) {
                c->points[0].lux = lux;
                c->points[0].level = (int)level;
                c->count = 1;
            } else {
                Ambient_Learn(c, lux, (int)level);
            }
        }
        if (*s == ',')
            s++;
        else
            break;
    }
    return c->count;
}

int Ambient_Format(const AmbientCurve *c, char *out, int cap)
{
    int len = 0;
    if (cap <= 0) return -1;
    out[0] = '\0';
    for (int i = 0; i < c->count; i++) {
        int n = snprintf(out + len, (size_t)(cap - len), "%s%g:%d",
                         i ? "," : "", c->points[i].lux, c->points[i].level);
        if (n < 0 || n >= cap - len)
            return -1;
        len += n;
    }
    return len;
}

static double FromLog(double x)
{
    double lux = pow(10.0, x) - AMBIENT_LUX_OFFSET;
    return lux < 0 ? 0 : lux;
}

double Ambient_LatestLux(const AmbientFilter *f)
{
    if (!f->primed)
        return 0;
    if (f->pending)
        return FromLog(f->pendingLog);
    return FromLog(f->steady > 0 ? f->steadyLog : f->logLux);
}

double Ambient_Smooth(AmbientFilter *f, double lux)
{
    double x = LogLux(ClampLux(lux));
    if (!f->primed) {
        f->primed = 1;
        f->logLux = x;
        f->pending = 0;
        f->steady = 0;
    } else {
        double d = x - f->logLux;
        /* A large change must be large on the log scale and in lux: 0 to 8 lx
           is 0.255 on the scale, but it is the noise of a dark room. */
        int large = fabs(d) >= AMBIENT_STEP &&
                    fabs(ClampLux(lux) - FromLog(f->logLux)) >= AMBIENT_MIN_JUMP_LUX;
        if (!large && fabs(d) >= AMBIENT_STEP) {
            /* Large on the log scale but only a few lux: the dark-room noise,
               or a real change in a dim room (1 to 12 lx). The noise does not
               repeat; a real change does, so readings that agree are taken
               after AMBIENT_STEADY of them. Until then the value is held. */
            f->pending = 0;
            if (f->steady > 0 && (f->steadyLog - f->logLux) * d > 0 &&
                fabs(x - f->steadyLog) < AMBIENT_STEP / 2) {
                f->steady++;
            } else {
                f->steady = 1;
                f->steadyLog = x;
            }
            if (f->steady >= AMBIENT_STEADY) {
                f->logLux = x;
                f->steady = 0;
            }
        } else if (!large) {
            f->pending = 0;
            f->steady = 0;
            f->logLux += AMBIENT_SLOW * d;
        } else if (f->pending && (f->pendingLog - f->logLux) * d > 0 &&
                   fabs(x - f->pendingLog) < AMBIENT_STEP / 2) {
            /* Confirmed: a second reading close to the first. The newer one
               wins. A first reading caught halfway through a lamp's ramp (the
               FP2 reports 16, 50, 77 lx a second apart) is not close to the
               final one; it is held again below and confirmed by the next. */
            f->logLux = x;
            f->pending = 0;
            f->steady = 0;
        } else {
            f->pending = 1;                         /* hold until the next reading */
            f->pendingLog = x;
            f->steady = 0;
        }
    }
    return FromLog(f->logLux);
}

void Ambient_GateReset(AmbientGate *g)
{
    g->lastApplied = -1;
    g->direction = 0;
    g->count = 0;
}

static int Accept(AmbientGate *g, int target)
{
    g->lastApplied = target;
    g->direction = 0;
    g->count = 0;
    return 1;
}

int Ambient_Decide(AmbientGate *g, int target)
{
    if (g->lastApplied < 0)
        return Accept(g, target);
    int diff = target - g->lastApplied;
    int dist = abs(diff);
    if (dist >= AMBIENT_BIG)
        return Accept(g, target);
    /* The ends count at any distance, or 100 would never be reached from 98. */
    int enough = dist >= AMBIENT_HYSTERESIS || (dist > 0 && (target == 0 || target == 100));
    if (!enough) {
        g->direction = 0;
        g->count = 0;
        return 0;
    }
    int dir = diff > 0 ? 1 : -1;
    if (dir == g->direction) {
        g->count++;
    } else {
        g->direction = dir;
        g->count = 1;
    }
    return g->count >= AMBIENT_PERSIST ? Accept(g, target) : 0;
}
