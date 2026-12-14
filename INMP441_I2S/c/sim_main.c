/*
 * sim_main.c - a host (the "ESP32 side") plus two INMP441 models on one
 * SD wire, all simulated edge by edge on your PC. No hardware needed.
 *
 *   gcc -O2 -o sim sim_main.c inmp441.c -lm && ./sim
 *
 * It prints a timing diagram of the first frame, checks that every sample
 * came through bit-exact, and writes received.wav so you can listen.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "inmp441.h"
#include "sound_data.h"   /* made by: inmp441-sound  (SOUND_RATE, SOUND_LEN, sound_data[]) */

#define STARTUP_FRAMES 4  /* the real chip needs ~85 ms; kept short here */

/* ---- sample source: walk through the table, once per call ---- */
typedef struct { uint32_t pos; } table_player_t;

static int32_t play_table(void *ctx)
{
    table_player_t *p = ctx;
    int32_t s = p->pos < SOUND_LEN ? sound_data[p->pos] : 0;
    p->pos++;
    return s;
}

/* ---- the host side of I2S: makes SCK and WS, reads SD ---- */
typedef struct {
    int cnt;          /* 0..63 position in the frame, changes on falling edge */
    int ws;
    uint32_t sh;      /* bits being collected */
    int32_t left, right;
    int frame_done;
} host_t;

static void host_falling(host_t *h)
{
    h->cnt = (h->cnt + 1) & 63;
    h->ws = h->cnt >= 32;          /* first 32 SCK: left, next 32: right */
}

static void host_rising(host_t *h, int sd)
{
    int idx = h->cnt & 31;         /* position inside the slot */
    h->frame_done = 0;
    if (idx >= 1 && idx <= 24) {   /* bit at idx 0 is the previous slot's tail */
        h->sh = (h->sh << 1) | (uint32_t)sd;
        if (idx == 24) {
            int32_t v = (int32_t)(h->sh << 8) >> 8;   /* sign-extend 24 -> 32 */
            if (h->cnt < 32) h->left = v;
            else { h->right = v; h->frame_done = 1; }
            h->sh = 0;
        }
    }
}

static void write_wav(const char *path, const int32_t *x, uint32_t n, uint32_t rate)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    uint32_t data = n * 2, riff = 36 + data, fmt = 16, br = rate * 2;
    uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f);
    fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { int16_t s = (int16_t)(x[i] >> 8); fwrite(&s, 2, 1, f); }
    fclose(f);
}

int main(void)
{
    table_player_t pl = {0}, pr = {0};
    inmp441_t micL, micR;
    inmp441_init(&micL, 0, STARTUP_FRAMES * 64, play_table, &pl);
    inmp441_init(&micR, 1, STARTUP_FRAMES * 64, play_table, &pr);

    host_t h = { .cnt = 63, .ws = 1 };
    int sd = 0;
    uint32_t total_frames = SOUND_LEN + STARTUP_FRAMES + 2, got = 0, errors = 0;
    int32_t *rx = calloc(SOUND_LEN, sizeof *rx);

    char row_sck[200] = "", row_ws[200] = "", row_sd[200] = "";
    int show_from = STARTUP_FRAMES * 64, show_n = 40;

    for (uint32_t cyc = 0; cyc < total_frames * 64; cyc++) {
        /* ---- falling edge: everybody changes their outputs ---- */
        host_falling(&h);
        sd_level_t a = inmp441_sck_falling(&micL);
        sd_level_t b = inmp441_sck_falling(&micR);
        if (a != SD_HIZ && b != SD_HIZ) { printf("BUS FIGHT at cycle %u\n", cyc); errors++; }
        sd_level_t bus = a != SD_HIZ ? a : b;
        sd = (bus == SD_HIGH);              /* HIZ reads as 0: the pull-down */

        if ((int)cyc >= show_from && (int)cyc < show_from + show_n) {
            strcat(row_sck, "_/"); strcat(row_ws, h.ws ? "‾‾" : "__");
            strcat(row_sd, bus == SD_HIZ ? "z " : (sd ? "1 " : "0 "));
        }

        /* ---- rising edge: everybody reads their inputs ---- */
        host_rising(&h, sd);
        inmp441_sck_rising(&micL, h.ws);
        inmp441_sck_rising(&micR, h.ws);

        if (h.frame_done && cyc >= (uint32_t)STARTUP_FRAMES * 64 && got < SOUND_LEN) {
            if (h.left != sound_data[got] || h.right != sound_data[got]) {
                if (errors < 10) printf("frame %u: sent %d, got L=%d R=%d\n",
                                        got, sound_data[got], h.left, h.right);
                errors++;
            }
            rx[got++] = h.left;
        }
    }

    printf("First %d SCK cycles after start-up (one char pair per SCK):\n", show_n);
    printf("SCK %s\nWS  %s\nSD  %s\n\n", row_sck, row_ws, row_sd);
    printf("first sample sent: %d = 0x%06X\n", sound_data[0], (unsigned)sound_data[0] & 0xFFFFFF);
    printf("frames checked: %u of %u, errors: %u\n", got, (unsigned)SOUND_LEN, errors);
    write_wav("received.wav", rx, got, SOUND_RATE);
    free(rx);
    return (errors == 0 && got == SOUND_LEN) ? 0 : 1;
}
