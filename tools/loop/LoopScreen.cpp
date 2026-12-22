#include "LoopScreen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

#include "krt/app/Text.h"

namespace fs = std::filesystem;
namespace au = krt::audio;
namespace lp = krt::loop;
using krt::gui::Cell;
using krt::gui::KeyPress;
using krt::gui::Tone;
using krt::gui::View;

namespace {

const char* const kSymbols[] = { "", "=", "≠", ">", "≥", "<", "≤" };
const int kWavBits[] = { 16, 24, 32 };
constexpr size_t kUndoMax = 200;

bool parseInt(const std::string& s, int64_t min, int64_t max, int64_t& out)
{
	double v = 0;
	if (!krt::parseNumber(s, v) || v != std::floor(v) || v < (double)min || v > (double)max) return false;
	out = (int64_t)v;
	return true;
}

std::string conditionText(const lp::Link& l)
{
	if (l.condition == lp::Condition::None) return "";
	return "[" + std::to_string(l.condVar) + "] " + kSymbols[(int)l.condition] + " " + std::to_string(l.refValue);
}

/// ラベル名の説明 (本体と同じ文法で見る)
std::string describe(const std::string& name)
{
	if (name.empty() || name[0] != ':') return "通常のラベル (再生中に通ると、本体の onLabel イベントが起きます)";
	lp::Expression e;
	if (!lp::parseExpression(name, e)) return "フラグの式として正しくありません (本体は何もしません)";
	const std::string f = "[" + std::to_string(e.flag) + "]";
	const std::string v = e.indirect ? "フラグ [" + std::to_string(e.value) + "] の値" : std::to_string(e.value);
	switch (e.op) {
	case lp::Expression::Set:       return "通るとフラグ " + f + " を " + v + " にします";
	case lp::Expression::Add:       return "通るとフラグ " + f + " に " + v + " を足します";
	case lp::Expression::Sub:       return "通るとフラグ " + f + " から " + v + " を引きます";
	case lp::Expression::Increment: return "通るとフラグ " + f + " を 1 増やします";
	default:                        return "通るとフラグ " + f + " を 1 減らします";
	}
}

} // namespace

std::string LoopScreen::time(int64_t samples, int digits) const
{
	const double t = (double)samples / rate();
	const int m = (int)(t / 60);
	char buf[48];
	std::snprintf(buf, sizeof(buf), "%d:%0*.*f", m, digits + 3, digits, t - m * 60);
	return buf;
}

std::string LoopScreen::place(int64_t samples) const { return time(samples) + " (" + std::to_string(samples) + ")"; }

//---------------------------------------------------------------------------
// 画面
//---------------------------------------------------------------------------
void LoopScreen::opened()
{
	sendOptions();
	if (!args_.empty()) open(args_[0]);
}

