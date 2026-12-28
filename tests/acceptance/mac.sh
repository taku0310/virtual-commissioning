#!/usr/bin/env bash
# Mac 1台の構成（mac.env と compose.mac.yml）の試験。MacのOIPと同じように、127.0.0.1 に開けた口からつなぐ。
# 画面なしのOIPで小型設備のシーンを3サイクル動かし、パネルも開けることを確かめる。
#
#   bash tests/acceptance/mac.sh
#
# 環境変数:
#   VC_SKIP_BUILD=1   イメージを作り直さない
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
OIP=vc-mac-oip
if [ "$(uname)" = Darwin ]; then
  # Docker Desktop の --network host は、設定しないとMac自身のネットワークにならない。
  OIP_NETWORK=(-p 127.0.0.1:8090:8090 -e OIP_TARGET=host.docker.internal:1502)
else
  # Linuxでは、127.0.0.1 に開けた口は、コンテナの普通のネットワークから届かない。
  OIP_NETWORK=(--network host -e OIP_TARGET=127.0.0.1:1502)
fi
compose() { docker compose --env-file mac.env -p vc-mac-test "$@"; }

if [ "${VC_SKIP_BUILD:-}" != 1 ]; then
  compose build
  docker build -f tools/oip-headless/Dockerfile -t vc-oip-headless:latest .
fi

cleanup() {
  local rc=$?
  if [ "$rc" -ne 0 ]; then
    compose logs --no-color --tail 100 || true
    docker logs --tail 50 "$OIP" || true
  fi
  docker rm -f "$OIP" >/dev/null 2>&1 || true
  compose down -v --remove-orphans || true
  exit "$rc"
}
trap cleanup EXIT

compose up -d --no-build
docker run -d --name "$OIP" "${OIP_NETWORK[@]}" \
  -e OIP_MODE=scene -e OIP_PROJECT=/app/machines/small-line/oip \
  -v "$ROOT/machines/small-line/oip:/app/machines/small-line/oip:ro" vc-oip-headless:latest >/dev/null

python3 - <<'PY'
import json, time, urllib.request

opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

def get(url):
    try:
        with opener.open(url, timeout=3) as r:
            return r.read()
    except OSError:
        return None

limit = time.monotonic() + 60
state = {}
while state.get("removed", 0) < 3:
    assert time.monotonic() < limit, f"60秒以内に3サイクル終わらない: {state}"
    time.sleep(0.5)
    state = json.loads(get("http://127.0.0.1:8090/state") or "{}")
assert get("http://127.0.0.1:8080/"), "パネルが開かない"
print(f"合格: 3サイクル、パネルの応答あり。計算の遅れは最大 {state['max_lag_ms']:.0f} ms")
PY
