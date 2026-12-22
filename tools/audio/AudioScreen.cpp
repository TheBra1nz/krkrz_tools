#include "AudioScreen.h"

#include <cstdio>
#include <memory>

#include "Convert.h"
#include "krt/app/Text.h"
#include "krt/audio/Audio.h"

namespace fs = std::filesystem;
namespace au = krt::audio;
using krt::Json;
using krt::gui::Cell;
using krt::gui::Tone;

namespace {

const char* const kFormats[] = { "ogg", "opus", "wav" };
const int kBits[] = { 16, 24, 32 };
constexpr size_t kPreviewLines = 20000;

std::string fixed(const char* fmt, double v)
{
	char buf[64];
	std::snprintf(buf, sizeof(buf), fmt, v);
	return buf;
}

} // namespace

AudioScreen::AudioScreen(const std::vector<std::string>& files)
{
	files_.add(files);
	quality_.set("0.4");
	bitrate_.set("0");
	gain_.set("0");
	normalize_.set("-18");
	fps_.set("30");
}

void AudioScreen::build(krt::gui::View& v)
{
	const bool edit = !busy(), idle = !host().jobs().running();
	v.title("音声フォーマットコンバータ");
	v.beginRow();
	v.caption("ファイル");
	v.button("add", "追加…", edit);
	v.button("clear", "クリア", edit && !files_.empty());
	v.unit("WAV / Ogg Vorbis / Ogg Opus。«ファイル.sli» (ループ情報) があれば変換先にも書き出します。");
	v.endRow();
	v.table("files", { krt::gui::pathColumn("ファイル"), { "形式", 130 }, { "Hz", 72, true }, { "ch", 44, true }, { "秒", 84, true },
	                   { "ゲイン", 92 }, { ".sli", 56 }, krt::gui::removeColumn(edit) }, files_.size(), [this](int row, int col) -> Cell {
		const Info* i = info_.find(files_[row]);
		if (col == 0) return { files_[row] };
		if (col == 7) return { "×" };
		if (!i) return {};
		if (!i->error.empty()) return col == 1 ? Cell{ "読めません", Tone::Bad } : Cell{};
		const std::string* s[] = { nullptr, &i->format, &i->rate, &i->channels, &i->seconds, &i->gain, &i->sli };
		return { *s[col] };
	});

	v.tabs("page", { "変換", "音量の測定", "口パク用の音量" }, page_, edit);
	if (page_ == Convert) buildConvert(v, edit, idle);
	else if (page_ == Lipsync) buildLipsync(v, edit, idle);
	else {
		v.text("統合ラウドネス (EBU R128) とピークを測ります。本体で鳴る音量 (Opus はヘッダゲイン込み) で表示します。");
		v.beginRow();
		v.button("measure", "測定する", idle && !files_.empty(), true);
		v.button("cancel", "中断", !edit && !host().jobs().canceling());
		v.endRow();
	}
	jobStatus(v, done_, status_, tone_);
	if (!results_.empty()) {
		v.table("results", { krt::gui::pathColumn("ファイル", 2), { "結果", 84 }, { "内容", 0, false, 3 } }, (int)results_.size(),
		        [this](int row, int col) -> Cell {
			const auto& r = results_[(size_t)row];
			return col == 0 ? Cell{ r.path } : col == 1 ? Cell{ r.label, r.tone } : Cell{ r.message, Tone::Muted };
		});
	}
	if (page_ == Lipsync && !lipLines_.empty())
		v.table("lipText", { { "" } }, (int)lipLines_.size(), [this](int row, int) -> Cell { return { lipLines_[(size_t)row] }; });
}

void AudioScreen::buildConvert(krt::gui::View& v, bool edit, bool idle)
{
	const std::string to = kFormats[to_];
	v.beginRow();
	v.caption("変換先");
	v.select("to", { "Ogg Vorbis", "Ogg Opus", "WAV" }, to_, edit);
	if (to == "ogg") {
		v.unit("品質");
		v.field("quality", quality_, edit, 70);
		v.unit("(-0.1 〜 1.0)");
		v.check("replayGain", "ReplayGain タグを書く (本体を -ogg_rg=track で起動したとき有効)", replayGain_, edit);
	} else if (to == "opus") {
		v.unit("ビットレート");
		v.field("bitrate", bitrate_, edit, 70);
		v.unit("kbps (0 = 自動)");
	} else {
		v.unit("ビット数");
		v.select("bits", { "16", "24", "32 (float)" }, bits_, edit);
	}
	v.endRow();
	v.beginRow();
	v.caption("音量");
	v.field("gain", gain_, edit, 70);
	v.unit("dB");
	v.check("doNormalize", "ラウドネスを揃える:", doNormalize_, edit);
	v.field("normalize", normalize_, edit && doNormalize_, 70);
	v.unit("LUFS");
	v.endRow();
	v.text(to == "opus"
		? "Opus の音量はヘッダゲインで指定します (波形は変えません。本体は常に適用します)。Opus は 48kHz になるので、.sli の位置も換算します。"
		: "音量は波形に焼き込みます。Opus から変換するときは、元のヘッダゲインも焼き込みます。");
	v.beginRow();
	v.caption("出力フォルダ");
	v.field("outDir", outDir_, edit, 0, "空 = 元のファイルと同じフォルダ");
	v.button("browseOut", "参照…", edit);
	v.check("force", "上書き", force_, edit);
	v.endRow();
	v.beginRow();
	v.button("convert", "変換する", idle && !files_.empty(), true);
	v.button("cancel", "中断", !edit && !host().jobs().canceling());
	v.endRow();
}

