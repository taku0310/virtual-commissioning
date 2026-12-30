"""小型設備の生成物と設定が、I/Oリストと食い違っていないことを確かめる。"""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
LINE = ROOT / "machines" / "small-line"
SIGNALS_H = "plc/generated/signals.h"


def run_gen(*args):
    return subprocess.run([sys.executable, str(ROOT / "tools" / "gen_machine.py"), *map(str, args)],
                          capture_output=True, text=True, timeout=30)


def defines(text):
    return {m[1]: int(m[2]) for m in re.finditer(r"^#define (\w+) (\d+)$", text, re.MULTILINE)}


@pytest.fixture
def copy(tmp_path):
    line = tmp_path / "small-line"
    shutil.copytree(LINE / "io_list", line / "io_list")
    r = run_gen(line)
    assert r.returncode == 0, r.stderr
    return line


def test_signals_offset(copy):
    d = defines((copy / SIGNALS_H).read_text(encoding="utf-8"))
    # 入力は、先頭に機器1台分の接続状態が1バイト付くので、1バイトずれる。
    assert (d["S_WORK_PRESENT_BYTE"], d["S_WORK_PRESENT_BIT"]) == (1, 0)
    assert (d["S_DOOR_CLOSED_BYTE"], d["S_DOOR_CLOSED_BIT"]) == (2, 0)
    assert (d["Y_CONV_RUN_BYTE"], d["Y_CONV_RUN_BIT"]) == (0, 0)
    assert (d["Y_LAMP_GREEN_BYTE"], d["Y_LAMP_GREEN_BIT"]) == (1, 0)
    assert d["HEALTH_BYTE"] == 0


def test_signals_marked_generated(copy):
    assert "自動生成・編集禁止" in (copy / SIGNALS_H).read_text(encoding="utf-8").splitlines()[0]


def test_signal_names_as_the_plc_sees_them(copy):
    doc = json.loads((copy / "generated/signals.json").read_text(encoding="utf-8"))
    assert (doc["version"], doc["input_bytes"], doc["output_bytes"]) == (1, 11, 8)
    assert doc["health"] == [{"byte": 0, "device": "eic202-line1"}]
    assert len(doc["signals"]) == 10
    by_name = {s["name"]: s for s in doc["signals"]}
    assert by_name["S_WORK_PRESENT"] == {
        "area": "I", "byte": 1, "bit": 0, "name": "S_WORK_PRESENT", "desc": "ワーク在荷"}
    assert by_name["S_DOOR_CLOSED"]["byte"] == 2
    assert by_name["Y_LAMP_GREEN"] == {
        "area": "Q", "byte": 1, "bit": 0, "name": "Y_LAMP_GREEN", "desc": "緑ランプ"}


def test_signal_names_follow_the_io_list_order(copy):
    doc = json.loads((copy / "generated/signals.json").read_text(encoding="utf-8"))
    assert [s["name"] for s in doc["signals"]] == [
        "S_WORK_PRESENT", "S_WORK_STOPPER", "S_CYL_UP", "S_CYL_DOWN", "S_ESTOP_OK", "S_DOOR_CLOSED",
        "Y_CONV_RUN", "Y_CYL_DOWN", "Y_STOPPER", "Y_LAMP_GREEN",
    ]


def test_check_detects_io_list_change(copy):
    assert run_gen("--check", copy).returncode == 0
    io_list = copy / "io_list" / "eic202-line1.yaml"
    text = io_list.read_text(encoding="utf-8")
    changed = text.replace("{byte: 0, bit: 1, name: S_WORK_STOPPER", "{byte: 0, bit: 5, name: S_WORK_STOPPER")
    assert changed != text
    io_list.write_text(changed, encoding="utf-8")
    r = run_gen("--check", copy)
    assert r.returncode == 1
    assert "signals.h" in r.stdout and "modbus_map.csv" in r.stdout
    assert "signals.json" in r.stdout
    assert run_gen(copy).returncode == 0
    assert run_gen("--check", copy).returncode == 0


def test_check_reports_bad_io_list(copy):
    io_list = copy / "io_list" / "eic202-line1.yaml"
    text = io_list.read_text(encoding="utf-8")
    io_list.write_text(text.replace("bit: 2, name: S_CYL_UP", "bit: 8, name: S_CYL_UP"), encoding="utf-8")
    r = run_gen(copy)
    assert r.returncode == 2
    assert "S_CYL_UP" in r.stderr


def test_missing_io_list_is_an_error(tmp_path):
    r = run_gen(tmp_path)
    assert r.returncode == 2
    assert "io_list" in r.stderr


def test_committed_files_are_current():
    r = run_gen("--check", LINE)
    assert r.returncode == 0, r.stdout + r.stderr


def test_scanner_devices_matches_adapter_conf():
    rows = [ln.split() for ln in (LINE / "scanner-devices.conf").read_text(encoding="utf-8").splitlines()
            if ln and not ln.startswith("#")]
    assert rows == [["192.168.250.1", "199", "148", "100", "8", "10", "10000", "2", "clear"]]
    conf = (LINE / "generated" / "eic202-line1" / "adapter.conf").read_text(encoding="utf-8").splitlines()
    for line in ("config_instance=199", "out_instance=148", "in_instance=100", "out_size=8", "in_size=10"):
        assert line in conf
    assert "ipv4_address: 192.168.250.1\n" in (LINE / "generated" / "docker-compose.yml").read_text(encoding="utf-8")


def test_parts_have_no_line_program():
    part = ROOT / "parts" / "soft-program-app"
    sources = [p for ext in ("*.c", "*.h", "*.conf") for d in ("src", "include", "examples")
               for p in (part / d).rglob(ext)]
    assert sources, "サブモジュールが取得されていない"
    assert [p for p in sources if "S_WORK_PRESENT" in p.read_text(encoding="utf-8")] == []
