# VC環境 2段目「動かす」実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 小型設備のOIPのシーンを代役PLCの指令で動かし、20サイクル、センサーの固着、途中の停止を、CIが画面なしで毎回確かめられるようにする。

**Architecture:** OIPを固定した版でサブモジュールにし、そのままのコードを、画面なしのプログラム（Node.js、コンテナ）から読み込んで動かす。シーンと自作の部品は `machines/small-line/oip/` に1組だけ置き、CIとデスクトップ版の両方で使う。仮想リモートI/Oには、センサー値の書き込みが途切れたらPLCとの接続をやめる設定を足す。

**Tech Stack:** Node.js 24、OIP deb79df（vite の SSR 読み込み）、OIP Script、Python 3.12、pytest、C11、OpENer、Docker Compose、GitHub Actions（ubuntu、macos-15）

**Spec:** `docs/superpowers/specs/2026-12-28-vc-stage2-move-design.md`

## Global Constraints

- `parts/oip` は `deb79df9389125d871fca67e8456a0536915f89c` に固定する。shallow で追加し、改造しない。
- `softplc-io-sim` に、小型設備の信号名や番地を足さない。新しい設定の既定は「切」で、切のときの動きは今と変えない。
- 書き込みが途切れたと見なす時間は1000 ms。環境変数の名前は `VRIO_INPUT_TIMEOUT_MS`、0 が「切」。まとめ役の既定は1000。書き込みが500 ms続くまでPLCとの接続を許さず、書いていた相手が通信を閉じたらすぐ接続をやめる。
- 試験用PLCプログラムと信号の割り付けは変えない。
- CIの試験とデスクトップ版で、同じ `machines/small-line/oip/` を使う。
- コンベアは 0.5 m/s、シリンダは片道1秒、信号は0.5秒以上続ける、計算は60 Hzで実時間に合わせる。
- 合否は時刻でなく順序で決める。受け入れ試験は、CI全体で15分以内を目標にする。
- 生成物は手で編集しない。期待値は決め打ちの値で書く。通信には必ずタイムアウトを付ける。
- 有償ソフトとGPLv3のソフトを使わない。Debian の配布サーバー（deb.debian.org）に頼らない。
- 部品の変更はブランチ `claude/gifted-keller-nzmheg` で行い、PRにする。向き先は `claude/tender-pascal-sa3jfr`。マージはユーザーが行う。
- 1段目の PR #1 がマージされるまで、2段目のコミットをまとめ役のリモートに送らない。

## Review Focus

1. 仮想リモートI/Oの中のサービスだけが落ちる → 書き込みがないのと同じに扱い、PLCとの接続をやめる（Task 2 `test_service_stopped_drops_connection`）。
2. 書き込む値が前回と同じ、または全部0 → 書き込みがあったと数え、接続を保つ（Task 2 `test_same_value_writes_keep_connection`）。
3. 設定に数字でない値や負の値が入る → 「切」と見なさず、理由を出して起動をやめる（Task 2 `timeout_parse`）。
4. OIPが先に起動し、仮想リモートI/Oが後から来る → つながるまで試し続け、つながったら動く（Task 5 `test_oip_started_first`）。
5. I/Oリストの番地を1つ変えて、シーンを直し忘れる → QUICKの検査が、信号名を示して失敗する（Task 4 `test_changed_address_is_reported`）。

## ファイル

