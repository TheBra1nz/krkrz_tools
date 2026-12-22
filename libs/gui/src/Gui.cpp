#include "Gui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace krt::gui {

namespace {

// 配置の寸法 (論理 px)。文字の大きさは ui/main.tsx のクラスと合わせる (本文 14px = 行の高さ 18)
constexpr float kMargin = 16, kGap = 12, kRowGap = 8;
constexpr float kTitleH = 44, kControlH = 30, kLineH = 18, kBarH = 8;
constexpr float kFieldPad = 9;                          // 欄の枠から文字まで
constexpr float kTableRow = 26, kCellPad = 8, kTableMin = 100, kScrollW = 10;
constexpr float kHeadingH = 26, kCheckW = 24, kFieldMin = 120, kColumnMin = 100, kOptionH = 28;
const std::string kOption = "#option:";   // 開いた一覧の項目の id

/// 色 (rgb)。ui/main.tsx の LIGHT / DARK と合わせる
uint32_t inkColor(Ink ink, bool dark)
{
	switch (ink) {
	case Ink::Panel:  return dark ? 0x1f2227 : 0xffffff;
	case Ink::Text:   return dark ? 0xe4e6ea : 0x1d2129;
	case Ink::Muted:  return dark ? 0x9aa1ad : 0x69707d;
	case Ink::Line:   return dark ? 0x343941 : 0xd9dde3;
	case Ink::Accent: return dark ? 0x6b9cf0 : 0x2f6fde;
	case Ink::Ok:     return dark ? 0x4cc27f : 0x1f8a4c;
	case Ink::Bad:    return dark ? 0xf0716a : 0xc7362f;
	case Ink::Warn:   return dark ? 0xe2b04f : 0xb7791f;
	}
	return 0;
}

const char* toneName(Tone t)
{
	switch (t) {
	case Tone::Muted: return "muted";
	case Tone::Ok:    return "ok";
	case Tone::Bad:   return "bad";
	case Tone::Warn:  return "warn";
	default:          return "fg";
	}
}

Json item(const char* kind, const Rect& r)
{
	Json o = Json::object();
	o.set("k", Json(kind));
	o.set("x", Json((double)r.x));
	o.set("y", Json((double)r.y));
	o.set("w", Json((double)r.w));
	o.set("h", Json((double)r.h));
	return o;
}

} // namespace

/// Screen::paint の絵を、三角形と文字の一覧に記録する
class Gui::Recorder : public Painter {
public:
	Recorder(CanvasDraw& out, TextMeasure& measure, bool dark) : out_(out), measure_(measure), dark_(dark) {}
	float width() const override { return out_.rect.w; }
	float height() const override { return out_.rect.h; }
	void rect(float x, float y, float w, float h, Ink ink, float alpha) override { quad({ x, y }, { x + w, y }, { x + w, y + h }, { x, y + h }, ink, alpha); }
	void line(float x0, float y0, float x1, float y1, Ink ink, float thickness, float alpha) override
	{
		const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
		if (len <= 0) return;
		const float nx = -dy / len * thickness / 2, ny = dx / len * thickness / 2;
		quad({ x0 + nx, y0 + ny }, { x1 + nx, y1 + ny }, { x1 - nx, y1 - ny }, { x0 - nx, y0 - ny }, ink, alpha);
	}
	void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Ink ink, float alpha) override
	{
		const uint32_t c = color(ink, alpha);
		for (const P& p : { P{ x0, y0 }, P{ x1, y1 }, P{ x2, y2 } }) out_.vertices.push_back({ out_.rect.x + p.x, out_.rect.y + p.y, c });
	}
	void text(float x, float y, const std::string& s, Ink ink) override
	{
		const float w = textWidth(s) + 2;
		if (x >= width() || x + w <= 0) return;
		Json t = Json::object();
		char c[8];
		std::snprintf(c, sizeof(c), "#%06x", (unsigned)inkColor(ink, dark_));
		t.set("x", Json((double)x));
		t.set("y", Json((double)y));
		t.set("w", Json((double)w));
		t.set("t", Json(validUtf8(s)));
		t.set("c", Json(c));
		texts.push(std::move(t));
	}
	float textWidth(const std::string& s) override { return std::ceil(measure_.width(validUtf8(s), false, 12)); }

	Json texts = Json::array();

private:
	struct P { float x, y; };
	uint32_t color(Ink ink, float alpha) const
	{
		return inkColor(ink, dark_) << 8 | (uint32_t)std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255);
	}
	void quad(P a, P b, P c, P d, Ink ink, float alpha)
	{
		triangle(a.x, a.y, b.x, b.y, c.x, c.y, ink, alpha);
		triangle(a.x, a.y, c.x, c.y, d.x, d.y, ink, alpha);
	}
	CanvasDraw&  out_;
	TextMeasure& measure_;
	bool         dark_;
};

