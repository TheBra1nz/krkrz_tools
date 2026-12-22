#include "Xp3Screen.h"

#include <algorithm>
#include <map>

#include "krt/app/Text.h"
#include "krt/gui/FileList.h"

namespace fs = std::filesystem;
namespace xp3 = krt::xp3;
using krt::Json;
using krt::gui::Cell;
using krt::gui::Tone;

namespace {

const std::vector<std::string> kActions = { "圧縮", "格納のみ", "入れない" };
const xp3::Action kActionValues[] = { xp3::Action::Compress, xp3::Action::Store, xp3::Action::Discard };

std::string num(long long n) { return std::to_string(n); }

} // namespace

Xp3Screen::Xp3Screen(const std::vector<std::string>& args)
{
	limit_.set("1024");
	if (!args.empty()) openPath(args.front());
}

void Xp3Screen::opened()
{
	if (page_ == Browse && !file_.text().empty()) open();
	else if (!dir_.text().empty()) scan();
}

/// 渡されたパスを欄に入れ、合う画面にする
void Xp3Screen::openPath(const std::string& path)
{
	std::error_code ec;
	const bool folder = fs::is_directory(krt::toPath(path), ec);
	page_ = folder ? Pack : Browse;
	(folder ? dir_ : file_).set(path);
}

void Xp3Screen::build(krt::gui::View& v)
{
	const bool idle = !host().jobs().running();
	v.title("xp3 アーカイブツール");
	v.tabs("page", { "作成", "中身を見る" }, page_, idle);
	if (page_ == Pack) buildPack(v, idle);
	else buildBrowse(v, idle);
}

void Xp3Screen::buildPack(krt::gui::View& v, bool idle)
{
	const bool ready = !scanned_.empty() && krt::trim(dir_.text()) == scanned_;
	v.text("フォルダの中身から xp3 を作ります (吉里吉里2 のリリーサと同じ書式)。'.' で始まる名前と CVS フォルダは入りません。");
	v.beginRow();
	v.caption("元のフォルダ");
	v.field("dir", dir_, idle);
	v.button("browseDir", "参照…", idle);
	v.button("scan", "調べる", idle && !krt::trim(dir_.text()).empty(), !ready);
	v.endRow();
	v.beginRow();
	v.caption("出力ファイル");
	v.field("out", out_, idle);
	v.button("browseOut", "参照…", idle);
	v.endRow();
	if (ready && !scan_.rpf.empty()) v.text("プロファイル " + scan_.rpf + " の設定を読みました。");
	if (ready && !scan_.rpfError.empty()) v.text("プロファイルを読めなかったので、既定の設定にしました: " + scan_.rpfError, Tone::Warn);

	krt::gui::Column action{ "扱い", 130 };
	if (idle) action.choices = kActions;
	v.table("exts", { { "拡張子" }, { "数", 100, true }, { "サイズ", 120, true }, action },
	        ready ? (int)scan_.exts.size() : 0, [this](int row, int col) -> Cell {
		const auto& e = scan_.exts[(size_t)row];
		switch (col) {
		case 0:  return { e.ext.empty() ? "(拡張子なし)" : e.ext };
		case 1:  return { num(e.count) };
		case 2:  return { krt::formatSize(e.bytes) };
		default: return { kActions[(size_t)(std::find(std::begin(kActionValues), std::end(kActionValues), e.action) - kActionValues)] };
		}
	});

	v.beginRow();
	v.check("doLimit", "大きいファイルは圧縮しない:", doLimit_, idle);
	v.field("limit", limit_, idle && doLimit_, 80);
	v.unit("KB 以上");
	v.check("compressIndex", "インデックスを圧縮する", compressIndex_, idle);
	v.check("protect", "展開プロテクト", protect_, idle);
	v.check("saveRpf", "設定を default.rpf に保存", saveRpf_, idle);
	v.endRow();
	v.beginRow();
	v.button("pack", "作成する", idle && ready && !krt::trim(out_.text()).empty(), true);
	v.button("cancel", "中断", !idle && !host().jobs().canceling());
	v.endRow();
	jobStatus(v, done_, status_, tone_);
}

