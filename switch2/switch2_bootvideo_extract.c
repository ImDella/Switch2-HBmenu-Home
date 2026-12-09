/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 *
 * Boot video frame extraction, on the console.
 *
 * The clip is played back as a JPEG frame sequence, so a video file has to be
 * turned into one first. Doing that here means a boot video is just a file
 * dropped on the SD card: no ffmpeg on a PC and no conversion step. FFmpeg
 * demuxes and decodes the container, swscale letterboxes each frame into a
 * 16:9 canvas so playback can always stretch to the screen, and
 * libjpeg-turbo writes the frames out.
 *
 * The file is read through an AVIOContext built on stdio rather than handed to
 * avformat_open_input as a path. An SD path is "sdmc:/config/...", and ffmpeg
 * reads everything before the first ':' as a URL scheme, so it goes looking for
 * a protocol called "sdmc" and fails with AVERROR_PROTOCOL_NOT_FOUND. Opening
 * it ourselves skips the protocol layer, which is also where a devoptab path
 * has to end up anyway. The file protocol is kept as a second attempt.
 *
 * Work is done in small slices (bvExtractStep) so the caller can keep drawing
 * a progress bar between them.
 */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>
#include <turbojpeg.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#include "switch2_bootvideo_extract.h"

/* Height the canvas is capped at; the width follows 16:9 from it. */
#define BVX_MAX_H    1080
#define BVX_QUALITY  88
/* A frame of a 1080p JPEG at this quality is a few hundred kB. */
#define BVX_MAX_JPG  (8 * 1024 * 1024)
/* Read buffer ffmpeg pulls the file through. */
#define BVX_IO_BUF   (64 * 1024)

/* The clip's audio is written as plain PCM WAVE, which is what the menu's own
 * audio player reads back, and what a short clip wants anyway. */
#define BVX_AUDIO_NAME         "audio.wav"
#define BVX_AUDIO_RATE         48000
#define BVX_AUDIO_CHANNELS     2
/* Output frames the resampler can produce in one call, and so the size of the
 * buffer the WAV is written out of. */
#define BVX_AUDIO_STEP_FRAMES  48000

typedef struct {
    FILE   *fp;
    int64_t size;
} BvIo;

struct BvExtractor {
    AVFormatContext   *fmt;
    AVIOContext       *avio;
    BvIo              *io;
    AVCodecContext    *dec;
    struct SwsContext *sws;
    AVPacket          *pkt;
    AVFrame           *frame;
    tjhandle           tj;

    /* The audio track, decoded to a WAV next to the frames. */
    AVCodecContext    *adec;
    struct SwrContext *swr;
    AVFrame           *aframe;
    FILE              *afp;
    int16_t           *a_pcm;
    int                astream;
    bool               a_done;
    bool               a_eof;
    int64_t            a_data_bytes;
    int64_t            a_limit_frames;
    char               apath[PATH_MAX + 32];

    uint8_t      *rgba;      /* the full canvas, letterbox bars included */
    unsigned char *jpg;      /* reused by TurboJPEG between frames */
    unsigned long  jpg_size;

    int stream;
    int w, h;                /* canvas */
    int fit_w, fit_h;        /* where the picture sits inside it */
    int fit_x, fit_y;
    int src_w, src_h;

    double fps;
    int    max_frames;
    int    expected;
    int    written;

    int64_t next_pts;
    bool    have_next;
    int64_t pts_step;

    bool eof;
    bool done;
    /* A packet read but not yet accepted by its decoder. */
    bool have_pkt;

    char err[256];
    char dir[PATH_MAX + 1];
};

static void setError(BvExtractor *ex, const char *what, int rc) {
    char detail[AV_ERROR_MAX_STRING_SIZE];
    detail[0] = '\0';
    if (rc < 0)
        av_strerror(rc, detail, sizeof(detail));
    if (detail[0])
        snprintf(ex->err, sizeof(ex->err), "%s: %s", what, detail);
    else
        snprintf(ex->err, sizeof(ex->err), "%s", what);
}

/* Keeps the first failure and appends later ones, so a log line from a run
 * where both open attempts failed says what each of them hit. */
