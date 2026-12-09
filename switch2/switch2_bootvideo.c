/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Switch 2 boot video.
 *
 * A clip is a JPEG frame sequence (frame_0000.jpg, frame_0001.jpg, ...) in a
 * folder under sdmc:/config/nx-hbmenu/bootvideo, so playback needs no video
 * codec: each frame is decoded with libjpeg-turbo straight into one reusable
 * GPU surface, just in time, which keeps the memory cost to a single RGBA
 * buffer.
 *
 *     bootvideo/
 *       Zelda/            one clip, chosen by folder name
 *         frame_0000.jpg ...
 *         manifest.txt
 *       Skyward/
 *         ...
 *       frame_0000.jpg    loose frames, offered as "Default"
 *       ...
 *
 * A video file dropped in the bootvideo folder is turned into a clip of its
 * own, named after the file; one dropped inside a clip folder is turned into
 * that clip. Either way it happens on the console (switch2_bootvideo_extract.c),
 * once, so a boot video is just a file to copy across: no ffmpeg on a PC. A
 * manifest records which file the frames came from, so replacing the video
 * rebuilds them and a missing manifest rebuilds them too.
 *
 * The system tick counts from boot, so it is smaller right after a restart
 * than it was during the previous session. Storing the tick at which the clip
 * last played therefore tells a fresh console session from a later hbmenu
 * launch: that is the FirstOpening mode. Always ignores the record and Never
 * does not play at all.
 */
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <switch.h>
#include <turbojpeg.h>

#include "render.h"
#include "switch2_bootvideo.h"
#include "switch2_bootvideo_extract.h"
#include "../common/menu.h"

#define BV_DIR         "config/nx-hbmenu/bootvideo"
#define BV_STATE       "config/nx-hbmenu/bootvideo.state"
#define BV_LOG_NAME    "extract.log"
/* Written next to the frames by the extractor, when the video had a track. */
#define BV_AUDIO_NAME  "audio.wav"

/* Screen the clip is drawn over: the UI's logical size. */
#define BV_SCREEN_W    1280.0f
#define BV_SCREEN_H    720.0f

#define BV_FPS_DEFAULT 30.0
#define BV_FPS_MAX     30.0
#define BV_MAX_FRAMES  600
/* Frames of the last picture to hold after the sequence has run out. */
#define BV_TAIL_FRAMES 6
#define BV_MAX_FILE    (8 * 1024 * 1024)
/* How long one extraction slice may run for, so the progress bar keeps moving
 * and the applet keeps answering the home button. */
#define BV_SLICE_MS    30.0

#define BV_MAX_CLIPS   32
#define BV_NAME_MAX    64
#define BV_LABEL_MAX   80

#define BV_COUNTOF(a)  (sizeof(a) / sizeof((a)[0]))

typedef enum {
    BvPhase_Idle = 0,
    BvPhase_Extracting,
    BvPhase_Playing,
} BvPhase;

typedef struct {
    char name[BV_NAME_MAX];    /* what the setting stores */
    char label[BV_LABEL_MAX];  /* what the settings screen shows */
} BvClip;

typedef struct {
    char source[128];
    long long size;
    int frames;
    double fps;
    int width, height;
} BvManifest;

typedef struct {
    char video_name[128];
    char video_path[FS_MAX_PATH];
    char out_dir[FS_MAX_PATH];
    char clip_name[BV_NAME_MAX];
    long long size;
} BvSource;

static BvPhase s_phase = BvPhase_Idle;

static RenderTexture s_tex = RenderTexture_None;
static uint8_t *s_rgba = NULL;
static tjhandle s_tj = NULL;
static int s_frames = -1;   /* -1 = not counted yet */
static int s_w = 0, s_h = 0;
static double s_fps = BV_FPS_DEFAULT;
static int s_cur = -1;
static u64 s_start = 0;

static int s_mode = Switch2BootVideo_FirstOpening;
static bool s_rebuild_pending = false;

