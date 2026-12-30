/* 小型設備の論理を、代役PLCのプロセスイメージにつなぐ。番地は signals.h（I/Oリストから生成）。
 * 工程、条件、停止原因は、日本語の名前を付けて記録の登録口（plc_diag）にも渡す。 */
#include "generated/signals.h"
#include "line.h"
#include "softplc/user_program.h"

#include <stdio.h>

#define HEALTH_ONLINE 1 /* 0=切断、2=EPATHの食い違い */

#define IN(sig)     plc_pi_get_bit(ctx->pi, PLC_AREA_I, sig##_BYTE, sig##_BIT)
#define OUT(sig, v) plc_pi_set_bit(ctx->pi, PLC_AREA_Q, sig##_BYTE, sig##_BIT, (v))
#define COUNT(a) (sizeof(a) / sizeof(a)[0])

/* 記録の工程の番号。0は「まだ記録がない」と区別するため使わない。 */
#define STEP_ID(step) ((uint16_t)((step) + 1))

static const struct { line_step_t step; const char *name; } STEPS[] = {
    {LINE_WAIT, "待機"},  {LINE_CONVEY, "搬送"}, {LINE_LOWER, "下降"},  {LINE_HOLD, "保持"},
    {LINE_RAISE, "上昇"}, {LINE_EJECT, "排出"},  {LINE_SEARCH, "探索"},
};

/* met と unmet は、成立、不成立のときの値の表示。NULL は時間の条件で、過ぎた時間を表示する。 */
typedef struct {
    line_cond_id_t id;
    const char    *name, *required, *met, *unmet;
} cond_name_t;

static const cond_name_t CONDS[] = {
    {COND_CYL_UP, "シリンダ上限", "ON", "ON", "OFF"},
    {COND_CYL_DOWN, "シリンダ下限", "ON", "ON", "OFF"},
    {COND_AT_STOPPER, "ストッパ位置検出", "ON", "ON", "OFF"},
    {COND_PRESENT, "ワーク在荷", "ON", "ON", "OFF"},
    {COND_FOLLOWER, "次のワークの記憶", "あり", "あり", "なし"},
    {COND_SEARCH_DUE, "復帰後の探索", "あり", "あり", "なし"},
    {COND_STOPPER_CLEAR, "ストッパ位置が空いている時間", "0.5秒以上", NULL, NULL},
    {COND_HOLD_TIME, "保持の時間", "0.5秒以上", NULL, NULL},
    {COND_SEARCH_TIME, "探索の時間", "5秒以上", NULL, NULL},
    {COND_LINK, "リモートI/Oの接続", "接続中", "接続中", "切断"},
    {COND_ESTOP, "非常停止解除", "ON", "ON", "OFF"},
    {COND_DOOR, "安全ドア閉", "ON", "ON", "OFF"},
    {COND_LIMITS, "シリンダ上限と下限の同時ON", "なし", "なし", "あり"},
};

static const struct { line_cause_t cause; const char *text, *recovery; } CAUSES[] = {
    {CAUSE_LINK, "リモートI/Oとの通信が切れた", "通信が戻ってから、安全ドアを開けて閉める"},
    {CAUSE_ESTOP, "非常停止解除がOFFになった", "非常停止を解除してから、安全ドアを開けて閉める"},
    {CAUSE_DOOR, "安全ドアが開いた", "原因をなくしてから、安全ドアを閉める。動かなければ、もう一度開けて閉める"},
    {CAUSE_LIMITS, "シリンダ上限と下限が同時にONになった", "センサーを直してから、安全ドアを開けて閉める"},
    {CAUSE_TIMEOUT, "工程が制限時間内に終わらなかった", "成立していない条件を直してから、安全ドアを開けて閉める"},
};

typedef struct {
    line_t      line;
    plc_diag_t *diag;
} program_t;

/* 時間は小数2桁に切り捨てる。四捨五入すると、0.5秒に届いていないのに 0.50秒 と出る。 */
static void format_seconds(char out[PLC_DIAG_VALUE_MAX], PLC_TIME elapsed) {
    const long long centi = elapsed / PLC_TIME_MS(10);
    snprintf(out, PLC_DIAG_VALUE_MAX, "%lld.%02lld秒", centi / 100, centi % 100);
}

