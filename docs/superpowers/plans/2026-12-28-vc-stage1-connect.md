# VC環境 1段目「つなぐ」実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 1つの手順で仮想リモートI/Oと代役PLCを起動してつなぎ、OIPと同じModbusの読み書きで、144点と試験用サイクルを確かめられるようにする。

**Architecture:** 部品（`softplc-io-sim`、`soft-program-app`）には汎用の口だけを足す。設備に固有のもの（I/Oリスト、PLCプログラム、機器表）は `machines/small-line/` に置き、`compose.yml` で束ねる。受け入れ試験は、同じ `compose.yml` を bridge ネットワークで動かして行う。

**Tech Stack:** Python 3.12、pymodbus 3.16.2系、pytest、C11、CMake、Docker Compose（BuildKit）

**Spec:** `docs/superpowers/specs/2026-12-28-vc-stage1-connect-design.md`

## Global Constraints

- 部品のリポジトリに、小型設備の信号名や番地を足さない。
- 今あるコイル（FC1/5/15）、離散入力（FC2）、`demo_program` の動きを変えない。
- `modbus_map.csv` の今ある8列の名前、順序、意味を変えない。新しい列は末尾に足す。
- 機器表は `192.168.250.1  199  148  100  8  10  10000  2  clear`。
- IP は仮想リモートI/Oが 192.168.250.1、代役PLCが 192.168.250.10、ゲートウェイが 192.168.250.254。サブネットは 192.168.250.0/24。
- 生成物は手で編集しない。期待値は決め打ちの値で書く。通信には必ずタイムアウトを付ける。
- 有償ソフトとGPLv3のソフトを使わない。
- 部品の変更は、各リポジトリのブランチ `claude/gifted-keller-nzmheg` で行い、PRにする。`softplc-io-sim` のPRの向き先は `claude/tender-pascal-sa3jfr`、`soft-program-app` は `main`。
- PRのマージはユーザーが行う。

## Review Focus

1. OIPは使っていないビットも0で埋めて5レジスタ全部を書く → 固定値の信号（`S_ESTOP_OK`）は1のまま（Task 2 `test_fc16_all_zero_keeps_fixed`）。
2. レジスタの上位と下位のバイトを取り違える → 0x0100 はバイト1のビット0だけに届く（Task 2 `test_fc16_byte_order`）。
3. 起動の直後で、まだ一度もつながっていない → 異常を保持せずに待ち、つながったら動く（Task 6 `test_waits_before_first_connection`）。
4. 原因が残ったままドアを開け閉めする → 復帰しない（Task 6 `test_reset_refused_while_cause_remains`）。
5. ワークがストッパ位置に残ったまま復帰する → 搬送を飛ばして下降から始める（Task 6 `test_restart_with_work_at_stopper`）。

## ファイル

| ファイル | 役目 |
|---|---|
| `parts/softplc-io-sim`: `service/vrio_service/modbus.py`、`tools/vrio_gen/emit.py`、`__main__.py` | レジスタの読み書き、生成物の列とビルド元 |
| `parts/soft-program-app`: `include/softplc/user_program.h`、`examples/demo_register.c`、`src/app/softplc_main.c`、`CMakeLists.txt`、`docker/Dockerfile.softplc` | 外からプログラムを渡す口 |
| `machines/small-line/io_list/eic202-line1.yaml` | 信号の正本 |
| `machines/small-line/generated/` | `vrio_gen` の出力 |
| `machines/small-line/plc/line.h`、`line.c` | 1サイクルの論理。通信もプロセスイメージも知らない |
| `machines/small-line/plc/register.c` | プロセスイメージと `line` をつなぎ、登録する |
| `machines/small-line/plc/generated/signals.h` | 信号の位置（自動生成） |
| `machines/small-line/plc/tests/` | 論理の単体テスト |
| `machines/small-line/scanner-devices.conf`、`softplc.conf` | 代役PLCの設定 |
| `tools/gen_machine.py` | 生成をまとめて行う。`--check` で最新かを調べる |
| `compose.yml` | まとめて起動 |
| `tests/acceptance/` | 受け入れ試験、`run.sh`、模擬設備 `plant_stub.py` |

