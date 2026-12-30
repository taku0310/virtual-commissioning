# 小型設備の停止理由を記録する（ツール段階1-B）実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 小型設備が止まったとき、どの工程で、何が原因で、何を待っていたかを、代役PLCの記録（`softplc-watch`）から読めるようにする。

**Architecture:** 代役PLCの部品を、記録の機能が入った版に上げる。`line.c` は、工程を進める判定と、外に見せる条件を同じ関数から作り、止まった工程と原因を残す。`register.c` がそれを日本語の名前と一緒に部品の登録口（`softplc/plc_diag.h`）へ渡す。信号名のファイルはI/Oリストから生成する。

**Tech Stack:** C11、CMake/CTest、Python 3.12、pytest、Docker Compose

**Spec:** soft-program-app の [設計書](https://github.com/taku0310/soft-program-app/blob/main/docs/superpowers/specs/2026-12-29-web-tool-stage1-design.md) の6章、10章、11章。部品側（1-A）は実装済み。画面（1-C）は別の計画にする。

## 始める前の条件

- **2段目の PR 2 が main にマージされていること。** この計画は、2段目の `line.c`（探索の工程が入った版）を土台にしている。マージされていなければ、始めずにユーザーに伝える。
- 実装のブランチは、マージ後の `main` から切る。

## Global Constraints

- **設備の動きを変えない。** 今ある単体テストと受け入れ試験は、期待値を変えずに通す。
- `line.c` と `line.h` は、通信もPLC本体の登録口（`plc_diag`）も知らない形を保つ。使ってよい部品の見出しは、今と同じ `softplc/plc_types.h` だけ。
- 工程を進める判定と、画面に出す条件は、同じ関数から作る。
- リモートI/Oが切れたスキャンの原因は「切断」だけにする。入力が全部0に見えるのは、本当の原因ではないためである。
- `parts/` の中身を直接直さない。部品に、小型設備の信号名や番地を入れない。
- `generated/` は手で直さない。生成器を直して作り直す。
- 期待値は決め打ちの値で書く。関数は50行、複雑さは10まで。
- 実装の前に `.claude/skills/quality-rules/` を読む。
- ユーザーの Mac の `.env` と `compose.mac.yml` を変えさせない。

## 品質の目標と、確かめる Step

| 目標（設計書10章） | 確かめる所 |
|---|---|
| 5つの停止原因と、制限時間のある各工程の時間切れで、工程、原因、その瞬間の値がすべて正しい | Task 2 Step 5、Task 3 Step 4、Task 5 Step 3 |
| 切断では、ほかの原因を出さない | Task 2 Step 5、Task 5 Step 3 |
| 設備の動きの違いが0件（1,000万スキャン以上） | Task 2 Step 6 |

## Review Focus

1. 止まったあとに人が設備を触る → 原因は止まったときのまま残り、条件は今の値になる（Task 2 `test_conditions_stay_live_after_a_stop`）。
2. 2つの原因が同じスキャンで起きる → 両方を残す（Task 2 `test_stop_keeps_step_and_causes`、Task 3 `test_reports_a_stop`）。
3. 復帰のあと、残ったワークを探している → 「探索」と、待っている条件が出る（Task 2 `test_wait_and_search_conditions`）。
4. 起動してから一度もつながっていない → 異常でなく「接続待ち」と出る（Task 3 `test_reports_link_and_running`）。
5. I/Oリストを変えて、信号名のファイルを作り直し忘れる → QUICKの検査が失敗する（Task 4 `test_check_detects_io_list_change`）。

## ファイル

| ファイル | 役目 |
|---|---|
| `parts/soft-program-app` | 版を main の `e247036` に上げる |
| `machines/small-line/softplc.conf` | `trace = on` |
| `machines/small-line/plc/line.{h,c}` | 条件の一覧、止まった工程と原因 |
| `machines/small-line/plc/register.c` | 名前の表と、登録口への受け渡し |
| `machines/small-line/generated/signals.json` | 信号名（生成物） |
| `tools/gen_machine.py` | 上の生成 |
| `tests/acceptance/{stack.py,test_stop_record.py}` | 本物のコンテナでの確認 |
| `README.md` | 停止理由の見方、更新のしかた |

ツールの設定ファイル（設計書6章の表の最後の行）は、読む側の画面と一緒に決めるため、1-C で作る。

---

### Task 1: 部品の版を上げ、記録を有効にする

**Files:**
- Modify: `parts/soft-program-app`（サブモジュール）、`machines/small-line/softplc.conf`
- Create: `tests/acceptance/test_stop_record.py`
- Modify: `tests/acceptance/stack.py`

**Interfaces:**
- Produces: `Stack.plc_record() -> list[dict]`。`docker compose exec -T softplc softplc-watch --once` の各行をJSONとして返す。終了コードが0でなければ、終了コードと標準エラーを付けて `AssertionError`。タイムアウトは10秒。
- Produces: `softplc-watch` の行の形。`hello`（`input_bytes`、`output_bytes`、`steps`、`conds`、`causes`）、`stop`（`serial` と、止まったスキャンの内容）、`state`（今の内容）。どちらも `diag` に `state`、`step`、`in_step_us`、`conds[{id, kind, group, ok, value}]`、`causes[]` を持つ。

- [x] **Step 1:** サブモジュールを上げる。`git -C parts/soft-program-app fetch origin main && git -C parts/soft-program-app checkout e247036`。Expected: `git -C parts/soft-program-app merge-base --is-ancestor 9e72d98 HEAD` が終了コード0（今の版の続きである）
- [x] **Step 2: 失敗する試験を書く**（`test_stop_record.py`）

```python
"""代役PLCの記録から、小型設備の状態と停止理由を読めることを確かめる（soft-program-app の softplc-watch を使う）。"""
from stack import wait_until


def test_record_is_on(oip_stack):
    wait_until(oip_stack.plc_status, 30, "代役PLCの起動", 0.2)
    lines = {line["type"]: line for line in oip_stack.plc_record()}
    assert (lines["hello"]["input_bytes"], lines["hello"]["output_bytes"]) == (11, 8)  # 接続状態1 + 入力10、出力8
    assert len(lines["state"]["i"]) == 22  # 16進で1バイト2文字
```

- [ ] **Step 3:** `stack.py` に `plc_record` を足し、`bash tests/acceptance/run.sh -k stop_record` を動かす。Expected: 終了コード4（記録がない）で失敗。`plc_status` と違い、失敗を空の値に置き換えない
- [x] **Step 4:** `softplc.conf` の `[core]` に足し、同じコマンドが合格

```ini
# 停止理由と信号の変化を記録する。softplc-watch で読む。制御には使わない。
trace    = on
```

- [x] **Step 5:** 版を上げたので、受け入れ試験を全部やり直す。`python3 scripts/check.py`。Expected: 終了コード0。Dockerがない環境では `python3 scripts/check.py --quick` と、部品の単体テスト（`scripts/check.py` の FULL の cmake と ctest の3行）だけを動かし、残りは Task 5 のPRのCIで確かめる
- [x] **Step 6:** コミット「代役PLCの版を上げ、記録を有効にする」

### Task 2: line.c が、待っている条件と停止原因を答える

**Files:**
- Modify: `machines/small-line/plc/line.h`、`machines/small-line/plc/line.c`
- Test: `machines/small-line/plc/tests/test_line.c`

**Interfaces:**
- Produces（`line.h`）:

```c
/* 条件と停止原因の番号。記録に残るので、変えずに足していく。 */
typedef enum {
    COND_CYL_UP = 1, COND_CYL_DOWN, COND_AT_STOPPER, COND_PRESENT, COND_FOLLOWER, COND_SEARCH_DUE,
    COND_STOPPER_CLEAR, COND_HOLD_TIME, COND_SEARCH_TIME,
    COND_LINK, COND_ESTOP, COND_DOOR, COND_LIMITS
} line_cond_id_t;

typedef enum { CAUSE_LINK = 1, CAUSE_ESTOP, CAUSE_DOOR, CAUSE_LIMITS, CAUSE_TIMEOUT } line_cause_t;
#define LINE_CAUSE_BIT(cause) (1u << (cause))

typedef struct {
    line_cond_id_t id;
    bool           keep;    /* 真: 運転を続ける条件。偽: 工程を進める条件 */
    uint8_t        group;   /* 0: 必須。同じ番号の条件は、どれか1つでよい */
    bool           ok;
    PLC_TIME       elapsed; /* 時間の条件で、今までに過ぎた時間。ほかは0 */
} line_cond_t;
#define LINE_MAX_CONDS 9

/** 工程の制限時間。0は制限なし。 */
PLC_TIME line_step_limit(line_step_t step);

/** 今の工程の条件。異常で止まっているときは、止まった工程の条件を、今の入力で答える。
 *  @return out に書いた数 */
size_t line_conds(const line_t *l, const line_in_t *in, line_cond_t out[LINE_MAX_CONDS]);
```

- Produces: `line_t` に `line_step_t stopped_step`（止まる直前の工程）と `unsigned causes`（止まったスキャンの原因。`LINE_CAUSE_BIT` の組み合わせ）。異常の間は `in_step` も止まったときの値のまま残す。

条件の表。運転を続ける条件（`keep`）は全工程に付く。

| 工程 | 進める条件（括弧は group） | 次の工程 |
|---|---|---|
| 待機 | `CYL_UP`(0)、`AT_STOPPER`(1)、`PRESENT`(1)、`FOLLOWER`(1)、復帰のあとだけ `SEARCH_DUE`(1) | ストッパ位置にあれば下降、在荷か記憶があれば搬送、どちらもなければ探索 |
| 搬送 | `AT_STOPPER`(0)、`CYL_UP`(0) | 下降 |
| 下降 | `CYL_DOWN`(0) | 保持 |
| 保持 | `HOLD_TIME`(0) | 上昇 |
| 上昇 | `CYL_UP`(0) | 排出 |
| 排出 | `STOPPER_CLEAR`(0) | 待機 |
| 探索 | `CYL_UP`(1)、`SEARCH_TIME`(1)、`AT_STOPPER`(2)、`PRESENT`(2)、`SEARCH_TIME`(2) | 5秒たっていれば待機、ストッパ位置にあれば下降、ほかは搬送 |
| 全工程 | `LINK`、`ESTOP`、`DOOR`、`LIMITS`（`keep`、group 0） | |

探索は「5秒たった、または、シリンダが上にあってワークが見えた」で終わる。group は「組どうしは全部、組の中はどれか1つ」しか表せないので、`SEARCH_TIME` を両方の組に入れる。

- [x] **Step 1: 失敗する試験を足す。** `main()` の前に置き、5つの試験を `main()` の最後で呼ぶ。今ある試験の行は変えない

```c
/* 条件を番号で探す。なければ NULL。 */
static const line_cond_t *cond(line_cond_id_t id) {
    static line_cond_t c[LINE_MAX_CONDS];
    const size_t n = line_conds(&g_l, &g_in, c);
    for (size_t i = 0; i < n; ++i) if (c[i].id == id) return &c[i];
    return NULL;
}
#define CHECK_COND(cond_id, want) \
    do { const line_cond_t *c_ = cond(cond_id); CHECK(c_ && c_->ok == (want)); } while (0)
#define CHECK_STOP(from, bits) \
    do { CHECK_FAULT(); CHECK_EQ_INT(g_l.stopped_step, from); CHECK_EQ_INT(g_l.causes, bits); } while (0)

/* 原因のビット: 切断2、非常停止4、安全ドア8、上下限の同時ON 16、時間切れ32。 */
static void test_stop_keeps_step_and_causes(void) {
    to_convey(); g_in.online = false;      scan(); CHECK_STOP(LINE_CONVEY, 2);
    to_lower();  g_in.estop_ok = false;    scan(); CHECK_STOP(LINE_LOWER, 4);  CHECK_COND(COND_ESTOP, false);
    to_eject();  g_in.door_closed = false; scan(); CHECK_STOP(LINE_EJECT, 8);  CHECK_COND(COND_DOOR, false);
    to_lower();  g_in.cyl_down = true;     scan(); CHECK_STOP(LINE_LOWER, 16); CHECK_COND(COND_LIMITS, false);
    to_convey(); g_in.estop_ok = g_in.door_closed = false; scan(); CHECK_STOP(LINE_CONVEY, 12);
}

/* 切れると入力が全部0になり、非常停止もドアも崩れて見えるが、原因は切断だけ。 */
static void test_comm_loss_is_the_only_cause(void) {
    to_convey(); memset(&g_in, 0, sizeof g_in); scan();
    CHECK_STOP(LINE_CONVEY, 2);
    line_cond_t c[LINE_MAX_CONDS];
    CHECK_EQ_INT(line_conds(&g_l, &g_in, c), 1);
    CHECK_COND(COND_LINK, false);
}

static void test_timeout_shows_what_was_missing(void) {
    to_convey(); scan_ms(10000); CHECK_STOP(LINE_CONVEY, 32); CHECK_COND(COND_AT_STOPPER, false); CHECK_COND(COND_CYL_UP, true);
    to_lower();  scan_ms(3200);  CHECK_STOP(LINE_LOWER, 32);  CHECK_COND(COND_CYL_DOWN, false);
    CHECK(g_l.in_step == PLC_TIME_MS(3200)); /* 止まるまでの時間が残る */
    to_raise();  scan_ms(3000);  CHECK_STOP(LINE_RAISE, 32);  CHECK_COND(COND_CYL_UP, false);
    to_eject();  scan_ms(10000); CHECK_STOP(LINE_EJECT, 32);  CHECK_COND(COND_STOPPER_CLEAR, false);
    setup(); g_in.cyl_up = false; scan_ms(3000); CHECK_STOP(LINE_WAIT, 32); CHECK_COND(COND_CYL_UP, false);
}

/* 止まったあとも、条件は今の入力で出し、原因は止まったときのまま残す。 */
static void test_conditions_stay_live_after_a_stop(void) {
    to_convey(); scan_ms(10000); CHECK_COND(COND_AT_STOPPER, false);
    g_in.work_at_stopper = true; g_in.estop_ok = false; scan();
    CHECK_COND(COND_AT_STOPPER, true); CHECK_COND(COND_ESTOP, false);
    CHECK_STOP(LINE_CONVEY, 32);
}

static void test_wait_and_search_conditions(void) {
    setup();
    CHECK_COND(COND_CYL_UP, true); CHECK_COND(COND_PRESENT, false); CHECK_COND(COND_FOLLOWER, false);
    CHECK_EQ_INT(cond(COND_CYL_UP)->group, 0); CHECK_EQ_INT(cond(COND_PRESENT)->group, 1);
    CHECK(cond(COND_SEARCH_DUE) == NULL);
    to_convey(); g_in.cyl_up = false; close_after_open(); /* 上限待ちで、待機にとどまる */
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_COND(COND_SEARCH_DUE, true); CHECK_COND(COND_CYL_UP, false);
    to_search(); scan_ms(1000);
    CHECK_COND(COND_SEARCH_TIME, false); CHECK(cond(COND_SEARCH_TIME)->elapsed == PLC_TIME_MS(1000));
}
```

- [x] **Step 2:** `cmake -S machines/small-line/plc/tests -B build/small-line && cmake --build build/small-line -j4`。Expected: `line_cond_t` がないためコンパイルに失敗
- [x] **Step 3:** `line.c` を書く。
  - 止める処理を、`enter` と別の `static void stop(line_t *l, unsigned causes)` にする。`stopped_step` と `causes` を残し、`step` を `LINE_FAULT`、`door_opened` を偽にする。**時間（`in_step`、`clear_for`、`not_up_for`）と `follower` は消さない。** 止まった瞬間の条件を答えるのに使うためである。
  - `follower` を消すのは、異常の間の毎スキャンでなく、`run_fault` で待機に戻るときにする。
  - `stop_cause` は、原因のビットを返す `static unsigned stop_causes(const line_in_t *in)` に変える。切れているときは `CAUSE_LINK` だけを返す。`keep` の条件の成否もここから作る。
  - `step_done` と `find_work` の判定をやめ、上の表の条件がそろったかで進める。`line_conds` と同じ関数から作る。
  - 切れているときの `line_conds` は、`COND_LINK` の1件だけを返す。ほかの入力は信用できないためである。
- [x] **Step 4:** `ctest --test-dir build/small-line --output-on-failure`。Expected: 2件合格
- [x] **Step 5:** `git diff --numstat origin/main -- machines/small-line/plc/tests/test_line.c`。Expected: 消した行が0（今ある期待値を変えていない）
- [x] **Step 6: 元の版と動きを比べる（使い捨て。コミットしない）。** `git show origin/main:machines/small-line/plc/line.c` を、関数名を変えて新しい `line.c` と一緒に組み込み、同じ入力を両方に入れるプログラムをスクラッチに書く。
  - 半分は7つの入力をでたらめに変え、半分は工程に合わせて入力を進め、ときどき1つを反転させる。スキャン間隔は10 msと、0〜400 msのでたらめを混ぜる
  - 毎スキャン、4つの出力と `step` を比べ、`-fsanitize=address,undefined` を付ける
  - Expected: 1,000万スキャン以上で違いが0件。止まる直前の工程が、異常以外の7つとも1回以上ある。`line_conds` の数の最大が9
  - スキャン数と、工程ごとの停止の回数を、PRの本文に書く
- [x] **Step 7:** コミット「小型設備が、待っている条件と停止原因を答える」

### Task 3: 記録に渡す

**Files:**
- Modify: `machines/small-line/plc/register.c`
- Test: `machines/small-line/plc/tests/test_register.c`

**Interfaces:**
- Consumes: Task 2 の `line_conds`、`line_step_limit`、`line_t.stopped_step`、`line_t.causes`。部品の `plc_runtime_diag(rt)`、`plc_diag_define_step/cond/cause`、`plc_diag_begin/cond/cause`
- Produces: 記録の番号。工程は `line_step_t` + 1（1=待機、2=搬送、3=下降、4=保持、5=上昇、6=排出、7=探索。0は「まだ記録がない」と区別するため使わない）。条件と原因は `line.h` の番号のまま。

名前の表（この文言のまま登録する）:

| 条件 | 名前 | 必要な値 | 成立 / 不成立の表示 |
|---|---|---|---|
| 1 | シリンダ上限 | ON | ON / OFF |
| 2 | シリンダ下限 | ON | ON / OFF |
| 3 | ストッパ位置検出 | ON | ON / OFF |
| 4 | ワーク在荷 | ON | ON / OFF |
| 5 | 次のワークの記憶 | あり | あり / なし |
| 6 | 復帰後の探索 | あり | あり / なし |
| 7 | ストッパ位置が空いている時間 | 0.5秒以上 | 時間（例 `0.32秒`） |
| 8 | 保持の時間 | 0.5秒以上 | 時間 |
| 9 | 探索の時間 | 5秒以上 | 時間 |
| 10 | リモートI/Oの接続 | 接続中 | 接続中 / 切断 |
| 11 | 非常停止解除 | ON | ON / OFF |
| 12 | 安全ドア閉 | ON | ON / OFF |
| 13 | シリンダ上限と下限の同時ON | なし | なし / あり |

| 原因 | 説明 | 復帰のしかた |
|---|---|---|
| 1 | リモートI/Oとの通信が切れた | 通信が戻ってから、安全ドアを開けて閉める |
| 2 | 非常停止解除がOFFになった | 非常停止を解除してから、安全ドアを開けて閉める |
| 3 | 安全ドアが開いた | 原因をなくしてから、安全ドアを閉める。動かなければ、もう一度開けて閉める |
| 4 | シリンダ上限と下限が同時にONになった | センサーを直してから、安全ドアを開けて閉める |
| 5 | 工程が制限時間内に終わらなかった | 成立していない条件を直してから、安全ドアを開けて閉める |

時間は、小数2桁に切り捨てる。四捨五入すると、0.5秒に届いていないのに `0.50秒` と出る。

- [x] **Step 1: 失敗する試験を足す。** 5つの試験を `main()` の最後で呼ぶ。今ある試験の行は変えない

```c
/* 記録に渡した内容。工程の番号は 1=待機、2=搬送、3=下降 …、7=探索。 */
static const plc_diag_now_t *now(void) { return &plc_runtime_diag(g_rt)->now; }

static const plc_diag_active_t *reported(uint16_t id) {
    for (uint32_t k = 0; k < now()->cond_count; ++k) if (now()->conds[k].id == id) return &now()->conds[k];
    return NULL;
}
#define CHECK_VALUE(id, want_ok, text) \
    do { const plc_diag_active_t *c_ = reported(id); \
         CHECK(c_ && c_->ok == (want_ok) && strcmp(c_->value, text) == 0); } while (0)

static void test_everything_is_registered(void) {
    setup(1);
    const plc_diag_defs_t *d = &plc_runtime_diag(g_rt)->defs;
    CHECK_EQ_INT(d->step_count, 7); CHECK_EQ_INT(d->cond_count, 13); CHECK_EQ_INT(d->cause_count, 5);
    CHECK(d->steps[2].id == 3 && strcmp(d->steps[2].name, "下降") == 0 && d->steps[2].limit == PLC_TIME_MS(3200));
    CHECK(d->steps[0].limit == 0 && d->steps[3].limit == 0 && d->steps[6].limit == 0); /* 待機、保持、探索 */
    teardown();
}

static void test_reports_link_and_running(void) {
    setup(0); scan();
    CHECK_EQ_INT(now()->state, PLC_DIAG_WAIT_LINK); CHECK_EQ_INT(now()->cond_count, 1); CHECK_VALUE(10, false, "切断");
    plc_pi_set_byte(g_pi, PLC_AREA_I, 0, 1); scan();
    CHECK_EQ_INT(now()->state, PLC_DIAG_RUNNING); CHECK_EQ_INT(now()->step, 1);
    CHECK_VALUE(1, true, "ON"); CHECK_VALUE(4, false, "OFF"); CHECK_VALUE(5, false, "なし");
    set_i(1, 0, true); scan(); CHECK_EQ_INT(now()->step, 2);
    teardown();
}

static void test_reports_a_stop(void) {
    setup(1); scan(); set_i(1, 0, true); scan(); CHECK_EQ_INT(now()->step, 2);
    set_i(2, 0, false); set_i(1, 4, false); scan(); /* 安全ドアと非常停止が同時 */
    CHECK_EQ_INT(now()->state, PLC_DIAG_STOPPED); CHECK_EQ_INT(now()->step, 2);
    CHECK_EQ_INT(now()->cause_count, 2); CHECK_EQ_INT(now()->causes[0], 2); CHECK_EQ_INT(now()->causes[1], 3);
    CHECK_VALUE(12, false, "OFF"); CHECK_VALUE(3, false, "OFF");
    teardown();
}

static void test_reports_a_timeout(void) {
    setup(1); set_i(1, 1, true); scan(); CHECK_EQ_INT(now()->step, 3);
    for (int k = 0; k < 14 && now()->state == PLC_DIAG_RUNNING; ++k) { wait_ms(250); scan(); }
    CHECK_EQ_INT(now()->state, PLC_DIAG_STOPPED); CHECK_EQ_INT(now()->step, 3);
    CHECK_EQ_INT(now()->cause_count, 1); CHECK_EQ_INT(now()->causes[0], 5);
    CHECK_VALUE(2, false, "OFF");
    CHECK(now()->in_step >= PLC_TIME_MS(3200));
    teardown();
}

static void test_reports_elapsed_time(void) {
    setup(1); set_i(1, 1, true); scan();
    set_i(1, 2, false); set_i(1, 3, true); scan(); CHECK_EQ_INT(now()->step, 4); CHECK_VALUE(8, false, "0.00秒");
    teardown();
}
```

- [x] **Step 2:** `cmake --build build/small-line -j4 && ctest --test-dir build/small-line --output-on-failure`。Expected: `test_register` が、登録の数が0のため失敗
- [x] **Step 3:** `register.c` を書く。`line_run` のあとに、`static void report(plc_diag_t *d, const line_t *l, const line_in_t *in)` を毎スキャン呼ぶ。
  - 状態は、異常なら `PLC_DIAG_STOPPED`、一度もつながっていなければ `PLC_DIAG_WAIT_LINK`、ほかは `PLC_DIAG_RUNNING`
  - 工程は、異常なら `stopped_step`、ほかは `step`
  - 登録が失敗したら、その結果を `softplc_register_programs` から返す（代役PLCは起動をやめる）
- [x] **Step 4:** 同じコマンド。Expected: 2件合格（`test_register` は、本物の時計で下降の3.2秒を待つので約4秒かかる）
- [x] **Step 5:** コミット「小型設備の工程、条件、停止原因を記録に渡す」

### Task 4: 信号名のファイルを生成する

**Files:**
- Modify: `tools/gen_machine.py`
- Create: `machines/small-line/generated/signals.json`（生成物）
- Test: `tests/machine/test_gen_machine.py`

**Interfaces:**
- Produces: `signals_json(d: Device) -> str`。UTF-8、字下げ2、日本語はそのまま、終わりに改行。1-C のツールが読む。

```json
{
  "note": "自動生成・編集禁止: io_list/ から生成。変更は I/Oリストを編集して tools/gen_machine.py を実行",
  "version": 1,
  "input_bytes": 11,
  "output_bytes": 8,
  "health": [{"byte": 0, "device": "eic202-line1"}],
  "signals": [
    {"area": "I", "byte": 1, "bit": 0, "name": "S_WORK_PRESENT", "desc": "ワーク在荷"}
  ]
}
```

番地とサイズは、接続状態のバイトを含めた、PLCから見た値にする。`signals` は、入力、出力の順に、I/Oリストの並びのまま全部入れる。

- [x] **Step 1: 失敗する試験を足す**（`import json` も足す）

```python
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
```

  今ある `test_check_detects_io_list_change` には、`assert "signals.json" in r.stdout` を1行足す。

- [x] **Step 2:** `python3 -m pytest -q tests/machine`。Expected: `signals.json` がないため2件失敗
- [x] **Step 3:** `signals_json` を書き、`machine_files` に `gen_dir / "signals.json"` を足す。先頭の説明の「作るもの」にも1行足す。`python3 tools/gen_machine.py machines/small-line` で生成する
- [x] **Step 4:** `python3 -m pytest -q tests/machine` が全件合格し、`git status --short machines/` に出る生成物が `signals.json` だけである
- [x] **Step 5:** コミット「信号名のファイルをI/Oリストから作る」

### Task 5: 本物のコンテナで停止理由を確かめ、PRにする

**Files:**
- Modify: `tests/acceptance/test_stop_record.py`、`README.md`

**Interfaces:**
- Consumes: Task 1 の `Stack.plc_record`、Task 3 の番号、`stack.set_override(address, enabled, value)`、`stack.wait_until`、`OipSim`

- [x] **Step 1: 試験を足す**

```python
import json

from oip_sim import OipSim
from stack import IO_SERVICES, ROOT, set_override, wait_until

Y_CONV_RUN = "%QX0.0"
S_CYL_DOWN = 3  # パネルのアドレス


def stops(stack):
    return [line for line in stack.plc_record() if line["type"] == "stop"]


def start_conveying(stack):
    """搬送が始まるまで待ち、それまでの停止の回数を返す。"""
    sim = OipSim()
    wait_until(sim.ready, 30, "OIPの起動", 0.2)
    wait_until(lambda: Y_CONV_RUN in sim.commands_on(), 30, "搬送の開始")
    return len(stops(stack))


def next_stop(stack, before, timeout_s):
    wait_until(lambda: len(stops(stack)) > before, timeout_s, "停止の記録", 0.2)
    return stops(stack)[before]


def test_signal_names_fit_the_running_plc(oip_stack):
    names = json.loads((ROOT / "machines/small-line/generated/signals.json").read_text(encoding="utf-8"))
    wait_until(oip_stack.plc_status, 30, "代役PLCの起動", 0.2)
    hello = oip_stack.plc_record()[0]
    assert (hello["input_bytes"], hello["output_bytes"]) == (names["input_bytes"], names["output_bytes"])


def test_lowering_timeout_is_explained(oip_stack):
    """シリンダ下限のセンサーがOFFに固着すると、「下降」の時間切れとして残る。"""
    before = start_conveying(oip_stack)
    set_override(S_CYL_DOWN, True, False)
    diag = next_stop(oip_stack, before, 20)["diag"]
    assert (diag["state"], diag["step"], diag["causes"]) == ("stopped", 3, [5])
    assert 3_200_000 <= diag["in_step_us"] <= 3_400_000
    assert [c for c in diag["conds"] if not c["ok"]] == [
        {"id": 2, "kind": "advance", "group": 0, "ok": False, "value": "OFF"}]


def test_lost_link_is_the_only_cause(oip_stack):
    before = start_conveying(oip_stack)
    oip_stack.kill(*IO_SERVICES)
    diag = next_stop(oip_stack, before, 5)["diag"]
    assert diag["causes"] == [1]
    assert diag["conds"] == [{"id": 10, "kind": "keep", "group": 0, "ok": False, "value": "切断"}]
```

- [x] **Step 2: READMEを直す。**
  - 「小型設備のサイクルと、異常からの復帰」に、停止理由の見方を足す。コマンドは `docker compose exec -T softplc softplc-watch --once`。`stop` の行が停止の記録（直近32回）で、番号の名前は `hello` の行にあること、代役PLCを再起動すると記録が消えることを書く。
  - 「起動と停止（Mac 1台）」に、更新のしかたを足す。`git pull`、`git submodule update --init --recursive`、`docker compose up -d --build` の3つ。`.env` は変えなくてよい。
  - 「信号を変えるとき」に、`signals.json` も作り直されることを足す。
- [x] **Step 3:** `bash tests/acceptance/run.sh -k stop_record`。Expected: 4件合格。Dockerがない環境では動かさず、Step 5 のCIで確かめる
- [x] **Step 4:** `python3 scripts/check.py --quick` が終了コード0。`/code-review` と `/quality-review` を行い、指摘を直す。コミットする
- [x] **Step 5:** 下書きのPRを作り、番号をこの行に `PR #N` と書く（PR #5）。Expected: CIの `check` と `arm64` が成功し、どちらのログでも `test_stop_record.py` の4件と、今ある受け入れ試験が全部合格
- [x] **Step 6:** ユーザーの Mac で確かめてもらう。ブランチを取り込み、READMEの更新の3つのコマンドで起動し、OIPを実行し、画面で安全ドアを開けてから `docker compose exec -T softplc softplc-watch --once` を動かす。Expected: 最後の `stop` の行の `causes` が `[3]`。結果をPRに記録し、マージはユーザーが決める

## 実装で計画から変えたこと

どれも設備の動きは変えない。

- **起動の待ち方（Task 1 Step 2、Task 5 Step 1）。** 計画の試験は `plc_status` が空でなくなるまで待つが、`softplc --status` は準備前でもエラーのJSONを返すので、待たずに進む。記録が読めるまで待つ `Stack.plc_recording` を足し、`test_record_is_on` と `test_signal_names_fit_the_running_plc` で使う。期待値は変えていない。
- **`plc_record` の失敗の文（Task 1）。** `softplc-watch` は読めない理由を標準出力に書くので、標準エラーに加えて標準出力も入れた。
- **READMEの更新のコマンド（Task 5 Step 2）。** 3つ目を `docker compose up -d --build --force-recreate` にした。付けないと、設定ファイルだけが変わった更新がコンテナに届かない。
- **READMEの補足（Task 5 Step 2）。** 停止する条件の列挙に抜けていた非常停止解除のOFF、`group` の読み方、待機中のシリンダ上限の3秒、切断中の `state` の条件、冒頭の3段目の説明を直した。
- **原因3の復帰の案内（Task 3 の表）。** 「安全ドアを閉める」を「原因をなくしてから、安全ドアを閉める。動かなければ、もう一度開けて閉める」に変えた。ドアが開いている間に非常停止や切断が重なり、それが残ったまま閉めると、もう一度の開け閉めが要るためである（2026-12-30、ユーザーが決定）。
- **試験の追加（Task 2〜4）。** `keep`、`kind`、`group`、必要な値の文言、時間の切り捨て、2回目の登録の失敗、信号の並びを確かめる試験を足した。

確かめ方の限り:

- Task 1 Step 3 の「記録がないと失敗する」は、Dockerがない環境で実装したため見ていない。そのため、チェックを付けていない。
- Dockerが要る試験は、PR #5 のCIで確かめた（`2f5bdd2`、2026-12-30）。`check` と `arm64` のどちらも、受け入れ試験の26件が全部合格（`test_stop_record.py` の4件を含む）。
- Mac での確認は、ユーザーが `939f355` で行った（2026-12-30）。搬送中に安全ドアを開けると、最後の `stop` の行が、工程2（搬送）、原因 `[3]`、不成立の条件は3（ストッパ位置検出）と12（安全ドア閉）になった。

## 1-C の計画に引き継ぐこと

- 信号名は `machines/small-line/generated/signals.json`。`input_bytes` と `output_bytes` が `hello` の値と違えば、名前を出さない（設計書7.3）。
- 同じ条件の番号が、1スキャンに2回出ることがある（探索の `9`）。条件は番号と組（`group`）で見分ける。
- 切れているスキャンでは、条件は `10`（接続）の1件だけになる。画面では、ほかの条件の「今」を「不明」とする。
- 停止中の条件は、止まった工程の条件を今の入力で答えたもの。止まった瞬間の値は `stop` の行にある。ただし、時間の条件（`7`、`8`、`9`）は止まったときの値のまま進まない。
- 待機中のシリンダ上限の3秒は、工程の制限時間には登録しない。待機そのものに制限がないためである。
- ツールの設定ファイルを作る。

## 確かめてあること

計画を書くときに、使い捨ての試作で確かめた（2026-12-30、クラウドの開発環境）。

- Task 2 の表のとおりに書いた `line.c` は、2段目の版（`c874c30`）と、3,000万スキャンで出力も工程も違いがなかった。異常以外の7つの工程すべてから止まっている。
- Task 2 と Task 3 の試験は、部品の `e247036` と組み合わせてすべて合格し、今ある試験も期待値を変えずに合格した。
- Dockerを使う Task 1 と Task 5 の試験は、動かしていない。
