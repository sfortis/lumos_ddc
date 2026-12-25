#include "presets.h"
#include "brightmap.h"
#include "secret.h"
#include <shlobj.h>
#include <stdio.h>

#define REG_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define APP_NAME    L"Lumos"

/* INI key per hotkey action, in HOTKEY_* order. */
static const WCHAR *const kHotkeyKeys[HOTKEY_COUNT] = {
    L"HotkeyBrighten", L"HotkeyDim", L"HotkeyPopup"
};

static void EnsureDirectory(const WCHAR *path)
{
    CreateDirectoryW(path, NULL);
}

void Settings_Init(Settings *s)
{
    WCHAR appData[MAX_PATH];

    memset(s, 0, sizeof(*s));
    s->step = 5;   /* brightness step for hotkeys and mouse wheel */
    s->autostart = FALSE;

    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, appData))) {
        wsprintfW(s->iniPath, L"%s\\" APP_NAME, appData);
        EnsureDirectory(s->iniPath);
        wsprintfW(s->iniPath, L"%s\\" APP_NAME L"\\config.ini", appData);
    } else {
        wcscpy(s->iniPath, L".\\config.ini");
    }

    /* If file doesn't exist, create defaults */
    if (GetFileAttributesW(s->iniPath) == INVALID_FILE_ATTRIBUTES)
        Settings_CreateDefaults(s);

    Settings_Load(s);
}

void Settings_CreateDefaults(Settings *s)
{
    WritePrivateProfileStringW(L"Presets", L"Night", L"30", s->iniPath);
    WritePrivateProfileStringW(L"Presets", L"Day", L"80", s->iniPath);
    WritePrivateProfileStringW(L"Presets", L"Presentation", L"100", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"Step", L"5", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"Autostart", L"0", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"TrayWheel", L"All", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"IdleDimEnabled", L"0", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"IdleDimPercent", L"5", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"IdleDimMinutes", L"5", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"RestoreWindows", L"0", s->iniPath);

    /* Written out on a new install, so that a config.ini with no hotkey lines
       is recognizably older than 1.2 (see Settings_Load). */
    for (int i = 0; i < HOTKEY_COUNT; i++) {
        char text[HOTKEY_TEXT_MAX];
        WCHAR textW[HOTKEY_TEXT_MAX];
        Hotkey_Format(Hotkey_Default(i), text, HOTKEY_TEXT_MAX);
        int k = 0;
        for (; text[k]; k++) textW[k] = (WCHAR)(unsigned char)text[k];
        textW[k] = L'\0';
        WritePrivateProfileStringW(L"Settings", kHotkeyKeys[i], textW, s->iniPath);
    }
}

/* Parse "lo,hi". wcstol rather than swscanf, because a hand-edited number
   too large for an int is undefined behaviour in scanf. */
static BOOL ParseRange(const WCHAR *text, int *lo, int *hi)
{
    WCHAR *end;
    long a = wcstol(text, &end, 10);
    if (end == text || *end != L',')
        return FALSE;
    const WCHAR *second = end + 1;
    long b = wcstol(second, &end, 10);
    if (end == second || a < 0 || a > 100 || b < 0 || b > 100)
        return FALSE;
    *lo = (int)a;
    *hi = (int)b;
    return TRUE;
}

/* Read [Ranges] ("Name=lo,hi"). Without it, convert the [Deltas] offsets of
   older versions, so an upgrade keeps the monitors matched as they were. The
   result reaches the file on the next save. */