---

### Task 1: ひな形の準備

- [x] **Step 1:** ベース専用のものと、ベース自身の設計書と計画書を消す
- [x] **Step 2:** CLAUDE.md、README、台帳、`config/projects/virtual-commissioning.yaml`、`ruff.toml` を書く
- [x] **Step 3:** サブモジュール2つを、調査した版（`ba0621f`、`ba0c4d2`）で追加する
- [x] **Step 4:** `QUICK` に ruff、`FULL` に部品の単体テストを登録する。`python3 scripts/check.py` が終了コード0（softplc-io-sim 115件、soft-program-app 15件が合格）
- [x] **Step 5:** PR #1 に push する

### Task 2: softplc-io-sim のレジスタ読み書き（FR-02、03、12）

**Files:** Modify `service/vrio_service/modbus.py`、`README.md`（Modbus割付表の節）／ Test `tests/service/test_modbus.py`

**Interfaces:**
- Consumes: `IoState.modbus_input_bits()`、`output_bits()`、`set_modbus_inputs(addr, values)`
- Produces: FC3とFC16は保持レジスタ、FC4は入力レジスタ。レジスタ数は `(バイト数 + 1) // 2`。`bits_to_registers(bits: Sequence[bool]) -> list[int]`、`registers_to_bits(regs: Sequence[int]) -> list[bool]`

- [x] **Step 1: 失敗するテストを書く**（今ある `env` と `client` の fixture を使う。`shm.read_in()` は10バイト）

| テスト | 操作 → 期待値 |
|---|---|
| `test_fc16_byte_order` | FC16で0番に `[0x0100]` → `read_in()[0:2] == b"\x10\x01"`（0x10 は固定の `S_ESTOP_OK`） |
| `test_fc16_all_zero_keeps_fixed` | FC16で0番に `[0]*5` → `read_in() == b"\x10" + b"\0"*9` |
| `test_fc16_last_register` | FC16で4番に `[0x8001]` → `read_in()[8:10] == b"\x01\x80"` |
| `test_fc4_mirrors_outputs` | `write_out(b"\x81\x02" + b"\0"*5 + b"\x80")` のあと `poll_outputs()` → FC4の0〜3番が `[0x0281, 0, 0, 0x8000]` |
| `test_fc4_zero_when_outputs_invalid` | 同じ出力で `state.set_outputs_valid(False)` → `[0, 0, 0, 0]` |
| `test_fc3_shares_coils` | コイル10番をON → FC3の0番が `0x0400` |
| `test_register_range` | FC16で4番から2個、FC3で5番から1個、FC4で3番から2個 → どれも例外コード2。FC16が失敗したあと `read_in()` は変わらない |
| `test_fc16_is_one_shm_write` | `shm.write_in` を数える包みに替え、5レジスタを書く → 1回 |
| `test_unsupported_register_functions` | FC6、FC22、FC23 → 例外コード1 |
| `test_override_beats_register` | 0番のビットを強制ON、FC16で0 → `read_in()[0] & 1 == 1` |
| `test_odd_size_area` | 入力3バイトの共有メモリ。`[0xFFFF, 0xFFFF]` を書く → `read_in() == b"\xff\xff\xff"`、FC3は `[0xFFFF, 0x00FF]`（信号の定義がない空のCSVを使う） |

- [x] **Step 2:** `python -m pytest tests/service/test_modbus.py -q` → 新しいテストが失敗する（例外コード1が返る）
- [x] **Step 3:** `IoContext` に FC3、FC4、FC16 を足す。範囲はレジスタ単位で先に調べ、奇数バイトの最後の上位8ビットは書き込み前に捨てる。冒頭の説明文の「registers are not supported」を直す
- [x] **Step 4:** `python -m pytest -q` → 全件合格
- [x] **Step 5:** README の割付表の節に、レジスタの対応（FC3、FC4、FC16、ビットの位置の式、対応しない機能）を書く
- [x] **Step 6:** コミット `feat(service): serve IO as Modbus registers (FC3/FC4/FC16)`

### Task 3: softplc-io-sim の生成ツール（FR-04）

