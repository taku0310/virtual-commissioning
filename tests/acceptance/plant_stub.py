"""OIPの代わりの模擬設備。コンベア、ストッパ、シリンダ、安全ドアを時間で動かす。

ワークは1個ずつ、コンベアが止まっているときに置く。コンベアの運転中だけ進み、
0.6秒で在荷センサーを抜け、1.2秒でストッパ位置に着く。ストッパが開いていれば0.6秒で抜ける。
"""
from __future__ import annotations

import time
from typing import Callable

# 時間はマイクロ秒の整数で数える（小数の足し算の誤差で、境目がずれないように）。
PRESENT_END = 600_000
STOPPER_AT = 1_200_000
WORK_OUT = 1_800_000
CYL_STROKE = 600_000

# 出力の先頭レジスタのビット
Y_CONV_RUN, Y_CYL_DOWN, Y_STOPPER = 1 << 0, 1 << 1, 1 << 2
# 入力の先頭レジスタのビット。S_ESTOP_OK（ビット4）は、OIPと同じく0のまま書く。
SENSOR_BITS = {"S_WORK_PRESENT": 1 << 0, "S_WORK_STOPPER": 1 << 1, "S_CYL_UP": 1 << 2, "S_CYL_DOWN": 1 << 3}
S_DOOR_CLOSED = 1 << 8


class Plant:
    def __init__(self) -> None:
        self.door_closed = True
        self.completed = 0
        self.events: list[str] = []  # センサーの変化。"信号名+" がON、"信号名-" がOFF
        self._work: int | None = None  # ワークの位置（コンベアの運転時間）。None はワークなし
        self._cyl = 0                  # 0が上限、CYL_STROKE が下限
        self._sensors = self._read_sensors()

    def step(self, outputs: list[int], dt: float) -> list[int]:
        """dt 秒進めて、入力の5レジスタを返す。"""
        out, us = outputs[0], round(dt * 1_000_000)
        self._move_work(out, us)
        self._cyl = min(self._cyl + us, CYL_STROKE) if out & Y_CYL_DOWN else max(self._cyl - us, 0)
        sensors = self._read_sensors()
        self.events += [f"{n}{'+' if on else '-'}" for n, on in sensors.items() if on != self._sensors[n]]
        self._sensors = sensors
        reg = sum(SENSOR_BITS[n] for n, on in sensors.items() if on)
        return [reg | (S_DOOR_CLOSED if self.door_closed else 0), 0, 0, 0, 0]

    def _move_work(self, out: int, us: int) -> None:
        if not out & Y_CONV_RUN:
            if self._work is None:
                self._work = 0
            return
        if self._work is None:
            return
        held = out & Y_STOPPER and self._work <= STOPPER_AT
        self._work = min(self._work + us, STOPPER_AT if held else WORK_OUT)
        if self._work == WORK_OUT:
            self._work = None
            self.completed += 1

    def _read_sensors(self) -> dict[str, bool]:
        w = self._work
        return {
            "S_WORK_PRESENT": w is not None and w < PRESENT_END,
            "S_WORK_STOPPER": w is not None and w >= STOPPER_AT,
            "S_CYL_UP": self._cyl == 0,
            "S_CYL_DOWN": self._cyl == CYL_STROKE,
        }


def run_plant(client, plant: Plant, stop: Callable[[list[int]], bool], period_s: float = 0.02) -> None:
    """OIPと同じ周期で、出力を読み、模擬設備を進め、入力を書く。stop(出力) が真になるまで続ける。"""
    last = time.monotonic()
    while True:
        outputs = client.read_outputs()
        now = time.monotonic()
        client.write_inputs(plant.step(outputs, now - last))
        last = now
        if stop(outputs):
            return
        time.sleep(max(0.0, period_s - (time.monotonic() - now)))
