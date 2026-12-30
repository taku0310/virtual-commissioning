"""AT-05: センサーの固着、仮想リモートI/Oの停止、OIPの停止で、設計どおりに止まる。"""
import time

import pytest

from oip_client import OipClient
from oip_sim import OipSim
from stack import IO_HOST, IO_SERVICES, OIP_SERVICE, set_override, wait_until

Y_CONV_RUN, Y_LAMP_GREEN = "%QX0.0", "%QX1.0"
S_WORK_PRESENT, S_WORK_AT_STOPPER = "%IX0.0", "%IX0.1"
# パネルのアドレス
S_WORK_STOPPER, S_CYL_DOWN = 1, 3
ALL_OFF = [0] * 4
STAY_OFF_S = 3


@pytest.fixture
def sim(oip_stack):
    """シーンの1個目のワークを搬送し始めたところ。"""
    sim = OipSim()
    wait_until(sim.ready, 30, "OIPの起動", 0.2)
    wait_until(lambda: Y_CONV_RUN in sim.commands_on(), 30, "搬送の開始")
    return sim


def assert_stays_off(oip):
    end = time.monotonic() + STAY_OFF_S
    while time.monotonic() < end:
        assert oip.read_outputs() == ALL_OFF
        time.sleep(0.05)


def open_and_close_door(sim):
    sim.set_door(False)
    wait_until(lambda: not sim.state()["door_closed"], 2, "ドアが開く")
    time.sleep(0.5)
    sim.set_door(True)
    wait_until(lambda: sim.state()["door_closed"], 2, "ドアが閉まる")


def wait_reconnected(stack, sim):
    wait_until(lambda: sim.ready() and sim.state()["connected"], 30, "OIPの再接続", 0.2)
    wait_until(stack.plc_online, 30, "代役PLCの再接続", 0.2)


def test_stuck_cylinder_down(sim, oip, measure):
    set_override(S_CYL_DOWN, True, True)
    t = wait_until(lambda: oip.read_outputs() == ALL_OFF, 1, "上限と下限が両方ONでの停止")
    measure(f"固着から停止まで {t * 1000:.0f} ms")


def test_stuck_stopper_eye(sim, oip, measure):
    set_override(S_WORK_STOPPER, True, False)
    t = wait_until(lambda: oip.read_outputs() == ALL_OFF, 12, "搬送の制限時間での停止")
    measure(f"搬送の開始から停止まで {t:.2f} 秒")
    assert 9.5 <= t <= 11


def test_io_stopped(sim, oip_stack, measure):
    t0 = time.monotonic()  # 止める前から測るので、本当の時間より短くは出ない
    oip_stack.kill(*IO_SERVICES)
    wait_until(lambda: sim.commands_on() == [], 1.5, "OIPの指令が全部OFF")
    t = time.monotonic() - t0
    measure(f"停止の指示から、指令が全部OFFになるまで {t * 1000:.0f} ms")
    assert t <= 1.5


def test_io_restarted(sim, oip_stack):
    oip_stack.kill(*IO_SERVICES)
    for service in IO_SERVICES:
        oip_stack.start(service)
    wait_reconnected(oip_stack, sim)
    oip = OipClient(IO_HOST)  # 停止の前からの接続は切れているので、ここでつなぐ
    try:
        assert_stays_off(oip)
    finally:
        oip.close()
    open_and_close_door(sim)
    wait_until(lambda: Y_LAMP_GREEN in sim.commands_on(), 2, "ドアの開け閉めでの復帰")


def test_door_opened_between_sensors(sim, measure):
    """ワークがどのセンサーにも見えない所でドアを開けても、閉めれば続きから運ぶ。"""
    passed = (S_WORK_PRESENT, False)
    wait_until(lambda: passed in [(e["name"], e["value"]) for e in sim.events()], 5, "ワークが在荷センサーを抜ける", 0.02)
    open_and_close_door(sim)
    assert not [e for e in sim.events() if e["name"] == S_WORK_AT_STOPPER], "ドアが開く前に、ストッパ位置に着いた"
    t = wait_until(lambda: sim.state()["removed"] == 1, 15, "残ったワークの排出", 0.1)
    measure(f"ドアを閉めてから、残ったワークを排出するまで {t:.1f} 秒")


def test_oip_stopped(sim, oip, oip_stack, measure):
    oip_stack.kill(OIP_SERVICE)
    t = wait_until(lambda: oip.read_outputs() == ALL_OFF, 2, "OIPの停止での全出力OFF")
    measure(f"停止の指示が済んでから、全出力がOFFになるまで {t * 1000:.0f} ms")

    oip_stack.start(OIP_SERVICE)
    wait_reconnected(oip_stack, sim)
    assert_stays_off(oip)
    before = sim.state()["removed"]
    open_and_close_door(sim)
    wait_until(lambda: sim.state()["removed"] == before + 1, 30, "復帰後の1サイクル", 0.2)
