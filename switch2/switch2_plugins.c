/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Based on ounce-hbmenu plugins.c & reload.c (Copyright 2026 ouncebrew, ISC).
 *
 * Live kaiHEN 1.0.0 Plugin Manager & Hot Reload backend for Switch2-HBmenu-Home.
 */
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "../common/common.h"
#include "switch2_plugins.h"

#ifdef __SWITCH__
#include "third_party/libkaihen/kaihen.h"

#define PLUGIN_FOLDER        "sdmc:/kaihen/plugins"
#define NAME_LENGTH          (HEN_PLUGIN_NAME_SIZE - 1)
#define PLUGIN_FILE_FORMAT   PLUGIN_FOLDER "/%.*s/%.*s.%s"
#define PACKAGE_MAIN_OFFSET  (16 + 2 * 24 + sizeof("main") + sizeof("main.npdm"))

#define STATE_POLL_NS        1000000000ull
#define ACTION_POLL_NS       100000000ull

#define NS_PER_SECOND        1000000000ull
#define RELOAD_BEGIN_SECONDS 15
#define RELOAD_STUCK_SECONDS 120
#define RELOAD_POLL_NS       50000000ull

/* --- Plugin Manager State ------------------------------------------------- */

static Service          s_hen = {0};
static bool             s_connected = false;
static char             s_connect_err[192] = "";
static char             s_message[256] = "";
static u64              s_next_poll = 0;

static S2PluginInfo     s_plugins[S2_MAX_PLUGINS];
static int              s_plugin_count = 0;

static bool             s_busy = false;
static char             s_active[HEN_PLUGIN_NAME_SIZE] = "";
static HenPluginAction  s_action = HenPluginAction_Start;

static S2ForcePrompt    s_force_prompt = S2ForcePrompt_None;
static char             s_force_text[200] = "";

/* --- kaiHEN Reload State -------------------------------------------------- */

static Thread           s_reload_thread;
static bool             s_reload_has_thread = false;
static u64              s_reload_start_tick = 0;
static bool             s_reload_must_exit = false;

static Mutex            s_reload_lock;
static S2ReloadState    s_reload_state = S2Reload_Idle;
static char             s_reload_text[256] = "";
static float            s_reload_progress = 0.0f;

/* --- Helpers -------------------------------------------------------------- */

static void setMessage(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_message, sizeof(s_message), fmt, ap);
    va_end(ap);
}

static void clearMessage(void) {
    s_message[0] = '\0';
}

static HenPluginName makePluginName(const char *name) {
    HenPluginName p = {0};
    snprintf(p.name, sizeof(p.name), "%.*s", NAME_LENGTH, name);
    return p;
}

static void pluginFilePath(char *path, size_t size, const char *name, const char *ext) {
    snprintf(path, size, PLUGIN_FILE_FORMAT, NAME_LENGTH, name, NAME_LENGTH, name, ext);
}

static S2PluginState mapHenState(u32 state) {
    switch (state) {
    case HenPluginState_Running: return S2PluginState_Running;
    case HenPluginState_Closing: return S2PluginState_Closing;
    case HenPluginState_Unknown: return S2PluginState_Unknown;
    default:                     return S2PluginState_Stopped;
    }
}

/* Reads optional toolbox.json in /kaihen/plugins/<id>/toolbox.json for display name & multicore */
static void parseToolboxJson(S2PluginInfo *dst) {
    snprintf(dst->title, sizeof(dst->title), "%s", dst->id);
    dst->multicore = false;

    char path[320];
    snprintf(path, sizeof(path), PLUGIN_FOLDER "/%.*s/toolbox.json", NAME_LENGTH, dst->id);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;

    char buf[1024];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    /* Extract "name": "..." */
    const char *k = strstr(buf, "\"name\"");
    if (k) {
        const char *colon = strchr(k + 6, ':');
        if (colon) {
            const char *q1 = strchr(colon + 1, '"');
            if (q1) {
                q1++;
                const char *q2 = strchr(q1, '"');
                if (q2 && q2 > q1) {
                    size_t len = (size_t)(q2 - q1);
                    if (len >= sizeof(dst->title))
                        len = sizeof(dst->title) - 1;
                    memcpy(dst->title, q1, len);
                    dst->title[len] = '\0';
                }
            }
        }
    }

    /* Extract "multicore": true */
    const char *mc = strstr(buf, "\"multicore\"");
    if (mc) {
        const char *colon = strchr(mc + 11, ':');
        if (colon) {
            const char *p = colon + 1;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
            if (strncmp(p, "true", 4) == 0)
                dst->multicore = true;
        }
    }
}

