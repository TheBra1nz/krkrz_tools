//---------------------------------------------------------------------------
// Gui — Screen の中身を配置して UI (ui/main.tsx) へ渡す状態にし、入力を Screen へ伝える
//
// 位置と大きさはすべてここで決め、UI は届いた箱を描いて、押されたボタンを返すだけにする。
// SDL には依存しない (窓とイベントは App.cpp)。単位は論理 px。
//---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "krt/app/Json.h"
#include "krt/gui/Screen.h"

namespace krt::gui {

struct Rect {
	float x = 0, y = 0, w = 0, h = 0;
	bool has(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

/// 文字の大きさを測る口 (UiLayer が実装する)
class TextMeasure {
public:
	virtual ~TextMeasure() = default;
	virtual float width(const std::string& s, bool bold = false, int px = 14) = 0;
	/// 幅 w で折り返す位置に改行を入れたもの (14px)
	virtual std::string wrap(const std::string& s, float w) = 0;
};

constexpr float kWheelStep = 60;   ///< ホイール 1 目盛りの量 (論理 px)

enum class Key { Left, Right, Up, Down, Home, End, PageUp, PageDown, Backspace, Delete, Enter, Escape, Space, Tab };

/// 自分で描く領域に描く三角形 (3 頂点ずつ。座標は画面の論理 px)
struct Vertex { float x, y; uint32_t rgba; };
struct CanvasDraw { Rect rect; std::vector<Vertex> vertices; };

class Gui {
public:
	Gui(Screen& screen, TextMeasure& measure) : screen_(screen), measure_(measure) {}

	void resize(float w, float h) { width_ = w; height_ = h; }
	void setDark(bool on) { dark_ = on; }
	bool dark() const { return dark_; }

	/// 画面を組み立て直して UI へ送る状態を返す。ticks はミリ秒 (進捗の動きとカーソルの点滅に使う)
	Json update(unsigned long long ticks);
	const std::string& title() const { return title_; }

	// ---- 入力
	void pointerDown(float x, float y, int clicks, bool shift);
	void pointerMove(float x, float y);
	void pointerUp();
	void wheel(float x, float y, float dy, bool ctrl = false);   ///< dy = 論理 px (正 = 下へ)
	Cursor cursor(float x, float y);
	void key(Key k, bool shift);
	/// ボタンを押す (UI からの操作・キー・--step の共通の入口)。使えなければ false
	bool press(const std::string& id);
	/// 自分で描く領域。UI より先 (奥) に描く
	const std::vector<CanvasDraw>& canvases() const { return draws_; }
	/// キーをボタンや一覧が使う状態か (ショートカットより優先する)
	bool popupOpen() const { return !popup_.owner.empty(); }
	bool buttonFocused() const { return focusRing_ && !focus_.empty(); }
	/// UI から届いた押下を捨てるか (一覧の外を押して閉じたとき、下のボタンまで押さない)
	bool blocked() const { return blocked_; }
	/// 選択・表の選べる欄を、項目の文字で選ぶ。無ければ false
	bool select(const std::string& id, const std::string& option);
	/// Screen が変わったあと、当たりを作り直す (消えた欄を指したままにしない)
	void refresh();

	// ---- 文字の欄
	/// 入力を受けている欄 (無ければ nullptr)
	TextField* focusedField();
	const std::string& focusedId() const { return focus_; }
	bool focusField(const std::string& id);
	void requestFocus(const std::string& id) { wantFocus_ = id; }
	void setPreedit(const std::string& s) { preedit_ = s; }
	bool composing() const { return !preedit_.empty(); }
	/// 変換候補の窓を出す所 (カーソルの矩形)
	Rect caretRect() const { return caretRect_; }

private:
	// 配置の結果のうち、入力の当たりに使うもの
	struct Target {
		enum Kind { Button, Field, Check, Select, Tab, Cell } kind = Button;
		std::string id, owner;         // owner = タブ・表の id
		Rect        rect;
		TextField*  field = nullptr;
		bool*       flag = nullptr;
		int*        choice = nullptr;
		std::vector<std::string> options;
		int         row = 0, index = 0, current = -1;
		bool        enabled = true, tabStop = true;
	};
	struct Part { View::Block b; float x, w; };
	using RowLines = std::vector<std::vector<Part>>;
	struct FieldView { float scroll = 0; };
	struct TableView { std::string id; Rect rect, body, bar; float content = 0; int rows = 0; bool selectable = false; };
	struct CanvasView { std::string id; Rect rect; };
	class Recorder;
	struct TableState { float scroll = 0; int rows = 0; };

	void layout(const View& v);
	float partWidth(const View::Block& b);
	RowLines breakRow(const std::vector<View::Block>& parts);
	void layoutLine(const std::vector<Part>& line, float y);
	void layoutTabs(const View::Block& b, const Rect& r);
	void layoutTable(const View::Block& b, const Rect& r);
	void layoutPopup();
	void layoutCanvas(const View::Block& b, const Rect& r);
	void sendCanvas(Pointer::Kind kind);
	const CanvasView* canvasAt(float x, float y) const;
	Json fieldJson(const View::Block& b, const Rect& r);
	std::string fit(const std::string& s, float w, bool bold = false, bool front = false);
	size_t fieldPos(const Target& t, float x);
	const TableView* table(const std::string& id) const;
	bool scrollTable(const TableView& t, float to);
	void scrollPage(float to);
	void moveFocus(bool back);
	bool showTarget(const Target& t);
	void choose(int n);
	void closePopup() { popup_ = Popup(); }
	const Target* find(const std::string& id) const;

	Screen&      screen_;
	TextMeasure& measure_;
	float        width_ = 0, height_ = 0, top_ = 0, captionW_ = 0;
	bool         dark_ = false;
	std::string  title_;
	unsigned long long ticks_ = 0, caretSince_ = 0;

	Json                              items_;
	std::vector<Target>               targets_;
	std::map<std::string, FieldView>  fields_;
	std::vector<TableView>            tables_;
	std::map<std::string, TableState> tableStates_;
	std::string                       activeTable_;   // キーで送る表
	std::vector<CanvasView>           canvases_;
	std::vector<CanvasDraw>           draws_;
	float                             pageScroll_ = 0, pageMax_ = 0;
	Rect                              pageBar_;

	struct Popup { std::string owner; int at = -1; Rect rect; };
	Popup       popup_;               // 開いている選択の一覧
	bool        blocked_ = false;

	std::string focus_;               // キーボードの対象
	bool        focusRing_ = false;   // Tab で動かしたときだけ、ボタンなどに枠を出す
	std::string wantFocus_, preedit_;
	Rect        caretRect_;
	bool        dragText_ = false, dragPage_ = false;
	std::string dragTable_, dragCanvas_;
	float       dragOffset_ = 0, pointerX_ = 0, pointerY_ = 0;
};

/// 不正な UTF-8 を U+FFFD に直す (UI へ渡す JSON を壊さないため)
std::string validUtf8(const std::string& s);

} // namespace krt::gui
