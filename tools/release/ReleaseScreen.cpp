#include "ReleaseScreen.h"

#include <algorithm>
#include <memory>

#include "krt/app/Text.h"
#include "krt/gui/FileList.h"

namespace fs = std::filesystem;
namespace rl = krt::release;
using krt::gui::Cell;
using krt::gui::TextField;
using krt::gui::Tone;

namespace {

const char* const kVersion[] = { "FileDescription", "ProductName", "CompanyName", "LegalCopyright", "FileVersion", "ProductVersion" };
const std::string kKeep = "空 = 変えない";

std::string value(const TextField& f) { return krt::trim(f.text()); }

} // namespace

ReleaseScreen::ReleaseScreen(const std::string& file)
{
	file_.set(file);
	dataName_.set("data.xp3");
	for (const char* k : kVersion) version_[k];
	setOptions("");
}

void ReleaseScreen::opened()
{
	if (!value(file_).empty()) load(value(file_));
}

std::string ReleaseScreen::base() const { return krt::gui::dirName(value(file_)); }

void ReleaseScreen::build(krt::gui::View& v)
{
	const bool idle = !host().jobs().running();
	auto row = [&](const std::string& caption, const std::string& id, TextField& f, const std::string& hint) {
		v.beginRow();
		v.caption(caption);
		v.field(id, f, idle, 0, hint);
		v.button("browse:" + id, "参照…", idle);
		v.endRow();
	};

	v.title("リリーサ");
	v.beginRow();
	v.caption("設定ファイル");
	v.field("file", file_, idle, 0, "release.json (相対パスはこのファイルのフォルダ基準)");
	v.button("browse:open", "開く…", idle);
	v.button("save", "保存", idle);
	v.endRow();

	v.heading("実行可能ファイル");
	v.beginRow();
	v.caption("元にする exe");
	v.field("exe", exe_, idle, 0, "吉里吉里Z の exe (何も結合していないもの)");
	v.button("browse:exe", "参照…", idle);
	v.button("inspect", "調べる", idle && !value(exe_).empty());
	v.endRow();
	row("出力先", "output", output_, "release/game.exe");
	if (!inspectError_.empty()) v.text(inspectError_, Tone::Bad);
	if (inspected_) {
		if (info_.hasOverlay)
			v.text("後ろにデータが付いています (" + std::to_string(info_.fileSize - info_.imageEnd) +
			       " バイト)。何も結合していない exe を指定してください", Tone::Bad);
		std::string s = std::string(info_.kind == rl::ExeKind::Winver ? "WINVER" : "SDL") + " 版、" + std::to_string(info_.fileSize) +
		                " バイト\nセキュリティ設定:";
		for (const auto& [k, n] : info_.security) s += " " + k + "(" + std::to_string(n) + ")";
		v.text(s + "\n埋め込みオプション: " + (info_.options.empty() ? "(なし)" : "\n" + krt::trim(info_.options)));
	}

	v.heading("埋め込みオプション");
	v.check("setOptions", "書き換える (.cf と同じ書式。1 行 1 オプション、; で始まる行はコメント)", setOptions_, idle);
	if (setOptions_) {
		for (size_t i = 0; i < options_.size(); ++i) {
			v.beginRow();
			v.caption(std::to_string(i + 1));
			v.field("option:" + std::to_string(i), options_[i], idle, 0, i ? "" : "例: debugwin=no");
			v.button("remove:" + std::to_string(i), "×", idle);
			v.endRow();
		}
		v.button("addOption", "行を足す", idle);
	}
	v.text("WINVER 版は TEXT リソース 139、SDL 版は BINARY リソース CONFIG.CF に書きます。exe と同じ名前の .cf があれば、そちらが優先されます。");

	v.heading("アイコンとバージョン情報");
	row("アイコン (.ico)", "icon", icon_, kKeep);
	for (const char* k : kVersion) {
		std::string now;
		for (const auto& [name, val] : info_.version)
			if (inspected_ && name == k) now = val;
		v.beginRow();
		v.caption(k);
		v.field(std::string("version:") + k, version_[k], idle, 0, now.empty() ? kKeep : kKeep + " (今: " + now + ")");
		v.endRow();
	}

	v.heading("セキュリティ設定");
	std::vector<std::string> keys = securityKeys_;
	if (keys.empty())
		for (const auto& [k, n] : security_) keys.push_back(k);
	if (keys.empty()) v.text("«調べる» で exe の項目を読み取ります");
	else {
		for (const auto& k : keys) {
			v.beginRow();
			v.caption(k);
			std::vector<std::string> options = { "変えない", "0", "1" };
			if (k == "forcedataxp3" || security_[k] > 2) options.push_back("2");
			for (int n = 3; n < security_[k]; ++n) options.push_back(std::to_string(n));
			v.select("security:" + k, options, security_[k], idle);
			v.endRow();
		}
	}
	v.text("forcedataxp3: 1 = xp3 からだけ起動 (data フォルダを見ない)。acceptfilenameargument: 0 = 引数をプロジェクトとして扱わない。");

	v.heading("データ");
	v.beginRow();
	v.caption("置き方");
	v.select("dataMode", { "置かない", "exe の隣に置く", "exe に結合する" }, dataMode_, idle);
	v.endRow();
	if (dataMode_) {
		v.beginRow();
		v.caption("xp3 / フォルダ");
		v.field("data", data_, idle, 0, "フォルダなら xp3 を作る");
		v.button("browse:data", "ファイル…", idle);
		v.button("dataDir", "フォルダ…", idle);
		v.endRow();
		row("プロファイル", "rpf", rpf_, "空 = フォルダの default.rpf か既定の分類");
		if (dataMode_ == 1) {
			v.beginRow();
			v.caption("置く名前");
			v.field("dataName", dataName_, idle, 0, "data.xp3");
			v.endRow();
		}
	}

	v.heading("署名");
	row("秘密鍵", "signKey", signKey_, "空 = 署名しない");
	v.text("署名 (.sig) は最後に作ります。作った後で exe を書き換えると (アイコンの差し替え・DRM など) 署名が合わなくなるので、作り直してください。");

	v.heading("作成");
	v.beginRow();
	v.button("run", "作成する", idle && !value(exe_).empty() && !value(output_).empty(), true);
	v.check("force", "上書き", force_, idle);
	v.endRow();
	jobStatus(v, done_, status_, tone_);
	if (!result_.empty())
		v.table("result", { krt::gui::pathColumn("") }, (int)result_.size(), [this](int r, int) -> Cell { return { result_[(size_t)r] }; });
}

