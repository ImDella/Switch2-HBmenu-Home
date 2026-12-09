/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella, Bryce4643
 *
 * Switch 2 real-time boot video player using FFmpeg (direct file streaming).
 * Reads directly from sdmc:/config/nx-hbmenu/bootvideo/<clip> through a
 * stdio-backed AVIOContext (preventing FFmpeg from treating "sdmc:" as a URL
 * scheme), decodes video on up to 4 threads into one reusable RGBA Vulkan
 * surface, and pushes 48 kHz stereo PCM audio into switch2_sfx's ring buffer.
 */
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <switch.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#if LIBAVFORMAT_VERSION_MAJOR >= 59
typedef const AVCodec BvCodec;
typedef const uint8_t * const *BvSwrIn;
#else
typedef AVCodec BvCodec;
typedef const uint8_t **BvSwrIn;
#endif

#include "render.h"
#include "switch2_bootvideo.h"
#include "switch2_sfx.h"
#include "../common/menu.h"

#define BV_DIR             "config/nx-hbmenu/bootvideo"
#define BV_STATE           "config/nx-hbmenu/bootvideo.state"
#define BV_SCREEN_W        1280.0f
#define BV_SCREEN_H        720.0f
#define BV_MAX_H           1080
#define BV_MAX_DURATION_S  30.0
#define BV_IO_BUF          (64 * 1024)
#define BV_MAX_CLIPS       64
#define BV_NAME_MAX        128
#define BV_PATH_MAX        (FS_MAX_PATH + 160)

#define BV_VQ_CAP          128
#define BV_AQ_CAP          384
#define BV_APCM_CAP        16384
#define BV_AUDIO_RATE      48000
#define BV_AUDIO_CHANNELS  2

#define BV_COUNTOF(a)      (sizeof(a) / sizeof((a)[0]))

typedef struct {
    FILE   *fp;
    int64_t size;
} BvIo;

/* --- Clip Discovery & Selection State ------------------------------------- */

static char s_clips[BV_MAX_CLIPS][BV_NAME_MAX];
static int  s_clip_count = 0;
static char s_clip_setting[BV_NAME_MAX] = "";
static char s_active_clip[BV_NAME_MAX] = "";

static int  s_mode = Switch2BootVideo_FirstOpening;
static bool s_audio_enabled = true;
static int  s_audio_vol = 80;

/* --- Active Stream State -------------------------------------------------- */

static bool               s_playing = false;
static u64                s_start_tick = 0;

static RenderTexture      s_tex = RenderTexture_None;
static uint8_t           *s_rgba = NULL;
static int                s_w = 0;
static int                s_h = 0;
static int                s_fit_w = 0;
static int                s_fit_h = 0;
static int                s_fit_x = 0;
static int                s_fit_y = 0;

static BvIo              *s_io = NULL;
static AVIOContext       *s_avio = NULL;
static AVFormatContext   *s_fmt = NULL;
static AVCodecContext    *s_vdec = NULL;
static AVCodecContext    *s_adec = NULL;
static struct SwsContext *s_sws = NULL;
static int                s_sws_w = 0;
static int                s_sws_h = 0;
static int                s_sws_fmt = -1;
static struct SwrContext *s_swr = NULL;

static int                s_vstream = -1;
static int                s_astream = -1;
static AVFrame           *s_vframe = NULL;
static AVFrame           *s_upload_frame = NULL;
static AVFrame           *s_aframe = NULL;
static int16_t           *s_apcm = NULL;
static uint32_t           s_apcm_off = 0;
static uint32_t           s_apcm_len = 0;

static AVPacket          *s_vq[BV_VQ_CAP];
static int                s_vq_head = 0;
static int                s_vq_tail = 0;
static int                s_vq_count = 0;

static AVPacket          *s_aq[BV_AQ_CAP];
static int                s_aq_head = 0;
static int                s_aq_tail = 0;
static int                s_aq_count = 0;

static bool               s_demux_eof = false;
static bool               s_v_flushed = false;
static bool               s_a_flushed = false;
static bool               s_video_eof = false;
static bool               s_audio_eof = false;
static bool               s_has_audio = false;