**Files:** Modify `tools/vrio_gen/emit.py`、`tools/vrio_gen/__main__.py`、`generated/`（生成し直す）、`README.md` ／ Test `tests/gen/test_emit.py`

**Interfaces:**
- Produces: CSVの列 `...,fixed,register,register_bit,oip_address`。`emit_compose(devices, build_context="..")`、`generate(io_dir, out_dir, build_context="..")`、コマンドの `--build-context PATH`

- [x] **Step 1: 失敗するテストを書く**

| テスト | 期待値 |
|---|---|
| `test_csv_register_columns` | 入力 byte 1 bit 2 → `register=0, register_bit=10, oip_address=%IX1.2`。出力 byte 7 bit 7 → `3, 15, %QX7.7`。入力 byte 9 bit 0 → `4, 8, %IX9.0` |
| `test_csv_addresses`（直す） | 列の並びは、今の8列のあとに `register, register_bit, oip_address` |
| `test_md_register_columns` | `S_DOOR_CLOSED` の行に `0.8` と `%IX1.0` がある。`Y_LAMP_GREEN` の行に `0.8` と `%QX1.0` がある |
| `test_build_context_default` | 省略時、全サービスの `build.context == ".."` |
| `test_build_context_option` | `--build-context ../../../parts/x` → 全サービスの `build.context` がその文字列。同じ引数の `--check` は0、引数なしの `--check` は1 |

- [x] **Step 2:** `python -m pytest tests/gen -q` → 新しいテストが失敗する
- [x] **Step 3:** 実装する。`register = byte // 2`、`register_bit = (byte % 2) * 8 + bit`
- [x] **Step 4:** `PYTHONPATH=tools python -m vrio_gen` で `generated/` を作り直し、`python -m pytest -q` → 全件合格
- [x] **Step 5:** README の「生成」に `--build-context` を書く
- [x] **Step 6:** コミット `feat(gen): add register and OIP address columns, --build-context` → push して下書きのPRを作る

### Task 4: soft-program-app の、外からプログラムを渡す口

**Files:** Create `include/softplc/user_program.h`、`examples/demo_register.c`、`tests/program_dir/{probe.c,signal.h}`、`tests/program_dir_check.sh` ／ Modify `src/app/softplc_main.c`、`CMakeLists.txt`、`docker/Dockerfile.softplc`、`README.md`（Writing a program の節）、`.github/workflows/ci.yml`

**Interfaces:**
- Produces: `plc_status_t softplc_register_programs(plc_runtime_t *rt);`。CMakeの `SOFTPLC_PROGRAM_DIR`（既定は `examples`。直下の `*.c` を全部組み込む。そのフォルダをヘッダの検索先には足さない。同じ名前のヘッダが、本体のビルドを壊すのを防ぐため）。Dockerの名前付きビルドコンテキスト `program`（既定は `examples` の中身）

- [x] **Step 1: 失敗する検査を書く。** `probe.c` は `softplc_register_programs` を定義し、最初のスキャンで標準エラーに `probe program running` を1行書くPOUを登録する。CIと同じ次のコマンドで確かめる

```bash
cmake -S . -B build-probe -DSOFTPLC_WERROR=ON -DSOFTPLC_PROGRAM_DIR=$PWD/tests/program_dir && cmake --build build-probe -j4 --target softplc
SOFTPLC_ADAPTERS=loopback SOFTPLC_MAX_SCANS=5 ./build-probe/softplc 2>&1 | grep -q 'probe program running'
```

- [x] **Step 2:** 動かす → `grep` が失敗する（デモが動くため）
- [x] **Step 3:** 実装する。`softplc_main.c` は `demo_program.h` を読まず、登録関数だけを呼ぶ。戻り値が `PLC_OK` でなければ、今と同じく起動をやめる。存在しないフォルダ、または `*.c` がないフォルダは、CMakeの構成で `FATAL_ERROR` にする
- [x] **Step 4:** Step 1 のコマンドが成功する。既定の構成で `ctest` が15件合格する。空のフォルダを渡すと構成が失敗する
- [x] **Step 5:** `Dockerfile.softplc` に `FROM scratch AS program` ＋ `COPY examples /` の段を足し、ビルドの段で `COPY --from=program / ./program/`、`-DSOFTPLC_PROGRAM_DIR=/src/program` とする
- [x] **Step 6:** CIに Step 1 の検査を足し、README に渡し方（CMakeと `--build-context program=DIR`）を書く
- [x] **Step 7:** コミット `Let a build supply its own PLC program` → push して下書きのPRを作る