static void LoadRanges(Settings *s)
{
    WCHAR buf[4096], val[32];
    s->rangeCount = 0;
    s->rangeNewLo = 0;
    s->rangeNewHi = 100;
    DWORD len = GetPrivateProfileStringW(L"Ranges", NULL, L"", buf, 4096, s->iniPath);
    for (WCHAR *key = buf; len > 0 && *key && s->rangeCount < MAX_RANGES;
         key += wcslen(key) + 1) {
        int lo, hi;
        GetPrivateProfileStringW(L"Ranges", key, L"", val, 32, s->iniPath);
        if (!ParseRange(val, &lo, &hi))
            continue;
        BrightMap_Normalize(&lo, &hi);
        int i = s->rangeCount++;
        wcsncpy(s->rangeNames[i], key, MONITOR_KEY_MAX - 1);
        s->rangeNames[i][MONITOR_KEY_MAX - 1] = L'\0';
        s->rangeLo[i] = lo;
        s->rangeHi[i] = hi;
    }
    if (s->rangeCount > 0)
        return;

    /* The last slot is an implicit offset 0. Older versions wrote only the
       non-zero offsets, so a monitor missing from [Deltas] had offset 0 and
       must start from that range, not from 0-100. */
    int offsets[MAX_RANGES + 1], los[MAX_RANGES + 1], his[MAX_RANGES + 1];
    int n = 0;
    len = GetPrivateProfileStringW(L"Deltas", NULL, L"", buf, 4096, s->iniPath);
    for (WCHAR *key = buf; len > 0 && *key && n < MAX_RANGES; key += wcslen(key) + 1) {
        GetPrivateProfileStringW(L"Deltas", key, L"0", val, 32, s->iniPath);
        wcsncpy(s->rangeNames[n], key, MONITOR_KEY_MAX - 1);
        s->rangeNames[n][MONITOR_KEY_MAX - 1] = L'\0';
        offsets[n++] = (int)wcstol(val, NULL, 10);
    }
    if (n == 0)
        return;
    offsets[n] = 0;
    BrightMap_FromOffsets(offsets, n + 1, los, his);
    for (int i = 0; i < n; i++) {
        s->rangeLo[i] = los[i];
        s->rangeHi[i] = his[i];
    }
    s->rangeCount = n;
    s->rangeNewLo = los[n];
    s->rangeNewHi = his[n];
}

/* [HomeAssistant]: Url, Token (DPAPI, base64), Sensor, SensorLabel,
   AutoBrightness, Curve ("lux:level,..."). */
static void LoadHomeAssistant(Settings *s)
{
    static const WCHAR sec[] = L"HomeAssistant";
    WCHAR buf[2048];
    GetPrivateProfileStringW(sec, L"Url", L"", s->haUrl, HASS_URL_MAX, s->iniPath);
    GetPrivateProfileStringW(sec, L"Token", L"", buf, 2048, s->iniPath);
    if (!Secret_Unprotect(buf, s->haToken, HASS_TOKEN_MAX))
        s->haToken[0] = '\0';   /* from another account or machine: ask again */
    SecureZeroMemory(buf, sizeof(buf));
    GetPrivateProfileStringW(sec, L"Sensor", L"", s->haSensor, HASS_ENTITY_MAX, s->iniPath);
    GetPrivateProfileStringW(sec, L"SensorLabel", L"", s->haSensorLabel, 200, s->iniPath);
    s->haAutoEnabled = (BOOL)GetPrivateProfileIntW(sec, L"AutoBrightness", 0, s->iniPath);
    GetPrivateProfileStringW(sec, L"Curve", L"", buf, 256, s->iniPath);
    char curve[512];
    if (!WideCharToMultiByte(CP_UTF8, 0, buf, -1, curve, sizeof curve, NULL, NULL))
        curve[0] = '\0';   /* unreadable: the default curve */
    curve[sizeof curve - 1] = '\0';
    Ambient_Parse(curve, &s->haCurve);
}

