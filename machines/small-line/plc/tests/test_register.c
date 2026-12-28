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

int main(void) {
    test_health_byte();
    test_addresses();
    test_door_and_estop();
    TEST_REPORT("test_register");
}
