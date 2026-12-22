// 音声と .sli の読み書き・検査・書き出し (CLI と画面で共通)
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "krt/audio/Audio.h"
#include "krt/loop/Player.h"
#include "krt/loop/Sli.h"

namespace krt {
class Progress;
}

namespace looptool {

/// «音声ファイル.sli»
std::filesystem::path sliPathOf(const std::filesystem::path& audio);

/// 音声を読む。Opus のヘッダゲインは本体が常に掛けるので、聞く音に合わせて掛けておく
bool loadAudio(const std::string& file, krt::audio::Pcm& pcm, krt::audio::Info& info, std::string& err);
/// .sli を読む。無ければ true で found = false
bool loadSli(const std::string& audio, krt::loop::Sli& sli, bool& found, std::string& err);
/// .sli を書く。本体と同じ規則で読み直せるものだけを書く
bool saveSli(const std::string& audio, const krt::loop::Sli& sli, std::string& err);

/// .sli の内容を音声の長さに照らして調べる。問題の一覧を返す
std::vector<std::string> checkSli(const krt::loop::Sli& s, int64_t frames);

struct RenderOptions {
	int64_t start = 0;       ///< 始める位置
	int64_t frames = 0;      ///< 作る長さ
	bool    looping = false; ///< 末尾で先頭へ戻る
	int     flags[krt::loop::kFlags] = {};
};
/// リンクをたどって再生した音を作る。先に終わったら短くなる。jumps = 飛んだ回数
krt::audio::Pcm render(const krt::audio::Pcm& src, const krt::loop::Sli& sli, const RenderOptions& opt,
                       int& jumps, krt::Progress* progress);

bool writeWav(const krt::audio::Pcm& pcm, const std::string& out, int bits, bool overwrite,
              krt::Progress* progress, std::string& err);

} // namespace looptool
