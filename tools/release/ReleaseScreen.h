// krkrrelease の画面
#pragma once
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "krt/gui/Screen.h"
#include "krt/release/Release.h"

class ReleaseScreen : public krt::gui::Screen {
public:
	/// file = 引数で渡された release.json (無ければ空)
	explicit ReleaseScreen(const std::string& file);

	void opened() override;
	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void submit(const std::string& id) override;
	bool pastedLines(const std::string& id, const std::vector<std::string>& lines) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	krt::release::Settings collect() const;
	void apply(const krt::release::Settings& s);
	std::string base() const;   ///< 相対パスの基準 (設定ファイルのフォルダ)
	void load(const std::string& file);
	void save();
	void inspect();
	void run();
	void setOptions(const std::string& text);
	std::string options() const;
	void report(const std::string& text, krt::gui::Tone tone = krt::gui::Tone::Muted) { status_ = text; tone_ = tone; }

	krt::gui::TextField file_, exe_, output_, icon_, data_, rpf_, dataName_, signKey_;
	bool                setOptions_ = false, force_ = false;
	std::deque<krt::gui::TextField>            options_;    // 1 行に 1 つ
	bool                                       newline_ = true;   // 最後に改行があるか (読んだとおりに書く)
	std::map<std::string, krt::gui::TextField> version_;
	std::vector<std::pair<std::string, std::string>> otherVersion_;   // 画面に無い項目 (そのまま書く)
	std::vector<std::string>                   securityKeys_;   // exe にある項目
	std::map<std::string, int>                 security_;       // 選択の番号 (0 = 変えない、n = 値 n-1)
	int                                        dataMode_ = 1;

	bool                  inspected_ = false;
	std::string           inspectError_;
	krt::release::ExeInfo info_;

	std::vector<std::string> result_;
	bool                     done_ = false;
	std::string              status_;
	krt::gui::Tone           tone_ = krt::gui::Tone::Muted;
};