| ファイル | 役目 |
|---|---|
| `parts/oip` | OIPのサブモジュール |
| `tools/oip-headless/sim.mjs` | プロジェクトを読み込み、1コマずつ進める。通信を知らない |
| `tools/oip-headless/link.mjs` | OIPのModbusクライアントと、NodeのTCPをつなぐ |
| `tools/oip-headless/server.mjs` | 実時間のループと、試験用のHTTPの口 |
| `tools/oip-headless/test/` | 上の3つとシーンの試験（`node --test`） |
| `tools/oip-headless/Dockerfile` | `node:24` のイメージ |
| `softplc-io-sim`: `adapter/app/vrio_link.{h,c}` | 書き込みが続いているか、途切れたか、相手が閉じたかの判定。時計も共有メモリも知らない |
| `softplc-io-sim`: `adapter/patches/0002-*.patch` | 新しい接続を断る口 |
| `machines/small-line/oip/` | OIPのプロジェクト。`project.json`、`scene.json`、`parts/`、`signals.csv` |
| `machines/small-line/vrio.env` | 仮想リモートI/Oの設定の、この設備での既定値 |
| `tools/check_scene.py` | I/Oリストとシーンの番地の照合 |
| `tests/acceptance/oip.compose.yml` | 画面なしのOIP（試験のときだけ） |
| `tests/acceptance/oip_sim.py` | HTTPの口を呼ぶ道具 |
| `.github/workflows/oip-desktop-app.yml`、`at04-repeat.yml` | Mac用アプリ作り、AT-04の5回くり返し |
| `compose.mac.yml`、`mac.env`、`tests/acceptance/mac.sh` | Mac 1台で全部を動かす構成と、その試験 |
| `docs/oip-desktop.md`、`docs/test-records/at04-desktop.md` | 手順書と記録 |

---

### Task 1: OIPをつなぎ、144点を読み書きする（設計書 8、10 AT-02）

設計の一番の賭けなので最初に行う。Step 5 がだめなら止まり、設計を見直す。

**Files:**
- Create: `.gitmodules` の `parts/oip`、`tools/oip-headless/{link,server}.mjs`、`Dockerfile`、`test/link.test.mjs`、`tests/acceptance/{oip.compose.yml,oip_sim.py,test_at02_oip.py}`
- Modify: `tests/acceptance/{run.sh,conftest.py}`、`requirements-dev.txt`（変更が要るときだけ）

**Interfaces:**
- Produces: `link.mjs` `openLink(ours, tags: {name, type}[], {host, port}) -> {write(values), commands(): Record<string, boolean>, connected(): boolean, driven: string[], close()}`。中身は `modbusClientFromTags`、`ExternalPlcClientSession`、`scripts/lib/plc-io-host.mjs` の `nodePlcIoHost`。
- Produces: HTTP（ポート8090）。`GET /state` → `{mode, connected, commands, max_lag_ms}`。`POST /inputs`（points だけ）本文 `{"%IX0.0": true, ...}`、書かれていない点はOFF。
- Produces: 環境変数 `OIP_MODE`（`points` か `scene`）、`OIP_TARGET`（既定 `192.168.250.1:502`）。
- Produces: `oip_sim.OipSim(url)` の `state() -> dict`、`set_inputs(*addresses: str)`。fixture `oip_points`。コンテナのIPは 192.168.250.20。サービス名は `oip`、composeのprofileは `oip`。

- [x] **Step 1:** サブモジュールを追加する（`shallow = true`）。`git -C parts/oip rev-parse HEAD` が固定の版と一致し、`python3 scripts/check.py --quick` が終了コード0
- [x] **Step 2: 失敗する試験を書く**（`link.test.mjs`。相手は `scripts/lib/modbus-tcp-listen.mjs` を使った試験用サーバー）
  - `%IX1.0` だけON → FC16で先頭0、5語、`[0x0100, 0, 0, 0, 0]` が届く
  - サーバーのFC4の値 `[0x0004, 0, 0, 0]` → `commands()['%QX0.2'] === true`、ほかの63点は `false`
  - サーバーを止めると、1.5秒以内に64点とも `false`
