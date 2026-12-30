/* 小型設備の論理の単体テスト。時間の期待値は設計書6.2の数字をそのまま書く。 */
#include "line.h"
#include "test_util.h"

#define SCAN_MS 10

static line_t     g_l;
static line_in_t  g_in;
static line_out_t g_out;

static void scan(void) { line_run(&g_l, &g_in, &g_out, PLC_TIME_MS(SCAN_MS)); }
static void scan_ms(int ms) { for (int t = 0; t < ms; t += SCAN_MS) scan(); }

#define CHECK_OUT(conv, cyl, stop, lamp)      \
    do {                                      \
        CHECK_EQ_INT(g_out.conv_run, conv);   \
        CHECK_EQ_INT(g_out.cyl_down, cyl);    \
        CHECK_EQ_INT(g_out.stopper, stop);    \
        CHECK_EQ_INT(g_out.lamp_green, lamp); \
    } while (0)
#define CHECK_FAULT()                          \
    do {                                       \
        CHECK_EQ_INT(g_l.step, LINE_FAULT);    \
        CHECK_OUT(0, 0, 0, 0);                 \
    } while (0)

/* つながっていて、ワークがなく、シリンダが上にある。 */
static void setup(void) {
    memset(&g_l, 0, sizeof g_l);
    g_in = (line_in_t){.online = true, .cyl_up = true, .estop_ok = true, .door_closed = true};
    scan();
    CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

static void to_convey(void) { setup(); g_in.work_present = true; scan(); g_in.work_present = false; }
static void to_lower(void)  { to_convey(); g_in.work_at_stopper = true; scan(); }
static void to_hold(void)   { to_lower(); g_in.cyl_up = false; scan(); g_in.cyl_down = true; scan(); }
static void to_raise(void)  { to_hold(); scan_ms(500); }
static void to_eject(void)  { to_raise(); g_in.cyl_down = false; scan(); g_in.cyl_up = true; scan(); }

static void close_after_open(void) {
    g_in.door_closed = false; scan();
    g_in.door_closed = true;  scan();
}

static void test_one_cycle(void) {
    setup();      CHECK_OUT(0, 0, 1, 1);
    to_convey();  CHECK_EQ_INT(g_l.step, LINE_CONVEY); CHECK_OUT(1, 0, 1, 1);
    to_lower();   CHECK_EQ_INT(g_l.step, LINE_LOWER);  CHECK_OUT(0, 0, 1, 1);
    scan_ms(200); CHECK_EQ_INT(g_l.step, LINE_LOWER);  CHECK_OUT(0, 1, 1, 1);
    to_hold();    CHECK_EQ_INT(g_l.step, LINE_HOLD);   CHECK_OUT(0, 1, 1, 1);
    to_raise();   CHECK_EQ_INT(g_l.step, LINE_RAISE);  CHECK_OUT(0, 0, 1, 1);
    to_eject();   CHECK_EQ_INT(g_l.step, LINE_EJECT);  CHECK_OUT(1, 0, 0, 1);
    g_in.work_at_stopper = false;
    scan_ms(500);
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_OUT(0, 0, 1, 1);
}

static void test_hold_time(void) {
    to_hold();
    scan_ms(490); CHECK_EQ_INT(g_l.step, LINE_HOLD);
    scan();       CHECK_EQ_INT(g_l.step, LINE_RAISE);
}

static void test_eject_needs_continuous_clear(void) {
    to_eject();
    g_in.work_at_stopper = false; scan_ms(400);
    g_in.work_at_stopper = true;  scan();
    g_in.work_at_stopper = false;
    scan_ms(490); CHECK_EQ_INT(g_l.step, LINE_EJECT);
    scan();       CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

static void test_conveyor_needs_cyl_up(void) {
    to_convey(); CHECK_EQ_INT(g_out.conv_run, 1);
    g_in.cyl_up = false; scan();
    CHECK_EQ_INT(g_l.step, LINE_CONVEY); CHECK_EQ_INT(g_out.conv_run, 0);
    to_eject(); CHECK_EQ_INT(g_out.conv_run, 1);
    g_in.cyl_up = false; scan();
    CHECK_EQ_INT(g_out.conv_run, 0);
}

/* シリンダは、コンベアの指令がOFFになって0.2秒たってから下げる。 */
static void test_lowering_waits_for_conveyor_to_stop(void) {
    to_lower();    CHECK_EQ_INT(g_out.conv_run, 0); CHECK_EQ_INT(g_out.cyl_down, 0);
    scan_ms(190);  CHECK_EQ_INT(g_out.cyl_down, 0);
    scan();        CHECK_EQ_INT(g_out.cyl_down, 1); CHECK_EQ_INT(g_out.conv_run, 0);
}

static void eject_done(void) { g_in.work_at_stopper = false; scan_ms(500); CHECK_EQ_INT(g_l.step, LINE_WAIT); }

/* 排出中に在荷センサーを通り過ぎた次のワークを、忘れずに搬送する。 */
static void test_work_arriving_during_eject(void) {
    to_eject();
    g_in.work_present = true;  scan();
    g_in.work_present = false; scan();
    eject_done();
    scan(); CHECK_EQ_INT(g_l.step, LINE_CONVEY); CHECK_OUT(1, 0, 1, 1);
    g_in.work_at_stopper = true; scan(); CHECK_EQ_INT(g_l.step, LINE_LOWER);
    g_in.cyl_up = false; g_in.cyl_down = true; scan(); scan_ms(500);
    g_in.cyl_down = false; g_in.cyl_up = true; scan(); CHECK_EQ_INT(g_l.step, LINE_EJECT);
    eject_done();
    scan_ms(1000); CHECK_EQ_INT(g_l.step, LINE_WAIT); /* 覚えていたのは1個分だけ */
}

/* 搬送中に、すぐ後ろの次のワークが在荷センサーを通り過ぎた場合。 */
static void test_work_arriving_during_convey(void) {
    setup(); g_in.work_present = true; scan(); scan_ms(100);
    g_in.work_present = false; scan();
    g_in.work_present = true;  scan();
    g_in.work_present = false; g_in.work_at_stopper = true; scan(); CHECK_EQ_INT(g_l.step, LINE_LOWER);
    g_in.cyl_up = false; g_in.cyl_down = true; scan(); scan_ms(500);
    g_in.cyl_down = false; g_in.cyl_up = true; scan(); CHECK_EQ_INT(g_l.step, LINE_EJECT);
    eject_done();
    scan(); CHECK_EQ_INT(g_l.step, LINE_CONVEY);
}

/* 異常で止まったら、ワークは人が取り除くかもしれないので、覚えていたことを捨てる。
 * 復帰したら探し、なければ異常にせず待つ。 */
static void test_fault_forgets_work_behind(void) {
    to_eject();
    g_in.work_present = true;  scan();
    g_in.work_present = false; g_in.work_at_stopper = false; scan();
    close_after_open(); CHECK_EQ_INT(g_l.step, LINE_WAIT);
    scan();             CHECK_EQ_INT(g_l.step, LINE_SEARCH);
    scan_ms(5000);      CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_OUT(0, 0, 1, 1);
    scan_ms(60000);     CHECK_EQ_INT(g_l.step, LINE_WAIT); /* 探すのは、復帰のあと1回だけ */
}

/* 2つのセンサーの間で止まったワークを、復帰したあと続きから運ぶ。 */
static void test_search_finds_work_between_sensors(void) {
    to_convey(); scan_ms(1000);
    close_after_open(); CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_EQ_INT(g_out.conv_run, 0);
    scan();        CHECK_EQ_INT(g_l.step, LINE_SEARCH); CHECK_OUT(1, 0, 1, 1);
    scan_ms(4980); CHECK_EQ_INT(g_l.step, LINE_SEARCH);
    g_in.work_at_stopper = true; scan();
    CHECK_EQ_INT(g_l.step, LINE_LOWER); CHECK_OUT(0, 0, 1, 1);
}

static void to_search(void) {
    to_convey(); close_after_open(); scan(); CHECK_EQ_INT(g_l.step, LINE_SEARCH);
}

static void test_work_arriving_during_search(void) {
    to_search();
    g_in.work_present = true; scan();
    CHECK_EQ_INT(g_l.step, LINE_CONVEY); CHECK_OUT(1, 0, 1, 1);
}

/* 見えるワークがあれば、探さずにそれを運ぶ。そのサイクルのあとにも探さない。 */
static void test_no_search_when_work_is_visible(void) {
    to_convey(); close_after_open();
    g_in.work_present = true;  scan(); CHECK_EQ_INT(g_l.step, LINE_CONVEY);
    g_in.work_present = false; g_in.work_at_stopper = true; scan();
    g_in.cyl_up = false; g_in.cyl_down = true; scan_ms(520);
    g_in.cyl_down = false; g_in.cyl_up = true; scan(); CHECK_EQ_INT(g_l.step, LINE_EJECT);
    eject_done();
    scan_ms(1000); CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

static void test_no_search_without_a_fault(void) {
    setup(); scan_ms(1000); CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_EQ_INT(g_out.conv_run, 0);
}

static void test_search_keeps_the_interlocks(void) {
    to_search(); g_in.door_closed = false; scan(); CHECK_FAULT();
    to_search(); g_in.online = false;      scan(); CHECK_FAULT();
    to_search(); g_in.cyl_up = false;      scan(); CHECK_EQ_INT(g_out.conv_run, 0);
    /* シリンダが上がりきるまで、探し始めない。 */
    to_convey(); g_in.cyl_up = false; close_after_open(); scan_ms(1000);
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_EQ_INT(g_out.conv_run, 0);
    g_in.cyl_up = true; scan(); CHECK_EQ_INT(g_l.step, LINE_SEARCH);
}

static void check_timeout(void (*enter)(void), line_step_t step, int limit_ms) {
    enter();
    CHECK_EQ_INT(g_l.step, step);
    scan_ms(limit_ms - SCAN_MS); CHECK_EQ_INT(g_l.step, step);
    scan();                      CHECK_FAULT();
}

static void test_timeouts(void) {
    check_timeout(to_convey, LINE_CONVEY, 10000);
    check_timeout(to_lower,  LINE_LOWER,  3200); /* 待つ0.2秒 + 下降の3秒 */
    check_timeout(to_raise,  LINE_RAISE,  3000);
    check_timeout(to_eject,  LINE_EJECT,  10000);
}

static void test_wait_has_no_timeout(void) {
    setup(); scan_ms(60000); CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

/* シリンダが下がったまま、または上限がOFFに固着していると、復帰しても異常に戻る。 */
static void test_wait_faults_when_cylinder_not_up(void) {
    setup(); scan_ms(60000);
    g_in.cyl_up = false;
    scan_ms(2990); CHECK_EQ_INT(g_l.step, LINE_WAIT);
    scan();        CHECK_FAULT();
    close_after_open(); CHECK_EQ_INT(g_l.step, LINE_WAIT);
    scan_ms(3000); CHECK_FAULT();
}

static void test_stop_causes_same_scan(void) {
    to_convey(); g_in.online = false;      scan(); CHECK_FAULT();
    to_convey(); g_in.estop_ok = false;    scan(); CHECK_FAULT();
    to_lower();  g_in.door_closed = false; scan(); CHECK_FAULT();
    to_lower();  g_in.cyl_down = true;     scan(); CHECK_FAULT(); /* 上限と下限が同時にON */
}

static void test_waits_before_first_connection(void) {
    memset(&g_l, 0, sizeof g_l); memset(&g_in, 0, sizeof g_in);
    scan_ms(1000);
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_OUT(0, 0, 0, 0);
    g_in = (line_in_t){.online = true, .cyl_up = true, .estop_ok = true, .door_closed = true};
    scan();
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_OUT(0, 0, 1, 1);
}

static void test_no_restart_without_door(void) {
    to_convey();
    g_in.online = false; scan_ms(200);
    g_in.online = true;  scan_ms(5000);
    CHECK_FAULT();
}

/* 切れている間、入力は全部0になる。0になったドアを「開いた」と数えてはいけない。 */
static void test_comm_loss_with_zeroed_inputs_does_not_reset(void) {
    to_convey();
    const line_in_t before = g_in;
    memset(&g_in, 0, sizeof g_in); scan_ms(200);
    g_in = before;                 scan_ms(5000);
    CHECK_FAULT();
}

static void test_reset_by_door(void) {
    to_convey();
    g_in.online = false; scan();
    g_in.online = true;  scan(); CHECK_FAULT();
    g_in.door_closed = false; scan_ms(500); CHECK_FAULT();
    g_in.door_closed = true;  scan();
    CHECK_EQ_INT(g_l.step, LINE_WAIT); CHECK_OUT(0, 0, 1, 1);
}

static void test_door_open_fault_resets_on_close(void) {
    to_convey();
    g_in.door_closed = false; scan(); CHECK_FAULT();
    g_in.door_closed = true;  scan(); CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

static void test_reset_refused_while_cause_remains(void) {
    to_convey();
    g_in.cyl_down = true; scan(); CHECK_FAULT();
    close_after_open();           CHECK_FAULT();
    g_in.cyl_down = false; scan_ms(1000); CHECK_FAULT();
    close_after_open();           CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

static void test_restart_with_work_at_stopper(void) {
    to_lower();
    g_in.door_closed = false; scan(); CHECK_FAULT();
    g_in.door_closed = true;  scan(); CHECK_EQ_INT(g_l.step, LINE_WAIT);
    scan(); CHECK_EQ_INT(g_l.step, LINE_LOWER);
    scan_ms(200); CHECK_OUT(0, 1, 1, 1);
}

/* ドアを開けたあとに通信が切れたら、それまでの「開いた」は数えない。
 * 切れている間に閉めても、通信が戻っただけでは動き出さない。 */
static void test_comm_loss_during_door_cycle(void) {
    to_convey();
    g_in.door_closed = false; scan(); CHECK_FAULT();
    g_in.online = false;      scan_ms(200);
    g_in.door_closed = true;  scan_ms(200);
    g_in.online = true;       scan_ms(5000); CHECK_FAULT();
    close_after_open();       CHECK_EQ_INT(g_l.step, LINE_WAIT);
}

/* 一度復帰したあとの異常でも、もう一度ドアの開け閉めが要る。 */
static void test_second_fault_needs_its_own_door_cycle(void) {
    to_convey();
    g_in.online = false; scan();
    g_in.online = true;  close_after_open(); CHECK_EQ_INT(g_l.step, LINE_WAIT);
    g_in.online = false; scan(); CHECK_FAULT();
    g_in.online = true;  scan_ms(5000); CHECK_FAULT();
}

/* 前の工程で使った時間が、次の工程や復帰のあとに残らない。 */
static void test_timers_restart_after_reset(void) {
    to_convey(); scan_ms(9000);
    close_after_open();
    g_in.work_present = true; scan(); CHECK_EQ_INT(g_l.step, LINE_CONVEY);
    scan_ms(9000); CHECK_EQ_INT(g_l.step, LINE_CONVEY);
}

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

static void test_keep_and_group(void) {
    to_hold();
    CHECK(cond(COND_ESTOP)->keep);
    CHECK_EQ_INT(cond(COND_HOLD_TIME)->group, 0);
    setup();
    CHECK(!cond(COND_CYL_UP)->keep);
}

int main(void) {
    test_one_cycle();
    test_hold_time();
    test_eject_needs_continuous_clear();
    test_conveyor_needs_cyl_up();
    test_lowering_waits_for_conveyor_to_stop();
    test_work_arriving_during_eject();
    test_work_arriving_during_convey();
    test_fault_forgets_work_behind();
    test_search_finds_work_between_sensors();
    test_work_arriving_during_search();
    test_no_search_when_work_is_visible();
    test_no_search_without_a_fault();
    test_search_keeps_the_interlocks();
    test_timeouts();
    test_wait_has_no_timeout();
    test_wait_faults_when_cylinder_not_up();
    test_stop_causes_same_scan();
    test_waits_before_first_connection();
    test_no_restart_without_door();
    test_comm_loss_with_zeroed_inputs_does_not_reset();
    test_reset_by_door();
    test_door_open_fault_resets_on_close();
    test_reset_refused_while_cause_remains();
    test_restart_with_work_at_stopper();
    test_comm_loss_during_door_cycle();
    test_second_fault_needs_its_own_door_cycle();
    test_timers_restart_after_reset();
    test_stop_keeps_step_and_causes();
    test_comm_loss_is_the_only_cause();
    test_timeout_shows_what_was_missing();
    test_conditions_stay_live_after_a_stop();
    test_wait_and_search_conditions();
    test_keep_and_group();
    TEST_REPORT("test_line");
}
