//---------------------------------------------------------------------------
// krkrcheck の画面
//---------------------------------------------------------------------------
#pragma once
#include <string>

#include "FileCheck.h"
#include "krt/gui/Screen.h"

class CheckScreen : public krt::gui::Screen {
public:
	/// keyError: 公開鍵 (cfg) を読めなかったわけ。空なら読めている
	CheckScreen(filecheck::Config cfg, std::string keyError, const std::filesystem::path& root);

	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void submit(const std::string& id) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	void start();

	filecheck::Config   cfg_;
	std::string         keyError_;
	krt::gui::TextField root_;
	filecheck::Report   report_;
	bool                hasReport_ = false;
	std::string         status_;
};
