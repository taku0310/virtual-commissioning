"""AT-01: 接続が切れずに続く。"""
import os
import time

from stack import wait_until

SECONDS = float(os.environ.get("VC_AT01_SECONDS", "60"))


def test_at01_no_connection_loss(full_stack, measure):
    wait_until(full_stack.plc_online, 30, "代役PLCの接続", 0.2)
    before = full_stack.plc_status()["connection_losses"]
    checks = 0
    end = time.monotonic() + SECONDS
    while time.monotonic() < end:
        st = full_stack.plc_status()
        assert st["devices"] == {"online": 1, "total": 1}, st
        checks += 1
        time.sleep(1)
    after = full_stack.plc_status()["connection_losses"]
    assert after == before
    measure(f"{SECONDS:.0f}秒間、{checks}回の確認で切断なし（connection_losses {before} → {after}）")