void LoopScreen::build(View& v)
{
	const bool ready = has() && idle();
	v.title(std::string(modified_ ? "* " : "") + "ループチューナ" +
	        (has() ? " - " + krt::fromPath(krt::toPath(audio_->file).filename()) : ""));
	if (ask_ != Ask::None) {
		v.beginRow();
		v.label("保存していない変更があります。", Tone::Warn);
		v.button("askSave", "保存して続ける", idle(), true);
		v.button("askDiscard", "保存せずに続ける", idle());
		v.button("askCancel", "やめる");
		v.endRow();
	}
	v.beginRow();
	v.caption("音声");
	v.field("file", file_, idle(), 0, "WAV / Ogg Vorbis / Ogg Opus");
	v.button("browse", "開く…", idle());
	v.button("save", modified_ ? "保存 *" : "保存", ready, modified_);
	v.button("undo", "元に戻す", ready && !undo_.empty());
	v.button("redo", "やり直し", ready && !redo_.empty());
	v.endRow();
	v.beginRow();
	v.caption("再生");
	v.button("play", playing_ ? "停止" : "再生", has(), true);
	v.button("playTop", "先頭から", has());
	v.button("preview", "リンク試聴", sel_.kind == Kind::Link);
	v.check("looping", "末尾で先頭へ", looping_);
	v.check("ignoreLinks", "リンク無視", ignoreLinks_);
	v.check("follow", "追従", follow_);
	v.check("snap", "ゼロクロスに吸着", snap_);
	v.button("zoomIn", "拡大", has());
	v.button("zoomOut", "縮小", has());
	v.button("zoomAll", "全体", has());
	v.endRow();

	v.canvas("wave", 0, 220);
	v.canvas("overview", 40);

	std::string s = " ";
	if (has()) {
		int64_t a, b;
		char zoom[64];
		if (spp_ >= 1) std::snprintf(zoom, sizeof(zoom), "1px = %.*f サンプル", spp_ < 10 ? 1 : 0, spp_);
		else std::snprintf(zoom, sizeof(zoom), "1 サンプル = %.1fpx", 1 / spp_);
		s = "キャレット " + place(caret_);
		if (range(a, b)) s += "    選択 " + std::to_string(a) + "〜" + std::to_string(b) + " (" + std::to_string(b - a) + " サンプル)";
		if (playPos_ >= 0) s += "    再生位置 " + place(playPos_);
		s += std::string("    ") + zoom;
	}
	v.text(s);
	jobStatus(v, done_, status_, tone_);

	v.tabs("page", { "リンク " + std::to_string(sli_.links.size()), "ラベル " + std::to_string(sli_.labels.size()), "フラグ", "WAV 書き出し" }, page_);
	if (page_ == Links) {
		const bool on = ready && sel_.kind == Kind::Link;
		v.beginRow();
		v.button("addLink", "追加", ready);
		v.button("remove", "削除", on);
		v.unit("From");
		v.field("from", from_, on, 96);
		v.unit("To");
		v.field("to", to_, on, 96);
		v.check("smooth", "Smooth", smooth_, on);
		v.unit("条件");
		v.select("condition", { "なし", "= 等しい", "≠ 等しくない", "> より大きい", "≥ 以上", "< より小さい", "≤ 以下" }, condition_, on);
		v.unit("フラグ番号");
		v.field("condVar", condVar_, on && condition_ > 0, 44);
		v.unit("値");
		v.field("refValue", refValue_, on && condition_ > 0, 60);
		v.endRow();
		const auto order = std::make_shared<std::vector<size_t>>(linkOrder());
		const auto it = sel_.kind == Kind::Link ? std::find(order->begin(), order->end(), sel_.index) : order->end();
		v.table("links", { { "From (飛ぶ位置)", 220 }, { "To (飛び先)", 220 }, { "つなぎ", 90 }, { "条件 (フラグ)" } }, (int)order->size(),
		        [this, order](int row, int col) -> Cell {
			const auto& l = sli_.links[(*order)[(size_t)row]];
			if (col == 0) return { place(l.from) };
			if (col == 1) return { place(l.to) };
			if (col == 2) return { l.smooth ? "Smooth" : "" };
			return { conditionText(l), Tone::Warn };
		}, 156, it == order->end() ? -1 : (int)(it - order->begin()));
	} else if (page_ == Labels) {
		const bool on = ready && sel_.kind == Kind::Label;
		v.beginRow();
		v.button("addLabel", "追加", ready);
		v.button("remove", "削除", on);
		v.unit("位置");
		v.field("position", position_, on, 96);
		v.unit("名前");
		v.field("name", name_, on, 0, ":[0]=1  :[0]+=1  :[0]++  :[1]=[0] でフラグを変えられます");
		v.endRow();
		const auto order = std::make_shared<std::vector<size_t>>(labelOrder());
		const auto it = sel_.kind == Kind::Label ? std::find(order->begin(), order->end(), sel_.index) : order->end();
		v.table("labels", { { "位置", 220 }, { "名前" }, { "働き", 0, false, 2 } }, (int)order->size(),
		        [this, order](int row, int col) -> Cell {
			const auto& l = sli_.labels[(*order)[(size_t)row]];
			if (col == 0) return { place(l.position) };
			if (col == 1) return { l.name.empty() ? "(名前なし)" : l.name };
			return { describe(l.name), Tone::Muted };
		}, 156, it == order->end() ? -1 : (int)(it - order->begin()));
	} else if (page_ == Flags) {
		v.text("リンクの条件とラベルの式で使う値です。再生中の変化もここに出ます。0〜9999 で、書き換えるとすぐに効きます。");
		for (int r = 0; r < 2; ++r) {
			v.beginRow();
			for (int i = r * 8; i < r * 8 + 8; ++i) {
				v.unit((i < 10 ? "[ " : "[") + std::to_string(i) + "]");
				v.field("flag" + std::to_string(i), flagFields_[i], true, 60);
			}
			v.endRow();
		}
		v.beginRow();
		v.button("resetFlags", "すべて 0 に戻す");
		v.endRow();
	} else {
		int64_t a, b;
		v.beginRow();
		v.caption("内容");
		v.select("exportMode", { range(a, b) ? "選択範囲をそのまま" : "全体をそのまま", "リンクをたどって再生した音 (ループを展開)" }, exportMode_, ready);
		if (exportMode_ == 1) {
			v.unit("開始位置");
			v.select("exportFrom", { "キャレット", "先頭" }, exportFrom_, ready);
			v.unit("長さ");
			v.field("seconds", seconds_, ready, 70);
			v.unit("秒");
			v.check("exportLooping", "末尾で先頭へ", exportLooping_, ready);
		}
		v.endRow();
		v.beginRow();
		v.caption("出力先");
		v.field("out", outFile_, ready);
		v.button("browseOut", "参照…", ready);
		v.select("bits", { "16bit", "24bit", "32bit float" }, exportBits_, ready);
		v.check("overwrite", "上書き", overwrite_, ready);
		v.button("export", "書き出す", ready, true);
		v.button("cancel", "中断", !idle() && !host().jobs().canceling());
		v.endRow();
		v.text("«ループを展開» は、いまのフラグの値から再生したときと同じ規則でリンクをたどった音を書き出します。");
	}
}