- [x] **Step 3:** `node --test tools/oip-headless/test/link.test.mjs`。Expected: `link.mjs` がないため失敗
- [x] **Step 4:** `link.mjs` と、points の `server.mjs` を書く。同じコマンドが3件合格
- [x] **Step 5: 本物につなぐ。** `test_at02_oip.py`（`Scanner` をPLCの代わりに使う）
  - `test_inputs_one_by_one`: 80点を1点ずつON。スキャナに届く10バイトが、その点と固定の1点（番号4）だけON
  - `test_outputs_one_by_one`: 64点を1点ずつON。`commands` で、その点だけが `true`
  - `test_latency`: 100回の切り替えで、`set_inputs` を呼んでからスキャナに届くまで最大100 ms以内
  - Run: `bash tests/acceptance/run.sh -k at02`。Expected: 1段目の3件と合わせて6件合格
- [x] **Step 6:** イメージの作り方を決める。`npm ci` はOIPの `package-lock.json` のまま行い、`apt-get` を使わない。`run.sh` は `oip` のイメージも作り、`VC_SKIP_BUILD=1` に従う
- [x] **Step 7:** コミット「画面なしのOIPで144点を読み書きする」

### Task 2: 書き込みが途切れたらPLCとの接続をやめる（設計書 7。softplc-io-sim）

**Files:**
- Create: `adapter/app/vrio_link.{h,c}`、`adapter/patches/0002-refuse-connections.patch`、`adapter/tests/test_link.c`、`tests/integration/{test_input_timeout,itest_support}.py`、まとめ役の `tests/acceptance/test_quick_restart.py`
- Modify: `adapter/app/{vrio_app.c,vrio_shm.h,vrio_shm.c,CMakeLists.txt}`、`adapter/CMakeLists.txt`、`service/vrio_service/{shm,iostate,modbus}.py`、`tools/vrio_gen/emit.py`、`docs/shm-layout.md`、`README.md`、`tests/integration/docker-compose.test.yml`

**Interfaces:**
- Produces: 共有メモリ offset 180 の u32 `input_writes`。serviceが、受け付けたModbusの書き込み（FC5/15/16）1回ごとに+1する。パネルの操作は数えない。断った書き込みも数えない。`layout_version` は1のまま。
- Produces: 共有メモリ offset 184 の u32 `writer_disconnects`。受け付けた書き込みを1回でもした相手が通信を閉じると、serviceが+1する。
- Produces: `int vrio_link_parse_timeout(const char *text, uint32_t *ms)`（NULLと空は0。0〜3600000以外は-1）、`void vrio_link_init(VrioLink *, uint32_t timeout_ms, uint32_t count, uint32_t disconnects)`、`bool vrio_link_update(VrioLink *, uint32_t count, uint32_t disconnects, uint64_t now_ms)`（接続してよければ true）、`VRIO_LINK_SETTLE_MS` は500
- Produces: パッチが呼ぶ `bool VrioAcceptsConnections(void)`（`vrio_app.c`）。false なら Forward Open に一般ステータス0x01、拡張ステータス0x0113を返す。
- Produces: 生成するcomposeのadapterに `VRIO_INPUT_TIMEOUT_MS: "${VRIO_INPUT_TIMEOUT_MS:-0}"`

判定をadapter側に置くのは、serviceが落ちたときにも効かせるためである。

- [x] **Step 1:** 既定ブランチの最新（`23aa89f`）から、同名の作業ブランチを作り直す
- [x] **Step 2: 失敗するCの試験を書く**
  - `timeout_parse`: `NULL`→0、`""`→0、`"1000"`→1000、`"-1"`、`"1s"`、`"3600001"`→-1
  - `disabled_always_true`: timeout 0 なら、回数が変わらなくても、相手が閉じても true
  - `refuses_until_first_write`: timeout 1000、回数5で開始 → 同じ5では false、6になった直後もまだ false
  - `waits_until_writes_have_lasted`: t=2000 から書き続ける → t=2499 は false、t=2500 は true
  - `single_write_is_not_enough`: 1回だけ書いて黙る → 500 msたっても false
  - `expires`: 最後の書き込みが t=2500 → t=3499 は true、t=3500 は false
  - `waits_again_after_a_stop`: 途切れたあとの書き込みも、また500 ms続くまで false
  - `drops_when_writer_disconnects`: 切断の回数が変わると、すぐ false。別の相手が書き始めても、500 ms続くまで false
  - `count_wraps`: 0xFFFFFFFF → 0 も書き込みと数える
