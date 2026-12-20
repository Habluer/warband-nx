/* FMOD Ex replacement for the ports that have no FMOD (Switch, AArch64 test build): the part of the low-level
 * API the game uses, on SDL2 audio. Samples (ogg via stb_vorbis, wav via SDL) are decoded to 16-bit PCM when
 * created; streams (music) are decoded in the mixer. 3D sounds: inverse (or linear) distance rolloff between
 * the sound's min/max distance and a pan from the listener's right vector. Channel handles carry a
 * generation, so a handle to a reused channel is rejected like FMOD does. End-of-channel callbacks are
 * called from System::update on the game thread.
 * The C++ members are defined under their mangled names; FMOD_RESULT 0 = FMOD_OK. */
#include <SDL2/SDL.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "wn_decls.h"
#include "wn_host.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb_vorbis.c"
#pragma GCC diagnostic pop

enum { OK = 0, ERR_CHANNEL_ALLOC = 10, ERR_FILE_NOTFOUND = 23, ERR_FORMAT = 25, ERR_INVALID_HANDLE = 36 };
enum { LOOP_OFF = 1, LOOP_NORMAL = 2, LOOP_BIDI = 4, M3D = 0x10, CREATESTREAM = 0x80, HEADRELATIVE = 0x40000,
       LINEARROLLOFF = 0x200000 };
enum { TU_MS = 1, TU_PCM = 2, TU_PCMBYTES = 4 };
#define MAXCH 128

typedef struct { float x, y, z; } vec3;

typedef struct snd {
    char *path;
    int stream;
    int16_t *pcm;           /* samples: interleaved frames (NULL while its decoding runs in the background: pc) */
    struct pcmc *pc;        /* an .ogg decoded in the background: pcm and frames are taken from it by snd_ready */
    uint32_t frames;
    int nch, rate;
    unsigned mode;
    float mindist, maxdist;
    float dfreq, dvol, dpan;
    int dprio;
} snd;

typedef struct chan {
    snd *s;
    unsigned gen;
    int active, paused, prio, cbpending;
    unsigned mode;
    double pos;              /* frames */
    float vol, pan, freq;
    vec3 p;
    float gl, gr;            /* gains used by the mixer */
    void *ud;
    uint64_t cb;             /* guest end callback */
    stb_vorbis *v;           /* stream decoder */
    int16_t buf[2048 * 2];
    int64_t b0;              /* frame index of buf[0] */
    int bn;                  /* frames in buf */
    int16_t last[2];         /* frame b0 - 1 */
    SDL_mutex *m;            /* this channel's lock (game calls / the mixer) */
    /* the stream's next chunk, decoded ahead by the mixer without the channel's lock (next_chunk takes it): the
     * same decoder calls in the same order, only earlier. dec_v: the decoder being decoded from meanwhile
     * (dec_busy); a stop then leaves it to the mixer to close */
    int16_t nbuf[2048 * 2];
    int nbn, nvalid, dec_busy;
    stb_vorbis *dec_v;
    int opening;             /* a stream's decoder being opened by the opener thread (play returned at once) */
    unsigned open_gen;
    double open_seek;        /* a setPosition meanwhile: done when it is open (-1: none) */
} chan;

static chan ch[MAXCH];
static int nch_max = 64, out_rate = 48000;
static SDL_AudioDeviceID dev;
static vec3 lpos, lfwd = {0, 0, 1}, lup = {0, 1, 0};
static float rolloff = 1;
static char sysobj[64];
static uint64_t cb_stack;

/* The channels' lock: the game's calls take it for their change, the mixer for one channel at a time - not SDL's
 * audio-device lock, which SDL holds for the whole mixing callback (the console profile of 12-10: the logic thread
 * waited ~1.4 ms per frame in play_sound / set_channel_positions / update while a callback mixed and decoded) */
/* One lock per channel (12-10 diagnostics: with one lock for all, play_sound and set_channel_properties of the
 * logic thread waited while the mixer had the music channel - decoding the vorbis stream - ~0.4 ms per frame) */
#define CLOCK(c) do { if ((c)->m) SDL_LockMutex((c)->m); } while (0)
#define CUNLOCK(c) do { if ((c)->m) SDL_UnlockMutex((c)->m); } while (0)

static void *handle(int i) { return (void *)(uintptr_t)(0x7a0000000000ull | ((uint64_t)(ch[i].gen & 0xffff) << 16) | (unsigned)i); }
static chan *chan_of(void *h) {
    uint64_t v = (uint64_t)(uintptr_t)h;
    if ((v >> 32) != 0x7a00) return NULL;
    unsigned i = v & 0xffff;
    if (i >= MAXCH || ((v >> 16) & 0xffff) != (ch[i].gen & 0xffff)) return NULL;
    return &ch[i];
}

/* ---------------------------------------------------------------- gains */
static float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static void gains(chan *c) {
    float v = c->vol, pan = c->pan;
    if (c->mode & M3D) {
        vec3 d = c->p;
        if (!(c->mode & HEADRELATIVE)) { d.x -= lpos.x; d.y -= lpos.y; d.z -= lpos.z; }
        float dist = sqrtf(dot(d, d));
        float mn = c->s->mindist > 0 ? c->s->mindist : 1, mx = c->s->maxdist > mn ? c->s->maxdist : mn;
        float dc = dist < mn ? mn : dist > mx ? mx : dist, att;
        if (c->mode & LINEARROLLOFF) att = mx > mn ? 1 - (dc - mn) / (mx - mn) : 1;
        else att = mn / (mn + rolloff * (dc - mn));
        v *= att;
        /* right = up x forward (FMOD's default left-handed coordinates) */
        vec3 r = {lup.y * lfwd.z - lup.z * lfwd.y, lup.z * lfwd.x - lup.x * lfwd.z, lup.x * lfwd.y - lup.y * lfwd.x};
        float rl = sqrtf(dot(r, r));
        pan = dist > 1e-3f && rl > 1e-6f ? dot(d, r) / (dist * rl) * 0.7f : 0;
    }
    c->gl = v * (pan > 0 ? 1 - pan : 1);
    c->gr = v * (pan < 0 ? 1 + pan : 1);
}

