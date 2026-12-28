"""OIPと同じ読み書きをするModbusクライアント: 出力をFC4で読み、入力の全範囲をFC16で書く。"""
from __future__ import annotations

from pymodbus.client import ModbusTcpClient

OUTPUT_REGS = 4  # PLC出力 8バイト
INPUT_REGS = 5   # PLC入力 10バイト
TIMEOUT_S = 0.5  # OIPの応答期限と同じ


class OipClient:
    def __init__(self, host: str, port: int = 502):
        self._client = ModbusTcpClient(host, port=port, timeout=TIMEOUT_S, retries=0)
        if not self._client.connect():
            raise ConnectionError(f"Modbus {host}:{port} につながらない")

    def read_outputs(self) -> list[int]:
        r = self._client.read_input_registers(0, count=OUTPUT_REGS, device_id=1)
        assert not r.isError(), r
        return list(r.registers)

    def write_inputs(self, regs: list[int]) -> None:
        assert len(regs) == INPUT_REGS
        r = self._client.write_registers(0, regs, device_id=1)
        assert not r.isError(), r

    def close(self) -> None:
        self._client.close()