void LoopScreen::press(const std::string& id)
{
	if (id == "askCancel") { ask_ = Ask::None; return; }
	if (id == "askDiscard") return answer(true);
	if (id == "cancel") return host().jobs().cancel();
	const bool ok = commitFields();
	if (id == "askSave") { if (ok && save()) answer(true); }
	else if (id == "browse") host().pickFile("file", has() ? audio_->file : file_.text());
	else if (id == "save") { if (ok) save(); }
	else if (id == "undo") undo(false);
	else if (id == "redo") undo(true);
	else if (id == "play") togglePlay();
	else if (id == "playTop") play(0);
	else if (id == "preview") preview();
	else if (id == "zoomIn") zoomAt(0.5, waveW_ / 2);
	else if (id == "zoomOut") zoomAt(2, waveW_ / 2);
	else if (id == "zoomAll") zoomAll();
	else if (id == "addLink") addLink();
	else if (id == "addLabel") addLabel();
	else if (id == "remove") removeSelected();
	else if (id == "resetFlags") {
		std::fill(std::begin(flags_), std::end(flags_), 0);
		showFlags();
		if (playback_) {
			std::lock_guard<std::mutex> lk(playback_->mu);
			playback_->player.setFlags(flags_);
		}
	}
	else if (id == "browseOut") host().pickSave("out", outFile_.text());
	else if (id == "export") exportWav();
}

void LoopScreen::changed(const std::string& id)
{
	if (id == "looping" || id == "ignoreLinks") sendOptions();
	else if (id == "smooth" || id == "condition") commitFields();
	else if (id == "exportMode") syncOut();
}

void LoopScreen::row(const std::string& id, int row, int clicks)
{
	if (!idle()) return;
	commitFields();
	const bool link = id == "links";
	const size_t n = (link ? linkOrder() : labelOrder())[(size_t)row];
	select(link ? Kind::Link : Kind::Label, n);
	reveal(link ? sli_.links[n].from : sli_.labels[n].position);
	if (clicks == 2) host().focus(link ? "from" : "name");
}

void LoopScreen::submit(const std::string& id)
{
	if (id == "file") open(file_.text());
	else if (id == "seconds" || id == "out") exportWav();
	else commitFields();
}

