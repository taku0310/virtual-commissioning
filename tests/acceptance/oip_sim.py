"""画面なしのOIP（tools/oip-headless/server.mjs）を、HTTPで操作する。"""
from __future__ import annotations

import json
import urllib.request

OIP_URL = "http://192.168.250.20:8090"
TIMEOUT_S = 2

# 試験対象は手元のコンテナなので、プロキシを通さない。
_opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


class OipSim:
    def __init__(self, url: str = OIP_URL):
        self._url = url

    def _call(self, method: str, path: str, body: dict | None = None) -> dict:
        data = None if body is None else json.dumps(body).encode()
        request = urllib.request.Request(self._url + path, data=data, method=method)
        with _opener.open(request, timeout=TIMEOUT_S) as r:
            return json.load(r)

    def state(self) -> dict:
        return self._call("GET", "/state")

    def ready(self) -> bool:
        """起動して、HTTPに答えるか。"""
        try:
            self.state()
        except OSError:
            return False
        return True

    def commands_on(self) -> list[str]:
        return [name for name, on in self.state()["commands"].items() if on]

    def events(self, start: int = 0) -> list[dict]:
        """起きた順の、信号の変化と、投入（spawned）と排出（removed）。"""
        return self._call("GET", f"/events?from={start}")["events"]

    def set_door(self, closed: bool) -> None:
        self._call("POST", "/door", {"closed": closed})

    def set_inputs(self, *addresses: str) -> None:
        """挙げた番地をON、残りの入力を全部OFFにする。"""
        self._call("POST", "/inputs", dict.fromkeys(addresses, True))
