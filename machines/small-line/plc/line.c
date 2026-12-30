#include "line.h"

#define CONVEY_LIMIT PLC_TIME_MS(10000)
#define CYL_LIMIT    PLC_TIME_MS(3000)
#define EJECT_LIMIT  PLC_TIME_MS(10000)
#define HOLD_TIME    PLC_TIME_MS(500)
#define CLEAR_TIME   PLC_TIME_MS(500)
#define SEARCH_TIME  PLC_TIME_MS(5000) /* 在荷センサーからストッパまで運ぶ時間より長くする */
#define STOP_TIME    PLC_TIME_MS(200) /* コンベアの指令をOFFにしてから、下げ始めるまで */

static void enter(line_t *l, line_step_t step) {
    l->step        = step;
    l->in_step     = 0;
    l->clear_for   = 0;
    l->not_up_for  = 0;
    l->door_opened = false;
}

/* 異常で止める。時間と follower は、止まった瞬間の条件を答えるのに使うので消さない。 */
static void stop(line_t *l, unsigned causes) {
    l->stopped_step = l->step;
    l->causes       = causes;
    l->step         = LINE_FAULT;
    l->door_opened  = false;
}

PLC_TIME line_step_limit(line_step_t step) {
    switch (step) {
    case LINE_CONVEY: return CONVEY_LIMIT;
    case LINE_LOWER:  return STOP_TIME + CYL_LIMIT;
    case LINE_RAISE:  return CYL_LIMIT;
    case LINE_EJECT:  return EJECT_LIMIT;
    default:          return 0;
    }
}

static bool moves_work(line_step_t step) {
    return step == LINE_CONVEY || step == LINE_EJECT || step == LINE_SEARCH;
}

/* 運転を続けられない原因。切れているときは、ほかの入力を信用できないので、切断だけにする。 */
static unsigned stop_causes(const line_in_t *in) {
    if (!in->online) return LINE_CAUSE_BIT(CAUSE_LINK);
    unsigned causes = 0;
    if (!in->estop_ok)              causes |= LINE_CAUSE_BIT(CAUSE_ESTOP);
    if (!in->door_closed)           causes |= LINE_CAUSE_BIT(CAUSE_DOOR);
    if (in->cyl_up && in->cyl_down) causes |= LINE_CAUSE_BIT(CAUSE_LIMITS);
    return causes;
}

/* 異常からは、原因がなくなり、かつ接続中に安全ドアが開いてから閉じたときだけ戻る。
 * 切れている間の入力は信用できないので、通信が切れたら開け閉めを最初からやり直してもらう。 */
static void run_fault(line_t *l, const line_in_t *in) {
    if (!in->online) {
        l->door_opened = false;
    } else if (!in->door_closed) {
        l->door_opened = true;
    } else if (l->door_opened) {
        if (stop_causes(in)) l->door_opened = false; /* 原因が残っている。もう一度開け閉めが要る */
        else {
            enter(l, LINE_WAIT);
            l->follower = false; /* 止まっている間に、人がワークを取り除いたかもしれない */
            l->search   = true;
        }
    }
}

/* 次のワークを覚える。運転中に在荷センサーを抜けると、待機に戻ったとき、どのセンサーにも見えない。
 * 搬送中は、運んでいるワーク自身と区別するため、新しく来たときだけ数える。 */
static void watch_follower(line_t *l, const line_in_t *in) {
    if (l->step == LINE_EJECT && in->work_present) l->follower = true;
    if (l->step == LINE_CONVEY && in->work_present && !l->was_present) l->follower = true;
    l->was_present = in->work_present;
}

static line_cond_t need(line_cond_id_t id, uint8_t group, bool ok) {
    return (line_cond_t){.id = id, .group = group, .ok = ok};
}

static line_cond_t need_time(line_cond_id_t id, uint8_t group, PLC_TIME elapsed, PLC_TIME limit) {
    return (line_cond_t){.id = id, .group = group, .ok = elapsed >= limit, .elapsed = elapsed};
}

/* 工程を進める条件。進める判定（run_steps）と、外に見せる条件（line_conds）の両方がこれを使う。 */
static size_t step_conds(line_step_t step, const line_t *l, const line_in_t *in, line_cond_t *out) {
    size_t n = 0;
    switch (step) {
    case LINE_WAIT:
        out[n++] = need(COND_CYL_UP, 0, in->cyl_up);
        out[n++] = need(COND_AT_STOPPER, 1, in->work_at_stopper);
        out[n++] = need(COND_PRESENT, 1, in->work_present);
        out[n++] = need(COND_FOLLOWER, 1, l->follower);
        if (l->search) out[n++] = need(COND_SEARCH_DUE, 1, true);
        break;
    case LINE_CONVEY:
        out[n++] = need(COND_AT_STOPPER, 0, in->work_at_stopper);
        out[n++] = need(COND_CYL_UP, 0, in->cyl_up);
        break;
    case LINE_LOWER: out[n++] = need(COND_CYL_DOWN, 0, in->cyl_down); break;
    case LINE_HOLD:  out[n++] = need_time(COND_HOLD_TIME, 0, l->in_step, HOLD_TIME); break;
    case LINE_RAISE: out[n++] = need(COND_CYL_UP, 0, in->cyl_up); break;
    case LINE_EJECT: out[n++] = need_time(COND_STOPPER_CLEAR, 0, l->clear_for, CLEAR_TIME); break;
    case LINE_SEARCH: /* 時間がたつか、シリンダが上にあってワークが見えたら終わる */
        out[n++] = need(COND_CYL_UP, 1, in->cyl_up);
        out[n++] = need_time(COND_SEARCH_TIME, 1, l->in_step, SEARCH_TIME);
        out[n++] = need(COND_AT_STOPPER, 2, in->work_at_stopper);
        out[n++] = need(COND_PRESENT, 2, in->work_present);
        out[n++] = need_time(COND_SEARCH_TIME, 2, l->in_step, SEARCH_TIME);
        break;
    case LINE_FAULT: break; /* 工程ではない */
    }
    return n;
}