/* ---------------------------------------------------------------- mixer */
static void stop_chan(chan *c) {
    c->active = 0;
    c->opening = 0;
    if (c->v) {
        if (!(c->dec_busy && c->dec_v == c->v)) stb_vorbis_close(c->v);     /* else the mixer closes it after its decode */
        c->v = NULL;
    }
    c->nvalid = 0;
}
/* the stream's next chunk into buf: the one decoded ahead, else decoded now */
static int next_chunk(chan *c) {
    if (c->nvalid) {
        c->nvalid = 0;
        if (c->nbn > 0) memcpy(c->buf, c->nbuf, (size_t)c->nbn * 2 * sizeof(int16_t));
        return c->nbn;
    }
    return stb_vorbis_get_samples_short_interleaved(c->v, 2, c->buf, 2048 * 2);
}

/* stream frame i (i only grows, except a loop restarts at 0); 0 at the end */
static int stream_frame(chan *c, int64_t i, int16_t *out) {
    if (i == c->b0 - 1) { out[0] = c->last[0]; out[1] = c->last[1]; return 1; }
    while (i >= c->b0 + c->bn) {
        if (c->bn) { memcpy(c->last, &c->buf[(c->bn - 1) * 2], sizeof c->last); }
        c->b0 += c->bn;
        c->bn = next_chunk(c);
        if (c->bn <= 0) { c->bn = 0; return 0; }
    }
    if (i < c->b0) { out[0] = out[1] = 0; return 1; }
    memcpy(out, &c->buf[(i - c->b0) * 2], 2 * sizeof(int16_t));
    return 1;
}

/* one channel into acc (n frames); the caller holds the channels' lock */
static void mix_chan(chan *c, int n, float *acc) {
    if (!c->active || c->paused || (c->gl == 0 && c->gr == 0 && !c->s->stream)) {
        if (c->active && !c->paused && !c->s->stream) {   /* silent: advance anyway */
            c->pos += (double)c->freq / out_rate * n;
            if (c->pos >= c->s->frames) {
                if (c->mode & (LOOP_NORMAL | LOOP_BIDI)) c->pos = fmod(c->pos, c->s->frames);
                else { stop_chan(c); if (c->cb) c->cbpending = 1; }
            }
        }
        return;
    }
    snd *s = c->s;
    double step = (double)c->freq / out_rate;
    float gl = c->gl / 32768.0f, gr = c->gr / 32768.0f;
    for (int j = 0; j < n; j++) {
        int64_t i0 = (int64_t)c->pos;
        float f = (float)(c->pos - (double)i0), l, r;
        if (s->stream) {
            if (!c->v) break;          /* still being opened (the opener thread): silence, the position waits */
            int16_t a[2], b[2];
            if (!stream_frame(c, i0, a) || !stream_frame(c, i0 + 1, b)) {
                if ((c->mode & (LOOP_NORMAL | LOOP_BIDI)) && c->b0 > 0) {
                    stb_vorbis_seek_start(c->v); c->nvalid = 0; c->b0 = 0; c->bn = 0; c->pos = 0; continue;
                }
                stop_chan(c); if (c->cb) c->cbpending = 1;
                break;
            }
            l = a[0] + (b[0] - a[0]) * f; r = a[1] + (b[1] - a[1]) * f;
        } else {
            if ((uint64_t)i0 >= s->frames) {
                if (c->mode & (LOOP_NORMAL | LOOP_BIDI)) { c->pos = fmod(c->pos, s->frames); i0 = (int64_t)c->pos; }
                else { stop_chan(c); if (c->cb) c->cbpending = 1; break; }
            }
            uint32_t i1 = (uint32_t)i0 + 1;
            if (i1 >= s->frames) i1 = (c->mode & (LOOP_NORMAL | LOOP_BIDI)) ? 0 : (uint32_t)i0;
            const int16_t *a = &s->pcm[(size_t)i0 * s->nch], *b = &s->pcm[(size_t)i1 * s->nch];
            l = a[0] + (b[0] - a[0]) * f;
            r = s->nch > 1 ? a[1] + (b[1] - a[1]) * f : l;
        }
        acc[j * 2] += l * gl;
        acc[j * 2 + 1] += r * gr;
        c->pos += step;
    }
}

/* a stream's next chunk decoded without the channel's lock, so the game's calls on the channel do not wait for the
 * decoding (12-10 diagnostics: the logic thread waited ~0.8 ms per frame for the music channel) */
static void predecode(chan *c) {
    static int16_t tmp[2048 * 2];
    CLOCK(c);
    stb_vorbis *v = c->active && c->s && c->s->stream && c->v && !c->nvalid ? c->v : NULL;
    if (v) { c->dec_busy = 1; c->dec_v = v; }
    CUNLOCK(c);
    if (!v) return;
    int k = stb_vorbis_get_samples_short_interleaved(v, 2, tmp, 2048 * 2);
    CLOCK(c);
    c->dec_busy = 0;
    c->dec_v = NULL;
    if (c->v == v) {
        if (k > 0) memcpy(c->nbuf, tmp, (size_t)k * 2 * sizeof(int16_t));
        c->nbn = k < 0 ? 0 : k;
        c->nvalid = 1;
    } else stb_vorbis_close(v);        /* stopped or replaced meanwhile: stop_chan left it to us */
    CUNLOCK(c);
}

