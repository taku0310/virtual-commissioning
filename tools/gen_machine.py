#!/usr/bin/env python3
"""設備フォルダの生成物を、I/Oリストから作る。

    python3 tools/gen_machine.py machines/small-line           # 作る
    python3 tools/gen_machine.py --check machines/small-line   # 最新かを調べる（古ければ終了コード1）

作るもの:
  generated/                   仮想リモートI/Oの設定、Modbusの割付表、compose定義（vrio_gen の出力）
  plc/generated/signals.h      試験用PLCプログラムが使う信号の位置

終了コード: 0 = 済み・最新、1 = 古い（--check のとき）、2 = I/Oリストの誤り
"""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IO_SIM = ROOT / "parts" / "softplc-io-sim"
sys.path.insert(0, str(IO_SIM / "tools"))

from vrio_gen.emit import generate  # noqa: E402
from vrio_gen.model import Device, IoListError, load_device  # noqa: E402

# 代役PLC（soft-program-app の scanner）は、入力の先頭に、機器1台につき接続状態を1バイト置く。
HEALTH_BYTES = 1


def signals_header(d: Device) -> str:
    out = [
        "/* 自動生成・編集禁止: io_list/ から生成。変更は I/Oリストを編集して tools/gen_machine.py を実行 */",
        "#ifndef SMALL_LINE_SIGNALS_H",
        "#define SMALL_LINE_SIGNALS_H",
        "",
        "/* 接続状態のバイト。入力（%I）の先頭にある。 */",
        "#define HEALTH_BYTE 0",
    ]
    for title, signals, offset in (("PLC入力（%I）", d.inputs, HEALTH_BYTES), ("PLC出力（%Q）", d.outputs, 0)):
        out += ["", f"/* {title} */"]
        for s in signals:
            out += [f"#define {s.name}_BYTE {s.byte + offset}", f"#define {s.name}_BIT {s.bit}"]
    return "\n".join([*out, "", "#endif", ""])


def machine_files(machine: Path) -> dict[Path, str]:
    io_dir, gen_dir = machine / "io_list", machine / "generated"
    lists = sorted(io_dir.glob("*.yaml"))
    if len(lists) != 1:
        raise IoListError(f"{io_dir}: I/Oリスト（*.yaml）は1つだけ置く（今は{len(lists)}個）")
    build_context = Path(os.path.relpath(IO_SIM, gen_dir)).as_posix()
    files = generate(io_dir, gen_dir, build_context)
    files[machine / "plc" / "generated" / "signals.h"] = signals_header(load_device(lists[0]))
    return files


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="設備フォルダの生成物を、I/Oリストから作る")
    ap.add_argument("machine", type=Path, help="設備フォルダ（例: machines/small-line）")
    ap.add_argument("--check", action="store_true", help="書かずに、最新かだけを調べる")
    args = ap.parse_args(argv)
    try:
        files = machine_files(args.machine.resolve())
    except IoListError as e:
        print(f"I/Oリストの誤り: {e}", file=sys.stderr)
        return 2
    if args.check:
        stale = [p for p, text in files.items() if not p.exists() or p.read_text(encoding="utf-8") != text]
        for p in stale:
            print(f"古い生成物: {p}")
        if stale:
            print(f"python3 tools/gen_machine.py {args.machine} で作り直す")
        return 1 if stale else 0
    for p, text in files.items():
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        print(f"作成: {p}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
