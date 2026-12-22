// krkraudio の画面
#pragma once
#include <string>
#include <vector>

#include "krt/app/Json.h"
#include "krt/gui/FileList.h"
#include "krt/gui/InfoCache.h"
#include "krt/gui/Screen.h"

class AudioScreen : public krt::gui::Screen {
public:
	explicit AudioScreen(const std::vector<std::string>& files);

	void opened() override { loadInfo(); }
	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void changed(const std::string& id) override;
	void cell(const std::string& id, int row, int col, int choice) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	enum Page { Convert, Loudness, Lipsync };
	struct Info { std::string error, format, rate, channels, seconds, gain, sli; };
	struct Result { std::string path, label, message; krt::gui::Tone tone; };

	void buildConvert(krt::gui::View& v, bool edit, bool idle);
	void buildLipsync(krt::gui::View& v, bool edit, bool idle);
	/// 変換などが動いている (情報を読んでいるだけなら false)
	bool busy() { return host().jobs().running() && !info_.loading(); }
	void loadInfo();
	void run(bool loudness);
	void lipsync();
	void clearResult();
	void report(const std::string& text, krt::gui::Tone tone = krt::gui::Tone::Muted) { status_ = text; tone_ = tone; }

	krt::gui::FileList        files_;
	krt::gui::InfoCache<Info> info_;
	int                       page_ = Convert;
	// 変換
	int                 to_ = 0, bits_ = 0;
	krt::gui::TextField quality_, bitrate_, gain_, normalize_, outDir_;
	bool                doNormalize_ = false, replayGain_ = false, force_ = false;
	// 口パク
	krt::gui::TextField      fps_, lipOut_;
	int                      lipFormat_ = 0;
	std::string              lipText_;
	std::vector<std::string> lipLines_;

	std::vector<Result> results_;
	bool                done_ = false;
	std::string         status_;
	krt::gui::Tone      tone_ = krt::gui::Tone::Muted;
};
