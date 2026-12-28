"""I/Oリストの番地と、OIPのシーンの番地の照合。"""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
LINE = ROOT / "machines" / "small-line"
MODBUS_MAP = Path("generated") / "eic202-line1" / "modbus_map.csv"
SIGNALS = Path("oip") / "signals.csv"
SCENE = Path("oip") / "scene.json"


def run_check(machine):
    return subprocess.run([sys.executable, str(ROOT / "tools" / "check_scene.py"), str(machine)],
                          capture_output=True, text=True, timeout=30)


@pytest.fixture
def copy(tmp_path):
    shutil.copytree(LINE, tmp_path / "small-line")
    return tmp_path / "small-line"


def replace_line(path, contains, old, new):
    """contains を含む1行だけを書き換える。new が None なら、その行を消す。"""
    lines = path.read_text(encoding="utf-8").splitlines(keepends=True)
    hits = [i for i, ln in enumerate(lines) if contains in ln]
    assert len(hits) == 1
    if new is None:
        del lines[hits[0]]
    else:
        assert old in lines[hits[0]]
        lines[hits[0]] = lines[hits[0]].replace(old, new)
    path.write_text("".join(lines), encoding="utf-8")


def test_repository_matches():
    r = run_check(LINE)
    assert r.returncode == 0, r.stdout + r.stderr


def test_changed_address_is_reported(copy):
    replace_line(copy / MODBUS_MAP, "S_WORK_STOPPER", "%IX0.1", "%IX0.5")
    r = run_check(copy)
    assert r.returncode == 1
    for text in ("S_WORK_STOPPER", "%IX0.5", "%IX0.1"):
        assert text in r.stdout


def test_missing_signal(copy):
    replace_line(copy / SIGNALS, "Y_LAMP_GREEN", None, None)
    r = run_check(copy)
    assert r.returncode == 1
    assert "Y_LAMP_GREEN" in r.stdout
    assert "S_ESTOP_OK" not in r.stdout


def test_unlisted_address(copy):
    scene = json.loads((copy / SCENE).read_text(encoding="utf-8"))
    next(p for p in scene["parts"] if p["id"] == "cylinder")["params"]["extraTag"] = "%QX3.0"
    (copy / SCENE).write_text(json.dumps(scene), encoding="utf-8")
    r = run_check(copy)
    assert r.returncode == 1
    assert "%QX3.0" in r.stdout and "cylinder" in r.stdout


def test_unknown_signal(copy):
    replace_line(copy / SIGNALS, "S_CYL_UP", "S_CYL_UP", "S_CYL_TOP")
    r = run_check(copy)
    assert r.returncode == 1
    assert "S_CYL_TOP" in r.stdout and "S_CYL_UP" in r.stdout


def test_part_without_params(copy):
    """番地のない部品は、設定（params）がなくてもよい。番地が要る部品なら、どの部品かを示す。"""
    scene = json.loads((copy / SCENE).read_text(encoding="utf-8"))
    scene["parts"].append({"id": "floor"})
    (copy / SCENE).write_text(json.dumps(scene), encoding="utf-8")
    r = run_check(copy)
    assert r.returncode == 0, r.stdout + r.stderr

    del next(p for p in scene["parts"] if p["id"] == "stopper")["params"]
    (copy / SCENE).write_text(json.dumps(scene), encoding="utf-8")
    r = run_check(copy)
    assert r.returncode == 1
    assert "Y_STOPPER" in r.stdout and "stopper" in r.stdout


def test_unreadable_scene(copy):
    (copy / SCENE).unlink()
    r = run_check(copy)
    assert r.returncode == 2
    assert "scene.json" in r.stderr


@pytest.mark.parametrize(("dotenv", "shell", "expected"), [
    (None, None, "1000"),
    ("0", None, "0"),
    (None, "0", "0"),
    ("0", "500", "500"),
])
def test_input_timeout_setting(tmp_path, dotenv, shell, expected):
    """既定値、.env、環境変数の順に強い。手元の .env に左右されないよう、写しで調べる。"""
    shutil.copy(ROOT / "compose.yml", tmp_path)
    shutil.copytree(LINE, tmp_path / "machines" / "small-line")
    if dotenv is not None:
        (tmp_path / ".env").write_text(f"VRIO_INPUT_TIMEOUT_MS={dotenv}\n", encoding="utf-8")
    env = {k: v for k, v in os.environ.items() if k != "VRIO_INPUT_TIMEOUT_MS"}
    if shell is not None:
        env["VRIO_INPUT_TIMEOUT_MS"] = shell
    r = subprocess.run(["docker", "compose", "config", "--format", "json"], cwd=tmp_path, env=env,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 0, r.stderr
    adapter = json.loads(r.stdout)["services"]["eic202-line1-adapter"]
    assert adapter["environment"]["VRIO_INPUT_TIMEOUT_MS"] == expected
