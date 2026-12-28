/* 小型設備の論理を、代役PLCのプロセスイメージにつなぐ。番地は signals.h（I/Oリストから生成）。 */
#include "generated/signals.h"
#include "line.h"
#include "softplc/user_program.h"

#define HEALTH_ONLINE 1 /* 0=切断、2=EPATHの食い違い */

#define IN(sig)     plc_pi_get_bit(ctx->pi, PLC_AREA_I, sig##_BYTE, sig##_BIT)
#define OUT(sig, v) plc_pi_set_bit(ctx->pi, PLC_AREA_Q, sig##_BYTE, sig##_BIT, (v))

static void small_line_program(plc_pou_ctx_t *ctx) {
    const line_in_t in = {
        .online          = plc_pi_get_byte(ctx->pi, PLC_AREA_I, HEALTH_BYTE) == HEALTH_ONLINE,
        .work_present    = IN(S_WORK_PRESENT),
        .work_at_stopper = IN(S_WORK_STOPPER),
        .cyl_up          = IN(S_CYL_UP),
        .cyl_down        = IN(S_CYL_DOWN),
        .estop_ok        = IN(S_ESTOP_OK),
        .door_closed     = IN(S_DOOR_CLOSED),
    };
    line_out_t out;
    line_run(ctx->user, &in, &out, ctx->dt);
    OUT(Y_CONV_RUN, out.conv_run);
    OUT(Y_CYL_DOWN, out.cyl_down);
    OUT(Y_STOPPER, out.stopper);
    OUT(Y_LAMP_GREEN, out.lamp_green);
}

plc_status_t softplc_register_programs(plc_runtime_t *rt) {
    static line_t line;
    line = (line_t){0};
    return plc_runtime_add_program(rt, "small-line", small_line_program, &line);
}
