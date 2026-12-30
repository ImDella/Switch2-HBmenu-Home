/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Based on ounce-hbmenu plugins.c & reload.c (Copyright 2026 ouncebrew, ISC).
 *
 * Live kaiHEN 1.0.0 Plugin Manager & Hot Reload backend for Switch2-HBmenu-Home.
 */
#ifndef HBMENU_SWITCH2_PLUGINS_H
#define HBMENU_SWITCH2_PLUGINS_H

#include <stdbool.h>
#include <stdint.h>

#define S2_MAX_PLUGINS       128
#define S2_PLUGIN_NAME_MAX   64
#define S2_PLUGIN_TITLE_MAX  96

typedef enum {
    S2PluginState_Stopped = 0,
    S2PluginState_Running = 1,
    S2PluginState_Closing = 2,
    S2PluginState_Unknown = 3,
} S2PluginState;

typedef struct {
    char id[S2_PLUGIN_NAME_MAX];        /* Folder / .nso name sent to kaiHEN */
    char title[S2_PLUGIN_TITLE_MAX];    /* Display name (from toolbox.json if present, else id) */
    S2PluginState state;
    bool on_sd;
    bool changed;                       /* .nso differs from packaged .nsp */
    bool multicore;                     /* toolbox.json "multicore": true */
} S2PluginInfo;

typedef enum {
    S2ForcePrompt_None = 0,
    S2ForcePrompt_Stop = 1,
    S2ForcePrompt_Restart = 2,
} S2ForcePrompt;

typedef enum {
    S2Reload_Idle = 0,
    S2Reload_Confirm = 1,   /* Asking user "Reload kaiHEN?" */
    S2Reload_Running = 2,   /* Reload thread active, progress bar shown */
    S2Reload_Failed = 3,    /* Failed before replacing HEN, hbmenu can stay open */
    S2Reload_Done = 4,      /* Reload finished, hbmenu must close on dismiss */
} S2ReloadState;

/* Lifecycle */
bool switch2PluginsOpen(void);
void switch2PluginsExit(void);
void switch2PluginsUpdate(void);
void switch2PluginsRefresh(void);

/* Connection status */
bool switch2PluginsConnected(void);
const char *switch2PluginsConnectError(void);

/* Plugin list & state */
int switch2PluginsCount(void);
int switch2PluginsRunningCount(void);
const S2PluginInfo *switch2PluginsGet(int index);
const char *switch2PluginsStateText(const S2PluginInfo *p);
bool switch2PluginsBusy(void);
const char *switch2PluginsMessage(void);

/* Plugin actions (index into switch2PluginsGet) */
void switch2PluginsActivate(int index);     /* Start if stopped, else Restart */
void switch2PluginsStop(int index);         /* Graceful Stop */
void switch2PluginsForceStop(int index);    /* Opens force-stop confirmation */

/* Force Stop / Force Restart confirmation prompt */
S2ForcePrompt switch2PluginsForcePrompt(void);
const char *switch2PluginsForcePromptText(void);
void switch2PluginsForceConfirm(void);
void switch2PluginsForceCancel(void);

/* kaiHEN Hot Reload */
void switch2ReloadAsk(void);
void switch2ReloadConfirm(void);
void switch2ReloadCancel(void);
void switch2ReloadDismiss(void);
S2ReloadState switch2ReloadState(void);
float switch2ReloadProgress(void);
const char *switch2ReloadText(void);
bool switch2ReloadIsActive(void);
bool switch2ReloadMustExit(void);

#endif