static double             s_fps = 30.0;
static double             s_vtb = 1.0 / 30.0;
static int64_t            s_vframe_idx = 0;
static bool               s_vpts_base_set = false;
static double             s_vpts_base = 0.0;
static double             s_last_vpts_sec = 0.0;
static bool               s_has_next_vframe = false;
static double             s_next_vpts_sec = 0.0;
static bool               s_first_frame_pending = false;
static bool               s_eof_recorded = false;
static double             s_eof_elapsed = 0.0;

/* --- Path & Clip List Helpers --------------------------------------------- */

static void copyStr(char *dst, size_t sz, const char *src) {
    if (!dst || sz == 0)
        return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n > sz - 1)
        n = sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void joinPath(const char *dir, const char *leaf, char *out, size_t sz) {
    copyStr(out, sz, dir);
    size_t used = strlen(out);
    if (used > 0 && out[used - 1] != '/' && used + 1 < sz)
        out[used++] = '/';
    if (used < sz)
        copyStr(out + used, sz - used, leaf);
}

static void rootPath(char *out, size_t sz) {
    joinPath(menuGetRootBasePath(), BV_DIR, out, sz);
}

static void statePath(char *out, size_t sz) {
    joinPath(menuGetRootBasePath(), BV_STATE, out, sz);
}

static void clipFilePath(const char *name, char *out, size_t sz) {
    char root[BV_PATH_MAX];
    rootPath(root, sizeof(root));
    joinPath(root, name, out, sz);
}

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
        ".mp4", ".mov", ".m4v", ".mkv", ".webm",
        ".avi", ".ts",  ".mpg", ".mpeg", ".flv", ".wmv",
    };
    for (size_t i = 0; i < BV_COUNTOF(kExts); i++) {
        if (hasExtCI(name, kExts[i]))
            return true;
    }
    return false;
}

static int cmpClipName(const void *a, const void *b) {
    return strcasecmp((const char *)a, (const char *)b);
}

static void scanClips(void) {
    s_clip_count = 0;

    char root[BV_PATH_MAX];
    rootPath(root, sizeof(root));

    DIR *d = opendir(root);
    if (!d)
        return;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && s_clip_count < BV_MAX_CLIPS) {
        if (ent->d_name[0] == '.')
            continue;
        if (strlen(ent->d_name) >= BV_NAME_MAX)
            continue;
        if (!isVideoName(ent->d_name))
            continue;
        char full[BV_PATH_MAX];
        joinPath(root, ent->d_name, full, sizeof(full));
        struct stat st;
        if (stat(full, &st) != 0 || S_ISDIR(st.st_mode))
            continue;
        copyStr(s_clips[s_clip_count], BV_NAME_MAX, ent->d_name);
        s_clip_count++;
    }
    closedir(d);

    if (s_clip_count > 1)
        qsort(s_clips, (size_t)s_clip_count, BV_NAME_MAX, cmpClipName);
}

static void resolveClipName(const char *want, bool pick_random) {
    copyStr(s_clip_setting, BV_NAME_MAX, want ? want : "");

    if (s_clip_count == 0) {
        s_active_clip[0] = '\0';
        return;
    }

    if (!s_clip_setting[0]) {
        copyStr(s_active_clip, BV_NAME_MAX, s_clips[0]);
        return;
    }

    if (strcmp(s_clip_setting, SWITCH2_BOOTVIDEO_RANDOM) == 0) {
        if (pick_random || !s_active_clip[0]) {
            copyStr(s_active_clip, BV_NAME_MAX, s_clips[rand() % s_clip_count]);
            return;
        }
        /* Keep existing resolved clip if it is still on SD. */
        for (int i = 0; i < s_clip_count; i++) {
            if (strcmp(s_clips[i], s_active_clip) == 0)
                return;
        }
        copyStr(s_active_clip, BV_NAME_MAX, s_clips[rand() % s_clip_count]);
        return;
    }

    for (int i = 0; i < s_clip_count; i++) {
        if (strcmp(s_clips[i], s_clip_setting) == 0) {
            copyStr(s_active_clip, BV_NAME_MAX, s_clips[i]);
            return;
        }
    }

    copyStr(s_active_clip, BV_NAME_MAX, s_clips[0]);
}

