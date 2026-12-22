# ツールの画面の仕組み (開発者向け)

ツールの画面 (`libs/gui`) の作り方と確かめ方です。

## 全体の形

```
tools/<ツール>/<名前>Screen   画面の中身と操作 (krt::gui::Screen を継承)。SDL も PocketJS も知らない
libs/gui/src/Gui.cpp          中身を配置し、入力を振り分ける (SDL に依存しない)
libs/gui/src/App.cpp          窓・イベント・ダイアログ・クリップボード・--snapshot (SDL3)
libs/gui/src/UiLayer.cpp      UI のパッケージを動かして描く (kzpocket)
libs/gui/ui/main.tsx          届いた箱を描いて、押されたボタンを返すだけの UI。全ツールで 1 つ
```

ツールは `Screen::build(View&)` に、上から順に見出し・タブ・文章・行 (欄・ボタン・チェック・
選択・短い文)・進捗・表を書きます。入りきらない行は折り返し、縦に入りきらなければページごと送れます。
位置と大きさは `Gui.cpp` が決めます。長い処理は `host().jobs().start(処理, 終わったあと)` に出します。
使い方は `libs/gui/include/krt/gui/Screen.h` の先頭、短い実例は `tools/filecheck/CheckScreen.cpp`、部品を
ひととおり使う例は `tools/sign/SignScreen.cpp` です。ファイルの一覧を持つツールは `FileList.h` (一覧) と
`InfoCache.h` (形式や大きさを裏で読む) を使います。

自分で描きたい部分 (`krkrloop` の波形など) は `View::canvas` で場所を取り、`Screen::paint` で線・四角・三角形・
小さい文字を描いて、`pointer` / `wheel` / `cursor` で操作を受けます。図形は SDL で直接、文字は UI が重ねて描くので、
文字は必ず図形より手前に出ます。ショートカットは `Screen::key`、閉じる前の確認は `closing`、音は
`host().openAudio` です (音の元の関数は**音声用のスレッドから**呼ばれます。`closed` で手放すこと)。
動き続けるものがある間は `Screen::frame` で true を返すと、操作が無くても毎フレーム描き直します。
実例は `tools/loop/` です。

表は見えている行だけを UI に送り、UI は前と同じ値の部分を描き直しません。数千行でも送りの速さは変わりません。

## ビルド

| `KRT_GUI` | 動作 |
|---|---|
| `AUTO` (既定) | 作れる環境なら画面を入れる。無理なら警告を出し、CLI だけの exe を作る |
| `ON` | 画面を作れなければ configure が失敗する。配布物はこれで作る |
| `OFF` | CLI だけ |

