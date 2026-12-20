// Video playback: libav decode thread, YUV textures, audio through SDL.
#include "common.h"
#include "video.h"
#include <SDL2/SDL.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <pthread.h>

#define RING 4
typedef struct { uint8_t *plane[3]; int stride[3]; double pts; } VFrame;

struct Video {
    pthread_t th; pthread_mutex_t mu; pthread_cond_t cv;
    char path[512];
    int w, h; bool hd;
    VFrame ring[RING]; int head, tail, count;
    bool eof, stop, failed, restart_req;
    double audio_end_pts; bool has_audio;
    float volume;
    double clock_base; bool started;
    GLuint tex[3]; bool tex_init;
};

static SDL_AudioDeviceID g_audio;
void video_audio_init(void) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { fprintf(stderr, "audio: %s\n", SDL_GetError()); return; }
    SDL_AudioSpec want = { 0 }, have;
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    g_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_audio) fprintf(stderr, "audio open: %s\n", SDL_GetError());
    else SDL_PauseAudioDevice(g_audio, 0);
}

static double now_s(void) { return SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

static double audio_clock(Video *v) {
    double queued = g_audio ? SDL_GetQueuedAudioSize(g_audio) / (48000.0 * 4.0) : 0;
    return v->audio_end_pts - queued;
}

static void *worker(void *arg) {
    Video *v = arg;
    AVFormatContext *fmt = NULL;
    if (avformat_open_input(&fmt, v->path, NULL, NULL) < 0 || avformat_find_stream_info(fmt, NULL) < 0) { v->failed = true; v->eof = true; return NULL; }
    int vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    int as = g_audio ? av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, vs, NULL, 0) : -1;
    if (vs < 0) { avformat_close_input(&fmt); v->failed = true; v->eof = true; return NULL; }
    AVStream *vst = fmt->streams[vs];
    const AVCodec *vc = avcodec_find_decoder(vst->codecpar->codec_id);
    AVCodecContext *vctx = avcodec_alloc_context3(vc);
    avcodec_parameters_to_context(vctx, vst->codecpar);
    vctx->thread_count = 3;
    if (avcodec_open2(vctx, vc, NULL) < 0) { v->failed = true; v->eof = true; avformat_close_input(&fmt); return NULL; }
    AVCodecContext *actx = NULL; SwrContext *swr = NULL; AVStream *ast = NULL;
    if (as >= 0) {
        ast = fmt->streams[as];
        const AVCodec *ac = avcodec_find_decoder(ast->codecpar->codec_id);
        actx = avcodec_alloc_context3(ac); avcodec_parameters_to_context(actx, ast->codecpar);
        if (avcodec_open2(actx, ac, NULL) < 0) { avcodec_free_context(&actx); as = -1; }
        else {
            AVChannelLayout out = AV_CHANNEL_LAYOUT_STEREO;
            if (swr_alloc_set_opts2(&swr, &out, AV_SAMPLE_FMT_S16, 48000, &actx->ch_layout, actx->sample_fmt, actx->sample_rate, 0, NULL) < 0 || swr_init(swr) < 0) { as = -1; }
        }
    }
    v->has_audio = as >= 0;
    int ow = vctx->width, oh = vctx->height;
    float sc = fminf(1.0f, 1920.0f / (float)(ow > oh ? ow : oh));
    ow = ((int)(ow * sc)) & ~1; oh = ((int)(oh * sc)) & ~1;
    v->w = ow; v->h = oh; v->hd = vctx->height >= 720;
    struct SwsContext *sws = NULL;
    for (int i = 0; i < RING; i++) {
        int cw = ow / 2, ch = oh / 2;
        v->ring[i].stride[0] = ow; v->ring[i].stride[1] = v->ring[i].stride[2] = cw;
        v->ring[i].plane[0] = malloc((size_t)ow * oh); v->ring[i].plane[1] = malloc((size_t)cw * ch); v->ring[i].plane[2] = malloc((size_t)cw * ch);
    }
    AVPacket *pkt = av_packet_alloc(); AVFrame *fr = av_frame_alloc();
    int16_t *abuf = malloc(48000 * 4);
    double vtb = av_q2d(vst->time_base);
    while (!v->stop) {
        if (v->restart_req) {
            av_seek_frame(fmt, -1, 0, AVSEEK_FLAG_BACKWARD); avcodec_flush_buffers(vctx); if (actx) avcodec_flush_buffers(actx);
            pthread_mutex_lock(&v->mu); v->restart_req = false; v->eof = false; v->audio_end_pts = 0; pthread_mutex_unlock(&v->mu);
        }
        if (v->eof) { SDL_Delay(10); continue; }
        int rd = av_read_frame(fmt, pkt);
        if (rd < 0) {
            avcodec_send_packet(vctx, NULL);
            while (avcodec_receive_frame(vctx, fr) == 0) { /* drain: drop trailing frames */ }
            avcodec_flush_buffers(vctx);
            pthread_mutex_lock(&v->mu); v->eof = true; pthread_mutex_unlock(&v->mu);
            continue;
        }
        if (pkt->stream_index == vs) {
            if (avcodec_send_packet(vctx, pkt) == 0) {
                while (avcodec_receive_frame(vctx, fr) == 0) {
                    double pts = (fr->best_effort_timestamp == AV_NOPTS_VALUE ? 0 : fr->best_effort_timestamp) * vtb;
                    if (vst->start_time != AV_NOPTS_VALUE) pts -= vst->start_time * vtb;
                    sws = sws_getCachedContext(sws, fr->width, fr->height, fr->format, ow, oh, AV_PIX_FMT_YUV420P, SWS_BILINEAR, NULL, NULL, NULL);
                    pthread_mutex_lock(&v->mu);
                    while (v->count == RING && !v->stop && !v->restart_req) pthread_cond_wait(&v->cv, &v->mu);
                    if (v->stop || v->restart_req) { pthread_mutex_unlock(&v->mu); break; }
                    VFrame *dst = &v->ring[v->tail];
                    pthread_mutex_unlock(&v->mu);
                    sws_scale(sws, (const uint8_t *const *)fr->data, fr->linesize, 0, fr->height, dst->plane, dst->stride);
                    dst->pts = pts;
                    pthread_mutex_lock(&v->mu); v->tail = (v->tail + 1) % RING; v->count++; pthread_mutex_unlock(&v->mu);
                }
            }
        } else if (pkt->stream_index == as && actx) {
            if (avcodec_send_packet(actx, pkt) == 0) {
                while (avcodec_receive_frame(actx, fr) == 0) {
                    uint8_t *outp[1] = { (uint8_t *)abuf };
                    int n = swr_convert(swr, outp, 48000, (const uint8_t **)fr->extended_data, fr->nb_samples);
                    if (n <= 0) continue;
                    for (int i = 0; i < n * 2; i++) abuf[i] = (int16_t)(abuf[i] * v->volume);
                    while (!v->stop && SDL_GetQueuedAudioSize(g_audio) > 48000 * 4 * 0.35) SDL_Delay(5);
                    double apts = (fr->best_effort_timestamp == AV_NOPTS_VALUE ? v->audio_end_pts : fr->best_effort_timestamp * av_q2d(ast->time_base));
                    if (ast->start_time != AV_NOPTS_VALUE && fr->best_effort_timestamp != AV_NOPTS_VALUE) apts -= ast->start_time * av_q2d(ast->time_base);
                    SDL_QueueAudio(g_audio, abuf, (Uint32)(n * 4));
                    v->audio_end_pts = apts + n / 48000.0;
                }
            }
        }
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt); av_frame_free(&fr); free(abuf);
    if (sws) sws_freeContext(sws);
    if (swr) swr_free(&swr);
    avcodec_free_context(&vctx); if (actx) avcodec_free_context(&actx);
    avformat_close_input(&fmt);
    return NULL;
}

