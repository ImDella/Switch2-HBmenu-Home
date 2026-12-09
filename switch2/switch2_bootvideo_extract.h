/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Boot video frame extraction from a video file, on the console.
 */
#ifndef HBMENU_SWITCH2_BOOTVIDEO_EXTRACT_H
#define HBMENU_SWITCH2_BOOTVIDEO_EXTRACT_H

#include <stdbool.h>

typedef struct BvExtractor BvExtractor;

typedef enum {
    BvExtract_Running = 0,
    BvExtract_Done,
    BvExtract_Error,
} BvExtractStatus;

/* Opens `video_path` and prepares to write frame_NNNN.jpg into `out_dir`,
 * which must already exist. `max_frames` caps the sequence; `max_fps` caps the
 * output rate (the source rate is kept when it is lower). Returns NULL on
 * failure, with the reason available from bvExtractError. */
BvExtractor *bvExtractOpen(const char *video_path, const char *out_dir,
                           int max_frames, double max_fps);

/* Decodes and writes frames for about `ms_budget` milliseconds. Call
 * repeatedly until it stops returning BvExtract_Running. */
BvExtractStatus bvExtractStep(BvExtractor *ex, double ms_budget);

/* Frames written so far. */
int bvExtractFrameCount(const BvExtractor *ex);

/* How many frames the clip is expected to produce, for a progress bar. */
int bvExtractExpectedFrames(const BvExtractor *ex);

/* Output properties, known once the extractor is open. */
double bvExtractFps(const BvExtractor *ex);
int bvExtractWidth(const BvExtractor *ex);
int bvExtractHeight(const BvExtractor *ex);

/* Human readable failure reason, or "" when there is none. */
const char *bvExtractError(const BvExtractor *ex);

/* Releases everything. Safe to pass NULL. */
void bvExtractClose(BvExtractor *ex);

/* Removes frame_NNNN.jpg for NNNN >= count, so re-extracting a shorter clip
 * does not leave the tail of the previous one behind. */
void bvExtractTrimFrames(const char *out_dir, int count);

#endif