/* --- Session State (FirstOpening) ----------------------------------------- */

static bool shouldPlayFirstOpening(void) {
    char path[BV_PATH_MAX];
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
    char path[BV_PATH_MAX];
    statePath(path, sizeof(path));
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "%llu\n", (unsigned long long)armGetSystemTick());
    fclose(f);
}

/* --- Stdio AVIO Backend --------------------------------------------------- */

static int ioRead(void *opaque, uint8_t *buf, int buf_size) {
    BvIo *io = (BvIo *)opaque;
    size_t got = fread(buf, 1, (size_t)buf_size, io->fp);
    if (got == 0) {
        if (ferror(io->fp))
            return AVERROR(EIO);
        return AVERROR_EOF;
    }
    return (int)got;
}

static int64_t ioSeek(void *opaque, int64_t offset, int whence) {
    BvIo *io = (BvIo *)opaque;
    if (whence & AVSEEK_SIZE)
        return io->size;
    whence &= ~AVSEEK_FORCE;

    int std_whence;
    switch (whence) {
    case SEEK_SET: std_whence = SEEK_SET; break;
    case SEEK_CUR: std_whence = SEEK_CUR; break;
    case SEEK_END: std_whence = SEEK_END; break;
    default:       return AVERROR(EINVAL);
    }

    if (fseek(io->fp, (long)offset, std_whence) != 0)
        return AVERROR(EIO);
    long pos = ftell(io->fp);
    return (pos < 0) ? AVERROR(EIO) : (int64_t)pos;
}

static void closeIo(void) {
    if (s_avio) {
        s_avio->opaque = NULL;
        avio_context_free(&s_avio);
    }
    if (s_io) {
        if (s_io->fp)
            fclose(s_io->fp);
        free(s_io);
        s_io = NULL;
    }
}

static bool openThroughStdio(const char *video_path) {
    BvIo *io = calloc(1, sizeof(BvIo));
    if (!io)
        return false;
    s_io = io;

    io->fp = fopen(video_path, "rb");
    if (!io->fp)
        return false;
    if (fseek(io->fp, 0, SEEK_END) != 0)
        return false;
    io->size = (int64_t)ftell(io->fp);
    rewind(io->fp);
    if (io->size <= 0)
        return false;

    uint8_t *buf = av_malloc(BV_IO_BUF);
    if (!buf)
        return false;
    s_avio = avio_alloc_context(buf, BV_IO_BUF, 0, io, ioRead, NULL, ioSeek);
    if (!s_avio) {
        av_free(buf);
        return false;
    }

    s_fmt = avformat_alloc_context();
    if (!s_fmt)
        return false;
    s_fmt->pb = s_avio;
    s_fmt->flags |= AVFMT_FLAG_CUSTOM_IO;

    if (avformat_open_input(&s_fmt, NULL, NULL, NULL) < 0)
        return false;
    return true;
}

static bool openThroughFileProtocol(const char *video_path) {
    char url[BV_PATH_MAX + 16];
    snprintf(url, sizeof(url), "file:%s", video_path);
    s_fmt = NULL;
    if (avformat_open_input(&s_fmt, url, NULL, NULL) < 0) {
        if (s_fmt) {
            avformat_close_input(&s_fmt);
            s_fmt = NULL;
        }
        return false;
    }
    return true;
}

/* --- Packet Queues & Cleanup ---------------------------------------------- */

static void clearPacketQueues(void) {
    while (s_vq_count > 0) {
        av_packet_free(&s_vq[s_vq_head]);
        s_vq_head = (s_vq_head + 1) % BV_VQ_CAP;
        s_vq_count--;
    }
    s_vq_head = s_vq_tail = 0;

    while (s_aq_count > 0) {
        av_packet_free(&s_aq[s_aq_head]);
        s_aq_head = (s_aq_head + 1) % BV_AQ_CAP;
        s_aq_count--;
    }
    s_aq_head = s_aq_tail = 0;
}

