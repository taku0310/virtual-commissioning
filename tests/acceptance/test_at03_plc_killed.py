"""AT-03（後半）: 代役PLCが落ちると、OIPから見える出力が全部OFFになり、起動し直すとつながる。"""
from stack import PLC_SERVICE, wait_until

# S_WORK_PRESENT、S_CYL_UP、S_DOOR_CLOSED
WORK_WAITING = [0x0105, 0, 0, 0, 0]
# Y_CONV_RUN、Y_STOPPER、Y_LAMP_GREEN
CONVEYING = [0x0105, 0, 0, 0]


def test_at03_plc_killed(full_stack, oip, measure):
    oip.write_inputs(WORK_WAITING)
    wait_until(lambda: oip.read_outputs() == CONVEYING, 30, "コンベアが動く")
    full_stack.kill(PLC_SERVICE)
    t = wait_until(lambda: oip.read_outputs() == [0] * 4, 1, "PLCの停止で出力が全部OFF")
    measure(f"強制終了の完了から出力OFFの確認まで {t * 1000:.0f} ms")
    full_stack.start(PLC_SERVICE)
    t = wait_until(full_stack.plc_online, 30, "代役PLCの再接続", 0.2)
    measure(f"起動し直してから再接続まで {t:.1f} 秒")