static void SaveHomeAssistant(Settings *s)
{
    static const WCHAR sec[] = L"HomeAssistant";
    WCHAR buf[2048];
    WritePrivateProfileStringW(sec, L"Url", s->haUrl, s->iniPath);
    /* If encryption fails, an older token must not stay behind in the file
       looking saved: the token is cleared instead and asked for again. */
    if (!Secret_Protect(s->haToken, buf, 2048))
        buf[0] = L'\0';
    WritePrivateProfileStringW(sec, L"Token", buf, s->iniPath);
    WritePrivateProfileStringW(sec, L"Sensor", s->haSensor, s->iniPath);
    WritePrivateProfileStringW(sec, L"SensorLabel", s->haSensorLabel, s->iniPath);
    WritePrivateProfileStringW(sec, L"AutoBrightness", s->haAutoEnabled ? L"1" : L"0", s->iniPath);
    char curve[256];
    if (Ambient_Format(&s->haCurve, curve, sizeof curve) < 0)
        curve[0] = '\0';
    MultiByteToWideChar(CP_UTF8, 0, curve, -1, buf, 256);
    WritePrivateProfileStringW(sec, L"Curve", buf, s->iniPath);
}

/* [AutoCurves]: one line per monitor with its own curve, in the form of
   [HomeAssistant] Curve. An unreadable line is dropped. */
static void LoadMonitorCurves(Settings *s)
{
    WCHAR keys[4096], val[256];
    char curve[512];
    s->monCurveCount = 0;
    DWORD len = GetPrivateProfileStringW(L"AutoCurves", NULL, L"", keys, 4096, s->iniPath);
    for (WCHAR *key = keys; len > 0 && *key && s->monCurveCount < MAX_RANGES;
         key += wcslen(key) + 1) {
        GetPrivateProfileStringW(L"AutoCurves", key, L"", val, 256, s->iniPath);
        if (!WideCharToMultiByte(CP_UTF8, 0, val, -1, curve, sizeof curve, NULL, NULL))
            continue;
        curve[sizeof curve - 1] = '\0';
        int i = s->monCurveCount;
        if (Ambient_Parse(curve, &s->monCurves[i]) <= 0)
            continue;
        wcsncpy(s->monCurveNames[i], key, MONITOR_KEY_MAX - 1);
        s->monCurveNames[i][MONITOR_KEY_MAX - 1] = L'\0';
        s->monCurveCount++;
    }
}

static void SaveMonitorCurves(Settings *s)
{
    WCHAR val[256];
    char curve[256];
    WritePrivateProfileSectionW(L"AutoCurves", L"", s->iniPath);
    for (int i = 0; i < s->monCurveCount; i++) {
        if (s->monCurves[i].count == 0 ||
            Ambient_Format(&s->monCurves[i], curve, sizeof curve) < 0)
            continue;
        MultiByteToWideChar(CP_UTF8, 0, curve, -1, val, 256);
        WritePrivateProfileStringW(L"AutoCurves", s->monCurveNames[i], val, s->iniPath);
    }
}

/* [AutoMonitors]: one line per monitor auto brightness is limited to. */
static void LoadAutoMonitors(Settings *s)
{
    WCHAR keys[1024];
    s->autoMonCount = 0;
    DWORD len = GetPrivateProfileStringW(L"AutoMonitors", NULL, L"", keys, 1024, s->iniPath);
    for (WCHAR *key = keys; len > 0 && *key && s->autoMonCount < MAX_AUTO_MONITORS;
         key += wcslen(key) + 1) {
        if (wcslen(key) >= EDID_ID_MAX)
            continue;   /* not an id Lumos writes */
        int i = s->autoMonCount++;
        wcscpy(s->autoMonIds[i], key);
        GetPrivateProfileStringW(L"AutoMonitors", key, key, s->autoMonNames[i],
                                 MONITOR_KEY_MAX, s->iniPath);
    }
}

static void SaveAutoMonitors(const Settings *s)
{
    WritePrivateProfileSectionW(L"AutoMonitors", L"", s->iniPath);
    for (int i = 0; i < s->autoMonCount; i++)
        WritePrivateProfileStringW(L"AutoMonitors", s->autoMonIds[i], s->autoMonNames[i], s->iniPath);
}

BOOL Settings_AutoMonitorPresent(const Settings *s, const MonitorList *ml)
{
    if (s->autoMonCount == 0)
        return TRUE;
    for (int i = 0; i < ml->count; i++)
        for (int k = 0; k < s->autoMonCount; k++)
            if (ml->monitors[i].edidId[0] && _wcsicmp(ml->monitors[i].edidId, s->autoMonIds[k]) == 0)
                return TRUE;
    return FALSE;
}

