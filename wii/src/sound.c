/* Plays what the game sends to its audio channels.
 *
 * The game decodes and mixes for itself and hands over 44,100 Hz sound. The Wii's output takes
 * 48,000, so each channel's queue is stretched as it is added up, in the interrupt that asks for
 * the next buffer. A queue that is too long is played a hair faster, or the sound would fall
 * behind the notes: the two clocks are never quite the same. */
#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <psprecomp/hle.h>
#include "wii_host.h"

#define SLOTS    10
#define QUEUE    8192u            /* frames; a power of two */
#define LEAD_US  28000u           /* must outlast the longest the game goes without a turn for its sound */
#define PREROLL  768u
#define TARGET   1280u
#define FRAMES   256u             /* a buffer: 5.3 ms */
#define STEP     60211u           /* 44100 / 48000, in 65536ths */
#define FASTER   120u             /* 0.2% */

typedef struct { int16_t pcm[QUEUE * 2]; volatile uint32_t in, out; uint32_t part; int primed; } queue;
static queue *g_q;
static int16_t *g_buf[2];
static int g_which;
static volatile uint32_t g_waiting, g_looks, g_song_dry;
int sound_song;
static volatile uint32_t g_dry, g_full, g_sent;

static void next_buffer(void) {
    int16_t *out = g_buf[g_which ^= 1];
    static int32_t sum[FRAMES * 2];
    memset(sum, 0, sizeof sum);
    for (int s = 0; s < SLOTS; s++) {
        queue *q = &g_q[s];
        uint32_t have = q->in - q->out;
        if (!q->primed) { if (have < PREROLL) continue; q->primed = 1; }
        if (sound_song) { g_waiting += have; g_looks++; }
        const uint32_t step = STEP + (have > TARGET ? FASTER : 0);
        uint32_t at = q->out, part = q->part;
        for (uint32_t i = 0; i < FRAMES; i++) {
            if (have < 2) { q->primed = 0; g_dry++; if (sound_song) g_song_dry++; break; }
            const int16_t *a = &q->pcm[(at & (QUEUE - 1)) * 2], *b = &q->pcm[((at + 1) & (QUEUE - 1)) * 2];
            const int32_t p = (int32_t)(part >> 4);
            sum[i * 2] += a[0] + ((b[0] - a[0]) * p >> 12);
            sum[i * 2 + 1] += a[1] + ((b[1] - a[1]) * p >> 12);
            part += step;
            at += part >> 16; have -= part >> 16; part &= 65535;
        }
        q->out = at; q->part = part;
    }
    for (uint32_t i = 0; i < FRAMES * 2; i++) out[i] = (int16_t)(sum[i] > 32767 ? 32767 : sum[i] < -32768 ? -32768 : sum[i]);
    DCFlushRange(out, FRAMES * 4);
    AUDIO_InitDMA((u32)out, FRAMES * 4);
    AUDIO_StartDMA();
}

/* From the game's threads. The samples are the PSP's: low byte first. */
static void submit(int slot, const int16_t *samples, uint32_t frames, int stereo, uint32_t vl, uint32_t vr) {
    if (slot < 0 || slot >= SLOTS) return;
    queue *q = &g_q[slot];
    uint32_t in = q->in;
    g_sent++;
    if (in - q->out + frames > QUEUE) { g_full++; return; }
    const uint16_t *p = (const uint16_t *)samples;
    for (uint32_t i = 0; i < frames; i++, in++) {
        const int32_t l = (int16_t)__builtin_bswap16(*p++), r = stereo ? (int16_t)__builtin_bswap16(*p++) : l;
        int16_t *o = &q->pcm[(in & (QUEUE - 1)) * 2];
        o[0] = (int16_t)(l * (int32_t)vl >> 15);
        o[1] = (int16_t)(r * (int32_t)vr >> 15);
    }
    __sync_synchronize();
    q->in = in;
}

void sound_start(void) {
    g_q = calloc(SLOTS, sizeof *g_q);
    for (int i = 0; i < 2; i++) { g_buf[i] = memalign(32, FRAMES * 4); if (g_buf[i]) memset(g_buf[i], 0, FRAMES * 4); }
    if (!g_q || !g_buf[0] || !g_buf[1]) { printf("sound: no memory, going on without\n"); return; }
    AUDIO_Init(NULL);
    AUDIO_SetDSPSampleRate(AI_SAMPLERATE_48KHZ);
    AUDIO_RegisterDMACallback(next_buffer);
    psp_audio_set_sink(submit);
    psp_audio_set_lead(LEAD_US);
    next_buffer();
}
void sound_stop(void) { AUDIO_StopDMA(); }
void sound_report(void) { printf("sound: %u blocks, ran dry %u times (%u in songs), too full %u times; %u ms waiting in songs\n",
    (unsigned)g_sent, (unsigned)g_dry, (unsigned)g_song_dry, (unsigned)g_full, (unsigned)(g_looks ? g_waiting / g_looks * 10 / 441 : 0)); }