/* --- Changed-file detection (.nso vs packaged .nsp) ----------------------- */

static FILE *openPluginFile(const char *name) {
    char path[320];
    pluginFilePath(path, sizeof(path), name, "nso");
    FILE *f = fopen(path, "rb");
    if (f) return f;
    snprintf(path, sizeof(path), PLUGIN_FOLDER "/%.*s.nso", NAME_LENGTH, name);
    return fopen(path, "rb");
}

static bool packageDiffers(FILE *file, FILE *package) {
    static u8 file_bytes[0x10000];
    static u8 pkg_bytes[0x10000];
    u64 pkg_size = 0;
    size_t count = 0;

    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    rewind(file);

    fseek(package, 16 + 8, SEEK_SET);
    if (fread(&pkg_size, sizeof(pkg_size), 1, package) != 1)
        return true;
    if (size < 0 || pkg_size != (u64)size)
        return true;

    fseek(package, PACKAGE_MAIN_OFFSET, SEEK_SET);
    while ((count = fread(file_bytes, 1, sizeof(file_bytes), file)) > 0) {
        if (fread(pkg_bytes, 1, count, package) != count)
            return true;
        if (memcmp(file_bytes, pkg_bytes, count) != 0)
            return true;
    }
    return false;
}

static bool fileChanged(const char *name) {
    char path[320];
    bool changed = false;
    FILE *file = openPluginFile(name);
    pluginFilePath(path, sizeof(path), name, "nsp");
    FILE *pkg = fopen(path, "rb");
    if (file && pkg)
        changed = packageDiffers(file, pkg);
    if (file) fclose(file);
    if (pkg) fclose(pkg);
    return changed;
}

/* --- Plugin Discovery & State Polling ------------------------------------- */

static void addFound(const char *name, size_t len, bool on_sd) {
    if (len == 0 || len >= HEN_PLUGIN_NAME_SIZE || (len == 9 && memcmp(name, "layeredfs", 9) == 0))
        return;

    for (int i = 0; i < s_plugin_count; i++) {
        if (strlen(s_plugins[i].id) == len && memcmp(s_plugins[i].id, name, len) == 0)
            return;
    }
    if (s_plugin_count >= S2_MAX_PLUGINS)
        return;

    S2PluginInfo *dst = &s_plugins[s_plugin_count++];
    memset(dst, 0, sizeof(*dst));
    memcpy(dst->id, name, len);
    dst->id[len] = '\0';
    dst->on_sd = on_sd;
    dst->state = S2PluginState_Stopped;
    parseToolboxJson(dst);
}

static int comparePlugins(const void *a, const void *b) {
    const S2PluginInfo *pa = (const S2PluginInfo *)a;
    const S2PluginInfo *pb = (const S2PluginInfo *)b;
    int order = strcasecmp(pa->title, pb->title);
    return order ? order : strcmp(pa->id, pb->id);
}

static void findOnSd(void) {
    DIR *dir = opendir(PLUGIN_FOLDER);
    if (!dir)
        return;

    const struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        const char *name = ent->d_name;
        const size_t len = strlen(name);
        if (name[0] == '.' || strcmp(name, "__MACOSX") == 0)
            continue;

        char path[320];
        struct stat st;
        snprintf(path, sizeof(path), PLUGIN_FOLDER "/%s", name);
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            pluginFilePath(path, sizeof(path), name, "nso");
            if (len <= NAME_LENGTH && fileExists(path))
                addFound(name, len, true);
        } else if (len > 4 && strcmp(name + len - 4, ".nso") == 0) {
            addFound(name, len - 4, true);
        }
    }
    closedir(dir);
}