- [x] **Step 3:** `cmake -S adapter -B build-unit && cmake --build build-unit`。Expected: `vrio_link.h` がないため失敗
- [x] **Step 4:** `vrio_link.c` を書き、`ctest --test-dir build-unit` が合格
- [x] **Step 5: 失敗するPythonの試験を書く。** `test_modbus_write_counted`（FC15とFC16で+1ずつ）、`test_rejected_write_not_counted`、`test_panel_write_not_counted`、`test_writer_disconnect_counted_once`、`test_disconnect_without_accepted_write_not_counted`、生成物の `test_compose_input_timeout`（上の1行が、adapterにだけある）。失敗を見てから書き、`python -m pytest -q` が全部合格
- [x] **Step 6: 失敗する統合試験を書く。** 今の試験は「切」のまま残し、`VRIO_INPUT_TIMEOUT_MS=1000` で動かす2台目の機器を試験用composeに足す
  - `test_refused_before_first_write`: Forward Open が 0x01 / 0x0113 で断られ、1回書いただけでも断られる。書き続けると、0.8秒後には開ける
  - `test_dropped_when_writes_stop`: 最後の書き込みから2秒以内に、`conn_state` がRunでなくなり、出力が全部OFF
  - `test_same_value_writes_keep_connection`: 全部0を100 msごとに3秒書く間、`forward_open_count` が変わらない
  - `test_service_stopped_drops_connection`: serviceだけ止めると、2秒以内にスキャナの受信が止まる
  - `test_quick_restart_of_writer_drops_connection`: 書く相手がすぐつなぎ直しても、0.5秒以内に出力が全部OFFになる。書き続けると、また接続できる
  - まとめ役の `test_quick_restart_does_not_reset_fault`: 異常で止まっているとき、相手がすぐつなぎ直しても、ドアを開けて閉めるまで動かない
- [x] **Step 7:** パッチと `vrio_app.c` を書く。`HandleApplication()` で判定し、false に変わったときに1回 `CloseAllConnections()` を呼び、理由を1行出す。`scripts/itest.sh` が全部合格（既存の16件を含む）
- [x] **Step 8:** 書き方の説明を `README.md` と `docs/shm-layout.md` に足し、コミットして下書きPRを作る。ユーザーにマージをお願いする。以降は、マージ前の版をサブモジュールで指して進める

### Task 3: シーンと自作の部品（設計書 6、8）

**Files:**
- Create: `machines/small-line/oip/{project.json,scene.json,parts/**}`、`tools/oip-headless/sim.mjs`、`tools/oip-headless/test/scene.test.mjs`
- Modify: `tools/oip-headless/server.mjs`

**Interfaces:**
- Produces: `sim.mjs` `openSim(projectDir) -> Promise<Sim>`。`Sim`: `tags: {name, type}[]`、`step(commands)`、`sensors(): Record<string, boolean>`、`setDoor(closed: boolean)`、`doorClosed(): boolean`、`counts(): {spawned, removed}`、`events: {step, name, value}[]`（センサーの変化と `spawned`、`removed`）、`dispose()`
- Produces: `scene` のときのHTTP。`GET /state` に `sensors`、`spawned`、`removed`、`door_closed` を足す。`GET /events?from=N`。`POST /door` 本文 `{"closed": bool}`
- Produces: 部品のID: `conveyor`、`eye-present`、`eye-stopper`、`stopper`、`cylinder`、`door`、`lamp`、`feeder`、`exit`。自作の部品は `vc.cylinder`、`vc.feeder`。緑ランプは標準の push-button のランプ（`lampTag`、点灯元はPLC）を使う。標準の stack-light は整数を受けるため使わない

