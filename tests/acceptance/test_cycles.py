"""模擬設備を相手にした連続運転と、センサー固着での停止（FR-14）。"""
import time

import pytest

from plant_stub import Plant, run_plant
from stack import set_override, wait_until

ONE_CYCLE = ["S_WORK_PRESENT+", "S_WORK_PRESENT-", "S_WORK_STOPPER+", "S_CYL_UP-",
             "S_CYL_DOWN+", "S_CYL_DOWN-", "S_CYL_UP+", "S_WORK_STOPPER-"]
Y_CYL_DOWN = 0x02
S_CYL_DOWN = 3  # パネルのアドレス


@pytest.fixture
def plant(full_stack):
    wait_until(full_stack.plc_online, 30, "代役PLCの接続", 0.2)
    return Plant()


def run_until(oip, plant, done, timeout_s, what):
    """done(出力) が真になるまで模擬設備を動かし、かかった秒数を返す。"""
    t0 = time.monotonic()

    def stop(outputs):
        assert time.monotonic() - t0 <= timeout_s, f"{timeout_s}秒以内に起きなかった: {what}"
        return done(outputs)

    run_plant(oip, plant, stop)
    return time.monotonic() - t0


def run_for(oip, plant, seconds):
    end = time.monotonic() + seconds
    run_plant(oip, plant, lambda _outputs: time.monotonic() >= end)


def test_20_cycles(oip, plant, measure):
    t = run_until(oip, plant, lambda _o: plant.completed == 20, 180, "20サイクル")
    assert plant.completed == 20
    assert plant.events == ONE_CYCLE * 20
    measure(f"20サイクルを {t:.1f} 秒で完了")


def test_stuck_sensor_stops_line(oip, plant, measure):
    set_override(S_CYL_DOWN, True, False)
    try:
        run_until(oip, plant, lambda o: o[0] & Y_CYL_DOWN, 20, "下降の開始")
        t = run_until(oip, plant, lambda o: o == [0] * 4, 4, "制限時間での停止")
        measure(f"下降の開始から停止まで {t:.2f} 秒")
        assert t >= 2.8  # 制限時間3秒より明らかに早く止まるのは、別の原因
    finally:
        set_override(S_CYL_DOWN, False)

    end = time.monotonic() + 2
    while time.monotonic() < end:  # 強制を外しただけでは動き出さない
        run_for(oip, plant, 0.1)
        assert oip.read_outputs() == [0] * 4

    done_before = plant.completed
    plant.door_closed = False
    run_for(oip, plant, 0.5)
    plant.door_closed = True
    run_until(oip, plant, lambda _o: plant.completed == done_before + 1, 20, "復帰後の1サイクル")
