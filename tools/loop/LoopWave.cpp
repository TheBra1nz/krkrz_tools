// 波形の表示と操作
//
// 上から、目盛り・ラベルの札・波形 (チャンネルごと)・リンクの矢印。
// リンクは重ならないように段を分ける (From = 実線と四角、To = 点線と矢印)
#include <algorithm>
#include <cmath>

#include "LoopScreen.h"

namespace lp = krt::loop;
using krt::gui::Cursor;
using krt::gui::Ink;
using krt::gui::Painter;
using krt::gui::Pointer;

namespace {

constexpr float kRulerH = 20, kLabelH = 22, kTierH = 16;
constexpr double kMinSpp = 1.0 / 64;
constexpr float kEndGrab = 6, kLabelGrab = 7;

/// 縦の線を画素の並びに揃えて引く
void vline(Painter& p, float x, float y0, float y1, Ink ink, float w = 1, float alpha = 1)
{
	p.rect(std::floor(x), y0, w, y1 - y0, ink, alpha);
}

void dashed(Painter& p, float x, float y0, float y1, Ink ink, float on, float off, float alpha = 1)
{
	for (float y = y0; y < y1; y += on + off) vline(p, x, y, std::min(y + on, y1), ink, 1, alpha);
}

double niceStep(double seconds)
{
	for (const double s : { 0.0001, 0.0002, 0.0005, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0,
	                        30.0, 60.0, 120.0, 300.0 })
		if (s >= seconds) return s;
	return 600;
}

} // namespace

//---------------------------------------------------------------------------
// 表示範囲
//---------------------------------------------------------------------------
int64_t LoopScreen::sampleAt(float x) const
{
	return std::clamp<int64_t>(std::llround(start_ + (double)x * spp_), 0, frames());
}

void LoopScreen::clampView()
{
	const double w = std::max(1.0f, waveW_), max = std::max((double)frames() / w, kMinSpp);
	spp_ = std::clamp(spp_, kMinSpp, max);
	whole_ = spp_ >= max * 0.9999;
	start_ = std::clamp(start_, 0.0, std::max(0.0, (double)frames() - w * spp_));
}

void LoopScreen::zoomAt(double factor, float x)
{
	const double at = start_ + x * spp_;
	spp_ *= factor;
	clampView();
	start_ = at - x * spp_;
	clampView();
}

void LoopScreen::zoomAll()
{
	start_ = 0;
	spp_ = 1e12;
	clampView();
}

void LoopScreen::reveal(int64_t pos)
{
	const double w = waveW_ * spp_;
	if ((double)pos < start_ || (double)pos > start_ + w) setViewStart((double)pos - w / 2);
}

bool LoopScreen::range(int64_t& a, int64_t& b) const
{
	if (rangeA_ < 0 || rangeB_ < 0 || rangeA_ == rangeB_) return false;
	a = std::min(rangeA_, rangeB_);
	b = std::max(rangeA_, rangeB_);
	return true;
}

/// 近くのゼロクロス (全チャンネルの和で見る)。無ければ pos
int64_t LoopScreen::snapZero(int64_t pos) const
{
	if (!snap_) return pos;
	const int64_t reach = std::clamp<int64_t>(std::llround(spp_ * 8), 1, 4096);
	const auto mono = [this](int64_t i) {
		double v = 0;
		for (int c = 0; c < audio_->pcm.channels; ++c) v += audio_->at(i, c);
		return v;
	};
	for (int64_t d = 0; d <= reach; ++d) {
		for (const int64_t p : { pos - d, pos + d }) {
			if (p <= 0 || p >= frames()) continue;
			const double a = mono(p - 1), b = mono(p);
			if ((a <= 0 && b > 0) || (a >= 0 && b < 0) || b == 0) return p;
		}
	}
	return pos;
}

LoopScreen::Layout LoopScreen::layout(float h) const
{
	Layout l;
	std::vector<size_t> order(sli_.links.size());
	for (size_t i = 0; i < order.size(); ++i) order[i] = i;
	const auto ends = [this](size_t i) { return std::minmax(sli_.links[i].from, sli_.links[i].to); };
	std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
		const std::pair<int64_t, int64_t> x = ends(a), y = ends(b);
		return x < y;
	});
	std::vector<int64_t> tail;
	l.tier.assign(order.size(), 0);
	for (const size_t i : order) {
		const std::pair<int64_t, int64_t> e = ends(i);
		size_t t = 0;
		while (t < tail.size() && tail[t] >= e.first) ++t;
		if (t == tail.size()) tail.push_back(0);
		tail[t] = e.second;
		l.tier[i] = (int)t;
	}
	l.waveTop = kRulerH + kLabelH;
	l.waveH = std::max(40.0f, h - l.waveTop - (float)std::max<size_t>(tail.size(), 2) * kTierH - 8);
	l.linkTop = l.waveTop + l.waveH;
	return l;
}

