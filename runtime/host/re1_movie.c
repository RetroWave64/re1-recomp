/* re1_movie.c - Resident Evil (1996 PC)'s movies (USA/Movie, AVI files), played for MCI.
 *
 * The game plays them through MCI's AVI device (0x474AF0..0x474D90):
 *
 *   MCI_OPEN  type "avivideo"                    is the device there? (0x474AF0)
 *   MCI_OPEN  element, parent window, WS_CHILD   a movie (0x474B90)
 *   MCI_STATUS MCI_DGV_STATUS_HWND               its window, which the game then moves over
 *                                                its picture (MoveWindow)
 *   MCI_PLAY  MCI_NOTIFY, maybe from/to          then it waits for MM_MCINOTIFY
 *                                                (MCI_NOTIFY_SUCCESSFUL) in its window
 *                                                procedure (0x44131E)
 *   MCI_CLOSE                                    done, or skipped
 *
 * The files: Cinepak ('cvid', 320x240, 10 fps) and PCM sound (8-bit 44,100 Hz or 16-bit
 * 22,050 Hz stereo), one chunk of each per frame. Here a thread plays them on the host's
 * clock: the sound to the runtime's mixer, a little ahead; the picture decoded by the
 * Cinepak decoder below and shown over the game's screen (hle_dd_frame_hook), fitted to it,
 * as Windows shows the movie's window over the game's; and at the end MM_MCINOTIFY.
 *
 * RE1_MOVIETRACE=1 logs the MCI commands. Built on a desktop with -DRE1_CVID_TEST, it is a
 * test of the decoder instead: re1_movie FILE.avi FRAME OUT.ppm writes that frame.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef RE1_CVID_TEST
#include "win32hle.h"
#include "ddraw_int.h"
#endif

#define MCI_OPEN            0x803
#define MCI_CLOSE           0x804
#define MCI_PLAY            0x806
#define MCI_STOP            0x808
#define MCI_PAUSE           0x809
#define MCI_STATUS          0x814
#define MCI_WINDOW          0x841
#define MCI_PUT             0x842
#define MCI_NOTIFY          0x1
#define MCI_FROM            0x4
#define MCI_TO              0x8
#define MCI_OPEN_TYPE       0x2000
#define MCI_OPEN_ELEMENT    0x200
#define MCI_STATUS_ITEM     0x100
#define MCI_STATUS_LENGTH   1
#define MCI_STATUS_POSITION 2
#define MCI_STATUS_MODE     4
#define MCI_DGV_STATUS_HWND 0x4001
#define MM_MCINOTIFY        0x3B9
#define MCI_NOTIFY_SUCCESSFUL 1
#define MCIERR_FILE_NOT_FOUND 275
#define MCIERR_INVALID_DEVICE_ID 257

#define DRIVER_ID   1      /* the "avivideo" device itself */
#define MOVIE_ID    2      /* the movie open on it (one at a time, as the game uses it) */
#define MOVIE_HWND  0x0000BEE1u  /* the movie's "window": the game only moves it */
#define AUDIO_LEAD  0.30   /* seconds of sound queued ahead of the clock */

static int g_trace;
#define TRACE(...) do { if (g_trace) fprintf(stderr, __VA_ARGS__); } while (0)

