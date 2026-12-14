# MIDI_GHOST_PIANIST

A tiny MIDI box (small enough to hide in a MIDI plug) that sits between your
keyboard and the sound. It has a song stored inside. **Whatever key you press, it
plays the next note of the song instead.** You do the timing; it does the notes.

Good for practising rhythm and note lengths before fingering, and as a party trick.

## The modes (two switches)

| Trigger switch | Near switch | Mode | What happens |
|---|---|---|---|
| off | off | **Gate** (default) | Any key plays the next note. It sounds as long as you hold the key. |
| ON | off | **Trigger** | Any key plays the next note at its written length, however long you hold. |
| off | ON | **Near** | Like Gate, but the key must be within half an octave (6 semitones) of the real note, or nothing plays. |
| ON | ON | Trigger + Near | Bonus: written lengths, but you have to be in the right area. |

**Chords, in every mode:** if the song has a chord at that moment, one key plays one
note of it (the top one, usually the melody). Hit several keys at once and you get
that many chord notes. Smack your whole hand down and you get the whole chord;
extra keys are ignored. "At once" means within 40 ms of the first key.

The **restart button** goes back to the first note. When the song ends it starts over.

Your keyboard's velocity (how hard you hit) is kept. Sustain pedal, pitch bend,
program changes and clock pass straight through.

## What's in this folder

| Path | What it is |
|---|---|
| `firmware/ghost_pianist/` | The Arduino sketch. Open `ghost_pianist.ino` in the Arduino IDE. |
| `firmware/ghost_pianist/song_data.h` | The stored song. Comes with the Jingle Bells chorus (public domain). |
| `ghostpianist/` | The `ghost-song` converter: `.mid` file → `song_data.h`. |
| `tests/` | Tests for the converter and for the firmware logic (run on your computer). |

## Which chip

The firmware is plain Arduino code and runs on any of these:

- **ATtiny1614** (recommended for the real build). SOIC-14, about 9 × 6 mm, 16 KB
  flash (a song of roughly 4,000 notes), hardware serial port, runs on 2–5 V and
  draws about 2 mA at 5 MHz. That is what makes "fits in a MIDI plug, powered by
  MIDI" realistic. ATtiny3224 is the same size with 32 KB for longer songs.
  ATtiny412 (8 pins) works too but only holds a few hundred notes.
- **Raspberry Pi Pico / XIAO RP2040 / RP2040-Zero**: fine on the bench or in Wokwi,
  but too big for inside a plug and draws ~20 mA, more than MIDI can supply.
- **Arduino Nano / Uno**: fine for testing, same problem with size and power.
- The ATtiny85 is not supported: it has no hardware serial port, and it would need
  to receive and send MIDI at the same time.

For an ATtiny, install the **megaTinyCore** board package in the Arduino IDE
(Boards Manager URL `http://drazzy.com/package_drazzy.com_index.json`), pick your
chip, set the clock to **5 MHz** (lower power, still plenty), and upload with a
UPDI programmer (a USB-serial adapter with a 1 kΩ resistor works; see the
megaTinyCore docs).

## Pins

| Signal | ATtiny1614 | ATtiny412 | RP2040 | Nano / Uno |
|---|---|---|---|---|
| MIDI in (RX) | PB3 (pin 6) | PA7 (pin 3) | GP1 | D0 |
| MIDI out (TX) | PB2 (pin 7) | PA6 (pin 2) | GP0 | D1 |
| Trigger switch to GND | PA4 (pin 2) | PA1 (pin 4) | GP2 | D2 |
| Near switch to GND | PA5 (pin 3) | PA2 (pin 5) | GP3 | D3 |
| Restart button to GND | PA6 (pin 4) | PA3 (pin 7) | GP4 | D4 |

Switches need no resistors (internal pull-ups). Leave a switch unwired and it reads "off".

## Notes for the wiring (you said you'll do it yourself)

- Plug it into a **5-pin DIN MIDI OUT**. On a MIDI OUT, pin 2 is ground, and pins 4
  and 5 each sit at +5 V through 220 Ω when idle. Pin 5 carries the data
  (low = 0 bit). A Schottky diode from pin 4, and one from pin 5, into a
  ~100 µF capacitor gives roughly 8–10 mA at 3–4 V. That is enough for an ATtiny
  at 5 MHz, not for a Pico.
- Read the data from pin 5 straight into RX through ~1 kΩ. No optocoupler is needed
  on this side, because the box is powered by the same device that sends the data.
- The MIDI out side is the usual 3.3 V-style MIDI output, with resistors to the
  supply and from TX on DIN pins 4 and 5. Use larger values (e.g. 100 Ω each)
  so the receiving optocoupler draws only a few mA. Most receivers are fine with that.
- Commercial "MIDI-powered" boxes (e.g. MIDI Solutions) use this same trick, but
  some keyboards supply less current. If yours is weak, try it on a bench supply first.
- Send the output to a sound module, computer or synth. Or plug it back into the
  same keyboard's MIDI IN and turn **Local Control OFF** in the keyboard's settings.
  Otherwise you hear the key you really pressed as well.
- Wokwi (the online simulator) has the Pico and the Nano but not the ATtiny1614,
  so test the logic there on a Pico or Nano. The code is the same.

## Putting your own song on it

You need [uv](../README.md#one-time-setup-on-your-computer) once. Then:

```bash
uv tool install --editable ./MIDI_GHOST_PIANIST
```

See what's in a MIDI file (tracks and channels):

```bash
ghost-song my_song.mid --list
```

Convert it. This rewrites `firmware/ghost_pianist/song_data.h`:

```bash
ghost-song my_song.mid
```

Usually you want only the piano part. Pick it by track or by channel:

```bash
ghost-song my_song.mid --tracks 1,2
```

```bash
ghost-song my_song.mid --channels 1
```

Then open `ghost_pianist.ino` in the Arduino IDE and upload again.

Other options:
- `--transpose -12` moves everything down an octave.
- `--chord-ms 50` treats notes as one chord if they start within 50 ms (default 30).
  Raise it for sloppy recorded performances.
- `--demo` puts Jingle Bells back.

Drums (channel 10) are left out unless you ask for them with `--channels`.
Your `.mid` files are ignored by git, so they won't end up on GitHub.

Smaller settings, such as the 40 ms smack window, the "near" distance, looping,
a fixed output channel or a fixed velocity, are at the top of `ghost_pianist.ino`.

## Tests

```bash
cd MIDI_GHOST_PIANIST && uv run pytest -q
```

The firmware tests compile `ghost_core.h` with your computer's C++ compiler
(`g++`) and play fake key presses through it. They are skipped if there is no `g++`.