static void findRunning(void) {
    if (!s_connected)
        return;
    HenPluginName running;
    for (u32 i = 0; R_SUCCEEDED(henGetRunningPluginName(&s_hen, i, &running)); i++) {
        size_t len = strnlen(running.name, sizeof(running.name));
        addFound(running.name, len, false);
    }
}

static void updateStates(void) {
    if (!s_connected)
        return;
    HenPluginName tmp;
    /* Index 0 makes HEN prune exited plugins. */
    henGetRunningPluginName(&s_hen, 0, &tmp);

    for (int i = 0; i < s_plugin_count; i++) {
        HenPluginName p = makePluginName(s_plugins[i].id);
        HenPluginProcess proc;
        if (R_SUCCEEDED(henGetPluginProcess(&s_hen, &p, &proc))) {
            s_plugins[i].state = mapHenState(proc.state);
        }
    }
}

static void reloadPluginList(void) {
    s_plugin_count = 0;
    findOnSd();
    findRunning();
    if (s_plugin_count > 1)
        qsort(s_plugins, (size_t)s_plugin_count, sizeof(s_plugins[0]), comparePlugins);

    updateStates();
    for (int i = 0; i < s_plugin_count; i++) {
        s_plugins[i].changed = s_plugins[i].on_sd &&
                               s_plugins[i].state != S2PluginState_Stopped &&
                               fileChanged(s_plugins[i].id);
    }
}

/* --- Connection to kaiHEN ------------------------------------------------- */

static Result connectToHen(void) {
    if (serviceIsActive(&s_hen))
        return 0;

    Service ro = {0};
    Service hen = {0};
    HenPluginActionStatus status = {0};

    Result rc = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(rc))
        rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_SUCCEEDED(rc))
        rc = henGetPluginActionStatus(&hen, &status);

    if (R_SUCCEEDED(rc)) {
        s_hen = hen;
        s_connected = true;
        s_connect_err[0] = '\0';
    } else {
        if (serviceIsActive(&hen))
            serviceClose(&hen);
        s_connected = false;
        if (rc == KAIHEN_RESULT_UNKNOWN_COMMAND) {
            snprintf(s_connect_err, sizeof(s_connect_err),
                     "This kaiHEN does not support live plugins. Update to kaiHEN 1.0+.");
        } else {
            snprintf(s_connect_err, sizeof(s_connect_err),
                     "Requires kaiHEN 1.0+ (connect error 0x%x).", rc);
        }
    }
    return rc;
}

/* --- Plugin Action Execution ---------------------------------------------- */

static const char *stageText(u32 stage) {
    switch (stage) {
    case HenPluginStage_OpenProcessManager: return "opening process manager";
    case HenPluginStage_Package:            return "reading plugin file";
    case HenPluginStage_Stop:               return "stopping plugin";
    case HenPluginStage_Launch:             return "creating process";
    case HenPluginStage_Restore:            return "restoring loader";
    case HenPluginStage_Start:              return "starting process";
    case HenPluginStage_Handoff:            return "connecting plugin";
    case HenPluginStage_Ready:              return "waiting for ready";
    default:                                return "preparing";
    }
}

static const char *actionText(HenPluginAction action) {
    switch (action) {
    case HenPluginAction_Start:        return "Starting";
    case HenPluginAction_Stop:         return "Stopping";
    case HenPluginAction_ForceStop:    return "Force stopping";
    case HenPluginAction_ForceRestart: return "Force restarting";
    default:                           return "Restarting";
    }
}

static void showFailure(Result rc, u32 stage) {
    switch (rc) {
    case KAIHEN_RESULT_BAD_PLUGIN_FILE:
        setMessage("%s: Plugin file is damaged.", s_active);
        break;
    case KAIHEN_RESULT_PLUGIN_EXITED:
        setMessage("%s: Plugin crashed during start.", s_active);
        break;
    case KAIHEN_RESULT_PLUGIN_BUSY:
        setMessage("%s: kaiHEN is busy, try again.", s_active);
        break;
    case KAIHEN_RESULT_PLUGIN_UNKNOWN:
        setMessage("%s: Unknown process, restart console.", s_active);
        break;
    case KAIHEN_RESULT_PLUGIN_STILL_RUNNING:
        setMessage("%s: Plugin is still exiting.", s_active);
        break;
    default:
        setMessage("%s: Failed while %s (0x%x).", s_active, stageText(stage), rc);
        break;
    }
}

