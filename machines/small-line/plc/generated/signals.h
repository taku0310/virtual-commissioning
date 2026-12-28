/* 自動生成・編集禁止: io_list/ から生成。変更は I/Oリストを編集して tools/gen_machine.py を実行 */
#ifndef SMALL_LINE_SIGNALS_H
#define SMALL_LINE_SIGNALS_H

/* 接続状態のバイト。入力（%I）の先頭にある。 */
#define HEALTH_BYTE 0

/* PLC入力（%I） */
#define S_WORK_PRESENT_BYTE 1
#define S_WORK_PRESENT_BIT 0
#define S_WORK_STOPPER_BYTE 1
#define S_WORK_STOPPER_BIT 1
#define S_CYL_UP_BYTE 1
#define S_CYL_UP_BIT 2
#define S_CYL_DOWN_BYTE 1
#define S_CYL_DOWN_BIT 3
#define S_ESTOP_OK_BYTE 1
#define S_ESTOP_OK_BIT 4
#define S_DOOR_CLOSED_BYTE 2
#define S_DOOR_CLOSED_BIT 0

/* PLC出力（%Q） */
#define Y_CONV_RUN_BYTE 0
#define Y_CONV_RUN_BIT 0
#define Y_CYL_DOWN_BYTE 0
#define Y_CYL_DOWN_BIT 1
#define Y_STOPPER_BYTE 0
#define Y_STOPPER_BIT 2
#define Y_LAMP_GREEN_BYTE 1
#define Y_LAMP_GREEN_BIT 0

#endif
