# virtual-commissioning

実機のリモートI/Oがなくても、PLCのプロジェクトを変えずに、順序とインターロックを3D設備で検証できる環境。設備メーカーの制御設計者が使う。

**今は1段目「つなぐ」の開発中で、まだ起動できない。** 設計は [1段目の設計書](docs/superpowers/specs/2026-12-28-vc-stage1-connect-design.md) にある。

| 部品 | 場所 | 役割 |
|---|---|---|
| [softplc-io-sim](https://github.com/taku0310/softplc-io-sim) | `parts/softplc-io-sim` | 仮想リモートI/O（NX-EIC202 の代わり） |
| [soft-program-app](https://github.com/taku0310/soft-program-app) | `parts/soft-program-app` | 代役のソフトPLC |
| Open Industry Project | 2段目で追加 | 3D設備のシミュレータ |

## 準備

```bash
git submodule update --init --recursive
```

```bash
python3 -m pip install -r requirements-dev.txt
```

## チェック

```bash
python3 scripts/check.py --quick
```

```bash
python3 scripts/check.py
```

`--quick` は速い検査だけ、引数なしは部品の単体テストまで動かす（CMake と C/C++ のコンパイラが要る）。

品質のルールは `.claude/skills/quality-rules/` にある。lint との対応は同じ場所の `lint-map.md`、プロジェクトの目標と上限は `config/projects/virtual-commissioning.yaml` に書く。同じファイルに `quality.layers` を書くと、`scripts/quality/check_layers.py` が層の向きを検査する（今は書いていない）。

## 使うときの注意

- 工場LANから切り離したネットワークで使う。パネルとModbusには認証がない。
- 仮想リモートI/Oと実機を同時につながない。IPアドレスが重複する。

開発の進め方は [CLAUDE.md](CLAUDE.md) にある。このリポジトリは [ai-team](https://github.com/taku0310/ai-team) のひな形から作った。