//---------------------------------------------------------------------------
// 描画
//---------------------------------------------------------------------------
void LoopScreen::paint(const std::string& id, Painter& p)
{
	if (id == "wave") {
		if (waveW_ != p.width()) {
			waveW_ = p.width();
			if (whole_) zoomAll();
			else clampView();
		}
		paintWave(p);
	} else {
		paintOverview(p);
	}
}

void LoopScreen::paintLane(Painter& p, int ch, float top, float h)
{
	const LoopAudio& a = *audio_;
	const float mid = top + h / 2, amp = h / 2 - 2, w = p.width();
	const int64_t n = frames();
	if (spp_ < 1.5) {   // 1 サンプルずつの折れ線
		const int64_t s0 = std::max<int64_t>(0, (int64_t)start_ - 1), s1 = std::min<int64_t>(n - 1, (int64_t)std::ceil(start_ + w * spp_) + 1);
		for (int64_t s = s0; s <= s1; ++s) {
			const float x = xOf(s), y = mid - a.at(s, ch) * amp;
			if (s < s1) p.line(x, y, xOf(s + 1), mid - a.at(s + 1, ch) * amp, Ink::Accent);
			if (spp_ < 0.25) p.rect(x - 1.5f, y - 1.5f, 3, 3, Ink::Accent);
		}
		return;
	}
	const auto& peaks = a.peaks[(size_t)ch];
	for (float x = 0; x < w; ++x) {
		const double s = start_ + x * spp_, e = s + spp_;
		float lo = 1e9f, hi = -1e9f;
		if (spp_ >= LoopAudio::kBlock) {
			const size_t end = std::min(peaks.size(), (size_t)std::ceil(e / LoopAudio::kBlock));
			for (size_t k = (size_t)(s / LoopAudio::kBlock); k < end; ++k) {
				lo = std::min(lo, peaks[k].first);
				hi = std::max(hi, peaks[k].second);
			}
		} else {
			for (int64_t k = (int64_t)s, end = std::min<int64_t>(n, (int64_t)std::ceil(e)); k < end; ++k) {
				lo = std::min(lo, a.at(k, ch));
				hi = std::max(hi, a.at(k, ch));
			}
		}
		if (hi < lo) continue;
		p.rect(x, mid - hi * amp, 1, (hi - lo) * amp + 1, Ink::Accent);
	}
}

