//---------------------------------------------------------------------------
// krkraudio — 音声フォーマットコンバータ
//
//   krkraudio                                         … 画面を開く
//   krkraudio --cli info     <ファイル>...
//   krkraudio --cli convert  <ファイル>... --to=ogg|opus|wav [--out=DIR]
//                            [--quality=Q] [--bitrate=KBPS] [--bits=16|24|32]
//                            [--gain=DB] [--normalize=LUFS] [--replaygain] [--force]
//   krkraudio --cli loudness <ファイル>...
//   krkraudio --cli lipsync  <ファイル> [--fps=30] [--format=json|csv] [--out=FILE]
//
// 入力は WAV / Ogg Vorbis / Ogg Opus。«ファイル.sli» (ループ情報) があれば変換先にも
// 書き出す (Opus は 48kHz なので、サンプルレートが変わるときは位置を換算する)。
//
// 音量の扱い:
//   --gain=DB       音量を変える。Opus はヘッダゲイン (波形は変えない。本体は常に適用)、
//                   Vorbis / WAV は波形に焼き込む
//   --normalize=L   統合ラウドネスが L LUFS になるよう --gain に加算する
//   --replaygain    Vorbis に REPLAYGAIN_TRACK_GAIN / PEAK を書く
//                   (本体を -ogg_rg=track で起動したときだけ効く)
//   Opus を Opus 以外へ変換するときは、元のヘッダゲインを波形に焼き込む。
//
// CLI の終了コード: 0 = 成功 / 2 = 失敗
//---------------------------------------------------------------------------
#include <cstdio>

#include "AudioScreen.h"
#include "Convert.h"
#include "krt/app/CommandLine.h"
#include "krt/app/Json.h"
#include "krt/app/Progress.h"
#include "krt/app/Text.h"
#include "krt/audio/Audio.h"

namespace fs = std::filesystem;
using krt::Json;
namespace au = krt::audio;
using namespace audiotool;

#ifndef KRT_VERSION
#define KRT_VERSION "0.1.0"
#endif

