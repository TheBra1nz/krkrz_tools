//---------------------------------------------------------------------------
// CommandLine — ツールのコマンドラインの解析
//
//   krt::CommandLine cl({ "krkrcheck", "ファイル破損チェックツール", "0.1.0" });
//   cl.addOption({ "key", "FILE", "公開鍵ファイル", ... });
//   if (!cl.parse(argc, argv)) return cl.exitCode();
//   if (cl.cli()) return runCli(...);        // 画面を出さずに処理して終わる
//   return krt::gui::run(cl, screen);        // libs/gui
//
// - オプションは --name / --name=value (値を空白で区切る書き方は無い)
// - 共通のオプション: --cli / --help / --version と、画面の確認用の --snapshot / --step / --view
//---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace krt {

struct ToolInfo {
	std::string id;        ///< 実行ファイル名と同じ短い名前 (krkrcheck)
	std::string title;     ///< 画面に出す名前
	std::string version;
};

struct OptionSpec {
	std::string name;      ///< "--" 無しの名前
	std::string valueHint; ///< 空なら値なし ("FILE" 等)
	std::string help;
	std::function<bool(const std::string& value)> apply;   ///< false でエラー
};

/// main の引数を UTF-8 で返す ([0] は実行ファイル名)。Windows ではコンソールの出力も UTF-8 にする
std::vector<std::string> utf8Args(int argc, char** argv);

class CommandLine {
public:
	explicit CommandLine(ToolInfo info);

	const ToolInfo& info() const { return info_; }
	/// 独自オプションを足す (parse より前に)
	void addOption(OptionSpec spec) { custom_.push_back(std::move(spec)); }
	/// 解析する。false = 終了する (--help など)。終了コードは exitCode()
	bool parse(int argc, char** argv);
	int  exitCode() const { return exitCode_; }

	/// --cli が付いていたか
	bool cli() const { return cli_; }
	/// オプション以外の引数 (UTF-8)
	const std::vector<std::string>& args() const { return args_; }

	// 画面の確認用 (libs/gui が見る)
	const std::string& snapshot() const { return snapshot_; }
	const std::vector<std::string>& steps() const { return steps_; }
	int viewWidth() const { return viewWidth_; }
	int viewHeight() const { return viewHeight_; }

private:
	void printHelp() const;

	ToolInfo                 info_;
	std::vector<OptionSpec>  common_, custom_;
	std::vector<std::string> args_, steps_;
	std::string              snapshot_;
	int                      viewWidth_ = 0, viewHeight_ = 0;   ///< 0 = 既定の大きさ
	bool                     cli_ = false;
	int                      exitCode_ = 0;
};

} // namespace krt
