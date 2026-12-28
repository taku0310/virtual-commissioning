#!/usr/bin/env bash
# 受け入れ試験。イメージを作り、試験用の bridge ネットワークで compose.yml を起動して試す。
#
#   bash tests/acceptance/run.sh [pytest の引数]
#
# 環境変数:
#   VC_AT01_SECONDS   AT-01 で接続を見張る秒数（既定 60）
#   VC_SKIP_BUILD=1   イメージを作り直さない
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
export VRIO_NETWORK=vc_test_net
export COMPOSE_PROJECT_NAME=vc-test
export COMPOSE_FILE=compose.yml:tests/acceptance/oip.compose.yml

if git submodule status --recursive | grep -q '^-'; then
  echo "サブモジュールが取得されていません。git submodule update --init --recursive を実行してください。" >&2
  exit 1
fi

if [ "${VC_SKIP_BUILD:-}" != 1 ]; then
  docker compose --profile oip build
fi

# シーンと、画面なしのOIPの試験。仮想リモートI/Oは使わない。
docker run --rm --network none -v "$ROOT/machines/small-line/oip:/app/machines/small-line/oip:ro" \
  vc-oip-headless:latest node --test 'tools/oip-headless/test/*.test.mjs'

created_network=
cleanup() {
  local rc=$?
  if [ "$rc" -ne 0 ]; then
    docker compose --profile oip logs --no-color --tail 200 || true
  fi
  docker compose --profile oip down -v --remove-orphans || true
  if [ -n "$created_network" ]; then
    docker network rm "$VRIO_NETWORK" >/dev/null || true
  fi
  exit "$rc"
}
trap cleanup EXIT

if ! docker network inspect "$VRIO_NETWORK" >/dev/null 2>&1; then
  if ! docker network create --subnet 192.168.250.0/24 --gateway 192.168.250.254 "$VRIO_NETWORK" >/dev/null; then
    echo "試験用ネットワークを作れません。同じアドレス範囲の vrio_net などがあるなら、止めて消してから試してください。" >&2
    exit 1
  fi
  created_network=1
fi

python3 -m pytest tests/acceptance -v -p no:cacheprovider "$@"