std::string validUtf8(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size();) {
		const unsigned char c = (unsigned char)s[i];
		const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
		bool ok = n > 0 && i + n <= s.size();
		uint32_t cp = n > 1 ? c & (0x7Fu >> n) : c;
		for (size_t k = 1; ok && k < n; ++k) {
			ok = ((unsigned char)s[i + k] & 0xC0) == 0x80;
			cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
		}
		// 冗長な表現・サロゲート・範囲外
		if (ok && ((n == 3 && (cp < 0x800 || (cp >= 0xD800 && cp < 0xE000))) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF))))
			ok = false;
		if (ok) {
			out.append(s, i, n);
			i += n;
		} else {
			out += "\xEF\xBF\xBD";
			++i;
		}
	}
	return out;
}

//---------------------------------------------------------------------------
// 配置
//---------------------------------------------------------------------------
Json Gui::update(unsigned long long ticks)
{
	ticks_ = ticks;
	refresh();
	Json s = Json::object();
	s.set("width", Json((double)width_));
	s.set("height", Json((double)height_));
	s.set("dark", Json(dark_));
	s.set("items", std::move(items_));
	items_ = Json();
	return s;
}

void Gui::refresh()
{
	View v;
	screen_.build(v);
	layout(v);
	// 欄が減る・窓が伸びるなどで行き過ぎたときは、詰めてもう一度並べる
	const float page = pageScroll_;
	scrollPage(pageScroll_);
	if (page != pageScroll_) layout(v);
	if (wantFocus_.empty()) return;
	if (focusField(wantFocus_)) {
		if (showTarget(*find(focus_))) layout(v);
	}
	wantFocus_.clear();
}

void Gui::layout(const View& v)
{
	items_ = Json::array();
	targets_.clear();
	tables_.clear();
	canvases_.clear();
	draws_.clear();
	const float w = std::max(100.0f, width_ - kMargin * 2);

	captionW_ = 0;
	for (const auto& b : v.blocks())
		for (const auto& c : b.children)
			if (c.kind == View::Block::Caption) captionW_ = std::max(captionW_, std::ceil(measure_.width(c.text)) + 4);

	// 1. 高さを決める。高さの決まっていない表が残りを分ける
	struct Placed { const View::Block* b; float h; std::string text; RowLines lines; };
	std::vector<Placed> list;
	float total = 0, fillMin = kTableMin;
	int fills = 0;
	bool hasTitle = false;
	for (const auto& b : v.blocks()) {
		Placed p{ &b, kControlH, {}, {} };
		switch (b.kind) {
		case View::Block::Title:
			title_ = b.text;
			hasTitle = true;
			continue;
		case View::Block::Text:
			p.text = measure_.wrap(validUtf8(b.text), w);
			p.h = kLineH * (1 + (float)std::count(p.text.begin(), p.text.end(), '\n'));
			break;
		case View::Block::Progress: p.h = kBarH; break;
		case View::Block::Heading: p.h = kHeadingH; break;
		case View::Block::Tabs: break;
		case View::Block::Canvas:
		case View::Block::Table:
			p.h = b.height;
			if (b.height <= 0) {
				++fills;
				fillMin = std::max(fillMin, b.minHeight);
			}
			break;
		case View::Block::Row:
			p.lines = breakRow(b.children);
			p.h = kControlH * (float)p.lines.size() + kRowGap * (float)(p.lines.size() - 1);
			break;
		default:   // 行に入れていない部品は、1 つだけの行として置く
			p.lines = breakRow({ b });
			break;
		}
		if (!list.empty()) total += kGap;
		total += p.h;
		list.push_back(std::move(p));
	}
	top_ = hasTitle ? kTitleH : 0;
	const float top = top_ + kMargin;
	const float room = height_ - top - kMargin;
	const float tableH = fills ? std::max(fillMin, std::floor((room - total) / (float)fills)) : 0;
	total += tableH * (float)fills;
	pageMax_ = std::max(0.0f, total - room);

	// 2. 並べる。見出しの帯は送っても動かないように最後に描く
	float y = top - pageScroll_;
	for (const auto& p : list) {
		const Rect r{ kMargin, y, w, (p.b->kind == View::Block::Table || p.b->kind == View::Block::Canvas) && p.b->height <= 0 ? tableH : p.h };
		switch (p.b->kind) {
		case View::Block::Text: {
			Json o = item("text", r);
			o.set("t", Json(p.text));
			o.set("c", Json(toneName(p.b->tone)));
			items_.push(std::move(o));
			break;
		}
		case View::Block::Heading: {
			Json o = item("head", r);
			o.set("t", Json(fit(validUtf8(p.b->text), w, true)));
			items_.push(std::move(o));
			break;
		}
		case View::Block::Progress: {
			Json o = item("bar", r);
			float x = 0, bw = 0;
			if (p.b->enabled && p.b->ratio < 0) {   // 不明: 左から右へ流す
				bw = w * 0.3f;
				x = (w + bw) * (float)(ticks_ % 1200) / 1200.0f - bw;
			} else {
				bw = w * (float)std::clamp(p.b->ratio, 0.0, 1.0);
			}
			o.set("bx", Json(std::floor((double)x)));
			o.set("bw", Json(std::floor((double)bw)));
			items_.push(std::move(o));
			break;
		}
		case View::Block::Tabs: layoutTabs(*p.b, r); break;
		case View::Block::Table: layoutTable(*p.b, r); break;
		case View::Block::Canvas: layoutCanvas(*p.b, r); break;
		default: {
			float ly = y;
			for (const auto& line : p.lines) {
				layoutLine(line, ly);
				ly += kControlH + kRowGap;
			}
			break;
		}
		}
		y += r.h + kGap;
	}
	pageBar_ = Rect();
	if (pageMax_ > 0) {
		const float track = height_ - top_ - 4;
		const float bh = std::max(24.0f, std::floor(track * track / (track + pageMax_)));
		pageBar_ = Rect{ width_ - kScrollW, top_ + 2 + std::floor((track - bh) * std::min(1.0f, pageScroll_ / pageMax_)), kScrollW, bh };
		items_.push(item("vbar", Rect{ pageBar_.x + 2, pageBar_.y, 6, bh }));
	}
	if (hasTitle) {
		Json o = item("title", Rect{ 0, 0, width_, kTitleH });
		o.set("t", Json(fit(validUtf8(title_), width_ - kMargin * 2, true)));
		items_.push(std::move(o));
	}
	layoutPopup();
}

