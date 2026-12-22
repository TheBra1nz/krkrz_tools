// krkrsign の画面と、CLI と共通の鍵ファイルの扱い
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "krt/gui/FileList.h"
#include "krt/gui/Screen.h"
#include "krt/sig/Signature.h"

namespace signtool {

const char* statusLabel(krt::sig::Status s);
bool readKey(const std::string& file, std::string& text, std::string& err);
/// 鍵を 2 つのファイルへ書く (既にあれば overwrite のときだけ上書き)
bool saveKeys(const krt::sig::KeyPair& kp, const std::filesystem::path& pub, const std::filesystem::path& priv,
              bool overwrite, std::string& err);

} // namespace signtool

class SignScreen : public krt::gui::Screen {
public:
	/// key = --key で渡された鍵 (署名・確認の欄に入れておく)
	explicit SignScreen(const std::string& key);

	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void changed(const std::string& id) override;
	void cell(const std::string& id, int row, int col, int choice) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;

private:
	enum Page { Keygen, Sign, Verify };
	struct Entry { std::string label, message; krt::gui::Tone tone; };
	/// 署名と確認は同じ形の画面
	struct Task {
		krt::gui::TextField key;
		krt::gui::FileList  files;
		std::vector<Entry>  results;   // files と同じ順。空なら未実行
	};
	Task& task() { return page_ == Sign ? sign_ : verify_; }

	void buildKeygen(krt::gui::View& v, bool idle);
	void buildTask(krt::gui::View& v, bool idle);
	void generate();
	void save();
	void run();
	void report(const std::string& text, krt::gui::Tone tone = krt::gui::Tone::Muted) { status_ = text; tone_ = tone; }

	int                 page_ = Keygen;
	int                 bits_ = 0;
	krt::sig::KeyPair   keys_;
	krt::gui::TextField saveDir_, publicName_, privateName_;
	bool                overwrite_ = false;
	Task                sign_, verify_;
	bool                done_ = false;
	std::string         status_;
	krt::gui::Tone      tone_ = krt::gui::Tone::Muted;
};
