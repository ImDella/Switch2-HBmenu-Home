/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Switch 2 HOME Menu UI for ounce-hbmenu (v2.0).
 * Features:
 * - Authentic Switch 2 HOME Carousel, All Software Grid, and Floating Pill Bar
 * - Sidebar System Settings (General / Appearance / Audio) with live previews
 * - Custom JPG/PNG Wallpapers with dimming, Focus/Accent Color Presets + Custom RGB
 * - Streaming BGM (WAV/MP3/OGG) & ZIP Sound Packs with launch fade-out + zoom animation
 */
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <libconfig.h>
#include "switch2_ui.h"
#include "switch2_sfx.h"
#include "switch2_wallpaper.h"
#include "switch2_groups.h"
#include "switch2_bootvideo.h"
#include "switch2_plugins.h"
#include "render.h"
#include "../common/netloader.h"

extern uint8_t *folder_icon_large;
extern uint8_t *invalid_icon_large;
extern uint8_t *theme_icon_large;

extern void themeMenuStartup(void);
extern void menuStartupCommon(void);
extern bool menuIsThemeMenuActive(void);

typedef enum {
    S2View_Carousel = 0,
    S2View_Grid = 1,
    S2View_Settings = 2,
    S2View_Groups = 3,
    S2View_Plugins = 4,
} S2ViewMode;

typedef enum {
    S2Focus_Apps = 0,
    S2Focus_Pill = 1,
} S2FocusZone;

enum {
    PILL_NETLOADER = 0,
    PILL_FAVORITES = 1,
    PILL_ALL_SOFTWARE = 2,
    PILL_PLUGINS = 3,
    PILL_THEMES = 4,
    PILL_SETTINGS = 5,
    PILL_EXIT = 6,
    PILL_COUNT = 7,
};

typedef enum {
    S2Cat_General = 0,
    S2Cat_Appearance = 1,
    S2Cat_Audio = 2,
    S2Cat_BootVideo = 3,
    S2Cat_Count = 4,
} S2SettingsCat;

/* Setting item IDs */
enum {
    /* General */
    SET_DEFAULT_VIEW = 0,
    SET_SORT_ORDER,
    SET_SHOW_GROUPS_HOME,
    SET_HIDE_GROUPED,
    SET_HIDE_FOLDERS,
    SET_SHOW_SUBTITLE,
    SET_BATTERY_PCT,
    SET_CLOCK_FORMAT,
    SET_TRANSITIONS,
    SET_RELOAD_KAIHEN,
    SET_RESET_DEFAULTS,
    /* Appearance */
    SET_THEME,
    SET_WALLPAPER,
    SET_WALLPAPER_DIM,
    SET_SHOW_HEADER,
    SET_SHOW_SCROLLBAR,
    SET_OPENING,
    SET_RING_SPEED,
    SET_ACCENT_PRESET,
    SET_CUSTOM_R,
    SET_CUSTOM_G,
    SET_CUSTOM_B,
    /* Audio */
    SET_SOUNDS,
    SET_SFX_PACK,
    SET_SFX_VOL,
    SET_BGM_TRACK,
    SET_BGM_VOL,
    /* Boot Video */
    SET_BOOT_VIDEO,
    SET_BOOT_VIDEO_CLIP,
    SET_BOOT_VIDEO_AUDIO,
    SET_BOOT_VIDEO_VOL,
    SET_BOOT_VIDEO_PREVIEW,
};

enum {
    ACCENT_IRIDESCENT = 0,
    ACCENT_NEON_CYAN  = 1,
    ACCENT_SWITCH_RED = 2,
    ACCENT_VIOLET     = 3,
    ACCENT_GOLD       = 4,
    ACCENT_EMERALD    = 5,
    ACCENT_CUSTOM_RGB = 6,
    ACCENT_COUNT      = 7,
};

/* How the home screen assembles itself on launch. */
enum {
    OPENING_STAGED  = 0, /* the Switch 2 cascade: dock pop, tiles, status bar */
    OPENING_FADE    = 1, /* everything crossfades together */
    OPENING_SLIDE   = 2, /* tiles rise into place, staggered */
    OPENING_ZOOM    = 3, /* tiles grow into place, staggered */
    OPENING_INSTANT = 4, /* no animation at all */
    OPENING_COUNT   = 5,
};

#define MAX_MEDIA_FILES 64
#define MEDIA_NAME_MAX  128

typedef struct {
    int ui_sounds;          /* 0 = Off, 1 = On */
    int theme_mode;         /* 0 = Auto, 1 = Light, 2 = Dark */
    int ring_speed;         /* 0 = Slow, 1 = Normal, 2 = Fast, 3 = Static */
    int transitions;        /* 0 = Slide & Fade, 1 = Fade, 2 = Instant */
    int default_view;       /* 0 = Carousel, 1 = All Software, 2 = Favorites (Carousel), 3 = Favorites (Grid) */
    int sort_order;         /* 0 = Favorites First, 1 = Alphabetical */
    int show_groups_home;   /* 0 = Off, 1 = Show virtual groups inline on Home */
    int hide_grouped;       /* 0 = Off, 1 = Hide grouped apps from main view */
    int show_subtitle;      /* 0 = Off, 1 = On */
    int show_battery_pct;   /* 0 = Off, 1 = On */
    int clock_12h;          /* 0 = 24-Hour, 1 = 12-Hour */
    int show_header;        /* 0 = Off (hide the badge and title), 1 = On */
    int show_scrollbar;     /* 0 = Hidden, 1 = Show draggable scrollbars */
    int hide_folders;       /* 0 = Off, 1 = Hide folder entries from the lists */
    int boot_video;         /* Switch2BootVideo_*: FirstOpening, Always, Never */
    int boot_video_audio;   /* 0 = Off, 1 = Play the clip's own audio */
    int boot_video_vol;     /* 0..100 */
    int opening;            /* OPENING_*: how the home screen assembles */
    int wallpaper_dim;      /* 0..80 (step 10) */
    int accent_preset;      /* 0..ACCENT_COUNT-1 */
    int custom_r;           /* 0..255 */
    int custom_g;           /* 0..255 */
    int custom_b;           /* 0..255 */
    int sfx_volume;         /* 0..100 */
    int bgm_volume;         /* 0..100 */
    char wallpaper[MEDIA_NAME_MAX]; /* "" = None */
    char boot_video_clip[MEDIA_NAME_MAX]; /* "" = first clip, "__RANDOM__", or filename */
    char sfx_pack[MEDIA_NAME_MAX];  /* "" = Built-in */
    char bgm_track[MEDIA_NAME_MAX]; /* "" = Off, "__PACK__" = Pack BGM, "__RANDOM__" = Random, else filename */
} Switch2Settings;

static const Switch2Settings kDefaultCfg = {
    .ui_sounds = 1,
    .theme_mode = 0,
    .ring_speed = 1,
    .transitions = 0,
    .default_view = 0,
    .sort_order = 0,
    .show_groups_home = 0,
    .hide_grouped = 0,
    .show_subtitle = 1,
    .show_battery_pct = 0,
    .clock_12h = 0,
    .show_header = 1,
    .show_scrollbar = 1,
    .hide_folders = 0,
    .boot_video = Switch2BootVideo_FirstOpening,
    .boot_video_audio = 1,
    .boot_video_vol = 80,
    .opening = OPENING_INSTANT,
    .wallpaper_dim = 30,
    .accent_preset = ACCENT_IRIDESCENT,
    .custom_r = 78,
    .custom_g = 224,
    .custom_b = 245,
    .sfx_volume = 100,
    .bgm_volume = 50,
    .wallpaper = "",
    .boot_video_clip = "",
    .sfx_pack = "",
    .bgm_track = "",
};

static Switch2Settings s_cfg;
static ThemePreset s_system_preset = THEME_PRESET_DARK;
static S2ViewMode s_prev_view = S2View_Carousel;
static S2ViewMode s_last_view = S2View_Carousel;
static float s_trans_t = 1.0f;

/* Staggered intro cascade: on launch every tile fades in shortly after the one
 * before it, so the home screen assembles itself. s_intro_t counts seconds
 * since the UI appeared and stops at INTRO_TOTAL. */
static float s_intro_t = 0.0f;

/* Settings UI state */
static S2SettingsCat s_settings_cat = S2Cat_General;
static int s_settings_sel = 0;
static int s_settings_scroll = 0;
static bool s_reset_armed = false;
static bool s_opening_changed = false;

/* Scanned media lists on SD */
static char s_wallpapers[MAX_MEDIA_FILES][MEDIA_NAME_MAX];
static int s_wallpaper_count = 0;
static char s_sfx_packs[MAX_MEDIA_FILES][MEDIA_NAME_MAX];
static int s_sfx_pack_count = 0;
static char s_bgm_tracks[MAX_MEDIA_FILES][MEDIA_NAME_MAX];
static int s_bgm_track_count = 0;

/* Switch 2 launch animation state (~200ms zoom/fade + BGM fade-out) */
static menuEntry_s *s_launching_entry = NULL;
static float s_launch_t = 0.0f;
static bool s_launch_blackout = false;

static float transSlideOffset(void);
static void triggerTransition(void);
static bool introRunning(void);
static float introBackgroundAlpha(void);
static float introTopBarAlpha(void);
static float introDockCool(void);
static float introDockIcons(void);
static float introDockAlpha(void);
static float introTileDark(int slot);
static float introTileFrost(int slot);
static void drawIntroTileDark(int slot, float x, float y, float w, float h, float radius);

/* Where a tile is while the opening runs: it can drop in from below and grow
 * into place, and it fades. Every field is neutral once it has arrived, so the
 * staged style keeps placing tiles exactly where it always did. */
typedef struct {
    float dy;
    float scale;
    float alpha;
} IntroTile;

static IntroTile introTile(int slot);
static void introTileBox(float x, float y, float size, const IntroTile *t,
                         float *ox, float *oy, float *osz);

/* Layout constants (logical 1280x720 coordinates, scaled natively to 1080p/4K) */
#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

#define CAROUSEL_START_X 96.0f
#define CAROUSEL_TILE_Y  196.0f
#define CAROUSEL_TILE_SZ 256.0f
#define CAROUSEL_STRIDE  272.0f

#define GRID_COLS        5
#define GRID_START_X     160.0f
#define GRID_START_Y     166.0f
#define GRID_TILE_SZ     154.0f
#define GRID_STRIDE_X    198.0f
#define GRID_STRIDE_Y    172.0f
#define GRID_CLIP_TOP    150.0f
#define GRID_CLIP_BOTTOM 506.0f

#define GROUPS_COLS      4
#define GROUPS_START_X   128.0f
#define GROUPS_START_Y   158.0f
#define GROUPS_CARD_W    220.0f
#define GROUPS_CARD_H    196.0f
#define GROUPS_STRIDE_X  268.0f
#define GROUPS_STRIDE_Y  224.0f
#define GROUPS_CLIP_TOP  140.0f
#define GROUPS_CLIP_BOT  506.0f

#define PICKER_W         560.0f
#define PICKER_H         448.0f
#define PICKER_X         ((SCREEN_W - PICKER_W) * 0.5f)
#define PICKER_Y         ((SCREEN_H - PICKER_H) * 0.5f)
#define PICKER_ROW_H     48.0f
#define PICKER_MAX_ROWS  6

#define PILL_W           620.0f
#define PILL_H           86.0f
#define PILL_X           ((SCREEN_W - PILL_W) * 0.5f)
#define PILL_Y           516.0f
#define PILL_CENTER_Y    (PILL_Y + PILL_H * 0.5f)
#define PILL_BTN_STRIDE  82.0f
#define PILL_BTN_RADIUS  27.0f

#define MAX_VISIBLE_ENTRIES 1024

static S2ViewMode s_view = S2View_Carousel;
static S2FocusZone s_focus = S2Focus_Apps;
static int s_pill_idx = 0;
static bool s_favorites_only = false;
static bool s_exit_requested = false;

/* Plugins UI state (kaiHEN 1.0.0) */
static int s_plugins_sel = 0;
static int s_plugins_scroll = 0;
static float s_plugins_back_x0 = 980.0f;
static float s_plugins_back_x1 = 1130.0f;

/* Virtual Groups state (#3) */
static int s_active_group = -1;
static int s_group_sel = 0;
static float s_groups_scroll_y = 0.0f;
static int s_group_delete_armed = -1;
static S2ViewMode s_groups_return_view = S2View_Carousel;
static bool s_group_opened_from_home = false;

/* Quick "Add to Group" overlay state (R button on any app) */
static bool s_group_picker_open = false;
static char s_group_picker_path[PATH_MAX + 8];
static char s_group_picker_name[ENTRY_NAMELENGTH + 1];
static int s_group_picker_sel = 0;
static int s_group_picker_scroll = 0;

/* Visible filtered entry list */
static menuEntry_s *s_visible[MAX_VISIBLE_ENTRIES];
static int s_visible_indices[MAX_VISIBLE_ENTRIES];
static int s_visible_count = 0;
static int s_sel = 0;

/* Smooth 60fps animation state */
static float s_scroll_x = 0.0f;
static float s_grid_scroll_y = 0.0f;
static float s_app_pop = 1.0f;
static float s_app_pop_vel = 0.0f;
static float s_pill_pop = 1.0f;
static float s_pill_pop_vel = 0.0f;
static int s_last_sel = -1;
static int s_last_pill = -1;
static S2FocusZone s_last_focus = S2Focus_Apps;

/* Touch state */
static bool s_touch_active = false;
static bool s_touch_is_tap = false;
static int s_touch_start_x = 0, s_touch_start_y = 0;
static int s_touch_prev_x = 0, s_touch_prev_y = 0;
static float s_touch_vel_x = 0.0f;
static bool s_touch_free_scroll = false;
static int s_sb_drag_mode = 0; /* 0=none, 1=Carousel, 2=Grid, 3=Groups, 4=Settings, 5=Plugins */

/* --- Color & Utility Helpers ---------------------------------------------- */

static bool isDarkTheme(void) {
    color_t bg = themeCurrent.backgroundColor;
    int lum = (bg.r * 299 + bg.g * 587 + bg.b * 114) / 1000;
    return lum < 128;
}

static uint32_t makeRGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}

static color_t makeColorMuted(color_t base, uint8_t alpha) {
    return MakeColor(base.r, base.g, base.b, alpha);
}

static float fontBaselineOffset(u32 font) {
    switch (font) {
    case interuiregular14: return 5.5f;
    case interuiregular18: return 7.0f;
    case interuimedium20:  return 8.5f;
    case interuimedium30:  return 11.5f;
    default:               return 7.0f;
    }
}

static float ringTimer(void) {
    switch (s_cfg.ring_speed) {
    case 0:  return (float)menuTimer * 0.45f;
    case 1:  return (float)menuTimer * 1.0f;
    case 2:  return (float)menuTimer * 2.0f;
    case 3:  return 0.0f;
    default: return (float)menuTimer;
    }
}

/* Returns primary & secondary ring colors (0,0 = Switch 2 Iridescent) */
static void getFocusRingColors(uint32_t *c1, uint32_t *c2) {
    switch (s_cfg.accent_preset) {
    case ACCENT_NEON_CYAN:
        *c1 = makeRGBA(0, 212, 245, 255);
        *c2 = makeRGBA(130, 252, 255, 255);
        break;
    case ACCENT_SWITCH_RED:
        *c1 = makeRGBA(230, 36, 56, 255);
        *c2 = makeRGBA(255, 130, 110, 255);
        break;
    case ACCENT_VIOLET:
        *c1 = makeRGBA(136, 92, 255, 255);
        *c2 = makeRGBA(215, 150, 255, 255);
        break;
    case ACCENT_GOLD:
        *c1 = makeRGBA(240, 170, 24, 255);
        *c2 = makeRGBA(255, 232, 128, 255);
        break;
    case ACCENT_EMERALD:
        *c1 = makeRGBA(34, 206, 138, 255);
        *c2 = makeRGBA(140, 255, 205, 255);
        break;
    case ACCENT_CUSTOM_RGB: {
        uint8_t r = (uint8_t)s_cfg.custom_r;
        uint8_t g = (uint8_t)s_cfg.custom_g;
        uint8_t b = (uint8_t)s_cfg.custom_b;
        uint8_t r2 = (uint8_t)(r + (255 - r) * 45 / 100);
        uint8_t g2 = (uint8_t)(g + (255 - g) * 45 / 100);
        uint8_t b2 = (uint8_t)(b + (255 - b) * 45 / 100);
        *c1 = makeRGBA(r, g, b, 255);
        *c2 = makeRGBA(r2, g2, b2, 255);
        break;
    }
    case ACCENT_IRIDESCENT:
    default:
        *c1 = 0;
        *c2 = 0;
        break;
    }
}

static color_t getAccentColor(bool dark) {
    switch (s_cfg.accent_preset) {
    case ACCENT_NEON_CYAN:  return dark ? MakeColor(78, 224, 245, 255) : MakeColor(0, 168, 204, 255);
    case ACCENT_SWITCH_RED: return dark ? MakeColor(255, 92, 108, 255) : MakeColor(218, 32, 52, 255);
    case ACCENT_VIOLET:     return dark ? MakeColor(172, 136, 255, 255) : MakeColor(118, 72, 224, 255);
    case ACCENT_GOLD:       return dark ? MakeColor(255, 206, 68, 255) : MakeColor(196, 132, 0, 255);
    case ACCENT_EMERALD:    return dark ? MakeColor(72, 232, 164, 255) : MakeColor(16, 158, 102, 255);
    case ACCENT_CUSTOM_RGB: return MakeColor((u8)s_cfg.custom_r, (u8)s_cfg.custom_g, (u8)s_cfg.custom_b, 255);
    case ACCENT_IRIDESCENT:
    default:                return dark ? MakeColor(78, 224, 245, 255) : MakeColor(0, 168, 204, 255);
    }
}

static void formatClockString(char *buf, size_t sz) {
    time_t unixTime = time(NULL);
    struct tm *tmNow = localtime(&unixTime);
    if (!tmNow) {
        snprintf(buf, sz, "--:--");
        return;
    }
    if (s_cfg.clock_12h) {
        int h = tmNow->tm_hour % 12;
        if (h == 0) h = 12;
        const char *ampm = (tmNow->tm_hour >= 12) ? "PM" : "AM";
        snprintf(buf, sz, "%d:%02d %s", h, tmNow->tm_min, ampm);
    } else {
        snprintf(buf, sz, "%02d:%02d", tmNow->tm_hour, tmNow->tm_min);
    }
}

/* --- SD Folder Setup & Media Scanner -------------------------------------- */

static void getConfigBaseDir(char *out, size_t out_size) {
    snprintf(out, out_size, "%s/config/nx-hbmenu", menuGetRootBasePath());
}

static void ensureMediaDirs(void) {
    char p[PATH_MAX + 64];
    snprintf(p, sizeof(p), "%s/config", menuGetRootBasePath());
    mkdir(p, 0777);
    getConfigBaseDir(p, sizeof(p));
    mkdir(p, 0777);
    snprintf(p, sizeof(p), "%s/config/nx-hbmenu/wallpapers", menuGetRootBasePath());
    mkdir(p, 0777);
    snprintf(p, sizeof(p), "%s/config/nx-hbmenu/bgm", menuGetRootBasePath());
    mkdir(p, 0777);
    snprintf(p, sizeof(p), "%s/config/nx-hbmenu/sfx", menuGetRootBasePath());
    mkdir(p, 0777);
    snprintf(p, sizeof(p), "%s/config/nx-hbmenu/bootvideo", menuGetRootBasePath());
    mkdir(p, 0777);
}

static bool hasExtCI(const char *name, const char *ext) {
    size_t nl = strlen(name);
    size_t el = strlen(ext);
    if (nl < el) return false;
    for (size_t i = 0; i < el; i++) {
        if (tolower((unsigned char)name[nl - el + i]) != tolower((unsigned char)ext[i]))
            return false;
    }
    return true;
}

static int cmpMediaName(const void *a, const void *b) {
    return strcasecmp((const char *)a, (const char *)b);
}

static int scanMediaDir(const char *subdir, const char *const *exts, int ext_count,
                        char out_list[MAX_MEDIA_FILES][MEDIA_NAME_MAX]) {
    char dirpath[PATH_MAX + 64];
    snprintf(dirpath, sizeof(dirpath), "%s/config/nx-hbmenu/%s", menuGetRootBasePath(), subdir);
    DIR *d = opendir(dirpath);
    if (!d) return 0;

    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < MAX_MEDIA_FILES) {
        if (ent->d_name[0] == '.')
            continue;
        bool match = false;
        for (int i = 0; i < ext_count; i++) {
            if (hasExtCI(ent->d_name, exts[i])) {
                match = true;
                break;
            }
        }
        if (!match)
            continue;
        strncpy(out_list[count], ent->d_name, MEDIA_NAME_MAX - 1);
        out_list[count][MEDIA_NAME_MAX - 1] = '\0';
        count++;
    }
    closedir(d);

    if (count > 1)
        qsort(out_list, (size_t)count, MEDIA_NAME_MAX, cmpMediaName);
    return count;
}

static void rescanMediaLists(void) {
    static const char *const kImgExts[] = { ".jpg", ".jpeg", ".png" };
    static const char *const kZipExts[] = { ".zip" };
    static const char *const kBgmExts[] = { ".wav", ".mp3", ".ogg" };

    s_wallpaper_count = scanMediaDir("wallpapers", kImgExts, 3, s_wallpapers);
    s_sfx_pack_count  = scanMediaDir("sfx", kZipExts, 1, s_sfx_packs);
    s_bgm_track_count = scanMediaDir("bgm", kBgmExts, 3, s_bgm_tracks);
}

/* --- Settings Persistence & Application ----------------------------------- */

static void getSettingsPath(char *out, size_t out_size) {
    snprintf(out, out_size, "%s/config/nx-hbmenu/switch2_settings.cfg", menuGetRootBasePath());
}

static void switch2ApplyThemeSetting(void) {
    ThemePreset target = s_system_preset;
    if (s_cfg.theme_mode == 1) target = THEME_PRESET_LIGHT;
    else if (s_cfg.theme_mode == 2) target = THEME_PRESET_DARK;
    themeStartup(target);
    menuStartupCommon();
}

static void switch2ApplyWallpaper(void) {
    if (!s_cfg.wallpaper[0]) {
        switch2WallpaperUnload();
        return;
    }
    char full[PATH_MAX + 128];
    snprintf(full, sizeof(full), "%s/config/nx-hbmenu/wallpapers/%s", menuGetRootBasePath(), s_cfg.wallpaper);
    if (!switch2WallpaperLoad(full)) {
        s_cfg.wallpaper[0] = '\0';
    }
}

static void switch2ApplyBgm(void) {
    switch2BgmSetVolume(s_cfg.bgm_volume);
    if (!s_cfg.bgm_track[0]) {
        switch2BgmStop();
        return;
    }
    if (strcmp(s_cfg.bgm_track, "__PACK__") == 0) {
        if (s_cfg.sfx_pack[0] && switch2SfxPackHasBgm()) {
            char full[PATH_MAX + 128];
            snprintf(full, sizeof(full), "%s/config/nx-hbmenu/sfx/%s", menuGetRootBasePath(), s_cfg.sfx_pack);
            switch2BgmPlayPack(full);
        } else {
            switch2BgmStop();
        }
        return;
    }
    if (strcmp(s_cfg.bgm_track, "__RANDOM__") == 0) {
        if (s_bgm_track_count > 0) {
            int pick = rand() % s_bgm_track_count;
            char full[PATH_MAX + 128];
            snprintf(full, sizeof(full), "%s/config/nx-hbmenu/bgm/%s", menuGetRootBasePath(), s_bgm_tracks[pick]);
            switch2BgmPlayFile(full);
        } else {
            switch2BgmStop();
        }
        return;
    }
    char full[PATH_MAX + 128];
    snprintf(full, sizeof(full), "%s/config/nx-hbmenu/bgm/%s", menuGetRootBasePath(), s_cfg.bgm_track);
    if (!switch2BgmPlayFile(full)) {
        switch2BgmStop();
    }
}

static void switch2ApplySfxPack(void) {
    switch2SfxSetEnabled(s_cfg.ui_sounds != 0);
    switch2SfxSetVolume(s_cfg.sfx_volume);
    if (!s_cfg.sfx_pack[0]) {
        switch2SfxLoadPack(NULL);
        if (strcmp(s_cfg.bgm_track, "__PACK__") == 0) {
            s_cfg.bgm_track[0] = '\0';
            switch2BgmStop();
        }
        return;
    }
    char full[PATH_MAX + 128];
    snprintf(full, sizeof(full), "%s/config/nx-hbmenu/sfx/%s", menuGetRootBasePath(), s_cfg.sfx_pack);
    if (!switch2SfxLoadPack(full)) {
        s_cfg.sfx_pack[0] = '\0';
        switch2SfxLoadPack(NULL);
    }
    if (strcmp(s_cfg.bgm_track, "__PACK__") == 0) {
        switch2ApplyBgm();
    }
}

static void switch2SettingsSave(void) {
    config_t cfg;
    config_init(&cfg);
    config_setting_t *root = config_root_setting(&cfg);
    config_setting_t *s;

    #define SAVE_INT(k, v) do { s = config_setting_add(root, (k), CONFIG_TYPE_INT); if (s) config_setting_set_int(s, (v)); } while (0)
    #define SAVE_STR(k, v) do { s = config_setting_add(root, (k), CONFIG_TYPE_STRING); if (s) config_setting_set_string(s, (v)); } while (0)

    SAVE_INT("ui_sounds", s_cfg.ui_sounds);
    SAVE_INT("theme_mode", s_cfg.theme_mode);
    SAVE_INT("ring_speed", s_cfg.ring_speed);
    SAVE_INT("transitions", s_cfg.transitions);
    SAVE_INT("default_view", s_cfg.default_view);
    SAVE_INT("sort_order", s_cfg.sort_order);
    SAVE_INT("show_groups_home", s_cfg.show_groups_home);
    SAVE_INT("hide_grouped", s_cfg.hide_grouped);
    SAVE_INT("show_subtitle", s_cfg.show_subtitle);
    SAVE_INT("show_battery_pct", s_cfg.show_battery_pct);
    SAVE_INT("clock_12h", s_cfg.clock_12h);
    SAVE_INT("show_header", s_cfg.show_header);
    SAVE_INT("show_scrollbar", s_cfg.show_scrollbar);
    SAVE_INT("hide_folders", s_cfg.hide_folders);
    SAVE_INT("boot_video", s_cfg.boot_video);
    SAVE_INT("boot_video_audio", s_cfg.boot_video_audio);
    SAVE_INT("boot_video_vol", s_cfg.boot_video_vol);
    SAVE_INT("opening", s_cfg.opening);
    SAVE_INT("wallpaper_dim", s_cfg.wallpaper_dim);
    SAVE_INT("accent_preset", s_cfg.accent_preset);
    SAVE_INT("custom_r", s_cfg.custom_r);
    SAVE_INT("custom_g", s_cfg.custom_g);
    SAVE_INT("custom_b", s_cfg.custom_b);
    SAVE_INT("sfx_volume", s_cfg.sfx_volume);
    SAVE_INT("bgm_volume", s_cfg.bgm_volume);
    SAVE_STR("wallpaper", s_cfg.wallpaper);
    SAVE_STR("boot_video_clip", s_cfg.boot_video_clip);
    SAVE_STR("sfx_pack", s_cfg.sfx_pack);
    SAVE_STR("bgm_track", s_cfg.bgm_track);

    #undef SAVE_INT
    #undef SAVE_STR

    char path[PATH_MAX + 64];
    getSettingsPath(path, sizeof(path));
    config_write_file(&cfg, path);
    config_destroy(&cfg);
}