void Xp3Screen::buildBrowse(krt::gui::View& v, bool idle)
{
	v.beginRow();
	v.caption("xp3 ファイル");
	v.field("file", file_, idle);
	v.button("browseFile", "参照…", idle);
	v.button("open", "開く", idle && !krt::trim(file_.text()).empty(), !archive_);
	v.endRow();
	if (archive_) {
		int prot = 0;
		for (const auto& e : archive_->entries()) prot += e.isProtected();
		v.text(krt::gui::baseName(opened_) + ": " + std::to_string(archive_->entries().size()) + " ファイル" +
		       (prot ? " (展開プロテクト " + std::to_string(prot) + " — 展開しません)" : "") +
		       (archive_->baseOffset() ? " / 実行ファイルに結合 (位置 " + std::to_string(archive_->baseOffset()) + ")" : ""));
	}
	v.table("entries", { krt::gui::pathColumn("名前", 3), { "サイズ", 92, true }, { "格納サイズ", 100, true }, { "圧縮", 56 }, { "保護", 56 },
	                     { "結果", 76 }, { "", 0, false, 2 } },
	        archive_ ? (int)archive_->entries().size() : 0, [this](int row, int col) -> Cell {
		const auto& e = archive_->entries()[(size_t)row];
		const Mark* m = (size_t)row < marks_.size() ? &marks_[(size_t)row] : nullptr;
		switch (col) {
		case 0:  return { e.name };
		case 1:  return { krt::formatSize((int64_t)e.orgSize) };
		case 2:  return { krt::formatSize((int64_t)e.arcSize) };
		case 3:  return { std::any_of(e.segments.begin(), e.segments.end(), [](const auto& s) { return s.compressed; }) ? "zlib" : "-" };
		case 4:  return { e.isProtected() ? "保護" : "", Tone::Warn };
		case 5:  return m ? Cell{ m->text, m->tone } : Cell{};
		default: return m ? Cell{ m->message, Tone::Muted } : Cell{};
		}
	});
	v.beginRow();
	v.caption("展開先");
	v.field("extractDir", extractDir_, idle);
	v.button("browseExtract", "参照…", idle);
	v.button("extract", "展開", idle && archive_ && !krt::trim(extractDir_.text()).empty(), true);
	v.button("verify", "検証", idle && archive_);
	v.button("cancel", "中断", !idle && !host().jobs().canceling());
	v.endRow();
	jobStatus(v, done_, status_, tone_);
}

void Xp3Screen::scan()
{
	const std::string dir = krt::trim(dir_.text());
	report("");
	done_ = false;
	scanned_.clear();
	auto out = std::make_shared<xp3tool::Scan>();
	host().jobs().start(
		[out, dir](krt::Progress& p) {
			p.progress(-1, "フォルダを調べています…");
			*out = xp3tool::scan(krt::toPath(dir));
		},
		[this, out, dir](const krt::JobResult& r) {
			if (!r.ok) return report(r.error, Tone::Bad);
			scan_ = std::move(*out);
			scanned_ = dir;
			out_.set(scan_.output);
			protect_ = scan_.options.protect;
			compressIndex_ = scan_.options.compressIndex;
			doLimit_ = scan_.options.doCompressSizeLimit;
			limit_.set(std::to_string(scan_.options.compressSizeLimitKB));
		});
}

void Xp3Screen::pack()
{
	done_ = false;
	xp3::PackOptions opt;
	for (const auto& e : scan_.exts)
		(e.action == xp3::Action::Compress ? opt.compress : e.action == xp3::Action::Discard ? opt.discard : opt.store).insert(e.ext);
	opt.protect = protect_;
	opt.compressIndex = compressIndex_;
	opt.doCompressSizeLimit = doLimit_;
	double kb = 0;
	if (!krt::parseNumber(limit_.text(), kb) || kb < 0 || kb > 1e12) {
		if (doLimit_) return report("圧縮しない大きさには、0 以上の数を入れてください。", Tone::Bad);
		kb = 1024;
	}
	opt.compressSizeLimitKB = (uint64_t)kb;
	const fs::path dir = krt::toPath(scanned_), out = krt::toPath(krt::trim(out_.text()));
	if (saveRpf_) {
		std::string err;
		if (!xp3::saveRpf(dir / "default.rpf", opt, krt::fromPath(out), err)) return report(err, Tone::Bad);
	}
	report("");
	auto res = std::make_shared<xp3::PackResult>();
	host().jobs().start([=](krt::Progress& p) { *res = xp3::pack(dir, out, opt, p); },
		[this, res, out](const krt::JobResult& r) {
			if (!r.ok) return report("失敗しました: " + r.error, Tone::Bad);
			if (res->canceled) return report("中断しました。途中までの xp3 が残っています: " + krt::fromPath(out), Tone::Warn);
			done_ = true;
			report("作成しました: " + krt::fromPath(out) + "\n" + num(res->files) + " ファイル (圧縮 " + num(res->compressed) +
			       " / 中身が同じで共有 " + num(res->deduplicated) + " / 入れない " + num(res->discarded) + ")  " +
			       krt::formatSize((int64_t)res->orgBytes) + " → " + krt::formatSize((int64_t)res->arcBytes), Tone::Ok);
		});
}