- [x] **Step 1: 失敗する試験を書く**（通信なし。指令は試験が直接与え、60コマを1秒と数える）
  - 指令が全部OFFで1秒 → ワークが1個だけあり、`%IX0.0`、`%IX0.2`、`%IX1.0` がON、`%IX0.1`、`%IX0.3` がOFF。さらに30秒置いても `spawned` は1
  - `%QX0.0` と `%QX0.2` をON → 在荷がOFFになり、ストッパ位置がON。60秒置いても `removed` は0
  - `%QX0.1` をON → 上限がOFF、0.9〜1.1秒で下限がON。OFFで、同じ時間で上限に戻る。下げても、ワークの位置は1 mm以上動かない
  - `%QX0.2` をOFF、`%QX0.0` をON → ストッパ位置がOFFになってから0.5秒以内に `removed` が1
  - コンベアを止める → `spawned` が2。在荷がONのまま0.5秒以上続く
  - `setDoor(false)` → `%IX1.0` がOFF、`setDoor(true)` でON。同じ指示を2回出しても動かない
- [x] **Step 2:** `node --test tools/oip-headless/test/scene.test.mjs`。Expected: `sim.mjs` がないため失敗
- [x] **Step 3:** `sim.mjs` を書く。`scripts/lib/projectLibrary.mjs` の `loadProject` でプロジェクトを読み、`SimWorld` を60 Hzで作る。ドアは `world.usePart('door')`
- [x] **Step 4:** 部品とシーンを書く。シリンダは `positionDrive`（`commandTagParam`、`travelTimeParam`、`atMinTagParam`、`atMaxTagParam`）、投入は `spawner` の `runFrom` と `zoneSensor`。同じ試験が全部合格
- [x] **Step 5:** `cd parts/oip && npm run validate-project -- ../../machines/small-line/oip --strict` が終了コード0（読み込みのときに直された箇所がない）
- [x] **Step 6:** `server.mjs` に scene を足す。`parts/oip` の道具で画面の画像を1枚作り、配置を目で確かめる。作れなければ、その旨を記録して Task 6 で確かめる
- [x] **Step 7:** コミット「小型設備のOIPシーンと自作の部品」

### Task 4: 番地の検査と、設備の既定値（設計書 6.1、7、11 保守性）

**Files:**
- Create: `tools/check_scene.py`、`machines/small-line/oip/signals.csv`、`machines/small-line/vrio.env`、`tests/machine/test_check_scene.py`
- Modify: `compose.yml`、`.env.example`、`machines/small-line/generated/**`（道具で作り直す）、`scripts/check.py`、`tests/acceptance/{conftest,stack}.py`

**Interfaces:**
- Consumes: Task 3 の部品ID、`modbus_map.csv` の `name`、`fixed`、`oip_address`
- Produces: `signals.csv` の列は `signal,part,param`。`check_scene.py MACHINE` の終了コードは、0が一致、1が食い違い、2が読めない
- Produces: `Stack(input_timeout_ms: int)`。fixture `io_only` と `full_stack` は0、新しい `oip_stack` は1000で、画面なしのOIPも起動する

- [x] **Step 1: 失敗する試験を書く**（設備フォルダの写しを壊して確かめる）
  - `test_repository_matches`: 今の設備は終了コード0
  - `test_changed_address_is_reported`: 表の `S_WORK_STOPPER` を `%IX0.5` に変える → 1。出力に `S_WORK_STOPPER`、`%IX0.5`、`%IX0.1`
  - `test_missing_signal`: `signals.csv` から `Y_LAMP_GREEN` を消す → 1。固定の `S_ESTOP_OK` は、なくても報告しない
  - `test_unlisted_address`: シーンに `%QX3.0` を足す → 1
  - `test_default_input_timeout`: `docker compose config` のadapterの値が `"1000"`。環境変数で0を渡すと `"0"`