/* deterministic mode (wn_nx_bench.c, det=1): the channels advance by exactly one frame's samples per game frame,
 * mixed on the game thread (wn_fmod_det_tick); the device gets silence. Otherwise a channel ended or a stream
 * advanced by the real time of the audio thread, and the game sees isPlaying / positions / end callbacks change
 * on different frames in every run. */
int wn_fmod_det;
static void mix(void *ud, Uint8 *stream, int len);
void wn_fmod_det_tick(int hz) {
    static Uint8 buf[4096 * 4];
    int n = out_rate / hz;
    if (n > 4096) n = 4096;
    mix((void *)1, buf, n * 4);
}
static void mix(void *ud, Uint8 *stream, int len) {
    if (wn_fmod_det && !ud) { memset(stream, 0, (size_t)len); return; }
    static int registered;
    if (!registered) {      /* SDL's audio thread: CPU time and the sampler (wn_nx_prof.c) */
        registered = 1;
        extern int wnx_prof_thread(const char *) __attribute__((weak));
        if (wnx_prof_thread) wnx_prof_thread("audio");
    }
    int n = len / 4;
    static float acc[8192 * 2];
    if (n > 8192) n = 8192;
    memset(acc, 0, (size_t)n * 2 * sizeof(float));
    for (int k = 0; k < MAXCH; k++) {
        chan *c = &ch[k];
        if (!c->active) continue;         /* a glance without the lock: a channel started meanwhile waits for the next callback */
        predecode(c);
        CLOCK(c);
        if (c->active) mix_chan(c, n, acc);
        CUNLOCK(c);
    }
    int16_t *o = (int16_t *)stream;
    for (int j = 0; j < n * 2; j++) {
        float v = acc[j] * 32767.0f;
        o[j] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    if (len / 4 > n) memset(stream + n * 4, 0, (size_t)(len - n * 4));
}

/* ---------------------------------------------------------------- loading
 * Decoded sounds are shared by path: the module creates many sounds from the same file (a save load opened
 * .ogg files 1739 times on the console, ~1.5 s), so each file is read and decoded once and its samples kept
 * while any sound uses them. */
typedef struct pcmc {
    char *path; int16_t *pcm; uint32_t frames; int nch, rate, refs; struct pcmc *next;
    uint8_t *file; int len;          /* the .ogg, until a decoder thread has decoded it */
    uint32_t hdr_frames;             /* the length from its last page (0: unknown): getLength need not wait */
    volatile int ready;              /* 1: pcm and frames are there (decoded the same way as before, only elsewhere) */
    struct pcmc *qnext;
} pcmc;
static pcmc *pcms;
static unsigned long snd_created, snd_decoded;
static pcmc *pcm_find(const char *path) {
    for (pcmc *c = pcms; c; c = c->next) if (!strcmp(c->path, path)) return c;
    return NULL;
}
static void pcm_release(int16_t *pcm) {
    for (pcmc **c = &pcms; *c; c = &(*c)->next)
        if ((*c)->pcm == pcm) {
            if (--(*c)->refs > 0) return;
            pcmc *d = *c;
            *c = d->next;
            free(d->pcm); free(d->path); free(d);
            return;
        }
    free(pcm);      /* not shared (a WAV) */
}
/* ---------------------------------------------------------------- background decoding
 * The start created 690 sounds and decoded each .ogg on the game thread: one frame of 3.7 s on the console (the
 * 12-11 tour). Now each is decoded by one of two threads on the other cores; the sound gets its channels and rate
 * from the .ogg's header at once, its samples (and length) when they are needed: snd_ready waits for them. */
static SDL_mutex *dq_mu;
static SDL_cond *dq_cv, *dq_done;
static pcmc *dq_head, *dq_tail;
static int dq_threads;
static int decode_thread(void *u) {
    extern void wnx_pin_core(int, const char *) __attribute__((weak));
    if (wnx_pin_core) wnx_pin_core((int)(intptr_t)u, "sound decoder");
    for (;;) {
        SDL_LockMutex(dq_mu);
        while (!dq_head) SDL_CondWait(dq_cv, dq_mu);
        pcmc *c = dq_head;
        dq_head = c->qnext;
        if (!dq_head) dq_tail = NULL;
        SDL_UnlockMutex(dq_mu);
        int nc = 0, rate = 0;
        short *out = NULL;
        int n = stb_vorbis_decode_memory(c->file, c->len, &nc, &rate, &out);
        free(c->file); c->file = NULL;
        if (n < 0) { n = 0; out = NULL; }
        if (nc > 2) {                   /* keep the first two channels */
            for (int i = 0; i < n; i++) { out[i * 2] = out[i * nc]; out[i * 2 + 1] = out[i * nc + 1]; }
            nc = 2;
        }
        if (c->hdr_frames && c->hdr_frames != (uint32_t)n)
            fprintf(stderr, "[wn] sound %s: %d frames decoded, its last page said %u (getLength may have said that)\n", c->path, n, c->hdr_frames);
        SDL_LockMutex(dq_mu);
        c->pcm = out; c->frames = (uint32_t)n;
        if (nc) c->nch = nc;
        if (rate) c->rate = rate;
        c->ready = 1;
        SDL_CondBroadcast(dq_done);
        SDL_UnlockMutex(dq_mu);
    }
    return 0;
}
static void decode_later(pcmc *c) {
    if (!dq_threads) {
        dq_mu = SDL_CreateMutex(); dq_cv = SDL_CreateCond(); dq_done = SDL_CreateCond();
        for (int i = 0; i < 2; i++) SDL_CreateThread(decode_thread, "snd-decode", (void *)(intptr_t)(1 + i));
        dq_threads = 2;
    }
    SDL_LockMutex(dq_mu);
    c->qnext = NULL;
    if (dq_tail) dq_tail->qnext = c; else dq_head = c;
    dq_tail = c;
    SDL_CondSignal(dq_cv);
    SDL_UnlockMutex(dq_mu);
}
/* channels and rate from the identification header, the length from the last page's granule position (0 when
 * there is none): for all 379 .ogg of the game exactly what stb_vorbis decodes (tools: decoded vs granule) */
static int ogg_head(const uint8_t *b, int n, int *ch, int *rate, uint32_t *len) {
    if (n < 58 || memcmp(b, "OggS", 4)) return 0;
    int off = 27 + b[26];
    if (off + 16 > n || b[off] != 1 || memcmp(b + off + 1, "vorbis", 6)) return 0;
    *ch = b[off + 11];
    *rate = b[off + 12] | b[off + 13] << 8 | b[off + 14] << 16 | b[off + 15] << 24;
    *len = 0;
    for (int i = n - 27; i >= 0; i--)
        if (b[i] == 'O' && !memcmp(b + i, "OggS", 4)) {
            uint64_t g = 0;
            for (int k = 7; k >= 0; k--) g = g << 8 | b[i + 6 + k];
            if (g > 0 && g < 0xffffffffull) *len = (uint32_t)g;
            break;
        }
    return 1;
}
/* the sound's samples and length, waiting for its decoding if it still runs */
static unsigned long snd_waits[3];
static void snd_ready_(snd *s, int why) {
    if (!s || !s->pc || s->pcm) return;
    pcmc *c = s->pc;
    if (!c->ready) snd_waits[why]++;
    SDL_LockMutex(dq_mu);      /* also orders the decoder's writes before these reads */
    while (!c->ready) SDL_CondWait(dq_done, dq_mu);
    s->pcm = c->pcm; s->frames = c->frames; s->nch = c->nch; s->rate = c->rate;
    SDL_UnlockMutex(dq_mu);
}
#define snd_ready(s) snd_ready_(s, 0)
void wn_fmod_waits(unsigned long out[3]) { memcpy(out, snd_waits, sizeof snd_waits); }

/* a music stream's file with a 64 KiB buffer: stb_vorbis reads it with fgetc, and its length (the last page's
 * granule, stb_vorbis_stream_length_in_samples) is found by scanning near the end and seeking back; with newlib's
 * 1 KiB buffer that was a card read every few hundred bytes: a 47 ms frame when the battle music changed (console
 * sampler 12-17). The same bytes, so the same samples. */
static stb_vorbis *open_stream(const char *p, int *err) {
    FILE *f = fopen(p, "rb");
    if (!f) { *err = VORBIS_file_open_failure; return NULL; }
    setvbuf(f, NULL, _IOFBF, 64 << 10);
    return stb_vorbis_open_file(f, 1, err, NULL);     /* closes f with the decoder */
}

/* the whole file into memory: one open of the card */
static uint8_t *read_all(const char *p, int *len) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = (int)n;
    return b;
}
static int load(snd *s) {
    const char *p = s->path;
    size_t l = strlen(p);
    if (l > 4 && !strcasecmp(p + l - 4, ".ogg")) {
        if (s->stream) {
            /* rate and length from the first page and the last one (ogg_head: for every .ogg of the game what
             * stb_vorbis says), one open and two small reads: no decoder set up and dropped on the game's thread
             * (12-19: a 39 ms frame when the battle music changed) */
            int ch_, rate; uint32_t hl = 0;
            FILE *f = fopen(p, "rb");
            if (!f) return ERR_FILE_NOTFOUND;
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            long hn = n < 8192 ? n : 8192, tn = n - hn < 65536 ? n - hn : 65536;
            uint8_t *b = n > 0 ? malloc((size_t)(hn + tn)) : NULL;
            int ok = b && !fseek(f, 0, SEEK_SET) && fread(b, 1, (size_t)hn, f) == (size_t)hn &&
                     !fseek(f, n - tn, SEEK_SET) && fread(b + hn, 1, (size_t)tn, f) == (size_t)tn &&
                     ogg_head(b, (int)(hn + tn), &ch_, &rate, &hl);
            fclose(f); free(b);
            if (!ok) return ERR_FILE_NOTFOUND;
            s->nch = 2;                 /* streams are read interleaved stereo */
            s->rate = rate;
            s->frames = hl;
            return OK;
        }
        pcmc *c = pcm_find(p);
        if (!c) {
            int len;
            uint8_t *file = read_all(p, &len);
            if (!file) return ERR_FILE_NOTFOUND;
            int ch, rate;
            uint32_t hl;
            if (!ogg_head(file, len, &ch, &rate, &hl)) { free(file); return ERR_FILE_NOTFOUND; }
            c = calloc(1, sizeof *c);
            c->path = strdup(p); c->nch = ch > 2 ? 2 : ch; c->rate = rate; c->hdr_frames = hl;
            c->file = file; c->len = len;
            c->next = pcms; pcms = c;
            snd_decoded++;
            decode_later(c);
        }
        c->refs++;
        s->pc = c;
        s->pcm = NULL; s->frames = 0; s->nch = c->nch; s->rate = c->rate;
        s->stream = 0;
        return OK;
    }
    SDL_AudioSpec spec;
    Uint8 *buf;
    Uint32 blen;
    if (!SDL_LoadWAV(p, &spec, &buf, &blen)) return ERR_FILE_NOTFOUND;
    int nc = spec.channels > 2 ? 2 : spec.channels;
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, (Uint8)nc, spec.freq) < 0) {
        SDL_FreeWAV(buf);
        return ERR_FORMAT;
    }
    cvt.len = (int)blen;
    cvt.buf = malloc((size_t)blen * (size_t)(cvt.len_mult > 0 ? cvt.len_mult : 1));
    memcpy(cvt.buf, buf, blen);
    SDL_FreeWAV(buf);
    if (cvt.needed) SDL_ConvertAudio(&cvt);
    s->pcm = (int16_t *)cvt.buf;
    s->nch = nc;
    s->frames = (uint32_t)(cvt.needed ? cvt.len_cvt : cvt.len) / (uint32_t)(2 * nc);
    s->rate = spec.freq;
    s->stream = 0;
    return OK;
}