void Xp3Screen::open()
{
	const std::string file = krt::trim(file_.text());
	report("");
	done_ = false;
	archive_.reset();
	marks_.clear();
	auto arc = std::make_shared<xp3::Archive>();
	auto err = std::make_shared<std::string>();
	host().jobs().start(
		[=](krt::Progress& p) {
			p.progress(-1, "開いています…");
			if (!arc->open(krt::toPath(file), *err) && err->empty()) *err = "xp3 ではありません";
		},
		[=](const krt::JobResult& r) {
			const std::string e = r.ok ? *err : r.error;
			if (!e.empty()) return report("開けません: " + e, Tone::Bad);
			archive_ = arc;
			opened_ = file;
			if (extractDir_.text().empty() || extractDir_.text() == autoDir_) {
				const fs::path p = krt::toPath(file);
				autoDir_ = krt::fromPath(p.parent_path() / p.stem());
				extractDir_.set(autoDir_);
			}
		});
}

/// 検証 / 展開
void Xp3Screen::check(bool extract)
{
	report("");
	done_ = false;
	marks_.clear();
	auto res = std::make_shared<Json>();
	host().jobs().start(
		[res, extract, arc = archive_, dir = krt::toPath(krt::trim(extractDir_.text()))](krt::Progress& p) {
			*res = extract ? xp3tool::extractAll(*arc, dir, p) : xp3tool::verifyAll(*arc, p);
		},
		[this, res, extract](const krt::JobResult& r) {
			if (!r.ok) return report("失敗しました: " + r.error, Tone::Bad);
			const Json& j = *res;
			long long bad = 0;
			std::string text;
			if (extract) {
				const Json& es = j["entries"];
				for (size_t i = 0; i < es.size(); ++i) {
					const std::string s = es[i]["status"].asStr();
					marks_.push_back(s == "ok" ? Mark{ "展開した", "", Tone::Ok }
					                 : s == "protected" ? Mark{ "除外", "", Tone::Warn }
					                                    : Mark{ "失敗", es[i]["message"].asStr(), Tone::Bad });
				}
				bad = j["failed"].asInt();
				text = "展開 " + num(j["ok"].asInt()) + " / 展開プロテクトで除外 " + num(j["protected"].asInt()) + " / 失敗 " + num(bad);
			} else {
				// 結果は壊れたものだけなので、確かめた数だけ先頭から埋める
				std::map<std::string, std::string> errors;
				for (size_t i = 0; i < j["errors"].size(); ++i) errors[j["errors"][i]["name"].asStr()] = j["errors"][i]["message"].asStr();
				bad = j["broken"].asInt();
				const size_t n = (size_t)(j["ok"].asInt() + bad);
				for (size_t i = 0; i < n && i < archive_->entries().size(); ++i) {
					const auto it = errors.find(archive_->entries()[i].name);
					marks_.push_back(it == errors.end() ? Mark{ "正常", "", Tone::Ok } : Mark{ "破損", it->second, Tone::Bad });
				}
				text = "正常 " + num(j["ok"].asInt()) + " / 破損 " + num(bad);
				if (!errors.empty()) text += "  (最初の破損: " + j["errors"][0]["name"].asStr() + " — " + j["errors"][0]["message"].asStr() + ")";
			}
			done_ = !r.canceled;
			report(text + (r.canceled ? " (中断)" : ""), bad ? Tone::Bad : r.canceled ? Tone::Warn : Tone::Ok);
		});
}

void Xp3Screen::press(const std::string& id)
{
	if (id == "scan") scan();
	else if (id == "pack") pack();
	else if (id == "open") open();
	else if (id == "verify") check(false);
	else if (id == "extract") check(true);
	else if (id == "cancel") host().jobs().cancel();
	else if (id == "browseDir") host().pickFolder("dir", dir_.text());
	else if (id == "browseOut") host().pickSave("out", out_.text());
	else if (id == "browseFile") host().pickFile("file", file_.text());
	else if (id == "browseExtract") host().pickFolder("extractDir", extractDir_.text());
}

void Xp3Screen::changed(const std::string& id)
{
	if (id != "page") return;
	report("");
	done_ = false;
}

void Xp3Screen::submit(const std::string& id)
{
	if (host().jobs().running()) return;
	if (id == "dir" && !krt::trim(dir_.text()).empty()) scan();
	else if (id == "file" && !krt::trim(file_.text()).empty()) open();
}

void Xp3Screen::cell(const std::string&, int row, int, int choice) { scan_.exts[(size_t)row].action = kActionValues[choice]; }

void Xp3Screen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (host().jobs().running()) return;
	if (id == "out") out_.set(paths[0]);
	else if (id == "extractDir") extractDir_.set(paths[0]);
	else if (id == "dir") { dir_.set(paths[0]); scan(); }
	else { file_.set(paths[0]); open(); }
}

void Xp3Screen::dropped(const std::string& path)
{
	if (host().jobs().running()) return;
	openPath(path);
	opened();
}