void ReleaseScreen::setOptions(const std::string& text)
{
	options_.clear();
	newline_ = text.empty() || text.back() == '\n';
	for (size_t a = 0; a < text.size();) {
		const size_t b = std::min(text.find('\n', a), text.size());
		options_.emplace_back();
		options_.back().set(text.substr(a, b - a));
		a = b + 1;
	}
	if (options_.empty()) options_.emplace_back();
}

std::string ReleaseScreen::options() const
{
	if (options_.size() == 1 && options_[0].text().empty()) return {};
	std::string s;
	for (size_t i = 0; i < options_.size(); ++i) s += options_[i].text() + (i + 1 < options_.size() || newline_ ? "\n" : "");
	return s;
}

rl::Settings ReleaseScreen::collect() const
{
	rl::Settings s;
	s.exe = value(exe_);
	s.output = value(output_);
	s.setOptions = setOptions_;
	s.options = options();
	s.icon = value(icon_);
	for (const char* k : kVersion) s.version.emplace_back(k, version_.at(k).text());
	s.version.insert(s.version.end(), otherVersion_.begin(), otherVersion_.end());
	for (const auto& [k, n] : security_)
		if (n > 0) s.security[k] = n - 1;
	s.dataMode = (rl::Settings::DataMode)dataMode_;
	s.data = value(data_);
	s.rpf = value(rpf_);
	s.dataName = value(dataName_).empty() ? "data.xp3" : value(dataName_);
	s.signKey = value(signKey_);
	return s;
}

void ReleaseScreen::apply(const rl::Settings& s)
{
	exe_.set(s.exe);
	output_.set(s.output);
	setOptions_ = s.setOptions;
	setOptions(s.options);
	icon_.set(s.icon);
	otherVersion_.clear();
	for (auto& [k, f] : version_) f.set("");
	for (const auto& [k, val] : s.version) {
		const auto it = version_.find(k);
		if (it != version_.end()) it->second.set(val);
		else otherVersion_.emplace_back(k, val);
	}
	security_.clear();
	for (const auto& [k, n] : s.security) security_[k] = std::max(0, n) + 1;
	dataMode_ = (int)s.dataMode;
	data_.set(s.data);
	rpf_.set(s.rpf);
	dataName_.set(s.dataName.empty() ? "data.xp3" : s.dataName);
	signKey_.set(s.signKey);
}

void ReleaseScreen::load(const std::string& file)
{
	rl::Settings s;
	std::string err;
	result_.clear();
	done_ = false;
	if (!rl::loadSettings(krt::toPath(file), s, err)) return report("設定ファイルを読めません: " + err, Tone::Bad);
	file_.set(file);
	apply(s);
	report("設定ファイルを読みました: " + file);
	inspect();
}

void ReleaseScreen::save()
{
	std::string err;
	if (value(file_).empty()) return report("設定ファイルの名前を入れてください", Tone::Bad);
	if (!rl::saveSettings(krt::toPath(value(file_)), collect(), err)) return report("保存できませんでした: " + err, Tone::Bad);
	report("保存しました: " + value(file_), Tone::Ok);
}