/* the module names files with either extension case (s_swordSwing.WAV); Linux is case sensitive */
int wnx_dc_missing(const char *path) __attribute__((weak));     /* wn_nx_libc.c: the folder listing in memory */
static char *find_file(const char *name) {
    char *p = strdup(name);
    if (pcm_find(p)) return p;      /* decoded before under this name */
#ifdef __SWITCH__     /* the card is case-insensitive like the listing's comparison; Linux is not */
    if (wnx_dc_missing) {     /* the folder listing in memory says which spelling is there: no probing opens */
        if (!wnx_dc_missing(p)) return p;
        char *dot = strrchr(p, '.');
        for (int up = 0; dot && up < 2; up++) {
            for (char *q = dot + 1; *q; q++) *q = up ? (char)toupper(*q) : (char)tolower(*q);
            if (!wnx_dc_missing(p)) return p;
        }
        return p;
    }
#endif
    FILE *f = fopen(p, "rb");
    if (!f) {
        char *dot = strrchr(p, '.');
        for (int up = 0; dot && up < 2 && !f; up++) {
            for (char *q = dot + 1; *q; q++) *q = up ? (char)toupper(*q) : (char)tolower(*q);
            f = fopen(p, "rb");
        }
    }
    if (f) fclose(f);
    return p;
}

