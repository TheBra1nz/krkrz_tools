//---------------------------------------------------------------------------
// Screen — ツールの画面
//
// ツールは Screen を継承して、画面の中身 (上から順の並び) を build() で書き、
// 操作を press() などで受ける。窓・描画・入力・ダイアログはこちら側が持つので、
// ツールは SDL も PocketJS も知らなくてよい。
//
//   class CheckScreen : public krt::gui::Screen {
//       void build(krt::gui::View& v) override {
//           v.title("ファイル破損チェックツール");
//           v.beginRow();
//           v.field("root", root_);
//           v.button("browse", "参照…");
//           v.endRow();
//           v.table("rows", { { "名前" }, { "状態", 80 } }, n, [&](int r, int c) { return ...; });
//       }
//       void press(const std::string& id) override { if (id == "browse") host().pickFolder("root", root_.text()); }
//       void picked(const std::string& id, const std::vector<std::string>& p) override { root_.set(p[0]); }
//   };
//   return krt::gui::run(cl, screen);
//
// build() は画面を更新するたびに呼ばれる。時間のかかることをしないこと。
// 関数はすべてメインスレッドで呼ばれる。長い処理は host().jobs() へ出す。
//---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "krt/app/CommandLine.h"
#include "krt/app/JobRunner.h"
#include "krt/gui/TextField.h"

namespace krt::gui {

enum class Tone { Normal, Muted, Ok, Bad, Warn };

struct Column {
	std::string title;
	float       width = 0;      ///< 0 なら残りの幅を weight の比で分ける
	bool        right = false;  ///< 右揃え (数値)
	float       weight = 1;
	bool        action = false;        ///< 押せる欄。Screen::cell(id, 行, 列, -1) が呼ばれる
	bool        path = false;          ///< パス。入りきらないときは前を縮めて、ファイル名を残す
	std::vector<std::string> choices;  ///< 選べる欄。押すと一覧を出し、Screen::cell(id, 行, 列, 番号) が呼ばれる
};

/// ファイルの一覧でよく使う列
inline Column pathColumn(const std::string& title, float weight = 1)
{
	Column c{ title, 0, false, weight };
	c.path = true;
	return c;
}
/// 行を外す «×» の列
inline Column removeColumn(bool enabled) { return { "", 40, false, 1, enabled }; }

struct Cell {
	std::string text;
	Tone        tone = Tone::Normal;
};

/// 自分で描く領域 (View::canvas) の色。明るい配色と暗い配色は枠が切り替える
enum class Ink { Panel, Text, Muted, Line, Accent, Ok, Bad, Warn };

/// 自分で描く領域の絵筆。座標は領域の左上からの論理 px。はみ出した分は切り取られる
class Painter {
public:
	virtual ~Painter() = default;
	virtual float width() const = 0;
	virtual float height() const = 0;
	virtual void rect(float x, float y, float w, float h, Ink ink, float alpha = 1) = 0;
	virtual void line(float x0, float y0, float x1, float y1, Ink ink, float thickness = 1, float alpha = 1) = 0;
	virtual void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Ink ink, float alpha = 1) = 0;
	/// 1 行の小さい文字 (12px)。y は上端。図形より手前に出る
	virtual void text(float x, float y, const std::string& s, Ink ink) = 0;
	virtual float textWidth(const std::string& s) = 0;
};

/// 自分で描く領域でのマウスの操作。Down のあとは領域の外でも Up まで届く
struct Pointer {
	enum Kind { Down, Move, Up } kind = Move;
	float x = 0, y = 0;
	float w = 0, h = 0;   ///< 領域の大きさ
	int   clicks = 1;     ///< 2 = ダブルクリック (Down のとき)
};

enum class Cursor { Arrow, Cross, Hand, Sideways };

struct KeyPress {
	std::string name;     ///< SDL のキー名 ("S" "Space" "Home" "Delete" "Return" "Left" など)
	bool        ctrl = false, shift = false;   ///< ctrl は macOS では Command
};

/// 音の出力。壊すと止まる
class AudioOut {
public:
	virtual ~AudioOut() = default;
	virtual void play() = 0;
	virtual void stop() = 0;   ///< 溜まっている分も捨てる
};
/// 音の元。out (チャンネル交互) に frames 分まで書き、書いた数を返す。**音声用のスレッドから呼ばれる**
using AudioSource = std::function<int(float* out, int frames)>;