- [x] **Step 2:** `python3 -m pytest -q tests/machine`。Expected: 新しい試験だけ失敗
- [x] **Step 3:** 道具を書き、`compose.yml` の `include` に `env_file: machines/small-line/vrio.env`（`VRIO_INPUT_TIMEOUT_MS=1000`）を足す。`.env.example` に、パネルだけで使うときは0にすると書く。全部合格
- [x] **Step 4:** `check_scene.py` を `QUICK` に、`node --test`（コンテナの中）を受け入れ試験の前に `FULL` へ登録する。`python3 scripts/check.py --quick` が60秒未満で終了コード0
- [x] **Step 5:** 1段目の受け入れ試験9件が、設定を0にして合格。コミット「シーンの番地の検査と、入力の監視時間」

### Task 5: 連続運転と、止まったときの試験（設計書 10、11）

**Files:**
- Create: `tests/acceptance/{test_at04_cycles,test_at05_faults}.py`、`.github/workflows/at04-repeat.yml`

**Interfaces:**
- Consumes: `oip_stack`、`OipSim`、`set_override`、`ONE_CYCLE`（1段目の `test_cycles.py`）

- [x] **Step 1: AT-04 を書いて動かす。** `test_at04_20_cycles`: `removed` が20になるまで待ち（制限240秒）、20個目の `removed` までの履歴を見る。センサーの変化が `ONE_CYCLE` と同じ順で20回、`spawned` が20回、`removed` が20回。`max_lag_ms` を測った値として出す
- [x] **Step 2: AT-05 を書いて動かす**
  - `test_stuck_cylinder_down`: 上限がONのとき下限（番号3）をONに強制 → 1秒以内に全出力OFF
  - `test_stuck_stopper_eye`: ストッパ位置（番号1）をOFFに強制 → 搬送の開始から9.5〜11秒で全出力OFF
  - `test_io_stopped`: adapterとserviceを強制終了 → OIPの `commands` が1.5秒以内に全部 `false`
  - `test_oip_stopped`: OIPを強制終了 → 2秒以内に全出力OFF。起動し直して接続が戻っても、3秒間OFFのまま。ドアを開けて閉めると、`removed` が1増える
  - `test_io_restarted`: 仮想リモートI/Oを起動し直しても、ドアの開け閉めまで全出力OFF（1段目の持ち越し）
- [x] **Step 3: 起動の順番。** `test_oip_started_last`: 先に起動した5秒間、PLCの `online` は0。OIPを起動すると30秒以内にコンベアが動く。`test_oip_started_first`: OIPだけ先に起動して5秒 → `connected` は `false` で動き続け、残りを起動すると30秒以内にコンベアが動く
- [x] **Step 4:** 試験が本物を見ていることを確かめる。設定を0にすると `test_oip_stopped` が失敗することを1回見て、戻す
- [x] **Step 5:** `at04-repeat.yml`: 手動の起動と、このファイルの変更で動き、AT-04を5回続けて行う。手動の起動は `main` に入るまで使えないため、変更でも動くようにする
- [x] **Step 6:** `python3 scripts/check.py` が終了コード0。コミットして、新しい下書きPR（PR #1 のマージ後）に送る。CIの `check` が15分以内、`at04-repeat` が5回とも合格

### Task 6: デスクトップ版（設計書 9）

**Files:**
- Create: `.github/workflows/oip-desktop-app.yml`、`docs/oip-desktop.md`、`docs/test-records/at04-desktop.md`、`tools/mac_app_helpers.py`、`tests/machine/test_mac_app_helpers.py`、`tools/oip-mac/sandbox_init.c`