void LoopScreen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (id == "file") open(paths[0]);
	else if (id == "out") {
		outFile_.set(paths[0]);
		overwrite_ = true;   // OS のダイアログが上書きを確かめている
	}
}

void LoopScreen::dropped(const std::string& path) { if (idle()) open(path); }

bool LoopScreen::key(const KeyPress& k)
{
	const std::string& n = k.name;
	if (k.ctrl) {
		if (n == "O") press("browse");
		else if (n == "S") { if (has() && idle()) press("save"); }
		else if (n == "E") { page_ = Export; }
		else if (n == "Z") undo(k.shift);
		else if (n == "Y") undo(true);
		else return false;
		return true;
	}
	if (ask_ != Ask::None && n == "Escape") { ask_ = Ask::None; return true; }
	if (!has()) return false;
	if (n == "Space") togglePlay();
	else if (n == "Home") play(0);
	else if (n == "Delete" || n == "Backspace") removeSelected();
	else if (n == "+" || n == ";" || n == "=" || n == "Keypad +") zoomAt(0.5, xOf(caret_));
	else if (n == "-" || n == "Keypad -") zoomAt(2, xOf(caret_));
	else if (n == "0" || n == "Keypad 0") zoomAll();
	else if (n == "L") addLink();
	else if (n == "B") addLabel();
	else if (n == "P") preview();
	else if ((n == "Return" || n == "Keypad Enter") && sel_.kind != Kind::None) host().focus(sel_.kind == Kind::Link ? "from" : "name");
	else if (n == "Left" || n == "Right") {
		const int64_t step = k.shift ? 1 : std::max<int64_t>(1, std::llround(spp_));
		caret_ = std::clamp<int64_t>(caret_ + (n == "Left" ? -step : step), 0, frames());
		reveal(caret_);
	} else return false;
	return true;
}

//---------------------------------------------------------------------------
// 読み込み・保存・書き出し
//---------------------------------------------------------------------------
void LoopAudio::buildPeaks()
{
	const int64_t n = frames();
	peaks.assign((size_t)pcm.channels, {});
	for (int c = 0; c < pcm.channels; ++c) {
		auto& p = peaks[(size_t)c];
		p.reserve((size_t)(n / kBlock + 1));
		for (int64_t b = 0; b < n; b += kBlock) {
			float lo = at(b, c), hi = lo;
			for (int64_t i = b, e = std::min(n, b + kBlock); i < e; ++i) {
				lo = std::min(lo, at(i, c));
				hi = std::max(hi, at(i, c));
			}
			p.push_back({ lo, hi });
		}
	}
}

void LoopScreen::open(const std::string& file)
{
	if (file.empty() || !idle()) return;
	commitFields();
	if (modified_) {
		ask_ = Ask::Open;
		askFile_ = file;
		return;
	}
	load(file);
}

void LoopScreen::load(const std::string& file)
{
	struct Result { LoopAudio audio; lp::Sli sli; bool found = false; std::string error, sliError; };
	const auto r = std::make_shared<Result>();
	stop();
	report("");
	host().jobs().start([r, file](krt::Progress& p) {
		p.progress(-1, "読み込み中…");
		r->audio.file = file;
		if (!looptool::loadAudio(file, r->audio.pcm, r->audio.info, r->error)) return;
		if (!r->audio.frames()) { r->error = "音声が空です"; return; }
		r->audio.buildPeaks();
		looptool::loadSli(file, r->sli, r->found, r->sliError);
	}, [this, r](const krt::JobResult& j) {
		if (!j.ok) r->error = j.error;
		if (!r->error.empty()) return report("開けません: " + r->error, Tone::Bad);
		out_.reset();
		outOn_ = false;
		const std::shared_ptr<LoopAudio> a(r, &r->audio);
		audio_ = a;
		sli_ = r->sli;
		playback_ = std::make_shared<Playback>();
		playback_->player.load(a->pcm.data.data(), a->frames(), a->pcm.channels, a->pcm.sampleRate);
		playback_->player.setFlags(flags_);
		sendData();
		sendOptions();
		file_.set(a->file);
		sel_ = Selection();
		undo_.clear();
		redo_.clear();
		modified_ = false;
		caret_ = 0;
		rangeA_ = rangeB_ = playPos_ = -1;
		zoomAll();
		loadFields();
		exportLooping_ = looping_;
		seconds_.set(std::to_string((int)std::ceil(std::min(600.0, a->info.seconds() * 2))));
		outAuto_ = defaultOut();
		outFile_.set(outAuto_);
		std::string f = au::formatName(a->info.format);
		for (char& c : f) c = (char)std::toupper((unsigned char)c);
		const std::string s = f + " " + std::to_string(rate()) + " Hz " + std::to_string(a->pcm.channels) + " ch " + time(frames());
		if (!r->sliError.empty()) report(".sli を読めません (本体も読めない書式です): " + r->sliError, Tone::Bad);
		else report(s + (r->found ? "  .sli を読み込みました" : "  .sli はありません (保存すると作ります)"));
	});
}