### Task 5: 小型設備の信号と生成物

**Files:** Create `machines/small-line/io_list/eic202-line1.yaml`、`machines/small-line/generated/`、`machines/small-line/plc/generated/signals.h`、`machines/small-line/scanner-devices.conf`、`machines/small-line/softplc.conf`、`tools/gen_machine.py`、`tests/machine/test_gen_machine.py` ／ Modify `parts/*`（Task 2〜4 のコミットを指す）、`scripts/check.py`

**Interfaces:**
- Consumes: Task 3 のCSVの列と `generate(...)`
- Produces: `python3 tools/gen_machine.py [--check] machines/small-line`（最新なら0、古ければ1、I/Oリストの誤りは2）。`signals.h` は信号ごとに `#define <NAME>_BYTE` と `<NAME>_BIT` を持つ。入力のバイトは、機器1台分の接続状態の1バイトを足した値。ほかに `HEALTH_BYTE 0`

- [x] **Step 1:** I/Oリストを、要件定義書5.3の10信号で書く（`S_ESTOP_OK` は `fixed: 1`）。`softplc.conf` は `role = scanner`、`instance = small-line`、`cycle_us = 10000`、`failsafe = clear`
- [x] **Step 2: 失敗するテストを書く**

| テスト | 期待値 |
|---|---|
| `test_signals_offset` | `S_WORK_PRESENT_BYTE 1`、`S_WORK_PRESENT_BIT 0`、`S_DOOR_CLOSED_BYTE 2`、`Y_CONV_RUN_BYTE 0`、`Y_LAMP_GREEN_BYTE 1` |
| `test_signals_marked_generated` | 1行目に `自動生成・編集禁止` がある |
| `test_check_detects_io_list_change` | 一時フォルダへ写し、I/Oリストのビットを1つ変える → `--check` が1。生成し直すと0（品質の目標「保守性」） |
| `test_check_reports_bad_io_list` | bit を 8 にする → 2 で、信号名が標準エラーに出る |
| `test_scanner_devices_matches_adapter_conf` | 機器表が `192.168.250.1 199 148 100 8 10 10000 2 clear` と一致し、番号とサイズが `adapter.conf` と同じ |
| `test_parts_have_no_line_program` | `parts/soft-program-app` に `S_WORK_PRESENT` の文字がない |

- [x] **Step 3:** `python3 -m pytest tests/machine -q` → 失敗する
- [x] **Step 4:** `gen_machine.py` を書いて生成する。ビルド元には `../../../parts/softplc-io-sim` を渡す
- [x] **Step 5:** `QUICK` に `tests/machine` の pytest と `tools/gen_machine.py --check machines/small-line` を足す → `python3 scripts/check.py --quick` が0
- [x] **Step 6:** コミット `小型設備のI/Oリストと生成物を追加`

### Task 6: 試験用PLCプログラム（FR-14）

**Files:** Create `machines/small-line/plc/line.h`、`line.c`、`register.c`、`machines/small-line/plc/tests/CMakeLists.txt`、`tests/test_line.c`、`tests/test_register.c` ／ Modify `scripts/check.py`

**Interfaces:**
- Consumes: Task 4 の `softplc_register_programs`、Task 5 の `signals.h`、`softplc/std_fb.h`（`plc_ton_run` など）
- Produces:

```c
typedef enum { LINE_WAIT, LINE_CONVEY, LINE_LOWER, LINE_HOLD, LINE_RAISE, LINE_EJECT, LINE_SEARCH, LINE_FAULT } line_step_t;
typedef struct { bool online, work_present, work_at_stopper, cyl_up, cyl_down, estop_ok, door_closed; } line_in_t;
typedef struct { bool conv_run, cyl_down, stopper, lamp_green; } line_out_t;
typedef struct { line_step_t step; PLC_TIME in_step; PLC_TIME clear_for; PLC_TIME not_up_for; bool was_present; bool follower; bool search; bool was_online; bool door_opened; } line_t; /* 0で初期化 */
void line_run(line_t *l, const line_in_t *in, line_out_t *out, PLC_TIME dt);
```

