"""AT-02（OIP）: OIPのModbusクライアントで、144点が1点ずつ正しい位置に届く。遅れが100 ms以内。"""
import statistics
import time

import pytest

from stack import IO_HOST, wait_until
from vrio_scanner.scanner import Scanner

ESTOP_OK = 4  # 固定値1の信号。いつもONで届く


@pytest.fixture(scope="module")
def plc(oip_points):
    """PLCの代わりの試験用スキャナ。RPI 10 ms、Run。"""
    with Scanner(IO_HOST, orig_serial=0x00502001) as scanner:
        conn = scanner.forward_open("owner", rpi_ms=10)
        conn.set_run(True)
        conn.wait_input(lambda d: len(d) == 10, 2)
        yield conn


def input_bytes(*points: int) -> bytes:
    return sum(1 << p for p in {ESTOP_OK, *points}).to_bytes(10, "little")


def test_inputs_one_by_one(plc, oip_points):
    for point in range(80):
        oip_points.set_inputs(f"%IX{point // 8}.{point % 8}")
        plc.wait_input(lambda d: d == input_bytes(point), 1)
        oip_points.set_inputs()
        plc.wait_input(lambda d: d == input_bytes(), 1)


def test_outputs_one_by_one(plc, oip_points):
    for point in range(64):
        plc.set_output((1 << point).to_bytes(8, "little"))
        wait_until(lambda: oip_points.commands_on() == [f"%QX{point // 8}.{point % 8}"], 1, f"出力 {point} だけがON")
    plc.set_output(bytes(8))
    wait_until(lambda: oip_points.commands_on() == [], 1, "出力が全部OFF")


def test_latency(plc, oip_points, measure):
    ms = []
    for i in range(100):
        points = (0,) if i % 2 == 0 else ()
        t0 = time.monotonic()
        oip_points.set_inputs(*(f"%IX0.{p}" for p in points))
        plc.wait_input(lambda d: d == input_bytes(*points), 1)
        ms.append((time.monotonic() - t0) * 1000)
    measure(f"OIPの入力の変化からPLCに届くまで: 最大 {max(ms):.1f} ms、中央 {statistics.median(ms):.1f} ms（100回）")
    assert max(ms) <= 100