static void closeAudioOnly(void) {
    if (s_swr)
        swr_free(&s_swr);
    if (s_aframe)
        av_frame_free(&s_aframe);
    if (s_adec)
        avcodec_free_context(&s_adec);
    free(s_apcm);
    s_apcm = NULL;
    s_apcm_off = 0;
    s_apcm_len = 0;
    s_astream = -1;
    s_has_audio = false;
    s_audio_eof = true;
}

static void closeStream(void) {
    switch2ClipAudioStop();

    if (s_tex != RenderTexture_None) {
        renderBackendReleaseTexture(s_tex);
        s_tex = RenderTexture_None;
    }

    clearPacketQueues();

    if (s_sws) {
        sws_freeContext(s_sws);
        s_sws = NULL;
    }
    s_sws_w = 0;
    s_sws_h = 0;
    s_sws_fmt = -1;

    closeAudioOnly();

    if (s_vframe)
        av_frame_free(&s_vframe);
    if (s_upload_frame)
        av_frame_free(&s_upload_frame);
    if (s_vdec)
        avcodec_free_context(&s_vdec);
    if (s_fmt)
        avformat_close_input(&s_fmt);
    closeIo();

    free(s_rgba);
    s_rgba = NULL;

    s_vstream = -1;
    s_w = s_h = 0;
    s_fit_w = s_fit_h = 0;
    s_fit_x = s_fit_y = 0;
    s_playing = false;
    s_start_tick = 0;
    s_demux_eof = false;
    s_v_flushed = false;
    s_a_flushed = false;
    s_video_eof = false;
    s_vframe_idx = 0;
    s_vpts_base_set = false;
    s_vpts_base = 0.0;
    s_last_vpts_sec = 0.0;
    s_has_next_vframe = false;
    s_next_vpts_sec = 0.0;
    s_first_frame_pending = false;
    s_eof_recorded = false;
    s_eof_elapsed = 0.0;
}

/* --- Demux & Decode ------------------------------------------------------- */

static void demuxFill(void) {
    while (!s_demux_eof &&
           ((s_vq_count < BV_VQ_CAP && s_aq_count < BV_AQ_CAP) ||
            s_vq_count == 0 ||
            (s_has_audio && s_aq_count == 0))) {
        AVPacket *pkt = av_packet_alloc();
        if (!pkt)
            break;

        int rc = av_read_frame(s_fmt, pkt);
        if (rc < 0) {
            av_packet_free(&pkt);
            s_demux_eof = true;
            break;
        }

        if (pkt->stream_index == s_vstream) {
            if (s_vq_count < BV_VQ_CAP) {
                s_vq[s_vq_tail] = pkt;
                s_vq_tail = (s_vq_tail + 1) % BV_VQ_CAP;
                s_vq_count++;
            } else {
                av_packet_free(&pkt);
            }
        } else if (s_adec && s_has_audio && pkt->stream_index == s_astream) {
            if (s_aq_count < BV_AQ_CAP) {
                s_aq[s_aq_tail] = pkt;
                s_aq_tail = (s_aq_tail + 1) % BV_AQ_CAP;
                s_aq_count++;
            } else {
                av_packet_free(&pkt);
            }
        } else {
            av_packet_free(&pkt);
        }
    }
}

static bool flushPendingPcm(void) {
    while (s_apcm_off < s_apcm_len) {
        uint32_t pushed = switch2ClipAudioPush(s_apcm + s_apcm_off * BV_AUDIO_CHANNELS,
                                               s_apcm_len - s_apcm_off);
        if (pushed == 0)
            return false;
        s_apcm_off += pushed;
    }
    s_apcm_off = 0;
    s_apcm_len = 0;
    return true;
}

static bool pushConvertedPcm(const uint8_t *const *in_data, int in_samples) {
    uint8_t *out[1] = { (uint8_t *)s_apcm };
    int got = swr_convert(s_swr, out, BV_APCM_CAP, (BvSwrIn)in_data, in_samples);
    if (got <= 0)
        return true;

    s_apcm_off = 0;
    s_apcm_len = (uint32_t)got;
    return flushPendingPcm();
}

