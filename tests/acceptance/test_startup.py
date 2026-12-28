"""まとめて起動すると、代役PLCと仮想リモートI/Oがつながる。"""
from stack import wait_until


def test_plc_comes_online(full_stack, measure):
    t = wait_until(full_stack.plc_online, 30, "代役PLCの接続", 0.2)
    assert full_stack.plc_status()["devices"] == {"online": 1, "total": 1}
    measure(f"起動してから接続まで {t:.1f} 秒")