static void switch2SettingsLoad(void) {
    s_cfg = kDefaultCfg;
    config_t cfg;
    config_init(&cfg);
    char path[PATH_MAX + 64];
    getSettingsPath(path, sizeof(path));
    if (config_read_file(&cfg, path) == CONFIG_TRUE) {
        int v = 0;
        const char *str = NULL;
        if (config_lookup_int(&cfg, "ui_sounds", &v))        s_cfg.ui_sounds        = v ? 1 : 0;
        if (config_lookup_int(&cfg, "theme_mode", &v))       s_cfg.theme_mode       = (v >= 0 && v <= 2) ? v : 0;
        if (config_lookup_int(&cfg, "ring_speed", &v))       s_cfg.ring_speed       = (v >= 0 && v <= 3) ? v : 1;
        if (config_lookup_int(&cfg, "transitions", &v))      s_cfg.transitions      = (v >= 0 && v <= 2) ? v : 0;
        if (config_lookup_int(&cfg, "default_view", &v))     s_cfg.default_view     = (v >= 0 && v <= 3) ? v : 0;
        if (config_lookup_int(&cfg, "sort_order", &v))       s_cfg.sort_order       = v ? 1 : 0;
        if (config_lookup_int(&cfg, "show_groups_home", &v)) s_cfg.show_groups_home = v ? 1 : 0;
        if (config_lookup_int(&cfg, "hide_grouped", &v))     s_cfg.hide_grouped     = v ? 1 : 0;
        if (config_lookup_int(&cfg, "show_subtitle", &v))    s_cfg.show_subtitle    = v ? 1 : 0;
        if (config_lookup_int(&cfg, "show_battery_pct", &v)) s_cfg.show_battery_pct = v ? 1 : 0;
        if (config_lookup_int(&cfg, "clock_12h", &v))        s_cfg.clock_12h        = v ? 1 : 0;
        if (config_lookup_int(&cfg, "show_header", &v))      s_cfg.show_header      = v ? 1 : 0;
        if (config_lookup_int(&cfg, "show_scrollbar", &v))   s_cfg.show_scrollbar   = v ? 1 : 0;
        if (config_lookup_int(&cfg, "hide_folders", &v))     s_cfg.hide_folders     = v ? 1 : 0;
        if (config_lookup_int(&cfg, "boot_video", &v))       s_cfg.boot_video       = (v >= 0 && v <= 2) ? v : 0;
        if (config_lookup_int(&cfg, "boot_video_audio", &v)) s_cfg.boot_video_audio = v ? 1 : 0;
        if (config_lookup_int(&cfg, "boot_video_vol", &v))   s_cfg.boot_video_vol   = (v >= 0 && v <= 100) ? v : 80;
        if (config_lookup_int(&cfg, "opening", &v))          s_cfg.opening          = (v >= 0 && v < OPENING_COUNT) ? v : 0;
        if (config_lookup_int(&cfg, "wallpaper_dim", &v))    s_cfg.wallpaper_dim    = (v >= 0 && v <= 80) ? v : 30;
        if (config_lookup_int(&cfg, "accent_preset", &v))    s_cfg.accent_preset    = (v >= 0 && v < ACCENT_COUNT) ? v : 0;
        if (config_lookup_int(&cfg, "custom_r", &v))         s_cfg.custom_r         = (v >= 0 && v <= 255) ? v : 78;
        if (config_lookup_int(&cfg, "custom_g", &v))         s_cfg.custom_g         = (v >= 0 && v <= 255) ? v : 224;
        if (config_lookup_int(&cfg, "custom_b", &v))         s_cfg.custom_b         = (v >= 0 && v <= 255) ? v : 245;
        if (config_lookup_int(&cfg, "sfx_volume", &v))       s_cfg.sfx_volume       = (v >= 0 && v <= 100) ? v : 100;
        if (config_lookup_int(&cfg, "bgm_volume", &v))       s_cfg.bgm_volume       = (v >= 0 && v <= 100) ? v : 50;
        if (config_lookup_string(&cfg, "wallpaper", &str) && str) {
            strncpy(s_cfg.wallpaper, str, MEDIA_NAME_MAX - 1);
            s_cfg.wallpaper[MEDIA_NAME_MAX - 1] = '\0';
        }
        if (config_lookup_string(&cfg, "boot_video_clip", &str) && str) {
            strncpy(s_cfg.boot_video_clip, str, MEDIA_NAME_MAX - 1);
            s_cfg.boot_video_clip[MEDIA_NAME_MAX - 1] = '\0';
        }
        if (config_lookup_string(&cfg, "sfx_pack", &str) && str) {
            strncpy(s_cfg.sfx_pack, str, MEDIA_NAME_MAX - 1);
            s_cfg.sfx_pack[MEDIA_NAME_MAX - 1] = '\0';
        }
        if (config_lookup_string(&cfg, "bgm_track", &str) && str) {
            strncpy(s_cfg.bgm_track, str, MEDIA_NAME_MAX - 1);
            s_cfg.bgm_track[MEDIA_NAME_MAX - 1] = '\0';
        }
    }
    config_destroy(&cfg);
}

void switch2UiInit(ThemePreset system_preset) {
    srand((unsigned)time(NULL));
    s_system_preset = system_preset;
    ensureMediaDirs();
    rescanMediaLists();
    switch2SettingsLoad();
    switch2GroupsLoad();

    if (s_cfg.theme_mode != 0)
        switch2ApplyThemeSetting();
    switch2ApplyWallpaper();
    switch2ApplySfxPack();

    /* Prepare boot video before starting BGM so active clip audio cleanly
     * suppresses initial BGM playback from sample 0. */
    switch2BootVideoPrepare(s_cfg.boot_video, s_cfg.boot_video_clip,
                            s_cfg.boot_video_audio != 0, s_cfg.boot_video_vol);
    switch2ApplyBgm();

    s_active_group = -1;
    s_favorites_only = (s_cfg.default_view == 2 || s_cfg.default_view == 3);
    s_view = (s_cfg.default_view == 1 || s_cfg.default_view == 3) ? S2View_Grid : S2View_Carousel;
    s_last_view = s_view;
    s_trans_t = 1.0f;
    s_intro_t = (s_cfg.opening == OPENING_INSTANT) ? 3.40f : 0.0f;
}

void switch2UiExit(void) {
    switch2PluginsExit();
    switch2BootVideoEnd();
    switch2GroupsClearCache();
    switch2WallpaperUnload();
}

/* --- Visible Entry List & Scroll Helpers ---------------------------------- */

static int inlineGroupsCount(void) {
    menu_s *menu = menuGetCurrent();
    if (!s_cfg.show_groups_home || menuIsThemeMenuActive() || s_active_group >= 0 || s_favorites_only)
        return 0;
    if (!menu || strcmp(menu->dirname, menuGetRootPath()) != 0)
        return 0;
    return switch2GroupsCount();
}

static bool hasEndAllSoftwareTile(void) {
    int content_slots = inlineGroupsCount() + s_visible_count;
    return s_view == S2View_Carousel && !menuIsThemeMenuActive() && s_active_group < 0 && content_slots > 0;
}

static float groupsMaxScrollY(void) {
    int total_cards = switch2GroupsCount() + 1;
    int total_rows = (total_cards + GROUPS_COLS - 1) / GROUPS_COLS;
    return (total_rows > 2) ? (float)(total_rows - 2) * GROUPS_STRIDE_Y : 0.0f;
}

/* Prompts for a virtual group name using Switch 2 swkbd (with safe fallback in Applet Mode) */
static bool promptGroupName(const char *header, const char *initial, char *out, size_t out_sz) {
    if (!out || out_sz < 2)
        return false;
    out[0] = '\0';
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_SUCCEEDED(swkbdCreate(&kbd, 0))) {
        swkbdConfigMakePresetDefault(&kbd);
        if (header && header[0])
            swkbdConfigSetHeaderText(&kbd, header);
        if (initial && initial[0])
            swkbdConfigSetInitialText(&kbd, initial);
        swkbdConfigSetStringLenMax(&kbd, S2_GROUP_NAME_MAX - 1);
        Result rc = swkbdShow(&kbd, out, out_sz);
        swkbdClose(&kbd);
        if (R_SUCCEEDED(rc)) {
            /* Trim leading/trailing spaces */
            char *p = out;
            while (*p == ' ' || *p == '\t') p++;
            if (p != out) memmove(out, p, strlen(p) + 1);
            size_t len = strlen(out);
            while (len > 0 && (out[len - 1] == ' ' || out[len - 1] == '\t'))
                out[--len] = '\0';
            return len > 0;
        }
        return false;
    }
#endif
    if (initial && initial[0]) {
        snprintf(out, out_sz, "%s", initial);
    } else {
        snprintf(out, out_sz, "Group %d", switch2GroupsCount() + 1);
    }
    return true;
}

static void openGroupPicker(menuEntry_s *me) {
    if (!me || me->type != ENTRY_TYPE_FILE)
        return;
    snprintf(s_group_picker_path, sizeof(s_group_picker_path), "%s", me->path);
    snprintf(s_group_picker_name, sizeof(s_group_picker_name), "%s", me->name);
    s_group_picker_sel = 0;
    s_group_picker_scroll = 0;
    s_group_picker_open = true;
    switch2SfxPlay(S2Sfx_Confirm);
}

static float carouselMaxScroll(void) {
    int total_slots = inlineGroupsCount() + s_visible_count + (hasEndAllSoftwareTile() ? 1 : 0);
    float content_w = CAROUSEL_START_X * 2.0f + (float)total_slots * CAROUSEL_STRIDE - (CAROUSEL_STRIDE - CAROUSEL_TILE_SZ);
    float max_scroll = content_w - SCREEN_W;
    return max_scroll > 0.0f ? max_scroll : 0.0f;
}

static float gridMaxScrollY(void) {
    int content_slots = inlineGroupsCount() + s_visible_count;
    int total_rows = (content_slots + GRID_COLS - 1) / GRID_COLS;
    return (total_rows > 2) ? (float)(total_rows - 2) * GRID_STRIDE_Y : 0.0f;
}

typedef struct {
    menuEntry_s *me;
    int orig_idx;
} VisiblePair;

static int cmpVisibleAlpha(const void *a, const void *b) {
    const VisiblePair *pa = (const VisiblePair *)a;
    const VisiblePair *pb = (const VisiblePair *)b;
    int fa = (pa->me->type == ENTRY_TYPE_FOLDER) ? 0 : 1;
    int fb = (pb->me->type == ENTRY_TYPE_FOLDER) ? 0 : 1;
    if (fa != fb) return fa - fb;
    return strcasecmp(pa->me->name, pb->me->name);
}

static int cmpVisibleFavFirst(const void *a, const void *b) {
    const VisiblePair *pa = (const VisiblePair *)a;
    const VisiblePair *pb = (const VisiblePair *)b;
    if (pa->me->starred != pb->me->starred)
        return pa->me->starred ? -1 : 1;
    return cmpVisibleAlpha(a, b);
}

static void rebuildVisibleList(menu_s *menu) {
    s_visible_count = 0;
    if (!menu) return;

    if (s_active_group >= switch2GroupsCount())
        s_active_group = -1;

    bool theme_active = menuIsThemeMenuActive();
    bool filter_group = (!theme_active && s_active_group >= 0);
    bool filter_fav   = (!theme_active && !filter_group && s_favorites_only);
    bool hide_grouped = (!theme_active && !filter_group && !filter_fav &&
                         s_cfg.hide_grouped && switch2GroupsCount() > 0);
    /* Folders are hidden on the home screen only: a folder opened on purpose
     * still shows the folders it contains. */
    bool hide_folders = (!theme_active && !filter_group && !filter_fav &&
                         s_cfg.hide_folders && menu &&
                         strcmp(menu->dirname, menuGetRootPath()) == 0);

    VisiblePair pairs[MAX_VISIBLE_ENTRIES];
    if (filter_group) {
        static menuEntry_s *s_grp_entries[MAX_VISIBLE_ENTRIES];
        static int s_grp_indices[MAX_VISIBLE_ENTRIES];
        int gn = switch2GroupCollectEntries(s_active_group, menu, s_grp_entries, s_grp_indices, MAX_VISIBLE_ENTRIES);
        for (int i = 0; i < gn; i++) {
            pairs[i].me = s_grp_entries[i];
            pairs[i].orig_idx = s_grp_indices[i];
        }
        s_visible_count = gn;
        if (s_visible_count > 1) {
            qsort(pairs, (size_t)s_visible_count, sizeof(VisiblePair),
                  (s_cfg.sort_order == 1) ? cmpVisibleAlpha : cmpVisibleFavFirst);
        }
    } else {
        int idx = 0;
        for (menuEntry_s *me = menu->firstEntry; me && s_visible_count < MAX_VISIBLE_ENTRIES; me = me->next, idx++) {
            if (hide_folders && me->type == ENTRY_TYPE_FOLDER)
                continue;
            if (filter_fav && !me->starred)
                continue;
            if (hide_grouped && me->type == ENTRY_TYPE_FILE && switch2GroupsHasAppInAny(me->path))
                continue;
            pairs[s_visible_count].me = me;
            pairs[s_visible_count].orig_idx = idx;
            s_visible_count++;
        }

        if (s_cfg.sort_order == 1 && !theme_active && s_visible_count > 1) {
            qsort(pairs, (size_t)s_visible_count, sizeof(VisiblePair), cmpVisibleAlpha);
        }
    }

    for (int i = 0; i < s_visible_count; i++) {
        s_visible[i] = pairs[i].me;
        s_visible_indices[i] = pairs[i].orig_idx;
    }

    int gc = inlineGroupsCount();
    int content_slots = gc + s_visible_count;
    int max_sel = hasEndAllSoftwareTile() ? content_slots : (content_slots > 0 ? content_slots - 1 : 0);
    if (s_sel > max_sel) s_sel = max_sel;
    if (s_sel < 0) s_sel = 0;

    if (s_visible_count > 0 && s_sel >= gc && s_sel < content_slots && s_visible_indices[s_sel - gc] >= 0) {
        menu->curEntry = s_visible_indices[s_sel - gc];
    }
}

static void syncSelectionFromMenu(menu_s *menu) {
    rebuildVisibleList(menu);
    int gc = inlineGroupsCount();
    if (!menu || s_visible_count == 0) {
        if (gc == 0) s_sel = 0;
        return;
    }
    for (int i = 0; i < s_visible_count; i++) {
        if (s_visible_indices[i] >= 0 && s_visible_indices[i] == menu->curEntry) {
            s_sel = gc + i;
            return;
        }
    }
    if (s_sel >= gc + s_visible_count)
        s_sel = gc + s_visible_count - 1;
    if (s_sel >= gc && s_visible_indices[s_sel - gc] >= 0)
        menu->curEntry = s_visible_indices[s_sel - gc];
}

/* Unified entry activation (handles Audit Fix #1 + Switch 2 launch animation + BGM fade-out) */
static void activateEntry(menu_s *menu, int vis_idx) {
    if (!menu || vis_idx < 0 || vis_idx >= s_visible_count)
        return;
    menuEntry_s *me = s_visible[vis_idx];
    if (s_visible_indices[vis_idx] >= 0)
        menu->curEntry = s_visible_indices[vis_idx];

    if (me->type == ENTRY_TYPE_FOLDER) {
        /* Audit Fix #1: reset Favorites/Group filter & scroll when entering a subfolder */
        switch2SfxPlay(S2Sfx_Confirm);
        s_favorites_only = false;
        s_active_group = -1;
        s_scroll_x = 0.0f;
        s_grid_scroll_y = 0.0f;
        s_sel = 0;
        launchMenuEntryTask(me);
        syncSelectionFromMenu(menuGetCurrent());
        triggerTransition();
    } else if (me->type == ENTRY_TYPE_THEME) {
        switch2SfxPlay(S2Sfx_Confirm);
        launchMenuEntryTask(me);
        syncSelectionFromMenu(menuGetCurrent());
    } else {
        /* Switch 2 launch animation (~200ms) + smooth BGM fade-out */
        switch2SfxPlay(S2Sfx_Launch);
        switch2BgmStartFadeOut(0.20f);
        s_launching_entry = me;
        s_launch_t = 0.0f;
    }
}

static float pillButtonCenterX(int index) {
    float start_x = SCREEN_W * 0.5f - (PILL_COUNT - 1) * 0.5f * PILL_BTN_STRIDE;
    return start_x + index * PILL_BTN_STRIDE;
}

static void openSettingsView(void) {
    /* Audit Fix #6: exit Theme Menu cleanly if open before entering Settings */
    if (menuIsThemeMenuActive()) {
        launchMenuBackTask();
        s_sel = 0;
        s_scroll_x = 0.0f;
    }
    rescanMediaLists();
    switch2BootVideoRescan();
    s_prev_view = (s_view == S2View_Grid || s_view == S2View_Groups) ? s_view : S2View_Carousel;
    s_view = S2View_Settings;
    s_settings_sel = 0;
    s_settings_scroll = 0;
    s_reset_armed = false;
    s_opening_changed = false;
}

static void openPluginsView(void) {
    if (menuIsThemeMenuActive()) {
        launchMenuBackTask();
        s_sel = 0;
        s_scroll_x = 0.0f;
    }
    s_prev_view = (s_view == S2View_Grid || s_view == S2View_Groups) ? s_view : S2View_Carousel;
    s_view = S2View_Plugins;
    s_plugins_sel = 0;
    s_plugins_scroll = 0;
    switch2PluginsOpen();
}

static void triggerPillAction(int idx) {
    menu_s *menu = menuGetCurrent();
    switch (idx) {
    case PILL_NETLOADER:
        if (!menuIsThemeMenuActive()) {
            switch2SfxPlay(S2Sfx_Confirm);
            launchMenuNetloaderTask();
        }
        break;
    case PILL_FAVORITES:
        if (!menuIsThemeMenuActive()) {
            switch2SfxPlay(S2Sfx_Confirm);
            if (s_view == S2View_Groups)
                s_view = S2View_Carousel;
            s_active_group = -1;
            s_favorites_only = !s_favorites_only;
            s_sel = 0;
            s_scroll_x = 0.0f;
            s_grid_scroll_y = 0.0f;
            rebuildVisibleList(menu);
            if (s_visible_count > 0)
                s_focus = S2Focus_Apps;
            triggerTransition();
        }
        break;
    case PILL_ALL_SOFTWARE:
        if (!menuIsThemeMenuActive()) {
            switch2SfxPlay(S2Sfx_Confirm);
            if (s_view == S2View_Groups) {
                s_active_group = -1;
                s_view = S2View_Grid;
            } else {
                s_view = (s_view == S2View_Carousel) ? S2View_Grid : S2View_Carousel;
            }
            if (s_sel >= s_visible_count && s_visible_count > 0)
                s_sel = s_visible_count - 1;
            s_focus = S2Focus_Apps;
            triggerTransition();
        }
        break;
    case PILL_PLUGINS:
        switch2SfxPlay(S2Sfx_Confirm);
        openPluginsView();
        break;
    case PILL_THEMES:
        switch2SfxPlay(S2Sfx_Confirm);
        s_active_group = -1;
        if (menuIsThemeMenuActive()) {
            launchMenuBackTask();
            s_view = S2View_Carousel;
            s_focus = S2Focus_Apps;
            s_sel = 0;
            s_scroll_x = 0.0f;
        } else {
            s_view = S2View_Carousel;
            s_focus = S2Focus_Apps;
            themeMenuStartup();
            syncSelectionFromMenu(menuGetCurrent());
        }
        triggerTransition();
        break;
    case PILL_SETTINGS:
        switch2SfxPlay(S2Sfx_Confirm);
        openSettingsView();
        break;
    case PILL_EXIT:
        switch2SfxPlay(S2Sfx_Back);
        s_exit_requested = true;
        break;
    }
}

/* --- Drawing Helpers ------------------------------------------------------ */

static void drawIconAlpha(int x, int y, int width, int height, const uint8_t *image, color_t color) {
    renderImage(image, x, y, width, height, RenderImageFormat_AlphaMask, color.abgr | 0xff000000u);
}

static void drawHorizontalBattery(float x, float y, uint32_t charge, bool charging, color_t fg, bool dark) {
    uint32_t col = fg.abgr | 0xff000000u;
    uint32_t bg = dark ? makeRGBA(24, 24, 26, 255) : makeRGBA(235, 235, 238, 255);
    renderRoundedRectF(x, y, 36.0f, 19.0f, 4.0f, col);
    renderRoundedRectF(x + 2.2f, y + 2.2f, 31.6f, 14.6f, 2.2f, bg);
    renderRoundedRectF(x + 36.5f, y + 5.5f, 3.0f, 8.0f, 1.5f, col);
    float fill_max = 27.6f;
    float fill_w = fill_max * ((float)charge / 100.0f);
    if (fill_w < 2.0f && charge > 0) fill_w = 2.0f;
    uint32_t fill_col = col;
    if (charging)
        fill_col = makeRGBA(82, 224, 96, 255);
    else if (charge <= 15)
        fill_col = makeRGBA(236, 56, 72, 255);
    if (fill_w > 0.0f)
        renderRoundedRectF(x + 4.2f, y + 4.2f, fill_w, 10.6f, 1.5f, fill_col);
}

static void drawTopBar(menu_s *menu) {
    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    const float bar_cy = 60.0f;

    /* The bar fades in late in the launch sequence. */
    renderSetAlphaScale(introTopBarAlpha());

    /* Left: the Switch 2 circular badge and the title, when the header is on.
     * With it off the view tag moves to the left edge. */
    float tag_x = 74.0f;
    if (s_cfg.show_header) {
        float cx = 74.0f, cy = bar_cy, br = 24.0f;
        uint32_t badge_bg = dark ? makeRGBA(46, 48, 56, 255) : makeRGBA(255, 255, 255, 255);
        uint32_t badge_rim = dark ? makeRGBA(190, 194, 204, 255) : makeRGBA(185, 190, 200, 255);
        renderSoftShadowF(cx - br, cy - br + 2.0f, br * 2.0f, br * 2.0f, br, 6.0f, dark ? 55 : 26);
        renderCircleF(cx, cy, br + 2.0f, badge_rim);
        renderCircleF(cx, cy, br, badge_bg);
        renderRoundedRectF(cx - 11.0f, cy - 10.5f, 9.5f, 21.0f, 4.75f, makeRGBA(0, 195, 227, 255));
        renderRoundedRectF(cx + 1.5f, cy - 10.5f, 9.5f, 21.0f, 4.75f, makeRGBA(255, 69, 84, 255));

        const char *title = "Homebrew Menu";
        uint32_t tw = 0, th = 0;
        GetTextDimensions(interuiregular18, title, &tw, &th);
        DrawText(interuiregular18, 114, (uint32_t)(bar_cy + fontBaselineOffset(interuiregular18)), makeColorMuted(txt, dark ? 210 : 200), title);

        tag_x = 114.0f + (float)tw + 14.0f;
    }

    const char *tag_text = NULL;
    uint32_t tag_bg = dark ? makeRGBA(52, 54, 62, 255) : makeRGBA(218, 221, 228, 255);
    color_t tag_fg = txt;
    if (menuIsThemeMenuActive()) {
        tag_text = "Themes";
        tag_bg = makeRGBA(124, 92, 255, 255);
        tag_fg = MakeColor(255, 255, 255, 255);
    } else if (s_view == S2View_Groups) {
        tag_text = "Groups";
        tag_bg = makeRGBA(28, 178, 146, 255);
        tag_fg = MakeColor(255, 255, 255, 255);
    } else if (s_active_group >= 0 && s_active_group < switch2GroupsCount()) {
        tag_text = switch2GroupName(s_active_group);
        tag_bg = makeRGBA(28, 178, 146, 255);
        tag_fg = MakeColor(255, 255, 255, 255);
    } else if (s_favorites_only) {
        tag_text = "Favorites";
        tag_bg = makeRGBA(240, 162, 24, 255);
        tag_fg = MakeColor(255, 255, 255, 255);
    } else if (s_view == S2View_Grid) {
        tag_text = "All Software";
        tag_bg = makeRGBA(230, 40, 58, 255);
        tag_fg = MakeColor(255, 255, 255, 255);
    } else if (menu && strcmp(menu->dirname, menuGetRootPath()) != 0) {
        const char *slash = strrchr(menu->dirname, '/');
        tag_text = (slash && slash[1]) ? (slash + 1) : menu->dirname;
    }

    if (tag_text && tag_text[0]) {
        uint32_t pw = 0, ph = 0;
        GetTextDimensions(interuiregular14, tag_text, &pw, &ph);
        float pill_w = (float)pw + 22.0f;
        if (pill_w > 220.0f) pill_w = 220.0f;
        renderRoundedRectF(tag_x, bar_cy - 13.0f, pill_w, 26.0f, 13.0f, tag_bg);
        DrawTextTruncate(interuiregular14, (uint32_t)(tag_x + 11.0f), (uint32_t)(bar_cy + fontBaselineOffset(interuiregular14)),
                         tag_fg, tag_text, (uint32_t)(pill_w - 22.0f), "...");
    }

    /* Right status: [Applet Mode]  HH:MM  [Wi-Fi]  [Pct%] [Battery] */
    float right_x = 1232.0f;

    uint32_t batteryCharge = 100;
    bool isCharging = false;
    if (powerGetDetails(&batteryCharge, &isCharging)) {
        if (batteryCharge > 100) batteryCharge = 100;
        right_x -= 40.0f;
        drawHorizontalBattery(right_x, bar_cy - 9.5f, batteryCharge, isCharging, txt, dark);
        if (s_cfg.show_battery_pct) {
            char pctStr[16];
            snprintf(pctStr, sizeof(pctStr), "%u%%", (unsigned)batteryCharge);
            uint32_t bw = 0, bh = 0;
            GetTextDimensions(interuiregular18, pctStr, &bw, &bh);
            right_x -= ((float)bw + 10.0f);
            DrawText(interuiregular18, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuiregular18)), txt, pctStr);
            right_x -= 18.0f;
        } else {
            right_x -= 22.0f;
        }
    }

    bool netFlag = false, tempFlag = false;
    s32 temperature = 0;
    AssetId netId = AssetId_wifi_none_icon;
    if (statusGet(&netFlag, &netId, &tempFlag, &temperature) && netFlag) {
        assetsDataEntry *netData = NULL;
        assetsGetData(netId, &netData);
        if (netData) {
            int nw = netData->imageSize[0];
            int nh = netData->imageSize[1];
            right_x -= (float)nw;
            drawIconAlpha((int)right_x, (int)(bar_cy - (float)nh * 0.5f), nw, nh, netData->buffer, txt);
            right_x -= 20.0f;
        }
    }

    char timeStr[24];
    formatClockString(timeStr, sizeof(timeStr));
    uint32_t cw = 0, ch = 0;
    GetTextDimensions(interuimedium20, timeStr, &cw, &ch);
    right_x -= (float)cw;
    DrawText(interuimedium20, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuimedium20)), txt, timeStr);
    right_x -= 18.0f;

    #ifdef __SWITCH__
    AppletType at = appletGetAppletType();
    if (at != AppletType_Application && at != AppletType_SystemApplication) {
        const char *appletStr = "Applet Mode";
        uint32_t aw = 0, ah = 0;
        GetTextDimensions(interuiregular14, appletStr, &aw, &ah);
        float pw = (float)aw + 20.0f;
        right_x -= pw;
        renderRoundedRectF(right_x, bar_cy - 13.0f, pw, 26.0f, 13.0f, makeRGBA(225, 48, 66, 255));
        DrawText(interuiregular14, (uint32_t)(right_x + 10.0f), (uint32_t)(bar_cy + fontBaselineOffset(interuiregular14)),
                 MakeColor(255, 255, 255, 255), appletStr);
    }
    #endif

    renderSetAlphaScale(1.0f);
}

