//---------------------------------------------------------------------------
// krkrloop — ループチューナ (旧 looptune / LoopTuner2 の後継)
//
//   krkrloop [<音声ファイル>]                  … 画面を開く (LoopScreen)
//   krkrloop --cli info   <音声ファイル>...    … 長さと «ファイル.sli» の内容を表示
//   krkrloop --cli check  <音声ファイル>...    … .sli が本体で読めて、位置が音声の範囲内か調べる
//   krkrloop --cli render <音声ファイル>       … リンクをたどって再生した音を WAV に書き出す
//
// 音声は WAV / Ogg Vorbis / Ogg Opus。ループ情報は «音声ファイル.sli» (本体の
// WaveLoopManager と同じ書式)。読み書きと再生の規則は libs/loop (本体の移植)。
//
// CLI の終了コード: 0 = 成功 / 1 = check で問題あり / 2 = 失敗
//---------------------------------------------------------------------------
#include <cstdio>
#include <cstdlib>

#include "LoopFile.h"
#include "LoopScreen.h"
#include "krt/app/CommandLine.h"
#include "krt/app/Json.h"
#include "krt/app/Progress.h"
#include "krt/app/Text.h"

using krt::Json;
namespace au = krt::audio;
namespace lp = krt::loop;

#ifndef KRT_VERSION
#define KRT_VERSION "0.1.0"
#endif

namespace {

struct Settings {
	bool json = false, quiet = false;
	// render
	std::string out;
	double      seconds = 0, start = 0;
	int         bits = 16;
	bool        looping = false, force = false;
};

Json sliToJson(const lp::Sli& s)
{
	Json links = Json::array();
	for (const auto& k : s.links) {
		Json o = Json::object();
		o.set("from", Json((long long)k.from));
		o.set("to", Json((long long)k.to));
		o.set("smooth", Json(k.smooth));
		o.set("condition", Json(lp::conditionName(k.condition)));
		o.set("refValue", Json(k.refValue));
		o.set("condVar", Json(k.condVar));
		links.push(std::move(o));
	}
	Json labels = Json::array();
	for (const auto& b : s.labels) {
		Json o = Json::object();
		o.set("position", Json((long long)b.position));
		o.set("name", Json(b.name));
		labels.push(std::move(o));
	}
	Json j = Json::object();
	j.set("links", std::move(links));
	j.set("labels", std::move(labels));
	return j;
}

int runRender(const Settings& s, const std::string& file)
{
	krt::ConsoleProgress progress(s.quiet);
	au::Pcm pcm;
	au::Info info;
	lp::Sli sli;
	std::string err;
	bool found = false;
	const auto fail = [&](const std::string& m) {
		progress.finish();
		std::fprintf(stderr, "error: %s\n", m.c_str());
		return 2;
	};
	if (!looptool::loadAudio(file, pcm, info, err)) return fail(file + ": " + err);
	if (!looptool::loadSli(file, sli, found, err)) return fail(".sli を本体が読めません: " + err);
	looptool::RenderOptions opt;
	opt.start = (int64_t)(s.start * pcm.sampleRate + 0.5);
	opt.frames = (int64_t)((s.seconds > 0 ? s.seconds : info.seconds() * 2) * pcm.sampleRate + 0.5);
	opt.looping = s.looping;
	int jumps = 0;
	const au::Pcm r = looptool::render(pcm, sli, opt, jumps, &progress);
	const std::string out = s.out.empty() ? krt::fromPath(krt::toPath(file).replace_extension()) + "_loop.wav" : s.out;
	if (!looptool::writeWav(r, out, s.bits, s.force, &progress, err)) return fail(err);
	progress.finish();
	if (s.json) {
		Json j = Json::object();
		j.set("path", Json(out));
		j.set("frames", Json((long long)r.frames()));
		j.set("jumps", Json(jumps));
		std::printf("%s\n", j.dump(1).c_str());
	} else {
		std::printf("%s: %lld サンプル (%.3f 秒)、リンク %d 回\n", out.c_str(), (long long)r.frames(),
		            (double)r.frames() / r.sampleRate, jumps);
	}
	return 0;
}

int runCli(const Settings& s, const std::vector<std::string>& args)
{
	if (args.size() < 2) {
		std::fprintf(stderr, "usage: krkrloop --cli info|check|render <音声ファイル>... (--help 参照)\n");
		return 2;
	}
	const std::string cmd = args[0];
	if (cmd == "render") {
		if (args.size() == 2) return runRender(s, args[1]);
		std::fprintf(stderr, "error: render の音声ファイルは 1 つだけ指定してください\n");
		return 2;
	}
	if (cmd != "info" && cmd != "check") { std::fprintf(stderr, "error: 不明なコマンド: %s\n", cmd.c_str()); return 2; }
	int rc = 0;
	Json arr = Json::array();
	for (size_t i = 1; i < args.size(); ++i) {
		const std::string& f = args[i];
		au::Pcm pcm;
		au::Info info;
		std::string err;
		Json o = Json::object();
		o.set("path", Json(f));
		if (!au::decode(krt::toPath(f), pcm, info, err)) {
			std::fprintf(stderr, "error: %s: %s\n", f.c_str(), err.c_str());
			rc = 2;
			continue;
		}
		const int64_t frames = (int64_t)pcm.frames();
		o.set("sampleRate", Json(pcm.sampleRate));
		o.set("frames", Json((long long)frames));
		lp::Sli sli;
		bool hasSli = false, found = false;
		std::vector<std::string> problems;
		if (!looptool::loadSli(f, sli, found, err)) problems.push_back(".sli を本体が読めません: " + err);
		else if (found) { hasSli = true; problems = looptool::checkSli(sli, frames); }
		if (hasSli) o.set("sli", sliToJson(sli));
		Json pj = Json::array();
		for (const auto& p : problems) pj.push(Json(p));
		o.set("problems", std::move(pj));
		if (!problems.empty() && rc == 0) rc = 1;
		if (s.json) { arr.push(std::move(o)); continue; }

		std::printf("%s: %d Hz %lld サンプル (%.3f 秒)%s\n", f.c_str(), pcm.sampleRate, (long long)frames,
		            (double)frames / pcm.sampleRate, found ? "" : "  .sli なし");
		if (cmd == "info" && hasSli) {
			for (const auto& k : sli.links)
				std::printf("    Link  %lld → %lld%s%s\n", (long long)k.from, (long long)k.to, k.smooth ? " Smooth" : "",
				            k.condition == lp::Condition::None ? "" :
				            (std::string(" [") + std::to_string(k.condVar) + "] " + lp::conditionName(k.condition) + " " + std::to_string(k.refValue)).c_str());
			for (const auto& b : sli.labels)
				std::printf("    Label %lld «%s»\n", (long long)b.position, b.name.c_str());
		}
		for (const auto& p : problems) std::printf("    問題: %s\n", p.c_str());
		if (cmd == "check" && problems.empty()) std::printf("    問題なし\n");
	}
	if (s.json) std::printf("%s\n", arr.dump(1).c_str());
	return rc;
}

} // namespace