static void showSuccess(u32 outcome) {
    switch (outcome) {
    case HenPluginOutcome_Stopped:
        setMessage("%s stopped.", s_active);
        break;
    case HenPluginOutcome_NotReady:
        setMessage("%s running (did not signal ready).", s_active);
        break;
    case HenPluginOutcome_TooManyServices:
        setMessage("%s cannot run (too many services).", s_active);
        break;
    default:
        setMessage("%s started.", s_active);
        break;
    }
}

static void runAction(void) {
    if (!s_connected)
        return;
    HenPluginName p = makePluginName(s_active);
    Result rc = henRunPluginAction(&s_hen, &p, s_action);
    if (R_FAILED(rc)) {
        showFailure(rc, HenPluginStage_None);
        return;
    }
    s_busy = true;
    s_next_poll = 0;
    setMessage("%s %s...", actionText(s_action), s_active);
}

static void pollAction(void) {
    HenPluginActionStatus status = {0};
    Result rc = henGetPluginActionStatus(&s_hen, &status);
    if (R_FAILED(rc) || status.phase == HenPluginActionPhase_Finished) {
        s_busy = false;
        if (R_FAILED(rc))
            showFailure(rc, HenPluginStage_None);
        else if (R_FAILED(status.result))
            showFailure(status.result, status.stage);
        else
            showSuccess(status.outcome);

        reloadPluginList();

        if (R_SUCCEEDED(rc) && status.result == KAIHEN_RESULT_PLUGIN_STILL_RUNNING) {
            bool is_restart = (s_action == HenPluginAction_Restart);
            s_force_prompt = is_restart ? S2ForcePrompt_Restart : S2ForcePrompt_Stop;
            s_action = is_restart ? HenPluginAction_ForceRestart : HenPluginAction_ForceStop;
            snprintf(s_force_text, sizeof(s_force_text),
                     "%s is still running and may be cleaning up.", s_active);
        }
    }
}

/* --- kaiHEN Hot Reload Thread --------------------------------------------- */

static void reloadReport(S2ReloadState st, float prog, const char *txt) {
    mutexLock(&s_reload_lock);
    if (s_reload_state == S2Reload_Running) {
        s_reload_state = st;
        s_reload_progress = prog;
        snprintf(s_reload_text, sizeof(s_reload_text), "%s", txt);
    }
    mutexUnlock(&s_reload_lock);
}

static bool followOldHen(void) {
    const u64 deadline = armGetSystemTick() + armNsToTicks(RELOAD_BEGIN_SECONDS * NS_PER_SECOND);
    HenReloadStatus status = {0};
    char text[256];

    while (R_SUCCEEDED(henGetReloadStatus(&s_hen, &status))) {
        if (status.phase == HenReloadPhase_None) {
            reloadReport(S2Reload_Failed, 0.0f, "The reload was cancelled.");
            return false;
        }
        if (status.phase == HenReloadPhase_Failed) {
            snprintf(text, sizeof(text), "Reload failed (step %u, 0x%x). Old kaiHEN is still running.",
                     status.stage, status.result);
            reloadReport(S2Reload_Failed, 0.0f, text);
            return false;
        }
        if (status.phase == HenReloadPhase_Waiting && armGetSystemTick() > deadline) {
            if (R_SUCCEEDED(henCancelReload(&s_hen))) {
                reloadReport(S2Reload_Failed, 0.0f, "kaiHEN is busy. Nothing was reloaded.");
                return false;
            }
        }
        float p = 0.05f + 0.07f * (float)status.stage;
        if (p > 0.72f) p = 0.72f;
        reloadReport(S2Reload_Running, p, "Reloading kaiHEN...");
        svcSleepThread(RELOAD_POLL_NS);
    }
    return true;
}