static void drawAppTile(menuEntry_s *me, float x, float y, float size, bool is_focused, float pop_amount) {
    bool dark = isDarkTheme();
    float launch_boost = (s_launching_entry && s_launching_entry == me) ? (s_launch_t * 0.12f) : 0.0f;
    float scale = (is_focused ? (1.0f + 0.026f * pop_amount) : 1.0f) + launch_boost;
    float draw_sz = size * scale;
    float dx = x - (draw_sz - size) * 0.5f;
    float dy = y - (draw_sz - size) * 0.5f;
    float radius = draw_sz * 0.072f;

    renderSoftShadowF(dx, dy + (is_focused ? 7.0f : 3.0f), draw_sz, draw_sz,
                      radius, is_focused ? 14.0f : 7.0f,
                      dark ? (is_focused ? 120 : 55) : (is_focused ? 65 : 30));

    uint32_t card_bg = dark ? makeRGBA(38, 40, 46, 255) : makeRGBA(255, 255, 255, 255);
    renderRoundedRectF(dx, dy, draw_sz, draw_sz, radius, card_bg);

    const uint8_t *img = NULL;
    enum RenderImageFormat fmt = RenderImageFormat_Rgb24Rounded;
    int img_w = 256, img_h = 256;
    const ThemeLayoutObject *largeobj = &themeCurrent.layoutObjects[ThemeLayoutId_MenuActiveEntryIcon];
    if (largeobj->size[0] > 0 && largeobj->size[1] > 0) {
        img_w = largeobj->size[0];
        img_h = largeobj->size[1];
    }

    if (me->icon_gfx) {
        img = me->icon_gfx;
        fmt = (me->icon_mode == IMAGE_MODE_RGB24) ? RenderImageFormat_Rgb24Rounded : RenderImageFormat_Rgba32Rounded;
    } else if (me->type == ENTRY_TYPE_FOLDER) {
        img = folder_icon_large;
        fmt = RenderImageFormat_Rgba32Rounded;
    } else if (me->type == ENTRY_TYPE_THEME) {
        img = theme_icon_large;
        fmt = RenderImageFormat_Rgba32Rounded;
    } else {
        img = invalid_icon_large;
        fmt = RenderImageFormat_Rgba32Rounded;
    }

    if (img) {
        renderImageScaledF(img, img_w, img_h, dx, dy, draw_sz, draw_sz, fmt, 0xffffffffu);
    }

    if (me->starred && me->type != ENTRY_TYPE_THEME) {
        float bx = dx + draw_sz - 22.0f;
        float by = dy + 22.0f;
        renderStarF(bx, by + 1.5f, 11.5f, makeRGBA(0, 0, 0, 125));
        renderStarF(bx, by, 10.5f, makeRGBA(255, 206, 56, 255));
    }

    if (is_focused) {
        float pad = 6.5f;
        uint32_t rc1 = 0, rc2 = 0;
        getFocusRingColors(&rc1, &rc2);
        renderSwitch2FocusRingF(dx - pad, dy - pad, draw_sz + pad * 2.0f, draw_sz + pad * 2.0f,
                                radius + pad, 4.0f, ringTimer(), rc1, rc2);
    }
}

static void drawAllSoftwareEndTile(float x, float y, float size, bool is_focused, float pop_amount) {
    bool dark = isDarkTheme();
    float scale = is_focused ? (1.0f + 0.068f * pop_amount) : 1.0f;
    float cx = x + size * 0.5f;
    float cy = y + size * 0.5f;
    float r = (size * 0.38f) * scale;

    uint32_t bg = dark ? makeRGBA(46, 48, 56, 255) : makeRGBA(255, 255, 255, 255);
    uint32_t fg = dark ? makeRGBA(225, 228, 236, 255) : makeRGBA(62, 66, 74, 255);

    renderSoftShadowF(cx - r, cy - r + 5.0f, r * 2.0f, r * 2.0f, r, is_focused ? 14.0f : 8.0f,
                      dark ? 95 : 45);
    renderCircleF(cx, cy, r, bg);

    float sq = r * 0.34f;
    float gap = r * 0.12f;
    float off = sq + gap * 0.5f;
    renderRoundedRectF(cx - off, cy - off, sq, sq, sq * 0.25f, fg);
    renderRoundedRectF(cx + gap * 0.5f, cy - off, sq, sq, sq * 0.25f, fg);
    renderRoundedRectF(cx - off, cy + gap * 0.5f, sq, sq, sq * 0.25f, fg);
    renderRoundedRectF(cx + gap * 0.5f, cy + gap * 0.5f, sq, sq, sq * 0.25f, fg);

    if (is_focused) {
        uint32_t rc1 = 0, rc2 = 0;
        getFocusRingColors(&rc1, &rc2);
        renderSwitch2CircleFocusRingF(cx, cy, r + 6.0f, 5.0f, ringTimer(), rc1, rc2);
    }
}

static void drawFocusedHeaderInfo(menuEntry_s *me, float center_x, float title_y, bool is_all_software_tile) {
    bool dark = isDarkTheme();
    color_t title_col = getAccentColor(dark);
    color_t muted = makeColorMuted(themeCurrent.textColor, dark ? 165 : 155);

    if (is_all_software_tile) {
        const char *label = "All Software";
        uint32_t tw = 0, th = 0;
        GetTextDimensions(interuimedium20, label, &tw, &th);
        float tx = center_x - (float)tw * 0.5f;
        if (tx < 48.0f) tx = 48.0f;
        if (tx + (float)tw > SCREEN_W - 48.0f) tx = SCREEN_W - 48.0f - (float)tw;
        DrawText(interuimedium20, (uint32_t)tx, (uint32_t)title_y, title_col, label);
        return;
    }

    if (!me) return;

    char titleBuf[ENTRY_NAMELENGTH + 16];
    snprintf(titleBuf, sizeof(titleBuf), "%s", me->name);

    uint32_t max_w = 620;
    uint32_t tw = 0, th = 0;
    GetTextDimensions(interuimedium20, titleBuf, &tw, &th);
    if (tw > max_w) tw = max_w;

    bool show_star = (me->starred && me->type != ENTRY_TYPE_THEME);
    bool show_cart = (me->type == ENTRY_TYPE_FILE);
    float icon_w = (show_star ? 24.0f : 0.0f) + (show_cart ? 22.0f : 0.0f);
    float total_w = icon_w + (float)tw;
    float tx = center_x - total_w * 0.5f;
    if (tx < 48.0f) tx = 48.0f;
    if (tx + total_w > SCREEN_W - 48.0f) tx = SCREEN_W - 48.0f - total_w;

    float cur_x = tx;
    if (show_star) {
        renderStarF(cur_x + 9.0f, title_y - 7.5f, 9.0f, makeRGBA(255, 206, 56, 255));
        cur_x += 24.0f;
    }
    if (show_cart) {
        uint32_t c_col = title_col.abgr | 0xff000000u;
        renderRoundedRectF(cur_x, title_y - 16.0f, 14.0f, 18.0f, 3.0f, c_col);
        renderRectF(cur_x + 3.5f, title_y - 4.0f, 7.0f, 2.0f, dark ? makeRGBA(24, 24, 26, 255) : makeRGBA(235, 235, 238, 255));
        cur_x += 22.0f;
    }

    DrawTextTruncate(interuimedium20, (uint32_t)cur_x, (uint32_t)title_y, title_col, titleBuf, max_w, "...");

    if (!s_cfg.show_subtitle)
        return;
    if (me->type != ENTRY_TYPE_FOLDER) {
        char subBuf[320];
        if (me->version[0] && me->author[0])
            snprintf(subBuf, sizeof(subBuf), "%s  \u00B7  v%s", me->author, me->version);
        else if (me->author[0])
            snprintf(subBuf, sizeof(subBuf), "%s", me->author);
        else if (me->version[0])
            snprintf(subBuf, sizeof(subBuf), "v%s", me->version);
        else
            subBuf[0] = 0;

        if (subBuf[0]) {
            uint32_t sw = 0, sh = 0;
            GetTextDimensions(interuiregular14, subBuf, &sw, &sh);
            if (sw > max_w) sw = max_w;
            float sx = center_x - (float)sw * 0.5f;
            if (sx < 48.0f) sx = 48.0f;
            if (sx + (float)sw > SCREEN_W - 48.0f) sx = SCREEN_W - 48.0f - (float)sw;
            DrawTextTruncate(interuiregular14, (uint32_t)sx, (uint32_t)(title_y + 24.0f), muted, subBuf, max_w, "...");
        }
    } else {
        const char *sub = "Folder";
        uint32_t sw = 0, sh = 0;
        GetTextDimensions(interuiregular14, sub, &sw, &sh);
        float sx = center_x - (float)sw * 0.5f;
        if (sx < 48.0f) sx = 48.0f;
        if (sx + (float)sw > SCREEN_W - 48.0f) sx = SCREEN_W - 48.0f - (float)sw;
        DrawText(interuiregular14, (uint32_t)sx, (uint32_t)(title_y + 24.0f), muted, sub);
    }
}

static void drawGroupTileSquare(menu_s *menu, int group_idx, float x, float y, float size, bool is_focused, float pop_amount) {
    bool dark = isDarkTheme();
    float scale = is_focused ? (1.0f + 0.026f * pop_amount) : 1.0f;
    float draw_sz = size * scale;
    float dx = x - (draw_sz - size) * 0.5f;
    float dy = y - (draw_sz - size) * 0.5f;
    float radius = draw_sz * 0.072f;

    renderSoftShadowF(dx, dy + (is_focused ? 7.0f : 3.0f), draw_sz, draw_sz,
                      radius, is_focused ? 14.0f : 7.0f,
                      dark ? (is_focused ? 120 : 55) : (is_focused ? 65 : 30));

    uint32_t card_bg = dark ? makeRGBA(42, 44, 52, 255) : makeRGBA(246, 248, 252, 255);
    renderRoundedRectF(dx, dy, draw_sz, draw_sz, radius, card_bg);

    /* 2x2 Mosaic of up to 4 app icons inside the square tile */
    menuEntry_s *icons[4] = { NULL, NULL, NULL, NULL };
    int icon_n = switch2GroupCollectIcons(group_idx, menu, icons, 4);
    int present_n = switch2GroupCountPresent(group_idx, menu);

    int img_w = 256, img_h = 256;
    const ThemeLayoutObject *largeobj = &themeCurrent.layoutObjects[ThemeLayoutId_MenuActiveEntryIcon];
    if (largeobj->size[0] > 0 && largeobj->size[1] > 0) {
        img_w = largeobj->size[0];
        img_h = largeobj->size[1];
    }

    float pad_in = draw_sz * 0.08f;
    float gap = draw_sz * 0.045f;
    float cell = (draw_sz - pad_in * 2.0f - gap) * 0.5f;
    uint32_t slot_bg = dark ? makeRGBA(58, 60, 70, 230) : makeRGBA(226, 230, 238, 240);

    for (int k = 0; k < 4; k++) {
        float sx = dx + pad_in + (float)(k % 2) * (cell + gap);
        float sy = dy + pad_in + (float)(k / 2) * (cell + gap);
        renderRoundedRectF(sx, sy, cell, cell, cell * 0.14f, slot_bg);
        if (k < icon_n && icons[k]) {
            menuEntry_s *me = icons[k];
            const uint8_t *img = me->icon_gfx ? me->icon_gfx : invalid_icon_large;
            enum RenderImageFormat fmt = (me->icon_gfx && me->icon_mode == IMAGE_MODE_RGB24)
                ? RenderImageFormat_Rgb24Rounded : RenderImageFormat_Rgba32Rounded;
            if (img)
                renderImageScaledF(img, img_w, img_h, sx, sy, cell, cell, fmt, 0xffffffffu);
        }
    }

    /* Count pill badge in bottom-right corner */
    char cntBuf[16];
    snprintf(cntBuf, sizeof(cntBuf), "%d", present_n);
    uint32_t cw = 0, ch = 0;
    GetTextDimensions(interuiregular14, cntBuf, &cw, &ch);
    float bw = (float)cw + 14.0f;
    if (bw < 24.0f) bw = 24.0f;
    float bh = 22.0f;
    float bx = dx + draw_sz - bw - 8.0f;
    float by = dy + draw_sz - bh - 8.0f;
    renderRoundedRectF(bx, by, bw, bh, bh * 0.5f, makeRGBA(28, 178, 146, 235));
    DrawText(interuiregular14, (uint32_t)(bx + (bw - (float)cw) * 0.5f),
             (uint32_t)(by + bh * 0.5f + fontBaselineOffset(interuiregular14)),
             MakeColor(255, 255, 255, 255), cntBuf);

    if (is_focused) {
        float pad = 6.5f;
        uint32_t rc1 = 0, rc2 = 0;
        getFocusRingColors(&rc1, &rc2);
        renderSwitch2FocusRingF(dx - pad, dy - pad, draw_sz + pad * 2.0f, draw_sz + pad * 2.0f,
                                radius + pad, 4.0f, ringTimer(), rc1, rc2);
    }
}

static void drawGroupHeaderInfo(menu_s *menu, int group_idx, float center_x, float title_y) {
    bool dark = isDarkTheme();
    color_t title_col = getAccentColor(dark);
    color_t muted = makeColorMuted(themeCurrent.textColor, dark ? 165 : 155);

    const char *gname = switch2GroupName(group_idx);
    uint32_t max_w = 620;
    uint32_t tw = 0, th = 0;
    GetTextDimensions(interuimedium20, gname, &tw, &th);
    if (tw > max_w) tw = max_w;
    float tx = center_x - (float)tw * 0.5f;
    if (tx < 48.0f) tx = 48.0f;
    if (tx + (float)tw > SCREEN_W - 48.0f) tx = SCREEN_W - 48.0f - (float)tw;
    DrawTextTruncate(interuimedium20, (uint32_t)tx, (uint32_t)title_y, title_col, gname, max_w, "...");

    if (!s_cfg.show_subtitle)
        return;
    int n = switch2GroupCountPresent(group_idx, menu);
    char subBuf[64];
    snprintf(subBuf, sizeof(subBuf), "Group  \u00B7  %d %s", n, n == 1 ? "app" : "apps");
    uint32_t sw = 0, sh = 0;
    GetTextDimensions(interuiregular14, subBuf, &sw, &sh);
    float sx = center_x - (float)sw * 0.5f;
    if (sx < 48.0f) sx = 48.0f;
    if (sx + (float)sw > SCREEN_W - 48.0f) sx = SCREEN_W - 48.0f - (float)sw;
    DrawText(interuiregular14, (uint32_t)sx, (uint32_t)(title_y + 24.0f), muted, subBuf);
}

static void drawHScrollbar(float x, float y, float w, float h, float scroll, float max_scroll, float view_frac, bool dragging) {
    if (!s_cfg.show_scrollbar || max_scroll <= 1.0f || w <= h)
        return;
    bool dark = isDarkTheme();
    float draw_h = dragging ? (h + 2.0f) : h;
    float draw_y = dragging ? (y - 1.0f) : y;
    float r = draw_h * 0.5f;
    uint32_t track_col = dark ? makeRGBA(255, 255, 255, dragging ? 56 : 36) : makeRGBA(0, 0, 0, dragging ? 42 : 28);
    uint32_t thumb_col = dragging
        ? (getAccentColor(dark).abgr | 0xff000000u)
        : (dark ? makeRGBA(220, 224, 234, 165) : makeRGBA(76, 80, 92, 150));

    if (view_frac < 0.14f) view_frac = 0.14f;
    if (view_frac > 0.85f) view_frac = 0.85f;
    float thumb_w = w * view_frac;
    if (thumb_w < 36.0f) thumb_w = 36.0f;
    if (thumb_w > w) thumb_w = w;

    float t = scroll / max_scroll;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float thumb_x = x + (w - thumb_w) * t;

    renderRoundedRectF(x, draw_y, w, draw_h, r, track_col);
    renderRoundedRectF(thumb_x, draw_y, thumb_w, draw_h, r, thumb_col);
}

static void drawVScrollbar(float x, float y, float w, float h, float scroll, float max_scroll, float view_frac, bool dragging) {
    if (!s_cfg.show_scrollbar || max_scroll <= 0.001f || h <= w)
        return;
    bool dark = isDarkTheme();
    float draw_w = dragging ? (w + 2.0f) : w;
    float draw_x = dragging ? (x - 1.0f) : x;
    float r = draw_w * 0.5f;
    uint32_t track_col = dark ? makeRGBA(255, 255, 255, dragging ? 56 : 36) : makeRGBA(0, 0, 0, dragging ? 42 : 28);
    uint32_t thumb_col = dragging
        ? (getAccentColor(dark).abgr | 0xff000000u)
        : (dark ? makeRGBA(220, 224, 234, 165) : makeRGBA(76, 80, 92, 150));

    if (view_frac < 0.14f) view_frac = 0.14f;
    if (view_frac > 0.85f) view_frac = 0.85f;
    float thumb_h = h * view_frac;
    if (thumb_h < 32.0f) thumb_h = 32.0f;
    if (thumb_h > h) thumb_h = h;

    float t = scroll / max_scroll;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float thumb_y = y + (h - thumb_h) * t;

    renderRoundedRectF(draw_x, y, draw_w, h, r, track_col);
    renderRoundedRectF(draw_x, thumb_y, draw_w, thumb_h, r, thumb_col);
}

static void drawCarouselView(menu_s *menu) {
    int gc = inlineGroupsCount();
    int content_slots = gc + s_visible_count;
    int total_slots = content_slots + (hasEndAllSoftwareTile() ? 1 : 0);

    if (content_slots == 0) {
        const char *msg = (s_active_group >= 0)
            ? "This group is empty. Press R on any app to add it here."
            : (s_favorites_only
                ? "No favorite apps yet. Press X on an app to add it to Favorites."
                : textGetString(StrId_NoAppsFound_Msg));
        uint32_t mw = 0, mh = 0;
        GetTextDimensions(interuiregular18, msg, &mw, &mh);
        DrawText(interuiregular18, (uint32_t)((SCREEN_W - (float)mw) * 0.5f), 315,
                 themeCurrent.textColor, msg);
        return;
    }

    float max_scroll = carouselMaxScroll();

    if (!s_touch_active) {
        if (fabsf(s_touch_vel_x) > 0.4f) {
            s_scroll_x -= s_touch_vel_x;
            s_touch_vel_x *= 0.88f;
            if (s_scroll_x < 0.0f) { s_scroll_x = 0.0f; s_touch_vel_x = 0.0f; }
            if (s_scroll_x > max_scroll) { s_scroll_x = max_scroll; s_touch_vel_x = 0.0f; }
        } else if (!s_touch_free_scroll) {
            s_touch_vel_x = 0.0f;
            float active_center = CAROUSEL_START_X + (float)s_sel * CAROUSEL_STRIDE + CAROUSEL_TILE_SZ * 0.5f;
            float target_scroll = active_center - SCREEN_W * 0.42f;
            if (target_scroll < 0.0f) target_scroll = 0.0f;
            if (target_scroll > max_scroll) target_scroll = max_scroll;
            s_scroll_x += (target_scroll - s_scroll_x) * 0.22f;
            if (fabsf(target_scroll - s_scroll_x) < 0.25f) s_scroll_x = target_scroll;
        } else {
            s_touch_vel_x = 0.0f;
        }
    }

    float slide_y = transSlideOffset();
    float tile_y = CAROUSEL_TILE_Y + slide_y;
    for (int i = 0; i < total_slots; i++) {
        float tx = CAROUSEL_START_X + (float)i * CAROUSEL_STRIDE - s_scroll_x;
        if (tx + CAROUSEL_TILE_SZ < -40.0f || tx > SCREEN_W + 40.0f)
            continue;
        bool is_active = (s_focus == S2Focus_Apps && i == s_sel);
        if (is_active)
            continue;
        const IntroTile it = introTile(i);
        float bx, by, bsz;
        introTileBox(tx, tile_y, CAROUSEL_TILE_SZ, &it, &bx, &by, &bsz);
        drawIntroTileDark(i, bx, by, bsz, bsz, bsz * 0.072f);
        renderSetAlphaScale(it.alpha);
        if (i < gc)
            drawGroupTileSquare(menu, i, bx, by, bsz, false, 0.0f);
        else if (i < content_slots)
            drawAppTile(s_visible[i - gc], bx, by, bsz, false, 0.0f);
        else
            drawAllSoftwareEndTile(bx, by, bsz, false, 0.0f);
        renderSetAlphaScale(1.0f);
    }

    if (s_focus == S2Focus_Apps && s_sel >= 0 && s_sel < total_slots) {
        float focused_x = CAROUSEL_START_X + (float)s_sel * CAROUSEL_STRIDE - s_scroll_x;
        const IntroTile it = introTile(s_sel);
        float bx, by, bsz;
        introTileBox(focused_x, tile_y, CAROUSEL_TILE_SZ, &it, &bx, &by, &bsz);
        drawIntroTileDark(s_sel, bx, by, bsz, bsz, bsz * 0.072f);
        renderSetAlphaScale(it.alpha);
        const float title_cx = bx + bsz * 0.5f;
        const float title_y = 152.0f + slide_y + it.dy;
        if (s_sel < gc) {
            drawGroupTileSquare(menu, s_sel, bx, by, bsz, true, s_app_pop);
            drawGroupHeaderInfo(menu, s_sel, title_cx, title_y);
        } else if (s_sel < content_slots) {
            drawAppTile(s_visible[s_sel - gc], bx, by, bsz, true, s_app_pop);
            drawFocusedHeaderInfo(s_visible[s_sel - gc], title_cx, title_y, false);
        } else {
            drawAllSoftwareEndTile(bx, by, bsz, true, s_app_pop);
            drawFocusedHeaderInfo(NULL, title_cx, title_y + 10.0f, true);
        }
        renderSetAlphaScale(1.0f);
    }

    if (max_scroll > 1.0f) {
        float view_frac = SCREEN_W / (SCREEN_W + max_scroll);
        drawHScrollbar(420.0f, 486.0f + slide_y, 440.0f, 5.0f, s_scroll_x, max_scroll, view_frac, s_sb_drag_mode == 1);
    }
}

static void drawGridView(menu_s *menu) {
    int gc = inlineGroupsCount();
    int content_slots = gc + s_visible_count;
    if (content_slots == 0) {
        drawCarouselView(menu);
        return;
    }

    if (s_sel >= content_slots) s_sel = content_slots - 1;
    int sel_row = s_sel / GRID_COLS;
    float max_scroll_y = gridMaxScrollY();
    if (!s_touch_active && !s_touch_free_scroll) {
        float target_y = (sel_row > 0) ? (float)(sel_row - 1) * GRID_STRIDE_Y : 0.0f;
        if (target_y > max_scroll_y) target_y = max_scroll_y;
        s_grid_scroll_y += (target_y - s_grid_scroll_y) * 0.22f;
    }

    float slide_y = transSlideOffset();
    for (int i = 0; i < content_slots; i++) {
        int col = i % GRID_COLS;
        int row = i / GRID_COLS;
        float tx = GRID_START_X + (float)col * GRID_STRIDE_X;
        float ty = GRID_START_Y + (float)row * GRID_STRIDE_Y - s_grid_scroll_y + slide_y;
        if (ty + GRID_TILE_SZ < GRID_CLIP_TOP - 20.0f || ty > GRID_CLIP_BOTTOM + 20.0f)
            continue;
        if (s_focus == S2Focus_Apps && i == s_sel)
            continue;
        const IntroTile it = introTile(i);
        float bx, by, bsz;
        introTileBox(tx, ty, GRID_TILE_SZ, &it, &bx, &by, &bsz);
        drawIntroTileDark(i, bx, by, bsz, bsz, bsz * 0.072f);
        renderSetAlphaScale(it.alpha);
        if (i < gc)
            drawGroupTileSquare(menu, i, bx, by, bsz, false, 0.0f);
        else
            drawAppTile(s_visible[i - gc], bx, by, bsz, false, 0.0f);
        renderSetAlphaScale(1.0f);
    }

    if (s_focus == S2Focus_Apps && s_sel >= 0 && s_sel < content_slots) {
        int col = s_sel % GRID_COLS;
        int row = s_sel / GRID_COLS;
        float tx = GRID_START_X + (float)col * GRID_STRIDE_X;
        float ty = GRID_START_Y + (float)row * GRID_STRIDE_Y - s_grid_scroll_y + slide_y;
        if (ty + GRID_TILE_SZ >= GRID_CLIP_TOP - 20.0f && ty <= GRID_CLIP_BOTTOM + 20.0f) {
            const IntroTile it = introTile(s_sel);
            float bx, by, bsz;
            introTileBox(tx, ty, GRID_TILE_SZ, &it, &bx, &by, &bsz);
            drawIntroTileDark(s_sel, bx, by, bsz, bsz, bsz * 0.072f);
            renderSetAlphaScale(it.alpha);
            if (s_sel < gc)
                drawGroupTileSquare(menu, s_sel, bx, by, bsz, true, s_app_pop);
            else
                drawAppTile(s_visible[s_sel - gc], bx, by, bsz, true, s_app_pop);
            renderSetAlphaScale(1.0f);
        }
    }

    /* Top & bottom occlusion bands (semi-transparent when wallpaper is active) */
    uint8_t band_a = switch2WallpaperIsLoaded() ? 205 : 255;
    uint32_t bg_band = (themeCurrent.backgroundColor.abgr & 0x00ffffffu) | ((uint32_t)band_a << 24);
    renderRectF(0.0f, 0.0f, SCREEN_W, GRID_CLIP_TOP, bg_band);
    renderRectF(0.0f, GRID_CLIP_BOTTOM, SCREEN_W, SCREEN_H - GRID_CLIP_BOTTOM, bg_band);

    if (s_focus == S2Focus_Apps && s_sel < content_slots) {
        if (s_sel < gc)
            drawGroupHeaderInfo(menu, s_sel, SCREEN_W * 0.5f, 112.0f);
        else
            drawFocusedHeaderInfo(s_visible[s_sel - gc], SCREEN_W * 0.5f, 112.0f, false);
    }

    if (max_scroll_y > 1.0f) {
        int total_rows = (content_slots + GRID_COLS - 1) / GRID_COLS;
        float view_frac = (total_rows > 0) ? (2.0f / (float)total_rows) : 1.0f;
        drawVScrollbar(1236.0f, GRID_CLIP_TOP + 10.0f, 6.0f,
                       (GRID_CLIP_BOTTOM - GRID_CLIP_TOP) - 20.0f,
                       s_grid_scroll_y, max_scroll_y, view_frac, s_sb_drag_mode == 2);
    }
}

