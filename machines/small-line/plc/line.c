#include "line.h"

#define CONVEY_LIMIT PLC_TIME_MS(10000)
#define CYL_LIMIT    PLC_TIME_MS(3000)
#define EJECT_LIMIT  PLC_TIME_MS(10000)
#define HOLD_TIME    PLC_TIME_MS(500)
#define CLEAR_TIME   PLC_TIME_MS(500)

static void enter(line_t *l, line_step_t step) {
    l->step        = step;
    l->in_step     = 0;
    l->clear_for   = 0;
    l->door_opened = false;
}

/* 工程の制限時間。0は制限なし。 */
static PLC_TIME step_limit(line_step_t step) {
    switch (step) {
    case LINE_CONVEY: return CONVEY_LIMIT;
    case LINE_LOWER:
    case LINE_RAISE:  return CYL_LIMIT;
    case LINE_EJECT:  return EJECT_LIMIT;
    default:          return 0;
    }
}

static bool stop_cause(const line_in_t *in) {
    return !in->online || !in->estop_ok || !in->door_closed || (in->cyl_up && in->cyl_down);
}

/* 異常からは、原因がなくなり、かつ接続中に安全ドアが開いてから閉じたときだけ戻る。
 * 切れている間の入力は0になるので、その間の「ドア開」は数えない。 */
static void run_fault(line_t *l, const line_in_t *in) {
    if (in->online && !in->door_closed) {
        l->door_opened = true;
    } else if (in->online && l->door_opened) {
        if (stop_cause(in)) l->door_opened = false; /* 原因が残っている。もう一度開け閉めが要る */
        else                enter(l, LINE_WAIT);
    }
}

static void run_steps(line_t *l, const line_in_t *in, PLC_TIME dt) {
    l->in_step += dt;
    switch (l->step) {
    case LINE_WAIT:
        if (in->work_at_stopper && in->cyl_up) enter(l, LINE_LOWER);
        else if (in->work_present && in->cyl_up) enter(l, LINE_CONVEY);
        break;
    case LINE_CONVEY:
        if (in->work_at_stopper && in->cyl_up) enter(l, LINE_LOWER);
        break;
    case LINE_LOWER:
        if (in->cyl_down) enter(l, LINE_HOLD);
        break;
    case LINE_HOLD:
        if (l->in_step >= HOLD_TIME) enter(l, LINE_RAISE);
        break;
    case LINE_RAISE:
        if (in->cyl_up) enter(l, LINE_EJECT);
        break;
    case LINE_EJECT:
        l->clear_for = in->work_at_stopper ? 0 : l->clear_for + dt;
        if (l->clear_for >= CLEAR_TIME) enter(l, LINE_WAIT);
        break;
    case LINE_FAULT:
        break;
    }
    const PLC_TIME limit = step_limit(l->step);
    if (limit && l->in_step >= limit) enter(l, LINE_FAULT);
}

void line_run(line_t *l, const line_in_t *in, line_out_t *out, PLC_TIME dt) {
    *out = (line_out_t){0};
    if (in->online) l->was_online = true;
    if (!l->was_online) return; /* 起動してから初めてつながるまでは、異常にせず待つ */

    if (l->step == LINE_FAULT)  run_fault(l, in);
    else if (stop_cause(in))    enter(l, LINE_FAULT);
    else                        run_steps(l, in, dt);
    /* 異常になったスキャンで、もうドアが開いていることがある（ドア開が原因のとき）。 */
    if (l->step == LINE_FAULT) {
        if (in->online && !in->door_closed) l->door_opened = true;
        return;
    }

    out->conv_run   = (l->step == LINE_CONVEY || l->step == LINE_EJECT) && in->cyl_up;
    out->cyl_down   = l->step == LINE_LOWER || l->step == LINE_HOLD;
    out->stopper    = l->step != LINE_EJECT;
    out->lamp_green = true;
}
