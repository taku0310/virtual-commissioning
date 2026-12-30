#!/usr/bin/env python3
"""設備フォルダの生成物を、I/Oリストから作る。

    python3 tools/gen_machine.py machines/small-line           # 作る
    python3 tools/gen_machine.py --check machines/small-line   # 最新かを調べる（古ければ終了コード1）

作るもの:
  generated/                   仮想リモートI/Oの設定、Modbusの割付表、compose定義（vrio_gen の出力）
  plc/generated/signals.h      試験用PLCプログラムが使う信号の位置
  generated/signals.json       記録を読むツールが使う信号名（番地は PLC から見た値）

終了コード: 0 = 済み・最新、1 = 古い（--check のとき）、2 = I/Oリストの誤り
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from dataclasses import replace
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IO_SIM = ROOT / "parts" / "softplc-io-sim"
sys.path.insert(0, str(IO_SIM / "tools"))

from vrio_gen.emit import generate  # noqa: E402
from vrio_gen.model import Device, IoListError, Signal, load_device  # noqa: E402

# 代役PLC（soft-program-app の scanner）は、入力の先頭に、機器1台につき接続状態を1バイト置く。
HEALTH_BYTES = 1
HEALTH_BYTE = 0  # 接続状態のバイトの位置
GENERATED_NOTE = "自動生成・編集禁止: io_list/ から生成。変更は I/Oリストを編集して tools/gen_machine.py を実行"


def plc_signals(d: Device) -> list[tuple[str, tuple[Signal, ...]]]:
    """PLC から見た並び。(領域, バイト番号をずらし済みの信号) を、入力、出力の順に返す。"""
    inputs = tuple(replace(s, byte=s.byte + HEALTH_BYTES) for s in d.inputs)
    return [("I", inputs), ("Q", d.outputs)]


def signals_header(d: Device) -> str:
    out = [
        f"/* {GENERATED_NOTE} */",
        "#ifndef SMALL_LINE_SIGNALS_H",
        "#define SMALL_LINE_SIGNALS_H",
        "",
        "/* 接続状態のバイト。入力（%I）の先頭にある。 */",
        f"#define HEALTH_BYTE {HEALTH_BYTE}",
    ]
    titles = {"I": "PLC入力（%I）", "Q": "PLC出力（%Q）"}
    for area, signals in plc_signals(d):
        out += ["", f"/* {titles[area]} */"]
        for s in signals:
            out += [f"#define {s.name}_BYTE {s.byte}", f"#define {s.name}_BIT {s.bit}"]
    return "\n".join([*out, "", "#endif", ""])


def signals_json(d: Device) -> str:
    """信号名のファイル。番地とサイズは、接続状態のバイトを含めた、PLCから見た値。"""
    doc = {
        "note": GENERATED_NOTE,
        "version": 1,
        "input_bytes": d.in_size + HEALTH_BYTES,
        "output_bytes": d.out_size,
        "health": [{"byte": HEALTH_BYTE, "device": d.name}],
        "signals": [{"area": area, "byte": s.byte, "bit": s.bit, "name": s.name, "desc": s.desc}
                    for area, signals in plc_signals(d) for s in signals],
    }
    return json.dumps(doc, ensure_ascii=False, indent=2) + "\n"


def machine_files(machine: Path) -> dict[Path, str]:
    io_dir, gen_dir = machine / "io_list", machine / "generated"
    lists = sorted(io_dir.glob("*.yaml"))
    if len(lists) != 1:
        raise IoListError(f"{io_dir}: I/Oリスト（*.yaml）は1つだけ置く（今は{len(lists)}個）")
    build_context = Path(os.path.relpath(IO_SIM, gen_dir)).as_posix()
    files = generate(io_dir, gen_dir, build_context)
    device = load_device(lists[0])
    files[machine / "plc" / "generated" / "signals.h"] = signals_header(device)
    files[gen_dir / "signals.json"] = signals_json(device)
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
