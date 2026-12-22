// krkrimg の処理 (CLI と画面で共通)
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "krt/app/Json.h"
#include "krt/app/Progress.h"

namespace imagetool {

struct ConvertSettings {
	std::string opaque = "tlg5";       ///< 不透明な画像の形式
	std::string alpha = "tlg5";        ///< 透明部分のある画像の形式 (sep = メイン/マスク分離)
	std::string sepMain = "jpg";
	std::string sepMask = "jpg";
	int         quality = 90;          ///< 不透明な画像の JPEG
	int         mainQuality = 90;      ///< 分離形式のメイン
	int         maskQuality = 90;      ///< 分離形式のマスク
	std::string transparent = "remove";
	bool        inputAddAlpha = false;
	bool        addAlpha = false;
	std::string outDir;
	bool        force = false;
};

struct LayerSettings {
	std::string format = "png";
	bool        hidden = false;
};

/// 形式などの指定が正しいか。間違いがあれば説明を返す
std::string checkSettings(const ConvertSettings& c);
/// 1 ファイルを変換する。結果は JSON (path / outputs / kind / mode / ok / message)
krt::Json convertOne(const std::filesystem::path& src, const ConvertSettings& cs, krt::Progress& p);
/// PSD / CLIP のレイヤを書き出す。結果は JSON (path / folder / count / ok / message)
krt::Json exportLayers(const std::filesystem::path& src, const ConvertSettings& cs, const LayerSettings& ls, krt::Progress& p);
/// 分離形式のマスク画像 (他の入力のマスク) を一覧から外す
std::vector<std::string> dropMaskInputs(const std::vector<std::string>& files, std::vector<std::string>* skipped);

} // namespace imagetool