static void pumpAudio(void) {
    if (!s_has_audio || !s_adec || s_audio_eof)
        return;

    if (!flushPendingPcm())
        return;

    while (!s_audio_eof && switch2ClipAudioQueuedFrames() < 24000) {
        if (switch2ClipAudioFreeFrames() < 4096)
            break;

        int rc = avcodec_receive_frame(s_adec, s_aframe);
        if (rc == 0) {
            bool pushed_all = pushConvertedPcm((const uint8_t *const *)s_aframe->data,
                                               s_aframe->nb_samples);
            av_frame_unref(s_aframe);
            if (!pushed_all)
                break;

            /* If the resampler still holds >= BV_APCM_CAP delayed output samples,
             * keep draining before requesting another frame. */
            while (swr_get_out_samples(s_swr, 0) >= BV_APCM_CAP) {
                if (!pushConvertedPcm(NULL, 0))
                    return;
            }
            continue;
        }

        if (rc == AVERROR_EOF) {
            for (int i = 0; i < 8; i++) {
                if (!pushConvertedPcm(NULL, 0))
                    return;
                if (swr_get_out_samples(s_swr, 0) == 0)
                    break;
            }
            s_audio_eof = true;
            switch2ClipAudioMarkEof();
            break;
        }

        if (rc != AVERROR(EAGAIN)) {
            s_audio_eof = true;
            switch2ClipAudioMarkEof();
            break;
        }

        if (s_aq_count == 0 && !s_demux_eof)
            demuxFill();

        if (s_aq_count > 0) {
            AVPacket *pkt = s_aq[s_aq_head];
            int src = avcodec_send_packet(s_adec, pkt);
            if (src != AVERROR(EAGAIN)) {
                av_packet_free(&s_aq[s_aq_head]);
                s_aq_head = (s_aq_head + 1) % BV_AQ_CAP;
                s_aq_count--;
            } else {
                break;
            }
        } else if (s_demux_eof && !s_a_flushed) {
            avcodec_send_packet(s_adec, NULL);
            s_a_flushed = true;
        } else {
            break;
        }
    }
}

static bool decodeNextVideoFrame(double *out_pts_sec) {
    if (!s_vdec || s_video_eof)
        return false;

    for (;;) {
        int rc = avcodec_receive_frame(s_vdec, s_vframe);
        if (rc == 0) {
            int64_t ts = s_vframe->best_effort_timestamp;
            if (ts == AV_NOPTS_VALUE)
                ts = s_vframe->pts;
            double raw = (ts != AV_NOPTS_VALUE)
                ? ((double)ts * s_vtb)
                : ((double)s_vframe_idx / s_fps);

            if (!s_vpts_base_set) {
                s_vpts_base = raw;
                s_vpts_base_set = true;
                s_last_vpts_sec = 0.0;
                *out_pts_sec = 0.0;
            } else {
                double norm = raw - s_vpts_base;
                if (norm <= s_last_vpts_sec)
                    norm = s_last_vpts_sec + (1.0 / s_fps);
                s_last_vpts_sec = norm;
                *out_pts_sec = norm;
            }
            s_vframe_idx++;
            return true;
        }

        if (rc == AVERROR_EOF || (rc < 0 && rc != AVERROR(EAGAIN))) {
            s_video_eof = true;
            return false;
        }

        if (s_vq_count == 0 && !s_demux_eof)
            demuxFill();

        if (s_vq_count > 0) {
            AVPacket *pkt = s_vq[s_vq_head];
            int src = avcodec_send_packet(s_vdec, pkt);
            if (src != AVERROR(EAGAIN)) {
                av_packet_free(&s_vq[s_vq_head]);
                s_vq_head = (s_vq_head + 1) % BV_VQ_CAP;
                s_vq_count--;
            } else {
                return false;
            }
        } else if (s_demux_eof && !s_v_flushed) {
            avcodec_send_packet(s_vdec, NULL);
            s_v_flushed = true;
        } else {
            return false;
        }
    }
}