Video *video_open(const char *path, float volume) {
    Video *v = calloc(1, sizeof *v);
    snprintf(v->path, sizeof v->path, "%s", path);
    v->volume = volume;
    pthread_mutex_init(&v->mu, NULL); pthread_cond_init(&v->cv, NULL);
    if (g_audio) SDL_ClearQueuedAudio(g_audio);
    pthread_create(&v->th, NULL, worker, v);
    return v;
}

int video_update(Video *v, int *plays_left) {
    if (v->failed) return -1;
    double clock;
    if (!v->started) {
        pthread_mutex_lock(&v->mu); bool ready = v->count > 0; pthread_mutex_unlock(&v->mu);
        if (!ready) { if (v->eof) return -1; return 0; }
        v->started = true; v->clock_base = now_s();
    }
    clock = v->has_audio ? audio_clock(v) : now_s() - v->clock_base;
    if (v->has_audio && clock <= 0.0) clock = now_s() - v->clock_base;
    pthread_mutex_lock(&v->mu);
    VFrame *show = NULL;
    while (v->count > 0 && v->ring[v->head].pts <= clock + 0.01) {
        if (show) { /* drop late frame */ }
        show = &v->ring[v->head];
        if (v->count > 1 && v->ring[(v->head + 1) % RING].pts <= clock) { v->head = (v->head + 1) % RING; v->count--; pthread_cond_signal(&v->cv); show = NULL; continue; }
        break;
    }
    pthread_mutex_unlock(&v->mu);
    if (show) {
        int w[3] = { v->w, v->w / 2, v->w / 2 }, h[3] = { v->h, v->h / 2, v->h / 2 };
        if (!v->tex_init) {
            glGenTextures(3, v->tex);
            for (int i = 0; i < 3; i++) { glBindTexture(GL_TEXTURE_2D, v->tex[i]);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w[i], h[i], 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); }
            v->tex_init = true;
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (int i = 0; i < 3; i++) { glBindTexture(GL_TEXTURE_2D, v->tex[i]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w[i], h[i], GL_RED, GL_UNSIGNED_BYTE, show->plane[i]); }
        pthread_mutex_lock(&v->mu); v->head = (v->head + 1) % RING; v->count--; pthread_cond_signal(&v->cv); pthread_mutex_unlock(&v->mu);
    }
    pthread_mutex_lock(&v->mu);
    bool done = v->eof && v->count == 0;
    pthread_mutex_unlock(&v->mu);
    if (done && (!v->has_audio || SDL_GetQueuedAudioSize(g_audio) == 0)) {
        if (*plays_left > 1) {
            (*plays_left)--;
            pthread_mutex_lock(&v->mu); v->restart_req = true; v->started = false; pthread_cond_signal(&v->cv); pthread_mutex_unlock(&v->mu);
            return 1;
        }
        return -1;
    }
    return v->tex_init ? 1 : 0;
}

void video_textures(Video *v, GLuint tex[3], int *w, int *h, bool *hd) { memcpy(tex, v->tex, sizeof v->tex); *w = v->w; *h = v->h; *hd = v->hd; }

void video_close(Video *v) {
    if (!v) return;
    pthread_mutex_lock(&v->mu); v->stop = true; pthread_cond_broadcast(&v->cv); pthread_mutex_unlock(&v->mu);
    pthread_join(v->th, NULL);
    if (g_audio) SDL_ClearQueuedAudio(g_audio);
    if (v->tex_init) glDeleteTextures(3, v->tex);
    for (int i = 0; i < RING; i++) for (int k = 0; k < 3; k++) free(v->ring[i].plane[k]);
    pthread_mutex_destroy(&v->mu); pthread_cond_destroy(&v->cv);
    free(v);
}
