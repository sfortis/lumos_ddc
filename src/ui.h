#ifndef UI_H
#define UI_H

#include <windows.h>
#include "monitor.h"
#include "presets.h"

/* Dark theme colors (0xRRGGBB): neutral greys with a light orange accent.
   Every window takes its colors from here, the Home Assistant window too. */
#define CLR_BG          0x1F1F1F   /* #1f1f1f */
#define CLR_TEXT        0xE6E6E6   /* #e6e6e6 */
#define CLR_ACCENT      0xFFB86C   /* #ffb86c */
#define CLR_TRACK       0x3A3A3A   /* #3a3a3a */
#define CLR_SURFACE     0x2B2B2B   /* #2b2b2b */
#define CLR_SUBTEXT     0xA0A0A0   /* #a0a0a0 */
#define CLR_ERROR       0xFF6B6B   /* #ff6b6b, a hotkey that could not be used */

/* Popup dimensions */
#define POPUP_WIDTH     320
#define POPUP_ROW_H     72
#define POPUP_PADDING   16
#define POPUP_CORNER    12

#define SLIDER_TRACK_H  6
#define SLIDER_THUMB_R  8

/* Initialize and register popup window class */
BOOL UI_Init(HINSTANCE hInst);

/* Shutdown UI subsystem */
void UI_Shutdown(void);

/* Create the popup window (hidden initially) */
HWND UI_CreatePopup(HINSTANCE hInst, MonitorList *ml);

/* Show the popup. anchor is the screen point to place it at (NULL = the
   cursor). fromKeyboard draws the focus ring from the start, the way Windows
   shows focus cues only once the keyboard is in use. */
void UI_ShowPopup(HWND hwnd, MonitorList *ml, const POINT *anchor, BOOL fromKeyboard);

/* Hide popup */
void UI_HidePopup(HWND hwnd);

/* Toggle popup visibility */
void UI_TogglePopup(HWND hwnd, MonitorList *ml);

/* Check if popup is visible */
BOOL UI_IsPopupVisible(HWND hwnd);

/* Refresh popup visuals (call after brightness changes) */
void UI_RefreshPopup(HWND hwnd, MonitorList *ml);

/* Auto brightness panel at the bottom of the popup. lumos.c publishes the
   state; the popup only draws it. */
typedef enum {
    AUTO_INFO_HIDDEN = 0,   /* no light sensor chosen: no panel */
    AUTO_INFO_OFF,          /* a sensor is chosen, auto brightness is off */
    AUTO_INFO_CONNECTING,   /* on, no reading yet */
    AUTO_INFO_ACTIVE,       /* on, following the sensor */
    AUTO_INFO_NO_READING,   /* on, the sensor reports "unavailable" */
    AUTO_INFO_OFFLINE,      /* on, Home Assistant does not answer: the schedule rules */
    AUTO_INFO_PAUSED        /* on, paused: no monitor chosen for it is connected */
} AutoInfoState;

typedef struct {
    AutoInfoState state;
    WCHAR        place[64];   /* the sensor's area, or its name when it has none */
    WCHAR        waitFor[64]; /* AUTO_INFO_PAUSED: the monitor it waits for */
    double       lux;         /* smoothed reading, valid when hasLux */
    BOOL         hasLux;
    BOOL         adjusting;   /* a change in the light is seen, the level follows shortly */
    int          level;       /* All Monitors level now, -1 when unknown */
    AmbientCurve curve;       /* a copy; count 0 means the default curve */
} AutoInfo;

/* Store the panel state and redraw the popup if it is open. */
void UI_SetAutoInfo(HWND hwndPopup, const AutoInfo *info);

/* Show brief OSD overlay on a monitor. announce also speaks the level to a
   screen reader; pass FALSE while the popup is open, since its focused slider
   already reports the change. */
void UI_ShowOSD(HINSTANCE hInst, HMONITOR hMon, int percent, BOOL announce);

/* Called when the -/+ buttons of a monitor change its range (the level at
   All Monitors 100%), with the popup's All Monitors level. */