static void drawGroupCard(menu_s *menu, int group_idx, float x, float y, bool is_focused, float pop_amount) {
    bool dark = isDarkTheme();
    bool is_new_card = (group_idx >= switch2GroupsCount());
    float scale = is_focused ? (1.0f + 0.028f * pop_amount) : 1.0f;
    float dw = GROUPS_CARD_W * scale;
    float dh = GROUPS_CARD_H * scale;
    float dx = x - (dw - GROUPS_CARD_W) * 0.5f;
    float dy = y - (dh - GROUPS_CARD_H) * 0.5f;
    float radius = 16.0f * scale;

    renderSoftShadowF(dx, dy + (is_focused ? 7.0f : 3.0f), dw, dh,
                      radius, is_focused ? 14.0f : 7.0f,
                      dark ? (is_focused ? 120 : 55) : (is_focused ? 65 : 30));

    uint32_t card_bg = dark ? makeRGBA(40, 42, 50, 248) : makeRGBA(255, 255, 255, 250);
    renderRoundedRectF(dx, dy, dw, dh, radius, card_bg);

    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 165 : 155);
    color_t accent = getAccentColor(dark);

    if (is_new_card) {
        float cx = dx + dw * 0.5f;
        float cy = dy + dh * 0.42f;
        uint32_t plus_col = is_focused ? (accent.abgr | 0xff000000u)
                                       : (dark ? makeRGBA(175, 180, 192, 255) : makeRGBA(110, 116, 128, 255));
        float arm = 22.0f * scale;
        float thick = 5.0f * scale;
        renderRoundedRectF(cx - arm, cy - thick * 0.5f, arm * 2.0f, thick, thick * 0.5f, plus_col);
        renderRoundedRectF(cx - thick * 0.5f, cy - arm, thick, arm * 2.0f, thick * 0.5f, plus_col);

        const char *lbl = "New Group";
        uint32_t lw = 0, lh = 0;
        GetTextDimensions(interuiregular18, lbl, &lw, &lh);
        DrawText(interuiregular18, (uint32_t)(cx - (float)lw * 0.5f),
                 (uint32_t)(dy + dh - 26.0f * scale), is_focused ? accent : muted, lbl);
    } else {
        /* 2x2 Mosaic of up to 4 app icons */
        menuEntry_s *icons[4] = { NULL, NULL, NULL, NULL };
        int icon_n = switch2GroupCollectIcons(group_idx, menu, icons, 4);
        int present_n = switch2GroupCountPresent(group_idx, menu);

        int img_w = 256, img_h = 256;
        const ThemeLayoutObject *largeobj = &themeCurrent.layoutObjects[ThemeLayoutId_MenuActiveEntryIcon];
        if (largeobj->size[0] > 0 && largeobj->size[1] > 0) {
            img_w = largeobj->size[0];
            img_h = largeobj->size[1];
        }

        float cell = 60.0f * scale;
        float gap = 8.0f * scale;
        float grid_w = cell * 2.0f + gap;
        float gx0 = dx + (dw - grid_w) * 0.5f;
        float gy0 = dy + 14.0f * scale;
        uint32_t slot_bg = dark ? makeRGBA(54, 56, 66, 220) : makeRGBA(234, 236, 242, 235);

        for (int k = 0; k < 4; k++) {
            float sx = gx0 + (float)(k % 2) * (cell + gap);
            float sy = gy0 + (float)(k / 2) * (cell + gap);
            renderRoundedRectF(sx, sy, cell, cell, 8.0f * scale, slot_bg);
            if (k < icon_n && icons[k]) {
                menuEntry_s *me = icons[k];
                const uint8_t *img = me->icon_gfx ? me->icon_gfx : invalid_icon_large;
                enum RenderImageFormat fmt = (me->icon_gfx && me->icon_mode == IMAGE_MODE_RGB24)
                    ? RenderImageFormat_Rgb24Rounded : RenderImageFormat_Rgba32Rounded;
                if (img)
                    renderImageScaledF(img, img_w, img_h, sx, sy, cell, cell, fmt, 0xffffffffu);
            }
        }

        /* Group name & app count footer inside card */
        float foot_y = dy + dh - 20.0f * scale;
        if (s_group_delete_armed == group_idx) {
            const char *warn = "Press Y to delete";
            uint32_t ww = 0, wh = 0;
            GetTextDimensions(interuiregular14, warn, &ww, &wh);
            DrawText(interuiregular14, (uint32_t)(dx + (dw - (float)ww) * 0.5f),
                     (uint32_t)foot_y, MakeColor(245, 76, 86, 255), warn);
        } else {
            char cntBuf[16];
            snprintf(cntBuf, sizeof(cntBuf), "%d", present_n);
            uint32_t cw = 0, ch = 0;
            GetTextDimensions(interuiregular14, cntBuf, &cw, &ch);
            float cnt_x = dx + dw - 16.0f * scale - (float)cw;
            DrawText(interuiregular14, (uint32_t)cnt_x, (uint32_t)foot_y, muted, cntBuf);

            float max_name_w = (cnt_x - (dx + 16.0f * scale)) - 8.0f;
            if (max_name_w < 40.0f) max_name_w = 40.0f;
            DrawTextTruncate(interuiregular14, (uint32_t)(dx + 16.0f * scale), (uint32_t)foot_y,
                             is_focused ? accent : txt, switch2GroupName(group_idx),
                             (uint32_t)max_name_w, "...");
        }
    }

    if (is_focused) {
        float pad = 6.0f;
        uint32_t rc1 = 0, rc2 = 0;
        getFocusRingColors(&rc1, &rc2);
        renderSwitch2FocusRingF(dx - pad, dy - pad, dw + pad * 2.0f, dh + pad * 2.0f,
                                radius + pad, 4.0f, ringTimer(), rc1, rc2);
    }
}

static void drawGroupsView(menu_s *menu) {
    int gcount = switch2GroupsCount();
    int total_cards = gcount + 1;
    if (s_group_sel >= total_cards) s_group_sel = total_cards - 1;
    if (s_group_sel < 0) s_group_sel = 0;

    int sel_row = s_group_sel / GROUPS_COLS;
    float max_scroll = groupsMaxScrollY();
    if (!s_touch_active && !s_touch_free_scroll) {
        float target_y = (sel_row > 0) ? (float)(sel_row - 1) * GROUPS_STRIDE_Y : 0.0f;
        if (target_y > max_scroll) target_y = max_scroll;
        s_groups_scroll_y += (target_y - s_groups_scroll_y) * 0.22f;
    }

    float slide_y = transSlideOffset();
    for (int i = 0; i < total_cards; i++) {
        int col = i % GROUPS_COLS;
        int row = i / GROUPS_COLS;
        float tx = GROUPS_START_X + (float)col * GROUPS_STRIDE_X;
        float ty = GROUPS_START_Y + (float)row * GROUPS_STRIDE_Y - s_groups_scroll_y + slide_y;
        if (ty + GROUPS_CARD_H < GROUPS_CLIP_TOP - 24.0f || ty > GROUPS_CLIP_BOT + 24.0f)
            continue;
        if (s_focus == S2Focus_Apps && i == s_group_sel)
            continue;
        /* The group cards keep their size; only the arrival offset and the
         * fade apply to them. */
        const IntroTile it = introTile(i);
        const float card_y = ty + it.dy;
        drawIntroTileDark(i, tx, card_y, GROUPS_CARD_W, GROUPS_CARD_H, 16.0f);
        renderSetAlphaScale(it.alpha);
        drawGroupCard(menu, i, tx, card_y, false, 0.0f);
        renderSetAlphaScale(1.0f);
    }

    if (s_focus == S2Focus_Apps && s_group_sel >= 0 && s_group_sel < total_cards) {
        int col = s_group_sel % GROUPS_COLS;
        int row = s_group_sel / GROUPS_COLS;
        float tx = GROUPS_START_X + (float)col * GROUPS_STRIDE_X;
        float ty = GROUPS_START_Y + (float)row * GROUPS_STRIDE_Y - s_groups_scroll_y + slide_y;
        if (ty + GROUPS_CARD_H >= GROUPS_CLIP_TOP - 24.0f && ty <= GROUPS_CLIP_BOT + 24.0f) {
            const IntroTile it = introTile(s_group_sel);
            const float card_y = ty + it.dy;
            drawIntroTileDark(s_group_sel, tx, card_y, GROUPS_CARD_W, GROUPS_CARD_H, 16.0f);
            renderSetAlphaScale(it.alpha);
            drawGroupCard(menu, s_group_sel, tx, card_y, true, s_app_pop);
            renderSetAlphaScale(1.0f);
        }
    }

    /* Top & bottom occlusion bands */
    uint8_t band_a = switch2WallpaperIsLoaded() ? 205 : 255;
    uint32_t bg_band = (themeCurrent.backgroundColor.abgr & 0x00ffffffu) | ((uint32_t)band_a << 24);
    renderRectF(0.0f, 0.0f, SCREEN_W, GROUPS_CLIP_TOP, bg_band);
    renderRectF(0.0f, GROUPS_CLIP_BOT, SCREEN_W, SCREEN_H - GROUPS_CLIP_BOT, bg_band);

    /* Centered header info for focused group */
    if (s_focus == S2Focus_Apps) {
        bool dark = isDarkTheme();
        color_t accent = getAccentColor(dark);
        color_t muted = makeColorMuted(themeCurrent.textColor, dark ? 165 : 155);
        char titleBuf[S2_GROUP_NAME_MAX + 32];
        char subBuf[96];
        if (s_group_sel < gcount) {
            snprintf(titleBuf, sizeof(titleBuf), "%s", switch2GroupName(s_group_sel));
            int n = switch2GroupCountPresent(s_group_sel, menu);
            snprintf(subBuf, sizeof(subBuf), "%d %s", n, n == 1 ? "app" : "apps");
        } else {
            snprintf(titleBuf, sizeof(titleBuf), "New Group");
            snprintf(subBuf, sizeof(subBuf), "Organize homebrew without moving SD files");
        }
        uint32_t tw = 0, th = 0, sw = 0, sh = 0;
        GetTextDimensions(interuimedium20, titleBuf, &tw, &th);
        if (tw > 620) tw = 620;
        DrawTextTruncate(interuimedium20, (uint32_t)(SCREEN_W * 0.5f - (float)tw * 0.5f), 108,
                         accent, titleBuf, 620, "...");
        GetTextDimensions(interuiregular14, subBuf, &sw, &sh);
        DrawText(interuiregular14, (uint32_t)(SCREEN_W * 0.5f - (float)sw * 0.5f), 130, muted, subBuf);
    }

    if (max_scroll > 1.0f) {
        int total_rows = (total_cards + GROUPS_COLS - 1) / GROUPS_COLS;
        float view_frac = (total_rows > 0) ? (2.0f / (float)total_rows) : 1.0f;
        drawVScrollbar(1236.0f, GROUPS_CLIP_TOP + 10.0f, 6.0f,
                       (GROUPS_CLIP_BOT - GROUPS_CLIP_TOP) - 20.0f,
                       s_groups_scroll_y, max_scroll, view_frac, s_sb_drag_mode == 3);
    }
}

static void drawGroupPickerOverlay(void) {
    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 165 : 155);
    color_t accent = getAccentColor(dark);
    uint32_t sep_col = dark ? makeRGBA(62, 64, 72, 220) : makeRGBA(212, 215, 222, 220);

    /* Dimmed full-screen backdrop */
    renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, makeRGBA(0, 0, 0, 150));

    /* Centered Switch 2 modal card */
    uint32_t modal_bg = dark ? makeRGBA(34, 36, 44, 252) : makeRGBA(248, 250, 254, 252);
    renderSoftShadowF(PICKER_X, PICKER_Y + 8.0f, PICKER_W, PICKER_H, 18.0f, 22.0f, 120);
    renderRoundedRectF(PICKER_X, PICKER_Y, PICKER_W, PICKER_H, 18.0f, modal_bg);

    DrawText(interuimedium20, (uint32_t)(PICKER_X + 28.0f), (uint32_t)(PICKER_Y + 42.0f), txt, "Add to Group");
    DrawTextTruncate(interuiregular14, (uint32_t)(PICKER_X + 28.0f), (uint32_t)(PICKER_Y + 66.0f),
                     muted, s_group_picker_name, (uint32_t)(PICKER_W - 56.0f), "...");
    renderRectF(PICKER_X + 20.0f, PICKER_Y + 82.0f, PICKER_W - 40.0f, 1.0f, sep_col);

    int gcount = switch2GroupsCount();
    int total_rows = gcount + 1; /* last row = "+ Create New Group" */
    if (s_group_picker_sel >= total_rows) s_group_picker_sel = total_rows - 1;
    if (s_group_picker_sel < 0) s_group_picker_sel = 0;
    if (s_group_picker_sel < s_group_picker_scroll) s_group_picker_scroll = s_group_picker_sel;
    if (s_group_picker_sel >= s_group_picker_scroll + PICKER_MAX_ROWS)
        s_group_picker_scroll = s_group_picker_sel - PICKER_MAX_ROWS + 1;
    if (s_group_picker_scroll < 0) s_group_picker_scroll = 0;

    int vis = total_rows - s_group_picker_scroll;
    if (vis > PICKER_MAX_ROWS) vis = PICKER_MAX_ROWS;

    float list_y0 = PICKER_Y + 94.0f;
    for (int r = 0; r < vis; r++) {
        int idx = s_group_picker_scroll + r;
        float ry = list_y0 + (float)r * PICKER_ROW_H;
        float rcy = ry + PICKER_ROW_H * 0.5f;
        bool focused = (idx == s_group_picker_sel);

        if (focused) {
            uint32_t row_bg = dark ? makeRGBA(52, 54, 64, 248) : makeRGBA(232, 238, 248, 250);
            renderRoundedRectF(PICKER_X + 18.0f, ry + 3.0f, PICKER_W - 36.0f, PICKER_ROW_H - 6.0f, 10.0f, row_bg);
            renderRoundedRectF(PICKER_X + 26.0f, ry + 11.0f, 4.0f, PICKER_ROW_H - 22.0f, 2.0f, accent.abgr | 0xff000000u);
        }

        if (idx < gcount) {
            bool member = switch2GroupContains(idx, s_group_picker_path);
            DrawTextTruncate(interuiregular18, (uint32_t)(PICKER_X + 42.0f),
                             (uint32_t)(rcy + fontBaselineOffset(interuiregular18)),
                             focused ? txt : makeColorMuted(txt, dark ? 215 : 205),
                             switch2GroupName(idx), (uint32_t)(PICKER_W - 180.0f), "...");

            const char *badge = member ? "In Group" : "Add";
            uint32_t bw = 0, bh = 0;
            GetTextDimensions(interuiregular14, badge, &bw, &bh);
            float bx = PICKER_X + PICKER_W - 34.0f - (float)bw;
            if (member) {
                renderRoundedRectF(bx - 10.0f, rcy - 12.0f, (float)bw + 20.0f, 24.0f, 12.0f,
                                   accent.abgr | 0xff000000u);
                DrawText(interuiregular14, (uint32_t)bx, (uint32_t)(rcy + fontBaselineOffset(interuiregular14)),
                         MakeColor(20, 22, 26, 255), badge);
            } else {
                DrawText(interuiregular14, (uint32_t)bx, (uint32_t)(rcy + fontBaselineOffset(interuiregular14)),
                         muted, badge);
            }
        } else {
            DrawText(interuiregular18, (uint32_t)(PICKER_X + 42.0f),
                     (uint32_t)(rcy + fontBaselineOffset(interuiregular18)),
                     accent, "+ Create New Group");
        }
    }

    renderRectF(PICKER_X + 20.0f, PICKER_Y + PICKER_H - 52.0f, PICKER_W - 40.0f, 1.0f, sep_col);
    DrawText(interuiregular14, (uint32_t)(PICKER_X + 28.0f), (uint32_t)(PICKER_Y + PICKER_H - 22.0f),
             muted, "A  Toggle / Create      B  Close");
}

static void drawPillIconSymbol(int idx, float cx, float cy, float scale, uint32_t fg, uint32_t hole_bg) {
    float s = scale * 1.15f;
    switch (idx) {
    case PILL_NETLOADER:
        renderNetloaderIconF(cx, cy, 17.5f * scale, fg);
        break;
    case PILL_FAVORITES:
        renderStarF(cx, cy, 14.5f * scale, fg);
        break;
    case PILL_ALL_SOFTWARE: {
        float sq = 9.0f * s;
        float gap = 3.6f * s;
        renderRoundedRectF(cx - sq - gap * 0.5f, cy - sq - gap * 0.5f, sq, sq, 2.4f * s, fg);
        renderRoundedRectF(cx + gap * 0.5f, cy - sq - gap * 0.5f, sq, sq, 2.4f * s, fg);
        renderRoundedRectF(cx - sq - gap * 0.5f, cy + gap * 0.5f, sq, sq, 2.4f * s, fg);
        renderRoundedRectF(cx + gap * 0.5f, cy + gap * 0.5f, sq, sq, 2.4f * s, fg);
        break;
    }
    case PILL_PLUGINS: {
        /* Crisp Switch 2 plugin/puzzle module icon (two interlocking blocks + pin) */
        renderRoundedRectF(cx - 10.0f * s, cy - 8.5f * s, 20.0f * s, 17.0f * s, 4.0f * s, fg);
        renderCircleF(cx, cy - 9.0f * s, 4.2f * s, fg);
        renderCircleF(cx + 10.2f * s, cy, 4.2f * s, fg);
        renderCircleF(cx - 10.0f * s, cy, 3.6f * s, hole_bg);
        break;
    }
    case PILL_THEMES:
        renderRoundedRectF(cx - 11.5f * s, cy - 9.0f * s, 16.0f * s, 12.5f * s, 3.2f * s, fg);
        renderRoundedRectF(cx - 4.0f * s, cy - 2.0f * s, 16.0f * s, 12.5f * s, 3.2f * s,
                           (fg & 0x00ffffffu) | 0xc8000000u);
        break;
    case PILL_SETTINGS:
        renderSettingsIconF(cx, cy, 16.5f * scale, fg);
        break;
    case PILL_EXIT:
        renderCircleF(cx, cy + 1.5f * s, 11.5f * s, fg);
        renderCircleF(cx, cy + 1.5f * s, 8.2f * s, hole_bg);
        renderRectF(cx - 4.5f * s, cy - 11.5f * s, 9.0f * s, 10.0f * s, hole_bg);
        renderRoundedRectF(cx - 1.8f * s, cy - 12.5f * s, 3.6f * s, 12.0f * s, 1.8f * s, fg);
        break;
    }
}

static void drawBottomPillBar(void) {
    bool dark = isDarkTheme();
    color_t accent = getAccentColor(dark);
    /* The cascade arrives as a white wash; the other styles just fade in. */
    const float dock_a = introDockAlpha();

    uint32_t pill_bg = dark ? makeRGBA(45, 45, 49, 245) : makeRGBA(255, 255, 255, 248);

    renderSetAlphaScale(dock_a);
    renderSoftShadowF(PILL_X, PILL_Y + 5.0f, PILL_W, PILL_H, PILL_H * 0.5f, 16.0f, dark ? 105 : 38);
    renderRoundedRectF(PILL_X, PILL_Y, PILL_W, PILL_H, PILL_H * 0.5f, pill_bg);
    renderSetAlphaScale(1.0f);

    uint32_t icon_colors[PILL_COUNT] = {
        makeRGBA(42, 206, 232, 255),
        makeRGBA(248, 178, 38, 255),
        makeRGBA(238, 66, 74, 255),
        makeRGBA(46, 212, 138, 255),
        makeRGBA(146, 114, 255, 255),
        dark ? makeRGBA(212, 214, 222, 255) : makeRGBA(82, 86, 96, 255),
        dark ? makeRGBA(212, 214, 222, 255) : makeRGBA(82, 86, 96, 255),
    };
    static const char *kPillLabels[PILL_COUNT] = {
        "Netloader", "Favorites", "All Software", "Plugins", "Themes", "Settings", "Exit",
    };

    uint32_t rc1 = 0, rc2 = 0;
    getFocusRingColors(&rc1, &rc2);

    /* The icons stay faint silhouettes while the bar is overexposed. */
    renderSetAlphaScale(introDockIcons() * dock_a);
    for (int i = 0; i < PILL_COUNT; i++) {
        float cx = pillButtonCenterX(i);
        float cy = PILL_CENTER_Y;
        bool focused = (s_focus == S2Focus_Pill && s_pill_idx == i);
        float scale = focused ? (1.0f + 0.10f * s_pill_pop) : 1.0f;
        float r = (PILL_BTN_RADIUS + 4.0f) * scale;

        if (focused) {
            uint32_t foc_bg = dark ? makeRGBA(58, 60, 68, 255) : makeRGBA(240, 244, 250, 255);
            renderCircleF(cx, cy, r, foc_bg);
            renderSwitch2CircleFocusRingF(cx, cy, r + 3.5f, 4.0f, ringTimer(), rc1, rc2);
        }

        uint32_t hole_bg = focused
            ? (dark ? makeRGBA(58, 60, 68, 255) : makeRGBA(240, 244, 250, 255))
            : pill_bg;
        drawPillIconSymbol(i, cx, cy, scale, icon_colors[i], hole_bg);

        bool is_toggled = (i == PILL_FAVORITES && s_favorites_only) ||
                          (i == PILL_ALL_SOFTWARE && s_view == S2View_Grid) ||
                          (i == PILL_THEMES && menuIsThemeMenuActive());
        if (is_toggled) {
            renderCircleF(cx, PILL_Y + PILL_H - 7.0f, 3.5f, accent.abgr | 0xff000000u);
        }

        if (focused) {
            const char *lbl = kPillLabels[i];
            uint32_t lw = 0, lh = 0;
            GetTextDimensions(interuiregular18, lbl, &lw, &lh);
            float lx = cx - (float)lw * 0.5f;
            float ly = PILL_Y + PILL_H + 28.0f;
            DrawText(interuiregular18, (uint32_t)lx, (uint32_t)ly, accent, lbl);
        }
    }
    renderSetAlphaScale(1.0f);

    /* The pop: the bar lands as overexposed white, burns through warm cream
     * and golden amber, then cools to the translucent glass above. */
    if (introRunning()) {
        const float cool = introDockCool();
        if (cool < 1.0f) {
            uint32_t wash;
            if (cool < 0.45f) {
                const float p = cool / 0.45f;
                wash = makeRGBA(255, (uint8_t)(255.0f - 18.0f * p),
                                (uint8_t)(255.0f - 40.0f * p), 255);
            } else {
                const float p = (cool - 0.45f) / 0.55f;
                wash = makeRGBA(255, (uint8_t)(237.0f - 90.0f * p),
                                (uint8_t)(215.0f - 155.0f * p),
                                (uint8_t)((1.0f - p) * 235.0f));
            }
            renderRoundedRectF(PILL_X, PILL_Y, PILL_W, PILL_H, PILL_H * 0.5f, wash);
        }
    }
}

static void drawBottomCommandStrip(menu_s *menu) {
    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 165 : 155);

    float jx = 50.0f, jy = 660.0f;
    uint32_t jc_col = dark ? makeRGBA(225, 227, 232, 255) : makeRGBA(62, 65, 74, 255);
    uint32_t led_on = makeRGBA(130, 235, 65, 255);
    uint32_t led_off = dark ? makeRGBA(76, 78, 86, 255) : makeRGBA(185, 188, 196, 255);
    renderRectF(jx, jy + 2.0f, 4.0f, 4.0f, led_on);
    renderRectF(jx, jy + 9.0f, 4.0f, 4.0f, led_off);
    renderRectF(jx, jy + 16.0f, 4.0f, 4.0f, led_off);
    renderRectF(jx, jy + 23.0f, 4.0f, 4.0f, led_off);
    renderRoundedRectF(jx + 12.0f, jy, 12.0f, 30.0f, 5.5f, jc_col);
    renderRoundedRectF(jx + 27.0f, jy, 12.0f, 30.0f, 5.5f, jc_col);
    uint32_t bg_cut = themeCurrent.backgroundColor.abgr | 0xff000000u;
    renderCircleF(jx + 18.0f, jy + 9.0f, 2.5f, bg_cut);
    renderCircleF(jx + 33.0f, jy + 19.0f, 2.5f, bg_cut);

    char infoBuf[PATH_MAX + 64];
    if (menuIsThemeMenuActive()) {
        snprintf(infoBuf, sizeof(infoBuf), "Themes (%d)", s_visible_count);
    } else if (s_view == S2View_Groups) {
        int gc = switch2GroupsCount();
        snprintf(infoBuf, sizeof(infoBuf), "Groups (%d)", gc);
    } else if (s_active_group >= 0 && s_active_group < switch2GroupsCount()) {
        snprintf(infoBuf, sizeof(infoBuf), "%s (%d)", switch2GroupName(s_active_group), s_visible_count);
    } else if (s_favorites_only) {
        snprintf(infoBuf, sizeof(infoBuf), "Favorites (%d)", s_visible_count);
    } else {
        snprintf(infoBuf, sizeof(infoBuf), "%d apps", s_visible_count);
    }
    DrawTextTruncate(interuiregular14, 104, 681, muted, infoBuf, 400, "...");

    float rx = 1232.0f;
    const uint32_t y_txt = 682;

    #define DRAW_PROMPT(glyph, label) do { \
        uint32_t lw_ = 0, lh_ = 0, gw_ = 0, gh_ = 0; \
        GetTextDimensions(interuiregular18, (label), &lw_, &lh_); \
        GetTextDimensions(interuiregular18, (glyph), &gw_, &gh_); \
        rx -= (float)lw_; \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (label)); \
        rx -= ((float)gw_ + 6.0f); \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (glyph)); \
        rx -= 26.0f; \
    } while (0)

    if (s_focus == S2Focus_Pill) {
        DRAW_PROMPT(themeCurrent.buttonAText, "Select");
        DRAW_PROMPT(themeCurrent.buttonBText, "Back");
    } else if (s_view == S2View_Groups) {
        int gcount = switch2GroupsCount();
        DRAW_PROMPT(themeCurrent.buttonAText, (s_group_sel < gcount) ? "Open" : "Create");
        if (s_group_sel < gcount) {
            DRAW_PROMPT(themeCurrent.buttonXText, "Rename");
            DRAW_PROMPT(themeCurrent.buttonYText, (s_group_delete_armed == s_group_sel) ? "Confirm Delete" : "Delete");
        }
        DRAW_PROMPT(themeCurrent.buttonBText, "Back");
    } else {
        int gc = inlineGroupsCount();
        int content_slots = gc + s_visible_count;
        if (content_slots > 0) {
            if (s_sel == content_slots) {
                DRAW_PROMPT(themeCurrent.buttonAText, "All Software");
            } else if (s_sel < gc) {
                DRAW_PROMPT(themeCurrent.buttonAText, "Open");
                DRAW_PROMPT(themeCurrent.buttonXText, "Rename");
            } else {
                menuEntry_s *me = s_visible[s_sel - gc];
                const char *a_label = (me->type == ENTRY_TYPE_THEME) ? "Apply" :
                                      (me->type == ENTRY_TYPE_FOLDER) ? "Open" : "Launch";
                DRAW_PROMPT(themeCurrent.buttonAText, a_label);
                if (me->type != ENTRY_TYPE_THEME) {
                    DRAW_PROMPT(themeCurrent.buttonXText, me->starred ? "Unstar" : "Star");
                }
                if (me->type == ENTRY_TYPE_FILE && !menuIsThemeMenuActive()) {
                    DRAW_PROMPT("R", "Group");
                }
            }
        }
        bool show_back = menuIsThemeMenuActive() || s_view == S2View_Grid || s_favorites_only ||
                         s_active_group >= 0 ||
                         (menu && strcmp(menu->dirname, "sdmc:/") != 0 && strcmp(menu->dirname, "/") != 0);
        if (show_back) {
            DRAW_PROMPT(themeCurrent.buttonBText, "Back");
        }
        if (!menuIsThemeMenuActive()) {
            DRAW_PROMPT("L", "Groups");
            DRAW_PROMPT(themeCurrent.buttonYText, "Netloader");
        }
    }
    #undef DRAW_PROMPT
}

/* --- Sidebar Settings Model & UI ------------------------------------------ */

static int getCategoryItems(S2SettingsCat cat, int *out_ids) {
    int n = 0;
    if (cat == S2Cat_General) {
        out_ids[n++] = SET_DEFAULT_VIEW;
        out_ids[n++] = SET_SORT_ORDER;
        out_ids[n++] = SET_SHOW_GROUPS_HOME;
        out_ids[n++] = SET_HIDE_GROUPED;
        out_ids[n++] = SET_HIDE_FOLDERS;
        out_ids[n++] = SET_SHOW_SUBTITLE;
        out_ids[n++] = SET_BATTERY_PCT;
        out_ids[n++] = SET_CLOCK_FORMAT;
        out_ids[n++] = SET_TRANSITIONS;
        out_ids[n++] = SET_RELOAD_KAIHEN;
        out_ids[n++] = SET_RESET_DEFAULTS;
    } else if (cat == S2Cat_Appearance) {
        out_ids[n++] = SET_THEME;
        out_ids[n++] = SET_WALLPAPER;
        out_ids[n++] = SET_WALLPAPER_DIM;
        out_ids[n++] = SET_SHOW_HEADER;
        out_ids[n++] = SET_SHOW_SCROLLBAR;
        out_ids[n++] = SET_OPENING;
        out_ids[n++] = SET_RING_SPEED;
        out_ids[n++] = SET_ACCENT_PRESET;
        if (s_cfg.accent_preset == ACCENT_CUSTOM_RGB) {
            out_ids[n++] = SET_CUSTOM_R;
            out_ids[n++] = SET_CUSTOM_G;
            out_ids[n++] = SET_CUSTOM_B;
        }
    } else if (cat == S2Cat_Audio) {
        out_ids[n++] = SET_SOUNDS;
        out_ids[n++] = SET_SFX_PACK;
        out_ids[n++] = SET_SFX_VOL;
        out_ids[n++] = SET_BGM_TRACK;
        out_ids[n++] = SET_BGM_VOL;
    } else if (cat == S2Cat_BootVideo) {
        out_ids[n++] = SET_BOOT_VIDEO;
        out_ids[n++] = SET_BOOT_VIDEO_CLIP;
        out_ids[n++] = SET_BOOT_VIDEO_AUDIO;
        out_ids[n++] = SET_BOOT_VIDEO_VOL;
        out_ids[n++] = SET_BOOT_VIDEO_PREVIEW;
    }
    return n;
}