static BvClip s_clips[BV_MAX_CLIPS];
static int s_clip_count = 0;
static char s_clip_setting[BV_NAME_MAX];
static char s_clip_dir[FS_MAX_PATH];
static bool s_clip_dir_set = false;
static char s_clip_label[BV_LABEL_MAX];
static char s_audio_path[FS_MAX_PATH];

static BvExtractor *s_ex = NULL;
static char s_src_name[128];
static long long s_src_size = 0;
static char s_ex_dir[FS_MAX_PATH];
static float s_progress = 0.0f;
static int s_progress_done = 0, s_progress_total = 0;

/* --- Paths ---------------------------------------------------------------- */

static void rootPath(char *out, size_t sz) {
    snprintf(out, sz, "%s/%s", menuGetRootBasePath(), BV_DIR);
}

static void logPath(char *out, size_t sz) {
    snprintf(out, sz, "%s/%s/%s", menuGetRootBasePath(), BV_DIR, BV_LOG_NAME);
}

static void statePath(char *out, size_t sz) {
    snprintf(out, sz, "%s/%s", menuGetRootBasePath(), BV_STATE);
}

/* A dirent name can be longer than the caller's buffers, and a clip folder
 * makes the paths long enough that snprintf cannot prove it fits, so the
 * copies are bounded by hand. */
