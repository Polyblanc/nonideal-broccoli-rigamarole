/*
 * inmp441.h - a bit-level model of the INMP441 I2S MEMS microphone.
 *
 * The real chip has no CPU and no "system clock". Everything it does is
 * driven by the two clock wires the HOST gives it:
 *
 *   SCK  serial clock (the host makes it; 64 SCK cycles per stereo frame)
 *   WS   word select  (the host makes it; low = left slot, high = right slot)
 *
 * and it answers on one wire:
 *
 *   SD   serial data  (24-bit two's complement, MSB first, or high impedance)
 *
 * A fourth pin, L/R, is tied to GND or VDD on the board and decides which
 * half of the frame this microphone talks in. That is how two mics share
 * one SD wire: one is L/R=0 (left), the other L/R=1 (right), and each lets
 * go of the wire (high impedance) while the other one talks.
 *
 * So the model is just two functions: "here is a rising SCK edge" and
 * "here is a falling SCK edge". Call them in the order the edges happen.
 */
#ifndef INMP441_H
#define INMP441_H

#include <stdint.h>

/* What the SD pin is doing. HIZ = not driving (the board's 100k pull-down
 * resistor then makes the wire read as 0). */
typedef enum { SD_LOW = 0, SD_HIGH = 1, SD_HIZ = 2 } sd_level_t;

/* Where the sound comes from. Called once per frame, at the start of this
 * mic's slot. Return a 24-bit signed sample (-8388608 .. 8388607). */
typedef int32_t (*inmp441_source_fn)(void *ctx);

typedef struct {
    /* fixed settings */
    int lr;                  /* L/R pin: 0 = talk when WS low, 1 = when WS high */
    uint32_t startup_sck;    /* SCK cycles of zeros after power-up */
    inmp441_source_fn source;
    void *source_ctx;

    /* the state machine's memory (these are the "flip-flops") */
    int ws_seen;             /* WS as sampled on the last rising edge    */
    int ws_prev;             /* WS as it was one rising edge before that */
    int driving;             /* 1 = we own SD in this slot               */
    int bit;                 /* bit number inside the 32-bit slot, 0..31 */
    uint32_t shift;          /* the 24-bit word being sent, MSB first    */
    uint32_t sck_count;      /* how many SCK cycles since power-up       */
} inmp441_t;

void inmp441_init(inmp441_t *m, int lr, uint32_t startup_sck,
                  inmp441_source_fn source, void *source_ctx);

/* Rising SCK edge: the mic LOOKS at WS (the host reads SD at this moment too). */
void inmp441_sck_rising(inmp441_t *m, int ws);

/* Falling SCK edge: the mic CHANGES SD. Returns the new SD level. */
sd_level_t inmp441_sck_falling(inmp441_t *m);

/* Turn a sound pressure level into a sample amplitude (peak of a sine).
 * Datasheet: sensitivity is -26 dBFS at 94 dB SPL, so dBFS = SPL - 120. */
double inmp441_spl_to_peak(double db_spl);

#endif
