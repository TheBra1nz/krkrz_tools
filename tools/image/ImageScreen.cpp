#include "ImageScreen.h"

#include <algorithm>
#include <cctype>
#include <memory>

#include "Convert.h"
#include "krt/app/Text.h"
#include "krt/image/Image.h"

namespace fs = std::filesystem;
namespace im = krt::image;
using krt::Json;
using krt::gui::Cell;
using krt::gui::Tone;

namespace {

// 選択の並びと、CLI と同じ名前
const char* const kOpaque[] = { "tlg5", "tlg6", "png", "bmp", "jpg" };
const char* const kAlpha[] = { "tlg5", "tlg6", "png", "bmp", "sep" };
const char* const kSingle[] = { "jpg", "png", "bmp" };
const char* const kTransparent[] = { "remove", "keep", "expand1", "expand2", "expand3", "expand5", "expand8" };

} // namespace

ImageScreen::ImageScreen(const std::vector<std::string>& files)
{
	files_.add(files);
	quality_.set("90");
	mainQuality_.set("90");
	maskQuality_.set("90");
}

void ImageScreen::build(krt::gui::View& v)
{
	const bool edit = !busy(), idle = !host().jobs().running();
	v.title("画像フォーマットコンバータ");
	v.beginRow();
	v.caption("ファイル");
	v.button("add", "追加…", edit);
	v.button("clear", "クリア", edit && !files_.empty());
	v.unit("BMP / PNG / JPEG / TLG / PSD / CLIP。«名前_m.png» などがあれば分離形式として読みます。");
	v.endRow();
	v.table("files", { krt::gui::pathColumn("ファイル", 3), { "形式", 70 }, { "幅", 66, true }, { "高さ", 66, true }, { "透明", 56 },
	                   { "備考", 0, false, 2 }, krt::gui::removeColumn(edit) }, files_.size(), [this](int row, int col) -> Cell {
		const std::string& f = files_[row];
		if (col == 0) return { f };
		if (col == 6) return { "×" };
		if (masks_.count(f)) return { col == 5 ? "メイン画像のマスクとして読みます" : "", Tone::Muted };
		const Info* i = info_.find(f);
		if (!i) return {};
		if (!i->error.empty()) return { col == 5 ? i->error : "", Tone::Bad };
		const std::string* s[] = { nullptr, &i->format, &i->width, &i->height, &i->transparent, &i->note };
		return { *s[col], col == 5 ? Tone::Muted : Tone::Normal };
	});

	v.beginRow();
	v.caption("不透明な画像");
	v.select("opaque", { "TLG5", "TLG6", "PNG", "BMP (24bit)", "JPEG" }, opaque_, edit);
	if (kOpaque[opaque_] == std::string("jpg")) {
		v.unit("品質");
		v.field("quality", quality_, edit, 60);
	}
	v.endRow();
	v.beginRow();
	v.caption("透明部分のある画像");
	v.select("alpha", { "TLG5", "TLG6", "PNG", "BMP (32bit)", "メイン/マスク分離" }, alpha_, edit);
	if (kAlpha[alpha_] == std::string("sep")) {
		v.unit("メイン");
		v.select("sepMain", { "JPEG", "PNG", "BMP" }, sepMain_, edit);
		v.field("mainQuality", mainQuality_, edit && sepMain_ == 0, 50);
		v.unit("マスク");
		v.select("sepMask", { "JPEG", "PNG", "BMP" }, sepMask_, edit);
		v.field("maskQuality", maskQuality_, edit && sepMask_ == 0, 50);
	}
	v.endRow();
	v.beginRow();
	v.caption("完全透明部分の色");
	v.select("transparent", { "除去 (黒にする)", "そのまま", "周囲の色で合成 (1px)", "周囲の色で合成 (2px)", "周囲の色で合成 (3px)",
	                          "周囲の色で合成 (5px)", "周囲の色で合成 (8px)" }, transparent_, edit && !addAlpha_);
	v.check("inputAddAlpha", "入力を ltAddAlpha 形式とみなす", inputAddAlpha_, edit);
	v.check("addAlpha", "ltAddAlpha 形式で出力する", addAlpha_, edit && !inputAddAlpha_);
	v.endRow();
	v.text("全画素が不透明な画像は、透明度を持つ形式でも «不透明な画像» として扱います。TLG には mode タグ (opaque / alpha / addalpha) を書きます。"
	       "完全透明部分の «合成» は JPEG のにじみ対策です。ltAddAlpha で出力するときは使いません。");
	v.beginRow();
	v.caption("出力フォルダ");
	v.field("outDir", outDir_, edit, 0, "空 = 元のファイルと同じフォルダ (相対パスは元のファイルのフォルダから)");
	v.button("browseOut", "参照…", edit);
	v.check("force", "上書き", force_, edit);
	v.endRow();
	v.beginRow();
	v.button("convert", "変換する", idle && files_.size() > (int)masks_.size(), true);
	v.button("cancel", "中断", !edit && !host().jobs().canceling());
	v.endRow();
	jobStatus(v, done_, status_, tone_);
	if (!results_.empty()) {
		v.table("results", { krt::gui::pathColumn("ファイル", 3), { "結果", 84 }, { "内容", 0, false, 2 } }, (int)results_.size(),
		        [this](int row, int col) -> Cell {
			const auto& r = results_[(size_t)row];
			return col == 0 ? Cell{ r.path } : col == 1 ? Cell{ r.label, r.tone } : Cell{ r.message, Tone::Muted };
		});
	}
}

