"""tools/mac_app_helpers.py: MacのOIPアプリに、Chromiumが探す名前の子アプリを足す。"""
import os
import plistlib
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SUFFIXES = ["Helper", "Helper (GPU)", "Helper (Renderer)"]


def make_app(folder: Path) -> Path:
    """parts/oip の stageCef と同じ形の、中身のない写し。"""
    app = folder / "Open Industry Project.app"
    main = app / "Contents" / "MacOS" / "oip-native"
    main.parent.mkdir(parents=True)
    main.write_text("main")
    (app / "Contents" / "Info.plist").write_bytes(plistlib.dumps({"CFBundleExecutable": "oip-native"}))
    for suffix in SUFFIXES:
        name = f"Open Industry Project {suffix}"
        contents = app / "Contents" / "Frameworks" / f"{name}.app" / "Contents"
        (contents / "MacOS").mkdir(parents=True)
        (contents / "MacOS" / name).write_text("main")
        (contents / "MacOS" / name).chmod(0o755)
        (contents / "Info.plist").write_bytes(plistlib.dumps(
            {"CFBundleExecutable": name, "CFBundleName": name, "CFBundleIdentifier": f"id.{suffix}"}))
    return app


def run(app: Path) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, str(ROOT / "tools" / "mac_app_helpers.py"), str(app)],
                          capture_output=True, text=True)


@pytest.mark.parametrize("suffix", SUFFIXES)
def test_helper_has_the_name_chromium_looks_for(tmp_path, suffix):
    app = make_app(tmp_path)
    assert run(app).returncode == 0
    # CEFは「本体の実行ファイル名 + Helper」を探す（libcef/common/util_mac.mm の GetChildProcessPath）。
    name = f"oip-native {suffix}"
    contents = app / "Contents" / "Frameworks" / f"{name}.app" / "Contents"
    assert os.access(contents / "MacOS" / name, os.X_OK)
    info = plistlib.loads((contents / "Info.plist").read_bytes())
    assert info["CFBundleExecutable"] == name
    assert info["CFBundleIdentifier"] == f"id.{suffix}"


def test_second_run_changes_nothing(tmp_path):
    app = make_app(tmp_path)
    run(app)
    before = sorted(str(p) for p in app.rglob("*"))
    assert run(app).returncode == 0
    assert sorted(str(p) for p in app.rglob("*")) == before


def test_not_an_app_is_an_error(tmp_path):
    r = run(tmp_path / "なし.app")
    assert r.returncode == 2
    assert "なし.app" in r.stderr