/* a music stream's decoder is opened by a thread of its own (12-19: fopen + stb_vorbis_open_file on the game's
 * thread was a 39 ms frame when the battle music changed). play returns at once; the channel is silent and its
 * position waits until the decoder is there (a few ms), then plays from the start (or from a setPosition made
 * meanwhile). A stop or another play on the channel meanwhile: the decoder is closed. */
static SDL_mutex *op_mu; static SDL_cond *op_cv;
static chan *op_q[MAXCH]; static int op_n;
static int opener_thread(void *p) {
    (void)p;
    for (;;) {
        SDL_LockMutex(op_mu);
        while (!op_n) SDL_CondWait(op_cv, op_mu);
        chan *c = op_q[0];
        memmove(op_q, op_q + 1, (size_t)--op_n * sizeof *op_q);
        SDL_UnlockMutex(op_mu);
        CLOCK(c);
        unsigned gen = c->open_gen;
        char path[512];
        int want = c->opening && c->active && c->s && c->s->stream;
        if (want) snprintf(path, sizeof path, "%s", c->s->path);
        CUNLOCK(c);
        if (!want) continue;
        int err;
        Uint32 t0 = SDL_GetTicks();
        stb_vorbis *v = open_stream(path, &err);
        fprintf(stderr, "[wn] stream %s opened in %llu ms (opener thread)%s\n", path,
                (unsigned long long)(SDL_GetTicks() - t0), v ? "" : ": FAILED");
        CLOCK(c);
        if (v && c->opening && c->active && c->gen == gen && !c->v) {
            c->v = v; c->opening = 0;
            if (c->open_seek >= 0) { stb_vorbis_seek(v, (unsigned)c->open_seek); c->b0 = (int64_t)c->open_seek; c->bn = 0; }
        } else {
            if (v) stb_vorbis_close(v);
            if (c->gen == gen && c->opening) { c->opening = 0; stop_chan(c); }      /* the file failed to open */
        }
        CUNLOCK(c);
    }
    return 0;
}
static void opener_post(chan *c) {      /* under c's lock */
    if (!op_mu) {
        op_mu = SDL_CreateMutex(); op_cv = SDL_CreateCond();
        SDL_CreateThread(opener_thread, "snd-open", NULL);
    }
    SDL_LockMutex(op_mu);
    if (op_n < MAXCH) op_q[op_n++] = c;
    SDL_CondSignal(op_cv);
    SDL_UnlockMutex(op_mu);
}

static int create(const char *name, unsigned mode, snd **out, int stream) {
    snd *s = calloc(1, sizeof *s);
    s->path = find_file(name);
    s->mode = mode;
    s->stream = stream || (mode & CREATESTREAM);
    s->mindist = 1; s->maxdist = 10000;
    s->dvol = 1; s->dprio = 128;
    int r = load(s);
    if (r != OK) {
        if (wn_verbose) fprintf(stderr, "[wn] fmod: cannot load %s\n", name);
        free(s->path); free(s);
        if (out) *out = NULL;
        return r;
    }
    s->dfreq = (float)s->rate;
    if (out) *out = s;
    if (++snd_created % 200 == 0) fprintf(stderr, "[wn] sounds: %lu created, %lu files decoded; waits for decoding: play %lu, length %lu, release %lu\n", snd_created, snd_decoded, snd_waits[0], snd_waits[1], snd_waits[2]);
    return OK;
}

