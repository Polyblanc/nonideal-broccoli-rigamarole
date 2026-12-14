// ghost_core.h - the brain of the Ghost Pianist.
//
// Every key you press plays the NEXT note(s) of a preloaded song instead of the
// key you actually hit. This file has no Arduino-specific code so it can also be
// tested on a normal computer (see tests/sim.cpp).
//
// Song format (made by the `ghost-song` converter, stored in flash):
//   step := count, then `count` times: pitch, duration_ms_low, duration_ms_high
//   the song ends with a step whose count is 0.
// Notes inside one step start at the same moment (a chord). They are sorted
// highest pitch first, so a single key press plays the top (melody) note.

#pragma once
#include <stdint.h>

#if defined(__AVR__)
#include <avr/pgmspace.h>
#endif
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef pgm_read_byte
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#endif

// ---------------- settings you may change ----------------
// Keys pressed within this many ms of the first key of a chord count as
// "the same smack" and play the remaining chord notes. Extra keys are ignored.
#ifndef GHOST_CHORD_WINDOW_MS
#define GHOST_CHORD_WINDOW_MS 40
#endif
// "Near" mode: the key you hit must be within this many semitones of the real note.
#ifndef GHOST_NEAR_SEMITONES
#define GHOST_NEAR_SEMITONES 6
#endif
// 1 = start again from the top when the song ends, 0 = stay silent at the end.
#ifndef GHOST_LOOP_SONG
#define GHOST_LOOP_SONG 1
#endif
// 0 = play on the channel your keyboard sends on. 1..16 = always use that channel.
#ifndef GHOST_OUT_CHANNEL
#define GHOST_OUT_CHANNEL 0
#endif
// 0 = use how hard you hit the key. 1..127 = always use this velocity.
#ifndef GHOST_FIXED_VELOCITY
#define GHOST_FIXED_VELOCITY 0
#endif
// How many notes can sound at once. Each one costs 9 bytes of RAM.
#ifndef GHOST_MAX_VOICES
#define GHOST_MAX_VOICES 16
#endif
// ----------------------------------------------------------

// Mode bits (set by the two switches)
#define GHOST_MODE_TRIGGER 1  // note plays its written length, ignore key release
#define GHOST_MODE_NEAR    2  // key must be close to the real note

#define GHOST_MAX_CHORD 16    // the converter never makes bigger chords

typedef void (*GhostSendFn)(uint8_t b);

struct GhostVoice {
  uint8_t state;     // 0 = free, else bits below
  uint8_t inKey;     // the key you pressed (channel in low nibble of inCh)
  uint8_t inCh;
  uint8_t outCh;
  uint8_t outPitch;  // the note actually playing
  uint32_t offAt;    // trigger mode: when to stop
};
#define V_SOUNDING 1
#define V_KEY_HELD 2
#define V_TIMED    4

struct GhostState {
  const uint8_t *song;
  GhostSendFn send;
  uint8_t mode;
  // where we are in the song
  uint16_t cur;       // byte offset of the current step
  uint8_t started;    // has the current step been played at all?
  uint16_t used;      // which notes of the current step are already played
  uint32_t openedAt;  // when the current step was first played
  // MIDI input parser
  uint8_t status;     // running status
  uint8_t data[2];
  uint8_t nData;
  uint8_t inSysex;
  GhostVoice voices[GHOST_MAX_VOICES];
};

static GhostState ghost;

static inline uint8_t ghostRd(uint16_t i) { return pgm_read_byte(ghost.song + i); }
static inline uint16_t ghostNextStep(uint16_t step) { return step + 1 + 3 * ghostRd(step); }
static inline bool ghostDue(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

static void ghostSend3(uint8_t a, uint8_t b, uint8_t c) {
  ghost.send(a);
  ghost.send(b);
  ghost.send(c);
}

static void ghostVoiceOff(GhostVoice &v) {
  if (v.state & V_SOUNDING) ghostSend3(0x80 | v.outCh, v.outPitch, 0);
  v.state = 0;
}

static void ghostAllOff() {
  for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) ghostVoiceOff(ghost.voices[i]);
}

// Go back to the first note of the song.
static void ghostRestart() {
  ghostAllOff();
  ghost.cur = 0;
  ghost.started = 0;
  ghost.used = 0;
}

static void ghostBegin(const uint8_t *song, GhostSendFn send, uint8_t mode) {
  ghost.song = song;
  ghost.send = send;
  ghost.mode = mode;
  ghost.status = 0;
  ghost.nData = 0;
  ghost.inSysex = 0;
  for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) ghost.voices[i].state = 0;
  ghostRestart();
}

// Changing mode while notes sound would leave them hanging, so stop them first.
static void ghostSetMode(uint8_t mode) {
  if (mode == ghost.mode) return;
  ghostAllOff();
  ghost.mode = mode;
}

// Pick which note of `step` this key should play. -1 = none.
static int8_t ghostChoose(uint16_t step, uint8_t n, uint16_t used, uint8_t key) {
  int8_t best = -1;
  int16_t bestDist = 1000;
  for (uint8_t i = 0; i < n && i < GHOST_MAX_CHORD; i++) {
    if (used & (1u << i)) continue;
    if (!(ghost.mode & GHOST_MODE_NEAR)) return i;  // highest unplayed note
    int16_t d = (int16_t)ghostRd(step + 1 + 3 * i) - key;
    if (d < 0) d = -d;
    if (d <= GHOST_NEAR_SEMITONES && d < bestDist) {
      best = i;
      bestDist = d;
    }
  }
  return best;
}