void AudioScreen::buildLipsync(krt::gui::View& v, bool edit, bool idle)
{
	v.text("一定間隔ごとの音量 (RMS とピーク、0〜1) を出力します。口パクの開き具合に使えます (一覧の先頭のファイルが対象)。");
	v.beginRow();
	v.caption("1 秒あたり");
	v.field("fps", fps_, edit, 70);
	v.unit("個   形式");
	v.select("lipFormat", { "JSON", "CSV" }, lipFormat_, edit);
	v.endRow();
	v.beginRow();
	v.caption("保存先");
	v.field("lipOut", lipOut_, edit, 0, "空 = 保存しない");
	v.button("browseLip", "参照…", edit);
	v.endRow();
	v.beginRow();
	v.button("lipsync", "出力する", idle && !files_.empty(), true);
	v.button("copyLip", "結果をコピー", edit && !lipText_.empty());
	v.endRow();
}

void AudioScreen::loadInfo()
{
	info_.load(host(), files_, [](const std::string& f) {
		Info r;
		au::Pcm pcm;
		au::Info in;
		std::error_code ec;
		if (!au::decode(krt::toPath(f), pcm, in, r.error)) {
			if (r.error.empty()) r.error = "読めません";
			return r;
		}
		r.format = in.format == au::Format::Vorbis ? "Ogg Vorbis" : in.format == au::Format::Opus ? "Ogg Opus"
			: "WAV " + std::to_string(in.bitsPerSample) + "bit" + (in.floatSamples ? " float" : "");
		r.rate = std::to_string(in.sampleRate);
		r.channels = std::to_string(in.channels);
		r.seconds = fixed("%.2f", in.seconds());
		if (in.format == au::Format::Opus) {
			if (in.opusHeaderGainQ8) r.gain = fixed("%+.2f dB", in.opusHeaderGainQ8 / 256.0);
		} else {
			for (const auto& [k, val] : in.tags)
				if (k == "REPLAYGAIN_TRACK_GAIN" || k == "replaygain_track_gain") r.gain = val;
		}
		if (fs::exists(krt::toPath(f + ".sli"), ec)) r.sli = "あり";
		return r;
	});
}

void AudioScreen::clearResult()
{
	results_.clear();
	lipText_.clear();
	lipLines_.clear();
	done_ = false;
	report("");
}