void Settings_Load(Settings *s)
{
    WCHAR buf[4096];
    WCHAR val[16];

    s->presetCount = 0;

    /* Load presets */
    DWORD len = GetPrivateProfileStringW(L"Presets", NULL, L"", buf, 4096, s->iniPath);
    if (len > 0) {
        WCHAR *key = buf;
        while (*key && s->presetCount < MAX_PRESETS) {
            GetPrivateProfileStringW(L"Presets", key, L"50", val, 16, s->iniPath);
            Preset *p = &s->presets[s->presetCount];
            wcsncpy(p->name, key, MAX_PRESET_NAME - 1);
            p->name[MAX_PRESET_NAME - 1] = L'\0';
            p->brightness = (DWORD)_wtoi(val);
            if (p->brightness > 100) p->brightness = 100;
            s->presetCount++;
            key += wcslen(key) + 1;
        }
    }

    /* Load settings */
    s->step = (int)GetPrivateProfileIntW(L"Settings", L"Step", 5, s->iniPath);
    if (s->step < 1) s->step = 1;
    if (s->step > 50) s->step = 50;

    s->autostart = (BOOL)GetPrivateProfileIntW(L"Settings", L"Autostart", 0, s->iniPath);

    /* Tray icon wheel: "All" (also a missing or unknown value), "Off", or
       "Monitor" with the monitor's key in TrayWheelMonitor. */
    WCHAR wheel[16];
    GetPrivateProfileStringW(L"Settings", L"TrayWheel", L"All", wheel, 16, s->iniPath);
    GetPrivateProfileStringW(L"Settings", L"TrayWheelMonitor", L"", s->wheelMonitor,
                             MONITOR_KEY_MAX, s->iniPath);
    if (lstrcmpiW(wheel, L"Off") == 0)
        s->wheelMode = WHEEL_OFF;
    else if (lstrcmpiW(wheel, L"Monitor") == 0 && s->wheelMonitor[0])
        s->wheelMode = WHEEL_MONITOR;
    else
        s->wheelMode = WHEEL_ALL;

    /* Idle auto-dim */
    s->idleDimEnabled = (BOOL)GetPrivateProfileIntW(L"Settings", L"IdleDimEnabled", 0, s->iniPath);
    s->idleDimPercent = (int)GetPrivateProfileIntW(L"Settings", L"IdleDimPercent", 5, s->iniPath);
    if (s->idleDimPercent < 0)   s->idleDimPercent = 0;
    if (s->idleDimPercent > 100) s->idleDimPercent = 100;
    s->idleDimMinutes = (int)GetPrivateProfileIntW(L"Settings", L"IdleDimMinutes", 5, s->iniPath);
    /* One minute floor so the dim cannot fire while the user is still reading,
       one day ceiling because anything longer never triggers in practice. */
    if (s->idleDimMinutes < 1)    s->idleDimMinutes = 1;
    if (s->idleDimMinutes > 1440) s->idleDimMinutes = 1440;

    s->restoreWindows = (BOOL)GetPrivateProfileIntW(L"Settings", L"RestoreWindows", 0, s->iniPath);

    /* Hotkeys are stored as text ("Ctrl+Win+Up"). A missing line means the
       file predates configurable hotkeys, because a new install writes all of
       them: such a file keeps the Ctrl+Alt combinations it has always had. An
       unreadable value falls back to the default, so a typo cannot leave the
       user without a way to change the brightness from the keyboard. */
    for (int i = 0; i < HOTKEY_COUNT; i++) {
        WCHAR textW[HOTKEY_TEXT_MAX];
        char text[HOTKEY_TEXT_MAX];
        s->hotkeys[i] = Hotkey_Default(i);
        GetPrivateProfileStringW(L"Settings", kHotkeyKeys[i], L"\x01", textW,
                                 HOTKEY_TEXT_MAX, s->iniPath);
        if (textW[0] == 0x01) {                 /* no such line */
            s->hotkeys[i] = Hotkey_LegacyDefault(i);
            continue;
        }
        int k = 0;
        for (; textW[k] && k < HOTKEY_TEXT_MAX - 1; k++)
            text[k] = (textW[k] < 0x80) ? (char)textW[k] : '?';
        text[k] = '\0';
        Hotkey hk;
        if (Hotkey_Parse(text, &hk))
            s->hotkeys[i] = hk;
    }

    LoadRanges(s);
    LoadHomeAssistant(s);
    LoadMonitorCurves(s);
    LoadAutoMonitors(s);

    /* Load schedule enabled flag */
    s->scheduleEnabled = (BOOL)GetPrivateProfileIntW(L"Settings", L"ScheduleEnabled", 0, s->iniPath);

    /* Load schedule points: keys are "HH:MM", values are 0-100 */
    s->scheduleCount = 0;
    len = GetPrivateProfileStringW(L"Schedule", NULL, L"", buf, 4096, s->iniPath);
    if (len > 0) {
        WCHAR *key = buf;
        while (*key && s->scheduleCount < MAX_SCHEDULE) {
            char keyA[8];
            /* keys are ASCII "HH:MM"; narrow-copy safely */
            int k = 0;
            for (; key[k] && k < 7; k++) keyA[k] = (char)key[k];
            keyA[k] = '\0';
            int mins = Schedule_ParseKeyTime(keyA);
            if (mins >= 0) {
                GetPrivateProfileStringW(L"Schedule", key, L"50", val, 16, s->iniPath);
                int b = _wtoi(val);
                if (b < 0) b = 0;
                if (b > 100) b = 100;
                s->schedule[s->scheduleCount].minutes = mins;
                s->schedule[s->scheduleCount].brightness = b;
                s->scheduleCount++;
            }
            key += wcslen(key) + 1;
        }
        Schedule_Sort(s->schedule, s->scheduleCount);
    }
}