static void report_cond(plc_diag_t *d, const line_cond_t *c) {
    char        seconds[PLC_DIAG_VALUE_MAX];
    const char *value = NULL;
    for (size_t i = 0; i < COUNT(CONDS); ++i) {
        if (CONDS[i].id == c->id) value = c->ok ? CONDS[i].met : CONDS[i].unmet;
    }
    if (!value) {
        format_seconds(seconds, c->elapsed);
        value = seconds;
    }
    plc_diag_cond(d, (uint16_t)c->id, c->keep ? PLC_DIAG_KEEP : PLC_DIAG_ADVANCE, c->group, c->ok, value);
}

static plc_diag_state_t diag_state(const line_t *l) {
    if (l->step == LINE_FAULT) return PLC_DIAG_STOPPED;
    return l->was_online ? PLC_DIAG_RUNNING : PLC_DIAG_WAIT_LINK;
}

/* 異常の間は、止まる直前の工程と、止まったスキャンの原因を渡す。条件は今の入力で答える。 */
static void report(plc_diag_t *d, const line_t *l, const line_in_t *in) {
    const bool        stopped = l->step == LINE_FAULT;
    const line_step_t step    = stopped ? l->stopped_step : l->step;
    plc_diag_begin(d, diag_state(l), STEP_ID(step), l->in_step);

    line_cond_t  conds[LINE_MAX_CONDS];
    const size_t n = line_conds(l, in, conds);
    for (size_t i = 0; i < n; ++i) report_cond(d, &conds[i]);

    for (size_t i = 0; stopped && i < COUNT(CAUSES); ++i) {
        if (l->causes & LINE_CAUSE_BIT(CAUSES[i].cause)) plc_diag_cause(d, (uint16_t)CAUSES[i].cause);
    }
}

static plc_status_t define_steps(plc_diag_t *d) {
    plc_status_t status = PLC_OK;
    for (size_t i = 0; status == PLC_OK && i < COUNT(STEPS); ++i) {
        status = plc_diag_define_step(d, STEP_ID(STEPS[i].step), STEPS[i].name, line_step_limit(STEPS[i].step));
    }
    return status;
}

static plc_status_t define_conds(plc_diag_t *d) {
    plc_status_t status = PLC_OK;
    for (size_t i = 0; status == PLC_OK && i < COUNT(CONDS); ++i) {
        status = plc_diag_define_cond(d, (uint16_t)CONDS[i].id, CONDS[i].name, CONDS[i].required);
    }
    return status;
}

static plc_status_t define_causes(plc_diag_t *d) {
    plc_status_t status = PLC_OK;
    for (size_t i = 0; status == PLC_OK && i < COUNT(CAUSES); ++i) {
        status = plc_diag_define_cause(d, (uint16_t)CAUSES[i].cause, CAUSES[i].text, CAUSES[i].recovery);
    }
    return status;
}

/* 登録に失敗したら、その結果を返して代役PLCの起動をやめる（名前のない記録を残さない）。 */
static plc_status_t define_all(plc_diag_t *d) {
    plc_status_t status = define_steps(d);
    if (status == PLC_OK) status = define_conds(d);
    if (status == PLC_OK) status = define_causes(d);
    return status;
}

static void small_line_program(plc_pou_ctx_t *ctx) {
    program_t *p = ctx->user;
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
    line_run(&p->line, &in, &out, ctx->dt);
    report(p->diag, &p->line, &in);
    OUT(Y_CONV_RUN, out.conv_run);
    OUT(Y_CYL_DOWN, out.cyl_down);
    OUT(Y_STOPPER, out.stopper);
    OUT(Y_LAMP_GREEN, out.lamp_green);
}

plc_status_t softplc_register_programs(plc_runtime_t *rt) {
    static program_t program;
    program = (program_t){.diag = plc_runtime_diag(rt)};
    const plc_status_t status = define_all(program.diag);
    if (status != PLC_OK) return status;
    return plc_runtime_add_program(rt, "small-line", small_line_program, &program);
}
