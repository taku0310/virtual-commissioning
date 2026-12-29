#!/usr/bin/env python3
"""MacのOIPアプリに、Chromiumが探す名前の子アプリを足す。

Chromium（CEF）は、画面を描く処理などを、本体の実行ファイル名から決めた「oip-native Helper.app」に任せる。
OIPは同じものを「Open Industry Project Helper.app」の名前で入れるため、見つからずに起動直後に落ちる。
parts/oip は改造しないので、できあがったアプリに正しい名前の写しを足す。OIP側で直ったら、何もしない。

使い方: python3 tools/mac_app_helpers.py "/Applications/Open Industry Project.app"
終了コード: 0 は完了、2 はアプリがないか、子アプリが1つもない
"""
from __future__ import annotations

import plistlib
import shutil
import sys
from pathlib import Path


def add_helpers(app: Path) -> int:
    """足した数を返す。子アプリが1つもなければ FileNotFoundError。"""
    contents = app / "Contents"
    executable = plistlib.loads((contents / "Info.plist").read_bytes())["CFBundleExecutable"]
    frameworks = contents / "Frameworks"
    sources = [p for p in sorted(frameworks.glob("* Helper*.app")) if not p.name.startswith(f"{executable} ")]
    if not sources and not (frameworks / f"{executable} Helper.app").is_dir():
        raise FileNotFoundError(f"{frameworks} に子アプリ（Helper）がない")
    added = 0
    for source in sources:
        old = source.stem
        new = f"{executable} {old[old.index('Helper'):]}"
        target = frameworks / f"{new}.app"
        if target.exists():
            continue
        # 途中で失敗したときに、半端な子アプリを正しい名前で残さない。
        partial = frameworks / f"{new}.partial"
        shutil.rmtree(partial, ignore_errors=True)
        shutil.copytree(source, partial, symlinks=True)
        binaries = partial / "Contents" / "MacOS"
        (binaries / old).rename(binaries / new)
        plist = partial / "Contents" / "Info.plist"
        info = plistlib.loads(plist.read_bytes())
        info.update(CFBundleExecutable=new, CFBundleName=new, CFBundleDisplayName=new)
        plist.write_bytes(plistlib.dumps(info))
        partial.rename(target)
        added += 1
    return added


def main(argv: list[str]) -> int:
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        added = add_helpers(Path(argv[0]))
    except FileNotFoundError as error:
        print(f"アプリの中身が見つからない: {error}", file=sys.stderr)
        return 2
    print(f"子アプリを{added}個足した" if added else "子アプリはもうそろっている")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
