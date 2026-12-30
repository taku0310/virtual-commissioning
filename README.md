# virtual-commissioning

実機のリモートI/Oがなくても、PLCのプロジェクトを変えずに、順序とインターロックを3D設備で検証できる環境。設備メーカーの制御設計者が使う。

**今は2段目「動かす」まで。** 代役PLCの指令で、小型設備の3Dシーン（OIP）が試験用サイクルを続ける。止まった理由は[記録で見られる](#止まった理由を見る)。異常の注入、I/Oの記録、シナリオの実行は3段目で足す。設計は [1段目](docs/superpowers/specs/2026-12-28-vc-stage1-connect-design.md) と [2段目](docs/superpowers/specs/2026-12-28-vc-stage2-move-design.md) の設計書にある。

| 部品 | 場所 | 役割 |
|---|---|---|
| [softplc-io-sim](https://github.com/taku0310/softplc-io-sim) | `parts/softplc-io-sim` | 仮想リモートI/O（NX-EIC202 の代わり） |
| [soft-program-app](https://github.com/taku0310/soft-program-app) | `parts/soft-program-app` | 代役のソフトPLC |
| [Open Industry Project](https://github.com/Open-Industry-Project/Open-Industry-Project)（OIP） | `parts/oip` | 3D設備のシミュレータ。改造せず、版を固定して使う |

## 準備

```bash
git submodule update --init --recursive
```

```bash
python3 -m pip install -r requirements-dev.txt
```

## 起動と停止（Mac 1台）

M1以降のMac 1台で、仮想リモートI/O、代役PLC、OIPを全部動かす。Docker Desktop（Docker Compose 2.24.4以降）が要る。

1. 設定を写す。

   ```bash
   cp mac.env .env
   ```

2. 起動する。最初はイメージを作るので時間がかかる。

   ```bash
   docker compose up -d --build
   ```

3. つながったかを見る。OIPを実行するまでは `"online":0` のままでよい。OIPの実行中に `"devices":{"online":1,"total":1}` と出る。

   ```bash
   docker compose exec softplc softplc --status
   ```

4. Chromeで <http://127.0.0.1:8081/> を開き、緑の三角（実行）を押す。操作は [OIPの画面の使い方](docs/oip-web.md) にある。

パネルは <http://127.0.0.1:8080> で開く。OIPの画面もパネルも、Mac自身からしか開けない。

止めるとき:

```bash
docker compose down
```

更新するときは、次の3つを順に動かす。`.env` は変えなくてよい。

```bash
git pull
git submodule update --init --recursive
docker compose up -d --build --force-recreate
```

`--force-recreate` は、設定ファイルだけの変更もコンテナに届けるために付ける。

この構成は、自社のソフトPLCや実機のリモートI/Oとはつなげない。つなぐときは、次のLinux PCの構成を使う。

## 起動と停止（Linux PC、設備のネットワークにつなぐとき）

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

4. 同じネットワークのMacで、OIPの画面だけを起動し（`docker compose -f compose.oip.yml up -d --build`）、<http://127.0.0.1:8081/> を開いて実行する。操作は [OIPの画面の使い方](docs/oip-web.md) にある。

   OIPからセンサーの値が届くまで、代役PLCはつながらない。OIPを使わず、パネルだけで入力を動かすときは、`.env` に `VRIO_INPUT_TIMEOUT_MS=0` と書いてから起動する。

5. つながったかを見る。`"devices":{"online":1,"total":1}` と出ればよい。

   ```bash
   docker compose exec softplc softplc --status
   ```

止めるとき:

```bash
docker compose down
```

macvlan では、起動したPC自身から 192.168.250.1 に届かない。パネル（`http://192.168.250.1:8080`）は、同じネットワークの別のPCから開く。自社のソフトPLCを使うときは、代役PLCを起動しない（`docker compose up -d eic202-line1-adapter eic202-line1-service`）。

## 実機のリモートI/Oとの入れ替え

実機と仮想は同じIPアドレス（192.168.250.1）を使うので、**必ず片方を止めてから、もう片方をつなぐ。**

実機に替えるときは、仮想リモートI/Oを止めてから、実機をつなぐ。

```bash
docker compose stop eic202-line1-service eic202-line1-adapter
```

仮想に戻すときは、実機をネットワークから外してから起動する。

```bash
docker compose up -d eic202-line1-adapter eic202-line1-service
```

入れ替えた直後につながらないときは、古いMACアドレスが残っていることがある。対処は [部品の文書の「ARP キャッシュについて」](parts/softplc-io-sim/docs/switching.md#arp-キャッシュについて) にある（その文書の起動と停止のコマンドは部品を単独で使うときのもので、ここでは使わない）。

## 小型設備のサイクルと、異常からの復帰

代役PLCは [小型設備](machines/small-line/) のプログラムを動かす。搬送、下降、保持、上昇、排出を繰り返し、運転できる間は緑ランプを点ける。

OIPが止まる（通信を閉じるか、センサー値の書き込みが1秒途切れる）と、仮想リモートI/OはPLCとの接続をやめる。PLCからは、リモートI/Oの電源が落ちたのと同じに見える。

通信断、非常停止解除のOFF、安全ドアの開、シリンダの上限と下限の同時ON、工程の時間切れのどれかで、全部の出力をOFFにして止まる。**原因をなくしてから、安全ドアを開けて閉めると復帰する。** 通信が戻っただけでは動き出さない。復帰したとき、どのセンサーにもワークが見えなければ、コンベアを最大5秒動かして、センサーの間に残ったワークを探し、続きから運ぶ。代役PLCを起動した直後は、つながってドアが閉まっていれば、操作なしで動き始める。異常で止まっているときに代役PLCを再起動した場合も同じである。

わかっている制限:

- 次のワークが、前のワークの処理中に在荷センサーを通り過ぎても覚えているが、覚えるのは1個分だけである。2個以上続けて通り過ぎると、2個目からは搬送しないことがある。
- `VRIO_INPUT_TIMEOUT_MS=0` のときに、仮想リモートI/Oを再起動するか、OIPを停止して実行し直すと、センサー値がいったん全部0になる。代役PLCからはドアが開いて閉まったように見えるので、異常で止まっていても動き出すことがある。

### 止まった理由を見る

代役PLCは、止まった工程、原因、待っていた条件を記録する。次のコマンドで読む。

```bash
docker compose exec -T softplc softplc-watch --once
```

1行に1つのJSONが出る。

- `hello` の行: 番号の名前。工程（`steps`）、条件（`conds`）、停止原因（`causes`。復帰の操作は `recovery`）。
- `stop` の行: 停止の記録。直近32回が古い順に出る。`diag` の `step` が止まった工程、`causes` が原因、`conds` が止まった瞬間の条件（`"ok":false` は成立していない条件）。番号は `hello` の行で引く。`group` が0の条件は全部、0以外の条件は同じ番号のどれか1つが成立する必要がある。待機中にシリンダ上限が3秒続けてOFFのときも、原因は時間切れになる。
- `state` の行: 今の状態。止まっている間の `conds` は、止まった工程の条件を今の入力で示す（時間の条件は、止まったときの値のまま）。通信が切れている間は、接続の条件だけが出る。

代役PLCを再起動すると（コンテナの作り直しを含む）、記録は消える。

## 信号を変えるとき

`machines/small-line/io_list/` のI/Oリストを直し、生成し直す。`generated/` は手で直さない。信号名のファイル `generated/signals.json`（記録の `i`、`q` の番地と信号名の対応）も、このコマンドで作り直される。

```bash
python3 tools/gen_machine.py machines/small-line
```

OIPのシーンの番地も合わせる。部品の設定は `machines/small-line/oip/scene.json`、信号とのつながりは同じ場所の `signals.csv` にある。食い違いは次の検査が示す。

```bash
python3 tools/check_scene.py machines/small-line
```

動かしている環境に反映するときは、コンテナを作り直す。`--force-recreate` がないと、仮想リモートI/Oに新しい割り付けが届かない。

代役PLCを使っているとき:

```bash
docker compose up -d --build --force-recreate
```

自社のソフトPLCを使っているとき（代役PLCを起動しない）:

```bash
docker compose up -d --build --force-recreate eic202-line1-adapter eic202-line1-service
```

実機のリモートI/Oをつないでいる間は、どちらも実行しない。同じIPアドレスの仮想リモートI/Oが起動してしまう。

割り付け（Modbusのアドレス、レジスタ、OIPのアドレス）は [modbus_map.md](machines/small-line/generated/eic202-line1/modbus_map.md) にある。

## チェック

```bash
python3 scripts/check.py --quick
```

```bash
python3 scripts/check.py
```

`--quick` は速い検査だけ、引数なしは部品の単体テストと受け入れ試験まで動かす（CMake、C/C++ のコンパイラ、Docker が要る）。

Macでは、Linuxが要る検査（PLCのCのテスト、`run.sh`、`mac.sh`）を飛ばし、飛ばしたものを表示する。飛ばした分はCIが確かめる。

Linuxで、Mac 1台の構成を、ブラウザの操作まで含めて試すとき（Playwright とそのChromiumが要る。入れ方は `.github/workflows/ci.yml` にある）:

```bash
bash tests/acceptance/mac.sh
```

Linuxで、受け入れ試験だけを動かすとき（AT-01〜05と、起動の順番。OIPは画面なしで動く）:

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
