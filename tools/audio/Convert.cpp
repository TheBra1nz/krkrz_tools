#include "Convert.h"

#include <cctype>
#include <cmath>
#include <cstdio>

#include "krt/app/Text.h"
#include "krt/audio/Audio.h"
#include "krt/loop/Sli.h"

namespace fs = std::filesystem;
namespace au = krt::audio;
using krt::Json;

namespace audiotool {

Json convertOne(const fs::path& src, const ConvertSettings& cs, krt::Progress& p)
{
	Json r = Json::object();
	r.set("path", Json(krt::fromPath(src)));
	auto fail = [&](const std::string& m) { r.set("ok", Json(false)); r.set("message", Json(m)); return r; };

	const au::Format to = au::formatFromName(cs.to);
	if (to == au::Format::Unknown) return fail("--to には ogg / opus / wav を指定してください");

	au::Pcm pcm;
	au::Info info;
	std::string err;
	p.progress(0.0, "読み込み: " + krt::fromPath(src.filename()));
	if (!au::decode(src, pcm, info, err)) return fail(err);
	const int srcRate = pcm.sampleRate;

	fs::path dir = cs.outDir.empty() ? src.parent_path() : krt::toPath(cs.outDir);
	fs::path out = dir / src.filename();
	out.replace_extension(au::formatExtension(to));
	std::error_code ec;
	if (fs::equivalent(out, src, ec)) return fail("出力先が入力と同じファイルです (--out で別のフォルダを指定)");
	if (!cs.force && fs::exists(out, ec)) return fail("出力先が既にあります (上書きを指定するか --force)");
	fs::create_directories(dir, ec);

	// Opus 以外へ出すときは、元の Opus のヘッダゲインを波形に入れる
	if (info.format == au::Format::Opus && to != au::Format::Opus) au::applyGain(pcm, info.opusHeaderGainQ8 / 256.0);
	const double carriedGainDb = (info.format == au::Format::Opus && to == au::Format::Opus) ? info.opusHeaderGainQ8 / 256.0 : 0.0;

	double gainDb = cs.gain;
	au::Loudness loud;
	if (cs.hasNormalize || cs.replayGain) {
		p.progress(0.1, "ラウドネスを測定");
		if (!au::measureLoudness(pcm, loud, err)) return fail(err);
		if (cs.hasNormalize) gainDb += cs.normalize - (loud.integratedLufs + carriedGainDb);
		r.set("loudnessLufs", Json(loud.integratedLufs + carriedGainDb));
	}

	au::EncodeOptions eo;
	eo.format = to;
	eo.wavBits = cs.bits;
	eo.vorbisQuality = (float)cs.quality;
	eo.opusBitrateKbps = cs.bitrate;
	if (to == au::Format::Opus) {
		const double total = carriedGainDb + gainDb;
		eo.opusHeaderGainQ8 = (int)std::lround(total * 256.0);
	} else {
		au::applyGain(pcm, gainDb);
	}
	if (to == au::Format::Vorbis && cs.replayGain) {
		// ゲインを焼き込んだ後の音量で計り直す
		au::Loudness after;
		if (!au::measureLoudness(pcm, after, err)) return fail(err);
		char g[32], pk[32];
		std::snprintf(g, sizeof(g), "%+.2f dB", after.replayGainDb());
		std::snprintf(pk, sizeof(pk), "%.6f", after.samplePeak);
		eo.tags.emplace_back("REPLAYGAIN_TRACK_GAIN", g);
		eo.tags.emplace_back("REPLAYGAIN_TRACK_PEAK", pk);
		r.set("replayGain", Json(std::string(g)));
	}
	// 元のコメント (ENCODER と ReplayGain 以外) は引き継ぐ
	if (to != au::Format::Wav) {
		for (const auto& [k, v] : info.tags) {
			std::string uk = k;
			for (auto& c : uk) c = (char)std::toupper((unsigned char)c);
			if (uk == "ENCODER" || uk.rfind("REPLAYGAIN_", 0) == 0 || uk.rfind("R128_", 0) == 0) continue;
			eo.tags.emplace_back(k, v);
		}
	}

	krt::SubProgress sub(p, 0.2, 0.8, "書き出し");
	if (!au::encode(pcm, out, eo, &sub, err)) {
		fs::remove(out, ec);
		return fail(err);
	}
	r.set("output", Json(krt::fromPath(out)));
	r.set("gainDb", Json(gainDb));

	// ループ情報 (.sli)
	fs::path sli = src;
	sli += ".sli";
	if (fs::exists(sli, ec)) {
		std::string text;
		krt::loop::Sli data;
		if (krt::readFile(sli, text) && krt::loop::parse(text, data, err)) {
			const int dstRate = to == au::Format::Opus ? 48000 : srcRate;
			krt::loop::rescale(data, srcRate, dstRate);
			fs::path outSli = out;
			outSli += ".sli";
			krt::writeFile(outSli, krt::loop::write(data));
			r.set("sli", Json(krt::fromPath(outSli)));
			if (dstRate != srcRate) r.set("sliRescaled", Json(std::to_string(srcRate) + " → " + std::to_string(dstRate) + " Hz"));
		} else {
			r.set("sliError", Json(err));
		}
	}
	r.set("ok", Json(true));
	return r;
}

Json loudnessOne(const fs::path& src)
{
	Json r = Json::object();
	r.set("path", Json(krt::fromPath(src)));
	au::Pcm pcm;
	au::Info info;
	au::Loudness l;
	std::string err;
	if (!au::decode(src, pcm, info, err) || !au::measureLoudness(pcm, l, err)) {
		r.set("ok", Json(false));
		r.set("message", Json(err));
		return r;
	}
	// 本体で鳴る音量で表す (Opus はヘッダゲイン込み)
	const double hg = info.format == au::Format::Opus ? info.opusHeaderGainQ8 / 256.0 : 0.0;
	r.set("ok", Json(true));
	r.set("lufs", Json(l.integratedLufs + hg));
	r.set("peak", Json(l.samplePeak * std::pow(10.0, hg / 20.0)));
	r.set("replayGainDb", Json(l.replayGainDb() - hg));
	return r;
}

bool lipsyncText(const fs::path& src, double fps, const std::string& format, std::string& out, std::string& err)
{
	au::Pcm pcm;
	au::Info info;
	if (!au::decode(src, pcm, info, err)) return false;
	if (info.format == au::Format::Opus) au::applyGain(pcm, info.opusHeaderGainQ8 / 256.0);
	const auto lv = au::levels(pcm, fps);
	if (format == "csv") {
		out = "frame,time,rms,peak\n";
		char line[96];
		for (size_t i = 0; i < lv.size(); ++i) {
			std::snprintf(line, sizeof(line), "%zu,%.4f,%.5f,%.5f\n", i, i / fps, lv[i].rms, lv[i].peak);
			out += line;
		}
	} else {
		// 値は 5 桁に丸めて書く (Json の既定の書き出しは 17 桁になり、長い音声では大きくなる)
		auto series = [&](bool rms) {
			std::string a = "[";
			char v[24];
			for (size_t i = 0; i < lv.size(); ++i) {
				std::snprintf(v, sizeof(v), "%s%.5f", i ? "," : "", rms ? lv[i].rms : lv[i].peak);
				a += v;
			}
			return a + "]";
		};
		char head[64];
		std::snprintf(head, sizeof(head), "\"fps\":%g,\"frames\":%zu,", fps, lv.size());
		out = "{\"source\":" + Json::quote(krt::fromPath(src.filename())) + "," + head +
		      "\"rms\":" + series(true) + ",\"peak\":" + series(false) + "}\n";
	}
	return true;
}

} // namespace audiotool
