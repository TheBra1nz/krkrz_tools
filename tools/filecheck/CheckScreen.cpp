#include "CheckScreen.h"

#include <memory>

#include "krt/app/Text.h"

using krt::gui::Cell;
using krt::gui::Tone;

CheckScreen::CheckScreen(filecheck::Config cfg, std::string keyError, const std::filesystem::path& root)
	: cfg_(std::move(cfg)), keyError_(std::move(keyError))
{
	root_.set(krt::fromPath(root));
}

void CheckScreen::build(krt::gui::View& v)
{
	const bool running = host().jobs().running();
	const bool ready = keyError_.empty() && !running;

	v.title(cfg_.caption);
	v.text(cfg_.notice);
	if (!keyError_.empty())
		v.text("公開鍵を読めません: " + keyError_ +
		       "\n(実行ファイルと同じ名前の .ini を置くか、--key で指定してください)", Tone::Bad);

	v.beginRow();
	v.field("root", root_, !running);
	v.button("browse", "参照…", !running);
	v.endRow();

	v.beginRow();
	v.button("check", "チェック", ready, true);
	v.button("cancel", "中断", running && !host().jobs().canceling());
	v.button("copy", "結果をコピー", hasReport_ && !running);
	if (hasReport_) {
		v.label("正常 " + std::to_string(report_.ok) + " / 破損 " + std::to_string(report_.broken) + " / エラー " +
		        std::to_string(report_.error) + (report_.canceled ? " (中断)" : ""),
		        report_.broken ? Tone::Bad : report_.error || report_.canceled ? Tone::Warn : Tone::Ok);
	}
	v.endRow();

	jobStatus(v, hasReport_ && !report_.canceled, status_);

	v.table("rows", { { "名前", 0, false, 3 }, { "状態", 72 }, { "サイズ", 92, true }, { "更新日時", 160 }, { "メッセージ", 0, false, 2 } },
	        (int)report_.entries.size(), [this](int row, int col) -> Cell {
		const auto& e = report_.entries[(size_t)row];
		switch (col) {
		case 0:  return { e.path };
		case 1:  return { filecheck::statusLabel(e.status), e.status == "ok" ? Tone::Ok : e.status == "broken" ? Tone::Bad : Tone::Warn };
		case 2:  return { krt::formatSize(e.size) };
		case 3:  return { krt::formatTime(e.mtime) };
		default: return { e.message, Tone::Muted };
		}
	});
}

void CheckScreen::start()
{
	report_ = filecheck::Report();
	hasReport_ = false;
	status_.clear();
	auto rep = std::make_shared<filecheck::Report>();
	host().jobs().start(
		[rep, root = krt::toPath(krt::trim(root_.text())), key = cfg_.publicKey](krt::Progress& p) {
			*rep = filecheck::run(root, key, p);
		},
		[this, rep](const krt::JobResult& r) {
			if (!r.ok) {
				status_ = "チェックできませんでした: " + r.error;
				return;
			}
			report_ = std::move(*rep);
			hasReport_ = true;
			if (report_.canceled) status_ = "中断しました";
			else if (report_.entries.empty())
				status_ = "チェックの対象になるファイル (.sig のあるファイル / 署名付きの exe) がありませんでした。";
		});
}

void CheckScreen::press(const std::string& id)
{
	if (id == "browse") host().pickFolder("root", root_.text());
	else if (id == "check") start();
	else if (id == "cancel") host().jobs().cancel();
	else if (id == "copy") {
		status_ = host().copyText(filecheck::toTsv(report_)) ? "結果をクリップボードにコピーしました。"
		                                                     : "クリップボードにコピーできませんでした。";
	}
}

void CheckScreen::submit(const std::string&)
{
	if (keyError_.empty() && !host().jobs().running()) start();
}

void CheckScreen::picked(const std::string&, const std::vector<std::string>& paths) { root_.set(paths[0]); }

void CheckScreen::dropped(const std::string& path)
{
	if (host().jobs().running()) return;
	// ファイルなら、その入っているフォルダ
	const std::filesystem::path p = krt::toPath(path);
	std::error_code ec;
	root_.set(krt::fromPath(std::filesystem::is_directory(p, ec) ? p : p.parent_path()));
}
