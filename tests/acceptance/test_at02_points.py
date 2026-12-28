"""AT-02: 144点が1点ずつ正しい位置に届く。遅れが100 ms以内。"""
import statistics
import time

import pytest

from stack import IO_HOST, wait_until
from vrio_scanner.scanner import Scanner

ESTOP_OK = 4  # 固定値1の信号。いつもONで届く
N_INPUTS, N_OUTPUTS = 80, 64


@pytest.fixture(scope="module")
def plc(io_only):
    """PLCの代わりの試験用スキャナ。RPI 10 ms、Run。"""
    with Scanner(IO_HOST, orig_serial=0x00502001) as scanner:
        conn = scanner.forward_open("owner", rpi_ms=10)
        conn.set_run(True)
        conn.wait_input(lambda d: len(d) == 10, 2)
        yield conn


def input_regs(*points: int) -> list[int]:
    regs = [0] * 5
    for p in points:
        regs[p // 16] |= 1 << p % 16
    return regs


def input_bytes(*points: int) -> bytes:
    return sum(1 << p for p in {ESTOP_OK, *points}).to_bytes(10, "little")


def test_at02_inputs_one_by_one(plc, oip):
    oip.write_inputs(input_regs())
    plc.wait_input(lambda d: d == input_bytes(), 1)
    for point in range(N_INPUTS):
        oip.write_inputs(input_regs(point))
        plc.wait_input(lambda d: d == input_bytes(point), 1)
        oip.write_inputs(input_regs())
        plc.wait_input(lambda d: d == input_bytes(), 1)


def test_at02_outputs_one_by_one(plc, oip):
    for point in range(N_OUTPUTS):
        plc.set_output((1 << point).to_bytes(8, "little"))
        expected = [0] * 4
        expected[point // 16] = 1 << point % 16
        wait_until(lambda: oip.read_outputs() == expected, 1, f"出力 {point} だけがON", 0.005)
    plc.set_output(bytes(8))
    wait_until(lambda: oip.read_outputs() == [0] * 4, 1, "出力が全部OFF", 0.005)


def test_at02_latency(plc, oip, measure):
    oip.write_inputs(input_regs())
    plc.wait_input(lambda d: d == input_bytes(), 1)
    ms = []
    for i in range(200):
        points = (0,) if i % 2 == 0 else ()
        t0 = time.monotonic()
        oip.write_inputs(input_regs(*points))
        plc.wait_input(lambda d: d == input_bytes(*points), 1)
        ms.append((time.monotonic() - t0) * 1000)
    measure(f"書き込みからPLCに届くまで: 最大 {max(ms):.1f} ms、中央 {statistics.median(ms):.1f} ms（200回）")
    assert max(ms) <= 100