static void ghostKeyDown(uint8_t ch, uint8_t key, uint8_t vel, uint32_t now) {
  if (!ghost.song) return;
  uint16_t step = ghost.cur;
  bool fresh = !ghost.started;
  if (ghost.started && !ghostDue(now, ghost.openedAt + GHOST_CHORD_WINDOW_MS + 1)) {
    // still inside the "smack" window: keep filling the current chord
  } else if (ghost.started) {
    step = ghostNextStep(ghost.cur);
    fresh = true;
  }
  uint8_t n = ghostRd(step);
  if (n == 0) {  // end of song
    if (!GHOST_LOOP_SONG || step == 0) return;
    step = 0;
    fresh = true;
    n = ghostRd(0);
  }
  int8_t pick = ghostChoose(step, n, fresh ? 0 : ghost.used, key);
  if (pick < 0) return;  // extra key in a smack, or too far away in Near mode

  if (fresh) {
    ghost.cur = step;
    ghost.started = 1;
    ghost.used = 0;
    ghost.openedAt = now;
  }
  ghost.used |= (1u << pick);

  uint16_t p = step + 1 + 3 * pick;
  uint8_t pitch = ghostRd(p);
  uint16_t dur = ghostRd(p + 1) | ((uint16_t)ghostRd(p + 2) << 8);
  uint8_t outCh = GHOST_OUT_CHANNEL ? (GHOST_OUT_CHANNEL - 1) : ch;
  if (GHOST_FIXED_VELOCITY) vel = GHOST_FIXED_VELOCITY;

  // If this pitch is already sounding, stop it first (no doubled/stuck notes).
  GhostVoice *slot = 0;
  for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) {
    GhostVoice &v = ghost.voices[i];
    if ((v.state & V_SOUNDING) && v.outCh == outCh && v.outPitch == pitch) ghostVoiceOff(v);
  }
  for (uint8_t i = 0; i < GHOST_MAX_VOICES && !slot; i++)
    if (ghost.voices[i].state == 0) slot = &ghost.voices[i];
  if (!slot) {  // all busy: steal the first one
    slot = &ghost.voices[0];
    ghostVoiceOff(*slot);
  }
  slot->state = V_SOUNDING | V_KEY_HELD;
  slot->inCh = ch;
  slot->inKey = key;
  slot->outCh = outCh;
  slot->outPitch = pitch;
  if (ghost.mode & GHOST_MODE_TRIGGER) {
    slot->state |= V_TIMED;
    slot->offAt = now + (dur ? dur : 1);
  }
  ghostSend3(0x90 | outCh, pitch, vel);
}

static void ghostKeyUp(uint8_t ch, uint8_t key) {
  for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) {
    GhostVoice &v = ghost.voices[i];
    if (!(v.state & V_KEY_HELD) || v.inCh != ch || v.inKey != key) continue;
    if (v.state & V_TIMED) v.state &= ~V_KEY_HELD;  // trigger mode: let it ring
    else ghostVoiceOff(v);                          // gate mode: stop now
  }
}

// Call often (every loop). Ends notes in trigger mode.
static void ghostTick(uint32_t now) {
  for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) {
    GhostVoice &v = ghost.voices[i];
    if ((v.state & V_TIMED) && ghostDue(now, v.offAt)) ghostVoiceOff(v);
  }
}

static void ghostMessage(uint8_t st, uint8_t d1, uint8_t d2, uint8_t len, uint32_t now) {
  uint8_t kind = st & 0xF0, ch = st & 0x0F;
  if (kind == 0x90 && d2 > 0) { ghostKeyDown(ch, d1, d2, now); return; }
  if (kind == 0x80 || kind == 0x90) { ghostKeyUp(ch, d1); return; }
  if (kind == 0xA0) return;  // poly aftertouch names the wrong key; drop it
  // Everything else (sustain pedal, pitch bend, program change...) passes through.
  ghost.send(st);
  if (len > 0) ghost.send(d1);
  if (len > 1) ghost.send(d2);
  if (kind == 0xB0 && (d1 == 120 || d1 == 123)) {  // all sound / all notes off
    for (uint8_t i = 0; i < GHOST_MAX_VOICES; i++) ghost.voices[i].state = 0;
  }
}

static uint8_t ghostDataLen(uint8_t st) {
  uint8_t k = st & 0xF0;
  if (k == 0xC0 || k == 0xD0) return 1;
  if (k >= 0x80 && k < 0xF0) return 2;
  if (st == 0xF1 || st == 0xF3) return 1;
  if (st == 0xF2) return 2;
  return 0;
}

// Feed every byte that arrives from the keyboard into this.
static void ghostInputByte(uint8_t b, uint32_t now) {
  if (b >= 0xF8) { ghost.send(b); return; }  // clock etc: pass straight on
  if (b == 0xF0) { ghost.inSysex = 1; ghost.status = 0; ghost.send(b); return; }
  if (ghost.inSysex) {
    if (b < 0x80) { ghost.send(b); return; }
    ghost.inSysex = 0;
    if (b == 0xF7) { ghost.send(b); return; }
    ghost.send(0xF7);  // sysex cut short by another status: close it
  }
  if (b & 0x80) {
    ghost.nData = 0;
    uint8_t len = ghostDataLen(b);
    if (b >= 0xF0) {
      ghost.status = 0;  // system common cancels running status
      if (len == 0) { if (b != 0xF7) ghost.send(b); return; }
    }
    ghost.status = b;
    return;
  }
  if (!ghost.status) return;  // stray data byte
  uint8_t len = ghostDataLen(ghost.status);
  ghost.data[ghost.nData++] = b;
  if (ghost.nData < len) return;
  ghost.nData = 0;
  ghostMessage(ghost.status, ghost.data[0], len > 1 ? ghost.data[1] : 0, len, now);
  if (ghost.status >= 0xF0) ghost.status = 0;
}