namespace {

struct Settings {
	ConvertSettings conv;
	double      fps = 30.0;
	std::string lipFormat = "json";
	std::string out;
	bool        json = false;
	bool        quiet = false;
};

Json infoJson(const std::string& path, const au::Info& in)
{
	Json o = Json::object();
	o.set("path", Json(path));
	o.set("format", Json(au::formatName(in.format)));
	o.set("sampleRate", Json(in.sampleRate));
	o.set("channels", Json(in.channels));
	o.set("frames", Json((long long)in.frames));
	o.set("seconds", Json(in.seconds()));
	if (in.format == au::Format::Wav) {
		o.set("bits", Json(in.bitsPerSample));
		o.set("float", Json(in.floatSamples));
	}
	if (in.format == au::Format::Opus) o.set("headerGainDb", Json(in.opusHeaderGainQ8 / 256.0));
	if (in.format == au::Format::Vorbis) o.set("nominalBitrate", Json(in.nominalBitrate));
	Json tags = Json::object();
	for (const auto& [k, v] : in.tags) tags.set(k, Json(v));
	o.set("tags", std::move(tags));
	return o;
}

int runCli(const Settings& s, const std::vector<std::string>& args)
{
	if (args.size() < 2) {
		std::fprintf(stderr, "usage: krkraudio --cli info|convert|loudness|lipsync <ファイル>... (--help 参照)\n");
		return 2;
	}
	const std::string cmd = args[0];
	const std::vector<std::string> files(args.begin() + 1, args.end());
	krt::ConsoleProgress progress(s.quiet);
	int rc = 0;
	Json arr = Json::array();

	if (cmd == "info") {
		for (const auto& f : files) {
			au::Pcm pcm;
			au::Info info;
			std::string err;
			if (!au::decode(krt::toPath(f), pcm, info, err)) { std::fprintf(stderr, "error: %s: %s\n", f.c_str(), err.c_str()); rc = 2; continue; }
			const Json o = infoJson(f, info);
			if (s.json) { arr.push(o); continue; }
			std::printf("%s: %s %d Hz %d ch %.3f 秒 (%llu サンプル)", f.c_str(), au::formatName(info.format),
			            info.sampleRate, info.channels, info.seconds(), (unsigned long long)info.frames);
			if (info.format == au::Format::Opus) std::printf(" ヘッダゲイン %+.2f dB", info.opusHeaderGainQ8 / 256.0);
			if (info.format == au::Format::Wav) std::printf(" %dbit%s", info.bitsPerSample, info.floatSamples ? " float" : "");
			std::printf("\n");
			for (const auto& [k, v] : info.tags) std::printf("    %s=%s\n", k.c_str(), v.c_str());
		}
	} else if (cmd == "convert") {
		for (const auto& f : files) {
			const Json r = convertOne(krt::toPath(f), s.conv, progress);
			progress.finish();
			if (!r["ok"].asBool()) rc = 2;
			if (s.json) { arr.push(r); continue; }
			if (r["ok"].asBool()) {
				std::printf("変換\t%s\t→ %s", f.c_str(), r["output"].asStr().c_str());
				if (r.has("sli")) std::printf("\t(.sli%s)", r.has("sliRescaled") ? (" " + r["sliRescaled"].asStr()).c_str() : "");
				std::printf("\n");
			} else {
				std::printf("失敗\t%s\t%s\n", f.c_str(), r["message"].asStr().c_str());
			}
		}
	} else if (cmd == "loudness") {
		for (const auto& f : files) {
			const Json r = loudnessOne(krt::toPath(f));
			if (!r["ok"].asBool()) rc = 2;
			if (s.json) { arr.push(r); continue; }
			if (r["ok"].asBool())
				std::printf("%s: %.2f LUFS / ピーク %.4f / ReplayGain %+.2f dB\n", f.c_str(),
				            r["lufs"].asReal(), r["peak"].asReal(), r["replayGainDb"].asReal());
			else std::printf("%s: %s\n", f.c_str(), r["message"].asStr().c_str());
		}
	} else if (cmd == "lipsync") {
		std::string text, err;
		if (!lipsyncText(krt::toPath(files[0]), s.fps, s.lipFormat, text, err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 2; }
		if (s.out.empty()) std::printf("%s", text.c_str());
		else if (!krt::writeFile(krt::toPath(s.out), text)) { std::fprintf(stderr, "error: 書き込めません\n"); return 2; }
		return 0;
	} else {
		std::fprintf(stderr, "error: 不明なコマンド: %s\n", cmd.c_str());
		return 2;
	}
	if (s.json) std::printf("%s\n", arr.dump(1).c_str());
	return rc;
}

} // namespace

int main(int argc, char** argv)
{
	krt::CommandLine tool({ "krkraudio", "音声フォーマットコンバータ", KRT_VERSION });
	Settings s;
	auto num = [](const std::string& v, double& d) { char* e; d = std::strtod(v.c_str(), &e); return e != v.c_str(); };
	tool.addOption({ "to", "FORMAT", "変換先 ogg / opus / wav (convert)",
	                 [&s](const std::string& v) { s.conv.to = v; return true; } });
	tool.addOption({ "out", "PATH", "convert: 出力フォルダ / lipsync: 出力ファイル",
	                 [&s](const std::string& v) { s.conv.outDir = v; s.out = v; return true; } });
	tool.addOption({ "quality", "Q", "Vorbis の品質 -0.1 .. 1.0 (既定 0.4)",
	                 [&s, num](const std::string& v) { return num(v, s.conv.quality); } });
	tool.addOption({ "bitrate", "KBPS", "Opus のビットレート (既定: 自動)",
	                 [&s](const std::string& v) { s.conv.bitrate = std::atoi(v.c_str()); return s.conv.bitrate >= 0; } });
	tool.addOption({ "bits", "N", "WAV のビット数 16 / 24 / 32 (float)",
	                 [&s](const std::string& v) { s.conv.bits = std::atoi(v.c_str()); return true; } });
	tool.addOption({ "gain", "DB", "音量を変える (Opus はヘッダゲイン、ほかは波形に焼き込み)",
	                 [&s, num](const std::string& v) { return num(v, s.conv.gain); } });
	tool.addOption({ "normalize", "LUFS", "統合ラウドネスをこの値に揃える (例 -18)",
	                 [&s, num](const std::string& v) { s.conv.hasNormalize = true; return num(v, s.conv.normalize); } });
	tool.addOption({ "replaygain", "", "Vorbis に REPLAYGAIN_TRACK_GAIN / PEAK を書く",
	                 [&s](const std::string&) { s.conv.replayGain = true; return true; } });
	tool.addOption({ "force", "", "出力先を上書きする",
	                 [&s](const std::string&) { s.conv.force = true; return true; } });
	tool.addOption({ "fps", "N", "lipsync: 1 秒あたりの値の数 (既定 30)",
	                 [&s, num](const std::string& v) { return num(v, s.fps) && s.fps > 0; } });
	tool.addOption({ "format", "json|csv", "lipsync: 出力形式",
	                 [&s](const std::string& v) { s.lipFormat = v; return v == "json" || v == "csv"; } });
	tool.addOption({ "json", "", "結果を JSON で出す",
	                 [&s](const std::string&) { s.json = true; return true; } });
	tool.addOption({ "quiet", "", "進捗を出さない",
	                 [&s](const std::string&) { s.quiet = true; return true; } });
	if (!tool.parse(argc, argv)) return tool.exitCode();

	if (tool.cli()) return runCli(s, tool.args());

	AudioScreen screen(tool.args());
	return krt::gui::run(tool, screen);
}