/// 部品の幅。欄で幅の決まっていないものは最小の幅
float Gui::partWidth(const View::Block& b)
{
	switch (b.kind) {
	case View::Block::Field:   return b.width > 0 ? b.width : kFieldMin;
	case View::Block::Button:  return std::max(64.0f, std::ceil(measure_.width(b.text)) + 28);
	case View::Block::Check:   return std::ceil(measure_.width(b.text)) + kCheckW + 2;
	case View::Block::Caption: return captionW_;
	case View::Block::Unit:    return std::ceil(measure_.width(validUtf8(b.text))) + 2;
	case View::Block::Select: {
		float w = 0;
		for (const auto& o : b.options) w = std::max(w, measure_.width(o));
		return std::ceil(w) + 40;
	}
	default: return std::ceil(measure_.width(validUtf8(b.text), true)) + 2;
	}
}

/// 横に入りきらない行を折り返し、残りの幅を欄に配る
Gui::RowLines Gui::breakRow(const std::vector<View::Block>& parts)
{
	const float room = std::max(100.0f, width_ - kMargin * 2);
	RowLines lines(1);
	float x = 0;
	auto stretch = [&] {
		int n = 0;
		for (const auto& p : lines.back())
			if (p.b.kind == View::Block::Field && p.b.width <= 0) ++n;
		if (!n) return;
		const float add = std::floor(std::max(0.0f, room - (x - kRowGap)) / (float)n);
		float shift = 0;
		for (auto& p : lines.back()) {
			p.x += shift;
			if (p.b.kind == View::Block::Field && p.b.width <= 0) {
				p.w += add;
				shift += add;
			}
		}
	};
	for (const auto& b : parts) {
		const float w = std::min(partWidth(b), room);
		if (x > 0 && x + w > room) {
			stretch();
			lines.emplace_back();
			x = 0;
		}
		lines.back().push_back({ b, x, w });
		x += w + kRowGap;
	}
	stretch();
	return lines;
}

void Gui::layoutLine(const std::vector<Part>& line, float y)
{
	for (const auto& p : line) {
		const auto& b = p.b;
		Rect r{ kMargin + p.x, y, p.w, kControlH };
		Target t;
		t.id = b.id;
		t.rect = r;
		t.enabled = b.enabled;
		Json o;
		switch (b.kind) {
		case View::Block::Button:
			o = item("btn", r);
			o.set("t", Json(b.text));
			o.set("pri", Json(b.primary));
			break;
		case View::Block::Check:
			t.kind = Target::Check;
			t.flag = b.flag;
			o = item("check", r);
			o.set("t", Json(b.text));
			o.set("val", Json(*b.flag));
			break;
		case View::Block::Select: {
			t.kind = Target::Select;
			t.choice = b.choice;
			t.options = b.options;
			o = item("select", r);
			const int n = *b.choice;
			o.set("t", Json(n >= 0 && n < (int)b.options.size() ? fit(validUtf8(b.options[(size_t)n]), r.w - 34) : std::string()));
			break;
		}
		case View::Block::Field:
			t.kind = Target::Field;
			t.field = b.field;
			items_.push(fieldJson(b, r));
			targets_.push_back(std::move(t));
			continue;
		default: {   // 文
			r.y += (kControlH - kLineH) / 2;
			r.h = kLineH;
			const bool bold = b.kind == View::Block::Label;
			o = item("text", r);
			o.set("t", Json(fit(validUtf8(b.text), r.w, bold)));
			o.set("c", Json(toneName(b.tone)));
			o.set("b", Json(bold));
			items_.push(std::move(o));
			continue;
		}
		}
		o.set("id", Json(b.id));
		o.set("on", Json(b.enabled));
		o.set("foc", Json(focusRing_ && focus_ == b.id));
		items_.push(std::move(o));
		targets_.push_back(std::move(t));
	}
}