void LoopScreen::paintWave(Painter& p)
{
	const float w = p.width(), h = p.height();
	p.rect(0, 0, w, h, Ink::Panel);
	if (!has()) {
		const std::string s = "«開く…» で音声ファイルを選ぶか、ここへ落としてください (WAV / Ogg Vorbis / Ogg Opus)";
		p.text((w - p.textWidth(s)) / 2, h / 2 - 8, s, Ink::Muted);
		return;
	}
	const Layout l = layout(h);
	int64_t a, b;
	if (range(a, b)) p.rect(xOf(a), l.waveTop, xOf(b) - xOf(a), l.waveH, Ink::Accent, 0.2f);

	// 目盛り
	const double step = niceStep(90 * spp_ / rate()), t0 = std::floor(start_ / rate() / step);
	for (int i = 0; ; ++i) {
		const int64_t s = std::llround((t0 + i) * step * rate());
		if ((double)s >= start_ + w * spp_) break;
		const float x = xOf(s);
		vline(p, x, kRulerH - 6, kRulerH, Ink::Line);
		if (x >= 0) p.text(x + 3, 1, time(s, step < 0.001 ? 5 : 3), Ink::Muted);
	}
	for (const float y : { kRulerH, l.waveTop, l.linkTop }) p.rect(0, y, w, 1, Ink::Line);

	// 波形
	const int channels = audio_->pcm.channels;
	const float lane = l.waveH / (float)channels;
	for (int c = 0; c < channels; ++c) {
		const float top = l.waveTop + (float)c * lane;
		p.rect(0, std::floor(top + lane / 2), w, 1, Ink::Line);
		paintLane(p, c, top, lane);
		if (c) p.rect(0, std::floor(top), w, 1, Ink::Line);
	}
	if (const float xe = xOf(frames()); xe < w) p.rect(xe, kRulerH, w - xe, h - kRulerH, Ink::Line, 0.5f);

	// ラベル
	for (size_t i = 0; i < sli_.labels.size(); ++i) {
		const auto& lb = sli_.labels[i];
		const float x = xOf(lb.position);
		if (x < -400 || x > w + 6) continue;
		const bool sel = sel_.kind == Kind::Label && sel_.index == i;
		const Ink ink = sel ? Ink::Accent : !lb.name.empty() && lb.name[0] == ':' ? Ink::Warn : Ink::Text;
		dashed(p, x, l.waveTop, l.linkTop, ink, 3, 3);
		p.triangle(x - 5, kRulerH + 4, x + 5, kRulerH + 4, x, kRulerH + 12, ink);
		p.text(x + 7, kRulerH + 3, lb.name.empty() ? "(名前なし)" : lb.name, ink);
	}

	// リンク
	static const char* const symbols[] = { "", "=", "≠", ">", "≥", "<", "≤" };
	for (size_t i = 0; i < sli_.links.size(); ++i) {
		const auto& k = sli_.links[i];
		const bool sel = sel_.kind == Kind::Link && sel_.index == i, cond = k.condition != lp::Condition::None;
		const Ink ink = sel ? Ink::Accent : cond ? Ink::Warn : Ink::Ok;
		const float y = l.linkTop + 10 + (float)l.tier[i] * kTierH, t = sel ? 2.0f : 1.0f;
		const float xf = xOf(k.from), xt = xOf(k.to), dir = xt >= xf ? 1.0f : -1.0f;
		// 画面のはるか外まで続く線は、見えるところだけにする
		const float x0 = std::max(std::min(xf, xt), -10.0f), x1 = std::min(std::max(xf, xt), w + 10);
		if (x1 < x0) continue;
		vline(p, xf, l.waveTop, y, ink, t, 0.7f);
		dashed(p, xt, l.waveTop, y, ink, 2, 3, 0.7f);
		p.rect(x0, std::floor(y), x1 - x0, t, ink);
		p.triangle(xt, y + t / 2, xt - dir * 8, y - 4, xt - dir * 8, y + 5, ink);
		p.rect(xf - 3, y - 3, 7, 7, ink);
		std::string tag = k.smooth ? "~" : "";
		if (cond) tag += "[" + std::to_string(k.condVar) + "]" + symbols[(int)k.condition] + std::to_string(k.refValue);
		if (!tag.empty()) p.text(std::max(x0, 0.0f) + 10, y - 1, tag, ink);
	}

	vline(p, xOf(caret_), kRulerH, l.linkTop, Ink::Text);
	if (playPos_ >= 0) vline(p, xOf(playPos_), 0, l.linkTop, Ink::Bad, 2);
}

void LoopScreen::paintOverview(Painter& p)
{
	const float w = p.width(), h = p.height();
	p.rect(0, 0, w, h, Ink::Panel);
	if (!has()) return;
	const size_t blocks = audio_->peaks[0].size();
	for (int x = 0; x < (int)w; ++x) {
		const size_t a = (size_t)((double)x * (double)blocks / w), b = std::min(blocks, std::max(a + 1, (size_t)((double)(x + 1) * (double)blocks / w)));
		float lo = 1e9f, hi = -1e9f;
		for (const auto& ch : audio_->peaks) {
			for (size_t k = a; k < b; ++k) {
				lo = std::min(lo, ch[k].first);
				hi = std::max(hi, ch[k].second);
			}
		}
		if (hi >= lo) p.rect((float)x, h / 2 - hi * (h / 2 - 2), 1, (hi - lo) * (h / 2 - 2) + 1, Ink::Muted);
	}
	const float sx = w / (float)frames();
	for (const auto& l : sli_.links) vline(p, (float)l.from * sx, 0, h, Ink::Ok);
	for (const auto& l : sli_.labels) vline(p, (float)l.position * sx, 0, 8, Ink::Warn, 2);
	const float vx = (float)start_ * sx, vw = std::max(2.0f, std::min(w - vx, (float)(waveW_ * spp_) * sx));
	p.rect(vx, 0, vw, h, Ink::Accent, 0.2f);
	vline(p, vx, 0, h, Ink::Accent);
	vline(p, vx + vw - 1, 0, h, Ink::Accent);
	if (playPos_ >= 0) vline(p, (float)playPos_ * sx, 0, h, Ink::Bad, 2);
}

