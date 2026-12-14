/*
 * inmp441.c - the microphone's state machine.
 *
 * I2S timing in one picture (L/R = 0, so this mic talks while WS is low):
 *
 *   SCK  _|‾|_|‾|_|‾|_|‾|_|‾|_ ... _|‾|_|‾|_|‾|_
 *   WS   ‾‾‾\___________________ ... ________/‾‾‾‾‾
 *   SD   ----X  ?  X MSB X b22 X ... X b0 X  Z  ...  Z (other mic's turn)
 *            ^     ^
 *            |     the MSB comes out ONE SCK after WS changed.
 *            the host changes WS on a falling edge.
 *
 * Rule of thumb: everybody CHANGES a wire on the falling edge and READS a
 * wire on the rising edge. Then a wire is never read while it is moving.
 *
 * The states, for one 32-SCK slot:
 *   bit 0      : MSB  (bit 23 of the sample)
 *   bit 1..23  : the remaining bits, down to the LSB
 *   bit 24..31 : SD released (high impedance); the pull-down makes it 0
 * and in the other slot SD is released the whole time.
 */
#include "inmp441.h"
#include <math.h>

void inmp441_init(inmp441_t *m, int lr, uint32_t startup_sck,
                  inmp441_source_fn source, void *source_ctx)
{
    m->lr = lr ? 1 : 0;
    m->startup_sck = startup_sck;
    m->source = source;
    m->source_ctx = source_ctx;
    m->ws_seen = 1;   /* pretend the previous slot was "right", so the */
    m->ws_prev = 1;   /* host's first WS-low starts a left slot.        */
    m->driving = 0;
    m->bit = 31;
    m->shift = 0;
    m->sck_count = 0;
}

void inmp441_sck_rising(inmp441_t *m, int ws)
{
    m->ws_prev = m->ws_seen;
    m->ws_seen = ws ? 1 : 0;
    m->sck_count++;
}

static int32_t clamp24(int32_t s)
{
    if (s > 8388607) return 8388607;
    if (s < -8388608) return -8388608;
    return s;
}

sd_level_t inmp441_sck_falling(inmp441_t *m)
{
    if (m->ws_seen != m->ws_prev) {
        /* WS changed at the last rising edge: a new slot starts NOW. */
        m->bit = 0;
        m->driving = (m->ws_seen == m->lr);
        if (m->driving) {
            int32_t s = 0;
            if (m->sck_count >= m->startup_sck && m->source)
                s = clamp24(m->source(m->source_ctx));
            m->shift = (uint32_t)s & 0xFFFFFFu;   /* keep 24 bits */
        }
    } else if (m->bit < 31) {
        m->bit++;
    }

    if (!m->driving || m->bit >= 24)
        return SD_HIZ;
    return ((m->shift >> (23 - m->bit)) & 1u) ? SD_HIGH : SD_LOW;
}

double inmp441_spl_to_peak(double db_spl)
{
    double dbfs = db_spl - 120.0;
    return 8388607.0 * pow(10.0, dbfs / 20.0);
}