void Gui::layoutTabs(const View::Block& b, const Rect& r)
{
	items_.push(item("line", Rect{ r.x, r.y + r.h - 1, r.w, 1 }));
	float x = r.x;
	for (size_t i = 0; i < b.options.size(); ++i) {
		Target t;
		t.kind = Target::Tab;
		t.id = b.id + "#" + std::to_string(i);
		t.owner = b.id;
		t.choice = b.choice;
		t.index = (int)i;
		t.enabled = b.enabled;
		t.rect = Rect{ x, r.y, std::ceil(measure_.width(b.options[i], true)) + 32, r.h };
		x += t.rect.w;
		Json o = item("tab", t.rect);
		o.set("id", Json(t.id));
		o.set("t", Json(b.options[i]));
		o.set("on", Json(b.enabled));
		o.set("val", Json(*b.choice == (int)i));
		o.set("foc", Json(focusRing_ && focus_ == t.id));
		items_.push(std::move(o));
		targets_.push_back(std::move(t));
	}
}

Json Gui::fieldJson(const View::Block& b, const Rect& r)
{
	const TextField& f = *b.field;
	FieldView& fv = fields_[b.id];
	const bool focus = b.enabled && focus_ == b.id;
	const std::string before = f.text().substr(0, f.caret());
	const std::string all = focus ? before + preedit_ + f.text().substr(f.caret()) : f.text();
	const float room = r.w - kFieldPad * 2;
	const float caret = measure_.width(focus ? before + preedit_ : before);
	const float total = measure_.width(all);

	// カーソルが見えるように横へ送る
	if (focus) {
		if (caret - fv.scroll > room) fv.scroll = caret - room;
		if (caret < fv.scroll) fv.scroll = caret;
	}
	fv.scroll = std::clamp(fv.scroll, 0.0f, std::max(0.0f, total - room));

	Json o = item("field", r);
	o.set("id", Json(b.id));
	o.set("t", Json(validUtf8(all)));
	if (all.empty() && !b.hint.empty()) o.set("ph", Json(fit(b.hint, room)));
	o.set("on", Json(b.enabled));
	o.set("foc", Json(focus));
	o.set("tx", Json(-(double)fv.scroll));
	float sx = 0, sw = 0, px = 0, pw = 0;
	if (focus && !preedit_.empty()) {
		px = measure_.width(before);
		pw = caret - px;
	} else if (focus && f.from() != f.to()) {
		sx = measure_.width(f.text().substr(0, f.from()));
		sw = measure_.width(f.text().substr(0, f.to())) - sx;
	}
	o.set("sx", Json((double)(sx - fv.scroll)));
	o.set("sw", Json((double)sw));
	o.set("px", Json((double)(px - fv.scroll)));
	o.set("pw", Json((double)pw));
	const bool blink = (ticks_ - caretSince_) % 1000 < 500;
	o.set("cx", Json(focus && blink ? std::floor((double)(caret - fv.scroll)) : -1.0));
	if (focus) caretRect_ = Rect{ r.x + kFieldPad + caret - fv.scroll, r.y, 1, r.h };
	return o;
}