static void followNewHen(Service *next) {
    HenReloadStatus status = {0};
    char text[256];
    Result rc;

    while (R_SUCCEEDED(rc = henGetReloadStatus(next, &status)) &&
           status.phase != HenReloadPhase_Finished &&
           status.phase != HenReloadPhase_Failed) {
        reloadReport(S2Reload_Running, 0.82f, "Starting new kaiHEN & plugins...");
        svcSleepThread(RELOAD_POLL_NS);
    }

    if (R_FAILED(rc) || status.phase == HenReloadPhase_Failed) {
        snprintf(text, sizeof(text), "New kaiHEN did not answer (0x%x). Restart the console.",
                 R_FAILED(rc) ? rc : status.result);
    } else if (status.stage == HenReloadStage_ReplaceRo || R_FAILED(status.result)) {
        snprintf(text, sizeof(text), "kaiHEN reloaded with an error (0x%x). Restart the console.",
                 status.result);
    } else {
        snprintf(text, sizeof(text), "kaiHEN reloaded! Plugins: %u started, %u failed.",
                 status.plugins_started, status.plugins_failed);
    }
    reloadReport(S2Reload_Done, 1.0f, text);
}

static void reloadThreadFunc(void *arg) {
    (void)arg;
    Service next = {0};
    char text[256];

    Result rc = henReloadFromApplication(&s_hen, &next);
    if (R_FAILED(rc)) {
        if (rc == KAIHEN_RESULT_UNKNOWN_COMMAND) {
            snprintf(text, sizeof(text), "This kaiHEN cannot reload itself. Restart the console.");
        } else {
            snprintf(text, sizeof(text), "kaiHEN cannot reload now (0x%x).", rc);
        }
        reloadReport(S2Reload_Failed, 0.0f, text);
        return;
    }

    if (followOldHen())
        followNewHen(&next);

    svcCloseHandle(next.session);
}

static void holdConsole(bool hold) {
    if (hold)
        appletBeginBlockingHomeButtonShortAndLongPressed(0);
    else
        appletEndBlockingHomeButtonShortAndLongPressed();
    appletSetAutoSleepDisabled(hold);
}

static void joinReloadThread(void) {
    if (!s_reload_has_thread)
        return;
    threadWaitForExit(&s_reload_thread);
    threadClose(&s_reload_thread);
    s_reload_has_thread = false;
}

/* --- Public API ----------------------------------------------------------- */

bool switch2PluginsOpen(void) {
    connectToHen();
    if (!s_busy)
        clearMessage();
    s_force_prompt = S2ForcePrompt_None;
    s_next_poll = 0;
    reloadPluginList();
    return s_connected;
}

void switch2PluginsExit(void) {
    if (s_reload_state != S2Reload_Running)
        joinReloadThread();
    if (serviceIsActive(&s_hen)) {
        serviceClose(&s_hen);
    }
    s_connected = false;
}

void switch2PluginsUpdate(void) {
    /* Update reload state first while the reload thread is still owned */
    if (s_reload_has_thread) {
        mutexLock(&s_reload_lock);
        if (s_reload_state == S2Reload_Running &&
            armGetSystemTick() - s_reload_start_tick > armNsToTicks(RELOAD_STUCK_SECONDS * NS_PER_SECOND)) {
            s_reload_state = S2Reload_Done;
            s_reload_has_thread = false;
            s_reload_progress = 1.0f;
            snprintf(s_reload_text, sizeof(s_reload_text), "kaiHEN did not restart. Restart the console.");
        }
        S2ReloadState st = s_reload_state;
        mutexUnlock(&s_reload_lock);

        if (st != S2Reload_Running) {
            joinReloadThread();
            holdConsole(false);
            if (st == S2Reload_Done)
                s_reload_must_exit = true;
        }
        return;
    }

    if (!s_connected)
        return;

    const u64 now = armTicksToNs(armGetSystemTick());
    if (now < s_next_poll)
        return;

    if (s_busy)
        pollAction();
    else
        updateStates();

    s_next_poll = now + (s_busy ? ACTION_POLL_NS : STATE_POLL_NS);
}