static const char *settingLabel(int id) {
    switch (id) {
    case SET_DEFAULT_VIEW:       return "Default View";
    case SET_SORT_ORDER:         return "Sort Order";
    case SET_SHOW_GROUPS_HOME:   return "Show Groups on Home";
    case SET_HIDE_GROUPED:       return "Hide Grouped Apps";
    case SET_HIDE_FOLDERS:       return "Hide Folders";
    case SET_SHOW_SUBTITLE:      return "Show Author & Version";
    case SET_BATTERY_PCT:        return "Battery Percentage";
    case SET_CLOCK_FORMAT:       return "Clock Format";
    case SET_TRANSITIONS:        return "Transitions";
    case SET_RELOAD_KAIHEN:      return "Reload kaiHEN";
    case SET_RESET_DEFAULTS:     return "Reset to Defaults";
    case SET_THEME:              return "Theme";
    case SET_WALLPAPER:          return "Wallpaper";
    case SET_WALLPAPER_DIM:      return "Wallpaper Dimming";
    case SET_SHOW_HEADER:        return "Header Logo & Title";
    case SET_SHOW_SCROLLBAR:     return "Scrollbars";
    case SET_OPENING:            return "Opening Transition";
    case SET_RING_SPEED:         return "Focus Border Speed";
    case SET_ACCENT_PRESET:      return "Focus & Accent Color";
    case SET_CUSTOM_R:           return "Custom Red";
    case SET_CUSTOM_G:           return "Custom Green";
    case SET_CUSTOM_B:           return "Custom Blue";
    case SET_SOUNDS:             return "UI Sounds";
    case SET_SFX_PACK:           return "Sound Pack (.zip)";
    case SET_SFX_VOL:            return "SFX Volume";
    case SET_BGM_TRACK:          return "Background Music";
    case SET_BGM_VOL:            return "BGM Volume";
    case SET_BOOT_VIDEO:         return "Boot Video";
    case SET_BOOT_VIDEO_CLIP:    return "Boot Video Clip";
    case SET_BOOT_VIDEO_AUDIO:   return "Clip Audio";
    case SET_BOOT_VIDEO_VOL:     return "Clip Volume";
    case SET_BOOT_VIDEO_PREVIEW: return "Preview Clip";
    default:                     return "";
    }
}

static void formatSettingValue(int id, char *buf, size_t sz) {
    switch (id) {
    case SET_DEFAULT_VIEW: {
        static const char *kViews[4] = {
            "Carousel", "All Software", "Favorites (Carousel)", "Favorites (Grid)"
        };
        int idx = (s_cfg.default_view >= 0 && s_cfg.default_view < 4) ? s_cfg.default_view : 0;
        snprintf(buf, sz, "%s", kViews[idx]);
        break;
    }
    case SET_SORT_ORDER:
        snprintf(buf, sz, "%s", s_cfg.sort_order ? "Alphabetical" : "Favorites First");
        break;
    case SET_SHOW_GROUPS_HOME:
        snprintf(buf, sz, "%s", s_cfg.show_groups_home ? "On" : "Off");
        break;
    case SET_HIDE_GROUPED:
        snprintf(buf, sz, "%s", s_cfg.hide_grouped ? "On" : "Off");
        break;
    case SET_SHOW_SUBTITLE:
        snprintf(buf, sz, "%s", s_cfg.show_subtitle ? "On" : "Off");
        break;
    case SET_BATTERY_PCT:
        snprintf(buf, sz, "%s", s_cfg.show_battery_pct ? "On" : "Off");
        break;
    case SET_CLOCK_FORMAT:
        snprintf(buf, sz, "%s", s_cfg.clock_12h ? "12-Hour" : "24-Hour");
        break;
    case SET_TRANSITIONS:
        snprintf(buf, sz, "%s", s_cfg.transitions == 0 ? "Slide & Fade" : (s_cfg.transitions == 1 ? "Fade" : "Instant"));
        break;
    case SET_SHOW_HEADER:
        snprintf(buf, sz, "%s", s_cfg.show_header ? "Show" : "Hidden");
        break;
    case SET_SHOW_SCROLLBAR:
        snprintf(buf, sz, "%s", s_cfg.show_scrollbar ? "Show" : "Hidden");
        break;
    case SET_HIDE_FOLDERS:
        snprintf(buf, sz, "%s", s_cfg.hide_folders ? "Hidden" : "Show");
        break;
    case SET_BOOT_VIDEO:
        snprintf(buf, sz, "%s",
                 s_cfg.boot_video == Switch2BootVideo_Always ? "Always" :
                 (s_cfg.boot_video == Switch2BootVideo_Never ? "Never" : "First Opening"));
        break;
    case SET_BOOT_VIDEO_CLIP:
        if (switch2BootVideoClipCount() == 0)
            snprintf(buf, sz, "None found");
        else if (strcmp(s_cfg.boot_video_clip, SWITCH2_BOOTVIDEO_RANDOM) == 0)
            snprintf(buf, sz, "Random");
        else
            snprintf(buf, sz, "%s", switch2BootVideoActiveClipName());
        break;
    case SET_BOOT_VIDEO_AUDIO:
        snprintf(buf, sz, "%s", s_cfg.boot_video_audio ? "On" : "Off");
        break;
    case SET_BOOT_VIDEO_PREVIEW:
        snprintf(buf, sz, "%s",
                 switch2BootVideoClipCount() > 0 ? "Press A to play" : "Drop a video in bootvideo/");
        break;
    case SET_RELOAD_KAIHEN:
        snprintf(buf, sz, "Press A to reload");
        break;
    case SET_RESET_DEFAULTS:
        snprintf(buf, sz, "%s", s_reset_armed ? "Press A again to confirm" : "Reset");
        break;
    case SET_THEME:
        snprintf(buf, sz, "%s", s_cfg.theme_mode == 1 ? "Basic Light" : (s_cfg.theme_mode == 2 ? "Basic Dark" : "Auto (System)"));
        break;
    case SET_WALLPAPER:
        snprintf(buf, sz, "%s", s_cfg.wallpaper[0] ? s_cfg.wallpaper : "None");
        break;
    case SET_WALLPAPER_DIM:
        snprintf(buf, sz, "%d%%", s_cfg.wallpaper_dim);
        break;
    case SET_RING_SPEED:
        snprintf(buf, sz, "%s", s_cfg.ring_speed == 0 ? "Slow" : (s_cfg.ring_speed == 1 ? "Normal" : (s_cfg.ring_speed == 2 ? "Fast" : "Static")));
        break;
    case SET_ACCENT_PRESET: {
        static const char *kNames[ACCENT_COUNT] = {
            "Iridescent", "Neon Cyan", "Switch 2 Red", "Electric Violet", "Gold", "Emerald", "Custom RGB"
        };
        int idx = (s_cfg.accent_preset >= 0 && s_cfg.accent_preset < ACCENT_COUNT) ? s_cfg.accent_preset : 0;
        snprintf(buf, sz, "%s", kNames[idx]);
        break;
    }
    case SET_CUSTOM_R:
        snprintf(buf, sz, "%d", s_cfg.custom_r);
        break;
    case SET_CUSTOM_G:
        snprintf(buf, sz, "%d", s_cfg.custom_g);
        break;
    case SET_CUSTOM_B:
        snprintf(buf, sz, "%d", s_cfg.custom_b);
        break;
    case SET_SOUNDS:
        snprintf(buf, sz, "%s", s_cfg.ui_sounds ? "On" : "Off");
        break;
    case SET_SFX_PACK:
        snprintf(buf, sz, "%s", s_cfg.sfx_pack[0] ? s_cfg.sfx_pack : "Built-in (Switch 2)");
        break;
    case SET_SFX_VOL:
        snprintf(buf, sz, "%d%%", s_cfg.sfx_volume);
        break;
    case SET_BGM_TRACK:
        if (!s_cfg.bgm_track[0]) snprintf(buf, sz, "Off");
        else if (strcmp(s_cfg.bgm_track, "__PACK__") == 0) snprintf(buf, sz, "Sound Pack BGM");
        else if (strcmp(s_cfg.bgm_track, "__RANDOM__") == 0) snprintf(buf, sz, "Random");
        else snprintf(buf, sz, "%s", s_cfg.bgm_track);
        break;
    case SET_BGM_VOL:
        snprintf(buf, sz, "%d%%", s_cfg.bgm_volume);
        break;
    case SET_BOOT_VIDEO_VOL:
        snprintf(buf, sz, "%d%%", s_cfg.boot_video_vol);
        break;
    case SET_OPENING: {
        static const char *kNames[OPENING_COUNT] = {
            "Staged", "Fade", "Slide Up", "Zoom", "Instant"
        };
        int idx = (s_cfg.opening >= 0 && s_cfg.opening < OPENING_COUNT) ? s_cfg.opening : 0;
        snprintf(buf, sz, "%s", kNames[idx]);
        break;
    }
    default:
        buf[0] = '\0';
        break;
    }
}

static void cycleMediaSelection(char *current, char list[MAX_MEDIA_FILES][MEDIA_NAME_MAX], int count, int delta) {
    int cur = -1;
    if (current[0]) {
        for (int i = 0; i < count; i++) {
            if (strcmp(current, list[i]) == 0) { cur = i; break; }
        }
    }
    int total = count + 1; /* 0 = None/Built-in, 1..count = list[i-1] */
    int idx = (cur + 1 + delta + total) % total;
    if (idx == 0) current[0] = '\0';
    else {
        strncpy(current, list[idx - 1], MEDIA_NAME_MAX - 1);
        current[MEDIA_NAME_MAX - 1] = '\0';
    }
}

static void cycleBgmSelection(int delta) {
    /* Options: 0=Off, [optional Pack BGM], [optional Random], tracks... */
    char opts[MAX_MEDIA_FILES + 3][MEDIA_NAME_MAX];
    memset(opts, 0, sizeof(opts));
    int n = 0;
    n++; /* index 0 = "" (Off) */
    if (s_cfg.sfx_pack[0] && switch2SfxPackHasBgm()) {
        snprintf(opts[n++], MEDIA_NAME_MAX, "__PACK__");
    }
    if (s_bgm_track_count > 0) {
        snprintf(opts[n++], MEDIA_NAME_MAX, "__RANDOM__");
    }
    for (int i = 0; i < s_bgm_track_count; i++) {
        snprintf(opts[n++], MEDIA_NAME_MAX, "%.127s", s_bgm_tracks[i]);
    }

    int cur = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(s_cfg.bgm_track, opts[i]) == 0) { cur = i; break; }
    }
    int next = (cur + delta + n) % n;
    strncpy(s_cfg.bgm_track, opts[next], MEDIA_NAME_MAX - 1);
    s_cfg.bgm_track[MEDIA_NAME_MAX - 1] = '\0';
}

/* Cycles through discovered video clips and Random without starting playback. */
static void cycleBootVideoClip(int delta) {
    const int clips = switch2BootVideoClipCount();
    if (clips <= 0)
        return;

    const int total = clips + 1; /* last entry is Random */
    int cur = 0;
    if (s_cfg.boot_video_clip[0]) {
        if (strcmp(s_cfg.boot_video_clip, SWITCH2_BOOTVIDEO_RANDOM) == 0) {
            cur = clips;
        } else {
            for (int i = 0; i < clips; i++) {
                if (strcmp(s_cfg.boot_video_clip, switch2BootVideoClipName(i)) == 0) {
                    cur = i;
                    break;
                }
            }
        }
    }

    const int next = (cur + delta + total) % total;
    if (next == clips)
        snprintf(s_cfg.boot_video_clip, sizeof(s_cfg.boot_video_clip), "%s", SWITCH2_BOOTVIDEO_RANDOM);
    else
        snprintf(s_cfg.boot_video_clip, sizeof(s_cfg.boot_video_clip), "%s", switch2BootVideoClipName(next));

    switch2BootVideoSelectClip(s_cfg.boot_video_clip);
}

static void changeSettingById(int id, int delta, bool is_a_press) {
    if (id != SET_RESET_DEFAULTS)
        s_reset_armed = false;

    switch (id) {
    case SET_DEFAULT_VIEW:
        s_cfg.default_view = (s_cfg.default_view + delta + 4) % 4;
        s_prev_view = (s_cfg.default_view == 1 || s_cfg.default_view == 3) ? S2View_Grid : S2View_Carousel;
        s_favorites_only = (s_cfg.default_view == 2 || s_cfg.default_view == 3);
        s_active_group = -1;
        s_sel = 0;
        s_scroll_x = 0.0f;
        s_grid_scroll_y = 0.0f;
        break;
    case SET_SORT_ORDER:
        s_cfg.sort_order = s_cfg.sort_order ? 0 : 1;
        break;
    case SET_SHOW_GROUPS_HOME:
        s_cfg.show_groups_home = s_cfg.show_groups_home ? 0 : 1;
        s_sel = 0;
        s_scroll_x = 0.0f;
        s_grid_scroll_y = 0.0f;
        break;
    case SET_HIDE_GROUPED:
        s_cfg.hide_grouped = s_cfg.hide_grouped ? 0 : 1;
        break;
    case SET_SHOW_SUBTITLE:
        s_cfg.show_subtitle = s_cfg.show_subtitle ? 0 : 1;
        break;
    case SET_BATTERY_PCT:
        s_cfg.show_battery_pct = s_cfg.show_battery_pct ? 0 : 1;
        break;
    case SET_CLOCK_FORMAT:
        s_cfg.clock_12h = s_cfg.clock_12h ? 0 : 1;
        break;
    case SET_TRANSITIONS:
        s_cfg.transitions = (s_cfg.transitions + delta + 3) % 3;
        break;
    case SET_SHOW_HEADER:
        s_cfg.show_header = s_cfg.show_header ? 0 : 1;
        break;
    case SET_SHOW_SCROLLBAR:
        s_cfg.show_scrollbar = s_cfg.show_scrollbar ? 0 : 1;
        break;
    case SET_HIDE_FOLDERS:
        s_cfg.hide_folders = s_cfg.hide_folders ? 0 : 1;
        s_sel = 0;
        s_scroll_x = 0.0f;
        s_grid_scroll_y = 0.0f;
        rebuildVisibleList(menuGetCurrent());
        break;
    case SET_BOOT_VIDEO:
        s_cfg.boot_video = (s_cfg.boot_video + delta + 3) % 3;
        switch2BootVideoSetMode(s_cfg.boot_video);
        break;
    case SET_BOOT_VIDEO_CLIP:
        cycleBootVideoClip(delta);
        break;
    case SET_BOOT_VIDEO_AUDIO:
        s_cfg.boot_video_audio = s_cfg.boot_video_audio ? 0 : 1;
        switch2BootVideoSetAudio(s_cfg.boot_video_audio != 0, s_cfg.boot_video_vol);
        break;
    case SET_BOOT_VIDEO_PREVIEW:
        if (!is_a_press) return;
        if (!switch2BootVideoPreview(s_cfg.boot_video_clip))
            switch2SfxPlay(S2Sfx_Back);
        return;
    case SET_RELOAD_KAIHEN:
        if (!is_a_press) return;
        switch2SfxPlay(S2Sfx_Confirm);
        switch2ReloadAsk();
        return;
    case SET_RESET_DEFAULTS:
        if (!is_a_press) return;
        if (!s_reset_armed) {
            s_reset_armed = true;
            switch2SfxPlay(S2Sfx_Pill);
            return;
        }
        s_reset_armed = false;
        s_opening_changed = false;
        s_cfg = kDefaultCfg;
        s_prev_view = S2View_Carousel;
        s_favorites_only = false;
        s_active_group = -1;
        s_sel = 0;
        s_scroll_x = 0.0f;
        s_grid_scroll_y = 0.0f;
        switch2ApplyThemeSetting();
        switch2ApplyWallpaper();
        switch2ApplySfxPack();
        switch2ApplyBgm();
        switch2BootVideoSetMode(s_cfg.boot_video);
        switch2BootVideoSetAudio(s_cfg.boot_video_audio != 0, s_cfg.boot_video_vol);
        switch2BootVideoSelectClip(s_cfg.boot_video_clip);
        switch2SettingsSave();
        switch2SfxPlay(S2Sfx_Confirm);
        return;
    case SET_THEME:
        s_cfg.theme_mode = (s_cfg.theme_mode + delta + 3) % 3;
        switch2ApplyThemeSetting();
        break;
    case SET_WALLPAPER:
        cycleMediaSelection(s_cfg.wallpaper, s_wallpapers, s_wallpaper_count, delta);
        switch2ApplyWallpaper();
        break;
    case SET_WALLPAPER_DIM:
        s_cfg.wallpaper_dim += delta * 10;
        if (s_cfg.wallpaper_dim < 0) s_cfg.wallpaper_dim = 0;
        if (s_cfg.wallpaper_dim > 80) s_cfg.wallpaper_dim = 80;
        break;
    case SET_RING_SPEED:
        s_cfg.ring_speed = (s_cfg.ring_speed + delta + 4) % 4;
        break;
    case SET_ACCENT_PRESET:
        s_cfg.accent_preset = (s_cfg.accent_preset + delta + ACCENT_COUNT) % ACCENT_COUNT;
        break;
    case SET_CUSTOM_R:
        s_cfg.custom_r += delta * 15;
        if (s_cfg.custom_r < 0) s_cfg.custom_r = 0;
        if (s_cfg.custom_r > 255) s_cfg.custom_r = 255;
        break;
    case SET_CUSTOM_G:
        s_cfg.custom_g += delta * 15;
        if (s_cfg.custom_g < 0) s_cfg.custom_g = 0;
        if (s_cfg.custom_g > 255) s_cfg.custom_g = 255;
        break;
    case SET_CUSTOM_B:
        s_cfg.custom_b += delta * 15;
        if (s_cfg.custom_b < 0) s_cfg.custom_b = 0;
        if (s_cfg.custom_b > 255) s_cfg.custom_b = 255;
        break;
    case SET_OPENING:
        s_cfg.opening = (s_cfg.opening + delta + OPENING_COUNT) % OPENING_COUNT;
        s_opening_changed = true;
        break;
    case SET_SOUNDS:
        s_cfg.ui_sounds = s_cfg.ui_sounds ? 0 : 1;
        switch2SfxSetEnabled(s_cfg.ui_sounds != 0);
        break;
    case SET_SFX_PACK:
        cycleMediaSelection(s_cfg.sfx_pack, s_sfx_packs, s_sfx_pack_count, delta);
        switch2ApplySfxPack();
        break;
    case SET_SFX_VOL:
        s_cfg.sfx_volume += delta * 10;
        if (s_cfg.sfx_volume < 0) s_cfg.sfx_volume = 0;
        if (s_cfg.sfx_volume > 100) s_cfg.sfx_volume = 100;
        switch2SfxSetVolume(s_cfg.sfx_volume);
        break;
    case SET_BGM_TRACK:
        cycleBgmSelection(delta);
        switch2ApplyBgm();
        break;
    case SET_BGM_VOL:
        s_cfg.bgm_volume += delta * 10;
        if (s_cfg.bgm_volume < 0) s_cfg.bgm_volume = 0;
        if (s_cfg.bgm_volume > 100) s_cfg.bgm_volume = 100;
        switch2BgmSetVolume(s_cfg.bgm_volume);
        break;
    case SET_BOOT_VIDEO_VOL:
        s_cfg.boot_video_vol += delta * 10;
        if (s_cfg.boot_video_vol < 0) s_cfg.boot_video_vol = 0;
        if (s_cfg.boot_video_vol > 100) s_cfg.boot_video_vol = 100;
        switch2BootVideoSetAudio(s_cfg.boot_video_audio != 0, s_cfg.boot_video_vol);
        break;
    }

    switch2SettingsSave();
    switch2SfxPlay(S2Sfx_Confirm);
}

#define SETTINGS_SIDEBAR_X  56.0f
#define SETTINGS_SIDEBAR_W  260.0f
#define SETTINGS_CAT_Y0     118.0f
#define SETTINGS_CAT_H      50.0f
#define SETTINGS_CAT_GAP    6.0f

#define SETTINGS_LIST_X     388.0f
#define SETTINGS_LIST_Y     116.0f
#define SETTINGS_LIST_W     828.0f
#define SETTINGS_ROW_H      64.0f
#define SETTINGS_MAX_ROWS   8

