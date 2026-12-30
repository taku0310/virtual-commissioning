/**
 * @file line.h
 * @brief 小型設備の1サイクルの論理（設計書6章）。
 *
 * 通信もプロセスイメージも知らない。時間は dt で受け取るので、試験は実時間を待たない。
 */
#ifndef SMALL_LINE_LINE_H
#define SMALL_LINE_LINE_H

#include <stdbool.h>

#include "softplc/plc_types.h"

/* 1サイクルは、待機から排出まで、この並びの順に進む。 */
typedef enum {
    LINE_WAIT,   /* 待機 */
    LINE_CONVEY, /* 搬送 */
    LINE_LOWER,  /* 下降。コンベアが止まるのを待ってから下げる */
    LINE_HOLD,   /* 保持 */
    LINE_RAISE,  /* 上昇 */
    LINE_EJECT,  /* 排出 */
    LINE_SEARCH, /* 探索。異常から復帰したあと、センサーの間に残ったワークを運ぶ */
    LINE_FAULT   /* 異常。安全ドアの開け閉めで復帰する */
} line_step_t;

typedef struct {
    bool online; /* リモートI/Oと接続中。偽のとき、ほかの入力は信用できない */
    bool work_present, work_at_stopper;
    bool cyl_up, cyl_down;
    bool estop_ok, door_closed;
} line_in_t;

typedef struct {
    bool conv_run, cyl_down, stopper, lamp_green;
} line_out_t;

/** 0で初期化して使う。 */
typedef struct {
    line_step_t step;
    PLC_TIME    in_step;     /* 今の工程に入ってからの時間 */
    PLC_TIME    clear_for;   /* 排出中、ストッパ位置が空いている時間 */
    PLC_TIME    not_up_for;  /* 待機中、シリンダ上限がOFFの時間 */
    bool        was_present; /* 前のスキャンの在荷 */
    bool        follower;    /* 次のワークが、コンベアの運転中に在荷センサーに来た。覚えるのは1個分 */
    bool        search;      /* 異常から復帰したので、残ったワークを探す */
    bool        was_online;  /* 一度でも接続した */
    bool        door_opened; /* 異常のあと、接続中にドアが開いた */
} line_t;

/** 1スキャン分進める。 @param dt 前のスキャンからの時間（ナノ秒、0以上） */
void line_run(line_t *l, const line_in_t *in, line_out_t *out, PLC_TIME dt);

#endif
