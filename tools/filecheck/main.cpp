//---------------------------------------------------------------------------
// krkrcheck — ファイル破損チェックツール
//
//   krkrcheck                      … 画面を開く (対象 = 実行ファイルのフォルダ)
//   krkrcheck <フォルダ>            … 画面を開く (対象フォルダを指定)
//   krkrcheck --cli [<フォルダ>] [--key=<ファイル>] [--json|--tsv] [--quiet]
//
// 公開鍵と画面の文言は «実行ファイル名.ini» から読む (吉里吉里2 の
// ファイル破損チェックツールの ini をそのまま使える)。--key= で別の
// ファイル (ini でも PEM 単体でもよい) を指定できる。
//
// CLI の終了コード: 0 = すべて正常 / 1 = 破損あり / 2 = 検証できないファイルあり・失敗
//---------------------------------------------------------------------------
#include <cstdio>

#include "CheckScreen.h"
#include "FileCheck.h"
#include "krt/app/CommandLine.h"
#include "krt/app/Progress.h"
#include "krt/app/Text.h"

namespace fs = std::filesystem;

#ifndef KRT_VERSION
#define KRT_VERSION "0.1.0"
#endif

namespace {

struct Settings {
	std::string keyFile;     ///< --key
	bool        json = false;
	bool        tsv = false;
	bool        quiet = false;
};

fs::path resolveRoot(const std::vector<std::string>& args)
{
	if (!args.empty()) return krt::toPath(args.front());
	return krt::selfPath().parent_path();
}

bool loadSettingsConfig(const Settings& s, filecheck::Config& cfg, std::string& err)
{
	const fs::path ini = s.keyFile.empty() ? filecheck::defaultConfigPath() : krt::toPath(s.keyFile);
	return filecheck::loadConfig(ini, cfg, err);
}

int runCli(const Settings& s, const fs::path& root)
{
	filecheck::Config cfg;
	std::string err;
	std::error_code ec;
	if (s.keyFile.empty() && !fs::exists(filecheck::defaultConfigPath(), ec)) {
		std::fprintf(stderr,
			"error: 公開鍵がありません。«%s» (実行ファイルと同じフォルダ) を置くか、--key=<ini または PEM> を指定してください\n"
			"usage: krkrcheck --cli [<フォルダ>] [--key=<ファイル>] [--json|--tsv] [--quiet]\n",
			krt::fromPath(filecheck::defaultConfigPath()).c_str());
		return 2;
	}
	if (!loadSettingsConfig(s, cfg, err)) {
		std::fprintf(stderr, "error: %s\n", err.c_str());
		return 2;
	}
	krt::ConsoleProgress progress(s.quiet);
	filecheck::Report rep;
	try {
		rep = filecheck::run(root, cfg.publicKey, progress);
	} catch (const std::exception& e) {
		progress.finish();
		std::fprintf(stderr, "error: %s\n", e.what());
		return 2;
	}
	progress.finish();

	if (s.json) {
		std::printf("%s\n", filecheck::toJson(rep).dump(1).c_str());
	} else if (s.tsv) {
		std::printf("%s", filecheck::toTsv(rep).c_str());
	} else {
		std::printf("正常 %d / 破損 %d / エラー %d (対象 %zu / 全ファイル %lld)\n",
		            rep.ok, rep.broken, rep.error, rep.entries.size(), (long long)rep.allFiles);
	}
	if (rep.broken) return 1;
	if (rep.error || rep.canceled) return 2;
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	krt::CommandLine cl({ "krkrcheck", "ファイル破損チェックツール", KRT_VERSION });
	Settings s;
	cl.addOption({ "key", "FILE", "公開鍵 (ini または PEM)。既定は «実行ファイル名.ini»",
	               [&s](const std::string& v) { s.keyFile = v; return true; } });
	cl.addOption({ "json", "", "結果を JSON で出す (--cli)",
	               [&s](const std::string&) { s.json = true; return true; } });
	cl.addOption({ "tsv", "", "結果を TSV で出す (--cli)",
	               [&s](const std::string&) { s.tsv = true; return true; } });
	cl.addOption({ "quiet", "", "進捗を出さない (--cli)",
	               [&s](const std::string&) { s.quiet = true; return true; } });
	if (!cl.parse(argc, argv)) return cl.exitCode();

	const fs::path root = resolveRoot(cl.args());
	if (cl.cli()) return runCli(s, root);

	filecheck::Config cfg;
	std::string err;
	loadSettingsConfig(s, cfg, err);   // 鍵を読めなくても画面は開き、わけを表示する
	CheckScreen screen(std::move(cfg), std::move(err), root);
	return krt::gui::run(cl, screen);
}
