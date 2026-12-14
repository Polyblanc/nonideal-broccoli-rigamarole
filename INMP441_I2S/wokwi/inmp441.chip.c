// inmp441.chip.c - INMP441 I2S microphone as a Wokwi custom chip.
//
// It is the same state machine as ../c/inmp441.c, pasted into one file
// because Wokwi builds a custom chip from a single .c file.
// The "sound" is a sine wave whose loudness (dB SPL) and pitch (Hz) you
// set with the sliders on the chip while the simulation runs.
#include "wokwi-api.h"
#include <math.h>
#include <stdlib.h>

typedef struct {
  pin_t sck, ws, lr, sd;
  uint32_t attr_spl, attr_freq;
  int ws_seen, ws_prev, driving, bit;
  uint32_t shift;
} chip_t;

static void release_sd(chip_t *c) { pin_mode(c->sd, INPUT); }   // high impedance
static void drive_sd(chip_t *c, int v) { pin_mode(c->sd, OUTPUT); pin_write(c->sd, v ? HIGH : LOW); }

static int32_t next_sample(chip_t *c) {
  float spl  = attr_read_float(c->attr_spl);
  float freq = attr_read_float(c->attr_freq);
  float peak = 8388607.0f * powf(10.0f, (spl - 120.0f) / 20.0f);  // -26 dBFS @ 94 dB SPL
  double t   = get_sim_nanos() * 1e-9;                             // seconds of sim time
  float s    = peak * sinf((float)(2.0 * M_PI * fmod(freq * t, 1.0)));
  if (s > 8388607.0f) s = 8388607.0f;                              // overload clips
  if (s < -8388608.0f) s = -8388608.0f;
  return (int32_t)s;
}

static void on_sck(void *user_data, pin_t pin, uint32_t value) {
  chip_t *c = user_data;
  (void)pin;
  if (value == HIGH) {                 // rising edge: read WS
    c->ws_prev = c->ws_seen;
    c->ws_seen = pin_read(c->ws);
    return;
  }
  // falling edge: change SD
  if (c->ws_seen != c->ws_prev) {      // WS changed -> new slot
    c->bit = 0;
    c->driving = (c->ws_seen == (int)pin_read(c->lr));
    if (c->driving) c->shift = (uint32_t)next_sample(c) & 0xFFFFFF;
  } else if (c->bit < 31) {
    c->bit++;
  }
  if (!c->driving || c->bit >= 24) release_sd(c);
  else drive_sd(c, (c->shift >> (23 - c->bit)) & 1);
}

void chip_init(void) {
  chip_t *c = calloc(1, sizeof(chip_t));
  c->sck = pin_init("SCK", INPUT);
  c->ws  = pin_init("WS", INPUT);
  c->lr  = pin_init("LR", INPUT);
  c->sd  = pin_init("SD", INPUT);      // start released
  c->attr_spl  = attr_init_float("spl", 94.0f);
  c->attr_freq = attr_init_float("freq", 1000.0f);
  c->ws_seen = c->ws_prev = 1;
  c->bit = 31;
  const pin_watch_config_t cfg = { .user_data = c, .edge = BOTH, .pin_change = on_sck };
  pin_watch(c->sck, &cfg);
}