static void copyName(char *dst, size_t sz, const char *src) {
    if (sz == 0)
        return;
    size_t n = strlen(src);
    if (n > sz - 1)
        n = sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void joinPath(const char *dir, const char *entry, char *out, size_t sz) {
    copyName(out, sz, dir);
    size_t used = strlen(out);
    if (used + 1 < sz) {
        out[used++] = '/';
        copyName(out + used, sz - used, entry);
    }
}

/* The folder a clip's frames live in. The root clip is the bootvideo folder
 * itself, which is where the loose frames sit. */
static void clipDirOf(const char *name, char *out, size_t sz) {
    if (!name || !name[0] || !strcmp(name, SWITCH2_BOOTVIDEO_ROOT))
        snprintf(out, sz, "%s/%s", menuGetRootBasePath(), BV_DIR);
    else
        snprintf(out, sz, "%s/%s/%s", menuGetRootBasePath(), BV_DIR, name);
}

/* The folder the selected clip lives in. Defaults to the loose frames, which
 * is all there is until a clip is resolved. */
static const char *clipDir(void) {
    if (!s_clip_dir_set) {
        clipDirOf(SWITCH2_BOOTVIDEO_ROOT, s_clip_dir, sizeof(s_clip_dir));
        s_clip_dir_set = true;
    }
    return s_clip_dir;
}

static void framePathIn(const char *dir, int index, char *out, size_t sz) {
    char leaf[24];
    snprintf(leaf, sizeof(leaf), "frame_%04d.jpg", index);
    joinPath(dir, leaf, out, sz);
}

static void framePath(int index, char *out, size_t sz) {
    framePathIn(clipDir(), index, out, sz);
}

static void manifestPathIn(const char *dir, char *out, size_t sz) {
    joinPath(dir, "manifest.txt", out, sz);
}

static long long fileSize(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    fclose(f);
    return sz < 0 ? -1 : (long long)sz;
}

/* --- Logging -------------------------------------------------------------- */

static void writeLog(const char *fmt, ...) {
    char path[FS_MAX_PATH];
    logPath(path, sizeof(path));
    FILE *f = fopen(path, "ab");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

/* --- Frame sequence ------------------------------------------------------- */

/* The frames are contiguous from zero, so the first miss is the end. */
static int countFramesIn(const char *dir) {
    int n = 0;
    while (n < BV_MAX_FRAMES) {
        char path[FS_MAX_PATH];
        framePathIn(dir, n, path, sizeof(path));
        FILE *f = fopen(path, "rb");
        if (!f)
            break;
        fclose(f);
        n++;
    }
    return n;
}

static int countFrames(void) {
    if (s_frames < 0)
        s_frames = countFramesIn(clipDir());
    return s_frames;
}

/* True when the console has restarted since the clip last played. */
static bool shouldPlay(void) {
    char path[FS_MAX_PATH];
    statePath(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    const u64 now = armGetSystemTick();
    if (!f)
        return true;
    unsigned long long stored = 0;
    if (fscanf(f, "%llu", &stored) != 1)
        stored = 0;
    fclose(f);
    return now < (u64)stored;
}

static void markPlayed(void) {
    char path[FS_MAX_PATH];
    statePath(path, sizeof(path));
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "%llu\n", (unsigned long long)armGetSystemTick());
    fclose(f);
}

/* --- Clip list ------------------------------------------------------------ */

static bool isDirectory(const char *path) {
    DIR *d = opendir(path);
    if (!d)
        return false;
    closedir(d);
    return true;
}

static bool hasFirstFrame(const char *dir) {
    char path[FS_MAX_PATH];
    framePathIn(dir, 0, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

static int cmpClip(const void *a, const void *b) {
    const BvClip *ca = (const BvClip *)a;
    const BvClip *cb = (const BvClip *)b;
    return strcasecmp(ca->label, cb->label);
}

/* Every folder under the bootvideo folder that holds frames is a clip. The
 * loose frames in the bootvideo folder itself come last, as "Default", so an
 * unset choice lands on a clip that was made on purpose. */
static void buildClipList(void) {
    s_clip_count = 0;

    char root[FS_MAX_PATH];
    rootPath(root, sizeof(root));

    DIR *d = opendir(root);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (s_clip_count >= BV_MAX_CLIPS - 1)
                break;
            if (ent->d_name[0] == '.')
                continue;
            if (strlen(ent->d_name) >= BV_NAME_MAX)
                continue;
            char sub[FS_MAX_PATH];
            joinPath(root, ent->d_name, sub, sizeof(sub));
            if (!isDirectory(sub) || !hasFirstFrame(sub))
                continue;
            copyName(s_clips[s_clip_count].name, BV_NAME_MAX, ent->d_name);
            copyName(s_clips[s_clip_count].label, BV_LABEL_MAX, ent->d_name);
            s_clip_count++;
        }
        closedir(d);
    }

    if (s_clip_count > 1)
        qsort(s_clips, (size_t)s_clip_count, sizeof(BvClip), cmpClip);

    if (hasFirstFrame(root) && s_clip_count < BV_MAX_CLIPS) {
        copyName(s_clips[s_clip_count].name, BV_NAME_MAX, SWITCH2_BOOTVIDEO_ROOT);
        copyName(s_clips[s_clip_count].label, BV_LABEL_MAX, "Default");
        s_clip_count++;
    }
}

/* Works out which clip plays, and points the frame paths at it. */
static void resolveClip(const char *want) {
    buildClipList();

    const char *pick = want ? want : "";

    if (!pick[0]) {
        /* Nothing chosen: the first clip on the card. */
        if (s_clip_count > 0)
            pick = s_clips[0].name;
    } else if (!strcmp(pick, SWITCH2_BOOTVIDEO_RANDOM)) {
        /* Only clips with something to play are candidates. */
        const char *candidates[BV_MAX_CLIPS];
        int n = 0;
        for (int i = 0; i < s_clip_count; i++) {
            char dir[FS_MAX_PATH];
            clipDirOf(s_clips[i].name, dir, sizeof(dir));
            if (countFramesIn(dir) > 0)
                candidates[n++] = s_clips[i].name;
        }
        if (n > 0)
            pick = candidates[rand() % n];
        else if (s_clip_count > 0)
            pick = s_clips[0].name;
    }

    /* A clip that has been renamed or removed falls back to the first one. */
    bool found = false;
    for (int i = 0; i < s_clip_count; i++) {
        if (!strcmp(s_clips[i].name, pick)) {
            found = true;
            break;
        }
    }
    if (!found && s_clip_count > 0)
        pick = s_clips[0].name;

    copyName(s_clip_setting, BV_NAME_MAX, pick);
    clipDirOf(pick, s_clip_dir, sizeof(s_clip_dir));
    s_clip_dir_set = true;
    s_frames = -1;

    s_clip_label[0] = '\0';
    for (int i = 0; i < s_clip_count; i++) {
        if (!strcmp(s_clips[i].name, pick)) {
            copyName(s_clip_label, BV_LABEL_MAX, s_clips[i].label);
            break;
        }
    }

    /* The clip's own audio, when the video it came from had a track. */
    s_audio_path[0] = '\0';
    char audio[FS_MAX_PATH];
    joinPath(s_clip_dir, BV_AUDIO_NAME, audio, sizeof(audio));
    FILE *af = fopen(audio, "rb");
    if (af) {
        fclose(af);
        copyName(s_audio_path, sizeof(s_audio_path), audio);
    }
}

/* --- Manifest ------------------------------------------------------------- */

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    return s;
}

static bool readManifestIn(const char *dir, BvManifest *m) {
    memset(m, 0, sizeof(*m));
    char path[FS_MAX_PATH];
    manifestPathIn(dir, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *key = trim(line);
        char *val = trim(eq + 1);
        if (!strcmp(key, "source"))      snprintf(m->source, sizeof(m->source), "%s", val);
        else if (!strcmp(key, "size"))   m->size = atoll(val);
        else if (!strcmp(key, "frames")) m->frames = atoi(val);
        else if (!strcmp(key, "fps"))    m->fps = atof(val);
        else if (!strcmp(key, "width"))  m->width = atoi(val);
        else if (!strcmp(key, "height")) m->height = atoi(val);
    }
    fclose(f);
    return m->frames > 0;
}

static void writeManifestIn(const char *dir, const char *source, long long size,
                            int frames, double fps, int w, int h) {
    char path[FS_MAX_PATH];
    manifestPathIn(dir, path, sizeof(path));
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "source=%s\n", source);
    fprintf(f, "size=%lld\n", size);
    fprintf(f, "frames=%d\n", frames);
    fprintf(f, "fps=%.4f\n", fps);
    fprintf(f, "width=%d\n", w);
    fprintf(f, "height=%d\n", h);
    fclose(f);
}