void AudioScreen::run(bool loudness)
{
	clearResult();
	audiotool::ConvertSettings cs;
	cs.to = kFormats[to_];
	cs.outDir = krt::trim(outDir_.text());
	cs.bits = kBits[bits_];
	cs.hasNormalize = doNormalize_;
	cs.replayGain = replayGain_ && cs.to == "ogg";
	cs.force = force_;
	if (!loudness) {
		double rate = 0;
		if (cs.to == "ogg" && (!krt::parseNumber(quality_.text(), cs.quality) || cs.quality < -0.1 || cs.quality > 1.0))
			return report("品質には -0.1 〜 1.0 の数を入れてください。", Tone::Bad);
		if (cs.to == "opus" && (!krt::parseNumber(bitrate_.text(), rate) || rate < 0 || rate > 10000))
			return report("ビットレートには 0 以上の数を入れてください。", Tone::Bad);
		cs.bitrate = (int)rate;
		if (!krt::parseNumber(gain_.text(), cs.gain)) return report("音量には数を入れてください。", Tone::Bad);
		if (doNormalize_ && !krt::parseNumber(normalize_.text(), cs.normalize)) return report("ラウドネスには数を入れてください。", Tone::Bad);
	}
	auto out = std::make_shared<std::vector<Result>>();
	host().jobs().start(
		[out, cs, loudness, files = files_.all()](krt::Progress& p) {
			for (size_t i = 0; i < files.size() && !p.canceled(); ++i) {
				krt::SubProgress sub(p, (double)i / files.size(), 1.0 / files.size(), files[i]);
				sub.progress(0, "");
				const fs::path src = krt::toPath(files[i]);
				const Json e = loudness ? audiotool::loudnessOne(src) : audiotool::convertOne(src, cs, sub);
				if (!e["ok"].asBool()) {
					out->push_back({ files[i], "失敗", e["message"].asStr(), Tone::Bad });
				} else if (loudness) {
					out->push_back({ files[i], "測定した", fixed("%.2f LUFS", e["lufs"].asReal()) + fixed(" / ピーク %.4f", e["peak"].asReal()) +
					                 fixed(" / -18 LUFS まで %+.2f dB", e["replayGainDb"].asReal()), Tone::Ok });
				} else {
					std::string note = e["output"].asStr();
					if (e.has("sli")) note += "  (.sli" + (e.has("sliRescaled") ? " " + e["sliRescaled"].asStr() : std::string()) + ")";
					if (e.has("sliError")) note += "  (.sli を読めません: " + e["sliError"].asStr() + ")";
					if (e.has("replayGain")) note += "  ReplayGain " + e["replayGain"].asStr();
					out->push_back({ files[i], "変換した", note, e.has("sliError") ? Tone::Warn : Tone::Ok });
				}
			}
		},
		[this, out, loudness](const krt::JobResult& r) {
			results_ = std::move(*out);
			if (!r.ok) report("失敗しました: " + r.error, Tone::Bad);
			else if (r.canceled) report("中断しました", Tone::Warn);
			else done_ = true;
			if (!loudness) {   // 一覧にあるファイルを書き換えたかもしれない
				info_.clear();
				loadInfo();
			}
		});
}

void AudioScreen::lipsync()
{
	clearResult();
	double fps = 0;
	if (!krt::parseNumber(fps_.text(), fps) || fps <= 0 || fps > 100000) return report("1 秒あたりの数には、0 より大きい数を入れてください。", Tone::Bad);
	auto text = std::make_shared<std::string>();
	auto err = std::make_shared<std::string>();
	const std::string out = krt::trim(lipOut_.text());
	host().jobs().start(
		[=, file = files_[0], format = std::string(lipFormat_ ? "csv" : "json")](krt::Progress& p) {
			p.progress(-1, file);
			if (!audiotool::lipsyncText(krt::toPath(file), fps, format, *text, *err)) {
				if (err->empty()) *err = "読めません";
			} else if (!out.empty() && !krt::writeFile(krt::toPath(out), *text)) {
				*err = "書き込めません: " + out;
			}
		},
		[=](const krt::JobResult& r) {
			const std::string e = r.ok ? *err : r.error;
			if (!e.empty()) return report("失敗しました: " + e, Tone::Bad);
			lipText_ = std::move(*text);
			for (size_t a = 0; a < lipText_.size() && lipLines_.size() < kPreviewLines;) {
				const size_t b = std::min(lipText_.find('\n', a), lipText_.size());
				lipLines_.push_back(lipText_.substr(a, std::min<size_t>(b - a, 400)));
				a = b + 1;
			}
			done_ = true;
			report(out.empty() ? "出力しました (保存先が空なので、ファイルには書いていません)" : "保存しました: " + out, Tone::Ok);
		});
}

void AudioScreen::press(const std::string& id)
{
	if (id == "add") host().pickFile("files", files_.last(), true);
	else if (id == "clear") { files_.clear(); clearResult(); }
	else if (id == "convert") run(false);
	else if (id == "measure") run(true);
	else if (id == "lipsync") lipsync();
	else if (id == "copyLip") report(host().copyText(lipText_) ? "結果をクリップボードにコピーしました。" : "クリップボードにコピーできませんでした。");
	else if (id == "cancel") host().jobs().cancel();
	else if (id == "browseOut") host().pickFolder("outDir", outDir_.text().empty() ? files_.last() : outDir_.text());
	else if (id == "browseLip") host().pickSave("lipOut", lipOut_.text());
}

void AudioScreen::changed(const std::string& id)
{
	if (id == "page") clearResult();
}

void AudioScreen::cell(const std::string&, int row, int, int) { files_.remove(row); }

void AudioScreen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (busy()) return;
	if (id == "outDir") outDir_.set(paths[0]);
	else if (id == "lipOut") lipOut_.set(paths[0]);
	else if (files_.add(paths)) loadInfo();
}

void AudioScreen::dropped(const std::string& path)
{
	std::error_code ec;
	if (!busy() && fs::is_regular_file(krt::toPath(path), ec) && files_.add({ path })) loadInfo();
}
