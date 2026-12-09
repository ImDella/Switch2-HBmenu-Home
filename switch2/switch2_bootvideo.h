/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella, Bryce4643
 * Switch 2 boot video player: streams video files directly from
 * sdmc:/config/nx-hbmenu/bootvideo/ with FFmpeg in real time (zero
 * extracted frame caches on SD).
 */
#ifndef HBMENU_SWITCH2_BOOTVIDEO_H
#define HBMENU_SWITCH2_BOOTVIDEO_H

#include <stdbool.h>

/* When the clip plays. Stored in switch2_settings.cfg as the same integer. */
enum {
    Switch2BootVideo_FirstOpening = 0, /* once per console session */
    Switch2BootVideo_Always = 1,       /* every hbmenu launch */
    Switch2BootVideo_Never = 2,
};

/* Sentinel clip setting picking a random video file per launch/preview. */
#define SWITCH2_BOOTVIDEO_RANDOM "__RANDOM__"

/* Scans sdmc:/config/nx-hbmenu/bootvideo/ and starts playback on launch when
 * enabled and due. Call before switch2ApplyBgm() so clip audio cleanly
 * suppresses startup BGM playback. */
void switch2BootVideoPrepare(int mode, const char *clip, bool audio_enabled, int volume_pct);

/* Rescans available video files in bootvideo/ without starting playback. */
void switch2BootVideoRescan(void);

/* Updates playback trigger mode and clip audio settings at runtime. */
void switch2BootVideoSetMode(int mode);
void switch2BootVideoSetAudio(bool enabled, int volume_pct);

/* Updates the stored clip selection without interrupting or hijacking the UI. */
void switch2BootVideoSelectClip(const char *clip);

/* Plays the selected (or random) clip immediately for Settings preview,
 * without updating the FirstOpening session state. */
bool switch2BootVideoPreview(const char *clip);

/* Enumerated video clips in bootvideo/, sorted case-insensitively. */
int switch2BootVideoClipCount(void);
const char *switch2BootVideoClipName(int index);
const char *switch2BootVideoActiveClipName(void);

/* Playback loop hooks for switch2_ui. */
bool switch2BootVideoActive(void);
void switch2BootVideoFrame(void);

/* Stops playback early and frees FFmpeg, audio, and GPU resources. Safe to
 * call when idle or at exit. */
void switch2BootVideoEnd(void);

#endif
