# virtual-commissioning

実機のリモートI/Oがなくても、PLCのプロジェクトを変えずに、順序とインターロックを3D設備で検証できる環境。設備メーカーの制御設計者が使う。

**今は1段目「つなぐ」まで。** 仮想リモートI/Oと代役PLCがつながり、模擬設備を相手に試験用サイクルが動く。3D設備（OIP）は2段目で足す。設計は [1段目の設計書](docs/superpowers/specs/2026-12-28-vc-stage1-connect-design.md) にある。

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

## 起動と停止

Linux と Docker Compose が要る。仮想リモートI/O（192.168.250.1）と代役PLC（192.168.250.10）は、`vrio_net` という macvlan ネットワークに入る。

1. 設定を作り、`VRIO_PARENT_IF` を、PLCのネットワークにつながっているNICの名前にする。

   ```bash
   cp .env.example .env
   ```

2. ネットワークを作る（最初の1回だけ）。

   ```bash
   bash parts/softplc-io-sim/scripts/create-network.sh .env
   ```

3. 起動する。

   ```bash
   docker compose up -d --build
   ```

4. つながったかを見る。`"devices":{"online":1,"total":1}` と出ればよい。

   ```bash
   docker compose exec softplc softplc --status
   ```

止めるとき:

```bash
docker compose down
```

macvlan では、起動したPC自身から 192.168.250.1 に届かない。パネル（`http://192.168.250.1:8080`）は、同じネットワークの別のPCから開く。実機のリモートI/Oとの入れ替えは [部品の手順](parts/softplc-io-sim/docs/switching.md) に従う。自社のソフトPLCを使うときは、代役PLCを起動しない（`docker compose up -d eic202-line1-adapter eic202-line1-service`）。

## 小型設備のサイクルと、異常からの復帰

代役PLCは [小型設備](machines/small-line/) のプログラムを動かす。搬送、下降、保持、上昇、排出を繰り返し、運転できる間は緑ランプを点ける。

通信断、安全ドアの開、シリンダの上限と下限の同時ON、工程の時間切れのどれかで、全部の出力をOFFにして止まる。**原因をなくしてから、安全ドアを開けて閉めると復帰する。** 通信が戻っただけでは動き出さない。起動した直後は、つながってドアが閉まっていれば、操作なしで動き始める。

## 信号を変えるとき

`machines/small-line/io_list/` のI/Oリストを直し、生成し直す。`generated/` は手で直さない。

```bash
python3 tools/gen_machine.py machines/small-line
```

割り付け（Modbusのアドレス、レジスタ、OIPのアドレス）は [modbus_map.md](machines/small-line/generated/eic202-line1/modbus_map.md) にある。

## チェック

```bash
python3 scripts/check.py --quick
```

```bash
python3 scripts/check.py
```

`--quick` は速い検査だけ、引数なしは部品の単体テストと受け入れ試験まで動かす（CMake、C/C++ のコンパイラ、Docker が要る）。

受け入れ試験だけを動かすとき（AT-01〜03と、模擬設備での20サイクル）:

```bash
bash tests/acceptance/run.sh
```

試験は専用の bridge ネットワーク `vc_test_net` を作り、終わったら消す。アドレスの範囲が `vrio_net` と同じなので、`vrio_net` があるPCでは同時に使えない。接続を1時間見張るとき:

```bash
VC_AT01_SECONDS=3600 bash tests/acceptance/run.sh -k at01
```

品質のルールは `.claude/skills/quality-rules/` にある。lint との対応は同じ場所の `lint-map.md`、プロジェクトの目標と上限は `config/projects/virtual-commissioning.yaml` に書く。同じファイルに `quality.layers` を書くと、`scripts/quality/check_layers.py` が層の向きを検査する（今は書いていない）。

## 使うときの注意

- 工場LANから切り離したネットワークで使う。パネルとModbusには認証がない。
- 仮想リモートI/Oと実機を同時につながない。IPアドレスが重複する。

開発の進め方は [CLAUDE.md](CLAUDE.md) にある。このリポジトリは [ai-team](https://github.com/taku0310/ai-team) のひな形から作った。