void ReleaseScreen::inspect()
{
	inspected_ = false;
	inspectError_.clear();
	securityKeys_.clear();
	if (value(exe_).empty()) return;
	fs::path p = krt::toPath(value(exe_));
	if (p.is_relative() && !base().empty()) p = krt::toPath(base()) / p;
	auto info = std::make_shared<rl::ExeInfo>();
	auto err = std::make_shared<std::string>();
	host().jobs().start(
		[=](krt::Progress& pr) {
			pr.progress(-1, "exe を調べています…");
			if (!rl::inspect(p, *info, *err) && err->empty()) *err = "調べられません";
		},
		[=](const krt::JobResult& r) {
			inspectError_ = r.ok ? *err : r.error;
			if (!inspectError_.empty()) return;
			info_ = std::move(*info);
			inspected_ = true;
			for (const auto& [k, n] : info_.security) securityKeys_.push_back(k);
		});
}

void ReleaseScreen::run()
{
	result_.clear();
	done_ = false;
	report("");
	rl::Settings s = collect();
	s.force = force_;
	auto res = std::make_shared<rl::Result>();
	host().jobs().start([res, s, dir = krt::toPath(base())](krt::Progress& p) { *res = rl::run(s, dir, p); },
		[this, res](const krt::JobResult& r) {
			if (!r.ok || !res->ok) return report("失敗しました: " + (r.ok ? res->message : r.error), Tone::Bad);
			result_ = res->notes;
			for (const auto& o : res->outputs) result_.push_back("作ったファイル: " + o);
			done_ = true;
			report("作成しました", Tone::Ok);
		});
}

void ReleaseScreen::press(const std::string& id)
{
	auto tail = [&](const char* head) { return id.rfind(head, 0) == 0 ? id.substr(std::string(head).size()) : std::string(); };
	const std::string from = base();
	auto at = [&](const TextField& f) {   // ダイアログを開く場所 (相対パスは設定ファイルから)
		const fs::path p = krt::toPath(value(f));
		return p.empty() ? from : krt::fromPath(p.is_relative() && !from.empty() ? krt::toPath(from) / p : p);
	};
	if (id == "save") save();
	else if (id == "inspect") inspect();
	else if (id == "run") run();
	else if (id == "browse:open") host().pickFile("open", value(file_));
	else if (id == "browse:exe") host().pickFile("exe", at(exe_));
	else if (id == "browse:output") host().pickSave("output", at(output_));
	else if (id == "browse:icon") host().pickFile("icon", at(icon_));
	else if (id == "browse:data") host().pickFile("data", at(data_));
	else if (id == "browse:rpf") host().pickFile("rpf", at(rpf_));
	else if (id == "browse:signKey") host().pickFile("signKey", at(signKey_));
	else if (id == "dataDir") host().pickFolder("data", at(data_));
	else if (id == "addOption") {
		options_.emplace_back();
		host().focus("option:" + std::to_string(options_.size() - 1));
	} else if (const std::string n = tail("remove:"); !n.empty()) {
		options_.erase(options_.begin() + std::stoi(n));
		if (options_.empty()) options_.emplace_back();
	}
}

void ReleaseScreen::submit(const std::string& id)
{
	if (host().jobs().running()) return;
	if (id == "exe") inspect();
	else if (id.rfind("option:", 0) == 0) {   // 改行のつもりなので、次の行を足す
		const size_t n = (size_t)std::stoi(id.substr(7)) + 1;
		options_.emplace(options_.begin() + (std::ptrdiff_t)n);
		host().focus("option:" + std::to_string(n));
	}
}

bool ReleaseScreen::pastedLines(const std::string& id, const std::vector<std::string>& lines)
{
	if (id.rfind("option:", 0) != 0) return false;
	size_t n = (size_t)std::stoi(id.substr(7));
	options_[n].insert(lines[0]);
	for (size_t i = 1; i < lines.size(); ++i) {
		options_.emplace(options_.begin() + (std::ptrdiff_t)++n);
		options_[n].set(lines[i]);
	}
	host().focus("option:" + std::to_string(n));
	return true;
}

void ReleaseScreen::picked(const std::string& id, const std::vector<std::string>& paths)
{
	if (host().jobs().running()) return;
	if (id == "open") return load(paths[0]);
	const std::map<std::string, TextField*> fields = { { "exe", &exe_ }, { "output", &output_ }, { "icon", &icon_ },
	                                                   { "data", &data_ }, { "rpf", &rpf_ }, { "signKey", &signKey_ } };
	fields.at(id)->set(paths[0]);
	if (id == "exe") inspect();
}

void ReleaseScreen::dropped(const std::string& path)
{
	if (host().jobs().running()) return;
	std::string ext = krt::fromPath(krt::toPath(path).extension());
	std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	if (ext == ".json") load(path);
	else if (ext == ".exe") { exe_.set(path); inspect(); }
	else if (ext == ".ico") icon_.set(path);
}