/// 画面の中身。呼んだ順に上から並ぶ。id は操作を受けるときの名前 (画面の中で重ならないこと)
class View {
public:
	using CellFunc = std::function<Cell(int row, int col)>;

	/// 上の帯の見出し (窓の題名にもなる)
	void title(const std::string& text);
	/// 文章 (折り返す。改行できる)。空なら何も置かない
	void text(const std::string& text, Tone tone = Tone::Muted);

	/// ここから endRow までを横に並べる
	void beginRow();
	void endRow();
	/// 行の先頭に置く項目名。続けて並ぶ行で幅が揃う
	void caption(const std::string& text);
	/// 1 行の文字の欄 (width が 0 なら行の残りの幅を使う)。hint は空のときに出す薄い字。
	/// field は build の外で生きているもの (消すのは press() などの中だけにする)
	void field(const std::string& id, TextField& field, bool enabled = true, float width = 0, const std::string& hint = {});
	void button(const std::string& id, const std::string& label, bool enabled = true, bool primary = false);
	/// チェック。切り替えたら value を直してから Screen::changed(id)
	void check(const std::string& id, const std::string& label, bool& value, bool enabled = true);
	/// 一覧から 1 つ選ぶ。選んだら value (番号) を直してから Screen::changed(id)
	void select(const std::string& id, std::vector<std::string> options, int& value, bool enabled = true);
	/// 行の中の短い文 (太字)
	void label(const std::string& text, Tone tone = Tone::Normal);
	/// 行の中の短い文 (欄の前後に付ける «KB» など)
	void unit(const std::string& text);

	/// 画面の切り替え。選んだら value を直してから Screen::changed(id)
	void tabs(const std::string& id, std::vector<std::string> labels, int& value, bool enabled = true);
	/// 区切りの見出し
	void heading(const std::string& text);

	/// 進捗の帯。ratio が負なら進み具合が不明の動き。active が false なら空 (ratio が 1 なら満杯)
	void progress(bool active, double ratio);
	/// 表。height が 0 なら残りの高さを使う (いくつかあれば等分)。cell は見えている行だけ呼ばれる。
	/// 列の題名がすべて空なら見出しの行を出さない。
	/// selected を渡すと行を選べる (その行に色を付ける。-1 = 何も選んでいない)。押すと Screen::row
	void table(const std::string& id, std::vector<Column> columns, int rows, CellFunc cell, float height = 0,
	           int selected = kNotSelectable);
	static constexpr int kNotSelectable = -2;
	/// 自分で描く領域。height が 0 なら残りの高さ (minHeight 以上)。Screen::paint で描き、pointer などで操作を受ける
	void canvas(const std::string& id, float height = 0, float minHeight = 160);

	// 以下は libs/gui の中で使う
	struct Block {
		enum Kind { Title, Text, Row, Field, Button, Label, Caption, Unit, Check, Select, Tabs, Heading, Progress, Table, Canvas } kind;
		std::string         id, text;
		Tone                tone = Tone::Normal;
		bool                enabled = true, primary = false;
		double              ratio = 0;
		TextField*          field = nullptr;
		bool*               flag = nullptr;
		int*                choice = nullptr;
		std::vector<std::string> options;
		float               width = 0, height = 0, minHeight = 0;
		std::string         hint;
		std::vector<Column> columns;
		int                 rows = 0, selected = kNotSelectable;
		CellFunc            cell;
		std::vector<Block>  children;   // Row
	};
	const std::vector<Block>& blocks() const { return blocks_; }

private:
	Block& add(Block::Kind kind);

	std::vector<Block> blocks_;
	bool               inRow_ = false;
};