//---------------------------------------------------------------------------
// 操作
//---------------------------------------------------------------------------
LoopScreen::Hit LoopScreen::hitTest(float x, float y, float h) const
{
	const Layout l = layout(h);
	Hit hit;
	if (y < kRulerH) { hit.where = Hit::Ruler; return hit; }
	if (y >= l.waveTop && y < l.linkTop) { hit.where = Hit::Wave; return hit; }
	float best = 1e9f;
	if (y < l.waveTop) {
		for (size_t i = 0; i < sli_.labels.size(); ++i) {
			const float d = std::abs(xOf(sli_.labels[i].position) - x);
			if (d > kLabelGrab || d >= best) continue;
			best = d;
			hit.where = Hit::Label;
			hit.index = i;
		}
		if (hit.where == Hit::Nothing) hit.where = Hit::Ruler;   // 札の無い所は目盛りと同じ
		return hit;
	}
	for (size_t i = 0; i < sli_.links.size(); ++i) {
		if (std::abs(y - (l.linkTop + 10 + (float)l.tier[i] * kTierH)) > kTierH / 2) continue;
		const float xf = xOf(sli_.links[i].from), xt = xOf(sli_.links[i].to);
		for (const int end : { 1, 2 }) {
			const float d = std::abs((end == 1 ? xf : xt) - x);
			if (d > kEndGrab || d >= best) continue;
			best = d;
			hit = { Hit::Link, i, end };
		}
		if (hit.where == Hit::Nothing && x >= std::min(xf, xt) && x <= std::max(xf, xt)) hit = { Hit::Link, i, 0 };
	}
	return hit;
}

Cursor LoopScreen::cursor(const std::string& id, const Pointer& p)
{
	if (!has()) return Cursor::Arrow;
	if (id == "overview") return Cursor::Hand;
	const Hit h = hitTest(p.x, p.y, p.h);
	switch (h.where) {
	case Hit::Label: return Cursor::Sideways;
	case Hit::Link:  return h.end ? Cursor::Sideways : Cursor::Hand;
	case Hit::Wave:
	case Hit::Ruler: return Cursor::Cross;
	default:         return Cursor::Arrow;
	}
}

void LoopScreen::pointer(const std::string& id, const Pointer& p)
{
	if (!has() || !idle()) { drag_ = Drag::None; return; }
	if (p.kind == Pointer::Down) {
		commitFields();
		if (id == "overview") drag_ = Drag::Overview;
	}
	if (drag_ == Drag::Overview) {
		setViewStart((double)p.x / p.w * (double)frames() - waveW_ * spp_ / 2);
		if (p.kind == Pointer::Up) drag_ = Drag::None;
		return;
	}
	if (p.kind == Pointer::Down) {
		const Hit h = hitTest(p.x, p.y, p.h);
		if (h.where == Hit::Link || h.where == Hit::Label) {
			select(h.where == Hit::Link ? Kind::Link : Kind::Label, h.index);
			if (p.clicks == 2) host().focus(h.where == Hit::Link ? "from" : "name");
			else if (h.where == Hit::Label || h.end) {
				drag_ = Drag::Item;
				dragHit_ = h;
				dragBefore_ = sli_;
				dragMoved_ = false;
			}
			return;
		}
		if (h.where == Hit::Nothing) return select(Kind::None, 0);
		caret_ = rangeA_ = rangeB_ = sampleAt(p.x);
		select(Kind::None, 0);
		if (p.clicks == 2 && h.where == Hit::Wave) return play(caret_);
		drag_ = Drag::Range;
		if (h.where == Hit::Ruler && playing_) play(caret_);
		return;
	}
	if (drag_ == Drag::None) return;
	if (p.kind == Pointer::Move) {
		// 端を越えたら少しずつ送る
		if (p.x < 0) setViewStart(start_ - spp_ * 10);
		if (p.x > p.w) setViewStart(start_ + spp_ * 10);
		const int64_t s = sampleAt(std::clamp(p.x, 0.0f, p.w));
		if (drag_ == Drag::Range) {
			caret_ = rangeB_ = s;
			return;
		}
		int64_t& at = dragHit_.where == Hit::Label ? sli_.labels[dragHit_.index].position
		            : dragHit_.end == 1 ? sli_.links[dragHit_.index].from : sli_.links[dragHit_.index].to;
		const int64_t pos = snapZero(s);
		if (at == pos) return;
		at = pos;
		dragMoved_ = true;
		loadFields();
		return;
	}
	if (drag_ == Drag::Range && std::abs(xOf(rangeB_) - xOf(rangeA_)) < 3) rangeA_ = rangeB_ = -1;
	if (drag_ == Drag::Item && dragMoved_) {
		std::swap(sli_, dragBefore_);
		beginEdit();
		std::swap(sli_, dragBefore_);
		endEdit();
	}
	drag_ = Drag::None;
}

bool LoopScreen::wheel(const std::string& id, float x, float steps, bool ctrl)
{
	if (!has() || id != "wave") return false;
	if (ctrl) zoomAt(std::pow(1.25, steps), x);
	else setViewStart(start_ + steps * waveW_ * spp_ * 0.15);
	return true;
}