static bool uploadVideoFrame(const AVFrame *f) {
    if (!f || !s_rgba || s_tex == RenderTexture_None || f->width <= 0 || f->height <= 0)
        return false;

    if (!s_sws || s_sws_w != f->width || s_sws_h != f->height || s_sws_fmt != f->format) {
        if (s_sws)
            sws_freeContext(s_sws);
        s_sws = sws_getContext(f->width, f->height, (enum AVPixelFormat)f->format,
                               s_fit_w, s_fit_h, AV_PIX_FMT_RGBA,
                               SWS_BILINEAR, NULL, NULL, NULL);
        if (!s_sws)
            return false;
        s_sws_w = f->width;
        s_sws_h = f->height;
        s_sws_fmt = f->format;
    }

    uint8_t *dst[4] = {
        s_rgba + (size_t)s_fit_y * (size_t)s_w * 4 + (size_t)s_fit_x * 4,
        NULL, NULL, NULL,
    };
    int dst_stride[4] = { s_w * 4, 0, 0, 0 };
    sws_scale(s_sws, (const uint8_t *const *)f->data, f->linesize, 0, f->height,
              dst, dst_stride);

    void *gpu_dst = renderBackendUpload(s_tex, 0, 0, (uint32_t)s_w, (uint32_t)s_h);
    if (!gpu_dst)
        return false;
    memcpy(gpu_dst, s_rgba, (size_t)s_w * (size_t)s_h * 4);
    return true;
}

static void openOptionalAudio(void) {
    if (!s_audio_enabled || !s_fmt)
        return;

    BvCodec *acodec = NULL;
    s_astream = av_find_best_stream(s_fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &acodec, 0);
    if (s_astream < 0 || !acodec)
        return;

    s_adec = avcodec_alloc_context3(acodec);
    if (!s_adec)
        goto fail;
    if (avcodec_parameters_to_context(s_adec, s_fmt->streams[s_astream]->codecpar) < 0)
        goto fail;
    s_adec->thread_count = 1;
    if (avcodec_open2(s_adec, acodec, NULL) < 0)
        goto fail;

    s_aframe = av_frame_alloc();
    s_apcm = malloc((size_t)BV_APCM_CAP * BV_AUDIO_CHANNELS * sizeof(int16_t));
    if (!s_aframe || !s_apcm)
        goto fail;

#if LIBAVUTIL_VERSION_MAJOR >= 58
    AVChannelLayout in_layout = {0};
    if (s_adec->ch_layout.nb_channels > 0)
        av_channel_layout_copy(&in_layout, &s_adec->ch_layout);
    else
        av_channel_layout_default(&in_layout, BV_AUDIO_CHANNELS);
    AVChannelLayout out_layout = {0};
    av_channel_layout_default(&out_layout, BV_AUDIO_CHANNELS);

    int rc = swr_alloc_set_opts2(&s_swr, &out_layout, AV_SAMPLE_FMT_S16, BV_AUDIO_RATE,
                                 &in_layout, s_adec->sample_fmt, s_adec->sample_rate, 0, NULL);
    av_channel_layout_uninit(&in_layout);
    av_channel_layout_uninit(&out_layout);
    if (rc < 0 || !s_swr || swr_init(s_swr) < 0)
        goto fail;
#else
    int64_t in_layout = (s_adec->channel_layout != 0)
        ? (int64_t)s_adec->channel_layout
        : av_get_default_channel_layout(s_adec->channels > 0 ? s_adec->channels : BV_AUDIO_CHANNELS);
    s_swr = swr_alloc_set_opts(NULL, AV_CH_LAYOUT_STEREO, AV_SAMPLE_FMT_S16, BV_AUDIO_RATE,
                               in_layout, s_adec->sample_fmt, s_adec->sample_rate, 0, NULL);
    if (!s_swr || swr_init(s_swr) < 0)
        goto fail;
#endif

    s_has_audio = true;
    s_audio_eof = false;
    switch2ClipAudioStart(s_audio_vol);
    if (!switch2ClipAudioActive())
        goto fail;
    return;

fail:
    closeAudioOnly();
}

