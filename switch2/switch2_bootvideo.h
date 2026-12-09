/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Switch 2 boot video: one or more clips, each a JPEG frame sequence in a
 * folder, optionally built on the console from a video file.
 */
#ifndef HBMENU_SWITCH2_BOOTVIDEO_H
#define HBMENU_SWITCH2_BOOTVIDEO_H

#include <stdbool.h>

/* When the clip plays. Stored in the settings file as the same number. */
enum {
    Switch2BootVideo_FirstOpening = 0, /* once per console session */
    Switch2BootVideo_Always = 1,       /* every launch */
    Switch2BootVideo_Never = 2,
};

/* Clip choices that are not the name of a folder. */
#define SWITCH2_BOOTVIDEO_RANDOM "__RANDOM__"
/* The loose frames sitting directly in the bootvideo folder. */
#define SWITCH2_BOOTVIDEO_ROOT   "__ROOT__"

/* Decides what the clip does this launch: builds the frames for a video that
 * has been dropped in and has not been converted yet, otherwise plays.
 *
 * `clip` picks which one: an empty string takes the first clip on the card,
 * SWITCH2_BOOTVIDEO_RANDOM picks one at random for this launch, and anything
 * else names a folder under the bootvideo folder. Call once, after the
 * settings are loaded. */
void switch2BootVideoPrepare(int mode, const char *clip);

/* The clips found on the card, in the order they are offered. Only meaningful
 * after switch2BootVideoPrepare. */
int switch2BootVideoClipCount(void);
const char *switch2BootVideoClipName(int index);   /* what to store */
const char *switch2BootVideoClipLabel(int index);  /* what to show */

/* Name shown for the clip that will play, or "" when there is none. */
const char *switch2BootVideoActiveClipLabel(void);

/* Path of the selected clip's audio, or "" when it has none. */
const char *switch2BootVideoAudioPath(void);

/* Switches clip right away: converts its video first if it still needs it,
 * otherwise plays it. */
void switch2BootVideoSelectClip(const char *name);

/* True while frames are being pulled out of a video file. The caller should
 * show the progress screen and hand input to switch2BootVideoStep instead of
 * the menu. */
bool switch2BootVideoBusy(void);

/* Does a slice of extraction work. Call once per frame while busy. */
void switch2BootVideoStep(void);

/* 0..1 extraction progress, and the frame counts behind it. */
float switch2BootVideoProgress(void);
int switch2BootVideoProgressDone(void);
int switch2BootVideoProgressTotal(void);

/* Throws away an extraction in progress, keeping whatever frames already
 * exist. Used for the skip button and to give up on a stuck decode. */
void switch2BootVideoCancelExtraction(void);

/* Asks for the frames to be rebuilt from the source video on the next step. */
void switch2BootVideoRequestRebuild(void);

/* Name of the video file the frames come from, or "" when there is none. */
const char *switch2BootVideoSourceName(void);

bool switch2BootVideoActive(void);

/* Advances the clock, decodes the frame that is due and draws it. Ends
 * playback itself once the sequence has run out. */
void switch2BootVideoFrame(void);

/* Stops playback early, freeing the frame surface. Safe when not playing. */
void switch2BootVideoEnd(void);

/* True when the selected clip has frames on the SD card. */
bool switch2BootVideoAvailable(void);

/* How many frames the selected clip holds. */
int switch2BootVideoFrameCount(void);

#endif