/* --- Source video discovery ----------------------------------------------- */

static bool hasExtCI(const char *name, const char *ext) {
    size_t nl = strlen(name);
    size_t el = strlen(ext);
    if (nl < el)
        return false;
    for (size_t i = 0; i < el; i++) {
        if (tolower((unsigned char)name[nl - el + i]) != tolower((unsigned char)ext[i]))
            return false;
    }
    return true;
}

static bool isVideoName(const char *name) {
    static const char *const kExts[] = {
        ".mp4", ".mov", ".m4v", ".mkv", ".webm", ".avi",
        ".ts", ".h264", ".264", ".mpg", ".mpeg", ".flv", ".wmv",
    };
    for (size_t i = 0; i < BV_COUNTOF(kExts); i++) {
        if (hasExtCI(name, kExts[i]))
            return true;
    }
    return false;
}

/* The file name without its extension, usable as a folder name. */
static bool stemOf(const char *name, char *out, size_t sz) {
    const char *dot = strrchr(name, '.');
    size_t len = dot ? (size_t)(dot - name) : strlen(name);
    if (len == 0 || len >= sz || name[0] == '.')
        return false;
    for (size_t i = 0; i < len; i++) {
        const char c = name[i];
        if (c == '/' || c == '\\' || c == ':')
            return false;
        out[i] = c;
    }
    out[len] = '\0';
    return true;
}