bool LoopScreen::save()
{
	std::string err;
	if (!looptool::saveSli(audio_->file, sli_, err)) {
		report("保存できません: " + err, Tone::Bad);
		return false;
	}
	modified_ = false;
	std::string p;
	for (const auto& s : looptool::checkSli(sli_, frames())) p += (p.empty() ? "" : " / ") + s;
	if (p.empty()) report("保存しました: " + krt::fromPath(looptool::sliPathOf(krt::toPath(audio_->file))), Tone::Ok);
	else report("保存しました。注意: " + p, Tone::Warn);
	return true;
}

void LoopScreen::answer(bool goOn)
{
	const Ask a = ask_;
	ask_ = Ask::None;
	if (!goOn) return;
	if (a == Ask::Close) host().close();
	else if (a == Ask::Open) load(askFile_);
}

bool LoopScreen::closing()
{
	commitFields();
	if (!modified_) return true;
	ask_ = Ask::Close;
	return false;
}

std::string LoopScreen::defaultOut() const
{
	int64_t a, b;
	return krt::fromPath(krt::toPath(audio_->file).replace_extension()) +
	       (exportMode_ == 1 ? "_loop" : range(a, b) ? "_range" : "_out") + ".wav";
}

/// 自動で入れた出力先のままなら、内容に合わせて直す
void LoopScreen::syncOut()
{
	if (!has() || outFile_.text() != outAuto_) return;
	const std::string s = defaultOut();
	if (s == outAuto_) return;
	outAuto_ = s;
	outFile_.set(s);
}

void LoopScreen::exportWav()
{
	if (!has() || !idle()) return;
	commitFlags();
	double sec = 0;
	if (exportMode_ == 1 && !(krt::parseNumber(seconds_.text(), sec) && sec > 0 && sec <= 3600))
		return report("長さは 0〜3600 秒で指定してください。", Tone::Bad);
	int64_t a = 0, b = frames();
	range(a, b);
	looptool::RenderOptions opt;
	opt.start = exportFrom_ == 1 ? 0 : caret_;
	opt.frames = std::llround(sec * rate());
	opt.looping = exportLooping_;
	std::copy(std::begin(flags_), std::end(flags_), opt.flags);
	struct Result { int64_t frames = 0; int jumps = 0; std::string error; };
	const auto r = std::make_shared<Result>();
	const std::string out = outFile_.text();
	report("");
	host().jobs().start([r, out, a, b, opt, audio = audio_, sli = sli_, loop = exportMode_ == 1, bits = kWavBits[exportBits_],
	                     overwrite = overwrite_](krt::Progress& p) {
		std::error_code ec;
		if (!overwrite && fs::exists(krt::toPath(out), ec)) { r->error = "出力先が既にあります: " + out; return; }
		p.progress(-1, "書き出し中…");
		au::Pcm pcm;
		if (loop) pcm = looptool::render(audio->pcm, sli, opt, r->jumps, &p);
		else {
			pcm.sampleRate = audio->pcm.sampleRate;
			pcm.channels = audio->pcm.channels;
			pcm.data.assign(audio->pcm.data.begin() + (ptrdiff_t)(a * pcm.channels), audio->pcm.data.begin() + (ptrdiff_t)(b * pcm.channels));
		}
		if (p.canceled()) return;
		r->frames = (int64_t)pcm.frames();
		looptool::writeWav(pcm, out, bits, overwrite, &p, r->error);
	}, [this, r, out, loop = exportMode_ == 1](const krt::JobResult& j) {
		if (!j.ok) r->error = j.error;
		if (j.canceled) return report("中断しました", Tone::Warn);
		if (!r->error.empty()) return report("書き出せません: " + r->error, Tone::Bad);
		report("書き出しました: " + out + "  " + time(r->frames) + (loop ? " (リンク " + std::to_string(r->jumps) + " 回)" : ""), Tone::Ok);
		done_ = true;
	});
}

