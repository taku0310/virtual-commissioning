/* プロセスイメージの番地の試験。番地は要件定義書5.3の「代役PLC」の列をそのまま書く。 */
#define _POSIX_C_SOURCE 200809L /* nanosleep */
#include "softplc/user_program.h"
#include "test_util.h"

#include <time.h>

static plc_runtime_t       *g_rt;
static plc_process_image_t *g_pi;

static void set_i(size_t byte, unsigned bit, bool v) { plc_pi_set_bit(g_pi, PLC_AREA_I, byte, bit, v); }
static bool q(size_t byte, unsigned bit) { return plc_pi_get_bit(g_pi, PLC_AREA_Q, byte, bit); }
static void scan(void) { CHECK_EQ_INT(plc_runtime_scan_once(g_rt), PLC_OK); }

static void wait_ms(long ms) { nanosleep(&(struct timespec){.tv_nsec = ms * 1000000}, NULL); }

static void setup(PLC_BYTE health) {
    plc_runtime_config_t rc;
    plc_runtime_config_init(&rc);
    rc.cycle_us = 0;
    rc.i_bytes = 11; /* 接続状態1 + 入力10 */
    rc.q_bytes = 8;
    g_rt = plc_runtime_create(&rc);
    g_pi = plc_runtime_image(g_rt);
    CHECK_EQ_INT(softplc_register_programs(g_rt), PLC_OK);
    plc_pi_set_byte(g_pi, PLC_AREA_I, 0, health);
    set_i(1, 2, true); /* S_CYL_UP */
    set_i(1, 4, true); /* S_ESTOP_OK */
    set_i(2, 0, true); /* S_DOOR_CLOSED */
}
static void teardown(void) { plc_runtime_destroy(g_rt); }

static void test_health_byte(void) {
    const struct { PLC_BYTE health; bool lamp; } cases[] = {{0, false}, {1, true}, {2, false}};
    for (size_t i = 0; i < 3; ++i) {
        setup(cases[i].health); scan();
        CHECK_EQ_INT(q(1, 0), cases[i].lamp); /* Y_LAMP_GREEN */
        teardown();
    }
}

static void test_addresses(void) {
    setup(1); scan();
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 0), 0x04); /* Y_STOPPER だけ */
    set_i(1, 0, true); scan();                                /* S_WORK_PRESENT */
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 0), 0x05); /* + Y_CONV_RUN */
    set_i(1, 1, true); scan();                                /* S_WORK_STOPPER: コンベアだけ止まる */
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 0), 0x04);
    wait_ms(250); scan();
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 0), 0x06); /* Y_CYL_DOWN + Y_STOPPER */
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 1), 0x01); /* Y_LAMP_GREEN */
    set_i(1, 3, true); scan();                                /* S_CYL_DOWN: 上限と同時 */
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 0), 0x00);
    CHECK_EQ_INT(plc_pi_get_byte(g_pi, PLC_AREA_Q, 1), 0x00);
    teardown();
}

static void test_door_and_estop(void) {
    setup(1); scan(); CHECK(q(1, 0));
    set_i(2, 0, false); scan(); CHECK(!q(1, 0)); /* S_DOOR_CLOSED */
    teardown();
    setup(1); scan(); CHECK(q(1, 0));
    set_i(1, 4, false); scan(); CHECK(!q(1, 0)); /* S_ESTOP_OK */
    teardown();
}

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

/* 時間の条件（番号7、8、9）の required は、line.c の時間と別に書くので、決め打ちで確かめる。 */
static void test_time_conds_say_how_long(void) {
    static const struct { uint16_t id; const char *required; } want[] = {
        {7, "0.5秒以上"}, {8, "0.5秒以上"}, {9, "5秒以上"},
    };
    setup(1);
    const plc_diag_defs_t *d = &plc_runtime_diag(g_rt)->defs;
    for (size_t i = 0; i < 3; ++i) {
        const char *required = NULL;
        for (uint32_t k = 0; k < d->cond_count; ++k) {
            if (d->conds[k].id == want[i].id) required = d->conds[k].required;
        }
        CHECK(required && strcmp(required, want[i].required) == 0);
    }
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

static void test_reports_kind_and_group(void) {
    setup(1); scan(); CHECK_EQ_INT(now()->step, 1);
    const plc_diag_active_t *door = reported(12), *estop = reported(11), *up = reported(1), *present = reported(4);
    CHECK(estop && estop->kind == PLC_DIAG_KEEP && estop->group == 0);
    CHECK(door && door->kind == PLC_DIAG_KEEP && door->group == 0);
    CHECK(up && up->kind == PLC_DIAG_ADVANCE && up->group == 0);
    CHECK(present && present->kind == PLC_DIAG_ADVANCE && present->group == 1);
    teardown();
}

/* 保持の工程を、約1ミリ秒ごとの scan で抜ける。条件8の表示に 0.49秒、0.50秒 が出たかを足し込む。 */
static void watch_hold(bool *saw_049, bool *saw_050) {
    setup(1); set_i(1, 1, true); scan();
    set_i(1, 2, false); set_i(1, 3, true); scan(); CHECK_EQ_INT(now()->step, 4);
    while (now()->state == PLC_DIAG_RUNNING && now()->step == 4) {
        const plc_diag_active_t *c = reported(8);
        if (c && strcmp(c->value, "0.49秒") == 0) *saw_049 = true;
        if (c && strcmp(c->value, "0.50秒") == 0) *saw_050 = true;
        wait_ms(1); scan();
    }
    CHECK_EQ_INT(now()->step, 5);
    teardown();
}

/* 0.5秒に届くまでは 0.50秒 と出さない（切り捨て）。本物の時計なので、遅い環境では 0.49秒 の
 * 10ミリ秒を丸ごと飛び越すことがある。そのため、見えるまで5回までやり直す。 */
static void test_truncates_elapsed_time(void) {
    bool saw_049 = false, saw_050 = false;
    for (int k = 0; k < 5 && !saw_049; ++k) watch_hold(&saw_049, &saw_050);
    CHECK(saw_049);
    CHECK(!saw_050);
}

static void test_registering_twice_is_refused(void) {
    setup(1);
    CHECK_EQ_INT(softplc_register_programs(g_rt), PLC_ERR_STATE);
    teardown();
}

int main(void) {
    test_health_byte();
    test_addresses();
    test_door_and_estop();
    test_everything_is_registered();
    test_time_conds_say_how_long();
    test_reports_link_and_running();
    test_reports_a_stop();
    test_reports_a_timeout();
    test_reports_elapsed_time();
    test_reports_kind_and_group();
    test_truncates_elapsed_time();
    test_registering_twice_is_refused();
    TEST_REPORT("test_register");
}
