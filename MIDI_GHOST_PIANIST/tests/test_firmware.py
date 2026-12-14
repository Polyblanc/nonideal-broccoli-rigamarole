"""Compile the firmware logic with g++ and play fake key presses through it."""

import shutil
import subprocess
from pathlib import Path

import pytest

from ghostpianist.song import Note, encode

HERE = Path(__file__).parent
GATE, TRIGGER, NEAR = 0, 1, 2

pytestmark = pytest.mark.skipif(shutil.which("g++") is None, reason="needs g++")


@pytest.fixture(scope="session")
def sim_exe(tmp_path_factory):
    exe = tmp_path_factory.mktemp("sim") / "sim"
    subprocess.run(
        ["g++", "-std=c++11", "-Wall", "-Werror", "-Wno-unused-function", "-O1",
         str(HERE / "sim.cpp"), "-o", str(exe)],
        check=True,
    )
    return exe


def song(*steps):
    """steps: lists of (pitch, dur_ms); highest pitch first like the converter."""
    return encode([[Note(0, d / 1000, p, 1, 0) for p, d in s] for s in steps])


def run(sim_exe, tmp_path, data, mode, commands):
    path = tmp_path / "song.bin"
    path.write_bytes(data)
    out = subprocess.run(
        [str(sim_exe), str(path), str(mode)],
        input="\n".join(commands) + "\n", capture_output=True, text=True, check=True,
    ).stdout
    msgs = []  # (ms, [bytes]) grouped by status byte
    tokens = out.split()
    for t, b in zip(tokens[::2], tokens[1::2]):
        b = int(b, 16)
        if b & 0x80 or not msgs:
            msgs.append((int(t), [b]))
        else:
            msgs[-1][1].append(b)
    return msgs


def on(ch, key, vel=100):
    return f"in {0x90 | ch:02X} {key:02X} {vel:02X}"


def off(ch, key):
    return f"in {0x80 | ch:02X} {key:02X} 40"


MELODY = song([(60, 500)], [(62, 500)], [(64, 500)])


def test_gate_any_key_plays_next_note_until_release(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, GATE, [
        f"0 {on(0, 30)}", f"100 {off(0, 30)}",
        f"200 {on(0, 90, 50)}", f"900 {off(0, 90)}",
    ])
    assert m == [
        (0, [0x90, 60, 100]), (100, [0x80, 60, 0]),
        (200, [0x90, 62, 50]), (900, [0x80, 62, 0]),
    ]


def test_trigger_plays_written_length(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, TRIGGER, [
        f"0 {on(0, 30)}", f"50 {off(0, 30)}", "499 tick", "500 tick",
        f"600 {on(0, 31)}", "3000 tick",
    ])
    assert m == [
        (0, [0x90, 60, 100]), (500, [0x80, 60, 0]),
        (600, [0x90, 62, 100]), (3000, [0x80, 62, 0]),
    ]


def test_holding_does_not_advance(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, TRIGGER, ["0 " + on(0, 30), "5000 tick"])
    assert [x[1][1] for x in m] == [60, 60]  # only note on + off of the first note


def test_near_mode_rejects_far_keys(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, NEAR, [
        f"0 {on(0, 80)}", f"10 {off(0, 80)}",      # 20 semitones away: nothing
        f"100 {on(0, 66)}", f"110 {off(0, 66)}",   # 6 away: plays 60
        f"200 {on(0, 55)}", f"210 {off(0, 55)}",   # 7 below 62: nothing
        f"300 {on(0, 63)}", f"310 {off(0, 63)}",   # plays 62
    ])
    assert [(t, b[:2]) for t, b in m] == [
        (100, [0x90, 60]), (110, [0x80, 60]), (300, [0x90, 62]), (310, [0x80, 62])]


CHORDS = song([(72, 400), (64, 400), (60, 400)], [(74, 400), (65, 400)])


