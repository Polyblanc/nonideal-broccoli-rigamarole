"""`ghost-song` command: MIDI file -> song_data.h for the Ghost Pianist firmware."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from . import song

DEFAULT_OUT = Path(__file__).resolve().parent.parent / "firmware" / "ghost_pianist" / "song_data.h"


def _numbers(text: str) -> set[int]:
    return {int(x) for x in text.replace(" ", "").split(",") if x}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        prog="ghost-song",
        description="Convert a MIDI file into song_data.h for the Ghost Pianist firmware.",
    )
    ap.add_argument("midi", nargs="?", help="the .mid file (leave out with --demo)")
    ap.add_argument("-o", "--out", default=str(DEFAULT_OUT), help=f"output file (default: {DEFAULT_OUT})")
    ap.add_argument("--list", action="store_true", help="just show the tracks and channels in the file")
    ap.add_argument("--channels", type=_numbers, help="only these MIDI channels, e.g. 1 or 1,2")
    ap.add_argument("--tracks", type=_numbers, help="only these track numbers (see --list), e.g. 1,2")
    ap.add_argument("--chord-ms", type=float, default=30, help="notes starting this close count as one chord (default 30)")
    ap.add_argument("--transpose", type=int, default=0, help="shift every note by this many semitones")
    ap.add_argument("--max-bytes", type=int, default=14000, help="warn if the song is bigger (default 14000, fits an ATtiny1614)")
    ap.add_argument("--demo", action="store_true", help="write the built-in Jingle Bells demo instead")
    a = ap.parse_args(argv)

    if a.demo:
        steps, source = song.demo_steps(), "built-in demo: Jingle Bells chorus (public domain)"
    elif not a.midi:
        ap.error("give a .mid file, or --demo")
    elif a.list:
        print(song.describe(a.midi))
        return 0
    else:
        notes = song.read_notes(a.midi, channels=a.channels, tracks=a.tracks)
        if not a.channels:
            drums = [n for n in notes if n.channel == 10]
            if drums:
                print(f"Leaving out {len(drums)} drum notes (channel 10). Use --channels to keep them.")
                notes = [n for n in notes if n.channel != 10]
        if not notes:
            print("No notes found. Try `ghost-song FILE --list` to see what's in it.", file=sys.stderr)
            return 1
        steps, source = song.group_steps(notes, a.chord_ms), Path(a.midi).name

    data = song.encode(steps, a.transpose)
    n_notes = sum(len(s) for s in steps)
    Path(a.out).write_text(song.render_header(data, source, len(steps), n_notes))
    print(f"Wrote {a.out}: {len(steps)} key presses, {n_notes} notes, {len(data)} bytes.")
    if len(data) > a.max_bytes:
        print(
            f"WARNING: {len(data)} bytes may not fit your chip. Pick fewer tracks/channels, "
            "or use a bigger chip (ATtiny3224 = 32 KB).",
            file=sys.stderr,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