void Gui::layoutTable(const View::Block& b, const Rect& r)
{
	bool titled = false;
	for (const auto& c : b.columns) titled = titled || !c.title.empty();
	const float headH = titled ? kTableRow : 1;
	TableView t;
	t.id = b.id;
	t.rect = r;
	t.body = Rect{ r.x, r.y + headH, r.w, r.h - headH };
	t.content = kTableRow * (float)b.rows;
	t.rows = b.rows;
	t.selectable = b.selected != View::kNotSelectable;
	TableState& st = tableStates_[b.id];
	if (b.rows < st.rows) st.scroll = 0;   // 中身が入れ替わった
	st.rows = b.rows;
	const float max = std::max(0.0f, t.content - t.body.h);
	st.scroll = std::clamp(st.scroll, 0.0f, max);

	// 列の幅
	auto rigid = [](const Column& c) { return c.title.empty() && c.width > 0; };   // × など、縮めると読めないもの
	float fixed = 0, weight = 0, room = r.w - kScrollW;
	for (const auto& c : b.columns) {
		if (rigid(c)) room -= c.width;
		else fixed += c.width;
		if (c.width <= 0) weight += c.weight;
	}
	// 狭い窓では、幅の決まった列も縮めて、残りの列 (ファイル名など) が潰れないようにする
	const float keep = std::min(kColumnMin * weight, room / 2);
	const float shrink = weight > 0 && fixed > room - keep ? (room - keep) / fixed : 1;
	const float rest = std::max(0.0f, room - fixed * shrink);
	std::vector<Rect> cols;
	float x = 0;
	for (const auto& c : b.columns) {
		const float w = c.width > 0 ? std::floor(rigid(c) ? c.width : c.width * shrink) : std::floor(rest * c.weight / weight);
		cols.push_back(Rect{ x + kCellPad, 0, std::max(0.0f, w - kCellPad * 2), kTableRow });
		x += w;
	}

	auto cellJson = [&](size_t i, const std::string& text, Tone tone, bool bold, float w) {
		Json c = Json::object();
		c.set("x", Json((double)cols[i].x));
		c.set("w", Json((double)cols[i].w));
		c.set("t", Json(fit(validUtf8(text), w, bold, b.columns[i].path)));
		c.set("c", Json(toneName(tone)));
		c.set("r", Json(b.columns[i].right));
		c.set("b", Json(bold));
		return c;
	};
	Json o = item("table", r);
	o.set("id", Json(b.id));
	o.set("headH", Json((double)headH));
	Json head = Json::array();
	if (titled)
		for (size_t i = 0; i < cols.size(); ++i) head.push(cellJson(i, b.columns[i].title, Tone::Normal, true, cols[i].w));
	o.set("head", std::move(head));

	// 見えている行だけを送る。並びは «行番号 % 枠の数» にして、送っても残る行は同じ枠のまま動かす
	// (UI は枠ごとに前と比べるので、文字を作り直すのが新しく出た行だけで済む)
	const int slots = (int)std::ceil(t.body.h / kTableRow) + 1;
	std::vector<Json> rows;
	const int first = (int)(st.scroll / kTableRow);
	const int last = std::min(b.rows, first + slots);
	std::vector<int> order;
	for (int n = first; n < last; ++n) order.push_back(n);
	if (last - first == slots) std::sort(order.begin(), order.end(), [&](int p, int q) { return p % slots < q % slots; });
	for (const int n : order) {
		const float y = std::floor(kTableRow * (float)n - st.scroll);
		Json row = Json::object();
		row.set("n", Json(n));
		row.set("y", Json((double)y));
		row.set("sel", Json(n == b.selected));
		Json cells = Json::array();
		for (size_t i = 0; i < cols.size(); ++i) {
			const Cell c = b.cell(n, (int)i);
			const auto& col = b.columns[i];
			const bool press = (col.action || !col.choices.empty()) && !c.text.empty();
			Json cj = cellJson(i, c.text, c.tone, c.tone == Tone::Ok || c.tone == Tone::Bad || c.tone == Tone::Warn,
			                   cols[i].w - (col.choices.empty() ? 0 : 20));
			if (press) {
				Target tg;
				tg.kind = Target::Cell;
				tg.id = b.id + "#" + std::to_string(n) + "#" + std::to_string(i);
				tg.owner = b.id;
				tg.row = n;
				tg.index = (int)i;
				tg.options = col.choices;
				for (size_t k = 0; k < col.choices.size(); ++k)
					if (col.choices[k] == c.text) tg.current = (int)k;
				tg.enabled = b.enabled;
				tg.rect = Rect{ r.x + cols[i].x, t.body.y + y, cols[i].w, kTableRow };
				// 上下に切れている行は、キーボードの対象にしない
				tg.tabStop = y >= 0 && y + kTableRow <= t.body.h;
				cj.set("id", Json(tg.id));
				cj.set("sel", Json(!col.choices.empty()));
				cj.set("foc", Json(focusRing_ && focus_ == tg.id));
				targets_.push_back(std::move(tg));
			}
			cells.push(std::move(cj));
		}
		row.set("cells", std::move(cells));
		rows.push_back(std::move(row));
	}
	Json arr = Json::array();
	for (auto& row : rows) arr.push(std::move(row));
	o.set("rows", std::move(arr));

	float by = 0, bh = 0;
	if (max > 0) {
		const float track = t.body.h - 4;
		bh = std::max(24.0f, std::floor(track * t.body.h / t.content));
		by = 2 + std::floor((track - bh) * st.scroll / max);
		t.bar = Rect{ r.x + r.w - kScrollW, t.body.y + by, kScrollW, bh };
	}
	o.set("barY", Json((double)by));
	o.set("barH", Json((double)bh));
	items_.push(std::move(o));
	tables_.push_back(std::move(t));
}