/* ================= Cinepak ================= */
typedef struct { uint16_t px[4]; } cb_entry;        /* a 2x2 block, RGB565, top row then bottom */
typedef struct { cb_entry v4[256], v1[256]; } strip_cb;
#define MAX_STRIPS 32
typedef struct {
    int w, h;
    uint16_t *frame;                                 /* RGB565, kept between frames (inter frames) */
    strip_cb cb[MAX_STRIPS];
} cvid;

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be24(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static inline uint16_t yuv565(int y, int u, int v) {      /* Cinepak's own colour space */
    int r = y + 2 * v, g = y - (u >> 1) - v, b = y + 2 * u;
    r = r < 0 ? 0 : r > 255 ? 255 : r, g = g < 0 ? 0 : g > 255 ? 255 : g, b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

static void cvid_codebook(cb_entry *cb, int id, const uint8_t *d, const uint8_t *end) {
    int n = (id & 0x04) ? 4 : 6;                    /* 4: grey (Y only) */
    uint32_t flag = 0, mask = 0;
    for (int i = 0; i < 256; i++) {
        if ((id & 0x01) && !(mask >>= 1)) {         /* a selective update: a bit per entry */
            if (d + 4 > end) return;
            flag = be32(d), d += 4, mask = 0x80000000u;
        }
        if (!(id & 0x01) || (flag & mask)) {
            if (d + n > end) return;
            int u = n == 6 ? (int8_t)d[4] : 0, v = n == 6 ? (int8_t)d[5] : 0;
            for (int k = 0; k < 4; k++) cb[i].px[k] = yuv565(d[k], u, v);
            d += n;
        }
    }
}

static void cvid_vectors(cvid *c, strip_cb *cb, int id, int x1, int y1, int x2, int y2,
                         const uint8_t *d, const uint8_t *end) {
    uint32_t flag = 0, mask = 0;
    for (int y = y1; y < y2; y += 4) {
        for (int x = x1; x < x2; x += 4) {
            if ((id & 0x01) && !(mask >>= 1)) {     /* inter: a bit per block, set = coded */
                if (d + 4 > end) return;
                flag = be32(d), d += 4, mask = 0x80000000u;
            }
            if ((id & 0x01) && !(flag & mask)) continue;
            if (!(id & 0x02) && !(mask >>= 1)) {    /* a bit per coded block: set = v4, clear = v1 */
                if (d + 4 > end) return;
                flag = be32(d), d += 4, mask = 0x80000000u;
            }
            uint16_t blk[16];
            if ((id & 0x02) || !(flag & mask)) {    /* v1: one 2x2 entry, each pixel of it 2x2 */
                if (d + 1 > end) return;
                const cb_entry *e = &cb->v1[*d++];
                for (int py = 0; py < 4; py++)
                    for (int px = 0; px < 4; px++) blk[py * 4 + px] = e->px[(py >> 1) * 2 + (px >> 1)];
            } else {                                /* v4: four 2x2 entries */
                if (d + 4 > end) return;
                for (int q = 0; q < 4; q++) {
                    const cb_entry *e = &cb->v4[d[q]];
                    int bx = (q & 1) * 2, by = (q >> 1) * 2;
                    blk[by * 4 + bx] = e->px[0], blk[by * 4 + bx + 1] = e->px[1];
                    blk[(by + 1) * 4 + bx] = e->px[2], blk[(by + 1) * 4 + bx + 1] = e->px[3];
                }
                d += 4;
            }
            for (int py = 0; py < 4 && y + py < c->h; py++)
                for (int px = 0; px < 4 && x + px < c->w; px++)
                    c->frame[(size_t)(y + py) * c->w + x + px] = blk[py * 4 + px];
        }
    }
}

/* One frame into c->frame. Returns 0 on data it cannot read. */
static int cvid_decode(cvid *c, const uint8_t *d, size_t n) {
    if (n < 10) return 0;
    const uint8_t *end = d + n;
    int flags = d[0], strips = (int)be16(d + 8);
    if (strips > MAX_STRIPS) strips = MAX_STRIPS;
    d += 10;
    int y0 = 0;
    for (int i = 0; i < strips; i++) {
        if (d + 12 > end) return 0;
        uint32_t size = be24(d + 1);
        int y2 = y0 + (int)be16(d + 8);
        if (size < 12 || d + size > end) size = (uint32_t)(end - d);
        if (i > 0 && !(flags & 0x01)) c->cb[i] = c->cb[i - 1];   /* the codebooks carry on from the strip before */
        const uint8_t *s = d + 12, *se = d + size;
        while (s + 4 <= se) {
            int id = s[0];
            uint32_t cs = be24(s + 1);
            if (cs < 4 || s + cs > se) cs = (uint32_t)(se - s);
            const uint8_t *cd = s + 4, *ce = s + cs;
            switch (id) {
            case 0x20: case 0x21: case 0x24: case 0x25: cvid_codebook(c->cb[i].v4, id, cd, ce); break;
            case 0x22: case 0x23: case 0x26: case 0x27: cvid_codebook(c->cb[i].v1, id, cd, ce); break;
            case 0x30: case 0x31: case 0x32: cvid_vectors(c, &c->cb[i], id, 0, y0, c->w, y2, cd, ce); break;
            default: break;
            }
            s += cs;
        }
        y0 = y2;
        d += size;
    }
    return 1;
}

/* ================= the movie ================= */
typedef struct { uint32_t off, size; } chunk;
typedef struct {
    FILE *f;
    char name[260];
    int w, h, nframes;
    double fps;
    chunk *video, *audio;
    int nvideo, naudio;
    int rate, channels, bits, block, has_audio;
    cvid dec;
    uint8_t *buf;
    uint32_t buf_cap;
} movie;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int add_chunk(chunk **v, int *n, int *cap, uint32_t off, uint32_t size) {
    if (*n == *cap) {
        int nc = *cap ? *cap * 2 : 256;
        chunk *x = realloc(*v, (size_t)nc * sizeof *x);
        if (!x) return 0;
        *v = x, *cap = nc;
    }
    (*v)[(*n)++] = (chunk){ off, size };
    return 1;
}

static int avi_walk(movie *m, long off, long end, int *kind, int *vcap, int *acap) {
    uint8_t h[12];
    while (off + 8 <= end) {
        if (fseek(m->f, off, SEEK_SET) || fread(h, 1, 12, m->f) < 8) return 0;
        uint32_t sz = rd32(h + 4);
        if (!memcmp(h, "LIST", 4) || !memcmp(h, "RIFF", 4)) {
            if (!avi_walk(m, off + 12, off + 8 + (long)sz, kind, vcap, acap)) return 0;
        } else if (!memcmp(h, "strh", 4)) {
            uint8_t s[56] = { 0 };
            fseek(m->f, off + 8, SEEK_SET);
            if (fread(s, 1, sz < 56 ? sz : 56, m->f) < 36) return 0;
            *kind = !memcmp(s, "vids", 4) ? 1 : !memcmp(s, "auds", 4) ? 2 : 0;
            if (*kind == 1 && rd32(s + 20)) m->fps = (double)rd32(s + 24) / rd32(s + 20);
        } else if (!memcmp(h, "strf", 4)) {
            uint8_t s[40] = { 0 };
            fseek(m->f, off + 8, SEEK_SET);
            if (fread(s, 1, sz < 40 ? sz : 40, m->f) < 16) return 0;
            if (*kind == 1) m->w = (int)rd32(s + 4), m->h = abs((int)rd32(s + 8));
            if (*kind == 2 && (s[0] | s[1] << 8) == 1) {                 /* WAVE_FORMAT_PCM */
                m->channels = s[2] | s[3] << 8, m->rate = (int)rd32(s + 4);
                m->block = s[12] | s[13] << 8, m->bits = s[14] | s[15] << 8;
                m->has_audio = (m->bits == 8 || m->bits == 16) && m->channels >= 1 && m->channels <= 2 && m->rate > 0;
            }
        } else if (h[2] == 'd' && (h[3] == 'c' || h[3] == 'b')) {
            if (!add_chunk(&m->video, &m->nvideo, vcap, (uint32_t)off + 8, sz)) return 0;
        } else if (h[2] == 'w' && h[3] == 'b') {
            if (!add_chunk(&m->audio, &m->naudio, acap, (uint32_t)off + 8, sz)) return 0;
        }
        off += 8 + (long)sz + (sz & 1);
    }
    return 1;
}

static void movie_free(movie *m) {
    if (!m) return;
    if (m->f) fclose(m->f);
    free(m->video), free(m->audio), free(m->dec.frame), free(m->buf);
    free(m);
}

static movie *movie_open(const char *path, const char *name) {
    movie *m = calloc(1, sizeof *m);
    uint8_t h[12];
    if (!m) return NULL;
    snprintf(m->name, sizeof m->name, "%s", name);
    m->f = fopen(path, "rb");
    if (!m->f || fread(h, 1, 12, m->f) < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "AVI ", 4)) { movie_free(m); return NULL; }
    fseek(m->f, 0, SEEK_END);
    long end = ftell(m->f);
    int kind = 0, vcap = 0, acap = 0;
    if (!avi_walk(m, 12, end, &kind, &vcap, &acap) || m->w <= 0 || m->h <= 0 || m->w > 1024 || m->h > 1024) { movie_free(m); return NULL; }
    if (m->fps <= 0) m->fps = 10;
    if (!m->block) m->has_audio = 0;
    m->nframes = m->nvideo;
    m->dec.w = m->w, m->dec.h = m->h;
    m->dec.frame = calloc((size_t)m->w * (size_t)m->h, 2);
    if (!m->dec.frame) { movie_free(m); return NULL; }
    return m;
}

static const uint8_t *read_chunk(movie *m, chunk c) {
    if (c.size > m->buf_cap) {
        free(m->buf);
        m->buf = malloc(c.size);
        m->buf_cap = m->buf ? c.size : 0;
        if (!m->buf) return NULL;
    }
    fseek(m->f, (long)c.off, SEEK_SET);
    return fread(m->buf, 1, c.size, m->f) == c.size ? m->buf : NULL;
}

#ifdef RE1_CVID_TEST
int main(int argc, char **argv) {
    if (argc < 4) return 2;
    movie *m = movie_open(argv[1], argv[1]);
    if (!m) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    int want = atoi(argv[2]);
    printf("%dx%d %.2f fps, %d frames; sound %d Hz %d ch %d bit\n", m->w, m->h, m->fps, m->nframes, m->rate, m->channels, m->bits);
    for (int i = 0; i <= want && i < m->nframes; i++) {
        const uint8_t *d = read_chunk(m, m->video[i]);
        if (!d || !cvid_decode(&m->dec, d, m->video[i].size)) printf("frame %d: not decoded\n", i);
    }
    FILE *o = fopen(argv[3], "wb");
    fprintf(o, "P6\n%d %d\n255\n", m->w, m->h);
    for (int i = 0; i < m->w * m->h; i++) {
        uint16_t v = m->dec.frame[i];
        uint8_t rgb[3] = { (uint8_t)((v >> 11) << 3), (uint8_t)(((v >> 5) & 63) << 2), (uint8_t)((v & 31) << 3) };
        fwrite(rgb, 1, 3, o);
    }
    fclose(o);
    movie_free(m);
    return 0;
}
#else
/* ================= the picture, over the game's screen ================= */
static pthread_mutex_t g_pic_lock = PTHREAD_MUTEX_INITIALIZER;
static uint16_t *g_pic;
static int g_pic_w, g_pic_h, g_pic_on;
static surf_t *g_primary;
static uint8_t *g_comp;
static size_t g_comp_size;

static void picture_set(const uint16_t *px, int w, int h) {
    pthread_mutex_lock(&g_pic_lock);
    if (w != g_pic_w || h != g_pic_h || !g_pic) {
        free(g_pic);
        g_pic = malloc((size_t)w * (size_t)h * 2);
        g_pic_w = g_pic ? w : 0, g_pic_h = g_pic ? h : 0;
    }
    if (g_pic) memcpy(g_pic, px, (size_t)w * (size_t)h * 2), g_pic_on = 1;
    pthread_mutex_unlock(&g_pic_lock);
}
static void picture_off(void) {
    pthread_mutex_lock(&g_pic_lock);
    g_pic_on = 0;
    pthread_mutex_unlock(&g_pic_lock);
}
/* The presenter's frame: the primary with the movie over it, fitted to it (the game moves the
 * movie's window over its whole picture). */
static const uint8_t *frame_hook(surf_t *primary) {
    g_primary = primary;
    if (!g_pic_on || primary->bpp != 16) return NULL;
    pthread_mutex_lock(&g_pic_lock);
    const uint8_t *out = NULL;
    size_t size = (size_t)primary->pitch * (size_t)primary->h;
    if (g_pic_on && g_pic && size) {
        if (g_comp_size < size) { free(g_comp); g_comp = malloc(size); g_comp_size = g_comp ? size : 0; }
        if (g_comp) {
            memset(g_comp, 0, size);
            int aw = primary->w, ah = primary->h;
            int dw = aw, dh = (int)((long)g_pic_h * aw / g_pic_w);
            if (dh > ah) dh = ah, dw = (int)((long)g_pic_w * ah / g_pic_h);
            int dx = (aw - dw) / 2, dy = (ah - dh) / 2;
            for (int y = 0; y < dh; y++) {
                const uint16_t *src = g_pic + (size_t)(y * g_pic_h / dh) * g_pic_w;
                uint16_t *d = (uint16_t *)(g_comp + (size_t)(dy + y) * primary->pitch) + dx;
                for (int x = 0; x < dw; x++) d[x] = src[x * g_pic_w / dw];
            }
            out = g_comp;
        }
    }
    pthread_mutex_unlock(&g_pic_lock);
    return out;
}

/* ================= playback ================= */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;   /* g_movie, g_player */
static movie *g_movie;
static pthread_t g_player;
static int g_playing;
static volatile int g_stop;
static uint32_t g_notify_hwnd;                     /* 0: no notify asked */
static int g_from, g_to;                           /* frames */
static volatile int g_pos;                         /* the frame shown */

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void push_audio(movie *m, int stream, chunk c) {
    const uint8_t *d = read_chunk(m, c);
    if (!d || stream < 0) return;
    int frames = (int)(c.size / (uint32_t)m->block);
    if (frames <= 0) return;
    static int16_t *pcm;
    static int pcm_cap;
    int n = frames * m->channels;
    if (n > pcm_cap) { free(pcm); pcm = malloc((size_t)n * 2); pcm_cap = pcm ? n : 0; if (!pcm) return; }
    if (m->bits == 8) for (int i = 0; i < n; i++) pcm[i] = (int16_t)((d[i] - 128) << 8);
    else memcpy(pcm, d, (size_t)n * 2);
    hle_audio_stream_push(stream, pcm, frames);
}

static void *player(void *arg) {
    movie *m = arg;
    int from = g_from, to = g_to;
    if (to <= 0 || to > m->nframes) to = m->nframes;
    if (from < 0 || from >= to) from = 0;
    /* Inter frames build on the ones before: decode from the first up to the start. */
    for (int i = 0; i < from; i++) {
        const uint8_t *d = read_chunk(m, m->video[i]);
        if (d) cvid_decode(&m->dec, d, m->video[i].size);
    }
    int stream = m->has_audio ? hle_audio_stream_open(m->rate, m->channels) : -1;
    /* the sound chunks go with the frames, one each (the files here interleave them so) */
    int next_audio = m->naudio == m->nvideo ? from : 0;
    double per_frame_audio = m->naudio ? (double)m->nframes / m->naudio : 1;
    double t0 = now_s();
    int next = from, errs = 0;
    while (!g_stop) {
        double t = now_s() - t0;
        double audio_until = t + AUDIO_LEAD;
        while (stream >= 0 && next_audio < m->naudio && (next_audio * per_frame_audio - from) / m->fps < audio_until)
            push_audio(m, stream, m->audio[next_audio++]);
        int due = from + (int)(t * m->fps);
        if (due >= to) due = to - 1;
        int shown = 0;
        while (next <= due) {
            const uint8_t *d = read_chunk(m, m->video[next]);
            if (!d || !cvid_decode(&m->dec, d, m->video[next].size)) { if (errs++ < 5) fprintf(stderr, "[movie] %s frame %d: not decoded\n", m->name, next); }
            next++, shown = 1;
        }
        if (shown) {
            picture_set(m->dec.frame, m->w, m->h);
            g_pos = next - 1;
            mach_enter();
            if (g_primary) hle_dd_mark(g_primary);
            mach_leave();
        }
        if (t >= (double)(to - from) / m->fps) break;
        usleep(5000);
    }
    if (stream >= 0) {
        /* let the queued sound finish, unless stopped */
        for (int i = 0; i < 100 && !g_stop && hle_audio_stream_queued(stream) > 0; i++) usleep(5000);
        hle_audio_stream_close(stream);
    }
    if (!g_stop) {
        TRACE("[movie] %s: done\n", m->name);
        mach_enter();
        if (g_notify_hwnd) hle_post_message(g_notify_hwnd, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, MOVIE_ID);
        mach_leave();
    }
    return NULL;
}

/* Inside a shim (the machine held): stop the player thread, if any. */
static void stop_player(void) {
    pthread_mutex_lock(&g_lock);
    int was = g_playing;
    g_playing = 0;
    pthread_mutex_unlock(&g_lock);
    if (!was) return;
    g_stop = 1;
    hle_block_begin();                              /* it may be waiting for the machine */
    pthread_join(g_player, NULL);
    hle_block_end();
    g_stop = 0;
}

static void close_movie(void) {
    stop_player();
    picture_off();
    if (g_primary) hle_dd_mark(g_primary);
    movie_free(g_movie);
    g_movie = NULL;
}

/* mciSendCommandA(device, msg, flags, params) */
static void s_mciSendCommandA(void) {
    uint32_t dev = A32(0), msg = A32(1), flags = A32(2), p = A32(3);
    uint32_t rc = 0;
    switch (msg) {
    case MCI_OPEN:
        if (flags & MCI_OPEN_ELEMENT) {
            const char *name = p && MEM32(p + 12) ? (const char *)hle_ptr(MEM32(p + 12)) : "";
            char host[1100];
            close_movie();
            if (!hle_host_path(name, host, sizeof host)) { fprintf(stderr, "[movie] %s: not found\n", name); rc = MCIERR_FILE_NOT_FOUND; break; }
            g_movie = movie_open(host, name);
            if (!g_movie) { fprintf(stderr, "[movie] %s: not an AVI this plays\n", name); rc = MCIERR_FILE_NOT_FOUND; break; }
            fprintf(stderr, "[movie] %s: %dx%d, %.1f fps, %d frames, %s\n", name, g_movie->w, g_movie->h, g_movie->fps,
                    g_movie->nframes, g_movie->has_audio ? "sound" : "no sound");
            g_pos = 0;                              /* a new movie plays from its start */
            if (p) MEM32(p + 4) = MOVIE_ID;
        } else {
            TRACE("[movie] open the device %s\n", p && MEM32(p + 8) ? (const char *)hle_ptr(MEM32(p + 8)) : "-");
            if (p) MEM32(p + 4) = DRIVER_ID;
        }
        break;
    case MCI_CLOSE:
        TRACE("[movie] close %u\n", dev);
        if (dev == MOVIE_ID) close_movie();
        break;
    case MCI_STOP:
    case MCI_PAUSE:
        if (dev == MOVIE_ID) stop_player();
        break;
    case MCI_PLAY:
        if (dev != MOVIE_ID || !g_movie) { rc = MCIERR_INVALID_DEVICE_ID; break; }
        stop_player();
        g_notify_hwnd = (flags & MCI_NOTIFY) && p ? MEM32(p) : 0;
        g_from = (flags & MCI_FROM) && p ? (int)MEM32(p + 4) : g_pos;
        g_to = (flags & MCI_TO) && p ? (int)MEM32(p + 8) : 0;
        if (g_from >= g_movie->nframes - 1) g_from = 0;
        TRACE("[movie] play %s from %d to %d%s\n", g_movie->name, g_from, g_to, g_notify_hwnd ? ", notify" : "");
        /* the player starts from frame 0 of a fresh decoder */
        memset(g_movie->dec.cb, 0, sizeof g_movie->dec.cb);
        g_stop = 0;
        pthread_mutex_lock(&g_lock);
        g_playing = pthread_create(&g_player, NULL, player, g_movie) == 0;
        pthread_mutex_unlock(&g_lock);
        if (!g_playing) rc = 1;
        break;
    case MCI_STATUS:
        if (p && (flags & MCI_STATUS_ITEM)) {
            uint32_t item = MEM32(p + 8), v = 0;
            if (item == MCI_DGV_STATUS_HWND) v = MOVIE_HWND;
            else if (item == MCI_STATUS_LENGTH) v = g_movie ? (uint32_t)g_movie->nframes : 0;
            else if (item == MCI_STATUS_POSITION) v = (uint32_t)g_pos;
            else if (item == MCI_STATUS_MODE) v = g_playing ? 526 /* MCI_MODE_PLAY */ : 525 /* MCI_MODE_STOP */;
            MEM32(p + 4) = v;
            TRACE("[movie] status %#x -> %u\n", item, v);
        }
        break;
    default:
        TRACE("[movie] command %#x flags %#x: ignored\n", msg, flags);
        break;
    }
    RET(rc, 4);
}

static void s_mciGetDeviceIDA(void) { RET(DRIVER_ID, 1); }

const win32hle_shim re1_movie_shims[] = {
    { "mciSendCommandA", s_mciSendCommandA },
    { "mciGetDeviceIDA", s_mciGetDeviceIDA },
    { NULL, NULL },
};

/* A movie's picture is over the game's (re1_gles.c then shows frames from memory). */
int re1_movie_showing(void) { return g_pic_on; }

void re1_movie_init(void) {
    g_trace = getenv("RE1_MOVIETRACE") != NULL;
    hle_dd_frame_hook = frame_hook;
}
#endif
