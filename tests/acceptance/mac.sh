#!/usr/bin/env bash
# Mac 1台の構成（mac.env）の試験。仮想リモートI/O、代役PLC、OIPの画面を起動し、
# ブラウザを人と同じように操作して、20サイクル、ドアの開け閉め、画面を閉じたときの停止を確かめる。
# Playwright とそのChromiumが要る（tests/acceptance/web.cjs が require('playwright') で使う）。Linuxで動かす。
#
#   bash tests/acceptance/mac.sh
#
# 環境変数:
#   VC_SKIP_BUILD=1   イメージを作り直さない
#   WEB_CYCLES、WEB_SHOTS   web.cjs を参照
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
compose() { docker compose --env-file mac.env -p vc-mac-test "$@"; }

if [ "${VC_SKIP_BUILD:-}" != 1 ]; then
  compose build
fi

# 画面の配信と、通信の中継の試験
docker run --rm --network none vc-oip-web:latest node --test 'test/*.test.mjs'

cleanup() {
  local rc=$?
  if [ "$rc" -ne 0 ]; then
    compose logs --no-color --tail 100 || true
  fi
  compose down -v --remove-orphans || true
  exit "$rc"
}
trap cleanup EXIT

compose up -d --no-build
node tests/acceptance/web.cjs