void Gui::layoutCanvas(const View::Block& b, const Rect& r)
{
	canvases_.push_back({ b.id, r });
	draws_.push_back({ r, {} });
	Recorder rec(draws_.back(), measure_, dark_);
	screen_.paint(b.id, rec);
	Json o = item("canvas", r);
	o.set("texts", std::move(rec.texts));
	items_.push(std::move(o));
}

const Gui::CanvasView* Gui::canvasAt(float x, float y) const
{
	if (y < top_ || pageBar_.has(x, y)) return nullptr;
	for (const auto& c : canvases_)
		if (c.rect.has(x, y)) return &c;
	return nullptr;
}

Cursor Gui::cursor(float x, float y)
{
	const CanvasView* c = popupOpen() ? nullptr : canvasAt(x, y);
	return c ? screen_.cursor(c->id, { Pointer::Move, x - c->rect.x, y - c->rect.y, c->rect.w, c->rect.h, 1 }) : Cursor::Arrow;
}

/// 開いている選択の一覧。親の枠で切れないように、いつも最後 (最前面) に置く
void Gui::layoutPopup()
{
	if (popup_.owner.empty()) return;
	const Target* t = find(popup_.owner);
	if (!t || !t->enabled || t->options.empty()) { closePopup(); return; }
	const int n = (int)t->options.size();
	float w = t->rect.w;
	for (const auto& s : t->options) w = std::max(w, std::ceil(measure_.width(s)) + 28);
	const float h = kOptionH * (float)n + 8;
	const float below = t->rect.y + t->rect.h + 2;
	float y = below + h <= height_ ? below : t->rect.y - h - 2;
	y = std::clamp(y, 0.0f, std::max(0.0f, height_ - h));
	popup_.rect = Rect{ std::clamp(t->rect.x, 0.0f, std::max(0.0f, width_ - w)), y, w, h };
	Json o = item("popup", popup_.rect);
	Json opts = Json::array();
	for (int i = 0; i < n; ++i) {
		Json p = Json::object();
		p.set("id", Json(kOption + std::to_string(i)));
		p.set("t", Json(t->options[(size_t)i]));
		p.set("val", Json(i == popup_.at));
		opts.push(std::move(p));
	}
	o.set("opts", std::move(opts));
	items_.push(std::move(o));
}

/// 幅に入らない文字列を «…» で縮める (front なら前を、そうでなければ後ろを)
std::string Gui::fit(const std::string& s, float w, bool bold, bool front)
{
	std::string one = s;
	std::replace(one.begin(), one.end(), '\n', ' ');
	if (measure_.width(one, bold) <= w) return one;
	std::vector<size_t> cuts;   // 文字の境目
	for (size_t i = 0; i <= one.size(); ++i)
		if (i == one.size() || ((unsigned char)one[i] & 0xC0) != 0x80) cuts.push_back(i);
	const size_t count = cuts.size() - 1;
	auto keep = [&](size_t n) { return front ? "…" + one.substr(cuts[count - n]) : one.substr(0, cuts[n]) + "…"; };
	size_t lo = 0, hi = count;   // lo 文字なら入る
	while (lo + 1 < hi) {
		const size_t mid = (lo + hi) / 2;
		if (measure_.width(keep(mid), bold) <= w) lo = mid;
		else hi = mid;
	}
	return keep(lo);
}

//---------------------------------------------------------------------------
// 入力
//---------------------------------------------------------------------------
const Gui::Target* Gui::find(const std::string& id) const
{
	for (const auto& t : targets_)
		if (t.id == id) return &t;
	return nullptr;
}

TextField* Gui::focusedField()
{
	const Target* t = find(focus_);
	return t && t->enabled ? t->field : nullptr;
}

bool Gui::focusField(const std::string& id)
{
	const Target* t = find(id);
	if (!t || !t->field || !t->enabled) return false;
	focus_ = id;
	preedit_.clear();
	caretSince_ = ticks_;
	return true;
}

bool Gui::press(const std::string& id)
{
	if (id.rfind(kOption, 0) == 0) {
		choose(std::atoi(id.c_str() + kOption.size()));
		return true;
	}
	const Target* f = find(id);
	if (!f || f->field || !f->enabled) return false;
	const Target t = *f;   // 呼んだ先で画面が変わるので写しておく
	switch (t.kind) {
	case Target::Check:
		*t.flag = !*t.flag;
		screen_.changed(t.id);
		break;
	case Target::Tab:
		if (*t.choice == t.index) return true;
		*t.choice = t.index;
		pageScroll_ = 0;
		screen_.changed(t.owner);
		break;
	case Target::Select:
	case Target::Cell:
		if (t.kind == Target::Cell && t.options.empty()) {
			screen_.cell(t.owner, t.row, t.index, -1);
			break;
		}
		if (popup_.owner == t.id) { closePopup(); break; }
		popup_.owner = t.id;
		popup_.at = t.kind == Target::Select ? *t.choice : t.current;
		break;
	default: screen_.press(t.id); break;
	}
	refresh();
	return true;
}

