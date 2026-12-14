import mido

from ghostpianist import cli, song


def make_midi(path):
    mid = mido.MidiFile(ticks_per_beat=480)
    meta = mido.MidiTrack([mido.MetaMessage("set_tempo", tempo=1_000_000, time=0)])  # 60 BPM
    piano = mido.MidiTrack()
    # beat 0: C major chord (one note slightly late), beat 1: D, beat 2: drums only
    piano += [
        mido.Message("note_on", note=60, velocity=90, time=0),
        mido.Message("note_on", note=67, velocity=90, time=0),
        mido.Message("note_on", note=64, velocity=90, time=5),
        mido.Message("note_off", note=60, time=475),
        mido.Message("note_off", note=64, time=0),
        mido.Message("note_off", note=67, time=0),
        mido.Message("note_on", note=62, velocity=90, time=0),
        mido.Message("note_on", note=62, velocity=0, time=240),
        mido.Message("note_on", channel=9, note=36, velocity=90, time=240),
        mido.Message("note_off", channel=9, note=36, time=100),
    ]
    mid.tracks += [meta, piano]
    mid.save(path)


def test_read_and_group(tmp_path):
    p = tmp_path / "t.mid"
    make_midi(p)
    notes = song.read_notes(p, channels={1})
    steps = song.group_steps(notes, chord_ms=30)
    assert [[n.pitch for n in s] for s in steps] == [[67, 64, 60], [62]]
    assert abs(steps[1][0].start - 1.0) < 1e-6
    assert abs(steps[1][0].dur - 0.5) < 1e-6


def test_encode_format():
    steps = [[song.Note(0, 1.0, 72, 1, 0), song.Note(0, 0.25, 60, 1, 0)]]
    assert song.encode(steps) == bytes([2, 72, 0xE8, 0x03, 60, 250, 0, 0])
    assert song.encode(steps, transpose=60)[1] == 120  # 132 folded down an octave


def test_cli_writes_header_and_skips_drums(tmp_path, capsys):
    p = tmp_path / "t.mid"
    make_midi(p)
    out = tmp_path / "song_data.h"
    assert cli.main([str(p), "-o", str(out)]) == 0
    text = out.read_text()
    assert "GHOST_SONG[] PROGMEM" in text and "2 steps, 4 notes" in text
    assert "drum" in capsys.readouterr().out
    assert cli.main([str(p), "--list"]) == 0
    assert "ch 10 (drums)" in capsys.readouterr().out


def test_demo():
    steps = song.demo_steps()
    assert len(steps) == 51 and [n.pitch for n in steps[0]] == [64, 55, 52, 48]
