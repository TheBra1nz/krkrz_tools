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
#include <string>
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
	/// 列の題名がすべて空なら見出しの行を出さない
	void table(const std::string& id, std::vector<Column> columns, int rows, CellFunc cell, float height = 0);

	// 以下は libs/gui の中で使う
	struct Block {
		enum Kind { Title, Text, Row, Field, Button, Label, Caption, Unit, Check, Select, Tabs, Heading, Progress, Table } kind;
		std::string         id, text;
		Tone                tone = Tone::Normal;
		bool                enabled = true, primary = false;
		double              ratio = 0;
		TextField*          field = nullptr;
		bool*               flag = nullptr;
		int*                choice = nullptr;
		std::vector<std::string> options;
		float               width = 0, height = 0;
		std::string         hint;
		std::vector<Column> columns;
		int                 rows = 0;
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
};

class Screen {
public:
	virtual ~Screen() = default;

	/// 画面が開いた (1 回だけ)。引数で渡されたファイルを読み始めるなどに使う
	virtual void opened() {}
	virtual void build(View& v) = 0;
	/// ボタンが押された (使えない状態のボタンでは呼ばれない)
	virtual void press(const std::string& id) = 0;
	/// チェック・選択・タブが変わった (値は既に入っている)
	virtual void changed(const std::string& id) { (void)id; }
	/// 表の押せる欄が押された・選べる欄で選ばれた (choice = 選んだ番号。押せる欄なら -1)
	virtual void cell(const std::string& id, int row, int col, int choice) { (void)id; (void)row; (void)col; (void)choice; }
	/// 文字の欄へ複数行の文字が貼り付けられた。自分で受けたら true (false なら 1 行にまとめて入る)
	virtual bool pastedLines(const std::string& id, const std::vector<std::string>& lines) { (void)id; (void)lines; return false; }
	/// 文字の欄で Enter が押された
	virtual void submit(const std::string& id) { (void)id; }
	/// ダイアログで選ばれた (paths は 1 つ以上)
	virtual void picked(const std::string& id, const std::vector<std::string>& paths) { (void)id; (void)paths; }
	/// ファイルやフォルダが窓へ落とされた
	virtual void dropped(const std::string& path) { (void)path; }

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