/* 運転を続ける条件。成否は、止める判定と同じ stop_causes から作る。 */
static size_t keep_conds(const line_in_t *in, line_cond_t *out) {
    static const struct { line_cond_id_t id; line_cause_t cause; } KEEP[] = {
        {COND_LINK, CAUSE_LINK}, {COND_ESTOP, CAUSE_ESTOP}, {COND_DOOR, CAUSE_DOOR}, {COND_LIMITS, CAUSE_LIMITS},
    };
    const unsigned causes = stop_causes(in);
    const size_t   count  = in->online ? sizeof KEEP / sizeof KEEP[0] : 1; /* 切れていれば、先頭の接続だけ */
    for (size_t i = 0; i < count; ++i) {
        out[i] = (line_cond_t){.id = KEEP[i].id, .keep = true, .ok = !(causes & LINE_CAUSE_BIT(KEEP[i].cause))};
    }
    return count;
}

size_t line_conds(const line_t *l, const line_in_t *in, line_cond_t out[LINE_MAX_CONDS]) {
    const line_step_t step = l->step == LINE_FAULT ? l->stopped_step : l->step;
    const size_t      n    = in->online ? step_conds(step, l, in, out) : 0;
    return n + keep_conds(in, out + n);
}

/* 必須の条件が全部そろい、どの組も1つ以上そろったか。 */
static bool conds_met(const line_cond_t *c, size_t n) {
    unsigned groups = 0, met = 0;
    for (size_t i = 0; i < n; ++i) {
        if (c[i].group == 0 && !c[i].ok) return false;
        groups |= 1u << c[i].group;
        if (c[i].ok) met |= 1u << c[i].group;
    }
    return met == groups;
}

static bool cond_ok(const line_cond_t *c, size_t n, line_cond_id_t id) {
    for (size_t i = 0; i < n; ++i) {
        if (c[i].id == id) return c[i].ok;
    }
    return false;
}

/* 条件がそろったときの次の工程。ワークがストッパ位置に残っていれば、搬送を飛ばす。 */
static line_step_t step_after(line_step_t step, const line_cond_t *c, size_t n) {
    switch (step) {
    case LINE_WAIT:
        if (cond_ok(c, n, COND_AT_STOPPER)) return LINE_LOWER;
        return cond_ok(c, n, COND_PRESENT) || cond_ok(c, n, COND_FOLLOWER) ? LINE_CONVEY : LINE_SEARCH;
    case LINE_SEARCH:
        /* なければ異常にせず待つ。止まっている間に、人が取り除いたのかもしれない。 */
        if (cond_ok(c, n, COND_SEARCH_TIME)) return LINE_WAIT;
        return cond_ok(c, n, COND_AT_STOPPER) ? LINE_LOWER : LINE_CONVEY;
    case LINE_EJECT: return LINE_WAIT;
    default:         return (line_step_t)(step + 1);
    }
}

static line_step_t next_step(const line_t *l, const line_in_t *in) {
    line_cond_t  c[LINE_MAX_CONDS];
    const size_t n = step_conds(l->step, l, in, c);
    return conds_met(c, n) ? step_after(l->step, c, n) : l->step;
}

static void run_steps(line_t *l, const line_in_t *in, PLC_TIME dt) {
    l->in_step += dt;
    l->clear_for = in->work_at_stopper ? 0 : l->clear_for + dt; /* 使うのは排出だけ */
    l->not_up_for = in->cyl_up ? 0 : l->not_up_for + dt;            /* 使うのは待機だけ */
    watch_follower(l, in);

    const line_step_t next = next_step(l, in);
    if (next != l->step) {
        if (next == LINE_CONVEY) l->follower = false; /* これから運ぶ */
        l->search = false;                            /* 探すのは、復帰のあと1回だけ */
        enter(l, next);
        return;
    }
    const PLC_TIME limit = line_step_limit(l->step);
    const bool     late  = limit && l->in_step >= limit;
    if (late || (l->step == LINE_WAIT && l->not_up_for >= CYL_LIMIT)) stop(l, LINE_CAUSE_BIT(CAUSE_TIMEOUT));
}

void line_run(line_t *l, const line_in_t *in, line_out_t *out, PLC_TIME dt) {
    *out = (line_out_t){0};
    if (in->online) l->was_online = true;
    if (!l->was_online) return; /* 起動してから初めてつながるまでは、異常にせず待つ */

    const unsigned causes = stop_causes(in);
    if (l->step == LINE_FAULT) run_fault(l, in);
    else if (causes)           stop(l, causes);
    else                       run_steps(l, in, dt);
    /* 異常になったスキャンで、もうドアが開いていることがある（ドア開が原因のとき）。 */
    if (l->step == LINE_FAULT) {
        if (in->online && !in->door_closed) l->door_opened = true;
        return;
    }

    out->conv_run   = moves_work(l->step) && in->cyl_up;
    out->cyl_down   = (l->step == LINE_LOWER && l->in_step >= STOP_TIME) || l->step == LINE_HOLD;
    out->stopper    = l->step != LINE_EJECT;
    out->lamp_green = true;
}
