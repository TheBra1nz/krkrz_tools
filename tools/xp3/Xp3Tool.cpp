#include "Xp3Tool.h"

#include <cctype>
#include <map>
#include <stdexcept>

#include "krt/app/Text.h"

namespace fs = std::filesystem;
namespace xp3 = krt::xp3;
using krt::Json;

namespace xp3tool {

fs::path defaultOutput(const fs::path& dir)
{
	fs::path d = dir;
	if (!d.has_filename()) d = d.parent_path();   // 末尾の区切りを落とす
	return d.parent_path() / (d.filename().native() + fs::path(".xp3").native());
}

// 展開して書き出す。protected は飛ばす
Json extractAll(const xp3::Archive& arc, const fs::path& dir, krt::Progress& p)
{
	Json arr = Json::array();
	const auto& es = arc.entries();
	int skipped = 0, failed = 0, ok = 0;
	for (size_t i = 0; i < es.size(); ++i) {
		if (p.canceled()) break;
		const auto& e = es[i];
		p.progress((double)i / (double)es.size(), e.name);
		Json o = Json::object();
		o.set("name", Json(e.name));
		// 展開プロテクトの付いたアーカイブの先頭にある警告文 ("$$$ ..." で始まる名前) も展開しない
		if (e.isProtected() || (arc.anyProtected() && e.name.rfind("$$$ ", 0) == 0)) {
			o.set("status", Json("protected"));
			++skipped;
		} else {
			std::string data, err;
			const fs::path dst = dir / krt::toPath(e.name);
			std::error_code ec;
			fs::create_directories(dst.parent_path(), ec);
			if (!arc.read(e, data, err) || !krt::writeFile(dst, data)) {
				o.set("status", Json("error"));
				o.set("message", Json(err.empty() ? "書き込めません" : err));
				++failed;
			} else {
				o.set("status", Json("ok"));
				++ok;
			}
		}
		arr.push(std::move(o));
	}
	p.progress(1.0, "完了");
	Json j = Json::object();
	j.set("entries", std::move(arr));
	j.set("ok", Json(ok));
	j.set("protected", Json(skipped));
	j.set("failed", Json(failed));
	return j;
}

Json verifyAll(const xp3::Archive& arc, krt::Progress& p)
{
	Json arr = Json::array();
	const auto& es = arc.entries();
	int ok = 0, bad = 0;
	for (size_t i = 0; i < es.size(); ++i) {
		if (p.canceled()) break;
		p.progress((double)i / (double)es.size(), es[i].name);
		std::string data, err;
		const bool good = arc.read(es[i], data, err);
		good ? ++ok : ++bad;
		if (!good) {
			Json o = Json::object();
			o.set("name", Json(es[i].name));
			o.set("message", Json(err));
			arr.push(std::move(o));
		}
	}
	p.progress(1.0, "完了");
	Json j = Json::object();
	j.set("ok", Json(ok));
	j.set("broken", Json(bad));
	j.set("errors", std::move(arr));
	return j;
}

Scan scan(const fs::path& dir)
{
	Scan r;
	r.options = xp3::PackOptions::defaults();
	std::string rpfOut, err;
	std::error_code ec;
	auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
	if (ec) throw std::runtime_error("フォルダを開けません: " + krt::fromPath(dir));
	const fs::path rpf = dir / "default.rpf";
	if (fs::exists(rpf, ec)) {
		if (xp3::loadRpf(rpf, r.options, &rpfOut, err)) r.rpf = krt::fromPath(rpf);
		else r.rpfError = err;
	}
	std::map<std::string, Scan::Ext> exts;
	for (; it != fs::recursive_directory_iterator(); it.increment(ec)) {
		if (ec) break;
		const std::string name = krt::fromPath(it->path().filename());
		if (it->is_directory(ec)) {
			if ((!name.empty() && name[0] == '.') || name == "CVS") it.disable_recursion_pending();
			continue;
		}
		if (!name.empty() && name[0] == '.') continue;
		std::string ext = krt::fromPath(it->path().extension());
		for (auto& c : ext) c = (char)std::tolower((unsigned char)c);
		auto& st = exts[ext];
		++st.count;
		st.bytes += (long long)it->file_size(ec);
	}
	for (auto& [ext, st] : exts) {
		st.ext = ext;
		st.action = r.options.classify(ext);
		r.exts.push_back(st);
	}
	r.output = !rpfOut.empty() && krt::toPath(rpfOut).extension() == ".xp3" ? rpfOut : krt::fromPath(defaultOutput(dir));
	return r;
}

} // namespace xp3tool