static float transEase(void) {
    float t = s_trans_t;
    if (t >= 1.0f) return 1.0f;
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

static float transSlideOffset(void) {
    if (s_cfg.transitions != 0 || s_trans_t >= 1.0f)
        return 0.0f;
    return (1.0f - transEase()) * 44.0f;
}

static void triggerTransition(void) {
    s_trans_t = (s_cfg.transitions == 2) ? 1.0f : 0.0f;
}

/* --- Launch sequence ------------------------------------------------------
 * One clock, s_intro_t in seconds, drives the whole opening. It starts when
 * the boot clip ends, or at once when there is none.
 *   0.00  only the base colour
 *   0.15  the wallpaper starts rising
 *   0.55  the dock pops in as an overexposed white bar
 *   0.85  the first tile snaps in as a dark recessed cutout
 *   1.10  the wallpaper has finished rising
 *   1.25  the status bar fades in
 *   1.60  the dock has cooled to its resting glass look
 *   3.40  the last staggered tile has bloomed
 * The dock and the status bar carry their own stage; everything else is a
 * plain ramp, so a single function per element is enough.
 */
#define INTRO_DOCK_IN      0.55f
#define INTRO_DOCK_OUT     1.60f
#define INTRO_TILE_IN      0.85f
#define INTRO_TILE_STAGGER 0.35f
#define INTRO_TILE_SNAP    0.30f
#define INTRO_TILE_BLOOM   0.55f
#define INTRO_TILE_LIMIT   5
#define INTRO_BG_IN        0.15f
#define INTRO_BG_OUT       1.10f
#define INTRO_BAR_IN       1.25f
#define INTRO_BAR_OUT      1.80f
#define INTRO_TOTAL        3.40f

/* The styles other than the cascade share one set of timings: the background
 * leads, the tiles follow, the dock and the status bar come last. */
#define INTRO_ALT_BG_IN    0.05f
#define INTRO_ALT_BG_OUT   0.55f
#define INTRO_ALT_TILE_IN  0.10f
#define INTRO_ALT_TILE_OUT 0.60f
#define INTRO_ALT_MOVE     0.50f   /* how long a tile takes to reach its place */
#define INTRO_ALT_DOCK_IN  0.30f
#define INTRO_ALT_DOCK_OUT 0.90f
#define INTRO_ALT_BAR_IN   0.45f
#define INTRO_ALT_BAR_OUT  1.00f
#define INTRO_SLIDE_DIST   48.0f   /* logical px a tile rises from */
#define INTRO_ZOOM_FROM    0.84f

/* Cubic ease-out ramp from 0 to 1 between start and end. */
static float introRamp(float start, float end) {
    if (s_intro_t <= start)
        return 0.0f;
    if (s_intro_t >= end)
        return 1.0f;
    const float p = (s_intro_t - start) / (end - start);
    const float inv = 1.0f - p;
    return 1.0f - inv * inv * inv;
}

static bool introRunning(void) {
    return s_intro_t < INTRO_TOTAL;
}

/* Only the cascade uses the dark cutouts and the dock wash; every other style
 * is a straight arrival. */
static bool introIsStaged(void) {
    return s_cfg.opening == OPENING_STAGED;
}

static float introBackgroundAlpha(void) {
    if (s_cfg.opening == OPENING_INSTANT)
        return 1.0f;
    if (introIsStaged())
        return introRamp(INTRO_BG_IN, INTRO_BG_OUT);
    return introRamp(INTRO_ALT_BG_IN, INTRO_ALT_BG_OUT);
}

static float introTopBarAlpha(void) {
    switch (s_cfg.opening) {
    case OPENING_INSTANT: return 1.0f;
    case OPENING_STAGED:  return introRamp(INTRO_BAR_IN, INTRO_BAR_OUT);
    case OPENING_SLIDE:   return introRamp(0.50f, 1.05f);
    case OPENING_ZOOM:    return introRamp(0.45f, 1.00f);
    default:              return introRamp(INTRO_ALT_BAR_IN, INTRO_ALT_BAR_OUT);
    }
}

/* Dock: 0 = overexposed white, 1 = the resting glass look. */
static float introDockCool(void) {
    if (!introIsStaged())
        return 1.0f;   /* no wash to burn off */
    return introRamp(INTRO_DOCK_IN, INTRO_DOCK_OUT);
}

/* The icons stay faint silhouettes until the wash has burned off. */
static float introDockIcons(void) {
    if (!introIsStaged())
        return 1.0f;
    return introRamp(INTRO_DOCK_IN + 0.25f, INTRO_DOCK_OUT);
}

/* The whole bar, for the styles that fade in rather than pop. */
static float introDockAlpha(void) {
    switch (s_cfg.opening) {
    case OPENING_INSTANT: return 1.0f;
    case OPENING_STAGED:  return 1.0f;   /* the wash covers its arrival */
    case OPENING_SLIDE:   return introRamp(0.35f, 0.95f);
    case OPENING_ZOOM:    return introRamp(0.30f, 0.90f);
    default:              return introRamp(INTRO_ALT_DOCK_IN, INTRO_ALT_DOCK_OUT);
    }
}

/* Tiles: each slot starts a little later than the one before it. */
static float introTileStart(int slot) {
    if (slot < 0)
        slot = 0;
    if (slot > INTRO_TILE_LIMIT)
        slot = INTRO_TILE_LIMIT;
    return INTRO_TILE_IN + (float)slot * INTRO_TILE_STAGGER;
}

/* The staggered arrival that the slide and zoom styles share. */
static float introTileArrive(int slot) {
    const float start = introTileStart(slot) + INTRO_ALT_TILE_IN;
    return introRamp(start, start + INTRO_ALT_MOVE);
}

/* 1 while the tile is the dark recessed cutout, 0 once that has cleared. */
static float introTileDark(int slot) {
    if (!introIsStaged())
        return 0.0f;
    const float start = introTileStart(slot);
    return 1.0f - introRamp(start, start + INTRO_TILE_SNAP);
}

/* 0 before the tile is there at all, 1 once it has fully arrived. */
static float introTileFrost(int slot) {
    switch (s_cfg.opening) {
    case OPENING_INSTANT:
        return 1.0f;
    case OPENING_STAGED: {
        const float start = introTileStart(slot) + INTRO_TILE_SNAP;
        return introRamp(start, start + INTRO_TILE_BLOOM);
    }
    case OPENING_SLIDE:
    case OPENING_ZOOM:
        return introTileArrive(slot);
    default:
        return introRamp(INTRO_ALT_TILE_IN, INTRO_ALT_TILE_OUT);
    }
}

static IntroTile introTile(int slot) {
    IntroTile t = { 0.0f, 1.0f, introTileFrost(slot) };
    if (s_cfg.opening == OPENING_SLIDE) {
        t.dy = (1.0f - introTileArrive(slot)) * INTRO_SLIDE_DIST;
    } else if (s_cfg.opening == OPENING_ZOOM) {
        t.scale = INTRO_ZOOM_FROM + (1.0f - INTRO_ZOOM_FROM) * introTileArrive(slot);
    }
    return t;
}

/* Places a tile: it shrinks about its own centre and drops in from below, so
 * the neutral case hands back exactly the box that was passed in. */
static void introTileBox(float x, float y, float size, const IntroTile *t,
                         float *ox, float *oy, float *osz) {
    const float s = size * t->scale;
    *osz = s;
    *ox = x + (size - s) * 0.5f;
    *oy = y + (size - s) * 0.5f + t->dy;
}

/* The recessed cutout a tile is first seen as. */
static void drawIntroTileDark(int slot, float x, float y, float w, float h, float radius) {
    const float dark = introTileDark(slot);
    if (dark <= 0.0f)
        return;
    renderRoundedRectF(x, y, w, h, radius, makeRGBA(12, 9, 7, (uint8_t)(dark * 210.0f)));
}

static void drawSettingsView(void) {
    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 160 : 150);
    color_t accent = getAccentColor(dark);
    uint32_t sep_col = dark ? makeRGBA(62, 64, 72, 220) : makeRGBA(212, 215, 222, 220);

    /* Subtle frosted backdrop over custom wallpaper so Settings stays super crisp */
    if (switch2WallpaperIsLoaded()) {
        uint32_t veil = (themeCurrent.backgroundColor.abgr & 0x00ffffffu) | ((uint32_t)(dark ? 195 : 210) << 24);
        renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, veil);
    }

    const float bar_cy = 50.0f;
    renderSettingsIconF(74.0f, bar_cy, 18.0f, txt.abgr | 0xff000000u);
    DrawText(interuimedium20, 108, (uint32_t)(bar_cy + fontBaselineOffset(interuimedium20)), txt, "Settings");

    /* Right status: Clock + [Pct%] + Battery */
    float right_x = 1232.0f;
    uint32_t batteryCharge = 100;
    bool isCharging = false;
    if (powerGetDetails(&batteryCharge, &isCharging)) {
        if (batteryCharge > 100) batteryCharge = 100;
        right_x -= 40.0f;
        drawHorizontalBattery(right_x, bar_cy - 9.5f, batteryCharge, isCharging, txt, dark);
        if (s_cfg.show_battery_pct) {
            char pctStr[16];
            snprintf(pctStr, sizeof(pctStr), "%u%%", (unsigned)batteryCharge);
            uint32_t bw = 0, bh = 0;
            GetTextDimensions(interuiregular18, pctStr, &bw, &bh);
            right_x -= ((float)bw + 10.0f);
            DrawText(interuiregular18, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuiregular18)), txt, pctStr);
            right_x -= 18.0f;
        } else {
            right_x -= 22.0f;
        }
    }
    char timeStr[24];
    formatClockString(timeStr, sizeof(timeStr));
    uint32_t cw = 0, ch = 0;
    GetTextDimensions(interuimedium20, timeStr, &cw, &ch);
    right_x -= (float)cw;
    DrawText(interuimedium20, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuimedium20)), txt, timeStr);

    /* Dividers */
    renderRectF(42.0f, 92.0f, SCREEN_W - 84.0f, 1.0f, sep_col);
    renderRectF(344.0f, 114.0f, 1.0f, 514.0f, sep_col);

    /* Left Sidebar Categories */
    static const char *kCatNames[S2Cat_Count] = { "General", "Appearance", "Audio", "Boot Video" };
    for (int c = 0; c < S2Cat_Count; c++) {
        float cy = SETTINGS_CAT_Y0 + (float)c * (SETTINGS_CAT_H + SETTINGS_CAT_GAP);
        bool active = (c == (int)s_settings_cat);
        if (active) {
            uint32_t cat_bg = dark ? makeRGBA(44, 46, 54, 245) : makeRGBA(246, 248, 252, 250);
            renderRoundedRectF(SETTINGS_SIDEBAR_X, cy, SETTINGS_SIDEBAR_W, SETTINGS_CAT_H, 10.0f, cat_bg);
            renderRoundedRectF(SETTINGS_SIDEBAR_X + 10.0f, cy + 11.0f, 4.5f, 28.0f, 2.25f, accent.abgr | 0xff000000u);
        }
        DrawText(interuimedium20, (uint32_t)(SETTINGS_SIDEBAR_X + 30.0f),
                 (uint32_t)(cy + SETTINGS_CAT_H * 0.5f + fontBaselineOffset(interuimedium20)),
                 active ? accent : makeColorMuted(txt, dark ? 200 : 190), kCatNames[c]);
    }

    /* Live Preview Card & Category Info in lower-left sidebar */
    if (s_settings_cat == S2Cat_Appearance) {
        float px = 64.0f, py = 354.0f, pw = 244.0f, ph = 132.0f;
        renderSoftShadowF(px, py + 4.0f, pw, ph, 12.0f, 10.0f, dark ? 95 : 40);
        renderRoundedRectF(px, py, pw, ph, 12.0f, themeCurrent.backgroundColor.abgr | 0xff000000u);
        if (switch2WallpaperIsLoaded()) {
            switch2WallpaperDrawRect(px + 2.0f, py + 2.0f, pw - 4.0f, ph - 4.0f, s_cfg.wallpaper_dim);
        }
        /* Mini focused tile preview with live ring color */
        float tx = px + pw * 0.5f - 28.0f;
        float ty = py + ph * 0.5f - 28.0f;
        renderRoundedRectF(tx, ty, 56.0f, 56.0f, 8.0f, dark ? makeRGBA(52, 54, 64, 255) : makeRGBA(255, 255, 255, 255));
        uint32_t rc1 = 0, rc2 = 0;
        getFocusRingColors(&rc1, &rc2);
        renderSwitch2FocusRingF(tx - 4.0f, ty - 4.0f, 64.0f, 64.0f, 11.0f, 3.0f, ringTimer(), rc1, rc2);
        DrawText(interuiregular14, (uint32_t)px, (uint32_t)(py + ph + 22.0f), muted, "Live Preview");
    } else if (s_settings_cat == S2Cat_Audio) {
        char info1[64], info2[64];
        snprintf(info1, sizeof(info1), "Sound Packs: %d .zip", s_sfx_pack_count);
        snprintf(info2, sizeof(info2), "BGM Tracks: %d", s_bgm_track_count);
        DrawText(interuiregular14, 68, 368, muted, info1);
        DrawText(interuiregular14, 68, 392, muted, info2);
        DrawText(interuiregular14, 68, 426, muted, "Put files in:");
        DrawText(interuiregular14, 68, 448, muted, "config/nx-hbmenu/sfx/");
        DrawText(interuiregular14, 68, 470, muted, "config/nx-hbmenu/bgm/");
    } else if (s_settings_cat == S2Cat_BootVideo) {
        char info1[64];
        snprintf(info1, sizeof(info1), "Videos: %d", switch2BootVideoClipCount());
        DrawText(interuiregular14, 68, 368, muted, info1);
        DrawText(interuiregular14, 68, 402, muted, "Put videos in:");
        DrawText(interuiregular14, 68, 424, muted, "config/nx-hbmenu/bootvideo/");
        DrawText(interuiregular14, 68, 456, muted, "MP4 / MKV / MOV / WEBM");
    }

    DrawText(interuiregular14, 68, 550, muted, "Switch 2 HOME UI v3.0.1");
    DrawText(interuiregular14, 68, 572, muted, "by ImDella");
    DrawText(interuiregular14, 68, 594, muted, "Base: ouncebrew / switchbrew");
    DrawText(interuiregular14, 68, 616, muted, "Saved automatically to SD");

    /* Right Settings List */
    int items[32];
    int count = getCategoryItems(s_settings_cat, items);
    if (s_settings_sel >= count) s_settings_sel = count > 0 ? count - 1 : 0;
    if (s_settings_sel < s_settings_scroll) s_settings_scroll = s_settings_sel;
    if (s_settings_sel >= s_settings_scroll + SETTINGS_MAX_ROWS)
        s_settings_scroll = s_settings_sel - SETTINGS_MAX_ROWS + 1;
    if (s_settings_scroll < 0) s_settings_scroll = 0;

    int vis = count - s_settings_scroll;
    if (vis > SETTINGS_MAX_ROWS) vis = SETTINGS_MAX_ROWS;

    float y_off = transSlideOffset();
    for (int row = 0; row < vis; row++) {
        int idx = s_settings_scroll + row;
        int id = items[idx];
        float ry = SETTINGS_LIST_Y + (float)row * SETTINGS_ROW_H + y_off;
        float rcy = ry + SETTINGS_ROW_H * 0.5f;
        bool focused = (idx == s_settings_sel);

        if (row > 0)
            renderRectF(SETTINGS_LIST_X + 12.0f, ry, SETTINGS_LIST_W - 24.0f, 1.0f, sep_col);

        if (focused) {
            uint32_t row_bg = dark ? makeRGBA(44, 46, 54, 245) : makeRGBA(255, 255, 255, 250);
            renderRoundedRectF(SETTINGS_LIST_X, ry + 4.0f, SETTINGS_LIST_W, SETTINGS_ROW_H - 8.0f, 12.0f, row_bg);
            renderRoundedRectF(SETTINGS_LIST_X + 10.0f, ry + 16.0f, 4.5f, SETTINGS_ROW_H - 32.0f, 2.25f, accent.abgr | 0xff000000u);
        }

        DrawText(interuiregular18, (uint32_t)(SETTINGS_LIST_X + 28.0f),
                 (uint32_t)(rcy + fontBaselineOffset(interuiregular18)),
                 focused ? txt : makeColorMuted(txt, dark ? 220 : 210), settingLabel(id));

        char rawVal[160];
        formatSettingValue(id, rawVal, sizeof(rawVal));
        char valBuf[192];
        if (focused && id != SET_RESET_DEFAULTS && id != SET_BOOT_VIDEO_PREVIEW && id != SET_RELOAD_KAIHEN)
            snprintf(valBuf, sizeof(valBuf), "\u25C2  %s  \u25B8", rawVal);
        else
            snprintf(valBuf, sizeof(valBuf), "%s", rawVal);

        uint32_t vw = 0, vh = 0;
        GetTextDimensions(interuiregular18, valBuf, &vw, &vh);
        uint32_t max_vw = 360;
        if (vw > max_vw) vw = max_vw;
        color_t val_col = focused ? accent : muted;
        if (id == SET_RESET_DEFAULTS && s_reset_armed)
            val_col = MakeColor(245, 76, 86, 255);

        float val_x = SETTINGS_LIST_X + SETTINGS_LIST_W - 26.0f - (float)vw;
        DrawTextTruncate(interuiregular18, (uint32_t)val_x,
                         (uint32_t)(rcy + fontBaselineOffset(interuiregular18)), val_col, valBuf, max_vw, "...");

        /* Color swatch dot next to Accent / Custom RGB rows */
        if (id == SET_ACCENT_PRESET && s_cfg.accent_preset != ACCENT_IRIDESCENT) {
            renderCircleF(val_x - 16.0f, rcy, 8.0f, accent.abgr | 0xff000000u);
        } else if (id == SET_CUSTOM_R || id == SET_CUSTOM_G || id == SET_CUSTOM_B) {
            uint32_t bar_col = (id == SET_CUSTOM_R) ? makeRGBA(235, 68, 78, 255) :
                               (id == SET_CUSTOM_G) ? makeRGBA(68, 215, 118, 255) :
                                                      makeRGBA(68, 152, 245, 255);
            int val_i = (id == SET_CUSTOM_R) ? s_cfg.custom_r : (id == SET_CUSTOM_G ? s_cfg.custom_g : s_cfg.custom_b);
            float bx = val_x - 140.0f;
            renderRoundedRectF(bx, rcy - 4.0f, 120.0f, 8.0f, 4.0f, sep_col);
            renderRoundedRectF(bx, rcy - 4.0f, 120.0f * ((float)val_i / 255.0f), 8.0f, 4.0f, bar_col);
        }
    }

    if (count > SETTINGS_MAX_ROWS) {
        drawVScrollbar(SETTINGS_LIST_X + SETTINGS_LIST_W + 10.0f, SETTINGS_LIST_Y + 6.0f, 6.0f,
                       (float)SETTINGS_MAX_ROWS * SETTINGS_ROW_H - 12.0f,
                       (float)s_settings_scroll, (float)(count - SETTINGS_MAX_ROWS),
                       (float)SETTINGS_MAX_ROWS / (float)count, s_sb_drag_mode == 4);
    }

    /* Footer bar */
    renderRectF(42.0f, 644.0f, SCREEN_W - 84.0f, 1.0f, sep_col);
    DrawText(interuiregular14, 64, 680, muted, "L / R  Switch Category");

    float rx = 1232.0f;
    const uint32_t y_txt = 682;
    #define DRAW_SET_PROMPT(glyph, label) do { \
        uint32_t lw_ = 0, lh_ = 0, gw_ = 0, gh_ = 0; \
        GetTextDimensions(interuiregular18, (label), &lw_, &lh_); \
        GetTextDimensions(interuiregular18, (glyph), &gw_, &gh_); \
        rx -= (float)lw_; \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (label)); \
        rx -= ((float)gw_ + 6.0f); \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (glyph)); \
        rx -= 28.0f; \
    } while (0)

    DRAW_SET_PROMPT(themeCurrent.buttonAText, "Change");
    DRAW_SET_PROMPT(themeCurrent.buttonBText, "Back");
    #undef DRAW_SET_PROMPT
}

#define MODAL_W 620.0f
#define MODAL_H 256.0f
#define MODAL_X ((SCREEN_W - MODAL_W) * 0.5f)
#define MODAL_Y ((SCREEN_H - MODAL_H) * 0.5f)

/* Word-wraps text cleanly across up to max_lines within max_w logical pixels. */
static void drawTextWrapped(u32 font, uint32_t x, uint32_t y, color_t col,
                            const char *text, uint32_t max_w, uint32_t line_h, int max_lines) {
    if (!text || !text[0] || max_lines <= 0 || max_w == 0)
        return;

    const char *p = text;
    for (int line = 0; line < max_lines && *p; line++) {
        while (*p == ' ') p++;
        if (!*p) break;

        if (line == max_lines - 1) {
            DrawTextTruncate(font, x, y + (uint32_t)line * line_h, col, p, max_w, "...");
            break;
        }

        /* Find the longest prefix of p that fits within max_w */
        size_t len = strlen(p);
        size_t best_len = 0;
        size_t last_space = 0;
        char buf[256];

        for (size_t i = 1; i <= len && i < sizeof(buf) - 1; i++) {
            if (p[i - 1] == '\n') {
                best_len = i - 1;
                last_space = i - 1;
                break;
            }
            buf[i - 1] = p[i - 1];
            buf[i] = '\0';
            uint32_t tw = 0, th = 0;
            GetTextDimensions(font, buf, &tw, &th);
            if (tw > max_w)
                break;
            best_len = i;
            if (p[i - 1] == ' ')
                last_space = i - 1;
        }

        size_t emit_len = best_len;
        size_t advance = best_len;
        if (best_len < len) {
            if (p[best_len] == '\n') {
                emit_len = best_len;
                advance = best_len + 1;
            } else if (last_space > 0 && p[best_len] != ' ') {
                emit_len = last_space;
                advance = last_space + 1;
            } else if (emit_len == 0) {
                emit_len = 1;
                advance = 1;
            }
        }

        if (emit_len >= sizeof(buf)) emit_len = sizeof(buf) - 1;
        memcpy(buf, p, emit_len);
        buf[emit_len] = '\0';
        DrawText(font, x, y + (uint32_t)line * line_h, col, buf);
        p += advance;
    }
}

static void drawPluginsView(void) {
    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 160 : 150);
    color_t accent = getAccentColor(dark);
    uint32_t sep_col = dark ? makeRGBA(62, 64, 72, 220) : makeRGBA(212, 215, 222, 220);

    if (switch2WallpaperIsLoaded()) {
        uint32_t veil = (themeCurrent.backgroundColor.abgr & 0x00ffffffu) | ((uint32_t)(dark ? 195 : 210) << 24);
        renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, veil);
    }

    const float bar_cy = 50.0f;
    uint32_t icon_col = makeRGBA(46, 212, 138, 255);
    uint32_t bg_cut = themeCurrent.backgroundColor.abgr | 0xff000000u;
    drawPillIconSymbol(PILL_PLUGINS, 74.0f, bar_cy, 1.0f, icon_col, bg_cut);
    DrawText(interuimedium20, 108, (uint32_t)(bar_cy + fontBaselineOffset(interuimedium20)), txt, "Plugins");

    /* Connection status badge in header */
    bool connected = switch2PluginsConnected();
    const char *conn_lbl = connected ? "kaiHEN 1.0" : "kaiHEN 1.0+ Required";
    uint32_t conn_bg = connected ? makeRGBA(34, 178, 118, 255) : makeRGBA(225, 56, 72, 255);
    uint32_t cw0 = 0, ch0 = 0;
    GetTextDimensions(interuiregular14, conn_lbl, &cw0, &ch0);
    float pill_w = (float)cw0 + 22.0f;
    renderRoundedRectF(214.0f, bar_cy - 13.0f, pill_w, 26.0f, 13.0f, conn_bg);
    DrawText(interuiregular14, 225, (uint32_t)(bar_cy + fontBaselineOffset(interuiregular14)),
             MakeColor(255, 255, 255, 255), conn_lbl);

    /* Right status: Clock + [Pct%] + Battery */
    float right_x = 1232.0f;
    uint32_t batteryCharge = 100;
    bool isCharging = false;
    if (powerGetDetails(&batteryCharge, &isCharging)) {
        if (batteryCharge > 100) batteryCharge = 100;
        right_x -= 40.0f;
        drawHorizontalBattery(right_x, bar_cy - 9.5f, batteryCharge, isCharging, txt, dark);
        if (s_cfg.show_battery_pct) {
            char pctStr[16];
            snprintf(pctStr, sizeof(pctStr), "%u%%", (unsigned)batteryCharge);
            uint32_t bw = 0, bh = 0;
            GetTextDimensions(interuiregular18, pctStr, &bw, &bh);
            right_x -= ((float)bw + 10.0f);
            DrawText(interuiregular18, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuiregular18)), txt, pctStr);
            right_x -= 18.0f;
        } else {
            right_x -= 22.0f;
        }
    }
    char timeStr[24];
    formatClockString(timeStr, sizeof(timeStr));
    uint32_t tw = 0, th = 0;
    GetTextDimensions(interuimedium20, timeStr, &tw, &th);
    right_x -= (float)tw;
    DrawText(interuimedium20, (uint32_t)right_x, (uint32_t)(bar_cy + fontBaselineOffset(interuimedium20)), txt, timeStr);

    /* Dividers */
    renderRectF(42.0f, 92.0f, SCREEN_W - 84.0f, 1.0f, sep_col);
    renderRectF(344.0f, 114.0f, 1.0f, 514.0f, sep_col);

    /* Left Sidebar Summary & Action Status */
    int total = switch2PluginsCount();
    int running = switch2PluginsRunningCount();
    char stat1[64], stat2[64];
    snprintf(stat1, sizeof(stat1), "Installed: %d", total);
    snprintf(stat2, sizeof(stat2), "Running: %d", running);
    DrawText(interuimedium20, 64, 152, txt, "kaiHEN Plugins");
    DrawText(interuiregular18, 64, 192, muted, stat1);
    DrawText(interuiregular18, 64, 222, running > 0 ? MakeColor(52, 212, 138, 255) : muted, stat2);

    DrawText(interuiregular14, 64, 272, muted, "Plugin folder:");
    DrawText(interuiregular14, 64, 294, accent, "sdmc:/kaihen/plugins/");

    /* Live action / status card in sidebar (up to 4 wrapped lines so error codes never clip) */
    const char *msg = switch2PluginsMessage();
    if (msg && msg[0]) {
        uint32_t box_bg = dark ? makeRGBA(44, 46, 56, 245) : makeRGBA(244, 246, 252, 250);
        renderRoundedRectF(56.0f, 324.0f, 264.0f, 136.0f, 12.0f, box_bg);
        DrawText(interuiregular14, 70, 350, accent, switch2PluginsBusy() ? "Working..." : "Status");
        drawTextWrapped(interuiregular14, 70, 376, txt, msg, 236, 20, 4);
    }

    /* Quick Reload kaiHEN button card in lower-left sidebar (touch-friendly) */
    uint32_t rbtn_bg = dark ? makeRGBA(48, 50, 60, 245) : makeRGBA(242, 245, 250, 250);
    renderRoundedRectF(56.0f, 480.0f, 264.0f, 48.0f, 10.0f, rbtn_bg);
    renderRoundedRectF(66.0f, 492.0f, 4.0f, 24.0f, 2.0f, makeRGBA(238, 86, 74, 255));
    DrawText(interuiregular18, 82, 511, connected ? txt : muted, "L  Reload kaiHEN");

    DrawText(interuiregular14, 64, 572, muted, "Switch 2 HOME UI v3.0.1");
    DrawText(interuiregular14, 64, 594, muted, "Hot reload & live control");
    DrawText(interuiregular14, 64, 616, muted, "Powered by kaiHEN 1.0");

    /* Right Plugins List */
    if (!connected && total == 0) {
        const char *err = switch2PluginsConnectError();
        if (!err || !err[0]) err = "Requires kaiHEN 1.0+ (sdmc:/kaihen/plugins/).";
        drawTextWrapped(interuiregular18, (uint32_t)(SETTINGS_LIST_X + 20.0f), 312, txt,
                        err, (uint32_t)(SETTINGS_LIST_W - 40.0f), 26, 2);
        DrawText(interuiregular14, (uint32_t)(SETTINGS_LIST_X + 20.0f), 374, muted,
                 "Update to kaiHEN 1.0.0+ to start, stop, and hot-reload plugins live.");
    } else if (total == 0) {
        DrawText(interuiregular18, (uint32_t)(SETTINGS_LIST_X + 20.0f), 320, txt,
                 "No plugins found in sdmc:/kaihen/plugins/");
        DrawText(interuiregular14, (uint32_t)(SETTINGS_LIST_X + 20.0f), 354, muted,
                 "Place each plugin's .nso and toolbox.json in sdmc:/kaihen/plugins/<name>/.");
    } else {
        if (s_plugins_sel >= total) s_plugins_sel = total - 1;
        if (s_plugins_sel < 0) s_plugins_sel = 0;
        if (s_plugins_sel < s_plugins_scroll) s_plugins_scroll = s_plugins_sel;
        if (s_plugins_sel >= s_plugins_scroll + SETTINGS_MAX_ROWS)
            s_plugins_scroll = s_plugins_sel - SETTINGS_MAX_ROWS + 1;
        if (s_plugins_scroll < 0) s_plugins_scroll = 0;

        int vis = total - s_plugins_scroll;
        if (vis > SETTINGS_MAX_ROWS) vis = SETTINGS_MAX_ROWS;

        float y_off = transSlideOffset();
        for (int row = 0; row < vis; row++) {
            int idx = s_plugins_scroll + row;
            const S2PluginInfo *p = switch2PluginsGet(idx);
            if (!p) continue;

            float ry = SETTINGS_LIST_Y + (float)row * SETTINGS_ROW_H + y_off;
            float rcy = ry + SETTINGS_ROW_H * 0.5f;
            bool focused = (idx == s_plugins_sel);

            if (row > 0)
                renderRectF(SETTINGS_LIST_X + 12.0f, ry, SETTINGS_LIST_W - 24.0f, 1.0f, sep_col);

            if (focused) {
                uint32_t row_bg = dark ? makeRGBA(44, 46, 54, 245) : makeRGBA(255, 255, 255, 250);
                renderRoundedRectF(SETTINGS_LIST_X, ry + 4.0f, SETTINGS_LIST_W, SETTINGS_ROW_H - 8.0f, 12.0f, row_bg);
                renderRoundedRectF(SETTINGS_LIST_X + 10.0f, ry + 16.0f, 4.5f, SETTINGS_ROW_H - 32.0f, 2.25f, accent.abgr | 0xff000000u);
            }

            /* Title + optional folder id / multicore tag */
            char labelBuf[160];
            if (p->multicore && strcmp(p->title, p->id) != 0)
                snprintf(labelBuf, sizeof(labelBuf), "%s  (%s · 8-Core)", p->title, p->id);
            else if (p->multicore)
                snprintf(labelBuf, sizeof(labelBuf), "%s  (8-Core)", p->title);
            else if (strcmp(p->title, p->id) != 0)
                snprintf(labelBuf, sizeof(labelBuf), "%s  (%s)", p->title, p->id);
            else
                snprintf(labelBuf, sizeof(labelBuf), "%s", p->title);

            DrawTextTruncate(interuiregular18, (uint32_t)(SETTINGS_LIST_X + 28.0f),
                             (uint32_t)(rcy + fontBaselineOffset(interuiregular18)),
                             focused ? txt : makeColorMuted(txt, dark ? 220 : 210),
                             labelBuf, 540, "...");

            /* Colored status badge pill on right */
            const char *st_txt = connected ? switch2PluginsStateText(p) : "On SD";
            uint32_t badge_bg;
            color_t badge_fg = MakeColor(255, 255, 255, 255);
            if (!connected) {
                badge_bg = dark ? makeRGBA(72, 74, 84, 255) : makeRGBA(205, 210, 220, 255);
                badge_fg = txt;
            } else if (p->state == S2PluginState_Running) {
                badge_bg = p->changed ? makeRGBA(236, 162, 24, 255) : makeRGBA(34, 178, 118, 255);
            } else if (p->state == S2PluginState_Closing) {
                badge_bg = makeRGBA(236, 128, 36, 255);
            } else {
                badge_bg = dark ? makeRGBA(68, 70, 80, 255) : makeRGBA(210, 214, 224, 255);
                badge_fg = dark ? MakeColor(210, 214, 222, 255) : MakeColor(62, 66, 74, 255);
            }

            uint32_t sw = 0, sh = 0;
            GetTextDimensions(interuiregular14, st_txt, &sw, &sh);
            float bw = (float)sw + 22.0f;
            float bx = SETTINGS_LIST_X + SETTINGS_LIST_W - 24.0f - bw;
            renderRoundedRectF(bx, rcy - 13.0f, bw, 26.0f, 13.0f, badge_bg);
            DrawText(interuiregular14, (uint32_t)(bx + 11.0f),
                     (uint32_t)(rcy + fontBaselineOffset(interuiregular14)), badge_fg, st_txt);
        }

        if (total > SETTINGS_MAX_ROWS) {
            drawVScrollbar(SETTINGS_LIST_X + SETTINGS_LIST_W + 10.0f, SETTINGS_LIST_Y + 6.0f, 6.0f,
                           (float)SETTINGS_MAX_ROWS * SETTINGS_ROW_H - 12.0f,
                           (float)s_plugins_scroll, (float)(total - SETTINGS_MAX_ROWS),
                           (float)SETTINGS_MAX_ROWS / (float)total, s_sb_drag_mode == 5);
        }

        if (!connected) {
            const char *err = switch2PluginsConnectError();
            if (err && err[0]) {
                DrawTextTruncate(interuiregular14, (uint32_t)(SETTINGS_LIST_X + 20.0f), 622,
                                 MakeColor(245, 92, 96, 255), err, (uint32_t)(SETTINGS_LIST_W - 40.0f), "...");
            }
        }
    }

    /* Footer bar */
    renderRectF(42.0f, 644.0f, SCREEN_W - 84.0f, 1.0f, sep_col);
    DrawText(interuiregular14, 64, 680, muted, "L  Reload kaiHEN");

    float rx = 1232.0f;
    const uint32_t y_txt = 682;
    #define DRAW_PLG_PROMPT(glyph, label) do { \
        uint32_t lw_ = 0, lh_ = 0, gw_ = 0, gh_ = 0; \
        GetTextDimensions(interuiregular18, (label), &lw_, &lh_); \
        GetTextDimensions(interuiregular18, (glyph), &gw_, &gh_); \
        rx -= (float)lw_; \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (label)); \
        rx -= ((float)gw_ + 6.0f); \
        DrawText(interuiregular18, (uint32_t)rx, y_txt, txt, (glyph)); \
        rx -= 24.0f; \
    } while (0)

    if (connected && total > 0 && s_plugins_sel < total) {
        const S2PluginInfo *cur = switch2PluginsGet(s_plugins_sel);
        bool stopped = (!cur || cur->state == S2PluginState_Stopped);
        DRAW_PLG_PROMPT(themeCurrent.buttonAText, stopped ? "Start" : "Restart");
        if (!stopped) {
            DRAW_PLG_PROMPT(themeCurrent.buttonXText, "Stop");
            DRAW_PLG_PROMPT(themeCurrent.buttonMText, "Force Stop");
        }
    }
    DRAW_PLG_PROMPT(themeCurrent.buttonYText, "Refresh");
    s_plugins_back_x1 = rx + 12.0f;
    DRAW_PLG_PROMPT(themeCurrent.buttonBText, "Back");
    s_plugins_back_x0 = rx + 12.0f;
    #undef DRAW_PLG_PROMPT
}

