// krkrimg の画面
#pragma once
#include <set>
#include <string>
#include <vector>

#include "krt/gui/FileList.h"
#include "krt/gui/InfoCache.h"
#include "krt/gui/Screen.h"

class ImageScreen : public krt::gui::Screen {
public:
	explicit ImageScreen(const std::vector<std::string>& files);

	void opened() override { filesChanged(); }
	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void changed(const std::string& id) override;
	void cell(const std::string& id, int row, int col, int choice) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	struct Info { std::string error, format, width, height, transparent, note; };
	struct Result { std::string path, label, message; krt::gui::Tone tone; };

	bool busy() { return host().jobs().running() && !info_.loading(); }
	void filesChanged();
	void run();
	void report(const std::string& text, krt::gui::Tone tone = krt::gui::Tone::Muted) { status_ = text; tone_ = tone; }

	krt::gui::FileList        files_;
	std::set<std::string>     masks_;   // ほかの画像のマスクとして読むもの
	krt::gui::InfoCache<Info> info_;
	int                       opaque_ = 0, alpha_ = 0, sepMain_ = 0, sepMask_ = 0, transparent_ = 0;
	krt::gui::TextField       quality_, mainQuality_, maskQuality_, outDir_;
	bool                      inputAddAlpha_ = false, addAlpha_ = false, force_ = false;

	std::vector<Result> results_;
	bool                done_ = false;
	std::string         status_;
	krt::gui::Tone      tone_ = krt::gui::Tone::Muted;
};
