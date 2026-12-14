"""Turn a list of sounds (tones, noise, a WAV) at chosen loudness into the
24-bit samples an INMP441 would put on its SD wire.

Loudness is in dB SPL, like the datasheet:
  sensitivity  -26 dBFS at 94 dB SPL  ->  dBFS = SPL - 120
  so 120 dB SPL is full scale (the acoustic overload point) and
  the mic's own hiss (33 dB SPL) is about -87 dBFS.
"""
import argparse
import math
import random
import wave
from pathlib import Path

FULL = 8388607  # largest 24-bit sample


def spl_to_peak(db_spl):
    """Peak sample value of a sine at this sound pressure level."""
    return FULL * 10 ** ((db_spl - 120.0) / 20.0)


def tone(freq, db_spl, seconds, rate):
    a = spl_to_peak(db_spl)
    n = int(seconds * rate)
    return [a * math.sin(2 * math.pi * freq * i / rate) for i in range(n)]


def noise(db_spl, seconds, rate, rng):
    rms = spl_to_peak(db_spl) / math.sqrt(2)  # same RMS as a sine of that level
    return [rng.gauss(0, rms) for _ in range(int(seconds * rate))]


def wav_clip(path, db_spl, rate):
    """Read a 16-bit WAV (first channel) and scale its loudest point to db_spl."""
    with wave.open(str(path)) as w:
        if w.getsampwidth() != 2:
            raise SystemExit("only 16-bit WAV files are supported")
        ch, src_rate = w.getnchannels(), w.getframerate()
        raw = w.readframes(w.getnframes())
    vals = [int.from_bytes(raw[i:i + 2], "little", signed=True)
            for i in range(0, len(raw), 2 * ch)]
    if src_rate != rate:  # crude resample: pick the nearest sample
        vals = [vals[int(i * src_rate / rate)] for i in range(int(len(vals) * rate / src_rate))]
    peak = max(1, max(abs(v) for v in vals))
    g = spl_to_peak(db_spl) / peak
    return [v * g for v in vals]


def build(parts, rate, self_noise=True, seed=1):
    rng = random.Random(seed)
    out = []
    for p in parts:
        kind, *a = p.split(":")
        if kind == "tone":
            out += tone(float(a[0]), float(a[1]), float(a[2]), rate)
        elif kind == "noise":
            out += noise(float(a[0]), float(a[1]), rate, rng)
        elif kind == "silence":
            out += [0.0] * int(float(a[0]) * rate)
        elif kind == "wav":
            out += wav_clip(a[0], float(a[1]), rate)
        else:
            raise SystemExit(f"don't know '{kind}'")
    if self_noise:  # the mic's own noise floor, 33 dBA SPL
        hiss = spl_to_peak(33) / math.sqrt(2)
        out = [v + rng.gauss(0, hiss) for v in out]
    return [max(-FULL - 1, min(FULL, round(v))) for v in out]  # clip like the real mic


def write_header(path, samples, rate, note):
    lines = [f"/* Made by inmp441-sound. {note} */",
             "#ifndef SOUND_DATA_H", "#define SOUND_DATA_H", "#include <stdint.h>",
             f"#define SOUND_RATE {rate}u", f"#define SOUND_LEN {len(samples)}u",
             "static const int32_t sound_data[SOUND_LEN] = {"]
    for i in range(0, len(samples), 10):
        lines.append("  " + ", ".join(str(s) for s in samples[i:i + 10]) + ",")
    lines += ["};", "#endif", ""]
    Path(path).write_text("\n".join(lines))


def write_hex(path, samples):
    """One 24-bit two's complement sample per line, for Verilog $readmemh."""
    Path(path).write_text("".join(f"{s & 0xFFFFFF:06x}\n" for s in samples))


DEFAULT = ["tone:1000:94:0.01", "tone:440:74:0.01", "noise:60:0.005", "tone:200:115:0.005"]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("parts", nargs="*", default=DEFAULT,
                    help="tone:HZ:DBSPL:SEC  noise:DBSPL:SEC  silence:SEC  wav:FILE:PEAK_DBSPL "
                         f"(default: {' '.join(DEFAULT)})")
    ap.add_argument("--rate", type=int, default=16000, help="sample rate (WS frequency), Hz")
    ap.add_argument("--header", default="c/sound_data.h")
    ap.add_argument("--hex", default="verilog/sound.hex")
    ap.add_argument("--no-self-noise", action="store_true", help="leave out the mic's own hiss")
    args = ap.parse_args(argv)
    s = build(args.parts, args.rate, not args.no_self_noise)
    note = f"{args.rate} Hz: " + " ".join(args.parts)
    write_header(args.header, s, args.rate, note)
    write_hex(args.hex, s)
    print(f"{len(s)} samples ({len(s) / args.rate:.3f} s) -> {args.header}, {args.hex}")
    print(f"SCK for this rate = 64 x {args.rate} = {64 * args.rate / 1e6:.3f} MHz")


if __name__ == "__main__":
    main()