static void addError(BvExtractor *ex, const char *what, int rc) {
    char detail[AV_ERROR_MAX_STRING_SIZE];
    detail[0] = '\0';
    if (rc < 0)
        av_strerror(rc, detail, sizeof(detail));

    char line[192];
    if (detail[0])
        snprintf(line, sizeof(line), "%s: %s", what, detail);
    else
        snprintf(line, sizeof(line), "%s", what);

    if (ex->err[0]) {
        size_t used = strlen(ex->err);
        snprintf(ex->err + used, sizeof(ex->err) - used, "; %s", line);
    } else {
        snprintf(ex->err, sizeof(ex->err), "%s", line);
    }
}

static void fail(BvExtractor *ex, const char *what, int rc) {
    setError(ex, what, rc);
}

/* --- File access through stdio -------------------------------------------- */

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
    return pos < 0 ? AVERROR(EIO) : (int64_t)pos;
}

static void closeIo(BvExtractor *ex) {
    if (ex->avio) {
        /* The opaque pointer is ours, and the buffer is freed with the
         * context, so detach it first and never free it twice. */
        ex->avio->opaque = NULL;
        avio_context_free(&ex->avio);
    }
    if (ex->io) {
        if (ex->io->fp)
            fclose(ex->io->fp);
        free(ex->io);
        ex->io = NULL;
    }
}

/* Reads the file ourselves and hands ffmpeg the stream, which keeps the
 * devoptab path away from ffmpeg's URL parsing. */
static int openThroughStdio(BvExtractor *ex, const char *video_path) {
    BvIo *io = calloc(1, sizeof(BvIo));
    if (!io) {
        fail(ex, "out of memory for the file handle", 0);
        return AVERROR(ENOMEM);
    }
    ex->io = io;

    io->fp = fopen(video_path, "rb");
    if (!io->fp) {
        fail(ex, "cannot open the video file", 0);
        return AVERROR(ENOENT);
    }
    if (fseek(io->fp, 0, SEEK_END) != 0) {
        fail(ex, "cannot size the video file", 0);
        return AVERROR(EIO);
    }
    io->size = (int64_t)ftell(io->fp);
    rewind(io->fp);
    if (io->size <= 0) {
        fail(ex, "the video file is empty", 0);
        return AVERROR(EINVAL);
    }

    uint8_t *buf = av_malloc(BVX_IO_BUF);
    if (!buf) {
        fail(ex, "out of memory for the read buffer", 0);
        return AVERROR(ENOMEM);
    }
    ex->avio = avio_alloc_context(buf, BVX_IO_BUF, 0, io, ioRead, NULL, ioSeek);
    if (!ex->avio) {
        av_free(buf);
        fail(ex, "cannot set up the read context", 0);
        return AVERROR(ENOMEM);
    }

    ex->fmt = avformat_alloc_context();
    if (!ex->fmt) {
        fail(ex, "out of memory for the demuxer", 0);
        return AVERROR(ENOMEM);
    }
    ex->fmt->pb = ex->avio;
    ex->fmt->flags |= AVFMT_FLAG_CUSTOM_IO;

    int rc = avformat_open_input(&ex->fmt, NULL, NULL, NULL);
    if (rc < 0) {
        fail(ex, "cannot read the video", rc);
        return rc;
    }
    return 0;
}

/* Second attempt, in case the stdio context could not be built. */
static int openThroughFileProtocol(BvExtractor *ex, const char *video_path) {
    char url[PATH_MAX + 16];
    snprintf(url, sizeof(url), "file:%s", video_path);
    ex->fmt = NULL;
    int rc = avformat_open_input(&ex->fmt, url, NULL, NULL);
    if (rc < 0) {
        addError(ex, "file protocol", rc);
        return rc;
    }
    return 0;
}

/* --- Audio ---------------------------------------------------------------- */

static void putLE16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)(v >> 8);
}

static void putLE32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

/* A plain PCM WAVE header. The two sizes are filled in once the whole track
 * has been decoded, so the file is seeked back over at the end. */
