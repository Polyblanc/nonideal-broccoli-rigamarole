"""Turn a MIDI file into the compact step list the Ghost Pianist firmware plays.

A "step" is every note that starts at (about) the same moment: one melody note,
or a whole chord. The firmware plays one step note per key you press.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

MAX_CHORD = 16  # must match GHOST_MAX_CHORD in ghost_core.h


@dataclass(frozen=True)
class Note:
    start: float  # seconds
    dur: float  # seconds
    pitch: int
    channel: int  # 1..16
    track: int


def _tempo_map(mid) -> list[tuple[int, int]]:
    """(tick, microseconds per beat) changes from all tracks, sorted."""
    changes = []
    for track in mid.tracks:
        tick = 0
        for msg in track:
            tick += msg.time
            if msg.type == "set_tempo":
                changes.append((tick, msg.tempo))
    changes.sort(key=lambda c: c[0])
    return [(0, 500000)] + changes


def _ticks_to_seconds(tick: int, tempo_map, tpb: int) -> float:
    seconds = 0.0
    last_tick, tempo = 0, tempo_map[0][1]
    for t, new_tempo in tempo_map:
        if t >= tick:
            break
        seconds += (t - last_tick) * tempo / (tpb * 1e6)
        last_tick, tempo = t, new_tempo
    return seconds + (tick - last_tick) * tempo / (tpb * 1e6)


def read_notes(path, channels=None, tracks=None) -> list[Note]:
    """All notes in a MIDI file, optionally only some channels (1..16) / tracks (0..)."""
    import mido

    mid = mido.MidiFile(str(path))
    tmap = _tempo_map(mid)
    tpb = mid.ticks_per_beat
    notes = []
    for ti, track in enumerate(mid.tracks):
        if tracks and ti not in tracks:
            continue
        tick = 0
        held: dict[tuple[int, int], list[int]] = {}
        for msg in track:
            tick += msg.time
            if msg.type not in ("note_on", "note_off"):
                continue
            ch = msg.channel + 1
            if channels and ch not in channels:
                continue
            key = (ch, msg.note)
            if msg.type == "note_on" and msg.velocity > 0:
                held.setdefault(key, []).append(tick)
            elif held.get(key):
                on = held[key].pop(0)
                start = _ticks_to_seconds(on, tmap, tpb)
                end = _ticks_to_seconds(tick, tmap, tpb)
                notes.append(Note(start, end - start, msg.note, ch, ti))
    notes.sort(key=lambda n: (n.start, -n.pitch))
    return notes


def group_steps(notes, chord_ms: float = 30) -> list[list[Note]]:
    """Group notes that start within `chord_ms` of each other into chords."""
    steps: list[list[Note]] = []
    for n in sorted(notes, key=lambda n: n.start):
        if steps and (n.start - steps[-1][0].start) * 1000 <= chord_ms:
            steps[-1].append(n)
        else:
            steps.append([n])
    out = []
    for step in steps:
        by_pitch: dict[int, Note] = {}
        for n in step:  # same pitch twice in a chord: keep the longer one
            if n.pitch not in by_pitch or n.dur > by_pitch[n.pitch].dur:
                by_pitch[n.pitch] = n
        chord = sorted(by_pitch.values(), key=lambda n: -n.pitch)[:MAX_CHORD]
        out.append(chord)
    return out


def encode(steps, transpose: int = 0) -> bytes:
    """Steps -> bytes: count, then (pitch, dur_ms low, dur_ms high) per note; ends with 0."""
    data = bytearray()
    for step in steps:
        pitches = []
        for n in step:
            p = n.pitch + transpose
            while p > 127:
                p -= 12
            while p < 0:
                p += 12
            if p not in [q for q, _ in pitches]:
                pitches.append((p, n.dur))
        if not pitches:
            continue
        data.append(len(pitches))
        for p, dur in pitches:
            ms = max(1, min(65535, round(dur * 1000)))
            data += bytes([p, ms & 0xFF, ms >> 8])
    data.append(0)
    return bytes(data)


def render_header(data: bytes, source: str, n_steps: int, n_notes: int) -> str:
    lines = [
        "// song_data.h - made by `ghost-song`, don't edit by hand.",
        f"// Source: {source}",
        f"// {n_steps} steps, {n_notes} notes, {len(data)} bytes of flash.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "const uint8_t GHOST_SONG[] PROGMEM = {",
    ]
    for i in range(0, len(data), 16):
        lines.append("  " + ", ".join(str(b) for b in data[i : i + 16]) + ",")
    lines.append("};")
    return "\n".join(lines) + "\n"


def describe(path) -> str:
    """Human-readable list of tracks and channels, to help pick what to play."""
    import mido

    mid = mido.MidiFile(str(path))
    rows = [f"{Path(path).name}: {len(mid.tracks)} tracks, {mid.length:.1f} s"]
    for ti, track in enumerate(mid.tracks):
        counts: dict[int, int] = {}
        for msg in track:
            if msg.type == "note_on" and msg.velocity > 0:
                counts[msg.channel + 1] = counts.get(msg.channel + 1, 0) + 1
        if not counts:
            continue
        chans = ", ".join(
            f"ch {c}{' (drums)' if c == 10 else ''}: {k} notes" for c, k in sorted(counts.items())
        )
        rows.append(f"  track {ti} '{track.name}': {chans}")
    return "\n".join(rows)


# Jingle Bells chorus (James Lord Pierpont, 1857 - public domain), so the
# firmware works before you pick your own song. Melody + left-hand chords.
def demo_steps() -> list[list[Note]]:
    q = 0.5  # one beat at 120 BPM
    C, F, G, G7 = (48, 52, 55), (41, 45, 48), (43, 47, 50), (43, 47, 53)
    E4, F4, G4, D4, C4 = 64, 65, 67, 62, 60
    verse = [
        ([(E4, 1), (E4, 1), (E4, 2)], C),
        ([(E4, 1), (E4, 1), (E4, 2)], C),
        ([(E4, 1), (G4, 1), (C4, 1.5), (D4, 0.5)], C),
        ([(E4, 4)], C),
        ([(F4, 1), (F4, 1), (F4, 1.5), (F4, 0.5)], F),
        ([(F4, 1), (E4, 1), (E4, 1), (E4, 0.5), (E4, 0.5)], C),
    ]
    bars = (
        verse
        + [([(E4, 1), (D4, 1), (D4, 1), (E4, 1)], G), ([(D4, 2), (G4, 2)], G)]
        + verse
        + [([(G4, 1), (G4, 1), (F4, 1), (D4, 1)], G7), ([(C4, 4)], C)]
    )
    steps, t = [], 0.0
    for melody, chord in bars:
        first = True
        for pitch, beats in melody:
            step = [Note(t, beats * q * 0.95, pitch, 1, 0)]
            if first:
                step += [Note(t, 4 * q * 0.95, p, 1, 1) for p in sorted(chord, reverse=True)]
                first = False
            steps.append(step)
            t += beats * q
    return steps
