"""代役PLCの記録から、小型設備の状態と停止理由を読めることを確かめる（soft-program-app の softplc-watch を使う）。"""
import json

from oip_sim import OipSim
from stack import IO_SERVICES, ROOT, set_override, wait_until

Y_CONV_RUN = "%QX0.0"
S_CYL_DOWN = 3  # パネルのアドレス


def stops(stack):
    return [line for line in stack.plc_record() if line["type"] == "stop"]


def start_conveying(stack):
    """搬送が始まるまで待ち、それまでの停止の回数を返す。"""
    sim = OipSim()
    wait_until(sim.ready, 30, "OIPの起動", 0.2)
    wait_until(lambda: Y_CONV_RUN in sim.commands_on(), 30, "搬送の開始")
    return len(stops(stack))


def next_stop(stack, before, timeout_s):
    wait_until(lambda: len(stops(stack)) > before, timeout_s, "停止の記録", 0.2)
    return stops(stack)[before]


def test_record_is_on(oip_stack):
    wait_until(oip_stack.plc_recording, 30, "代役PLCの記録", 0.2)
    lines = {line["type"]: line for line in oip_stack.plc_record()}
    assert (lines["hello"]["input_bytes"], lines["hello"]["output_bytes"]) == (11, 8)  # 接続状態1 + 入力10、出力8
    assert len(lines["state"]["i"]) == 22  # 16進で1バイト2文字


def test_signal_names_fit_the_running_plc(oip_stack):
    names = json.loads((ROOT / "machines/small-line/generated/signals.json").read_text(encoding="utf-8"))
    wait_until(oip_stack.plc_recording, 30, "代役PLCの記録", 0.2)
    hello = oip_stack.plc_record()[0]
    assert (hello["input_bytes"], hello["output_bytes"]) == (names["input_bytes"], names["output_bytes"])


def test_lowering_timeout_is_explained(oip_stack):
    """シリンダ下限のセンサーがOFFに固着すると、「下降」の時間切れとして残る。"""
    before = start_conveying(oip_stack)
    set_override(S_CYL_DOWN, True, False)
    diag = next_stop(oip_stack, before, 20)["diag"]
    assert (diag["state"], diag["step"], diag["causes"]) == ("stopped", 3, [5])
    assert 3_200_000 <= diag["in_step_us"] <= 3_400_000
    assert [c for c in diag["conds"] if not c["ok"]] == [
        {"id": 2, "kind": "advance", "group": 0, "ok": False, "value": "OFF"}]


def test_lost_link_is_the_only_cause(oip_stack):
    before = start_conveying(oip_stack)
    oip_stack.kill(*IO_SERVICES)
    diag = next_stop(oip_stack, before, 5)["diag"]
    assert diag["causes"] == [1]
    assert diag["conds"] == [{"id": 10, "kind": "keep", "group": 0, "ok": False, "value": "切断"}]
