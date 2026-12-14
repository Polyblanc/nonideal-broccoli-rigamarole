# INMP441_I2S: learn I2S by building a microphone

The INMP441 is a digital MEMS microphone that sends its samples over **I2S**.
This folder models its digital side three ways, each from the ground up:

| File | What it is |
|---|---|
| `c/inmp441.c`, `c/inmp441.h` | The mic's state machine in plain C: two functions, "rising SCK edge" and "falling SCK edge" |
| `c/sim_main.c` | A host (like an ESP32) plus **two** mics (left and right) on one data wire, simulated edge by edge on your PC |
| `verilog/inmp441.v` | The same state machine as hardware |
| `verilog/i2s_rx.v` | The host's I2S receiver in Verilog (synthesizable: it would work on an FPGA) |
| `verilog/tb.v` | Testbench: two mics + receiver, checks every bit, writes `waves.vcd` |
| `wokwi/` | The mic as a **Wokwi custom chip**, with sliders for loudness and pitch, plus an ESP32 sketch that reads it |
| `inmp441sim/make_sound.py` | Makes the "fake sound": `c/sound_data.h` (for C) and `verilog/sound.hex` (for Verilog) from tones, noise or a WAV at a loudness you choose in dB SPL |

## 1. I2S in five rules

The mic has 4 signal pins. It has **no clock of its own**: the host drives it.

| Pin | Direction | Meaning |
|---|---|---|
| SCK | host → mic | Serial clock. 64 cycles per sample (32 for left, 32 for right) |
| WS | host → mic | Word select. Low = left slot, high = right slot. So WS frequency = sample rate |
| SD | mic → host | Serial data: one bit per SCK |
| L/R | tied on the board | 0 (GND): this mic talks while WS is low. 1 (VDD): while WS is high |

1. **Change on the falling edge, read on the rising edge.** The host changes WS
   and the mic changes SD when SCK falls; both read when SCK rises. A wire is
   never read while it is moving.
2. **The data starts one SCK late.** When WS changes, the first SCK of the new
   slot still carries the end of the old one; the MSB comes on the second. This
   one-clock delay is what makes it "I2S" and not "left-justified".
3. **24 bits, MSB first, two's complement.** Then the mic lets go of the wire
   for the rest of the 32-bit slot.
4. **Not your turn → high impedance.** The mic doesn't send 0s in the other slot;
   it disconnects. That's how two mics (one L/R=0, one L/R=1) share one SD wire
   as a stereo pair. A 100 kΩ pull-down resistor on SD (the datasheet asks for it)
   makes a released wire read as 0.
5. **Start-up.** After power and SCK are applied, the mic sends zeros for a while
   (tens of ms; see the datasheet's start-up time) before real audio.

The C simulator prints this picture of one real frame (left mic sending 42 = `0x00002A`):

```
SCK _/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/_/
WS  ________________________________________________________________‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾
SD  z 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 1 0 1 0 1 0 z z z z z z z z 0 0 0 0 0 0 0
    ^ gap  <-------------- 24 bits, MSB first ----------> released   right mic starts
```

## 2. The state machine

Inside one 32-SCK slot the mic is just a counter plus a shift register:

```
            WS changed (seen on rising edge)
                 │
                 ▼  on the next falling edge
   ┌──────────────────────────────┐
   │ NEW SLOT: bit = 0            │── WS == L/R ? ──no──► RELEASED (SD = Z) until WS changes
   │ load sample into shift reg   │
   └──────────────┬───────────────┘
                 yes
                  ▼
   SEND: each falling edge put shift[23-bit] on SD, bit++
                  │ bit reaches 24
                  ▼
   RELEASED (SD = Z) until WS changes again
```

"WS changed" is found by remembering WS from the last two rising edges
(`ws_prev`, `ws_seen`) and comparing them. Read `c/inmp441.c` first (about 60 lines),
then `verilog/inmp441.v`: the `always @(posedge sck)` block is the "read WS" part
and the `always @(negedge sck)` block is the "change SD" part.

## 3. How the fake sound works (no real microphone needed)

The datasheet says a 94 dB SPL tone gives **−26 dBFS**. So **dBFS = SPL − 120**, and
a sine's peak sample is `8388607 × 10^((SPL − 120) / 20)`:

| Sound | dB SPL | Peak sample |
|---|---|---|
| Mic's own hiss | 33 | ~370 |
| Quiet room | 40 | ~840 |
| Talking at 1 m | 60 | ~8 400 |
| Datasheet test tone | 94 | ~420 000 |
| Overload: clips | 120 | 8 388 607 (full scale) |

`inmp441-sound` builds a list of sounds into samples and writes both files:

```bash
cd INMP441_I2S
```
```bash
uv run inmp441-sound tone:1000:94:0.01 tone:440:74:0.01 noise:60:0.005 silence:0.005
```

Parts you can use: `tone:HZ:DBSPL:SECONDS`, `noise:DBSPL:SECONDS`, `silence:SECONDS`,
`wav:FILE.wav:PEAK_DBSPL` (a 16-bit WAV of your own, scaled so its loudest point is
that loud). `--rate 16000` sets the sample rate; the mic's own 33 dB hiss is added
unless you pass `--no-self-noise`. Keep clips short: every sample becomes a line of C.

## 4. Run it

C (any computer with gcc or clang):

```bash
cd INMP441_I2S/c
```
```bash
gcc -O2 -o sim sim_main.c inmp441.c -lm && ./sim
```

It prints the timing diagram, checks every sample arrived bit-exact on both
channels, and writes `received.wav` so you can listen to what went over the wire.

Verilog (needs [Icarus Verilog](https://steveicarus.github.io/iverilog/); view waves in GTKWave or <https://vc.drom.io>):

```bash
cd INMP441_I2S/verilog
```
```bash
iverilog -o sim tb.v inmp441.v i2s_rx.v && vvp sim
```

If you made a sound with a different length, tell the testbench: `iverilog -Ptb.N=1234 -o sim ...`
(the number is printed by `inmp441-sound`).

Tests for both, from this folder:

```bash
uv run pytest -q
```

## 5. In Wokwi

1. Start a new **ESP32** project at wokwi.com.
2. Add a custom chip (the "+" in the file tabs → *Custom chip* → C), name it `inmp441`.
   Paste `wokwi/inmp441.chip.c` into `inmp441.chip.c` and `wokwi/inmp441.chip.json` into
   `inmp441.chip.json`.
3. Replace `diagram.json` and `sketch.ino` with the ones in `wokwi/`.
4. Run. Click the chip to move the **Sound level** and **Tone** sliders; the serial
   monitor shows the level the ESP32 measured.

The chip makes a live sine wave instead of reading `sound_data.h`, because
the sliders are more fun. To play the table instead, paste the contents of
`c/sound_data.h` into the chip file and return `sound_data[pos++]` from `next_sample`.

**Untested here:** the chip code compiles against Wokwi's header, but I couldn't run
it in Wokwi itself. How well Wokwi's ESP32 simulates the I2S peripheral may limit the
sketch; if the ESP32 reads nothing, use the Verilog or C versions to study the timing,
or try the chip with a logic analyzer part in Wokwi to watch SCK/WS/SD.

## What these models leave out

Only the digital interface is modelled. The real chip also has a sigma-delta ADC,
decimation filter, high-pass filter, sleep mode when SCK stops, and an analog
noise/frequency response. Check the datasheet's timing table for the allowed SCK and
sample-rate range before choosing clock speeds for real hardware.