void switch2PluginsRefresh(void) {
    if (s_busy)
        return;
    connectToHen();
    clearMessage();
    reloadPluginList();
}

bool switch2PluginsConnected(void) { return s_connected; }
const char *switch2PluginsConnectError(void) { return s_connect_err; }
int switch2PluginsCount(void) { return s_plugin_count; }

int switch2PluginsRunningCount(void) {
    int n = 0;
    for (int i = 0; i < s_plugin_count; i++) {
        if (s_plugins[i].state == S2PluginState_Running)
            n++;
    }
    return n;
}

const S2PluginInfo *switch2PluginsGet(int index) {
    if (index < 0 || index >= s_plugin_count)
        return NULL;
    return &s_plugins[index];
}

const char *switch2PluginsStateText(const S2PluginInfo *p) {
    if (!p) return "Stopped";
    switch (p->state) {
    case S2PluginState_Running:
        if (!p->on_sd) return "Running (deleted)";
        return p->changed ? "Running (updated)" : "Running";
    case S2PluginState_Closing: return "Closing";
    case S2PluginState_Unknown: return "Unknown";
    default:                    return "Stopped";
    }
}

bool switch2PluginsBusy(void) { return s_busy; }
const char *switch2PluginsMessage(void) { return s_message; }

void switch2PluginsActivate(int index) {
    if (!s_connected || s_busy || index < 0 || index >= s_plugin_count)
        return;
    const S2PluginInfo *p = &s_plugins[index];
    if (!p->on_sd) {
        setMessage("%s: .nso is missing from /kaihen/plugins.", p->id);
        return;
    }
    snprintf(s_active, sizeof(s_active), "%.*s", NAME_LENGTH, p->id);
    s_action = (p->state == S2PluginState_Stopped) ? HenPluginAction_Start : HenPluginAction_Restart;
    runAction();
}

void switch2PluginsStop(int index) {
    if (!s_connected || s_busy || index < 0 || index >= s_plugin_count)
        return;
    const S2PluginInfo *p = &s_plugins[index];
    if (p->state == S2PluginState_Stopped) {
        setMessage("%s is not running.", p->title);
        return;
    }
    snprintf(s_active, sizeof(s_active), "%.*s", NAME_LENGTH, p->id);
    s_action = HenPluginAction_Stop;
    runAction();
}

void switch2PluginsForceStop(int index) {
    if (!s_connected || s_busy || index < 0 || index >= s_plugin_count)
        return;
    const S2PluginInfo *p = &s_plugins[index];
    if (p->state == S2PluginState_Stopped) {
        setMessage("%s is not running.", p->title);
        return;
    }
    snprintf(s_active, sizeof(s_active), "%.*s", NAME_LENGTH, p->id);
    s_action = HenPluginAction_ForceStop;
    s_force_prompt = S2ForcePrompt_Stop;
    snprintf(s_force_text, sizeof(s_force_text),
             "Force stop %s? It gets no chance to clean up.", p->title);
}

S2ForcePrompt switch2PluginsForcePrompt(void) { return s_force_prompt; }
const char *switch2PluginsForcePromptText(void) { return s_force_text; }

void switch2PluginsForceConfirm(void) {
    if (s_force_prompt == S2ForcePrompt_None)
        return;
    s_force_prompt = S2ForcePrompt_None;
    if (!s_busy)
        runAction();
}

void switch2PluginsForceCancel(void) {
    s_force_prompt = S2ForcePrompt_None;
}

void switch2ReloadAsk(void) {
    if (s_busy || s_reload_state != S2Reload_Idle)
        return;
    if (!s_connected)
        connectToHen();
    if (!s_connected) {
        s_reload_state = S2Reload_Failed;
        s_reload_progress = 0.0f;
        snprintf(s_reload_text, sizeof(s_reload_text), "%s",
                 s_connect_err[0] ? s_connect_err : "Requires kaiHEN 1.0+ to reload.");
        return;
    }
    s_reload_state = S2Reload_Confirm;
    s_reload_progress = 0.0f;
    snprintf(s_reload_text, sizeof(s_reload_text),
             "Plugins will restart and Homebrew Menu will close.");
}

