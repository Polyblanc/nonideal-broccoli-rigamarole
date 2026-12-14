"""Run the C and Verilog models end to end (skipped if gcc / iverilog are missing)."""
import shutil
import subprocess
from pathlib import Path

import pytest

from inmp441sim.make_sound import build, spl_to_peak, write_header, write_hex

ROOT = Path(__file__).resolve().parents[1]


def test_94db_is_minus_26_dbfs():
    assert round(spl_to_peak(94) / 8388607, 4) == round(10 ** (-26 / 20), 4)


def test_loud_sound_clips():
    s = build(["tone:1000:130:0.01"], 16000, self_noise=False)
    assert max(s) == 8388607 and min(s) == -8388608


@pytest.fixture
def sound(tmp_path):
    s = build(["tone:1000:94:0.005", "noise:80:0.003", "tone:300:120:0.003"], 16000)
    write_header(tmp_path / "sound_data.h", s, 16000, "test")
    write_hex(tmp_path / "sound.hex", s)
    return tmp_path, len(s)


@pytest.mark.skipif(not shutil.which("gcc"), reason="gcc not installed")
def test_c_model(sound):
    d, _ = sound
    c = ROOT / "c"
    for f in ("sim_main.c", "inmp441.c", "inmp441.h"):  # next to the test sound_data.h
        shutil.copy(c / f, d / f)
    subprocess.run(["gcc", "-O2", "-Wall", "-Werror", "-o", "sim", "sim_main.c", "inmp441.c", "-lm"],
                   cwd=d, check=True)
    r = subprocess.run([str(d / "sim")], cwd=d, capture_output=True, text=True)
    assert r.returncode == 0, r.stdout
    assert "errors: 0" in r.stdout


@pytest.mark.skipif(not shutil.which("iverilog"), reason="iverilog not installed")
def test_verilog_model(sound):
    d, n = sound
    v = ROOT / "verilog"
    subprocess.run(["iverilog", "-o", str(d / "vsim"), f"-Ptb.N={n}",
                    str(v / "tb.v"), str(v / "inmp441.v"), str(v / "i2s_rx.v")], check=True)
    r = subprocess.run(["vvp", str(d / "vsim")], cwd=d, capture_output=True, text=True)
    assert "PASS" in r.stdout, r.stdout
