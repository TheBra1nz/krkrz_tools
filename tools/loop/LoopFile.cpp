#include "LoopFile.h"

#include <algorithm>
#include <cstdio>

#include "krt/app/Progress.h"
#include "krt/app/Text.h"

namespace fs = std::filesystem;
namespace au = krt::audio;
namespace lp = krt::loop;

namespace looptool {

fs::path sliPathOf(const fs::path& audio)
{
	fs::path p = audio;
	p += ".sli";
	return p;
}

bool loadAudio(const std::string& file, au::Pcm& pcm, au::Info& info, std::string& err)
{
	if (!au::decode(krt::toPath(file), pcm, info, err)) return false;
	if (info.format == au::Format::Opus) au::applyGain(pcm, info.opusHeaderGainQ8 / 256.0);
	return true;
}

bool loadSli(const std::string& audio, lp::Sli& sli, bool& found, std::string& err)
{
	sli = lp::Sli();
	const fs::path sp = sliPathOf(krt::toPath(audio));
	std::error_code ec;
	found = fs::exists(sp, ec);
	if (!found) return true;
	std::string text;
	if (!krt::readFile(sp, text)) { err = "開けません"; return false; }
	return lp::parse(text, sli, err);
}

bool saveSli(const std::string& audio, const lp::Sli& sli, std::string& err)
{
	for (const auto& b : sli.labels)
		if (b.name.find('\'') != std::string::npos) { err = "ラベル名に ' は使えません"; return false; }
	const std::string text = lp::write(sli);
	lp::Sli back;
	if (!lp::parse(text, back, err)) { err = "本体が読めない内容になります: " + err; return false; }
	const fs::path sp = sliPathOf(krt::toPath(audio));
	if (!krt::writeFile(sp, text)) { err = "書き込めません: " + krt::fromPath(sp); return false; }
	return true;
}

std::vector<std::string> checkSli(const lp::Sli& s, int64_t frames)
{
	std::vector<std::string> out;
	char buf[256];
	for (size_t i = 0; i < s.links.size(); ++i) {
		const auto& k = s.links[i];
		if (k.from < 0 || k.from > frames || k.to < 0 || k.to > frames) {
			std::snprintf(buf, sizeof(buf), "リンク %zu (%lld → %lld) が音声の範囲 (0〜%lld) の外です", i,
			              (long long)k.from, (long long)k.to, (long long)frames);
			out.push_back(buf);
		}
		if (k.condition != lp::Condition::None && (k.condVar < 0 || k.condVar >= 16)) {
			std::snprintf(buf, sizeof(buf), "リンク %zu のフラグ番号 %d が 0〜15 の外です", i, k.condVar);
			out.push_back(buf);
		}
		if (k.from == k.to && k.condition == lp::Condition::None) {
			std::snprintf(buf, sizeof(buf), "リンク %zu は From と To が同じ (%lld) です。無条件だと先へ進めません", i, (long long)k.from);
			out.push_back(buf);
		}
	}
	for (size_t i = 0; i < s.labels.size(); ++i) {
		const auto& b = s.labels[i];
		if (b.position < 0 || b.position > frames) {
			std::snprintf(buf, sizeof(buf), "ラベル %zu «%s» (%lld) が音声の範囲の外です", i, b.name.c_str(), (long long)b.position);
			out.push_back(buf);
		}
	}
	return out;
}

au::Pcm render(const au::Pcm& src, const lp::Sli& sli, const RenderOptions& opt, int& jumps, krt::Progress* progress)
{
	lp::Player p;
	p.load(src.data.data(), (int64_t)src.frames(), src.channels, src.sampleRate);
	p.setData(sli);
	p.setFlags(opt.flags);
	p.looping = opt.looping;
	p.start(opt.start);
	au::Pcm out;
	out.sampleRate = src.sampleRate;
	out.channels = src.channels;
	out.data.resize((size_t)opt.frames * src.channels);
	int64_t done = 0;
	jumps = 0;
	while (done < opt.frames && p.playing()) {
		if (progress && progress->canceled()) break;
		const int n = (int)std::min<int64_t>(1 << 16, opt.frames - done);
		const int w = p.decode(out.data.data() + (size_t)done * src.channels, n);
		done += w;
		for (const auto& e : p.events) jumps += e.kind == lp::Event::Jump;
		p.events.clear();
		if (w < n) break;   // 末尾に来たか、リンクが続いて先へ進めない
	}
	out.data.resize((size_t)done * src.channels);
	return out;
}

bool writeWav(const au::Pcm& pcm, const std::string& out, int bits, bool overwrite, krt::Progress* progress, std::string& err)
{
	if (out.empty()) { err = "出力先を指定してください"; return false; }
	if (!pcm.frames()) { err = "書き出す内容がありません"; return false; }
	std::error_code ec;
	if (!overwrite && fs::exists(krt::toPath(out), ec)) { err = "出力先が既にあります: " + out; return false; }
	au::EncodeOptions eo;
	eo.format = au::Format::Wav;
	eo.wavBits = bits;
	return au::encode(pcm, krt::toPath(out), eo, progress, err);
}

} // namespace looptool