static void writeWavHeader(uint8_t *h, uint32_t data_bytes) {
    memcpy(h + 0, "RIFF", 4);
    putLE32(h + 4, 36 + data_bytes);
    memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4);
    putLE32(h + 16, 16);
    putLE16(h + 20, 1);                                       /* PCM */
    putLE16(h + 22, BVX_AUDIO_CHANNELS);
    putLE32(h + 24, BVX_AUDIO_RATE);
    putLE32(h + 28, BVX_AUDIO_RATE * BVX_AUDIO_CHANNELS * 2);  /* byte rate */
    putLE16(h + 32, BVX_AUDIO_CHANNELS * 2);                   /* block align */
    putLE16(h + 34, 16);                                       /* bits */
    memcpy(h + 36, "data", 4);
    putLE32(h + 40, data_bytes);
}

/* Writes PCM, stopping at the length of the frame sequence so the sound cannot
 * outlast the pictures. */
static int writePcm(BvExtractor *ex, const int16_t *pcm, int frames) {
    if (frames <= 0)
        return 0;

    const int64_t have = ex->a_data_bytes / (BVX_AUDIO_CHANNELS * 2);
    if (have >= ex->a_limit_frames) {
        ex->a_done = true;
        return 0;
    }
    if (have + frames > ex->a_limit_frames)
        frames = (int)(ex->a_limit_frames - have);

    const size_t bytes = (size_t)frames * BVX_AUDIO_CHANNELS * 2;
    if (fwrite(pcm, 1, bytes, ex->afp) != bytes) {
        ex->a_done = true;
        return 0;
    }
    ex->a_data_bytes += (int64_t)bytes;
    return frames;
}

/* Resamples and writes one decoded frame; NULL drains what the resampler is
 * still holding. */
static int convertAudio(BvExtractor *ex, const AVFrame *frame) {
    uint8_t *out[1] = { (uint8_t *)ex->a_pcm };
    const int got = swr_convert(ex->swr, out, BVX_AUDIO_STEP_FRAMES,
                                frame ? (const uint8_t *const *)frame->data : NULL,
                                frame ? frame->nb_samples : 0);
    if (got <= 0)
        return 0;
    return writePcm(ex, ex->a_pcm, got);
}

/* Sets up the audio track, if the video has one. Failure here is not fatal:
 * the clip simply plays silent. */
