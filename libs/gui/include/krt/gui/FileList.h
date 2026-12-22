//---------------------------------------------------------------------------
// FileList — 処理するファイルの一覧 (追加・重複の除去・1 つずつ外す)
//---------------------------------------------------------------------------
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace krt::gui {

class FileList {
public:
	/// 無いものだけ足す。足したら true
	bool add(const std::vector<std::string>& files)
	{
		const size_t before = files_.size();
		for (const auto& f : files)
			if (std::find(files_.begin(), files_.end(), f) == files_.end()) files_.push_back(f);
		return files_.size() != before;
	}
	void remove(int n) { if (n >= 0 && n < (int)files_.size()) files_.erase(files_.begin() + n); }
	void clear() { files_.clear(); }
	bool empty() const { return files_.empty(); }
	int  size() const { return (int)files_.size(); }
	const std::string& operator[](int n) const { return files_[(size_t)n]; }
	const std::vector<std::string>& all() const { return files_; }
	/// 次に選ぶときに開く場所
	std::string last() const { return files_.empty() ? std::string() : files_.back(); }

private:
	std::vector<std::string> files_;
};

/// パスの最後の名前 / その前まで (区切りは '/' に揃えてあるもの)
inline std::string baseName(const std::string& p) { return p.substr(p.find_last_of("/\\") + 1); }
inline std::string dirName(const std::string& p)
{
	const size_t n = p.find_last_of("/\\");
	return n == std::string::npos ? std::string() : p.substr(0, n);
}

} // namespace krt::gui