static void drawPluginsModalOverlay(void) {
    S2ReloadState rstate = switch2ReloadState();
    S2ForcePrompt fprompt = switch2PluginsForcePrompt();
    if (rstate == S2Reload_Idle && fprompt == S2ForcePrompt_None)
        return;

    bool dark = isDarkTheme();
    color_t txt = themeCurrent.textColor;
    color_t muted = makeColorMuted(txt, dark ? 170 : 155);
    color_t accent = getAccentColor(dark);
    uint32_t sep_col = dark ? makeRGBA(62, 64, 72, 220) : makeRGBA(212, 215, 222, 220);

    renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, makeRGBA(0, 0, 0, 165));

    uint32_t modal_bg = dark ? makeRGBA(34, 36, 44, 252) : makeRGBA(248, 250, 254, 252);
    renderSoftShadowF(MODAL_X, MODAL_Y + 8.0f, MODAL_W, MODAL_H, 18.0f, 22.0f, 130);
    renderRoundedRectF(MODAL_X, MODAL_Y, MODAL_W, MODAL_H, 18.0f, modal_bg);

    const char *title = "";
    const char *body = "";
    bool show_progress = false;
    float progress = 0.0f;
    const char *btn_left = NULL;
    const char *btn_right = NULL;
    uint32_t btn_right_bg = accent.abgr | 0xff000000u;

    if (rstate != S2Reload_Idle) {
        body = switch2ReloadText();
        if (rstate == S2Reload_Confirm) {
            title = "Reload kaiHEN?";
            btn_left = "B  Cancel";
            btn_right = "A  Reload";
            btn_right_bg = makeRGBA(230, 58, 72, 255);
        } else if (rstate == S2Reload_Running) {
            title = "Reloading kaiHEN...";
            show_progress = true;
            progress = switch2ReloadProgress();
        } else if (rstate == S2Reload_Done) {
            title = "kaiHEN Reloaded";
            btn_right = "A  Close";
        } else {
            title = "Reload Failed";
            btn_right = "A  OK";
        }
    } else {
        title = (fprompt == S2ForcePrompt_Restart) ? "Force Restart Plugin?" : "Force Stop Plugin?";
        body = switch2PluginsForcePromptText();
        btn_left = "B  Cancel";
        btn_right = (fprompt == S2ForcePrompt_Restart) ? "A  Force Restart" : "A  Force Stop";
        btn_right_bg = makeRGBA(230, 58, 72, 255);
    }

    DrawText(interuimedium20, (uint32_t)(MODAL_X + 32.0f), (uint32_t)(MODAL_Y + 46.0f), txt, title);
    renderRectF(MODAL_X + 24.0f, MODAL_Y + 66.0f, MODAL_W - 48.0f, 1.0f, sep_col);
    drawTextWrapped(interuiregular18, (uint32_t)(MODAL_X + 32.0f), (uint32_t)(MODAL_Y + 104.0f),
                    muted, body, (uint32_t)(MODAL_W - 64.0f), 26, 2);

    if (show_progress) {
        float bx = MODAL_X + 32.0f;
        float by = MODAL_Y + 158.0f;
        float bw = MODAL_W - 64.0f;
        float bh = 14.0f;
        if (progress < 0.02f) progress = 0.02f;
        if (progress > 1.0f) progress = 1.0f;
        renderRoundedRectF(bx, by, bw, bh, 7.0f, sep_col);
        renderRoundedRectF(bx, by, bw * progress, bh, 7.0f, accent.abgr | 0xff000000u);
        DrawText(interuiregular14, (uint32_t)bx, (uint32_t)(by + 38.0f), muted,
                 "Please wait. HOME button and sleep are temporarily locked.");
    } else {
        float btn_y = MODAL_Y + MODAL_H - 68.0f;
        float btn_h = 44.0f;
        if (btn_left) {
            float lx = MODAL_X + 32.0f;
            float lw = 264.0f;
            uint32_t lbg = dark ? makeRGBA(52, 54, 64, 255) : makeRGBA(226, 230, 238, 255);
            renderRoundedRectF(lx, btn_y, lw, btn_h, 10.0f, lbg);
            uint32_t tw = 0, th = 0;
            GetTextDimensions(interuiregular18, btn_left, &tw, &th);
            DrawText(interuiregular18, (uint32_t)(lx + (lw - (float)tw) * 0.5f),
                     (uint32_t)(btn_y + btn_h * 0.5f + fontBaselineOffset(interuiregular18)), txt, btn_left);
        }
        if (btn_right) {
            float rw = btn_left ? 264.0f : (MODAL_W - 64.0f);
            float rx = btn_left ? (MODAL_X + MODAL_W - 32.0f - rw) : (MODAL_X + 32.0f);
            renderRoundedRectF(rx, btn_y, rw, btn_h, 10.0f, btn_right_bg);
            uint32_t tw = 0, th = 0;
            GetTextDimensions(interuiregular18, btn_right, &tw, &th);
            DrawText(interuiregular18, (uint32_t)(rx + (rw - (float)tw) * 0.5f),
                     (uint32_t)(btn_y + btn_h * 0.5f + fontBaselineOffset(interuiregular18)),
                     MakeColor(255, 255, 255, 255), btn_right);
        }
    }
}

static void updateAnimations(void) {
    int cur_sel = (s_view == S2View_Groups) ? s_group_sel : s_sel;
    if (cur_sel != s_last_sel || (s_focus == S2Focus_Apps && s_last_focus != S2Focus_Apps)) {
        s_app_pop = 0.0f;
        s_app_pop_vel = 0.28f;
        s_last_sel = cur_sel;
    }
    if (s_pill_idx != s_last_pill || (s_focus == S2Focus_Pill && s_last_focus != S2Focus_Pill)) {
        s_pill_pop = 0.0f;
        s_pill_pop_vel = 0.30f;
        s_last_pill = s_pill_idx;
    }
    s_last_focus = s_focus;

    s_app_pop_vel += (1.0f - s_app_pop) * 0.24f;
    s_app_pop_vel *= 0.62f;
    s_app_pop += s_app_pop_vel;

    s_pill_pop_vel += (1.0f - s_pill_pop) * 0.26f;
    s_pill_pop_vel *= 0.60f;
    s_pill_pop += s_pill_pop_vel;

    if (s_view != s_last_view) {
        s_last_view = s_view;
        triggerTransition();
    }
    if (s_trans_t < 1.0f) {
        s_trans_t += 0.068f;
        if (s_trans_t > 1.0f) s_trans_t = 1.0f;
    }

    /* Advance the launch cascade (60 fps). It is held at zero while the boot
     * clip has the screen, so the sequence starts when the clip ends. */
    if (!switch2BootVideoActive() && s_intro_t < INTRO_TOTAL)
        s_intro_t += 1.0f / 60.0f;

    /* Advance Switch 2 launch animation (~200ms = 12 frames at 60fps) */
    if (s_launching_entry) {
        s_launch_t += 0.085f;
        if (s_launch_t >= 1.0f) {
            menuEntry_s *target = s_launching_entry;
            s_launching_entry = NULL;
            s_launch_t = 0.0f;
            s_launch_blackout = true;
            launchMenuEntryTask(target);
            if (!menuIsMsgBoxOpen()) {
                /* Still launching cleanly: keep blackout veil until hbmenu exits */
            } else {
                /* Launch failed and opened an error dialog: lift blackout */
                s_launch_blackout = false;
                switch2BgmResetFade();
            }
            syncSelectionFromMenu(menuGetCurrent());
        }
    }
}

/* --- Public Entry Points -------------------------------------------------- */

static void drawTransitionVeil(void) {
    if (s_launch_blackout) {
        renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, makeRGBA(0, 0, 0, 255));
        return;
    }
    if (s_launching_entry) {
        uint8_t a = (uint8_t)(s_launch_t * 255.0f);
        renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, makeRGBA(0, 0, 0, a));
        return;
    }
    if (s_cfg.transitions == 2 || s_trans_t >= 1.0f)
        return;
    float alpha_f = (1.0f - transEase()) * 215.0f;
    uint8_t a = (uint8_t)alpha_f;
    if (a > 0) {
        uint32_t bg = (themeCurrent.backgroundColor.abgr & 0x00ffffffu) | ((uint32_t)a << 24);
        renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, bg);
    }
}

void switch2MenuDraw(void) {
    menu_s *menu = menuGetCurrent();

    /* The boot clip owns the screen until it ends or is skipped. */
    if (switch2BootVideoActive()) {
        switch2BootVideoFrame();
        return;
    }

    rebuildVisibleList(menu);
    updateAnimations();

    /* Base Switch 2 background */
    renderRectF(0.0f, 0.0f, SCREEN_W, SCREEN_H, themeCurrent.backgroundColor.abgr | 0xff000000u);

    /* Custom SD wallpaper (priority) or .romfs theme background image. The
     * wallpaper rises out of the base colour early in the sequence. */
    renderSetAlphaScale(introBackgroundAlpha());
    if (switch2WallpaperIsLoaded()) {
        switch2WallpaperDraw(s_cfg.wallpaper_dim);
    } else {
        ThemeLayoutObject *bgObj = &themeCurrent.layoutObjects[ThemeLayoutId_BackgroundImage];
        assetsDataEntry *bgData = NULL;
        assetsGetData(AssetId_background_image, &bgData);
        if (bgObj->visible && bgData && bgData->buffer) {
            enum RenderImageFormat fmt = (bgData->imageMode == IMAGE_MODE_RGB24) ? RenderImageFormat_Rgb24 : RenderImageFormat_Rgba32;
            renderImageScaledF(bgData->buffer, bgData->imageSize[0], bgData->imageSize[1],
                               0.0f, 0.0f, SCREEN_W, SCREEN_H, fmt, 0xffffffffu);
        }
    }
    renderSetAlphaScale(1.0f);

    if (s_view == S2View_Plugins || switch2ReloadIsActive() || switch2PluginsBusy())
        switch2PluginsUpdate();

    if (s_view == S2View_Settings) {
        drawSettingsView();
        drawPluginsModalOverlay();
        drawTransitionVeil();
        return;
    }
    if (s_view == S2View_Plugins) {
        drawPluginsView();
        drawPluginsModalOverlay();
        drawTransitionVeil();
        return;
    }

    if (!menuIsNetloaderActive()) {
        if (s_view == S2View_Groups && !menuIsThemeMenuActive())
            drawGroupsView(menu);
        else if (s_view == S2View_Grid && !menuIsThemeMenuActive())
            drawGridView(menu);
        else
            drawCarouselView(menu);

        drawTopBar(menu);
        drawBottomPillBar();
    } else {
        drawTopBar(menu);
    }

    drawBottomCommandStrip(menu);
    if (s_group_picker_open)
        drawGroupPickerOverlay();
    drawTransitionVeil();
}

bool switch2MenuUpdate(u64 down) {
    menu_s *menu = menuGetCurrent();

    /* The boot clip swallows input, except for skipping. */
    if (switch2BootVideoActive()) {
        if (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus))
            switch2BootVideoEnd();
        return false;
    }

    if (down != 0)
        s_touch_free_scroll = false;

    rebuildVisibleList(menu);

    /* Lock input during 200ms launch animation */
    if (s_launching_entry)
        return false;

    if (s_exit_requested) {
        s_exit_requested = false;
        return true;
    }

    /* kaiHEN Hot Reload modal owns all input while active */
    S2ReloadState rstate = switch2ReloadState();
    if (rstate != S2Reload_Idle) {
        if (rstate == S2Reload_Confirm) {
            if (down & HidNpadButton_A) {
                switch2SfxPlay(S2Sfx_Confirm);
                switch2ReloadConfirm();
            } else if (down & HidNpadButton_B) {
                switch2SfxPlay(S2Sfx_Back);
                switch2ReloadCancel();
            }
        } else if (rstate == S2Reload_Failed) {
            if (down & (HidNpadButton_A | HidNpadButton_B)) {
                switch2SfxPlay(S2Sfx_Back);
                switch2ReloadDismiss();
            }
        } else if (rstate == S2Reload_Done) {
            if (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_Plus))
                return true;
        }
        return false;
    }

    /* Force Stop / Force Restart plugin confirmation modal */
    if (switch2PluginsForcePrompt() != S2ForcePrompt_None) {
        if (down & HidNpadButton_A) {
            switch2SfxPlay(S2Sfx_Confirm);
            switch2PluginsForceConfirm();
        } else if (down & HidNpadButton_B) {
            switch2SfxPlay(S2Sfx_Back);
            switch2PluginsForceCancel();
        }
        return false;
    }

    /* Full-screen Switch 2 Plugins view navigation */
    if (s_view == S2View_Plugins) {
        if (down & HidNpadButton_Plus)
            return true;
        if (down & HidNpadButton_B) {
            switch2SfxPlay(S2Sfx_Back);
            s_view = s_prev_view;
            s_focus = S2Focus_Pill;
            return false;
        }
        if (down & HidNpadButton_L) {
            if (!switch2PluginsBusy()) {
                switch2SfxPlay(S2Sfx_Confirm);
                switch2ReloadAsk();
            }
            return false;
        }
        if (down & HidNpadButton_Y) {
            if (!switch2PluginsBusy()) {
                switch2SfxPlay(S2Sfx_Pill);
                switch2PluginsRefresh();
            }
            return false;
        }
        int total = switch2PluginsCount();
        if (total > 0) {
            if (s_plugins_sel >= total) s_plugins_sel = total - 1;
            if (down & HidNpadButton_AnyUp) {
                if (s_plugins_sel > 0) {
                    s_plugins_sel--;
                    switch2SfxPlay(S2Sfx_Pill);
                }
            } else if (down & HidNpadButton_AnyDown) {
                if (s_plugins_sel < total - 1) {
                    s_plugins_sel++;
                    switch2SfxPlay(S2Sfx_Pill);
                }
            } else if (down & HidNpadButton_A) {
                if (switch2PluginsConnected() && !switch2PluginsBusy()) {
                    switch2SfxPlay(S2Sfx_Confirm);
                    switch2PluginsActivate(s_plugins_sel);
                }
            } else if (down & HidNpadButton_X) {
                if (switch2PluginsConnected() && !switch2PluginsBusy()) {
                    switch2SfxPlay(S2Sfx_Back);
                    switch2PluginsStop(s_plugins_sel);
                }
            } else if (down & HidNpadButton_Minus) {
                if (switch2PluginsConnected() && !switch2PluginsBusy()) {
                    switch2SfxPlay(S2Sfx_Pill);
                    switch2PluginsForceStop(s_plugins_sel);
                }
            }
        }
        return false;
    }

    /* Full-screen Switch 2 Sidebar Settings navigation */
    if (s_view == S2View_Settings) {
        if (down & HidNpadButton_Plus)
            return true;
        if (down & HidNpadButton_B) {
            s_reset_armed = false;
            switch2SfxPlay(S2Sfx_Back);
            s_view = s_prev_view;
            s_focus = S2Focus_Pill;
            /* Replay the opening only if the user changed Opening Transition. */
            if (s_opening_changed) {
                s_intro_t = (s_cfg.opening == OPENING_INSTANT) ? INTRO_TOTAL : 0.0f;
                s_opening_changed = false;
            }
            return false;
        }
        if (down & HidNpadButton_L) {
            s_settings_cat = (S2SettingsCat)(((int)s_settings_cat + S2Cat_Count - 1) % S2Cat_Count);
            s_settings_sel = 0;
            s_settings_scroll = 0;
            s_reset_armed = false;
            switch2SfxPlay(S2Sfx_Pill);
            return false;
        }
        if (down & HidNpadButton_R) {
            s_settings_cat = (S2SettingsCat)(((int)s_settings_cat + 1) % S2Cat_Count);
            s_settings_sel = 0;
            s_settings_scroll = 0;
            s_reset_armed = false;
            switch2SfxPlay(S2Sfx_Pill);
            return false;
        }

        int items[32];
        int count = getCategoryItems(s_settings_cat, items);
        if (s_settings_sel >= count) s_settings_sel = count > 0 ? count - 1 : 0;

        if (down & HidNpadButton_AnyUp) {
            if (s_settings_sel > 0) {
                s_settings_sel--;
                s_reset_armed = false;
                switch2SfxPlay(S2Sfx_Pill);
            }
        } else if (down & HidNpadButton_AnyDown) {
            if (s_settings_sel < count - 1) {
                s_settings_sel++;
                s_reset_armed = false;
                switch2SfxPlay(S2Sfx_Pill);
            }
        } else if (down & HidNpadButton_A) {
            if (count > 0) changeSettingById(items[s_settings_sel], +1, true);
        } else if (down & HidNpadButton_AnyRight) {
            if (count > 0) changeSettingById(items[s_settings_sel], +1, false);
        } else if (down & HidNpadButton_AnyLeft) {
            if (count > 0) changeSettingById(items[s_settings_sel], -1, false);
        }
        return false;
    }

    /* Confirmation / message box handling */
    if (menuIsConfirmMsgBoxOpen()) {
        if (down & HidNpadButton_A) { switch2SfxPlay(S2Sfx_Confirm); menuHandleAButton(); }
        else if (down & HidNpadButton_B) { switch2SfxPlay(S2Sfx_Back); launchMenuBackTask(); }
        else if (down & HidNpadButton_Plus) return true;
        return false;
    }
    if (menuIsMsgBoxOpen() && !menuIsNetloaderActive()) {
        if (down & (HidNpadButton_A | HidNpadButton_B)) { switch2SfxPlay(S2Sfx_Back); menuCloseMsgBox(); }
        else if (down & HidNpadButton_Plus) return true;
        return false;
    }

    if (menuIsNetloaderActive()) {
        if (down & HidNpadButton_B) {
            switch2SfxPlay(S2Sfx_Back);
            launchMenuBackTask();
        } else if (down & HidNpadButton_Plus) {
            return true;
        }
        return false;
    }

    if (down & HidNpadButton_Plus)
        return true;

    /* Quick "Add to Group" modal overlay handling */
    if (s_group_picker_open) {
        int gcount = switch2GroupsCount();
        int total_rows = gcount + 1;
        if (s_group_picker_sel >= total_rows) s_group_picker_sel = total_rows - 1;
        if (down & HidNpadButton_B) {
            s_group_picker_open = false;
            switch2SfxPlay(S2Sfx_Back);
            return false;
        }
        if (down & HidNpadButton_AnyUp) {
            if (s_group_picker_sel > 0) {
                s_group_picker_sel--;
                switch2SfxPlay(S2Sfx_Pill);
            }
        } else if (down & HidNpadButton_AnyDown) {
            if (s_group_picker_sel < total_rows - 1) {
                s_group_picker_sel++;
                switch2SfxPlay(S2Sfx_Pill);
            }
        } else if (down & HidNpadButton_A) {
            if (s_group_picker_sel < gcount) {
                switch2GroupToggleApp(s_group_picker_sel, s_group_picker_path);
                switch2SfxPlay(S2Sfx_Star);
                rebuildVisibleList(menu);
            } else {
                char name[S2_GROUP_NAME_MAX];
                if (promptGroupName("New Group Name", "", name, sizeof(name))) {
                    int gi = switch2GroupCreate(name);
                    if (gi >= 0) {
                        switch2GroupToggleApp(gi, s_group_picker_path);
                        s_group_picker_sel = gi;
                        switch2SfxPlay(S2Sfx_Confirm);
                        rebuildVisibleList(menu);
                    }
                }
            }
        }
        return false;
    }

    /* Pill bar navigation */
    if (s_focus == S2Focus_Pill) {
        if (down & HidNpadButton_AnyLeft) {
            if (s_pill_idx > 0) { s_pill_idx--; switch2SfxPlay(S2Sfx_Pill); }
        } else if (down & HidNpadButton_AnyRight) {
            if (s_pill_idx < PILL_COUNT - 1) { s_pill_idx++; switch2SfxPlay(S2Sfx_Pill); }
        } else if (down & (HidNpadButton_AnyUp | HidNpadButton_B)) {
            if (s_view == S2View_Groups || (inlineGroupsCount() + s_visible_count) > 0) {
                s_focus = S2Focus_Apps;
                switch2SfxPlay(S2Sfx_Move);
            }
        } else if (down & HidNpadButton_A) {
            triggerPillAction(s_pill_idx);
        }
        return false;
    }

    /* Virtual Groups grid navigation */
    if (s_view == S2View_Groups && !menuIsThemeMenuActive()) {
        int gcount = switch2GroupsCount();
        int total_cards = gcount + 1;
        if (s_group_sel >= total_cards) s_group_sel = total_cards - 1;
        if (s_group_sel < 0) s_group_sel = 0;

        if (down & (HidNpadButton_B | HidNpadButton_L)) {
            s_group_delete_armed = -1;
            s_view = s_groups_return_view;
            switch2SfxPlay(S2Sfx_Back);
            return false;
        }
        if (down & HidNpadButton_A) {
            s_group_delete_armed = -1;
            if (s_group_sel < gcount) {
                s_active_group = s_group_sel;
                s_group_opened_from_home = false;
                s_favorites_only = false;
                s_view = S2View_Grid;
                s_sel = 0;
                s_grid_scroll_y = 0.0f;
                s_focus = S2Focus_Apps;
                switch2SfxPlay(S2Sfx_Confirm);
                rebuildVisibleList(menu);
            } else {
                char name[S2_GROUP_NAME_MAX];
                if (promptGroupName("New Group Name", "", name, sizeof(name))) {
                    int gi = switch2GroupCreate(name);
                    if (gi >= 0) {
                        s_group_sel = gi;
                        switch2SfxPlay(S2Sfx_Confirm);
                    }
                }
            }
            return false;
        }
        if (down & HidNpadButton_X) {
            s_group_delete_armed = -1;
            if (s_group_sel < gcount) {
                char name[S2_GROUP_NAME_MAX];
                if (promptGroupName("Rename Group", switch2GroupName(s_group_sel), name, sizeof(name))) {
                    switch2GroupRename(s_group_sel, name);
                    switch2SfxPlay(S2Sfx_Confirm);
                }
            }
            return false;
        }
        if (down & HidNpadButton_Y) {
            if (s_group_sel < gcount) {
                if (s_group_delete_armed == s_group_sel) {
                    switch2GroupDelete(s_group_sel);
                    s_group_delete_armed = -1;
                    int new_max = switch2GroupsCount();
                    if (s_group_sel > new_max) s_group_sel = new_max;
                    switch2SfxPlay(S2Sfx_Back);
                } else {
                    s_group_delete_armed = s_group_sel;
                    switch2SfxPlay(S2Sfx_Pill);
                }
            }
            return false;
        }
        if (down & HidNpadButton_Minus) {
            s_group_delete_armed = -1;
            triggerPillAction(PILL_THEMES);
            return false;
        }

        int prev_g = s_group_sel;
        S2FocusZone prev_f = s_focus;
        if (down & HidNpadButton_AnyLeft) {
            if (s_group_sel > 0) s_group_sel--;
        } else if (down & HidNpadButton_AnyRight) {
            if (s_group_sel < total_cards - 1) s_group_sel++;
        } else if (down & HidNpadButton_AnyUp) {
            if (s_group_sel >= GROUPS_COLS) s_group_sel -= GROUPS_COLS;
        } else if (down & HidNpadButton_AnyDown) {
            int cur_row = s_group_sel / GROUPS_COLS;
            int last_row = (total_cards - 1) / GROUPS_COLS;
            if (s_group_sel + GROUPS_COLS < total_cards)
                s_group_sel += GROUPS_COLS;
            else if (cur_row < last_row)
                s_group_sel = total_cards - 1;
            else
                s_focus = S2Focus_Pill;
        } else if (down & HidNpadButton_ZL) {
            s_group_sel -= GROUPS_COLS * 2;
            if (s_group_sel < 0) s_group_sel = 0;
        } else if (down & HidNpadButton_ZR) {
            s_group_sel += GROUPS_COLS * 2;
            if (s_group_sel >= total_cards) s_group_sel = total_cards - 1;
        }

        if (s_focus != prev_f) {
            s_group_delete_armed = -1;
            switch2SfxPlay(S2Sfx_Pill);
        } else if (s_group_sel != prev_g) {
            s_group_delete_armed = -1;
            switch2SfxPlay(S2Sfx_Move);
        }
        return false;
    }

    if (down & HidNpadButton_Y) {
        if (!menuIsThemeMenuActive()) {
            switch2SfxPlay(S2Sfx_Confirm);
            launchMenuNetloaderTask();
        }
        return false;
    }
    if (down & HidNpadButton_Minus) {
        triggerPillAction(PILL_THEMES);
        return false;
    }
    if (down & HidNpadButton_L) {
        if (!menuIsThemeMenuActive()) {
            if (menu && strcmp(menu->dirname, menuGetRootPath()) != 0) {
                menuScan(menuGetRootPath());
                s_sel = 0;
                s_scroll_x = 0.0f;
                s_grid_scroll_y = 0.0f;
            }
            s_groups_return_view = (s_view == S2View_Grid) ? S2View_Grid : S2View_Carousel;
            s_active_group = -1;
            s_favorites_only = false;
            s_group_delete_armed = -1;
            s_view = S2View_Groups;
            s_focus = S2Focus_Apps;
            switch2SfxPlay(S2Sfx_Confirm);
        }
        return false;
    }
    int gc = inlineGroupsCount();
    int content_slots = gc + s_visible_count;

    if (down & HidNpadButton_R) {
        if (!menuIsThemeMenuActive() && s_visible_count > 0 && s_sel >= gc && s_sel < content_slots) {
            menuEntry_s *target = s_visible[s_sel - gc];
            if (target->type == ENTRY_TYPE_FILE) {
                openGroupPicker(target);
            }
        }
        return false;
    }

    /* App list navigation */
    if (down & HidNpadButton_B) {
        switch2SfxPlay(S2Sfx_Back);
        if (s_active_group >= 0 && !menuIsThemeMenuActive()) {
            int prev_g = s_active_group;
            s_active_group = -1;
            s_group_delete_armed = -1;
            if (s_group_opened_from_home) {
                s_group_opened_from_home = false;
                s_view = s_groups_return_view;
                s_sel = prev_g;
                s_scroll_x = 0.0f;
                s_grid_scroll_y = 0.0f;
            } else {
                s_group_sel = prev_g;
                s_view = S2View_Groups;
            }
        } else if (s_view == S2View_Grid) {
            s_view = S2View_Carousel;
        } else if (s_favorites_only && !menuIsThemeMenuActive()) {
            s_favorites_only = false;
            syncSelectionFromMenu(menu);
        } else {
            launchMenuBackTask();
            s_sel = 0;
            s_scroll_x = 0.0f;
            s_grid_scroll_y = 0.0f;
            syncSelectionFromMenu(menuGetCurrent());
        }
        return false;
    }

    if (down & HidNpadButton_A) {
        if (content_slots > 0) {
            if (s_sel == content_slots && hasEndAllSoftwareTile()) {
                switch2SfxPlay(S2Sfx_Confirm);
                s_view = S2View_Grid;
                s_sel = content_slots - 1;
            } else if (s_sel < gc) {
                s_groups_return_view = (s_view == S2View_Grid) ? S2View_Grid : S2View_Carousel;
                s_group_opened_from_home = true;
                s_active_group = s_sel;
                s_favorites_only = false;
                s_sel = 0;
                s_scroll_x = 0.0f;
                s_grid_scroll_y = 0.0f;
                switch2SfxPlay(S2Sfx_Confirm);
                rebuildVisibleList(menu);
            } else if (s_sel < content_slots) {
                activateEntry(menu, s_sel - gc);
            }
        }
        return false;
    }

    if (down & HidNpadButton_X) {
        if (content_slots > 0 && !menuIsThemeMenuActive()) {
            if (s_sel < gc) {
                char name[S2_GROUP_NAME_MAX];
                if (promptGroupName("Rename Group", switch2GroupName(s_sel), name, sizeof(name))) {
                    switch2GroupRename(s_sel, name);
                    switch2SfxPlay(S2Sfx_Confirm);
                }
            } else if (s_sel < content_slots) {
                switch2SfxPlay(S2Sfx_Star);
                menuEntry_s *target = s_visible[s_sel - gc];
                if (s_visible_indices[s_sel - gc] >= 0) {
                    toggleStarState(target);
                    switch2GroupsSyncStarred(target->path, target->starred);
                    syncSelectionFromMenu(menuGetCurrent());
                } else {
                    if (target->starpath[0]) {
                        if (target->starred) {
                            if (fileExists(target->starpath))
                                remove(target->starpath);
                        } else {
                            if (!fileExists(target->starpath)) {
                                FILE *f = fopen(target->starpath, "w");
                                if (f) fclose(f);
                            }
                        }
                        target->starred = fileExists(target->starpath);
                        switch2GroupsSyncStarred(target->path, target->starred);
                    }
                    rebuildVisibleList(menuGetCurrent());
                    int gc_now = inlineGroupsCount();
                    for (int vi = 0; vi < s_visible_count; vi++) {
                        if (s_visible[vi] == target) {
                            s_sel = gc_now + vi;
                            break;
                        }
                    }
                }
            }
        }
        return false;
    }

    int total_slots = content_slots + (hasEndAllSoftwareTile() ? 1 : 0);
    int prev_sel = s_sel;
    S2FocusZone prev_focus = s_focus;

    if (s_view == S2View_Carousel) {
        if (down & HidNpadButton_AnyLeft) {
            if (s_sel > 0) s_sel--;
        } else if (down & HidNpadButton_AnyRight) {
            if (s_sel < total_slots - 1) s_sel++;
        } else if (down & HidNpadButton_ZL) {
            s_sel -= 4;
            if (s_sel < 0) s_sel = 0;
        } else if (down & HidNpadButton_ZR) {
            s_sel += 4;
            if (s_sel >= total_slots) s_sel = total_slots > 0 ? total_slots - 1 : 0;
        } else if (down & HidNpadButton_AnyDown) {
            s_focus = S2Focus_Pill;
        }
    } else {
        if (down & HidNpadButton_AnyLeft) {
            if (s_sel > 0) s_sel--;
        } else if (down & HidNpadButton_AnyRight) {
            if (s_sel < content_slots - 1) s_sel++;
        } else if (down & HidNpadButton_AnyUp) {
            if (s_sel >= GRID_COLS) s_sel -= GRID_COLS;
        } else if (down & HidNpadButton_AnyDown) {
            int cur_row = s_sel / GRID_COLS;
            int last_row = (content_slots > 0) ? ((content_slots - 1) / GRID_COLS) : 0;
            if (s_sel + GRID_COLS < content_slots)
                s_sel += GRID_COLS;
            else if (cur_row < last_row)
                s_sel = content_slots - 1;
            else
                s_focus = S2Focus_Pill;
        } else if (down & HidNpadButton_ZL) {
            s_sel -= GRID_COLS * 2;
            if (s_sel < 0) s_sel = 0;
        } else if (down & HidNpadButton_ZR) {
            s_sel += GRID_COLS * 2;
            if (s_sel >= content_slots) s_sel = content_slots > 0 ? content_slots - 1 : 0;
        }
    }

    if (s_focus != prev_focus)
        switch2SfxPlay(S2Sfx_Pill);
    else if (s_sel != prev_sel)
        switch2SfxPlay(S2Sfx_Move);

    if (s_visible_count > 0 && s_sel >= gc && s_sel < content_slots && s_visible_indices[s_sel - gc] >= 0)
        menu->curEntry = s_visible_indices[s_sel - gc];

    return false;
}

