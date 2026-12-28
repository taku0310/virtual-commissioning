#!/usr/bin/env python3
"""OIPのシーンの番地が、I/Oリストと一致しているかを調べる。

    python3 tools/check_scene.py machines/small-line

照合するもの:
  generated/*/modbus_map.csv   I/Oリストから作った、信号名と番地の対応
  oip/signals.csv              信号を、シーンのどの部品のどの設定につなぐか
  oip/scene.json               部品の設定に入っている番地

終了コード: 0 = 一致、1 = 食い違い、2 = 読めない
"""
from __future__ import annotations

import argparse
import csv
import json
import re
import sys
from pathlib import Path

ADDRESS = re.compile(r"%[IQ]")


def read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(line for line in f if not line.startswith("#")))


def modbus_map(machine: Path) -> list[dict[str, str]]:
    paths = sorted(machine.glob("generated/*/modbus_map.csv"))
    if len(paths) != 1:
        raise OSError(f"{machine}/generated: modbus_map.csv は1つだけ置く（今は{len(paths)}個）")
    return read_csv(paths[0])


def problems(machine: Path) -> list[str]:
    signals = {row["name"]: row for row in modbus_map(machine)}
    links = read_csv(machine / "oip" / "signals.csv")
    scene = json.loads((machine / "oip" / "scene.json").read_text(encoding="utf-8"))
    params = {part["id"]: part.get("params", {}) for part in scene["parts"]}

    found = []
    for link in links:
        name, part, param = link["signal"], link["part"], link["param"]
        actual = params.get(part, {}).get(param)
        if name not in signals:
            found.append(f"{name}: signals.csv にあるが、I/Oリストにない")
        elif actual != (expected := signals[name]["oip_address"]):
            found.append(f"{name}: I/Oリストは {expected}、シーンの {part} の {param} は {actual or 'なし'}")

    linked = {link["signal"] for link in links}
    found += [f"{name}: I/Oリストにあるが、signals.csv にない"
              for name, row in signals.items() if not row["fixed"] and name not in linked]

    listed = {(link["part"], link["param"]) for link in links}
    found += [f"{value}: シーンの {part} の {param} にあるが、signals.csv にない"
              for part, values in params.items() for param, value in values.items()
              if isinstance(value, str) and ADDRESS.match(value) and (part, param) not in listed]
    return found


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="OIPのシーンの番地が、I/Oリストと一致しているかを調べる")
    ap.add_argument("machine", type=Path, help="設備フォルダ（例: machines/small-line）")
    machine = ap.parse_args(argv).machine
    try:
        found = problems(machine)
    except (OSError, ValueError, KeyError) as e:
        print(f"読めない: {type(e).__name__}: {e}", file=sys.stderr)
        return 2
    for line in found:
        print(line)
    if found:
        print(f"{machine}/oip の scene.json と signals.csv を、I/Oリストに合わせて直す")
    return 1 if found else 0


if __name__ == "__main__":
    raise SystemExit(main())