//---------------------------------------------------------------------------
// 編集
//---------------------------------------------------------------------------
void LoopScreen::beginEdit()
{
	undo_.push_back(sli_);
	if (undo_.size() > kUndoMax) undo_.erase(undo_.begin());
	redo_.clear();
}

void LoopScreen::endEdit()
{
	modified_ = true;
	sendData();
	loadFields();
}

void LoopScreen::undo(bool redo)
{
	auto& from = redo ? redo_ : undo_;
	auto& to = redo ? undo_ : redo_;
	if (from.empty() || !idle() || drag_ != Drag::None) return;
	to.push_back(std::move(sli_));
	sli_ = std::move(from.back());
	from.pop_back();
	sel_ = Selection();
	endEdit();
}

void LoopScreen::addLink()
{
	if (!has() || !idle()) return;
	commitFields();
	lp::Link l;
	if (!range(l.to, l.from)) l.from = caret_ ? caret_ : frames();
	beginEdit();
	sli_.links.push_back(l);
	select(Kind::Link, sli_.links.size() - 1);
	endEdit();
	report("リンクを追加しました: " + place(l.from) + " → " + place(l.to));
}

void LoopScreen::addLabel()
{
	if (!has() || !idle()) return;
	commitFields();
	beginEdit();
	sli_.labels.push_back({ caret_, "" });
	select(Kind::Label, sli_.labels.size() - 1);
	endEdit();
	report("ラベルを追加しました: " + place(caret_));
	host().focus("name");
}

void LoopScreen::removeSelected()
{
	if (sel_.kind == Kind::None || !idle()) return;
	beginEdit();
	if (sel_.kind == Kind::Link) sli_.links.erase(sli_.links.begin() + (ptrdiff_t)sel_.index);
	else sli_.labels.erase(sli_.labels.begin() + (ptrdiff_t)sel_.index);
	sel_ = Selection();
	endEdit();
}

void LoopScreen::select(Kind kind, size_t index)
{
	sel_ = { kind, index };
	if (kind == Kind::Link) page_ = Links;
	else if (kind == Kind::Label) page_ = Labels;
	loadFields();
}

std::vector<size_t> LoopScreen::linkOrder() const
{
	std::vector<size_t> v(sli_.links.size());
	std::iota(v.begin(), v.end(), (size_t)0);
	std::stable_sort(v.begin(), v.end(), [this](size_t a, size_t b) { return sli_.links[a].from < sli_.links[b].from; });
	return v;
}

std::vector<size_t> LoopScreen::labelOrder() const
{
	std::vector<size_t> v(sli_.labels.size());
	std::iota(v.begin(), v.end(), (size_t)0);
	std::stable_sort(v.begin(), v.end(), [this](size_t a, size_t b) { return sli_.labels[a].position < sli_.labels[b].position; });
	return v;
}

void LoopScreen::loadFields()
{
	const lp::Link l = sel_.kind == Kind::Link ? sli_.links[sel_.index] : lp::Link();
	const bool link = sel_.kind == Kind::Link, label = sel_.kind == Kind::Label;
	from_.set(link ? std::to_string(l.from) : "");
	to_.set(link ? std::to_string(l.to) : "");
	condVar_.set(link ? std::to_string(l.condVar) : "");
	refValue_.set(link ? std::to_string(l.refValue) : "");
	smooth_ = l.smooth;
	condition_ = (int)l.condition;
	position_.set(label ? std::to_string(sli_.labels[sel_.index].position) : "");
	name_.set(label ? sli_.labels[sel_.index].name : "");
	fieldsKey_.clear();
	fieldsBad_ = false;
}