static void applyScrollbarDrag(int tx, int ty) {
    if (s_sb_drag_mode == 1) {
        float max_s = carouselMaxScroll();
        if (max_s > 1.0f) {
            float t = ((float)tx - 420.0f) / 440.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            s_scroll_x = t * max_s;
            s_touch_vel_x = 0.0f;
            s_touch_free_scroll = true;
        }
    } else if (s_sb_drag_mode == 2) {
        float max_y = gridMaxScrollY();
        if (max_y > 1.0f) {
            float y0 = GRID_CLIP_TOP + 10.0f;
            float h = (GRID_CLIP_BOTTOM - GRID_CLIP_TOP) - 20.0f;
            float t = ((float)ty - y0) / h;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            s_grid_scroll_y = t * max_y;
            s_touch_free_scroll = true;
        }
    } else if (s_sb_drag_mode == 3) {
        float max_y = groupsMaxScrollY();
        if (max_y > 1.0f) {
            float y0 = GROUPS_CLIP_TOP + 10.0f;
            float h = (GROUPS_CLIP_BOT - GROUPS_CLIP_TOP) - 20.0f;
            float t = ((float)ty - y0) / h;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            s_groups_scroll_y = t * max_y;
            s_touch_free_scroll = true;
        }
    } else if (s_sb_drag_mode == 4) {
        int items[32];
        int count = getCategoryItems(s_settings_cat, items);
        if (count > SETTINGS_MAX_ROWS) {
            float y0 = SETTINGS_LIST_Y + 6.0f;
            float h = (float)SETTINGS_MAX_ROWS * SETTINGS_ROW_H - 12.0f;
            float t = ((float)ty - y0) / h;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            int max_sc = count - SETTINGS_MAX_ROWS;
            s_settings_scroll = (int)(t * (float)max_sc + 0.5f);
            if (s_settings_scroll < 0) s_settings_scroll = 0;
            if (s_settings_scroll > max_sc) s_settings_scroll = max_sc;
            if (s_settings_sel < s_settings_scroll)
                s_settings_sel = s_settings_scroll;
            if (s_settings_sel >= s_settings_scroll + SETTINGS_MAX_ROWS)
                s_settings_sel = s_settings_scroll + SETTINGS_MAX_ROWS - 1;
        }
    } else if (s_sb_drag_mode == 5) {
        int total = switch2PluginsCount();
        if (total > SETTINGS_MAX_ROWS) {
            float y0 = SETTINGS_LIST_Y + 6.0f;
            float h = (float)SETTINGS_MAX_ROWS * SETTINGS_ROW_H - 12.0f;
            float t = ((float)ty - y0) / h;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            int max_sc = total - SETTINGS_MAX_ROWS;
            s_plugins_scroll = (int)(t * (float)max_sc + 0.5f);
            if (s_plugins_scroll < 0) s_plugins_scroll = 0;
            if (s_plugins_scroll > max_sc) s_plugins_scroll = max_sc;
            if (s_plugins_sel < s_plugins_scroll)
                s_plugins_sel = s_plugins_scroll;
            if (s_plugins_sel >= s_plugins_scroll + SETTINGS_MAX_ROWS)
                s_plugins_sel = s_plugins_scroll + SETTINGS_MAX_ROWS - 1;
        }
    }
}

void switch2HandleTouch(menu_s *menu) {
    if (s_launching_entry)
        return;

    /* Block touch interactions while the boot video clip owns the screen. */
    if (switch2BootVideoActive()) {
        s_touch_active = false;
        s_sb_drag_mode = 0;
        return;
    }

    HidTouchScreenState touch = {0};
    hidGetTouchScreenStates(&touch, 1);

    if (touch.count >= 1) {
        int tx = (int)touch.touches[0].x;
        int ty = (int)touch.touches[0].y;
        if (!s_touch_active) {
            s_touch_active = true;
            s_touch_is_tap = true;
            s_touch_start_x = s_touch_prev_x = tx;
            s_touch_start_y = s_touch_prev_y = ty;
            s_touch_vel_x = 0.0f;
            s_sb_drag_mode = 0;

            /* Hit-test visible scrollbars for direct Windows-style dragging */
            if (s_cfg.show_scrollbar && !menuIsMsgBoxOpen() && !s_group_picker_open &&
                !switch2ReloadIsActive() && switch2PluginsForcePrompt() == S2ForcePrompt_None) {
                if (s_view == S2View_Carousel && carouselMaxScroll() > 1.0f &&
                    tx >= 400 && tx <= 880 && ty >= 466 && ty <= 510) {
                    s_sb_drag_mode = 1;
                } else if (s_view == S2View_Grid && gridMaxScrollY() > 1.0f &&
                           tx >= 1212 && tx <= 1278 && ty >= (int)GRID_CLIP_TOP && ty <= (int)GRID_CLIP_BOTTOM) {
                    s_sb_drag_mode = 2;
                } else if (s_view == S2View_Groups && groupsMaxScrollY() > 1.0f &&
                           tx >= 1212 && tx <= 1278 && ty >= (int)GROUPS_CLIP_TOP && ty <= (int)GROUPS_CLIP_BOT) {
                    s_sb_drag_mode = 3;
                } else if (s_view == S2View_Settings &&
                           tx >= (int)(SETTINGS_LIST_X + SETTINGS_LIST_W - 8.0f) && tx <= 1278 &&
                           ty >= (int)SETTINGS_LIST_Y && ty <= (int)(SETTINGS_LIST_Y + SETTINGS_MAX_ROWS * SETTINGS_ROW_H)) {
                    int items[32];
                    if (getCategoryItems(s_settings_cat, items) > SETTINGS_MAX_ROWS)
                        s_sb_drag_mode = 4;
                } else if (s_view == S2View_Plugins && switch2PluginsCount() > SETTINGS_MAX_ROWS &&
                           tx >= (int)(SETTINGS_LIST_X + SETTINGS_LIST_W - 8.0f) && tx <= 1278 &&
                           ty >= (int)SETTINGS_LIST_Y && ty <= (int)(SETTINGS_LIST_Y + SETTINGS_MAX_ROWS * SETTINGS_ROW_H)) {
                    s_sb_drag_mode = 5;
                }
                if (s_sb_drag_mode != 0) {
                    s_touch_is_tap = false;
                    applyScrollbarDrag(tx, ty);
                }
            }
        } else {
            int dx = tx - s_touch_prev_x;
            int dy = ty - s_touch_prev_y;
            if (s_sb_drag_mode != 0) {
                s_touch_is_tap = false;
                applyScrollbarDrag(tx, ty);
            } else {
                if (abs(tx - s_touch_start_x) > 18 || abs(ty - s_touch_start_y) > 18)
                    s_touch_is_tap = false;
                if (!s_touch_is_tap && !menuIsMsgBoxOpen() && !s_group_picker_open) {
                    if (s_view == S2View_Carousel) {
                        /* Audit Fix #3: clamp horizontal drag to [0, max_scroll] */
                        float max_s = carouselMaxScroll();
                        s_scroll_x -= (float)dx;
                        s_touch_vel_x = (float)dx;
                        if (s_scroll_x < 0.0f) s_scroll_x = 0.0f;
                        if (s_scroll_x > max_s) s_scroll_x = max_s;
                        s_touch_free_scroll = true;
                    } else if (s_view == S2View_Grid) {
                        /* Audit Fix #7: vertical touch drag in All Software Grid */
                        float max_y = gridMaxScrollY();
                        s_grid_scroll_y -= (float)dy;
                        if (s_grid_scroll_y < 0.0f) s_grid_scroll_y = 0.0f;
                        if (s_grid_scroll_y > max_y) s_grid_scroll_y = max_y;
                        s_touch_free_scroll = true;
                    } else if (s_view == S2View_Groups) {
                        float max_y = groupsMaxScrollY();
                        s_groups_scroll_y -= (float)dy;
                        if (s_groups_scroll_y < 0.0f) s_groups_scroll_y = 0.0f;
                        if (s_groups_scroll_y > max_y) s_groups_scroll_y = max_y;
                        s_touch_free_scroll = true;
                    }
                }
            }
            s_touch_prev_x = tx;
            s_touch_prev_y = ty;
        }
    } else if (s_touch_active) {
        int x1 = s_touch_start_x;
        int y1 = s_touch_start_y;
        bool was_tap = s_touch_is_tap;
        s_touch_active = false;
        s_sb_drag_mode = 0;

        if (!was_tap || menuIsNetloaderActive())
            return;

        /* kaiHEN Reload & Force Stop modal tap handling */
        S2ReloadState rstate = switch2ReloadState();
        if (rstate != S2Reload_Idle) {
            float btn_y = MODAL_Y + MODAL_H - 68.0f;
            if (rstate == S2Reload_Confirm && y1 >= (int)btn_y && y1 <= (int)(btn_y + 44.0f)) {
                if (x1 >= (int)(MODAL_X + 32.0f) && x1 <= (int)(MODAL_X + 296.0f)) {
                    switch2SfxPlay(S2Sfx_Back);
                    switch2ReloadCancel();
                } else if (x1 >= (int)(MODAL_X + MODAL_W - 296.0f) && x1 <= (int)(MODAL_X + MODAL_W - 32.0f)) {
                    switch2SfxPlay(S2Sfx_Confirm);
                    switch2ReloadConfirm();
                }
            } else if (rstate == S2Reload_Failed &&
                       y1 >= (int)btn_y && y1 <= (int)(btn_y + 44.0f) &&
                       x1 >= (int)(MODAL_X + 32.0f) && x1 <= (int)(MODAL_X + MODAL_W - 32.0f)) {
                switch2SfxPlay(S2Sfx_Back);
                switch2ReloadDismiss();
            } else if (rstate == S2Reload_Done &&
                       y1 >= (int)btn_y && y1 <= (int)(btn_y + 44.0f) &&
                       x1 >= (int)(MODAL_X + 32.0f) && x1 <= (int)(MODAL_X + MODAL_W - 32.0f)) {
                s_exit_requested = true;
            }
            return;
        }
        if (switch2PluginsForcePrompt() != S2ForcePrompt_None) {
            float btn_y = MODAL_Y + MODAL_H - 68.0f;
            if (y1 >= (int)btn_y && y1 <= (int)(btn_y + 44.0f)) {
                if (x1 >= (int)(MODAL_X + 32.0f) && x1 <= (int)(MODAL_X + 296.0f)) {
                    switch2SfxPlay(S2Sfx_Back);
                    switch2PluginsForceCancel();
                } else if (x1 >= (int)(MODAL_X + MODAL_W - 296.0f) && x1 <= (int)(MODAL_X + MODAL_W - 32.0f)) {
                    switch2SfxPlay(S2Sfx_Confirm);
                    switch2PluginsForceConfirm();
                }
            }
            return;
        }

        /* Plugins view tap handling */
        if (s_view == S2View_Plugins) {
            /* Sidebar "L Reload kaiHEN" button */
            if (x1 >= 56 && x1 <= 320 && y1 >= 480 && y1 <= 528) {
                switch2SfxPlay(S2Sfx_Confirm);
                switch2ReloadAsk();
                return;
            }
            /* Header / footer Back (exact drawn hitbox) */
            if ((x1 < 344 && y1 < 92) ||
                (y1 >= 644 && x1 >= (int)s_plugins_back_x0 && x1 <= (int)s_plugins_back_x1)) {
                switch2SfxPlay(S2Sfx_Back);
                s_view = s_prev_view;
                s_focus = S2Focus_Pill;
                return;
            }
            /* Footer left "L Reload kaiHEN" */
            if (y1 >= 644 && x1 < 260) {
                switch2SfxPlay(S2Sfx_Confirm);
                switch2ReloadAsk();
                return;
            }
            /* Right plugins rows */
            int total = switch2PluginsCount();
            if (total > 0 && x1 >= (int)SETTINGS_LIST_X && x1 <= (int)(SETTINGS_LIST_X + SETTINGS_LIST_W)) {
                int vis = total - s_plugins_scroll;
                if (vis > SETTINGS_MAX_ROWS) vis = SETTINGS_MAX_ROWS;
                for (int row = 0; row < vis; row++) {
                    float ry = SETTINGS_LIST_Y + (float)row * SETTINGS_ROW_H;
                    if (y1 >= (int)ry && y1 <= (int)(ry + SETTINGS_ROW_H)) {
                        int idx = s_plugins_scroll + row;
                        if (s_plugins_sel == idx && switch2PluginsConnected()) {
                            switch2SfxPlay(S2Sfx_Confirm);
                            switch2PluginsActivate(idx);
                        } else {
                            s_plugins_sel = idx;
                            switch2SfxPlay(S2Sfx_Pill);
                        }
                        return;
                    }
                }
            }
            return;
        }

        /* Group Picker modal tap handling */
        if (s_group_picker_open) {
            if (x1 < (int)PICKER_X || x1 > (int)(PICKER_X + PICKER_W) ||
                y1 < (int)PICKER_Y || y1 > (int)(PICKER_Y + PICKER_H)) {
                s_group_picker_open = false;
                switch2SfxPlay(S2Sfx_Back);
                return;
            }
            int gcount = switch2GroupsCount();
            int total_rows = gcount + 1;
            int vis = total_rows - s_group_picker_scroll;
            if (vis > PICKER_MAX_ROWS) vis = PICKER_MAX_ROWS;
            float list_y0 = PICKER_Y + 94.0f;
            for (int r = 0; r < vis; r++) {
                float ry = list_y0 + (float)r * PICKER_ROW_H;
                if (y1 >= (int)ry && y1 <= (int)(ry + PICKER_ROW_H)) {
                    int idx = s_group_picker_scroll + r;
                    s_group_picker_sel = idx;
                    if (idx < gcount) {
                        switch2GroupToggleApp(idx, s_group_picker_path);
                        switch2SfxPlay(S2Sfx_Star);
                        rebuildVisibleList(menu);
                    } else {
                        char name[S2_GROUP_NAME_MAX];
                        if (promptGroupName("New Group Name", "", name, sizeof(name))) {
                            int gi = switch2GroupCreate(name);
                            if (gi >= 0) {
                                switch2GroupToggleApp(gi, s_group_picker_path);
                                s_group_picker_sel = gi;
                                switch2SfxPlay(S2Sfx_Confirm);
                                rebuildVisibleList(menu);
                            }
                        }
                    }
                    return;
                }
            }
            return;
        }

        /* Settings view tap handling (sidebar + rows + Audit Fix #2 footer split) */
        if (s_view == S2View_Settings) {
            /* Left sidebar categories */
            if (x1 >= (int)SETTINGS_SIDEBAR_X && x1 <= (int)(SETTINGS_SIDEBAR_X + SETTINGS_SIDEBAR_W)) {
                for (int c = 0; c < S2Cat_Count; c++) {
                    float cy = SETTINGS_CAT_Y0 + (float)c * (SETTINGS_CAT_H + SETTINGS_CAT_GAP);
                    if (y1 >= (int)cy && y1 <= (int)(cy + SETTINGS_CAT_H)) {
                        if ((int)s_settings_cat != c) {
                            s_settings_cat = (S2SettingsCat)c;
                            s_settings_sel = 0;
                            s_settings_scroll = 0;
                            s_reset_armed = false;
                            switch2SfxPlay(S2Sfx_Pill);
                        }
                        return;
                    }
                }
            }

            /* Right settings rows */
            int items[32];
            int count = getCategoryItems(s_settings_cat, items);
            if (x1 >= (int)SETTINGS_LIST_X && x1 <= (int)(SETTINGS_LIST_X + SETTINGS_LIST_W)) {
                int vis = count - s_settings_scroll;
                if (vis > SETTINGS_MAX_ROWS) vis = SETTINGS_MAX_ROWS;
                for (int row = 0; row < vis; row++) {
                    float ry = SETTINGS_LIST_Y + (float)row * SETTINGS_ROW_H;
                    if (y1 >= (int)ry && y1 <= (int)(ry + SETTINGS_ROW_H)) {
                        int idx = s_settings_scroll + row;
                        s_settings_sel = idx;
                        changeSettingById(items[idx], +1, true);
                        return;
                    }
                }
            }

            /* Audit Fix #2: distinguish A Change (right) vs B Back (left of it / header) */
            if (y1 >= 644 && x1 >= 1110) {
                if (count > 0 && s_settings_sel < count)
                    changeSettingById(items[s_settings_sel], +1, true);
                return;
            }
            if ((y1 >= 644 && x1 >= 940 && x1 < 1110) || (x1 < 344 && y1 < 92)) {
                s_reset_armed = false;
                switch2SfxPlay(S2Sfx_Back);
                s_view = s_prev_view;
                s_focus = S2Focus_Pill;
                if (s_opening_changed) {
                    s_intro_t = (s_cfg.opening == OPENING_INSTANT) ? INTRO_TOTAL : 0.0f;
                    s_opening_changed = false;
                }
            }
            return;
        }

        /* Message box tap (Audit Fix #9: play SFX) */
        if (menuIsMsgBoxOpen()) {
            ThemeLayoutObject *sep = &themeCurrent.layoutObjects[ThemeLayoutId_MsgBoxSeparator];
            MessageBox mb = menuGetCurrentMsgBox();
            int sx = 1280 / 2 - mb.width / 2;
            int sy = (720 / 2 - mb.height / 2) + mb.height + sep->posStart[1];
            int ex = sx + mb.width;
            int ey = (720 / 2 - mb.height / 2) + mb.height;
            if (x1 > sx && x1 < ex && y1 > sy && y1 < ey) {
                if (menuIsConfirmMsgBoxOpen() && x1 < sx + (int)mb.width / 2) {
                    switch2SfxPlay(S2Sfx_Confirm);
                    menuConfirmMsgBox();
                } else {
                    switch2SfxPlay(S2Sfx_Back);
                    menuCloseMsgBox();
                }
            }
            return;
        }

        /* Bottom Pill Bar tap */
        if (y1 >= (int)(PILL_Y - 10) && y1 <= (int)(PILL_Y + PILL_H + 10) &&
            x1 >= (int)(PILL_X - 10) && x1 <= (int)(PILL_X + PILL_W + 10)) {
            for (int i = 0; i < PILL_COUNT; i++) {
                float cx = pillButtonCenterX(i);
                float dx = (float)x1 - cx;
                float dy = (float)y1 - PILL_CENTER_Y;
                if (dx * dx + dy * dy <= (PILL_BTN_RADIUS + 10.0f) * (PILL_BTN_RADIUS + 10.0f)) {
                    s_pill_idx = i;
                    s_focus = S2Focus_Pill;
                    s_touch_free_scroll = false;
                    triggerPillAction(i);
                    return;
                }
            }
        }

        /* Carousel / Grid / Groups tile tap (Audit Fix #9: play SFX + activateEntry) */
        rebuildVisibleList(menu);
        if (s_view == S2View_Groups && !menuIsThemeMenuActive()) {
            if (y1 >= (int)GROUPS_CLIP_TOP && y1 <= (int)GROUPS_CLIP_BOT) {
                int gcount = switch2GroupsCount();
                int total_cards = gcount + 1;
                for (int i = 0; i < total_cards; i++) {
                    int col = i % GROUPS_COLS;
                    int row = i / GROUPS_COLS;
                    float tx = GROUPS_START_X + (float)col * GROUPS_STRIDE_X;
                    float ty = GROUPS_START_Y + (float)row * GROUPS_STRIDE_Y - s_groups_scroll_y;
                    if (x1 >= (int)tx && x1 <= (int)(tx + GROUPS_CARD_W) &&
                        y1 >= (int)ty && y1 <= (int)(ty + GROUPS_CARD_H)) {
                        s_group_delete_armed = -1;
                        if (s_focus == S2Focus_Apps && s_group_sel == i) {
                            if (i < gcount) {
                                s_active_group = i;
                                s_group_opened_from_home = false;
                                s_favorites_only = false;
                                s_view = S2View_Grid;
                                s_sel = 0;
                                s_grid_scroll_y = 0.0f;
                                s_focus = S2Focus_Apps;
                                switch2SfxPlay(S2Sfx_Confirm);
                                rebuildVisibleList(menu);
                            } else {
                                char name[S2_GROUP_NAME_MAX];
                                if (promptGroupName("New Group Name", "", name, sizeof(name))) {
                                    int gi = switch2GroupCreate(name);
                                    if (gi >= 0) {
                                        s_group_sel = gi;
                                        switch2SfxPlay(S2Sfx_Confirm);
                                    }
                                }
                            }
                        } else {
                            switch2SfxPlay(S2Sfx_Move);
                            s_touch_free_scroll = false;
                            s_focus = S2Focus_Apps;
                            s_group_sel = i;
                        }
                        return;
                    }
                }
            }
        } else if (s_view == S2View_Carousel) {
            if (y1 >= (int)CAROUSEL_TILE_Y && y1 <= (int)(CAROUSEL_TILE_Y + CAROUSEL_TILE_SZ)) {
                int gc = inlineGroupsCount();
                int content_slots = gc + s_visible_count;
                int total_slots = content_slots + (hasEndAllSoftwareTile() ? 1 : 0);
                for (int i = 0; i < total_slots; i++) {
                    float tx = CAROUSEL_START_X + (float)i * CAROUSEL_STRIDE - s_scroll_x;
                    if (x1 >= (int)tx && x1 <= (int)(tx + CAROUSEL_TILE_SZ)) {
                        if (s_focus == S2Focus_Apps && s_sel == i) {
                            if (i == content_slots) {
                                switch2SfxPlay(S2Sfx_Confirm);
                                s_view = S2View_Grid;
                                s_sel = content_slots - 1;
                            } else if (i < gc) {
                                s_groups_return_view = S2View_Carousel;
                                s_group_opened_from_home = true;
                                s_active_group = i;
                                s_favorites_only = false;
                                s_sel = 0;
                                s_scroll_x = 0.0f;
                                s_grid_scroll_y = 0.0f;
                                switch2SfxPlay(S2Sfx_Confirm);
                                rebuildVisibleList(menu);
                            } else {
                                activateEntry(menu, i - gc);
                            }
                        } else {
                            switch2SfxPlay(S2Sfx_Move);
                            s_touch_free_scroll = false;
                            s_focus = S2Focus_Apps;
                            s_sel = i;
                            if (i >= gc && i < content_slots && s_visible_indices[i - gc] >= 0)
                                menu->curEntry = s_visible_indices[i - gc];
                        }
                        return;
                    }
                }
            }
        } else {
            if (y1 >= (int)GRID_CLIP_TOP && y1 <= (int)GRID_CLIP_BOTTOM) {
                int gc = inlineGroupsCount();
                int content_slots = gc + s_visible_count;
                for (int i = 0; i < content_slots; i++) {
                    int col = i % GRID_COLS;
                    int row = i / GRID_COLS;
                    float tx = GRID_START_X + (float)col * GRID_STRIDE_X;
                    float ty = GRID_START_Y + (float)row * GRID_STRIDE_Y - s_grid_scroll_y;
                    if (x1 >= (int)tx && x1 <= (int)(tx + GRID_TILE_SZ) &&
                        y1 >= (int)ty && y1 <= (int)(ty + GRID_TILE_SZ)) {
                        if (s_focus == S2Focus_Apps && s_sel == i) {
                            if (i < gc) {
                                s_groups_return_view = S2View_Grid;
                                s_group_opened_from_home = true;
                                s_active_group = i;
                                s_favorites_only = false;
                                s_sel = 0;
                                s_scroll_x = 0.0f;
                                s_grid_scroll_y = 0.0f;
                                switch2SfxPlay(S2Sfx_Confirm);
                                rebuildVisibleList(menu);
                            } else {
                                activateEntry(menu, i - gc);
                            }
                        } else {
                            switch2SfxPlay(S2Sfx_Move);
                            s_touch_free_scroll = false;
                            s_focus = S2Focus_Apps;
                            s_sel = i;
                            if (i >= gc && i < content_slots && s_visible_indices[i - gc] >= 0)
                                menu->curEntry = s_visible_indices[i - gc];
                        }
                        return;
                    }
                }
            }
        }
    }
}