/// 開いている一覧から選ぶ
void Gui::choose(int n)
{
	const Target* f = find(popup_.owner);
	closePopup();
	if (!f || !f->enabled || n < 0 || n >= (int)f->options.size()) return;
	const Target t = *f;
	if (t.kind == Target::Select) {
		if (*t.choice == n) return;
		*t.choice = n;
		screen_.changed(t.id);
	} else {
		screen_.cell(t.owner, t.row, t.index, n);
	}
	refresh();
}

bool Gui::select(const std::string& id, const std::string& option)
{
	const Target* t = find(id);
	if (!t || !t->enabled) return false;
	const auto it = std::find(t->options.begin(), t->options.end(), option);
	if (it == t->options.end()) return false;
	popup_.owner = id;
	choose((int)(it - t->options.begin()));
	return true;
}

/// 欄の中の x (論理 px) に一番近い文字の境目
size_t Gui::fieldPos(const Target& t, float x)
{
	const TextField& f = *t.field;
	const float want = x - t.rect.x - kFieldPad + fields_[t.id].scroll;
	float prev = 0;
	for (size_t p = 0; p < f.text().size();) {
		const size_t n = f.next(p);
		const float w = measure_.width(f.text().substr(0, n));
		if (want < (prev + w) / 2) return p;
		prev = w;
		p = n;
	}
	return f.text().size();
}

void Gui::pointerDown(float x, float y, int clicks, bool shift)
{
	focusRing_ = false;
	dragText_ = dragPage_ = false;
	dragTable_.clear();
	preedit_.clear();
	blocked_ = false;
	pointerX_ = x;
	pointerY_ = y;
	if (!popup_.owner.empty()) {
		if (popup_.rect.has(x, y)) return;   // 選ぶのは UI からの press
		closePopup();
		blocked_ = true;                     // 閉じるだけ。下のボタンは押さない
		return;
	}
	if (y < top_) { focus_.clear(); return; }   // 送った中身が帯の下に隠れている
	if (pageBar_.has(x, y)) {
		dragPage_ = true;
		dragOffset_ = y - pageBar_.y;
		return;
	}
	for (const auto& t : tables_) {
		if (t.rect.has(x, y)) activeTable_ = t.id;
		if (t.bar.has(x, y)) {
			dragTable_ = t.id;
			dragOffset_ = y - t.bar.y;
			return;
		}
		if (!t.selectable || !t.body.has(x, y)) continue;
		const int n = (int)((y - t.body.y + tableStates_[t.id].scroll) / kTableRow);
		if (n >= t.rows) continue;
		focus_.clear();
		const std::string id = t.id;   // 呼んだ先で画面が変わるので写しておく
		screen_.row(id, n, clicks);
		refresh();
		return;
	}
	if (const CanvasView* f = canvasAt(x, y)) {
		const CanvasView c = *f;
		focus_.clear();
		dragCanvas_ = c.id;
		screen_.pointer(c.id, { Pointer::Down, x - c.rect.x, y - c.rect.y, c.rect.w, c.rect.h, clicks });
		refresh();
		return;
	}
	for (const auto& t : targets_) {
		if (!t.field || !t.enabled || !t.rect.has(x, y)) continue;
		const bool same = focus_ == t.id;
		focus_ = t.id;
		caretSince_ = ticks_;
		if (clicks >= 2) t.field->selectAll();
		else {
			t.field->moveTo(fieldPos(t, x), shift && same);
			dragText_ = true;
		}
		return;
	}
	focus_.clear();
}

void Gui::pointerMove(float x, float y)
{
	if (dragPage_) {
		const float track = height_ - top_ - 4 - pageBar_.h;
		if (track > 0) scrollPage((y - dragOffset_ - top_ - 2) / track * pageMax_);
	} else if (!dragTable_.empty()) {
		const TableView* t = table(dragTable_);
		const float track = t ? t->body.h - 4 - t->bar.h : 0;
		if (track > 0) scrollTable(*t, (y - dragOffset_ - t->body.y - 2) / track * (t->content - t->body.h));
	} else if (!dragCanvas_.empty()) {
		pointerX_ = x;
		pointerY_ = y;
		sendCanvas(Pointer::Move);
	} else if (dragText_) {
		const Target* t = find(focus_);
		if (t && t->field) t->field->moveTo(fieldPos(*t, x), true);
	}
}

void Gui::pointerUp()
{
	dragText_ = dragPage_ = false;
	dragTable_.clear();
	if (dragCanvas_.empty()) return;
	sendCanvas(Pointer::Up);
	dragCanvas_.clear();
	refresh();
}