- [x] **Step 1:** `oip-desktop-app.yml` を書く。`macos-15`（arm64）、Node 24、`parts/oip` で `npm ci`、`npm run native:build`。実行ファイルがarm64で、署名が壊れていないことを確かめ、`ditto` でまとめる。手動の起動と、このファイルか `parts/oip` の変更で動く。権限は `contents: read` だけ、秘密の値は使わない。成果物は90日残す
  - **追加（2026-12-29）:** できたアプリは、Macで起動直後に落ちた。OIPが付ける子アプリの名前（`Open Industry Project Helper`）が、Chromiumが探す名前（`oip-native Helper`）と違うためである。`parts/oip` は改造せず、`mac_app_helpers.py` で正しい名前の写しを足す。OIPは子アプリに保護（サンドボックス）もかけず、子アプリが落ち続けるので、`sandbox_init.c` を実行ファイルにつないで補う。作ったあとに20秒起動し、落ちないことも確かめる
- [ ] **Step 2:** `oip-desktop-app.yml` の実行が成功し、`oip-macos-arm64` の成果物ができる
- [x] **Step 3:** 手順書を書く。入手、公証がないアプリの開き方、プロジェクトの開き方、接続先（OIPがPLCに読みに行く方式、Mac 1台なら `127.0.0.1` と `1502`、設備のネットワークなら `192.168.250.1` と `502`、先頭の番地は入出力とも0。この設定はプロジェクトに保存されない）、9章の確認項目、一時停止を使わないこと、止まったときの直し方
- [x] **Step 4:** 記録の用紙に、確認項目と記入欄を書く。結果は空欄で「未実施」とする。コミット
- [ ] **Step 5（ユーザー）:** M1 Macで確認し、結果を伝える。それを記録に書く

### Task 7: 仕上げ

- [x] **Step 1:** README（起動の手順、OIPの使い方、`.env`）と、CLAUDE.md の「言語・ビルド・テスト」を直す
- [ ] **Step 2:** `softplc-io-sim` のPRがマージされたら、サブモジュールをマージ後の版にし、受け入れ試験をやり直す
- [x] **Step 3:** 別の担当による全体のレビュー（`/quality-review` の観点を含む）を受け、直す
- [ ] **Step 4:** 台帳のR1、R2の書き直しを提案する。決めるのはユーザー
- [ ] **Step 5:** PRの説明を直し、CIが全部成功していることを確かめる。Task 6 の Step 5 が残っていれば、2段目は「デスクトップ版は未確認」と報告する

### Task 8: Mac 1台で全部を動かす（設計書 9）

MacのDockerはmacvlanを使えないので、Dockerの中だけのネットワークに替え、口をMac自身にだけ開ける。GitHubのMacではDockerが動かないため、CIではarm64のLinuxで代わりに確かめる。

**Files:**
- Create: `compose.mac.yml`、`mac.env`、`tests/acceptance/mac.sh`
- Modify: `scripts/check.py`、`tests/hooks/test_check_py.py`、`.github/workflows/ci.yml`、`README.md`、`docs/oip-desktop.md`

**Interfaces:**
- Consumes: Task 5 の画面なしのOIP（`OIP_MODE=scene`、`OIP_TARGET`）
- Produces: `mac.env` を `.env` に写すと `compose.mac.yml` が重なる。Modbusは `127.0.0.1:1502`、パネルは `127.0.0.1:8080`

- [x] **Step 1:** `mac.sh` を書く。開けた口からシーンを動かし、60秒以内に3サイクル終わり、パネルが開けば合格
- [x] **Step 2:** `compose.mac.yml` と `mac.env` を書き、`bash tests/acceptance/mac.sh` が合格。`FULL` に足す
- [x] **Step 3:** `check.py` は、Linuxが要る検査をMacでは飛ばし、飛ばしたものを表示する。選び分けの試験を書く
- [x] **Step 4:** CIに、arm64のLinuxで `mac.sh` と `run.sh` を動かすジョブを足す。全部合格
- [x] **Step 5:** README と手順書に、Mac 1台での起動を書く
- [x] **Step 6（ユーザー）:** M1 Macで起動できることを確かめる