void switch2ReloadConfirm(void) {
    if (s_reload_state != S2Reload_Confirm)
        return;

    mutexLock(&s_reload_lock);
    s_reload_state = S2Reload_Running;
    s_reload_progress = 0.02f;
    snprintf(s_reload_text, sizeof(s_reload_text), "Reloading kaiHEN...");
    mutexUnlock(&s_reload_lock);

    s_reload_start_tick = armGetSystemTick();
    holdConsole(true);

    if (R_FAILED(threadCreate(&s_reload_thread, reloadThreadFunc, NULL, NULL, 0x20000, 0x2c, -2))) {
        holdConsole(false);
        s_reload_state = S2Reload_Failed;
        snprintf(s_reload_text, sizeof(s_reload_text), "Could not create reload thread.");
        return;
    }
    if (R_FAILED(threadStart(&s_reload_thread))) {
        threadClose(&s_reload_thread);
        holdConsole(false);
        s_reload_state = S2Reload_Failed;
        snprintf(s_reload_text, sizeof(s_reload_text), "Could not start reload thread.");
        return;
    }
    s_reload_has_thread = true;
}

void switch2ReloadCancel(void) {
    if (s_reload_state == S2Reload_Confirm)
        s_reload_state = S2Reload_Idle;
}

void switch2ReloadDismiss(void) {
    if (s_reload_state == S2Reload_Failed)
        s_reload_state = S2Reload_Idle;
}

S2ReloadState switch2ReloadState(void) {
    mutexLock(&s_reload_lock);
    S2ReloadState st = s_reload_state;
    mutexUnlock(&s_reload_lock);
    return st;
}

float switch2ReloadProgress(void) {
    mutexLock(&s_reload_lock);
    float p = s_reload_progress;
    mutexUnlock(&s_reload_lock);
    return p;
}

const char *switch2ReloadText(void) {
    static char copy[256];
    mutexLock(&s_reload_lock);
    snprintf(copy, sizeof(copy), "%s", s_reload_text);
    mutexUnlock(&s_reload_lock);
    return copy;
}

bool switch2ReloadIsActive(void) {
    return switch2ReloadState() != S2Reload_Idle;
}

bool switch2ReloadMustExit(void) {
    return s_reload_must_exit;
}

#else
bool switch2PluginsOpen(void) { return false; }
void switch2PluginsExit(void) {}
void switch2PluginsUpdate(void) {}
void switch2PluginsRefresh(void) {}
bool switch2PluginsConnected(void) { return false; }
const char *switch2PluginsConnectError(void) { return "Requires kaiHEN 1.0+."; }
int switch2PluginsCount(void) { return 0; }
int switch2PluginsRunningCount(void) { return 0; }
const S2PluginInfo *switch2PluginsGet(int index) { (void)index; return NULL; }
const char *switch2PluginsStateText(const S2PluginInfo *p) { (void)p; return "Stopped"; }
bool switch2PluginsBusy(void) { return false; }
const char *switch2PluginsMessage(void) { return ""; }
void switch2PluginsActivate(int index) { (void)index; }
void switch2PluginsStop(int index) { (void)index; }
void switch2PluginsForceStop(int index) { (void)index; }
S2ForcePrompt switch2PluginsForcePrompt(void) { return S2ForcePrompt_None; }
const char *switch2PluginsForcePromptText(void) { return ""; }
void switch2PluginsForceConfirm(void) {}
void switch2PluginsForceCancel(void) {}
void switch2ReloadAsk(void) {}
void switch2ReloadConfirm(void) {}
void switch2ReloadCancel(void) {}
void switch2ReloadDismiss(void) {}
S2ReloadState switch2ReloadState(void) { return S2Reload_Idle; }
float switch2ReloadProgress(void) { return 0.0f; }
const char *switch2ReloadText(void) { return ""; }
bool switch2ReloadIsActive(void) { return false; }
bool switch2ReloadMustExit(void) { return false; }
#endif
