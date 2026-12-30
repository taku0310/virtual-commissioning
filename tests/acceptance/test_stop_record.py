"""代役PLCの記録から、小型設備の状態と停止理由を読めることを確かめる（soft-program-app の softplc-watch を使う）。"""
from stack import wait_until


def test_record_is_on(oip_stack):
    wait_until(oip_stack.plc_status, 30, "代役PLCの起動", 0.2)
    lines = {line["type"]: line for line in oip_stack.plc_record()}
    assert (lines["hello"]["input_bytes"], lines["hello"]["output_bytes"]) == (11, 8)  # 接続状態1 + 入力10、出力8
    assert len(lines["state"]["i"]) == 22  # 16進で1バイト2文字