void Settings_Save(Settings *s)
{
    WCHAR val[16];

    /* Clear presets section and rewrite */
    WritePrivateProfileSectionW(L"Presets", L"", s->iniPath);
    for (int i = 0; i < s->presetCount; i++) {
        wsprintfW(val, L"%u", s->presets[i].brightness);
        WritePrivateProfileStringW(L"Presets", s->presets[i].name, val, s->iniPath);
    }

    wsprintfW(val, L"%d", s->step);
    WritePrivateProfileStringW(L"Settings", L"Step", val, s->iniPath);

    wsprintfW(val, L"%d", s->autostart ? 1 : 0);
    WritePrivateProfileStringW(L"Settings", L"Autostart", val, s->iniPath);

    WritePrivateProfileStringW(L"Settings", L"TrayWheel",
                               s->wheelMode == WHEEL_OFF ? L"Off" :
                               s->wheelMode == WHEEL_MONITOR ? L"Monitor" : L"All", s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"TrayWheelMonitor",
                               s->wheelMode == WHEEL_MONITOR ? s->wheelMonitor : L"", s->iniPath);

    WritePrivateProfileStringW(L"Settings", L"IdleDimEnabled",
                               s->idleDimEnabled ? L"1" : L"0", s->iniPath);
    wsprintfW(val, L"%d", s->idleDimPercent);
    WritePrivateProfileStringW(L"Settings", L"IdleDimPercent", val, s->iniPath);
    wsprintfW(val, L"%d", s->idleDimMinutes);
    WritePrivateProfileStringW(L"Settings", L"IdleDimMinutes", val, s->iniPath);
    WritePrivateProfileStringW(L"Settings", L"RestoreWindows",
                               s->restoreWindows ? L"1" : L"0", s->iniPath);

    for (int i = 0; i < HOTKEY_COUNT; i++) {
        char text[HOTKEY_TEXT_MAX];
        WCHAR textW[HOTKEY_TEXT_MAX];
        Hotkey_Format(s->hotkeys[i], text, HOTKEY_TEXT_MAX);
        int k = 0;
        for (; text[k]; k++) textW[k] = (WCHAR)(unsigned char)text[k];
        textW[k] = L'\0';
        WritePrivateProfileStringW(L"Settings", kHotkeyKeys[i], textW, s->iniPath);
    }

    /* Rewrite [Ranges]. [Deltas] from older versions is left as it was, so
       going back to an older build still finds its offsets. */
    WritePrivateProfileSectionW(L"Ranges", L"", s->iniPath);
    for (int i = 0; i < s->rangeCount; i++) {
        wsprintfW(val, L"%d,%d", s->rangeLo[i], s->rangeHi[i]);
        WritePrivateProfileStringW(L"Ranges", s->rangeNames[i], val, s->iniPath);
    }

    SaveHomeAssistant(s);
    SaveMonitorCurves(s);
    SaveAutoMonitors(s);

    /* Save schedule enabled flag */
    WritePrivateProfileStringW(L"Settings", L"ScheduleEnabled",
                               s->scheduleEnabled ? L"1" : L"0", s->iniPath);

    /* Rewrite the entire [Schedule] section (clears removed points).
       Build a double-null-terminated "HH:MM=NN\0...\0\0" buffer. */
    {
        WCHAR section[MAX_SCHEDULE * 16 + 2];
        int pos = 0;
        for (int i = 0; i < s->scheduleCount; i++) {
            int h = s->schedule[i].minutes / 60;
            int m = s->schedule[i].minutes % 60;
            pos += wsprintfW(section + pos, L"%02d:%02d=%d",
                             h, m, s->schedule[i].brightness);
            section[pos++] = L'\0';
        }
        section[pos] = L'\0';  /* final terminator */
        WritePrivateProfileSectionW(L"Schedule", section, s->iniPath);
    }
}