std::string LoopScreen::fieldsKey() const
{
	std::string key;
	for (const auto* f : { &from_, &to_, &condVar_, &refValue_, &position_, &name_ }) key += f->text() + '\n';
	return key + std::to_string(condition_) + (smooth_ ? "s" : "");
}

bool LoopScreen::commitFields()
{
	commitFlags();
	if (sel_.kind == Kind::None) return true;
	const std::string key = fieldsKey();
	if (key == fieldsKey_ && !fieldsBad_) return true;   // 前に見たときのまま
	const bool ok = sel_.kind == Kind::Link ? commitLink() : commitLabel();
	fieldsKey_ = key;
	fieldsBad_ = !ok;
	return ok;
}

bool LoopScreen::commitLink()
{
	const lp::Link old = sli_.links[sel_.index];
	lp::Link l = old;
	int64_t var = old.condVar, ref = old.refValue;
	l.smooth = smooth_;
	l.condition = (lp::Condition)condition_;
	const auto bad = [this](const std::string& s) { report(s, Tone::Bad); return false; };
	// 触っていない欄は、範囲外の値でもそのまま残す
	if ((from_.text() != std::to_string(old.from) && !parseInt(from_.text(), 0, frames(), l.from)) ||
	    (to_.text() != std::to_string(old.to) && !parseInt(to_.text(), 0, frames(), l.to)))
		return bad("From と To には 0〜" + std::to_string(frames()) + " の整数を入れてください。");
	if (condition_ > 0) {
		if (!parseInt(condVar_.text(), 0, lp::kFlags - 1, var)) return bad("フラグ番号には 0〜15 を入れてください。");
		if (!parseInt(refValue_.text(), 0, lp::kFlagMax, ref)) return bad("値には 0〜9999 を入れてください。");
	}
	l.condVar = (int)var;
	l.refValue = (int)ref;
	if (l.from == old.from && l.to == old.to && l.smooth == old.smooth && l.condition == old.condition &&
	    l.condVar == old.condVar && l.refValue == old.refValue) return true;
	if (l.from == l.to && l.condition == lp::Condition::None)
		return bad("無条件のリンクで From と To が同じだと、先へ進めません。");
	beginEdit();
	sli_.links[sel_.index] = l;
	endEdit();
	report("リンクを変更しました");
	return true;
}

bool LoopScreen::commitLabel()
{
	const lp::Label old = sli_.labels[sel_.index];
	lp::Label l{ old.position, name_.text() };
	if (position_.text() != std::to_string(old.position) && !parseInt(position_.text(), 0, frames(), l.position)) {
		report("位置には 0〜" + std::to_string(frames()) + " の整数を入れてください。", Tone::Bad);
		return false;
	}
	if (l.name.find('\'') != std::string::npos) {
		report("ラベルの名前に ' は使えません。", Tone::Bad);
		return false;
	}
	if (l.position == old.position && l.name == old.name) return true;
	beginEdit();
	sli_.labels[sel_.index] = l;
	endEdit();
	report("ラベルを変更しました");
	return true;
}

/// フラグの欄を書き換えていたら効かせる
void LoopScreen::commitFlags()
{
	bool diff = false;
	for (int i = 0; i < lp::kFlags; ++i) {
		if (flagFields_[i].text() == std::to_string(flags_[i])) continue;
		int64_t v;
		if (!parseInt(flagFields_[i].text(), 0, lp::kFlagMax, v)) v = flags_[i];
		diff = diff || v != flags_[i];
		flags_[i] = (int)v;
		flagFields_[i].set(std::to_string(v));
	}
	if (!diff || !playback_) return;
	std::lock_guard<std::mutex> lk(playback_->mu);
	playback_->player.setFlags(flags_);
}

void LoopScreen::showFlags()
{
	const std::string f = host().focusedField();
	for (int i = 0; i < lp::kFlags; ++i)
		if (f != "flag" + std::to_string(i)) flagFields_[i].set(std::to_string(flags_[i]));
}

