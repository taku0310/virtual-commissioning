"""受け入れ試験の対象（compose.yml のコンテナ）を起動・停止・操作する。"""
from __future__ import annotations

import json
import os
import subprocess
import time
import urllib.request
from pathlib import Path
from typing import Callable

ROOT = Path(__file__).resolve().parents[2]
IO_HOST = "192.168.250.1"
PANEL_URL = f"http://{IO_HOST}:8080"
IO_SERVICES = ("eic202-line1-adapter", "eic202-line1-service")
PLC_SERVICE = "softplc"
OIP_SERVICE = "oip"

# 試験対象は手元のコンテナなので、プロキシを通さない。
_opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def wait_until(pred: Callable[[], object], timeout_s: float, what: str, interval_s: float = 0.02) -> float:
    """pred() が真になるまで待ち、かかった秒数を返す。間に合わなければ失敗にする。"""
    t0 = time.monotonic()
    while not pred():
        if time.monotonic() - t0 > timeout_s:
            raise AssertionError(f"{timeout_s}秒以内に起きなかった: {what}")
        time.sleep(interval_s)
    return time.monotonic() - t0


def panel_state() -> dict:
    with _opener.open(PANEL_URL + "/api/state", timeout=2) as r:
        return json.load(r)


def set_override(address: int, enabled: bool, value: bool = False) -> None:
    """パネルから、PLC入力を1点だけ強制する（センサーの固着のまね）。"""
    req = urllib.request.Request(
        f"{PANEL_URL}/api/inputs/{address}/override",
        data=json.dumps({"enabled": enabled, "value": value}).encode(),
        headers={"Content-Type": "application/json"}, method="POST")
    with _opener.open(req, timeout=2) as r:
        assert json.load(r) == {"ok": True}


def _adapter_alive() -> bool:
    try:
        return panel_state()["status"]["adapter_alive"]
    except OSError:
        return False


class Stack:
    def __init__(self, input_timeout_ms: int, oip_mode: str = "scene"):
        self._env = {**os.environ, "VRIO_INPUT_TIMEOUT_MS": str(input_timeout_ms), "OIP_MODE": oip_mode}

    def _compose(self, *args: str, timeout: float = 60) -> subprocess.CompletedProcess:
        return subprocess.run(["docker", "compose", "--profile", "oip", *args], cwd=ROOT, env=self._env,
                              capture_output=True, text=True, timeout=timeout)

    def _run(self, *args: str) -> None:
        r = self._compose(*args)
        assert r.returncode == 0, f"docker compose {' '.join(args)}: {r.stderr}"

    def up(self, *services: str) -> None:
        """挙げたサービスを起動する。仮想リモートI/Oがあれば、応答するまで待つ。"""
        self._run("up", "-d", "--no-build", *services)
        if set(services) & set(IO_SERVICES):
            wait_until(_adapter_alive, 30, "仮想リモートI/Oの起動", 0.2)

    def down(self) -> None:
        self._run("down", "-v", "--remove-orphans", "-t", "2")

    def logs(self) -> str:
        """全コンテナのログの終わりの部分。down() のあとでは取れない。"""
        return self._compose("logs", "--no-color", "--tail", "200").stdout

    def kill(self, *services: str) -> None:
        self._run("kill", *services)

    def start(self, service: str) -> None:
        self._run("start", service)

    def plc_status(self) -> dict:
        """代役PLCの状態（softplc --status の JSON）。コンテナに入れないなど、JSON が読めなければ空。

        代役PLCの準備前は、空ではなく、role が null で error のある値になる。
        終了コードは見ない（接続がそろわない間は0にならない）。
        """
        r = self._compose("exec", "-T", PLC_SERVICE, "softplc", "--status", timeout=10)
        try:
            return json.loads(r.stdout)
        except ValueError:
            return {}

    def plc_online(self) -> bool:
        return self.plc_status().get("devices") == {"online": 1, "total": 1}

    def _plc_watch_once(self) -> subprocess.CompletedProcess:
        return self._compose("exec", "-T", PLC_SERVICE, "softplc-watch", "--once", timeout=10)

    def plc_recording(self) -> bool:
        """代役PLCの記録に今の状態が出るか（softplc-watch --once の終了コードが0）。"""
        return self._plc_watch_once().returncode == 0

    def plc_record(self) -> list[dict]:
        """代役PLCの記録（softplc-watch --once の各行）。読めなければ失敗にする。"""
        r = self._plc_watch_once()
        # 読めない理由は、標準出力に JSON の行で出る。
        assert r.returncode == 0, f"softplc-watch --once: 終了コード {r.returncode}: {r.stdout}{r.stderr}"
        return [json.loads(line) for line in r.stdout.splitlines()]