/* True when the frames in `dir` no longer match the video they came from. */
static bool needsConversion(const char *dir, const char *video_name,
                            const char *video_path) {
    BvManifest m;
    if (!readManifestIn(dir, &m))
        return true;                        /* never converted */
    if (strcmp(m.source, video_name) != 0)
        return true;                        /* a different video */
    long long sz = fileSize(video_path);
    if (sz > 0 && sz != m.size)
        return true;                        /* same name, new contents */
    if (countFramesIn(dir) < m.frames)
        return true;                        /* frames went missing */
    return false;
}

/* Finds the first video that still has to be turned into frames. A video loose
 * in the bootvideo folder becomes a clip named after the file; one inside a
 * clip folder converts into that folder. */
static bool findPendingSource(BvSource *out) {
    char root[FS_MAX_PATH];
    rootPath(root, sizeof(root));

    DIR *d = opendir(root);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (ent->d_name[0] == '.' || !isVideoName(ent->d_name))
                continue;
            char stem[BV_NAME_MAX];
            if (!stemOf(ent->d_name, stem, sizeof(stem)))
                continue;
            char dir[FS_MAX_PATH];
            clipDirOf(stem, dir, sizeof(dir));
            char path[FS_MAX_PATH];
            joinPath(root, ent->d_name, path, sizeof(path));
            if (!needsConversion(dir, ent->d_name, path))
                continue;
            copyName(out->video_name, sizeof(out->video_name), ent->d_name);
            copyName(out->video_path, sizeof(out->video_path), path);
            copyName(out->out_dir, sizeof(out->out_dir), dir);
            copyName(out->clip_name, sizeof(out->clip_name), stem);
            out->size = fileSize(path);
            closedir(d);
            return true;
        }
        closedir(d);
    }

    /* The root clip is the folder just scanned, so it is skipped here. */
    for (int i = 0; i < s_clip_count; i++) {
        if (!strcmp(s_clips[i].name, SWITCH2_BOOTVIDEO_ROOT))
            continue;
        char dir[FS_MAX_PATH];
        clipDirOf(s_clips[i].name, dir, sizeof(dir));
        DIR *cd = opendir(dir);
        if (!cd)
            continue;
        struct dirent *ent;
        while ((ent = readdir(cd)) != NULL) {
            if (ent->d_name[0] == '.' || !isVideoName(ent->d_name))
                continue;
            char path[FS_MAX_PATH];
            joinPath(dir, ent->d_name, path, sizeof(path));
            if (!needsConversion(dir, ent->d_name, path))
                continue;
            copyName(out->video_name, sizeof(out->video_name), ent->d_name);
            copyName(out->video_path, sizeof(out->video_path), path);
            copyName(out->out_dir, sizeof(out->out_dir), dir);
            copyName(out->clip_name, sizeof(out->clip_name), s_clips[i].name);
            out->size = fileSize(path);
            closedir(cd);
            return true;
        }
        closedir(cd);
    }
    return false;
}

/* --- Playback ------------------------------------------------------------- */

static bool probeFrameSize(int index, int *w, int *h) {
    char path[FS_MAX_PATH];
    framePath(index, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    const long size = ftell(f);
    if (size <= 0 || size > BV_MAX_FILE) {
        fclose(f);
        return false;
    }
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)size);
    if (!buf) {
        fclose(f);
        return false;
    }
    const size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        return false;
    }
    int subsamp = 0, cs = 0;
    const bool ok = tjDecompressHeader3(s_tj, buf, (unsigned long)size,
                                        w, h, &subsamp, &cs) == 0;
    free(buf);
    return ok && *w > 0 && *h > 0;
}

