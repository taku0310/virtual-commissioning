"""OIPと、仮想リモートI/Oと代役PLCの、起動の順番。どちらが先でも、そろえば操作なしで動き出す。"""
import time

from oip_sim import OipSim
from stack import IO_SERVICES, OIP_SERVICE, PLC_SERVICE, wait_until

Y_CONV_RUN = "%QX0.0"
ALONE_S = 5


def wait_conveyor(sim, measure):
    t = wait_until(lambda: sim.ready() and Y_CONV_RUN in sim.commands_on(), 30, "搬送の開始", 0.2)
    measure(f"そろってから搬送の開始まで {t:.1f} 秒")


def test_oip_started_last(empty_stack, measure):
    empty_stack.up(*IO_SERVICES, PLC_SERVICE)
    wait_until(empty_stack.plc_status, 10, "代役PLCの起動", 0.2)
    end = time.monotonic() + ALONE_S
    while time.monotonic() < end:
        assert empty_stack.plc_status()["devices"] == {"online": 0, "total": 1}
        time.sleep(0.2)
    empty_stack.up(OIP_SERVICE)
    wait_conveyor(OipSim(), measure)


def test_oip_started_first(empty_stack, measure):
    sim = OipSim()
    empty_stack.up(OIP_SERVICE)
    wait_until(sim.ready, 30, "OIPの起動", 0.2)
    end = time.monotonic() + ALONE_S
    while time.monotonic() < end:
        assert not sim.state()["connected"]
        time.sleep(0.2)
    empty_stack.up(*IO_SERVICES, PLC_SERVICE)
    wait_conveyor(sim, measure)
