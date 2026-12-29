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

/* 工程の制限時間。0は制限なし。 */
static PLC_TIME step_limit(line_step_t step) {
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

static bool stop_cause(const line_in_t *in) {
    return !in->online || !in->estop_ok || !in->door_closed || (in->cyl_up && in->cyl_down);
}

/* 異常からは、原因がなくなり、かつ接続中に安全ドアが開いてから閉じたときだけ戻る。
 * 切れている間の入力は信用できないので、通信が切れたら開け閉めを最初からやり直してもらう。 */
static void run_fault(line_t *l, const line_in_t *in) {
    if (!in->online) {
        l->door_opened = false;
    } else if (!in->door_closed) {
        l->door_opened = true;
    } else if (l->door_opened) {
        if (stop_cause(in)) l->door_opened = false; /* 原因が残っている。もう一度開け閉めが要る */
        else {
            enter(l, LINE_WAIT);
            l->search = true;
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

/* 待機か探索の次の工程。ワークがストッパ位置に残っていれば、搬送を飛ばす。 */
static line_step_t find_work(const line_t *l, const line_in_t *in) {
    if (!in->cyl_up)                    return l->step;
    if (in->work_at_stopper)            return LINE_LOWER;
    if (in->work_present || l->follower) return LINE_CONVEY;
    return l->search ? LINE_SEARCH : l->step;
}

/* 待機以外の工程が終わったか。 */
static bool step_done(const line_t *l, const line_in_t *in) {
    switch (l->step) {
    case LINE_CONVEY: return in->work_at_stopper && in->cyl_up;
    case LINE_LOWER:  return in->cyl_down;
    case LINE_HOLD:   return l->in_step >= HOLD_TIME;
    case LINE_RAISE:  return in->cyl_up;
    case LINE_EJECT:  return l->clear_for >= CLEAR_TIME;
    default:          return false;
    }
}

static line_step_t next_step(const line_t *l, const line_in_t *in) {
    if (l->step == LINE_WAIT) return find_work(l, in);
    if (l->step == LINE_SEARCH) {
        /* なければ異常にせず待つ。止まっている間に、人が取り除いたのかもしれない。 */
        return l->in_step >= SEARCH_TIME ? LINE_WAIT : find_work(l, in);
    }
    if (!step_done(l, in))    return l->step;
    return l->step == LINE_EJECT ? LINE_WAIT : (line_step_t)(l->step + 1);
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
    if (l->step == LINE_WAIT && l->not_up_for >= CYL_LIMIT) enter(l, LINE_FAULT);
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
        l->follower = false; /* 止まっている間に、人がワークを取り除くかもしれない */
        if (in->online && !in->door_closed) l->door_opened = true;
        return;
    }

    out->conv_run   = moves_work(l->step) && in->cyl_up;
    out->cyl_down   = (l->step == LINE_LOWER && l->in_step >= STOP_TIME) || l->step == LINE_HOLD;
    out->stopper    = l->step != LINE_EJECT;
    out->lamp_green = true;
}