/* ---------------------------------------------------------------- API */
#define FN(mangled, cname, params) int cname params __asm__(mangled); int cname params

int FMOD_System_Create(void **s) { *s = sysobj; return OK; }

FN("_ZN4FMOD6System9setOutputE15FMOD_OUTPUTTYPE", f_output, (void *t, int o)) { (void)t; (void)o; return OK; }
FN("_ZN4FMOD6System17setSoftwareFormatEi17FMOD_SOUND_FORMATii18FMOD_DSP_RESAMPLER", f_swformat, (void *t, int rate, int f, int a, int b, int r)) {
    (void)t; (void)f; (void)a; (void)b; (void)r;
    if (rate >= 8000 && rate <= 96000) out_rate = rate;
    return OK;
}
FN("_ZN4FMOD6System16setDSPBufferSizeEji", f_dspbuf, (void *t, unsigned a, int b)) { (void)t; (void)a; (void)b; return OK; }
FN("_ZN4FMOD6System14setSpeakerModeE16FMOD_SPEAKERMODE", f_speakermode, (void *t, int m)) { (void)t; (void)m; return OK; }
FN("_ZN4FMOD6System13getNumDriversEPi", f_numdrivers, (void *t, int *n)) { (void)t; if (n) *n = 1; return OK; }
FN("_ZN4FMOD6System13getDriverCapsEiPjPiP16FMOD_SPEAKERMODE", f_drivercaps, (void *t, int i, unsigned *c, int *r, int *sm)) {
    (void)t; (void)i;
    if (c) *c = 0;
    if (r) *r = out_rate;
    if (sm) *sm = 2;    /* FMOD_SPEAKERMODE_STEREO */
    return OK;
}
FN("_ZN4FMOD6System13getDriverInfoEiPciP9FMOD_GUID", f_driverinfo, (void *t, int i, char *n, int l, void *g)) {
    (void)t; (void)i; (void)g;
    if (n && l > 0) snprintf(n, (size_t)l, "SDL audio");
    return OK;
}
FN("_ZN4FMOD6System19setHardwareChannelsEi", f_hwch, (void *t, int n)) { (void)t; (void)n; return OK; }
FN("_ZN4FMOD6System4initEijPv", f_init, (void *t, int n, unsigned f, void *e)) {
    (void)t; (void)f; (void)e;
    nch_max = n > 0 && n <= MAXCH ? n : MAXCH;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) { fprintf(stderr, "[wn] audio: %s\n", SDL_GetError()); return OK; }
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = out_rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = mix;
    for (int i = 0; i < MAXCH; i++) if (!ch[i].m) ch[i].m = SDL_CreateMutex();
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!dev) { fprintf(stderr, "[wn] audio: %s\n", SDL_GetError()); return OK; }
    out_rate = have.freq;
    fprintf(stderr, "[wn] audio: %s, %d Hz, %d channels\n", SDL_GetCurrentAudioDriver(), out_rate, nch_max);
    SDL_PauseAudioDevice(dev, 0);
    return OK;
}
FN("_ZN4FMOD6System5closeEv", f_close, (void *t)) {
    (void)t;
    if (dev) { SDL_CloseAudioDevice(dev); dev = 0; }
    return OK;
}
FN("_ZN4FMOD6System13set3DSettingsEfff", f_3dsettings, (void *t, float doppler, float dist, float roll)) {
    (void)t; (void)doppler; (void)dist;
    rolloff = roll > 0 ? roll : 1;
    return OK;
}
FN("_ZN4FMOD6System23set3DListenerAttributesEiPK11FMOD_VECTORS3_S3_S3_", f_listener,
   (void *t, int l, const vec3 *pos, const vec3 *vel, const vec3 *fwd, const vec3 *up)) {
    (void)t; (void)vel;
    if (l != 0) return OK;
    if (pos) lpos = *pos;
    if (fwd) lfwd = *fwd;
    if (up) lup = *up;
    return OK;
}
/* end callbacks and 3D gains, on the game thread */
FN("_ZN4FMOD6System6updateEv", f_update, (void *t)) {
    (void)t;
    int pend[MAXCH], np = 0;
    /* gains: their inputs and gl/gr are written only on this (the game's) thread; the mixer reads gl/gr once per
     * callback, so without the lock (the mixer was holding a channel each time the old loop came to it: 12-10
     * diagnostics). cbpending is set by the mixer: taken under the lock when it is seen */
    for (int i = 0; i < MAXCH; i++) {
        if (ch[i].active && (ch[i].mode & M3D)) gains(&ch[i]);
        if (ch[i].cbpending) {
            CLOCK(&ch[i]);
            if (ch[i].cbpending) { ch[i].cbpending = 0; pend[np++] = i; }
            CUNLOCK(&ch[i]);
        }
    }
    for (int k = 0; k < np; k++) {
        int i = pend[k];
        if (!ch[i].cb) continue;
        if (!cb_stack) cb_stack = wn_new_stack(256 << 10);
        /* FMOD_RESULT F_CALLBACK cb(FMOD_CHANNEL *, FMOD_CHANNEL_CALLBACKTYPE_END = 0, void *, void *) */
        wn_ucall_args(ch[i].cb, (uint64_t)(uintptr_t)handle(i), 0, 0, 0, cb_stack - 8);
    }
    return OK;
}
FN("_ZN4FMOD6System18getChannelsPlayingEPi", f_playing, (void *t, int *n)) {
    (void)t;
    int k = 0;
    for (int i = 0; i < MAXCH; i++) k += ch[i].active;
    if (n) *n = k;
    return OK;
}
FN("_ZN4FMOD6System10getChannelEiPPNS_7ChannelE", f_getchannel, (void *t, int i, void **c)) {
    (void)t;
    if (i < 0 || i >= MAXCH) return ERR_INVALID_HANDLE;
    if (c) *c = handle(i);
    return OK;
}
FN("_ZN4FMOD6System11createSoundEPKcjP22FMOD_CREATESOUNDEXINFOPPNS_5SoundE", f_createsound,
   (void *t, const char *n, unsigned m, void *e, snd **s)) {
    (void)t; (void)e;
    return create(n, m, s, 0);
}
FN("_ZN4FMOD6System12createStreamEPKcjP22FMOD_CREATESOUNDEXINFOPPNS_5SoundE", f_createstream,
   (void *t, const char *n, unsigned m, void *e, snd **s)) {
    (void)t; (void)e;
    return create(n, m, s, 1);
}
FN("_ZN4FMOD6System9playSoundE17FMOD_CHANNELINDEXPNS_5SoundEbPPNS_7ChannelE", f_play,
   (void *t, int idx, snd *s, bool paused, void **out)) {
    (void)t;
    if (!s) return ERR_INVALID_HANDLE;
    snd_ready(s);
    /* the channel: the one asked for, else a free one, else the least important; it stays locked from the choice
     * to its start (each channel has its own lock: the mixer may be busy with another) */
    int i = -1;
    if (idx == -2 && out && chan_of(*out)) { i = (int)(chan_of(*out) - ch); CLOCK(&ch[i]); }           /* FMOD_CHANNEL_REUSE */
    else if (idx >= 0 && idx < MAXCH) { i = idx; CLOCK(&ch[i]); }
    if (i < 0) {
        for (int k = 0; k < nch_max; k++) {
            if (ch[k].active || ch[k].cbpending) continue;      /* a look without the lock first: a busy channel's lock may be the mixer's */
            CLOCK(&ch[k]);
            if (!ch[k].active && !ch[k].cbpending) { i = k; break; }
            CUNLOCK(&ch[k]);
        }
    }
    if (i < 0) {      /* steal the least important (highest priority value), then the quietest */
        float best = 1e30f;
        /* prio, gl, gr and s are written only on this thread: the scores need no lock (the old loop locked every
         * channel, waiting each time for the one the mixer had) */
        for (int k = 0; k < nch_max; k++) {
            float score = -(float)ch[k].prio * 1000 + (ch[k].gl + ch[k].gr);
            if (score < best && ch[k].s && !ch[k].s->stream) { best = score; i = k; }
        }
        if (i >= 0) CLOCK(&ch[i]);
    }
    if (i < 0) return ERR_CHANNEL_ALLOC;
    chan *c = &ch[i];
    stop_chan(c);
    c->gen++;
    c->s = s; c->mode = s->mode; c->pos = 0; c->paused = paused; c->cb = 0; c->cbpending = 0; c->ud = NULL;
    c->vol = s->dvol; c->pan = s->dpan; c->freq = s->dfreq; c->prio = s->dprio;
    c->p = (vec3){0, 0, 0};
    if (s->stream) {
        c->b0 = 0; c->bn = 0; c->last[0] = c->last[1] = 0; c->nvalid = 0;
        if (wn_fmod_det) {          /* the deterministic mode keeps the open on the game's thread */
            int err;
            c->v = open_stream(s->path, &err);
            if (!c->v) { CUNLOCK(c); return ERR_FILE_NOTFOUND; }
        } else {
            c->v = NULL; c->opening = 1; c->open_gen = c->gen; c->open_seek = -1;
            opener_post(c);
        }
    }
    gains(c);
    c->active = 1;
    CUNLOCK(c);
    if (out) *out = handle(i);
    return OK;
}

