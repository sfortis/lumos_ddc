#ifndef AUTOLEVEL_H
#define AUTOLEVEL_H

#include "ambient.h"

/* Auto brightness for each monitor (issue #6).
 *
 * The master curve gives the All Monitors level for the light, and a monitor
 * follows it through its range. A monitor the user set by itself while auto
 * brightness owned the level gets its own curve instead: its own level for
 * each light it was set at. Monitors do not scale linearly against each
 * other (34% of one panel is not 34% of another), so one curve and a range
 * could only match them at two light levels.
 *
 * Win32-free and unit-tested in test_autolevel.c. */

/* The monitor's own curve, started from the master curve mapped through the
   monitor's range, so the light levels it has not been set at keep what the
   master curve gives. An empty master curve stands for the default curve. */
void AutoLevel_Seed(const AmbientCurve *master, int lo, int hi, AmbientCurve *out);

/* The monitor's level for this light: its own curve when it has one (own
   not NULL and not empty), otherwise the master level through its range. */
int AutoLevel_Target(const AmbientCurve *own, int masterLevel, int lo, int hi, double lux);

/* All Monitors moved from 'from' to 'to'. A monitor with its own curve moves
   by the distance the move makes on its range, from where it is, so the
   difference the user set between monitors is kept. Clamped to 0-100. */
int AutoLevel_Shift(int level, int from, int to, int lo, int hi);

/* A fade moves several levels at once in steps of at most 1, and all of them
   arrive together: the largest distance sets the number of steps. Item 0 is
   the All Monitors level, items 1.. the monitors. */
#define AUTOFADE_MAX 32

typedef struct {
    int count;
    int steps;   /* the largest distance; 0 when nothing moves */
    int t;       /* steps taken, 0..steps */
    int from[AUTOFADE_MAX];
    int to[AUTOFADE_MAX];
} AutoFade;

/* Start a fade of count items (at most AUTOFADE_MAX) from from[] to to[]. */
void AutoFade_Start(AutoFade *f, int count, const int *from, const int *to);

/* TRUE (nonzero) once every item is at its target. */
int AutoFade_Done(const AutoFade *f);

/* Take one step. Returns nonzero while the fade had a step left. */
int AutoFade_Next(AutoFade *f);

/* Item i's level at the current step. */
int AutoFade_Level(const AutoFade *f, int i);

#endif /* AUTOLEVEL_H */
