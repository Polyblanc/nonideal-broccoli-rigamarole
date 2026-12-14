// Ghost Pianist - press any key, the next note of the song plays.
//
// MIDI in from your keyboard -> this chip -> MIDI out to a synth/sound module
// (or back into the keyboard's MIDI IN with "Local Control" OFF).
//
// Switches (each one connects its pin to GND when ON):
//   SW_TRIGGER  SW_NEAR   mode
//   off         off       2  Gate:    note lasts as long as you hold the key (default)
//   ON          off       1  Trigger: note plays its full written length
//   off         ON        3  Near:    gate, but the key must be within half an
//                                     octave of the real note or nothing plays
//   ON          ON        4  (bonus)  trigger + near
// RESTART button (to GND): back to the first note of the song.
//
// To change the song, run the `ghost-song` converter (see README) to rewrite
// song_data.h, then upload this sketch again.

// Optional settings (uncomment to change; defaults are in ghost_core.h):
// #define GHOST_CHORD_WINDOW_MS 40   // ms in which a hand smack counts as one chord
// #define GHOST_NEAR_SEMITONES 6     // how close "near" is
// #define GHOST_LOOP_SONG 1          // start over when the song ends
// #define GHOST_OUT_CHANNEL 0        // 0 = same channel as your keyboard
// #define GHOST_FIXED_VELOCITY 0     // 0 = use how hard you hit

#if defined(MEGATINYCORE) && !defined(PIN_PA4) && !defined(GHOST_MAX_VOICES)
#define GHOST_MAX_VOICES 8  // 8-pin ATtinys have very little RAM
#endif

#include "ghost_core.h"
#include "song_data.h"

// ---------------- pins ----------------
#if defined(MEGATINYCORE)
  // ATtiny tinyAVR 0/1/2-series with the megaTinyCore board package.
  #define MIDI_PORT Serial
  #if defined(PIN_PA4)
    // 14/20/24-pin parts, e.g. ATtiny1614 / ATtiny3224:
    // MIDI RX = PB3 (pin 6), MIDI TX = PB2 (pin 7)
    const uint8_t PIN_SW_TRIGGER = PIN_PA4;  // pin 2
    const uint8_t PIN_SW_NEAR    = PIN_PA5;  // pin 3
    const uint8_t PIN_RESTART    = PIN_PA6;  // pin 4
  #else
    // 8-pin parts, e.g. ATtiny412: MIDI RX = PA7 (pin 3), MIDI TX = PA6 (pin 2)
    const uint8_t PIN_SW_TRIGGER = PIN_PA1;  // pin 4
    const uint8_t PIN_SW_NEAR    = PIN_PA2;  // pin 5
    const uint8_t PIN_RESTART    = PIN_PA3;  // pin 7
  #endif
#elif defined(ARDUINO_ARCH_RP2040)
  // RP2040 boards (Pico, XIAO RP2040, RP2040-Zero). Serial1: TX = GP0, RX = GP1
  #define MIDI_PORT Serial1
  const uint8_t PIN_SW_TRIGGER = 2;  // GP2
  const uint8_t PIN_SW_NEAR    = 3;  // GP3
  const uint8_t PIN_RESTART    = 4;  // GP4
#else
  // Uno / Nano / Pro Mini: RX = D0, TX = D1 (unplug MIDI while uploading!)
  #define MIDI_PORT Serial
  const uint8_t PIN_SW_TRIGGER = 2;
  const uint8_t PIN_SW_NEAR    = 3;
  const uint8_t PIN_RESTART    = 4;
#endif
// ---------------------------------------

static void midiSend(uint8_t b) { MIDI_PORT.write(b); }

static uint8_t readMode() {
  uint8_t m = 0;
  if (digitalRead(PIN_SW_TRIGGER) == LOW) m |= GHOST_MODE_TRIGGER;
  if (digitalRead(PIN_SW_NEAR) == LOW) m |= GHOST_MODE_NEAR;
  return m;
}

void setup() {
  pinMode(PIN_SW_TRIGGER, INPUT_PULLUP);
  pinMode(PIN_SW_NEAR, INPUT_PULLUP);
  pinMode(PIN_RESTART, INPUT_PULLUP);
  MIDI_PORT.begin(31250);
  ghostBegin(GHOST_SONG, midiSend, readMode());
}

void loop() {
  uint32_t now = millis();

  while (MIDI_PORT.available() > 0) ghostInputByte((uint8_t)MIDI_PORT.read(), now);
  ghostTick(now);

  // Switches and restart button, checked every 20 ms (also acts as debounce).
  static uint32_t lastCheck = 0;
  static bool restartWasDown = false;
  if (now - lastCheck >= 20) {
    lastCheck = now;
    ghostSetMode(readMode());
    bool down = digitalRead(PIN_RESTART) == LOW;
    if (down && !restartWasDown) ghostRestart();
    restartWasDown = down;
  }
}