工程、出力、制限時間、停止条件、復帰は設計書6章のとおり。数値は搬送10秒、下降3.2秒（はじめの0.2秒は、コンベアが止まるのを待って下降の指令を出さない）、保持0.5秒、上昇3秒、排出10秒、排出の確認0.5秒。待機に制限時間はないが、シリンダ上限が3秒続けてOFFなら異常にする。搬送と排出の間に在荷センサーを通り過ぎた次のワークを、1個分だけ `follower` に覚え、待機に戻ったらすぐ搬送する。異常になったら忘れる。復帰したとき、見えるワークがなければ SEARCH で5秒までコンベアを動かして探し、なければ WAIT に戻る（2026-12-29に追加）。異常のとき、ドアが開いたことを `door_opened` に覚え、そのあと閉まったスキャンで原因が1つも残っていなければ `LINE_WAIT` に戻る。原因が残っていれば `door_opened` を消し、もう一度の開け閉めを求める。

- [x] **Step 1: 失敗するテストを書く**（`test_line.c`。`dt` は10 ms。時間は `dt` を足して進め、実時間は待たない）

| テスト | 確かめること |
|---|---|
| `test_one_cycle` | 正しい順の入力で WAIT→CONVEY→LOWER→HOLD→RAISE→EJECT→WAIT。各工程の4出力が設計書6.2の表と一致する |
| `test_hold_time` | HOLD は490 msでは続き、500 msで RAISE へ移る |
| `test_eject_needs_continuous_clear` | 排出中、検出が400 ms消えて1スキャン戻り、また消える → 戻ったあと500 msたつまで WAIT にならない |
| `test_conveyor_needs_cyl_up` | CONVEY 中に `cyl_up` が消える → `conv_run` が false |
| `test_lowering_waits_for_conveyor_to_stop` | LOWER に入って200 msたつまで `cyl_down` の指令が出ない |
| `test_work_arriving_during_eject`、`test_work_arriving_during_convey` | 運転中に次のワークが通り過ぎる → 待機に戻ったあと、在荷がOFFでも CONVEY へ移る |
| `test_fault_forgets_work_behind` | 覚えたあとに異常になり、復帰する → 探してもワークがなければ、5秒で WAIT に戻る |
| `test_search_finds_work_between_sensors`、`test_work_arriving_during_search` | 復帰のとき、どのセンサーにも見えない → SEARCH でコンベアが動き、ストッパ位置で LOWER、在荷で CONVEY へ移る |
| `test_no_search_when_work_is_visible`、`test_no_search_without_a_fault` | ワークが見えるときと、異常のあとでないとき → 探さない |
| `test_search_keeps_the_interlocks` | SEARCH 中のドア開と通信断で FAULT。シリンダが上にないとコンベアが動かない |
| `test_wait_faults_when_cylinder_not_up` | WAIT で `cyl_up=false` が2990 msでは続き、3000 msで FAULT |
| `test_timeouts` | CONVEY、LOWER、RAISE、EJECT が、制限時間の1スキャン前では続き、制限時間で FAULT になり、全出力が false |
| `test_stop_causes_same_scan` | 通信断、非常停止、ドア開、上限と下限の同時ON のそれぞれで、同じスキャンに FAULT になり、全出力が false |
| `test_waits_before_first_connection` | 0で初期化し `online=false` を100回 → FAULT にならず、全出力が false。`online=true` で WAIT、緑ランプON |
| `test_no_restart_without_door` | 通信断のあと通信だけ戻す → FAULT のまま |
| `test_reset_by_door` | 原因がなくなったあと、ドアを開けて閉める → WAIT |
| `test_door_open_fault_resets_on_close` | ドア開による FAULT は、閉めると WAIT |
| `test_reset_refused_while_cause_remains` | 上限と下限が同時ONのまま開け閉め → FAULT。原因を直しただけでは FAULT のまま、もう一度開け閉めで WAIT |
| `test_restart_with_work_at_stopper` | 復帰のとき `work_at_stopper=true` → CONVEY を通らず LOWER |