/// 一覧が変わった: マスクとして読むものを決め直し、足りない情報を読む
void ImageScreen::filesChanged()
{
	std::vector<std::string> skipped;
	imagetool::dropMaskInputs(files_.all(), &skipped);
	masks_ = std::set<std::string>(skipped.begin(), skipped.end());
	info_.load(host(), files_, [](const std::string& f) {
		Info r;
		im::Image img;
		im::LoadInfo li;
		if (!im::load(krt::toPath(f), img, r.error, &li)) {
			if (r.error.empty()) r.error = "読めません";
			return r;
		}
		r.format = im::formatName(li.format);
		for (auto& c : r.format) c = (char)std::toupper((unsigned char)c);
		r.width = std::to_string(img.width);
		r.height = std::to_string(img.height);
		if (im::hasTransparency(img)) r.transparent = "あり";
		auto note = [&r](const std::string& s) { r.note += (r.note.empty() ? "" : " / ") + s; };
		if (li.format == im::Format::Bmp || li.format == im::Format::Png || li.format == im::Format::Jpeg) {
			const fs::path mask = im::findMaskFile(krt::toPath(f));
			if (!mask.empty()) note("マスク " + krt::fromPath(mask.filename()));
		}
		if (li.format == im::Format::Psd || li.format == im::Format::Clip) note("レイヤ " + std::to_string(li.layers) + " 枚");
		const std::string mode = im::tagValue(img.tags, "mode"), x = im::tagValue(img.tags, "offs_x");
		if (!mode.empty()) note("mode=" + mode);
		if (!x.empty()) note("offs " + x + "," + im::tagValue(img.tags, "offs_y"));
		return r;
	});
}

void ImageScreen::run()
{
	results_.clear();
	done_ = false;
	report("");
	imagetool::ConvertSettings cs;
	cs.opaque = kOpaque[opaque_];
	cs.alpha = kAlpha[alpha_];
	cs.sepMain = kSingle[sepMain_];
	cs.sepMask = kSingle[sepMask_];
	cs.transparent = kTransparent[transparent_];
	cs.inputAddAlpha = inputAddAlpha_;
	cs.addAlpha = addAlpha_;
	cs.outDir = krt::trim(outDir_.text());
	cs.force = force_;
	// 使う品質だけを見る (隠れている欄の間違いで止めない)
	const struct { bool used; const krt::gui::TextField& field; int& out; } qs[] = {
		{ cs.opaque == "jpg", quality_, cs.quality },
		{ cs.alpha == "sep" && cs.sepMain == "jpg", mainQuality_, cs.mainQuality },
		{ cs.alpha == "sep" && cs.sepMask == "jpg", maskQuality_, cs.maskQuality },
	};
	for (const auto& q : qs) {
		double n = 0;
		if (!q.used) continue;
		if (!krt::parseNumber(q.field.text(), n) || n < 1 || n > 100) return report("JPEG の品質には 1 〜 100 の数を入れてください。", Tone::Bad);
		q.out = (int)n;
	}
	const std::string bad = imagetool::checkSettings(cs);
	if (!bad.empty()) return report(bad, Tone::Bad);

	auto out = std::make_shared<std::vector<Result>>();
	host().jobs().start(
		[out, cs, files = imagetool::dropMaskInputs(files_.all(), nullptr)](krt::Progress& p) {
			for (size_t i = 0; i < files.size() && !p.canceled(); ++i) {
				krt::SubProgress sub(p, (double)i / files.size(), 1.0 / files.size(), files[i]);
				const Json e = imagetool::convertOne(krt::toPath(files[i]), cs, sub);
				if (!e["ok"].asBool()) {
					out->push_back({ files[i], "失敗", e["message"].asStr(), Tone::Bad });
					continue;
				}
				std::string note;
				for (size_t k = 0; k < e["outputs"].size(); ++k) note += (k ? " / " : "") + krt::gui::baseName(e["outputs"][k].asStr());
				out->push_back({ files[i], "変換した", note + "  (" + e["mode"].asStr() + ")", Tone::Ok });
			}
		},
		[this, out](const krt::JobResult& r) {
			results_ = std::move(*out);
			if (!r.ok) report("失敗しました: " + r.error, Tone::Bad);
			else if (r.canceled) report("中断しました", Tone::Warn);
			else done_ = true;
			info_.clear();   // 一覧にあるファイルを書き換えたかもしれない
			filesChanged();
		});
}

void ImageScreen::press(const std::string& id)
{
	if (id == "add") host().pickFile("files", files_.last(), true);
	else if (id == "clear") { files_.clear(); masks_.clear(); results_.clear(); done_ = false; report(""); }
	else if (id == "convert") run();
	else if (id == "cancel") host().jobs().cancel();
	else if (id == "browseOut") host().pickFolder("outDir", outDir_.text().empty() ? files_.last() : outDir_.text());
}

void ImageScreen::changed(const std::string&)
{
	if (inputAddAlpha_) addAlpha_ = true;
}

void ImageScreen::cell(const std::string&, int row, int, int)
{
	files_.remove(row);
	filesChanged();
}

void ImageScreen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (busy()) return;
	if (id == "outDir") outDir_.set(paths[0]);
	else if (files_.add(paths)) filesChanged();
}

void ImageScreen::dropped(const std::string& path)
{
	std::error_code ec;
	if (!busy() && fs::is_regular_file(krt::toPath(path), ec) && files_.add({ path })) filesChanged();
}
