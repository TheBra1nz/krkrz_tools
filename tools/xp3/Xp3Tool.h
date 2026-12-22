// krkrxp3 の処理のうち、CLI と画面で共通のもの
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "krt/app/Json.h"
#include "krt/app/Progress.h"
#include "krt/xp3/Xp3.h"

namespace xp3tool {

/// 出力先の既定 («フォルダ名.xp3»)
std::filesystem::path defaultOutput(const std::filesystem::path& dir);
/// 展開して書き出す。protected は飛ばす。{ entries: [{ name, status, message }], ok, protected, failed }
krt::Json extractAll(const krt::xp3::Archive& arc, const std::filesystem::path& dir, krt::Progress& p);
/// 全ファイルを読んで確かめる。{ ok, broken, errors: [{ name, message }] }
krt::Json verifyAll(const krt::xp3::Archive& arc, krt::Progress& p);

/// フォルダの中の拡張子と、そのフォルダでの既定の設定
struct Scan {
	struct Ext { std::string ext; long long count = 0, bytes = 0; krt::xp3::Action action = krt::xp3::Action::Store; };
	std::vector<Ext>      exts;
	krt::xp3::PackOptions options;
	std::string           rpf;       ///< 読んだプロファイル (無ければ空)
	std::string           rpfError;  ///< プロファイルはあるが読めなかったわけ
	std::string           output;
};
/// 開けなければ例外
Scan scan(const std::filesystem::path& dir);

} // namespace xp3tool