`test_register.c`: プロセスイメージに要件定義書5.3の代役PLCの番地で値を置き、1スキャンごとに出力の番地を見る。接続状態が0、1、2のとき `online` は false、true、false。`%IX1.0` を立てると `%QX0.0` と `%QX0.2` が立つ。

- [x] **Step 2:** `cmake -S machines/small-line/plc/tests -B build/small-line -DCMAKE_BUILD_TYPE=Debug && cmake --build build/small-line && ctest --test-dir build/small-line --output-on-failure` → ビルドが失敗する
- [x] **Step 3:** 実装する。コンパイルは `-Wall -Wextra -Werror`。部品のソースは `parts/soft-program-app` の `softplc_core` にあたるファイルを直接使う
- [x] **Step 4:** Step 2 のコマンドが全件合格する
- [x] **Step 5:** Step 2 の3コマンドを `QUICK` に足す → `python3 scripts/check.py --quick` が60秒以内に0で終わる
- [x] **Step 6:** コミット `小型設備の試験用PLCプログラムを追加`

### Task 7: まとめて起動

**Files:** Create `compose.yml`、`.env.example`、`tests/acceptance/run.sh`、`tests/acceptance/conftest.py`、`tests/acceptance/stack.py`、`tests/acceptance/test_startup.py`

**Interfaces:**
- Produces: `stack.py` の `Stack` は `up(*services: str) -> None`、`down() -> None`、`kill(service: str) -> None`、`start(service: str) -> None`、`plc_status() -> dict`（`softplc --status` のJSON）。fixture は `io_only`（仮想リモートI/Oだけ）と `full_stack`（代役PLCも）で、試験のファイルごとに作り直す

- [x] **Step 1:** `compose.yml` を書く。`include` で `machines/small-line/generated/docker-compose.yml` を取り込み、サービス `softplc` を足す。ビルド元は `parts/soft-program-app` の `docker/Dockerfile.softplc`、`additional_contexts` の `program` は `machines/small-line/plc`。設定2ファイルは読み取り専用で `/etc/softplc/` に置く。IPは `192.168.250.10`、`restart: unless-stopped`、`cap_drop: [ALL]`
- [x] **Step 2:** `docker compose config -q` → 0
- [x] **Step 3: 失敗するテストを書く。** `test_plc_comes_online`: 起動から30秒以内に `plc_status()["devices"] == {"online": 1, "total": 1}`
- [x] **Step 4:** `run.sh` を書く。サブモジュールの確認、イメージのビルド、`VRIO_NETWORK=vc_test_net` の bridge（サブネット192.168.250.0/24、ゲートウェイ .254）の作成、pytest、後片付けの順。失敗したらログを200行出す。後片付けで消すのは、自分で作ったものだけ
- [x] **Step 5:** `bash tests/acceptance/run.sh -k startup` → 合格。このクラウド環境でイメージを作れなければ、GitHub Actions で動かし、どこで動かしたかをPRに書く
- [x] **Step 6:** `FULL` に `run.sh` を足す
- [x] **Step 7:** コミット `仮想リモートI/Oと代役PLCをまとめて起動するcomposeを追加`

### Task 8: 受け入れ試験 AT-01〜03

**Files:** Create `tests/acceptance/oip_client.py`、`test_at01_connection.py`、`test_at02_points.py`、`test_at03_idle.py`、`test_at03_plc_killed.py`

**Interfaces:**
- Consumes: Task 7 の `Stack`、`vrio_scanner.scanner.Scanner`（`forward_open()`、`set_output()`、`set_run()`、`wait_input()`）
- Produces: `OipClient(host, port=502)` は `read_outputs() -> list[int]`（FC4、4個）、`write_inputs(regs: list[int]) -> None`（FC16、5個）。どちらもタイムアウト0.5秒

- [x] **Step 1: 試験を書く**