static bool openStream(const char *video_path) {
    closeStream();
    av_log_set_level(AV_LOG_ERROR);

    if (!openThroughStdio(video_path)) {
        closeIo();
        if (s_fmt) {
            avformat_close_input(&s_fmt);
            s_fmt = NULL;
        }
        if (!openThroughFileProtocol(video_path))
            goto fail;
    }

    if (avformat_find_stream_info(s_fmt, NULL) < 0)
        goto fail;

    BvCodec *vcodec = NULL;
    s_vstream = av_find_best_stream(s_fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &vcodec, 0);
    if (s_vstream < 0 || !vcodec)
        goto fail;

    AVStream *vst = s_fmt->streams[s_vstream];
    s_vdec = avcodec_alloc_context3(vcodec);
    if (!s_vdec)
        goto fail;
    if (avcodec_parameters_to_context(s_vdec, vst->codecpar) < 0)
        goto fail;
    s_vdec->thread_count = 4;
    if (avcodec_open2(s_vdec, vcodec, NULL) < 0)
        goto fail;

    const int src_w = s_vdec->width;
    const int src_h = s_vdec->height;
    if (src_w <= 0 || src_h <= 0)
        goto fail;

    /* Cap 16:9 presentation canvas at 1080p and letterbox preserving DAR. */
    int h = (src_h < BV_MAX_H) ? src_h : BV_MAX_H;
    h &= ~1;
    if (h < 2)
        h = 2;
    int w = (int)((double)h * 16.0 / 9.0 + 0.5) & ~1;
    if (w < 2)
        w = 2;
    s_w = w;
    s_h = h;

    AVRational sar = av_guess_sample_aspect_ratio(s_fmt, vst, NULL);
    double dar_w = (double)src_w;
    if (sar.num > 0 && sar.den > 0)
        dar_w = (double)src_w * av_q2d(sar);
    double scale_x = (double)w / dar_w;
    double scale_y = (double)h / (double)src_h;
    double sc = (scale_x < scale_y) ? scale_x : scale_y;
    s_fit_w = (int)(dar_w * sc + 0.5) & ~1;
    s_fit_h = (int)((double)src_h * sc + 0.5) & ~1;
    if (s_fit_w > w) s_fit_w = w;
    if (s_fit_h > h) s_fit_h = h;
    if (s_fit_w < 2) s_fit_w = 2;
    if (s_fit_h < 2) s_fit_h = 2;
    s_fit_x = ((w - s_fit_w) / 2) & ~1;
    s_fit_y = ((h - s_fit_h) / 2) & ~1;

    AVRational fr = av_guess_frame_rate(s_fmt, vst, NULL);
    double fps = (fr.num > 0 && fr.den > 0) ? av_q2d(fr) : 30.0;
    if (!(fps > 0.1) || fps > 240.0)
        fps = 30.0;
    s_fps = fps;
    s_vtb = (vst->time_base.num > 0 && vst->time_base.den > 0)
        ? av_q2d(vst->time_base)
        : (1.0 / s_fps);

    s_rgba = calloc(1, (size_t)s_w * (size_t)s_h * 4);
    s_vframe = av_frame_alloc();
    s_upload_frame = av_frame_alloc();
    s_tex = renderBackendCreateTexture((uint32_t)s_w, (uint32_t)s_h,
                                       RenderTextureFormat_Rgba8,
                                       RenderTextureFilter_Linear);
    if (!s_rgba || !s_vframe || !s_upload_frame || s_tex == RenderTexture_None)
        goto fail;

    openOptionalAudio();
    /* Keep BGM muted during silent / audio-disabled boot videos too. */
    if (!s_has_audio)
        switch2ClipAudioStart(0);

    /* Prime frame 0 (uploaded inside the first render frame so resetUploads()
     * cannot discard it) and audio ring buffer before showing the clip. */
    demuxFill();
    double first_pts = 0.0;
    if (!decodeNextVideoFrame(&first_pts)) {
        av_frame_unref(s_vframe);
        goto fail;
    }
    av_frame_unref(s_upload_frame);
    av_frame_move_ref(s_upload_frame, s_vframe);
    s_first_frame_pending = true;
    pumpAudio();

    s_start_tick = armGetSystemTick();
    s_playing = true;
    return true;

fail:
    closeStream();
    return false;
}

static bool startPlayback(bool is_preview) {
    if (s_playing || !s_active_clip[0])
        return false;

    char path[BV_PATH_MAX];
    clipFilePath(s_active_clip, path, sizeof(path));
    if (!openStream(path))
        return false;

    if (!is_preview)
        markPlayed();
    return true;
}