画面には PocketJS の C SDK が要ります。`-DKZPOCKET_SDK_DIR=<作成済みの SDK>` を渡すか、渡さなければ
configure 中に作ります ([bun](https://bun.sh/) と Rust の cargo が要ります。初回は数分)。
Windows は x64 だけです。x86 / arm64 の Windows では CLI だけの exe になります。

`libs/gui/ui/` を直したときは、作り直したパッケージも一緒にコミットします:

```bash
sh external/kzpocket/tools/build_ui.sh libs/gui <PocketJS の checkout>
```

PocketJS の版を上げたときは、使用許諾の一覧 (`licenses/pocketjs.txt`) も作り直します。Rust のクレートを `cargo` で
調べるため、ビルドとは別の手順にしてあります:

```bash
python licenses/gen_pocketjs.py <PocketJS の checkout> <SDK のフォルダ>/sdk-manifest.json
```

フォントは OS のものを使います。Linux では Noto Sans CJK などの決まった場所を探し、無ければ `fc-match` で
日本語のフォントを選びます。

`does not compile: unknown utility` の警告が出たら、そのクラスの文字列は全体が効いていません。

### Linux でのビルド

配布用は、本体と同じ «sniper» SDK のコンテナで作ります。画面には bun と Rust も要るので、steamdev の
`deckbuild.sh image` で `deckbuild-sniper` を作ったあと、それを足したイメージを作って使います:

```bash
docker build -t krkrz-tools-build docker/linux
docker run --rm -v "$PWD":/work -w /work -e CC=gcc-14 -e CXX=g++-14 krkrz-tools-build \
  bash -c "cmake --preset linux -DKRT_GUI=ON && cmake --build --preset linux-rel"
```

この手順はコンテナの中を root で動かすので、`build/` のファイルは root の持ち物になります。

Linux では、vcpkg の標準の SDL3 ではなく `ports/sdl3` を使います。標準のものは音・IBus・D-Bus・libdecor が
切ってあり、音が出ず、日本語入力や標準のファイル選択、暗い配色への追従、GNOME (Wayland) の窓枠も使えません。
`ports/sdl3` は OS の開発用ヘッダを使うので、コンテナを使わずにビルドするときは次も入れてください。足りないと、
何を入れればよいかを表示してビルドが止まります:

```bash
sudo apt install libx11-dev libxext-dev libxrandr-dev libxi-dev libxcursor-dev libxfixes-dev libwayland-dev \
  libxkbcommon-dev libegl-dev libdecor-0-dev libdbus-1-dev libibus-1.0-dev libasound2-dev libpulse-dev libpipewire-0.3-dev
```

画面・音・日本語入力のライブラリは起動時に読み込むので、exe が直接要求するのは glibc だけです。日本語のフォントが
無い環境では画面の文字が欠け、端末に警告を出します。

### macOS でのビルド

macOS 11.0 以降向けに作ります。Rust は rustup で入れたものを使ってください。Homebrew の Rust は標準ライブラリが
新しい macOS 向けに作られているため、リンク時に警告が出ます。

ツールは `.app` ではない単体の実行ファイルです。そのため、ファイル選択のダイアログとメニューは英語で表示されます。

## 画面の確認 (--snapshot / --step)

`--snapshot=<BMP>` を付けると、窓を出さずに画面を BMP に書き、画面の状態 (JSON) を標準出力に出して終わります。
`--step` で、その前に行う操作を順に指定します。処理が始まる操作は、終わるまで待ってから次へ進みます。

```bash
krkrcheck game --key=public.txt --snapshot=out.bmp --step=press:check --step=press:copy
```

| 操作 | 内容 |
|---|---|
| `press:<id>` | ボタンを押す (使えないボタンならエラー) |
| `start:<id>` | ボタンを押し、処理の終わりを待たない |
| `interrupt:<id>=<ms>` | ボタンを押し、指定した時間が過ぎたら «中断» を押す |
| `select:<id>=<項目>` | 選択の一覧から選ぶ |
| `set:<id>=<文字>` / `focus:<id>` | 欄の中身を置き換える / 欄を選ぶ |
| `text:<文字>` / `preedit:<文字>` | 選んでいる欄へ入力する / IME の変換中にする |
| `paste:<文字>` | 選んでいる欄へ貼り付ける (`\n` は改行) |
| `key:<名前>` | キーを押す (SDL のキー名。`Return`、`Tab`、`Shift+Left`、`Ctrl+S` など) |
| `move:X,Y,X2,Y2` / `dblclick:X,Y` / `zoom:X,Y,目盛り` | 掴んで動かして放す / ダブルクリック / Ctrl+ホイール |
| `frames:回数` | フレームを進める。音は出ず、再生は 1 フレームで 1/60 秒進む |
| `close` | 窓を閉じようとする。閉じたか (`closed` / `open`) を状態の `close` に出す |
| `click:X,Y` / `hover:X,Y` / `wheel:X,Y,量` / `drag:X,Y,量` | マウスの操作 (`drag` は縦に引く) |
| `pick:<id>=<パス>` / `drop:<パス>` | ダイアログで選んだ / 窓へ落とした扱いにする |
| `bench:X,Y,回数` | その位置でホイールを回し続け、1 フレームの時間を標準エラーに出す |
| `dark` | ダークの配色にする |

タブの id は `<id>#<番号>`、表の中のボタンや選択は `<表の id>#<行>#<列>` です (どれも 0 から)。

コピーした文字はクリップボードへは入れず、状態の `copied` に出します。画面の大きさは `--view=幅x高さ` です。

## CLI の動作が変わっていないことの確認

```bash
python tests/baseline.py record --tools=<直す前の exe のフォルダ> --out=a.json --engine=<吉里吉里の exe>
python tests/baseline.py record --tools=build/windows --out=b.json --engine=<吉里吉里の exe>
python tests/baseline.py compare a.json b.json
```

全ツールの CLI を試験用の素材で動かし、出力・終了コード・できたファイルを比べます (`--engine` は
`krkrrelease` の試験に使う Windows 版の exe。省くと `krkrrelease` は飛ばします)。