void Settings_SetAutostart(BOOL enable)
{
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        if (enable) {
            WCHAR exePath[MAX_PATH];
            GetModuleFileNameW(NULL, exePath, MAX_PATH);
            RegSetValueExW(hKey, APP_NAME, 0, REG_SZ,
                           (BYTE *)exePath, (DWORD)((wcslen(exePath) + 1) * sizeof(WCHAR)));
        } else {
            RegDeleteValueW(hKey, APP_NAME);
        }
        RegCloseKey(hKey);
    }
}

BOOL Settings_GetAutostart(void)
{
    HKEY hKey;
    BOOL result = FALSE;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        result = (RegQueryValueExW(hKey, APP_NAME, NULL, NULL, NULL, NULL) == ERROR_SUCCESS);
        RegCloseKey(hKey);
    }
    return result;
}

/* The entry key of monitor i: its name, plus " #2", " #3" and so on for a
   second or third monitor of the same name, so two identical models keep
   separate ranges instead of overwriting one shared entry. */
void Settings_MonitorKey(const MonitorList *ml, int i, WCHAR *key, int cch)
{
    int nth = 1;
    for (int j = 0; j < i; j++)
        if (wcscmp(ml->monitors[j].name, ml->monitors[i].name) == 0)
            nth++;
    if (nth == 1)
        _snwprintf(key, cch - 1, L"%s", ml->monitors[i].name);
    else
        _snwprintf(key, cch - 1, L"%s #%d", ml->monitors[i].name, nth);
    key[cch - 1] = L'\0';
}

int Settings_FindMonitor(const MonitorList *ml, const WCHAR *key)
{
    WCHAR k[MONITOR_KEY_MAX];
    for (int i = 0; i < ml->count; i++) {
        Settings_MonitorKey(ml, i, k, MONITOR_KEY_MAX);
        if (wcscmp(k, key) == 0)
            return i;
    }
    return -1;
}

static int RangeFind(const Settings *s, const WCHAR *key)
{
    for (int i = 0; i < s->rangeCount; i++)
        if (wcscmp(s->rangeNames[i], key) == 0)
            return i;
    return -1;
}

