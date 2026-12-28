"""AT-03（前半）: PLCがIdleになると、OIPから見える出力が全部OFFになる。"""
from stack import IO_HOST, wait_until
from vrio_scanner.scanner import Scanner


def test_at03_idle_clears_outputs(io_only, oip, measure):
    with Scanner(IO_HOST, orig_serial=0x00502001) as scanner:
        conn = scanner.forward_open("owner", rpi_ms=10)
        conn.set_output(b"\xff" * 8)
        conn.set_run(True)
        wait_until(lambda: oip.read_outputs() == [0xFFFF] * 4, 2, "出力が全部ON")
        conn.set_run(False)
        t = wait_until(lambda: oip.read_outputs() == [0] * 4, 1, "Idleで出力が全部OFF")
        measure(f"Idleから出力OFFまで {t * 1000:.0f} ms")
        conn.set_run(True)
        wait_until(lambda: oip.read_outputs() == [0xFFFF] * 4, 1, "Runに戻すと全部ON")