/// 画面から使える機能
class Host {
public:
	virtual ~Host() = default;
	virtual JobRunner& jobs() = 0;
	/// フォルダを選ぶ OS のダイアログを開く。選ばれたら Screen::picked(id, …)。取り消しなら何も起きない
	virtual void pickFolder(const std::string& id, const std::string& initial) = 0;
	/// ファイルを選ぶ OS のダイアログを開く (many なら複数)。initial はファイルかフォルダ
	virtual void pickFile(const std::string& id, const std::string& initial, bool many = false) = 0;
	/// 保存先を選ぶ OS のダイアログを開く
	virtual void pickSave(const std::string& id, const std::string& initial) = 0;
	/// 文字の欄を選んだ状態にする (次に画面を組み立てたとき。足したばかりの欄にも使える)
	virtual void focus(const std::string& id) = 0;
	/// クリップボードへ入れる。失敗したら false
	virtual bool copyText(const std::string& text) = 0;
	/// 入力を受けている文字の欄 (無ければ空)
	virtual std::string focusedField() const = 0;
	/// 音の出力を開く (止まった状態)。開けなければ nullptr (error にわけ)
	virtual std::unique_ptr<AudioOut> openAudio(int sampleRate, int channels, AudioSource source, std::string& error) = 0;
	/// 画面を閉じる (Screen::closing は呼ばれない)
	virtual void close() = 0;
};

class Screen {
public:
	virtual ~Screen() = default;

	/// 窓を開くときの大きさ (論理 px)
	virtual std::pair<int, int> windowSize() const { return { 900, 640 }; }
	/// 画面が開いた (1 回だけ)。引数で渡されたファイルを読み始めるなどに使う
	virtual void opened() {}
	virtual void build(View& v) = 0;
	/// ボタンが押された (使えない状態のボタンでは呼ばれない)
	virtual void press(const std::string& id) = 0;
	/// チェック・選択・タブが変わった (値は既に入っている)
	virtual void changed(const std::string& id) { (void)id; }
	/// 表の押せる欄が押された・選べる欄で選ばれた (choice = 選んだ番号。押せる欄なら -1)
	virtual void cell(const std::string& id, int row, int col, int choice) { (void)id; (void)row; (void)col; (void)choice; }
	/// 選べる表の行が押された (clicks = 2 ならダブルクリック)
	virtual void row(const std::string& id, int row, int clicks) { (void)id; (void)row; (void)clicks; }
	/// 文字の欄へ複数行の文字が貼り付けられた。自分で受けたら true (false なら 1 行にまとめて入る)
	virtual bool pastedLines(const std::string& id, const std::vector<std::string>& lines) { (void)id; (void)lines; return false; }
	/// 文字の欄で Enter が押された
	virtual void submit(const std::string& id) { (void)id; }
	/// ダイアログで選ばれた (paths は 1 つ以上)
	virtual void picked(const std::string& id, const std::vector<std::string>& paths) { (void)id; (void)paths; }
	/// ファイルやフォルダが窓へ落とされた
	virtual void dropped(const std::string& path) { (void)path; }

	/// 毎フレーム、build の前に呼ばれる。動き続けるもの (再生など) があれば true。
	/// false なら、操作が無い間はフレームが止まる
	virtual bool frame() { return false; }
	/// キーが押された。使ったら true。文字の欄に入力している間は、Ctrl 付き (編集のものを除く) だけが届く
	virtual bool key(const KeyPress& k) { (void)k; return false; }
	/// 窓を閉じようとしている。閉じてよければ true
	virtual bool closing() { return true; }
	/// 画面が閉じた (1 回だけ)。音の出力など、Host から借りたものはここで手放す
	virtual void closed() {}

	// ---- 自分で描く領域 (View::canvas)
	virtual void paint(const std::string& id, Painter& p) { (void)id; (void)p; }
	virtual void pointer(const std::string& id, const Pointer& p) { (void)id; (void)p; }
	/// ホイール。steps = 目盛りの数 (正 = 下へ)。使ったら true
	virtual bool wheel(const std::string& id, float x, float steps, bool ctrl) { (void)id; (void)x; (void)steps; (void)ctrl; return false; }
	virtual Cursor cursor(const std::string& id, const Pointer& p) { (void)id; (void)p; return Cursor::Arrow; }

	/// 進捗の帯と、その下の 1 行の知らせ。処理中は JobRunner の進み具合を出す。
	/// done は終わって結果があるとき (満杯の帯になる)
	void jobStatus(View& v, bool done, const std::string& message, Tone tone = Tone::Muted);

	Host& host() { return *host_; }
	void attach(Host* host) { host_ = host; }

private:
	Host* host_ = nullptr;
};

/// この exe に画面が入っているか (KRT_GUI=OFF なら false)
bool available();

/// 画面を開いて、閉じられるまで動かす。戻り値がプロセスの終了コード。
/// 画面が無い・開けないときは、わけと --cli の案内を出して 2 を返す
int run(const CommandLine& cl, Screen& screen);

} // namespace krt::gui