static void openAudio(BvExtractor *ex) {
    snprintf(ex->apath, sizeof(ex->apath), "%s/%s", ex->dir, BVX_AUDIO_NAME);
    ex->a_data_bytes = 0;
    ex->a_done = true;

    /* No longer than the pictures. */
    ex->a_limit_frames = (int64_t)((double)ex->max_frames / ex->fps * BVX_AUDIO_RATE);
    if (ex->a_limit_frames < 1)
        ex->a_limit_frames = 1;

    const AVCodec *codec = NULL;
    ex->astream = av_find_best_stream(ex->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (ex->astream < 0 || !codec) {
        /* Nothing of its own, so a file left over from another video must not
         * be left to play over these frames. */
        remove(ex->apath);
        return;
    }

    ex->adec = avcodec_alloc_context3(codec);
    if (!ex->adec)
        return;
    if (avcodec_parameters_to_context(ex->adec, ex->fmt->streams[ex->astream]->codecpar) < 0)
        return;
    ex->adec->thread_count = 1;
    if (avcodec_open2(ex->adec, codec, NULL) < 0)
        return;

    ex->aframe = av_frame_alloc();
    ex->a_pcm = malloc((size_t)BVX_AUDIO_STEP_FRAMES * BVX_AUDIO_CHANNELS * sizeof(int16_t));
    if (!ex->aframe || !ex->a_pcm)
        return;

    AVChannelLayout in_layout;
    if (ex->adec->ch_layout.nb_channels > 0)
        av_channel_layout_copy(&in_layout, &ex->adec->ch_layout);
    else
        av_channel_layout_default(&in_layout, BVX_AUDIO_CHANNELS);
    AVChannelLayout out_layout;
    av_channel_layout_default(&out_layout, BVX_AUDIO_CHANNELS);

    const int rc = swr_alloc_set_opts2(&ex->swr, &out_layout, AV_SAMPLE_FMT_S16,
                                       BVX_AUDIO_RATE,
                                       &in_layout, ex->adec->sample_fmt,
                                       ex->adec->sample_rate, 0, NULL);
    av_channel_layout_uninit(&in_layout);
    av_channel_layout_uninit(&out_layout);
    if (rc < 0 || !ex->swr || swr_init(ex->swr) < 0)
        return;

    ex->afp = fopen(ex->apath, "wb");
    if (!ex->afp)
        return;

    uint8_t hdr[44];
    memset(hdr, 0, sizeof(hdr));
    writeWavHeader(hdr, 0);
    if (fwrite(hdr, 1, sizeof(hdr), ex->afp) != sizeof(hdr)) {
        fclose(ex->afp);
        ex->afp = NULL;
        return;
    }

    ex->a_done = false;
}

/* What the resampler is still holding is the tail of the track, and on a short
 * clip it is worth having. */
static void finishAudio(BvExtractor *ex) {
    if (ex->a_done)
        return;
    for (int i = 0; i < 8; i++) {
        if (convertAudio(ex, NULL) <= 0)
            break;
    }
    ex->a_done = true;
}

/* Takes whatever the audio decoder has ready. The packets it is fed from are
 * the same ones the video decoder gets, so it must never read ahead on its
 * own: doing that is exactly how the video ends up with no packets at all. */
static void drainAudio(BvExtractor *ex) {
    if (!ex->afp || ex->a_done)
        return;
    for (int i = 0; i < 64; i++) {
        const int rc = avcodec_receive_frame(ex->adec, ex->aframe);
        if (rc == AVERROR(EAGAIN))
            return;
        if (rc == AVERROR_EOF) {
            finishAudio(ex);
            return;
        }
        if (rc < 0) {
            ex->a_done = true;
            return;
        }
        convertAudio(ex, ex->aframe);
        av_frame_unref(ex->aframe);
        if (ex->a_done)     /* the length cap was reached */
            return;
    }
}

/* The same, but run to the end, once the file has been exhausted. */
static void drainAudioAll(BvExtractor *ex) {
    if (!ex->afp || ex->a_done)
        return;
    for (int i = 0; i < 8192 && !ex->a_done; i++) {
        const int rc = avcodec_receive_frame(ex->adec, ex->aframe);
        if (rc == AVERROR(EAGAIN))
            break;
        if (rc == AVERROR_EOF) {
            finishAudio(ex);
            break;
        }
        if (rc < 0) {
            ex->a_done = true;
            break;
        }
        convertAudio(ex, ex->aframe);
        av_frame_unref(ex->aframe);
    }
}

BvExtractor *bvExtractOpen(const char *video_path, const char *out_dir,
                           int max_frames, double max_fps) {
    if (!video_path || !out_dir)
        return NULL;

    BvExtractor *ex = calloc(1, sizeof(BvExtractor));
    if (!ex)
        return NULL;

    snprintf(ex->dir, sizeof(ex->dir), "%s", out_dir);
    ex->max_frames = (max_frames > 0) ? max_frames : 600;
    ex->expected = ex->max_frames;

    /* FFmpeg is chatty on the console, and none of it is useful here. */
    av_log_set_level(AV_LOG_ERROR);

    int rc = openThroughStdio(ex, video_path);
    if (rc < 0) {
        /* Keep what the first attempt said, and say what the second one hit
         * too, then give up. */
        closeIo(ex);
        ex->fmt = NULL;
        rc = openThroughFileProtocol(ex, video_path);
        if (rc < 0) {
            if (ex->fmt) {
                avformat_close_input(&ex->fmt);
                ex->fmt = NULL;
            }
            return ex;
        }
    }

    rc = avformat_find_stream_info(ex->fmt, NULL);
    if (rc < 0) {
        fail(ex, "cannot read the video's stream info", rc);
        return ex;
    }

    const AVCodec *codec = NULL;
    ex->stream = av_find_best_stream(ex->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (ex->stream < 0 || !codec) {
        fail(ex, "no video track", ex->stream < 0 ? ex->stream : 0);
        return ex;
    }

    ex->dec = avcodec_alloc_context3(codec);
    if (!ex->dec) {
        fail(ex, "out of memory for the decoder", 0);
        return ex;
    }
    rc = avcodec_parameters_to_context(ex->dec, ex->fmt->streams[ex->stream]->codecpar);
    if (rc < 0) {
        fail(ex, "cannot set up the decoder", rc);
        return ex;
    }
    /* Single threaded: the decoder then needs no worker threads of its own,
     * which keeps the applet self contained. */
    ex->dec->thread_count = 1;
    rc = avcodec_open2(ex->dec, codec, NULL);
    if (rc < 0) {
        fail(ex, "cannot start the decoder", rc);
        return ex;
    }

    ex->src_w = ex->dec->width;
    ex->src_h = ex->dec->height;
    if (ex->src_w <= 0 || ex->src_h <= 0) {
        fail(ex, "the video has no size", 0);
        return ex;
    }

    /* A 16:9 canvas, no taller than 1080, so playback can stretch the frame
     * to the screen without distorting it. A source that is already 16:9
     * fills it exactly; anything else is letterboxed. */
    int h = ex->src_h < BVX_MAX_H ? ex->src_h : BVX_MAX_H;
    h &= ~1;
    if (h < 2)
        h = 2;
    int w = (int)((double)h * 16.0 / 9.0 + 0.5);
    w &= ~1;
    if (w < 2)
        w = 2;
    ex->w = w;
    ex->h = h;

    double scale_x = (double)w / (double)ex->src_w;
    double scale_y = (double)h / (double)ex->src_h;
    double scale = scale_x < scale_y ? scale_x : scale_y;
    ex->fit_w = (int)((double)ex->src_w * scale + 0.5) & ~1;
    ex->fit_h = (int)((double)ex->src_h * scale + 0.5) & ~1;
    if (ex->fit_w > w) ex->fit_w = w;
    if (ex->fit_h > h) ex->fit_h = h;
    if (ex->fit_w < 2) ex->fit_w = 2;
    if (ex->fit_h < 2) ex->fit_h = 2;
    ex->fit_x = ((w - ex->fit_w) / 2) & ~1;
    ex->fit_y = ((h - ex->fit_h) / 2) & ~1;

    /* Output rate: the source's own, capped, so a 60 fps clip does not turn
     * into twice the frames and twice the SD space for no visible gain. */
    AVRational fr = av_guess_frame_rate(ex->fmt, ex->fmt->streams[ex->stream], NULL);
    double fps = (fr.num > 0 && fr.den > 0) ? av_q2d(fr) : 30.0;
    if (!(fps > 0.1) || fps > 240.0)
        fps = 30.0;
    if (max_fps > 0.0 && fps > max_fps)
        fps = max_fps;
    ex->fps = fps;

    AVRational tb = ex->fmt->streams[ex->stream]->time_base;
    double tb_s = av_q2d(tb);
    if (!(tb_s > 0.0))
        tb_s = 1.0 / 30.0;
    ex->pts_step = (int64_t)((1.0 / fps) / tb_s + 0.5);
    if (ex->pts_step < 1)
        ex->pts_step = 1;

    /* Rough length, only used to scale the progress bar. */
    double dur_s = 0.0;
    if (ex->fmt->duration > 0)
        dur_s = (double)ex->fmt->duration / (double)AV_TIME_BASE;
    else if (ex->fmt->streams[ex->stream]->duration > 0)
        dur_s = (double)ex->fmt->streams[ex->stream]->duration * tb_s;
    if (dur_s > 0.0) {
        int n = (int)(dur_s * fps + 0.5);
        if (n < 1) n = 1;
        if (n > ex->max_frames) n = ex->max_frames;
        ex->expected = n;
    }

    /* The audio, if there is any, goes next to the frames. */
    openAudio(ex);

    ex->rgba = malloc((size_t)ex->w * (size_t)ex->h * 4);
    if (!ex->rgba) {
        fail(ex, "out of memory for the canvas", 0);
        return ex;
    }
    /* The letterbox bars stay black; swscale only ever writes the picture. */
    memset(ex->rgba, 0, (size_t)ex->w * (size_t)ex->h * 4);

    ex->tj = tjInitCompress();
    if (!ex->tj) {
        fail(ex, "cannot start the JPEG encoder", 0);
        return ex;
    }

    ex->pkt = av_packet_alloc();
    ex->frame = av_frame_alloc();
    if (!ex->pkt || !ex->frame) {
        fail(ex, "out of memory for the decoder", 0);
        return ex;
    }

    ex->err[0] = '\0';
    return ex;
}

static bool ok(const BvExtractor *ex) {
    return ex && ex->err[0] == '\0' && ex->fmt && ex->dec && ex->rgba && ex->tj
        && ex->pkt && ex->frame;
}

/* Reads one packet and hands it to whichever decoder owns it. This is the only
 * place the file is read from, so the audio and the video stay in step and
 * neither can run away with the other's packets. */
static void readAndDispatch(BvExtractor *ex) {
    if (!ex->have_pkt) {
        const int rc = av_read_frame(ex->fmt, ex->pkt);
        if (rc < 0) {
            if (!ex->eof) {
                ex->eof = true;
                avcodec_send_packet(ex->dec, NULL);
            }
            if (ex->adec && !ex->a_eof) {
                ex->a_eof = true;
                avcodec_send_packet(ex->adec, NULL);
            }
            return;
        }
        ex->have_pkt = true;
    }

    int rc = 0;
    if (ex->pkt->stream_index == ex->stream)
        rc = avcodec_send_packet(ex->dec, ex->pkt);
    else if (ex->adec && ex->pkt->stream_index == ex->astream)
        rc = avcodec_send_packet(ex->adec, ex->pkt);

    /* A decoder that is not ready for more keeps the packet for next time. */
    if (rc != AVERROR(EAGAIN)) {
        av_packet_unref(ex->pkt);
        ex->have_pkt = false;
    }
}

/* Drops frames that fall between output slots. */
static bool keepFrame(BvExtractor *ex, const AVFrame *f) {
    int64_t pts = f->best_effort_timestamp;
    if (pts == AV_NOPTS_VALUE)
        pts = f->pts;
    if (pts == AV_NOPTS_VALUE)
        return true;
    if (!ex->have_next) {
        ex->next_pts = pts;
        ex->have_next = true;
    }
    if (pts < ex->next_pts)
        return false;
    ex->next_pts = pts + ex->pts_step;
    return true;
}

static bool writeFrame(BvExtractor *ex, const AVFrame *f) {
    if (!ex->sws) {
        ex->sws = sws_getContext(ex->src_w, ex->src_h, f->format,
                                 ex->fit_w, ex->fit_h, AV_PIX_FMT_RGBA,
                                 SWS_BILINEAR, NULL, NULL, NULL);
        if (!ex->sws) {
            fail(ex, "cannot set up the scaler", 0);
            return false;
        }
    }

    uint8_t *dst[4] = {
        ex->rgba + (size_t)ex->fit_y * (size_t)ex->w * 4 + (size_t)ex->fit_x * 4,
        NULL, NULL, NULL,
    };
    int dst_stride[4] = { ex->w * 4, 0, 0, 0 };
    sws_scale(ex->sws, (const uint8_t *const *)f->data, f->linesize, 0, ex->src_h,
              dst, dst_stride);

    /* TurboJPEG keeps and grows the buffer we hand it. */
    if (tjCompress2(ex->tj, ex->rgba, ex->w, ex->w * 4, ex->h, TJPF_RGBA,
                    &ex->jpg, &ex->jpg_size, TJSAMP_420, BVX_QUALITY,
                    TJFLAG_FASTDCT) != 0) {
        fail(ex, "cannot encode a frame", 0);
        return false;
    }
    if (ex->jpg_size == 0 || ex->jpg_size > BVX_MAX_JPG) {
        fail(ex, "the encoded frame is implausible", 0);
        return false;
    }

    char path[PATH_MAX + 64];
    snprintf(path, sizeof(path), "%s/frame_%04d.jpg", ex->dir, ex->written);
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        fail(ex, "cannot write a frame to the SD card", 0);
        return false;
    }
    size_t wrote = fwrite(ex->jpg, 1, (size_t)ex->jpg_size, fp);
    fclose(fp);
    if (wrote != (size_t)ex->jpg_size) {
        fail(ex, "short write to the SD card", 0);
        return false;
    }

    ex->written++;
    return true;
}

BvExtractStatus bvExtractStep(BvExtractor *ex, double ms_budget) {
    if (!ex)
        return BvExtract_Error;
    if (ex->done)
        return BvExtract_Done;
    if (!ok(ex))
        return BvExtract_Error;

    const u64 freq = armGetSystemTickFreq();
    const u64 start = armGetSystemTick();
    u64 budget = (u64)((ms_budget / 1000.0) * (double)freq);
    if (budget == 0)
        budget = 1;

    while (armGetSystemTick() - start < budget) {
        if (ex->written >= ex->max_frames) {
            ex->done = true;
            return BvExtract_Done;
        }

        /* The audio is fed from the same packet stream as the video, so
         * whatever it has buffered is taken before more packets are read. */
        drainAudio(ex);

        const int rc = avcodec_receive_frame(ex->dec, ex->frame);
        if (rc == AVERROR(EAGAIN)) {
            if (ex->eof) {
                /* Flushed and still nothing: the file is done. */
                drainAudioAll(ex);
                ex->done = true;
                return BvExtract_Done;
            }
            readAndDispatch(ex);
            continue;
        }
        if (rc == AVERROR_EOF) {
            drainAudioAll(ex);
            ex->done = true;
            return BvExtract_Done;
        }
        if (rc < 0) {
            fail(ex, "decode failed", rc);
            return BvExtract_Error;
        }

        if (keepFrame(ex, ex->frame) && !writeFrame(ex, ex->frame)) {
            av_frame_unref(ex->frame);
            return BvExtract_Error;
        }
        av_frame_unref(ex->frame);
    }
    return BvExtract_Running;
}

int bvExtractFrameCount(const BvExtractor *ex) {
    return ex ? ex->written : 0;
}

int bvExtractExpectedFrames(const BvExtractor *ex) {
    if (!ex || ex->expected < 1)
        return 1;
    return ex->expected;
}

double bvExtractFps(const BvExtractor *ex) {
    return ex ? ex->fps : 0.0;
}

int bvExtractWidth(const BvExtractor *ex) {
    return ex ? ex->w : 0;
}

int bvExtractHeight(const BvExtractor *ex) {
    return ex ? ex->h : 0;
}

const char *bvExtractError(const BvExtractor *ex) {
    return ex ? ex->err : "";
}

void bvExtractClose(BvExtractor *ex) {
    if (!ex)
        return;

    /* Fill in the WAVE sizes now the whole track is known, and drop the file
     * when there was no audio to put in it. */
    if (ex->afp) {
        if (ex->a_data_bytes > 0) {
            uint8_t hdr[44];
            memset(hdr, 0, sizeof(hdr));
            writeWavHeader(hdr, (uint32_t)ex->a_data_bytes);
            fseek(ex->afp, 0, SEEK_SET);
            fwrite(hdr, 1, sizeof(hdr), ex->afp);
        }
        fclose(ex->afp);
        ex->afp = NULL;
    }
    if (ex->a_data_bytes <= 0 && ex->apath[0])
        remove(ex->apath);

    if (ex->swr)
        swr_free(&ex->swr);
    if (ex->aframe)
        av_frame_free(&ex->aframe);
    if (ex->adec)
        avcodec_free_context(&ex->adec);
    if (ex->sws)
        sws_freeContext(ex->sws);
    if (ex->tj) {
        if (ex->jpg)
            tjFree(ex->jpg);
        tjDestroy(ex->tj);
    }
    if (ex->frame)
        av_frame_free(&ex->frame);
    if (ex->pkt)
        av_packet_free(&ex->pkt);
    if (ex->dec)
        avcodec_free_context(&ex->dec);

    /* The demuxer holds the read context; let go of it before the context
     * itself is freed. */
    if (ex->fmt)
        avformat_close_input(&ex->fmt);
    closeIo(ex);

    free(ex->a_pcm);
    free(ex->rgba);
    free(ex);
}

void bvExtractTrimFrames(const char *out_dir, int count) {
    if (!out_dir)
        return;
    for (int i = count; i < count + 4096; i++) {
        char path[PATH_MAX + 64];
        snprintf(path, sizeof(path), "%s/frame_%04d.jpg", out_dir, i);
        FILE *f = fopen(path, "rb");
        if (!f) {
            /* The frames are contiguous, so two misses in a row is the end. */
            char next[PATH_MAX + 64];
            snprintf(next, sizeof(next), "%s/frame_%04d.jpg", out_dir, i + 1);
            FILE *g = fopen(next, "rb");
            if (!g)
                return;
            fclose(g);
            continue;
        }
        fclose(f);
        remove(path);
    }
}