def test_one_key_plays_top_note_of_chord_then_moves_on(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, CHORDS, GATE, [
        f"0 {on(0, 40)}", f"100 {off(0, 40)}", f"200 {on(0, 40)}",
    ])
    assert [b[:2] for _, b in m] == [[0x90, 72], [0x80, 72], [0x90, 74]]


def test_smacking_many_keys_plays_whole_chord_extras_ignored(sim_exe, tmp_path):
    keys = [40, 41, 42, 43, 44, 45]
    cmds = [f"{i * 5} {on(0, k)}" for i, k in enumerate(keys)]
    cmds += [f"300 {off(0, k)}" for k in keys]
    m = run(sim_exe, tmp_path, CHORDS, GATE, cmds)
    ons = sorted(b[1] for _, b in m if b[0] == 0x90)
    offs = sorted(b[1] for _, b in m if b[0] == 0x80)
    assert ons == [60, 64, 72] and offs == [60, 64, 72]
    m2 = run(sim_exe, tmp_path, CHORDS, GATE, cmds + [f"400 {on(0, 1)}", f"404 {on(0, 2)}"])
    assert sorted(b[1] for t, b in m2 if b[0] == 0x90 and t >= 400) == [65, 74]


def test_near_mode_assigns_closest_chord_note(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, CHORDS, NEAR, [f"0 {on(0, 61)}", f"10 {on(0, 70)}"])
    assert [b[1] for _, b in m] == [60, 72]


def test_song_loops_and_restart(sim_exe, tmp_path):
    cmds = []
    for i in range(4):
        cmds += [f"{i * 100} {on(0, 50)}", f"{i * 100 + 50} {off(0, 50)}"]
    cmds += ["1000 restart", f"1100 {on(0, 50)}"]
    m = run(sim_exe, tmp_path, MELODY, GATE, cmds)
    assert [b[1] for _, b in m if b[0] == 0x90] == [60, 62, 64, 60, 60]


def test_channel_velocity_and_passthrough(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, GATE, [
        "0 in B3 40 7F",          # sustain pedal on channel 4
        "1 in F8",                # clock
        "2 in 93 10 21 10 00",    # note on ch4, then running-status note on vel 0 = off
        "3 in E3 00 50",          # pitch bend
        "4 in F0 7E 01 F7",       # sysex
    ])
    assert m == [
        (0, [0xB3, 0x40, 0x7F]), (1, [0xF8]),
        (2, [0x93, 60, 0x21]), (2, [0x83, 60, 0]),
        (3, [0xE3, 0, 0x50]), (4, [0xF0, 0x7E, 0x01]), (4, [0xF7]),
    ]


def test_mode_change_stops_hanging_notes(sim_exe, tmp_path):
    m = run(sim_exe, tmp_path, MELODY, GATE, [f"0 {on(0, 50)}", "10 mode 1", f"20 {off(0, 50)}"])
    assert m == [(0, [0x90, 60, 100]), (10, [0x80, 60, 0])]


def test_demo_song_header_compiles_with_sketch(sim_exe, tmp_path):
    """Build the real .ino against a fake Arduino to catch typos."""
    fw = HERE.parent / "firmware" / "ghost_pianist"
    (tmp_path / "Arduino.h").write_text(
        "#include <stdint.h>\n#define LOW 0\n#define INPUT_PULLUP 2\n"
        "struct S{void begin(long){} int available(){return 0;} int read(){return -1;}"
        " void write(uint8_t){}}; static S Serial;\n"
        "inline void pinMode(uint8_t,uint8_t){} inline int digitalRead(uint8_t){return 1;}\n"
        "inline uint32_t millis(){static uint32_t t; return t+=7;}\n"
    )
    main = tmp_path / "main.cpp"
    main.write_text(
        f'#include "Arduino.h"\n#include "{fw / "ghost_pianist.ino"}"\n'
        "int main(){setup(); for(int i=0;i<100;i++) loop(); return 0;}\n"
    )
    exe = tmp_path / "sketch"
    subprocess.run(["g++", "-std=c++11", "-Wall", "-Werror", "-Wno-unused-function",
                    f"-I{tmp_path}", f"-I{fw}", str(main), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
