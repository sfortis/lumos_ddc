#ifndef PRESETS_H
#define PRESETS_H

#include <windows.h>
#include "monitor.h"
#include "schedule.h"
#include "hotkey.h"
#include "hass.h"
#include "ambient.h"

#define MAX_PRESETS 10

/* Range entries outlive the monitors they belong to (a dock at work, a TV at
   home), so the table holds more names than can be connected at once. */
#define MAX_RANGES  32
#define MAX_PRESET_NAME 64

/* A monitor's key in config.ini: its name, plus " #2" for a second monitor
   with the same name (see Settings_MonitorKey). */
#define MONITOR_KEY_MAX 136

/* Monitors auto brightness can be limited to (issue #8). */
#define MAX_AUTO_MONITORS 16

/* What the mouse wheel over the tray icon changes (issue #7). */
typedef enum { WHEEL_ALL = 0, WHEEL_OFF, WHEEL_MONITOR } WheelMode;

typedef struct {
    WCHAR name[MAX_PRESET_NAME];
    DWORD brightness; /* 0-100 */
} Preset;

typedef struct {
    WCHAR iniPath[MAX_PATH];
    Preset presets[MAX_PRESETS];
    int    presetCount;
    int    step;       /* brightness step for hotkeys and mouse wheel (default 5) */
    BOOL   autostart;
    WheelMode wheelMode;                      /* [Settings] TrayWheel */
    WCHAR  wheelMonitor[MONITOR_KEY_MAX];     /* [Settings] TrayWheelMonitor, for WHEEL_MONITOR */
    /* Per-monitor ranges from [Ranges], keyed by monitor name (a second
       monitor with the same name gets " #2", and so on). rangeNewLo/Hi is the
       range a monitor without an entry starts with. */
    int    rangeCount;
    WCHAR  rangeNames[MAX_RANGES][MONITOR_KEY_MAX];
    int    rangeLo[MAX_RANGES];
    int    rangeHi[MAX_RANGES];
    int    rangeNewLo, rangeNewHi;
    SchedulePoint schedule[MAX_SCHEDULE];
    int           scheduleCount;
    BOOL          scheduleEnabled;
    BOOL          idleDimEnabled;
    int           idleDimPercent;   /* level held while the session is idle (0-100) */
    int           idleDimMinutes;   /* idle time before dimming */
    BOOL          restoreWindows;   /* put windows back after a display dropped (winpos.c) */
    Hotkey        hotkeys[HOTKEY_COUNT];   /* indexed by HOTKEY_BRIGHTEN etc. */
    /* Home Assistant auto brightness, from [HomeAssistant]. The token is in
       clear only in memory; config.ini holds it encrypted (secret.c). An empty
       haCurve means the default curve. */
    WCHAR         haUrl[HASS_URL_MAX];
    char          haToken[HASS_TOKEN_MAX];
    WCHAR         haSensor[HASS_ENTITY_MAX];   /* entity_id, empty for none */
    WCHAR         haSensorLabel[200];          /* "Living Room: FP2 Light Level", for display */
    BOOL          haAutoEnabled;
    /* Auto brightness works only while one of these monitors is connected; an
       empty list means always. From [AutoMonitors] ("EDID id=name"), so a
       laptop away from the room of the light sensor is left alone (issue #8).
       The name is for display only. */
    int           autoMonCount;
    WCHAR         autoMonIds[MAX_AUTO_MONITORS][EDID_ID_MAX];
    WCHAR         autoMonNames[MAX_AUTO_MONITORS][MONITOR_KEY_MAX];
    AmbientCurve  haCurve;
    /* Curves of monitors the user set by themselves under auto brightness,
       from [AutoCurves] ("Name=lux:level,..."), keyed like the ranges and
       kept for monitors that are not connected (issue #6, autolevel.h). */
    int           monCurveCount;
    WCHAR         monCurveNames[MAX_RANGES][MONITOR_KEY_MAX];
    AmbientCurve  monCurves[MAX_RANGES];
} Settings;

/* Initialize settings path and load from INI */
void Settings_Init(Settings *s);

/* Load presets and settings from INI file */
void Settings_Load(Settings *s);

/* Save current settings to INI file */
void Settings_Save(Settings *s);

/* Create default INI if it doesn't exist */
void Settings_CreateDefaults(Settings *s);

/* Toggle autostart registry entry */
void Settings_SetAutostart(BOOL enable);
BOOL Settings_GetAutostart(void);

/* Give every monitor its saved range (matched by name). A monitor without one
   gets the full range and an entry, so the Settings window can list it. */
void Settings_ApplyRanges(Settings *s, MonitorList *ml);

/* Copy the monitors' ranges into the settings for saving. Entries of monitors
   that are not connected are kept. */
void Settings_StoreRanges(Settings *s, const MonitorList *ml);

/* The config.ini key of monitor i: its name, plus " #2", " #3" for further
   monitors with the same name. */
void Settings_MonitorKey(const MonitorList *ml, int i, WCHAR *key, int cch);

/* The index of the monitor whose key is *key, or -1 when none is connected. */
int Settings_FindMonitor(const MonitorList *ml, const WCHAR *key);

/* The own auto brightness curve of monitor i, or NULL when it has none. With
   create, a monitor without one gets an empty entry (count 0) to fill; NULL
   then means the table is full. */
AmbientCurve *Settings_MonitorCurve(Settings *s, const MonitorList *ml, int i, BOOL create);

/* TRUE when auto brightness may work with these monitors: no monitor was
   chosen for it, or at least one of the chosen ones is connected. A monitor
   that does not answer still counts, since it is there. */
BOOL Settings_AutoMonitorPresent(const Settings *s, const MonitorList *ml);

/* Learned points of the master curve and of every monitor curve, as the
   Settings window shows them. */
int Settings_LearnedPoints(const Settings *s);

/* TRUE when monitor i of *ml has a saved range, which only a monitor that
   answered once gets: it is worth waiting for when it does not answer now. */
BOOL Settings_KnownMonitor(const Settings *s, const MonitorList *ml, int i);

#endif /* PRESETS_H */