static bool loadFrame(int index) {
    char path[FS_MAX_PATH];
    framePath(index, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    const long size = ftell(f);
    if (size <= 0 || size > BV_MAX_FILE) {
        fclose(f);
        return false;
    }
    fseek(f, 0, SEEK_SET);
    uint8_t *filebuf = malloc((size_t)size);
    if (!filebuf) {
        fclose(f);
        return false;
    }
    const size_t got = fread(filebuf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(filebuf);
        return false;
    }

    int w = 0, h = 0, subsamp = 0, cs = 0;
    bool ok = tjDecompressHeader3(s_tj, filebuf, (unsigned long)size,
                                  &w, &h, &subsamp, &cs) == 0;
    /* The surface is fixed, so a frame of another size cannot be shown. */
    if (ok && (w != s_w || h != s_h))
        ok = false;
    if (ok)
        ok = tjDecompress2(s_tj, filebuf, (unsigned long)size, s_rgba,
                           s_w, s_w * 4, s_h, TJPF_RGBA,
                           TJFLAG_FASTDCT) == 0;
    free(filebuf);
    if (!ok)
        return false;

    void *dst = renderBackendUpload(s_tex, 0, 0, s_w, s_h);
    if (!dst)
        return false;
    memcpy(dst, s_rgba, (size_t)s_w * (size_t)s_h * 4);
    return true;
}

static void releaseSurface(void) {
    if (s_tex != RenderTexture_None) {
        renderBackendReleaseTexture(s_tex);
        s_tex = RenderTexture_None;
    }
    if (s_tj) {
        tjDestroy(s_tj);
        s_tj = NULL;
    }
    free(s_rgba);
    s_rgba = NULL;
    s_cur = -1;
}

static bool startPlayback(void) {
    if (s_phase != BvPhase_Idle)
        return false;

    const int frames = countFrames();
    if (frames <= 0)
        return false;

    s_tj = tjInitDecompress();
    if (!s_tj) {
        writeLog("playback: cannot start the JPEG decoder");
        return false;
    }

    /* The manifest records the rate; the first frame gives the size, which is
     * what the surface actually has to match. */
    double fps = BV_FPS_DEFAULT;
    BvManifest m;
    if (readManifestIn(clipDir(), &m) && m.fps > 0.0)
        fps = m.fps;
    if (!(fps > 1.0) || fps > 120.0)
        fps = BV_FPS_DEFAULT;

    int w = 0, h = 0;
    if (!probeFrameSize(0, &w, &h)) {
        writeLog("playback: frame_0000.jpg is unreadable in %s", s_clip_label);
        releaseSurface();
        return false;
    }

    s_w = w;
    s_h = h;
    s_fps = fps;
    s_frames = frames;

    s_rgba = malloc((size_t)s_w * (size_t)s_h * 4);
    s_tex = renderBackendCreateTexture(s_w, s_h, RenderTextureFormat_Rgba8,
                                       RenderTextureFilter_Linear);
    if (!s_rgba || s_tex == RenderTexture_None || !loadFrame(0)) {
        writeLog("playback: cannot build the %dx%d surface", s_w, s_h);
        releaseSurface();
        return false;
    }

    s_cur = 0;
    s_start = armGetSystemTick();
    s_phase = BvPhase_Playing;
    /* Recorded now, not at the end: a clip the player skips still counts as
     * played for this session. */
    markPlayed();
    return true;
}

/* Plays the selected clip when the mode and the session say so. Used on an
 * ordinary launch, and as the fallback when a video could not be converted, so
 * a clip that already exists is never wasted. */
static void playIfDue(void) {
    if (s_mode == Switch2BootVideo_Never)
        return;
    if (s_phase != BvPhase_Idle)
        return;
    if (countFrames() <= 0)
        return;
    if (s_mode != Switch2BootVideo_Always && !shouldPlay())
        return;
    startPlayback();
}

/* --- Extraction ----------------------------------------------------------- */

static bool beginExtraction(void) {
    BvSource src;
    if (!findPendingSource(&src)) {
        writeLog("extract: no video file needs converting");
        return false;
    }

    char root[FS_MAX_PATH];
    rootPath(root, sizeof(root));
    mkdir(root, 0777);
    if (strcmp(src.out_dir, root) != 0)
        mkdir(src.out_dir, 0777);

    copyName(s_src_name, sizeof(s_src_name), src.video_name);
    copyName(s_ex_dir, sizeof(s_ex_dir), src.out_dir);
    s_src_size = src.size;

    s_ex = bvExtractOpen(src.video_path, src.out_dir, BV_MAX_FRAMES, BV_FPS_MAX);
    if (!s_ex) {
        writeLog("extract: out of memory opening %s", src.video_name);
        return false;
    }
    const char *err = bvExtractError(s_ex);
    if (err && err[0]) {
        writeLog("extract: %s: %s", src.video_name, err);
        bvExtractClose(s_ex);
        s_ex = NULL;
        return false;
    }

    s_progress = 0.0f;
    s_progress_done = 0;
    s_progress_total = bvExtractExpectedFrames(s_ex);
    s_phase = BvPhase_Extracting;
    writeLog("extract: %s (%lld bytes) -> clip %s, %d frames at %.3f fps, %dx%d",
             src.video_name, s_src_size, src.clip_name,
             bvExtractExpectedFrames(s_ex), bvExtractFps(s_ex),
             bvExtractWidth(s_ex), bvExtractHeight(s_ex));
    return true;
}

static void finishExtraction(BvExtractStatus status) {
    const char *err = bvExtractError(s_ex);
    const int written = bvExtractFrameCount(s_ex);
    const double fps = bvExtractFps(s_ex);
    const int w = bvExtractWidth(s_ex);
    const int h = bvExtractHeight(s_ex);
    bool ok = (status == BvExtract_Done) && written > 0 && !(err && err[0]);
    if (status == BvExtract_Done && written <= 0) {
        err = "no frames were produced";
        ok = false;
    }

    if (ok) {
        bvExtractTrimFrames(s_ex_dir, written);
        writeManifestIn(s_ex_dir, s_src_name, s_src_size, written, fps, w, h);
        writeLog("extract: ok, %d frames, %dx%d", written, w, h);
    } else {
        /* What was written is a whole clip of the new size, so drop the tail
         * of the previous one rather than leave the two mixed. Nothing is
         * removed when the run failed before writing a frame, which keeps a
         * clip that already worked. */
        if (written > 0)
            bvExtractTrimFrames(s_ex_dir, written);
        writeLog("extract: failed after %d frames: %s", written,
                 (err && err[0]) ? err : "unknown error");
    }

    bvExtractClose(s_ex);
    s_ex = NULL;
    s_phase = BvPhase_Idle;
    s_progress = 0.0f;
    s_progress_done = 0;
    s_progress_total = 0;

    /* A clip may have appeared, and the frames may now match the video. */
    resolveClip(s_clip_setting);

    if (ok) {
        /* A clip that has just been built plays straight away: the player
         * asked for it and this is the first time the frames exist. */
        if (s_mode != Switch2BootVideo_Never)
            startPlayback();
    } else {
        /* The conversion did not work out, but a clip from before may still
         * be there to play. */
        playIfDue();
    }
}

/* --- Public API ----------------------------------------------------------- */

void switch2BootVideoPrepare(int mode, const char *clip) {
    s_mode = mode;
    copyName(s_clip_setting, BV_NAME_MAX, clip ? clip : "");

    buildClipList();

    if (mode == Switch2BootVideo_Never) {
        resolveClip(s_clip_setting);
        return;
    }

    BvSource src;
    if (findPendingSource(&src)) {
        /* Something has been dropped in that has not been converted yet. Say
         * which clip it will become, then let the step loop do the work. */
        copyName(s_src_name, sizeof(s_src_name), src.video_name);
        s_src_size = src.size;
        s_rebuild_pending = true;
        resolveClip(s_clip_setting);
        return;
    }

    resolveClip(s_clip_setting);
    playIfDue();
}

int switch2BootVideoClipCount(void) {
    return s_clip_count;
}

const char *switch2BootVideoClipName(int index) {
    if (index < 0 || index >= s_clip_count)
        return "";
    return s_clips[index].name;
}

const char *switch2BootVideoClipLabel(int index) {
    if (index < 0 || index >= s_clip_count)
        return "";
    return s_clips[index].label;
}

const char *switch2BootVideoActiveClipLabel(void) {
    return s_clip_label;
}

const char *switch2BootVideoAudioPath(void) {
    return s_audio_path;
}

void switch2BootVideoSelectClip(const char *name) {
    copyName(s_clip_setting, BV_NAME_MAX, name ? name : "");

    if (s_phase == BvPhase_Extracting)
        return;

    buildClipList();

    BvSource src;
    if (findPendingSource(&src)) {
        s_rebuild_pending = true;
        return;
    }

    resolveClip(s_clip_setting);
    if (s_mode == Switch2BootVideo_Never)
        return;
    if (s_phase == BvPhase_Idle)
        startPlayback();
}

bool switch2BootVideoBusy(void) {
    return s_phase == BvPhase_Extracting || s_rebuild_pending;
}

void switch2BootVideoStep(void) {
    if (s_rebuild_pending) {
        s_rebuild_pending = false;
        if (!beginExtraction()) {
            /* There was nothing to convert after all, so carry on with the
             * frames that are already there. */
            resolveClip(s_clip_setting);
            playIfDue();
            return;
        }
    }
    if (s_phase != BvPhase_Extracting || !s_ex)
        return;

    const BvExtractStatus status = bvExtractStep(s_ex, BV_SLICE_MS);

    s_progress_done = bvExtractFrameCount(s_ex);
    s_progress_total = bvExtractExpectedFrames(s_ex);
    s_progress = (s_progress_total > 0)
        ? (float)s_progress_done / (float)s_progress_total : 0.0f;
    if (s_progress > 1.0f)
        s_progress = 1.0f;

    if (status == BvExtract_Running)
        return;
    finishExtraction(status);
}

float switch2BootVideoProgress(void) {
    return s_progress;
}

int switch2BootVideoProgressDone(void) {
    return s_progress_done;
}

int switch2BootVideoProgressTotal(void) {
    return s_progress_total;
}

void switch2BootVideoCancelExtraction(void) {
    s_rebuild_pending = false;
    if (s_phase != BvPhase_Extracting)
        return;
    writeLog("extract: cancelled after %d frames", bvExtractFrameCount(s_ex));
    bvExtractClose(s_ex);
    s_ex = NULL;
    s_phase = BvPhase_Idle;
    s_progress = 0.0f;
    s_progress_done = 0;
    s_progress_total = 0;
    resolveClip(s_clip_setting);
}

void switch2BootVideoRequestRebuild(void) {
    s_rebuild_pending = true;
}

const char *switch2BootVideoSourceName(void) {
    return s_src_name;
}

bool switch2BootVideoActive(void) {
    return s_phase == BvPhase_Playing;
}

void switch2BootVideoFrame(void) {
    if (s_phase != BvPhase_Playing)
        return;

    const u64 freq = armGetSystemTickFreq();
    const double elapsed = freq
        ? (double)(armGetSystemTick() - s_start) / (double)freq
        : 0.0;

    int want = (int)(elapsed * s_fps);
    if (want < 0)
        want = 0;
    if (want >= s_frames)
        want = s_frames - 1;
    if (want != s_cur && loadFrame(want))
        s_cur = want;

    renderTextureF(s_tex, 0.0f, 0.0f, BV_SCREEN_W, BV_SCREEN_H);

    const double total = (double)(s_frames + BV_TAIL_FRAMES) / s_fps;
    if (elapsed > total)
        switch2BootVideoEnd();
}

void switch2BootVideoEnd(void) {
    if (s_phase != BvPhase_Playing)
        return;
    s_phase = BvPhase_Idle;
    releaseSurface();
    s_frames = -1;
}

bool switch2BootVideoAvailable(void) {
    return countFrames() > 0;
}

int switch2BootVideoFrameCount(void) {
    return countFrames();
}