| 試験 | 合格の条件 |
|---|---|
| `test_at01_no_connection_loss` | `VC_AT01_SECONDS`（既定60）の間、1秒ごとに `online == 1`。終わりに `connection_losses` が開始時から増えていない |
| `test_at02_inputs_one_by_one` | 80点のうち1点だけをON → スキャナの受信10バイトは、その点と `S_ESTOP_OK` だけがON。OFFに戻すと消える（品質の目標「機能の正しさ」） |
| `test_at02_outputs_one_by_one` | スキャナが64点を1点ずつON → FC4の4レジスタで、そのビットだけがON |
| `test_at02_latency` | 1点を200回反転 → 書き込みを始めてからスキャナの受信に現れるまでの最大値が100 ms以内。最大値と中央値を表示する（品質の目標「性能」） |
| `test_at03_idle_clears_outputs` | 出力を全点ON、Idleを送る → 1秒以内にFC4が全部0。Runに戻すと全点ON |
| `test_at03_plc_killed` | 模擬の入力でコンベアを動かし、代役PLCを強制終了 → 1秒以内にFC4が全部0。起動し直すと30秒以内に `online == 1` |

- [x] **Step 2:** `bash tests/acceptance/run.sh` → 全件合格。失敗したら原因を直す（合格の条件は緩めない）
- [x] **Step 3:** コミット `受け入れ試験 AT-01〜03 を追加`

### Task 9: 模擬設備で20サイクル

**Files:** Create `tests/acceptance/plant_stub.py`、`test_cycles.py`、`tests/machine/test_plant_stub.py` ／ Modify `scripts/check.py`

**Interfaces:**
- Consumes: Task 8 の `OipClient`
- Produces: `Plant.step(outputs: list[int], dt: float) -> list[int]`（通信をしない。入力5レジスタを返す）、`Plant.events: list[str]`、`Plant.completed: int`。`run_plant(client, plant, stop, period_s=0.02)`

模擬設備の動き: ワークは1個ずつ置く。コンベア運転中だけ進む。置いた位置から0.6秒で在荷が消え、1.2秒でストッパ位置に着く。ストッパがONなら止まり、OFFなら0.6秒で抜けて `completed` が1増える。シリンダは片道0.6秒。

- [x] **Step 1: 失敗する単体テストを書く**（`QUICK` で動く）: ストッパONなら進み続けても通り抜けない。コンベアOFFなら進まない。シリンダの移動中は上限も下限もOFF
- [x] **Step 2:** 実装して合格させる
- [x] **Step 3: 受け入れ試験を書く**
  - `test_20_cycles`: 180秒以内に `completed == 20`。1サイクルごとの `events` が20回とも `["S_WORK_PRESENT+", "S_WORK_PRESENT-", "S_WORK_STOPPER+", "S_CYL_UP-", "S_CYL_DOWN+", "S_CYL_DOWN-", "S_CYL_UP+", "S_WORK_STOPPER-"]`
  - `test_stuck_sensor_stops_line`: 運転中にパネルのAPIで `S_CYL_DOWN` をOFFに強制 → 下降の工程に入ってから3.2秒の制限のあと、1秒以内に出力が全部0。強制を外しただけでは0のまま。ドアを開けて閉めると、次のサイクルが終わる
- [x] **Step 4:** `bash tests/acceptance/run.sh` → 全件合格
- [x] **Step 5:** コミット `模擬設備で20サイクルの連続運転を試す`

### Task 10: 仕上げ

- [x] **Step 1:** README を書き直す: 起動、停止、受け入れ試験、macvlan での使い方（部品の `docs/switching.md` への案内）、異常からの復帰。「まだ起動できない」を消す
- [x] **Step 2:** `/code-review` と `/quality-review` の指摘を直す
- [x] **Step 3:** 部品のPR2件をユーザーがマージしたら、サブモジュールの版をマージ後のコミットに上げ、`python3 scripts/check.py` を通す
- [x] **Step 4:** `VC_AT01_SECONDS=3600 bash tests/acceptance/run.sh -k at01` → `connection_losses` の増加が0（品質の目標「信頼性」）。日時、場所、結果を `docs/test-records/at01.md` に書く。台帳のR1を結果に合わせて直すことを提案する
- [x] **Step 5:** PR #1 の説明を実際の内容に直し、CIが通ったことを確かめる