FN("_ZN4FMOD5Sound11getDefaultsEPfS1_S1_Pi", f_s_getdef, (snd *s, float *f, float *v, float *p, int *pr)) {
    if (!s) return ERR_INVALID_HANDLE;
    if (f) *f = s->dfreq;
    if (v) *v = s->dvol;
    if (p) *p = s->dpan;
    if (pr) *pr = s->dprio;
    return OK;
}
FN("_ZN4FMOD5Sound11setDefaultsEfffi", f_s_setdef, (snd *s, float f, float v, float p, int pr)) {
    if (!s) return ERR_INVALID_HANDLE;
    s->dfreq = f; s->dvol = v; s->dpan = p; s->dprio = pr;
    return OK;
}
FN("_ZN4FMOD5Sound12getOpenStateEP14FMOD_OPENSTATEPjPbS4_", f_s_openstate, (snd *s, int *st, unsigned *pc, bool *sv, bool *db)) {
    (void)s;
    if (st) *st = 0;    /* FMOD_OPENSTATE_READY */
    if (pc) *pc = 100;
    if (sv) *sv = 0;
    if (db) *db = 0;
    return OK;
}
FN("_ZN4FMOD5Sound19set3DMinMaxDistanceEff", f_s_minmax, (snd *s, float mn, float mx)) {
    if (!s) return ERR_INVALID_HANDLE;
    s->mindist = mn; s->maxdist = mx;
    return OK;
}
FN("_ZN4FMOD5Sound9getLengthEPjj", f_s_len, (snd *s, unsigned *l, unsigned u)) {
    if (!s) return ERR_INVALID_HANDLE;
    uint64_t f;
    if (!s->pcm && s->pc && s->pc->hdr_frames) f = s->pc->hdr_frames;      /* known without the samples */
    else { snd_ready_(s, 1); f = s->frames; }
    if (l) *l = (unsigned)(u == TU_MS ? f * 1000 / (unsigned)(s->rate ? s->rate : 1) : u == TU_PCMBYTES ? f * 2 * (unsigned)s->nch : f);
    return OK;
}
FN("_ZN4FMOD5Sound7releaseEv", f_s_release, (snd *s)) {
    if (!s) return ERR_INVALID_HANDLE;
    for (int i = 0; i < MAXCH; i++) {
        CLOCK(&ch[i]);
        if (ch[i].s == s) { stop_chan(&ch[i]); ch[i].s = NULL; ch[i].cbpending = 0; ch[i].gen++; }
        CUNLOCK(&ch[i]);
    }
    snd_ready_(s, 2);
    if (s->pcm) pcm_release(s->pcm);
    else if (s->pc) s->pc->refs--;      /* decoded to nothing (a broken file) */
    free(s->path); free(s);
    return OK;
}