//---------------------------------------------------------------------------
// 再生
//---------------------------------------------------------------------------
void LoopScreen::sendData()
{
	if (!playback_) return;
	std::lock_guard<std::mutex> lk(playback_->mu);
	playback_->player.setData(sli_);
}

void LoopScreen::sendOptions()
{
	if (!playback_) return;
	std::lock_guard<std::mutex> lk(playback_->mu);
	playback_->player.looping = looping_;
	playback_->player.ignoreLinks = ignoreLinks_;
}

void LoopScreen::play(int64_t position, int64_t length)
{
	if (!has() || !idle()) return;
	if (!out_) {
		std::string err;
		// 音声用のスレッドが触る playback_ と audio_ は、出力を壊すまで生かしておく
		out_ = host().openAudio(rate(), audio_->pcm.channels, [pb = playback_, a = audio_](float* out, int n) {
			std::lock_guard<std::mutex> lk(pb->mu);
			auto& p = pb->player;
			if (!p.playing()) return 0;
			if (pb->remaining >= 0) n = (int)std::min<int64_t>(n, pb->remaining);
			const int w = n > 0 ? p.decode(out, n) : 0;
			if (pb->remaining >= 0 && (pb->remaining -= w) <= 0) p.stop();
			if (w < n && p.playing()) p.stop();   // リンクが続いて先へ進めない
			return w;
		}, err);
		if (!out_) return report("音を出せません: " + err, Tone::Bad);
	}
	out_->stop();   // 前の音の残りを捨てる
	{
		std::lock_guard<std::mutex> lk(playback_->mu);
		playback_->player.start(position);
		playback_->player.events.clear();
		playback_->remaining = length;
	}
	out_->play();
	playing_ = outOn_ = true;
	playPos_ = position;
}

void LoopScreen::stop()
{
	if (playback_) {
		std::lock_guard<std::mutex> lk(playback_->mu);
		playback_->player.stop();
	}
	if (out_) out_->stop();
	playing_ = outOn_ = false;
}

void LoopScreen::preview()
{
	if (sel_.kind != Kind::Link) return;
	const int64_t from = sli_.links[sel_.index].from;
	play(std::max<int64_t>(0, from - rate() * 2), (int64_t)rate() * 4);
}

bool LoopScreen::frame()
{
	// 欄を離れたら内容を反映する
	const std::string f = host().focusedField();
	const bool editing = f == "from" || f == "to" || f == "condVar" || f == "refValue" || f == "position" || f == "name" || f.rfind("flag", 0) == 0;
	if (!editing && drag_ == Drag::None && idle() && fieldsKey() != fieldsKey_) commitFields();   // 誤りは 1 度だけ知らせる
	if (!editing) commitFlags();
	syncOut();
	if (!playing_) {
		if (!outOn_) return false;
		// 出し終えるのを少し待ってから出力を止める
		if (std::chrono::steady_clock::now() - ended_ < std::chrono::milliseconds(500)) return true;
		out_->stop();
		outOn_ = false;
		return false;
	}
	std::vector<lp::Event> events;
	{
		std::lock_guard<std::mutex> lk(playback_->mu);
		playing_ = playback_->player.playing();
		playPos_ = playback_->player.position();
		std::copy(std::begin(playback_->player.flags()), std::end(playback_->player.flags()), flags_);
		events.swap(playback_->player.events);
	}
	if (!playing_) ended_ = std::chrono::steady_clock::now();
	if (!events.empty()) {
		const auto& e = events.back();
		if (e.kind == lp::Event::Jump) report("リンク " + place(e.from) + " → " + place(e.to));
		else if (e.kind == lp::Event::Label) report("ラベル «" + e.name + "» " + place(e.from));
		else report("末尾から先頭へ");
	}
	showFlags();
	if (follow_ && drag_ == Drag::None) {
		const double w = waveW_ * spp_, p = (double)playPos_;
		if (p < start_ || p > start_ + w * 0.9) setViewStart(p - w * 0.1);
	}
	return true;
}