/* --- Public API ----------------------------------------------------------- */

void switch2BootVideoPrepare(int mode, const char *clip, bool audio_enabled, int volume_pct) {
    s_mode = mode;
    s_audio_enabled = audio_enabled;
    s_audio_vol = (volume_pct < 0) ? 0 : (volume_pct > 100 ? 100 : volume_pct);

    scanClips();
    resolveClipName(clip, true);

    if (s_clip_count == 0 || s_mode == Switch2BootVideo_Never)
        return;
    if (s_mode == Switch2BootVideo_FirstOpening && !shouldPlayFirstOpening())
        return;

    startPlayback(false);
}

void switch2BootVideoRescan(void) {
    scanClips();
    resolveClipName(s_clip_setting, false);
}

void switch2BootVideoSetMode(int mode) {
    s_mode = mode;
}

void switch2BootVideoSetAudio(bool enabled, int volume_pct) {
    s_audio_enabled = enabled;
    s_audio_vol = (volume_pct < 0) ? 0 : (volume_pct > 100 ? 100 : volume_pct);
    if (s_playing && s_has_audio)
        switch2ClipAudioSetVolume(s_audio_enabled ? s_audio_vol : 0);
}

void switch2BootVideoSelectClip(const char *clip) {
    scanClips();
    resolveClipName(clip, false);
}

bool switch2BootVideoPreview(const char *clip) {
    if (s_playing)
        return false;
    scanClips();
    resolveClipName(clip, true);
    if (s_clip_count == 0 || !s_active_clip[0])
        return false;
    return startPlayback(true);
}

int switch2BootVideoClipCount(void) {
    return s_clip_count;
}

const char *switch2BootVideoClipName(int index) {
    if (index < 0 || index >= s_clip_count)
        return "";
    return s_clips[index];
}

const char *switch2BootVideoActiveClipName(void) {
    return s_active_clip;
}

bool switch2BootVideoActive(void) {
    return s_playing;
}

void switch2BootVideoFrame(void) {
    if (!s_playing)
        return;

    const u64 freq = armGetSystemTickFreq();
    const double elapsed = freq
        ? (double)(armGetSystemTick() - s_start_tick) / (double)freq
        : 0.0;

    demuxFill();
    pumpAudio();

    bool need_upload = s_first_frame_pending;
    s_first_frame_pending = false;
    for (int step = 0; step < 8; step++) {
        if (!s_has_next_vframe && !s_video_eof) {
            double pts = 0.0;
            if (decodeNextVideoFrame(&pts)) {
                s_next_vpts_sec = pts;
                s_has_next_vframe = true;
            }
        }
        if (!s_has_next_vframe)
            break;
        if (s_next_vpts_sec > elapsed + 0.004)
            break;

        av_frame_unref(s_upload_frame);
        av_frame_move_ref(s_upload_frame, s_vframe);
        need_upload = true;
        s_has_next_vframe = false;

        if (elapsed - s_next_vpts_sec <= 0.04)
            break;
    }

    if (need_upload) {
        uploadVideoFrame(s_upload_frame);
        av_frame_unref(s_upload_frame);
    }

    renderRectF(0.0f, 0.0f, BV_SCREEN_W, BV_SCREEN_H, 0xff000000u);
    renderTextureF(s_tex, 0.0f, 0.0f, BV_SCREEN_W, BV_SCREEN_H);

    if (elapsed >= BV_MAX_DURATION_S) {
        switch2BootVideoEnd();
        return;
    }

    if (s_video_eof && !s_has_next_vframe) {
        if (!s_eof_recorded) {
            s_eof_recorded = true;
            s_eof_elapsed = elapsed;
        }
        const double eof_dt = elapsed - s_eof_elapsed;
        const bool audio_done = !s_has_audio || switch2ClipAudioQueuedFrames() == 0 || eof_dt >= 0.50;
        if (eof_dt >= 0.12 && audio_done)
            switch2BootVideoEnd();
    }
}

void switch2BootVideoEnd(void) {
    if (!s_playing && !s_fmt && s_tex == RenderTexture_None)
        return;
    closeStream();
}