int main(int argc, char** argv)
{
	krt::CommandLine tool({ "krkrloop", "ループチューナ", KRT_VERSION });
	Settings s;
	tool.addOption({ "json", "", "結果を JSON で出す",
	                 [&s](const std::string&) { s.json = true; return true; } });
	tool.addOption({ "out", "FILE", "書き出す WAV (render。既定: «音声ファイル»_loop.wav)",
	                 [&s](const std::string& v) { s.out = v; return true; } });
	tool.addOption({ "seconds", "SEC", "書き出す長さ (render。既定: 元の音声の 2 倍)",
	                 [&s](const std::string& v) { return krt::parseNumber(v, s.seconds) && s.seconds > 0 && s.seconds <= 3600; } });
	tool.addOption({ "start", "SEC", "始める位置 (render。既定 0)",
	                 [&s](const std::string& v) { return krt::parseNumber(v, s.start) && s.start >= 0; } });
	tool.addOption({ "looping", "", "末尾まで来たら先頭へ戻る (render)",
	                 [&s](const std::string&) { s.looping = true; return true; } });
	tool.addOption({ "bits", "N", "WAV のビット数 16 (既定) / 24 / 32 (float) (render)",
	                 [&s](const std::string& v) { s.bits = std::atoi(v.c_str()); return s.bits == 16 || s.bits == 24 || s.bits == 32; } });
	tool.addOption({ "force", "", "書き出し先を上書きする (render)",
	                 [&s](const std::string&) { s.force = true; return true; } });
	tool.addOption({ "quiet", "", "進捗を出さない",
	                 [&s](const std::string&) { s.quiet = true; return true; } });
	if (!tool.parse(argc, argv)) return tool.exitCode();

	if (tool.cli()) return runCli(s, tool.args());

	LoopScreen screen(tool.args());
	return krt::gui::run(tool, screen);
}
