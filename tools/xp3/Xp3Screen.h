// krkrxp3 の画面
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Xp3Tool.h"
#include "krt/gui/Screen.h"

class Xp3Screen : public krt::gui::Screen {
public:
	/// args の先頭が xp3 / exe なら «中身を見る»、フォルダなら «作成» で開く
	explicit Xp3Screen(const std::vector<std::string>& args);

	void opened() override;
	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void changed(const std::string& id) override;
	void submit(const std::string& id) override;
	void cell(const std::string& id, int row, int col, int choice) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	enum Page { Pack, Browse };
	struct Mark { std::string text, message; krt::gui::Tone tone = krt::gui::Tone::Normal; };

	void buildPack(krt::gui::View& v, bool idle);
	void buildBrowse(krt::gui::View& v, bool idle);
	void scan();
	void pack();
	void open();
	void check(bool extract);
	void openPath(const std::string& path);
	void report(const std::string& text, krt::gui::Tone tone = krt::gui::Tone::Muted) { status_ = text; tone_ = tone; }

	int page_ = Pack;
	// 作成
	krt::gui::TextField dir_, out_, limit_;
	std::string         scanned_;   // 調べ終えたフォルダ
	xp3tool::Scan       scan_;
	bool                doLimit_ = true, compressIndex_ = true, protect_ = false, saveRpf_ = false;
	// 中身を見る
	krt::gui::TextField file_, extractDir_;
	std::string         autoDir_;   // こちらで入れた展開先 (書き換えられていなければ、次のファイルに合わせて変える)
	std::shared_ptr<const krt::xp3::Archive> archive_;
	std::string         opened_;
	std::vector<Mark>   marks_;     // entries と同じ順

	bool           done_ = false;
	std::string    status_;
	krt::gui::Tone tone_ = krt::gui::Tone::Muted;
};