/* channel members: a stale handle (channel reused or released) is FMOD_ERR_INVALID_HANDLE */
#define CH(h) chan *c = chan_of(h); if (!c || !c->s) return ERR_INVALID_HANDLE
FN("_ZN4FMOD7Channel9isPlayingEPb", f_c_playing, (void *h, bool *p)) {
    chan *c = chan_of(h);
    if (p) *p = c && c->active;
    return c ? OK : ERR_INVALID_HANDLE;
}
FN("_ZN4FMOD7Channel4stopEv", f_c_stop, (void *h)) {
    CH(h);
    CLOCK(c);
    if (c->active) { stop_chan(c); if (c->cb) c->cbpending = 1; }
    CUNLOCK(c);
    return OK;
}
FN("_ZN4FMOD7Channel9setPausedEb", f_c_pause, (void *h, bool p)) { CH(h); c->paused = p; return OK; }
FN("_ZN4FMOD7Channel9setVolumeEf", f_c_setvol, (void *h, float v)) {
    CH(h);
    CLOCK(c); c->vol = v < 0 ? 0 : v > 1 ? 1 : v; gains(c); CUNLOCK(c);
    return OK;
}
FN("_ZN4FMOD7Channel9getVolumeEPf", f_c_getvol, (void *h, float *v)) { CH(h); if (v) *v = c->vol; return OK; }
FN("_ZN4FMOD7Channel12setFrequencyEf", f_c_freq, (void *h, float f)) { CH(h); c->freq = f > 0 ? f : 0; return OK; }
FN("_ZN4FMOD7Channel15set3DAttributesEPK11FMOD_VECTORS3_", f_c_3d, (void *h, const vec3 *p, const vec3 *v)) {
    (void)v;
    CH(h);
    CLOCK(c);
    if (p) c->p = *p;
    gains(c);
    CUNLOCK(c);
    return OK;
}
FN("_ZN4FMOD7Channel11setPriorityEi", f_c_prio, (void *h, int p)) { CH(h); c->prio = p; return OK; }
FN("_ZN4FMOD7Channel11setUserDataEPv", f_c_setud, (void *h, void *u)) { CH(h); c->ud = u; return OK; }
FN("_ZN4FMOD7Channel11getUserDataEPPv", f_c_getud, (void *h, void **u)) { CH(h); if (u) *u = c->ud; return OK; }
FN("_ZN4FMOD7Channel7getModeEPj", f_c_getmode, (void *h, unsigned *m)) { CH(h); if (m) *m = c->mode; return OK; }
FN("_ZN4FMOD7Channel7setModeEj", f_c_setmode, (void *h, unsigned m)) {
    CH(h);
    CLOCK(c);
    if (m & (LOOP_OFF | LOOP_NORMAL | LOOP_BIDI)) c->mode = (c->mode & ~(unsigned)(LOOP_OFF | LOOP_NORMAL | LOOP_BIDI)) | (m & (LOOP_OFF | LOOP_NORMAL | LOOP_BIDI));
    if (m & (M3D | 8)) c->mode = (c->mode & ~(unsigned)(M3D | 8)) | (m & (M3D | 8));
    gains(c);
    CUNLOCK(c);
    return OK;
}
FN("_ZN4FMOD7Channel8getIndexEPi", f_c_index, (void *h, int *i)) { CH(h); if (i) *i = (int)(c - ch); return OK; }
FN("_ZN4FMOD7Channel11getPositionEPjj", f_c_getpos, (void *h, unsigned *p, unsigned u)) {
    CH(h);
    double f = c->pos;
    if (p) *p = (unsigned)(u == TU_MS ? f * 1000.0 / (c->s->rate ? c->s->rate : 1) : u == TU_PCMBYTES ? f * 2 * c->s->nch : f);
    return OK;
}
FN("_ZN4FMOD7Channel11setPositionEjj", f_c_setpos, (void *h, unsigned p, unsigned u)) {
    CH(h);
    double f = u == TU_MS ? (double)p * c->s->rate / 1000.0 : u == TU_PCMBYTES ? (double)p / (2 * c->s->nch) : p;
    CLOCK(c);
    while (c->dec_busy && c->dec_v == c->v) { CUNLOCK(c); SDL_Delay(1); CLOCK(c); }     /* the mixer is decoding from it */
    if (c->s->stream && !c->v && c->opening) c->open_seek = f;
    if (c->s->stream && c->v) {
        c->nvalid = 0;
        stb_vorbis_seek(c->v, (unsigned)f);
        c->b0 = (int64_t)f; c->bn = 0;
        c->last[0] = c->last[1] = 0;
    }
    c->pos = f;
    CUNLOCK(c);
    return OK;
}

/* called by the wns_ setCallback shim (wn_shims.c) */
int wn_fmod_set_callback(uint64_t h, uint64_t cb) {
    CH((void *)(uintptr_t)h);
    c->cb = cb;
    return OK;
}