/// 掴んでいる領域へ、最後の位置で操作を伝える
void Gui::sendCanvas(Pointer::Kind kind)
{
	for (const auto& c : canvases_) {
		if (c.id != dragCanvas_) continue;
		screen_.pointer(c.id, { kind, pointerX_ - c.rect.x, pointerY_ - c.rect.y, c.rect.w, c.rect.h, 1 });
		return;
	}
}

const Gui::TableView* Gui::table(const std::string& id) const
{
	for (const auto& t : tables_)
		if (t.id == id) return &t;
	return nullptr;
}

/// 送れたら true
bool Gui::scrollTable(const TableView& t, float to)
{
	float& s = tableStates_[t.id].scroll;
	const float before = s;
	s = std::clamp(to, 0.0f, std::max(0.0f, t.content - t.body.h));
	return s != before;
}

void Gui::scrollPage(float to) { pageScroll_ = std::clamp(to, 0.0f, pageMax_); }

void Gui::wheel(float x, float y, float dy, bool ctrl)
{
	if (!popup_.owner.empty()) { closePopup(); return; }
	if (const CanvasView* c = canvasAt(x, y))
		if (screen_.wheel(std::string(c->id), x - c->rect.x, dy / kWheelStep, ctrl)) return;
	for (const auto& t : tables_) {
		if (!t.rect.has(x, y)) continue;
		activeTable_ = t.id;
		if (scrollTable(t, tableStates_[t.id].scroll + dy)) return;
	}
	scrollPage(pageScroll_ + dy);
}

void Gui::moveFocus(bool back)
{
	std::vector<const Target*> list;
	for (const auto& t : targets_)
		if (t.enabled && t.tabStop) list.push_back(&t);
	if (list.empty()) return;
	const size_t n = list.size();
	size_t at = back ? n - 1 : 0;
	for (size_t i = 0; i < n; ++i)
		if (list[i]->id == focus_) at = (i + (back ? n - 1 : 1)) % n;
	const Target& t = *list[at];
	focus_ = t.id;
	focusRing_ = true;
	preedit_.clear();
	caretSince_ = ticks_;
	if (t.field) t.field->selectAll();
	showTarget(t);
}

/// 見えていなければページを送る。送ったら true
bool Gui::showTarget(const Target& t)
{
	const float before = pageScroll_;
	if (t.rect.y < top_ + kMargin) scrollPage(pageScroll_ + t.rect.y - top_ - kMargin);
	else if (t.rect.y + t.rect.h > height_ - kMargin) scrollPage(pageScroll_ + t.rect.y + t.rect.h - height_ + kMargin);
	return pageScroll_ != before;
}

void Gui::key(Key k, bool shift)
{
	if (!popup_.owner.empty()) {
		const Target* t = find(popup_.owner);
		const int n = t ? (int)t->options.size() : 0;
		switch (k) {
		case Key::Up:    popup_.at = std::max(0, popup_.at - 1); return;
		case Key::Down:  popup_.at = std::min(n - 1, popup_.at + 1); return;
		case Key::Home:  popup_.at = 0; return;
		case Key::End:   popup_.at = n - 1; return;
		case Key::Enter:
		case Key::Space: choose(popup_.at); return;
		case Key::Tab:   closePopup(); break;
		default:         closePopup(); return;
		}
	}
	if (k == Key::Tab) { moveFocus(shift); return; }
	if (TextField* f = focusedField()) {
		caretSince_ = ticks_;
		switch (k) {
		case Key::Left:      f->move(-1, shift); return;
		case Key::Right:     f->move(1, shift); return;
		case Key::Home:      f->home(shift); return;
		case Key::End:       f->end(shift); return;
		case Key::Backspace: f->backspace(); return;
		case Key::Delete:    f->del(); return;
		case Key::Enter:
			screen_.submit(std::string(focus_));
			refresh();
			return;
		case Key::Escape:    focus_.clear(); return;
		case Key::Space:     return;   // 文字として届く
		default: break;                // 上下と PageUp / PageDown は表へ
		}
	} else if (k == Key::Enter || k == Key::Space) {
		if (focusRing_) press(std::string(focus_));
		return;
	}
	// 最後に触った表、無ければ最初の表。表が無ければページを送る
	const TableView* t = table(activeTable_);
	if (!t && !tables_.empty()) t = &tables_.front();
	const bool page = !t || t->content <= t->body.h;
	const float at = page ? pageScroll_ : tableStates_[t->id].scroll;
	const float step = page ? 60 : kTableRow;
	const float screenful = (page ? height_ - top_ : t->body.h) - step;
	float to = at;
	switch (k) {
	case Key::Up:       to = at - step; break;
	case Key::Down:     to = at + step; break;
	case Key::PageUp:   to = at - screenful; break;
	case Key::PageDown: to = at + screenful; break;
	case Key::Home:     to = 0; break;
	case Key::End:      to = 1e9f; break;
	default: return;
	}
	if (page) scrollPage(to);
	else scrollTable(*t, to);
}

} // namespace krt::gui