/* The entry for this key. A monitor that answers gets one with the starting
   range when it has none; a monitor that does not answer only uses an
   existing entry, so a stand-in name Windows reports during a wake never
   gets a line in [Ranges] or a row in Settings. Returns -1 when there is no
   entry, or when the table is full. */
static int RangeEntry(Settings *s, const WCHAR *key, BOOL create)
{
    int found = RangeFind(s, key);
    if (found >= 0 || !create)
        return found;
    if (s->rangeCount >= MAX_RANGES)
        return -1;
    int i = s->rangeCount++;
    wcsncpy(s->rangeNames[i], key, MONITOR_KEY_MAX - 1);
    s->rangeNames[i][MONITOR_KEY_MAX - 1] = L'\0';
    s->rangeLo[i] = s->rangeNewLo;
    s->rangeHi[i] = s->rangeNewHi;
    return i;
}

/* Only a monitor that can be set, or is expected to answer again, has a range
   worth keeping; the "No DDC/CI monitors found" stand-in does not. */
static BOOL HasRange(const BrightMonitor *mon)
{
    return mon->controllable || mon->awaitingAnswer;
}

void Settings_ApplyRanges(Settings *s, MonitorList *ml)
{
    WCHAR key[MONITOR_KEY_MAX];
    for (int i = 0; i < ml->count; i++) {
        BrightMonitor *mon = &ml->monitors[i];
        mon->rangeLo = 0;
        mon->rangeHi = 100;
        if (!HasRange(mon))
            continue;
        Settings_MonitorKey(ml, i, key, MONITOR_KEY_MAX);
        int e = RangeEntry(s, key, mon->controllable);
        if (e < 0)
            continue;
        BrightMap_Normalize(&s->rangeLo[e], &s->rangeHi[e]);
        mon->rangeLo = s->rangeLo[e];
        mon->rangeHi = s->rangeHi[e];
    }
}

BOOL Settings_KnownMonitor(const Settings *s, const MonitorList *ml, int i)
{
    WCHAR key[MONITOR_KEY_MAX];
    Settings_MonitorKey(ml, i, key, MONITOR_KEY_MAX);
    return RangeFind(s, key) >= 0;
}

void Settings_StoreRanges(Settings *s, const MonitorList *ml)
{
    WCHAR key[MONITOR_KEY_MAX];
    for (int i = 0; i < ml->count; i++) {
        const BrightMonitor *mon = &ml->monitors[i];
        if (!HasRange(mon))
            continue;
        Settings_MonitorKey(ml, i, key, MONITOR_KEY_MAX);
        int e = RangeEntry(s, key, mon->controllable);
        if (e < 0)
            continue;
        s->rangeLo[e] = mon->rangeLo;
        s->rangeHi[e] = mon->rangeHi;
    }
}

AmbientCurve *Settings_MonitorCurve(Settings *s, const MonitorList *ml, int i, BOOL create)
{
    WCHAR key[MONITOR_KEY_MAX];
    Settings_MonitorKey(ml, i, key, MONITOR_KEY_MAX);
    for (int e = 0; e < s->monCurveCount; e++)
        if (wcscmp(s->monCurveNames[e], key) == 0)
            return &s->monCurves[e];
    if (!create)
        return NULL;
    /* Reuse an entry emptied by a reset before adding one. */
    int e = 0;
    while (e < s->monCurveCount && s->monCurves[e].count > 0)
        e++;
    if (e == s->monCurveCount) {
        if (s->monCurveCount >= MAX_RANGES)
            return NULL;
        s->monCurveCount++;
    }
    lstrcpynW(s->monCurveNames[e], key, MONITOR_KEY_MAX);
    s->monCurves[e].count = 0;
    return &s->monCurves[e];
}

int Settings_LearnedPoints(const Settings *s)
{
    int n = s->haCurve.count;
    for (int e = 0; e < s->monCurveCount; e++)
        n += s->monCurves[e].count;
    return n;
}
