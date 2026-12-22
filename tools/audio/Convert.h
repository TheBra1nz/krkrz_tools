// krkraudio の処理 (CLI と画面で共通)
#pragma once
#include <filesystem>
#include <string>

#include "krt/app/Json.h"
#include "krt/app/Progress.h"

namespace audiotool {

struct ConvertSettings {
	std::string to;              ///< ogg / opus / wav
	std::string outDir;
	double      quality = 0.4;   ///< Vorbis
	int         bitrate = 0;     ///< Opus kbps
	int         bits = 16;       ///< WAV
	double      gain = 0.0;
	bool        hasNormalize = false;
	double      normalize = -18.0;
	bool        replayGain = false;
	bool        force = false;
};

/// 1 ファイルを変換する。結果は JSON (path / output / ok / message ほか)
krt::Json convertOne(const std::filesystem::path& src, const ConvertSettings& cs, krt::Progress& p);
/// 統合ラウドネスとピークを測る。結果は JSON (path / ok / lufs / peak / replayGainDb / message)
krt::Json loudnessOne(const std::filesystem::path& src);
/// 口パク用の音量 (JSON / CSV の文字列)
bool lipsyncText(const std::filesystem::path& src, double fps, const std::string& format, std::string& out, std::string& err);

} // namespace audiotool
