"""異常で止まっているときに、OIPをすぐ（1秒以内に）実行し直しても、ドアを開けて閉めるまで動き出さない。

画面なしのOIPは起動に時間がかかるので、模擬設備のつなぎ直しで試す。
"""
import time

import pytest

from oip_client import OipClient
from plant_stub import Plant, run_plant
from stack import IO_HOST, IO_SERVICES, PLC_SERVICE

ALL_OFF = [0] * 4
Y_CONV_RUN = 0x01


def run_until(client, plant, done, timeout_s, what):
    limit = time.monotonic() + timeout_s

    def stop(outputs):
        assert time.monotonic() < limit, f"{timeout_s}秒以内に起きなかった: {what}"
        return done(outputs)

    run_plant(client, plant, stop)


@pytest.fixture
def timed_stack(empty_stack):
    empty_stack.up(*IO_SERVICES, PLC_SERVICE)
    return empty_stack


def test_quick_restart_does_not_reset_fault(timed_stack):
    plant, client = Plant(), OipClient(IO_HOST)
    try:
        run_until(client, plant, lambda o: o[0] & Y_CONV_RUN, 40, "搬送の開始")
        plant.door_closed = False
        run_until(client, plant, lambda o: o == ALL_OFF, 2, "ドア開での停止")
        end = time.monotonic() + 0.5
        run_plant(client, plant, lambda _o: time.monotonic() >= end)
    finally:
        client.close()

    # 実行し直したOIP: 始まりは全部OFF、すぐあとにドアは閉まっている。
    restarted, plant = OipClient(IO_HOST), Plant()
    try:
        restarted.write_inputs([0] * 5)
        time.sleep(0.1)
        since = time.monotonic()

        def stop(outputs):
            assert outputs == ALL_OFF, "ドアを開け閉めしていないのに動き出した"
            return time.monotonic() - since > 5 and timed_stack.plc_online()

        run_plant(restarted, plant, stop)
        plant.door_closed = False
        end = time.monotonic() + 0.5
        run_plant(restarted, plant, lambda _o: time.monotonic() >= end)
        plant.door_closed = True
        run_until(restarted, plant, lambda o: o[0] & Y_CONV_RUN, 5, "ドアの開け閉めでの復帰")
    finally:
        restarted.close()