typedef void (*RangeChangeCallback)(int masterLevel);
void UI_SetRangeChangeCallback(RangeChangeCallback cb);

/* Called when the user manually changes brightness via the popup slider,
   so the schedule can suspend itself. masterLevel is the All Monitors level
   that was set, or -1 when the slider of a single monitor moved; then
   monitorIndex is that monitor, otherwise -1. */
typedef void (*ManualChangeCallback)(int masterLevel, int monitorIndex);
void UI_SetManualChangeCallback(ManualChangeCallback cb);

/* Writes an All Monitors level to the monitors. Without it the popup maps
   the level through each range (Monitor_SetAllBrightness); with auto
   brightness a monitor with its own curve moves differently. */
typedef BOOL (*MasterApply)(int masterLevel);
void UI_SetMasterApply(MasterApply apply);

/* Where the All Monitors slider gets its level. Without it the popup reads
   the level back from the monitors. */
typedef int (*MasterLevelSource)(void);
void UI_SetMasterLevelSource(MasterLevelSource source);

/* Context menu dimensions */
#define CTXMENU_WIDTH   220
#define CTXMENU_ITEM_H  32
#define CTXMENU_SEP_H   9
#define CTXMENU_CORNER  8
#define CTXMENU_PAD     6

/* Show custom dark context menu at anchor (NULL = the cursor). fromKeyboard
   puts the highlight on the first item. */
void UI_ShowContextMenu(HWND hwndOwner, Settings *s, const POINT *anchor, BOOL fromKeyboard);

/* Editor window dimensions */
#define SCHED_WIDTH     300
#define SCHED_ROW_H     34
#define SCHED_HEADER_H  40
#define SCHED_FOOTER_H  44
#define SCHED_CORNER    12

/* Show the schedule editor. On Save it updates s->schedule/scheduleCount and
   posts WM_COMMAND(IDM_SCHEDULE_SAVED) to hwndOwner. */
void UI_ShowScheduleEditor(HWND hwndOwner, Settings *s);

/* Settings window dimensions */
#define SET_WIDTH       320
#define SET_HEADER_H    40
#define SET_SECTION_H   26
#define SET_ROW_H       32
#define SET_FOOTER_H    48
#define SET_CORNER      12

/* Show the settings window. On Save it writes the edited values into *s and
   posts WM_COMMAND(IDM_SETTINGS_SAVED) to hwndOwner. */
void UI_ShowSettings(HWND hwndOwner, Settings *s, const MonitorList *monitors);

/* Home Assistant window: URL, token and the illuminance sensor list. Save
   writes the URL, the token and the chosen sensor into *s and posts
   WM_COMMAND(IDM_HASS_SAVED) to notify. */
void UI_ShowHomeAssistant(HWND hwndOwner, Settings *s, HWND notify);

/* For the message loop: Tab, Enter and Esc in the Home Assistant window. */
BOOL UI_HassDialogMessage(MSG *msg);

/* The Home Assistant window, or NULL when it is closed. */
HWND UI_HassWindow(void);

/* The settings window cannot register hotkeys itself, because the owner window
   holds them. apply tries a full set and returns -1 when every hotkey was
   registered, or the HOTKEY_* action that failed (the previous set is then
   restored). suspend releases the hotkeys while the user is pressing a new
   combination, which would otherwise fire the old action instead. */
typedef struct {
    int  (*apply)(const Hotkey *hotkeys);
    void (*suspend)(BOOL suspended);
    int  (*firstFailed)(void);   /* configured but not registered at startup, or -1 */
} HotkeyHost;
void UI_SetHotkeyHost(const HotkeyHost *host);

/* About window dimensions */
#define ABOUT_WIDTH     300
#define ABOUT_HEIGHT    182
#define ABOUT_CORNER    12

/* Show the custom dark About window (version, author, clickable repo link). */
void UI_ShowAbout(HWND hwndOwner);

#endif /* UI_H */
