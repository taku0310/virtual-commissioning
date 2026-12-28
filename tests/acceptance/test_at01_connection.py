"""AT-01: 接続が切れずに続く。"""
import os
import time

from stack import panel_state, wait_until

SECONDS = float(os.environ.get("VC_AT01_SECONDS", "60"))


def io_side_counts():
    """リモートI/O側で数えた、接続の開始とタイムアウトの回数。

    connection_losses は代役PLCの通信プロセスが持つ数で、プロセスが再起動すると0に戻る。
    その間に接続し直しても見逃さないよう、相手側の数も見る。
    """
    status = panel_state()["status"]
    return status["forward_open_count"], status["timeout_count"]


def test_at01_no_connection_loss(full_stack, measure):
    wait_until(full_stack.plc_online, 30, "代役PLCの接続", 0.2)
    before = full_stack.plc_status()["connection_losses"]
    io_before = io_side_counts()
    checks = 0
    end = time.monotonic() + SECONDS
    while time.monotonic() < end:
        st = full_stack.plc_status()
        assert st["devices"] == {"online": 1, "total": 1}, st
        checks += 1
        time.sleep(1)
    after = full_stack.plc_status()["connection_losses"]
    assert after == before
    assert io_side_counts() == io_before
    measure(f"{SECONDS:.0f}秒間、{checks}回の確認で切断なし（connection_losses {before} → {after}）")
