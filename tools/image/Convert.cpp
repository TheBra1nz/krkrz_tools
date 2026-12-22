#include "Convert.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "krt/app/Text.h"
#include "krt/image/Image.h"
#include "krt/image/Layers.h"

namespace fs = std::filesystem;
namespace im = krt::image;
using krt::Json;

namespace imagetool {

static bool validSingle(const std::string& f) { return f == "png" || f == "bmp" || f == "jpg" || f == "jpeg"; }

std::string checkSettings(const ConvertSettings& c)
{
	const auto of = im::formatFromName(c.opaque);
	if (of == im::Format::Unknown || of == im::Format::Psd || of == im::Format::Clip) return "--opaque には tlg5 / tlg6 / png / bmp / jpg を指定してください";
	if (c.alpha != "sep") {
		const auto af = im::formatFromName(c.alpha);
		if (af == im::Format::Unknown || af == im::Format::Psd || af == im::Format::Clip || af == im::Format::Jpeg)
			return "--alpha には tlg5 / tlg6 / png / bmp / sep を指定してください";
	}
	if (!validSingle(c.sepMain) || !validSingle(c.sepMask)) return "--sep-main / --sep-mask には jpg / png / bmp を指定してください";
	if (c.transparent != "remove" && c.transparent != "keep" && c.transparent.rfind("expand", 0) != 0)
		return "--transparent には remove / keep / expand1〜expand8 を指定してください";
	return {};
}

Json convertOne(const fs::path& src, const ConvertSettings& cs, krt::Progress& p)
{
	Json r = Json::object();
	r.set("path", Json(krt::fromPath(src)));
	auto fail = [&](const std::string& m) { r.set("ok", Json(false)); r.set("message", Json(m)); return r; };
	{
		const std::string e = checkSettings(cs);
		if (!e.empty()) return fail(e);
	}

	// 読み込み (+ 分離形式のマスク)
	p.progress(0.0, "読み込み: " + krt::fromPath(src.filename()));
	im::Image img;
	im::LoadInfo li;
	std::string err;
	if (!im::load(src, img, err, &li)) return fail(err);
	std::string inputType = cs.inputAddAlpha ? "addalpha" : "alpha";
	if (li.format == im::Format::Tlg5 || li.format == im::Format::Tlg6) {
		// TLG は自分の mode タグに従う
		const std::string m = im::tagValue(img.tags, "mode");
		if (m == "addalpha" || m == "alpha") inputType = m;
	}
	const bool canHaveMask = li.format == im::Format::Bmp || li.format == im::Format::Png || li.format == im::Format::Jpeg;
	const fs::path maskFile = canHaveMask ? im::findMaskFile(src) : fs::path();
	if (!maskFile.empty()) {
		im::Image mask;
		if (!im::load(maskFile, mask, err)) return fail("マスク画像 " + krt::fromPath(maskFile.filename()) + ": " + err);
		if (!im::bindMask(img, mask, err)) return fail(err);
		r.set("mask", Json(krt::fromPath(maskFile)));
	}
	const bool transparent = im::hasTransparency(img);
	if (!transparent) inputType = "opaque";
	const bool outAddAlpha = cs.addAlpha || cs.inputAddAlpha;
	const std::string outputType = outAddAlpha ? "addalpha" : inputType;

	// 出力先
	fs::path dir = src.parent_path();
	if (!cs.outDir.empty()) {
		const fs::path o = krt::toPath(cs.outDir);
		dir = o.is_absolute() ? o : (dir / o).lexically_normal();
	}
	fs::path base = dir / src.filename();
	base.replace_extension();
	struct Out { fs::path path; im::Format format; im::SaveOptions opt; bool mask; };
	std::vector<Out> outs;
	auto pathFor = [&](const fs::path& b, im::Format f) { fs::path x = b; x += im::formatExtension(f); return x; };
	if (!transparent) {
		const im::Format f = im::formatFromName(cs.opaque);
		im::SaveOptions o;
		o.withAlpha = false;
		o.jpegQuality = cs.quality;
		outs.push_back({ pathFor(base, f), f, o, false });
	} else if (cs.alpha == "sep") {
		im::SaveOptions om, ok;
		om.withAlpha = false;
		om.jpegQuality = cs.mainQuality;
		ok.withAlpha = false;
		ok.grayscale = true;
		ok.jpegQuality = cs.maskQuality;
		const im::Format fm = im::formatFromName(cs.sepMain), fk = im::formatFromName(cs.sepMask);
		fs::path mb = base;
		mb += "_m";
		outs.push_back({ pathFor(base, fm), fm, om, false });
		outs.push_back({ pathFor(mb, fk), fk, ok, true });
	} else {
		const im::Format f = im::formatFromName(cs.alpha);
		im::SaveOptions o;
		o.withAlpha = true;
		outs.push_back({ pathFor(base, f), f, o, false });
	}
	std::error_code ec;
	for (const auto& o : outs) {
		if (fs::equivalent(o.path, src, ec) || (!maskFile.empty() && fs::equivalent(o.path, maskFile, ec)))
			return fail("出力先が入力と同じファイルです (出力フォルダに別のフォルダを指定してください)");
		if (!cs.force && fs::exists(o.path, ec)) return fail("出力先が既にあります: " + krt::fromPath(o.path.filename()) + " (上書きを指定するか --force)");
	}
	fs::create_directories(dir, ec);

	// 前処理
	if (transparent && outputType == "alpha") {
		const std::string& t = cs.transparent;
		if (t == "remove") im::clearTransparentColor(img);
		else if (t.rfind("expand", 0) == 0) {
			int n = std::atoi(t.c_str() + 6);
			if (n <= 0) n = 1;
			if (n > 64) n = 64;
			p.progress(0.3, "完全透明部分の色を合成");
			im::expandOpaqueColor(img, n);
		}
	}
	if (transparent && inputType == "alpha" && outputType == "addalpha") im::toAddAlpha(img);
	im::setTag(img.tags, "mode", outputType);

	// 書き出し
	p.progress(0.5, "書き出し: " + krt::fromPath(src.filename()));
	Json written = Json::array();
	for (const auto& o : outs) {
		if (p.canceled()) return fail("中断しました");
		const im::Image* img2 = &img;
		im::Image tmp;
		if (o.mask) { tmp = im::extractMask(img); img2 = &tmp; }
		if (!im::save(o.path, *img2, o.format, o.opt, err)) {
			for (const auto& x : outs) fs::remove(x.path, ec);
			return fail(krt::fromPath(o.path.filename()) + ": " + err);
		}
		written.push(Json(krt::fromPath(o.path)));
	}
	r.set("outputs", std::move(written));
	r.set("kind", Json(transparent ? "transparent" : "opaque"));
	r.set("mode", Json(outputType));
	r.set("ok", Json(true));
	return r;
}

/// ファイル名に使えない文字を置き換える
std::string safeName(const std::string& s)
{
	std::string o;
	for (char c : s) o += ((unsigned char)c < 0x20 || std::strchr("\\/:*?\"<>|", c)) ? '_' : c;
	while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
	return o.empty() ? "layer" : o;
}

Json exportLayers(const fs::path& src, const ConvertSettings& cs, const LayerSettings& ls, krt::Progress& p)
{
	Json r = Json::object();
	r.set("path", Json(krt::fromPath(src)));
	auto fail = [&](const std::string& m) { r.set("ok", Json(false)); r.set("message", Json(m)); return r; };
	const im::Format fmt = im::formatFromName(ls.format);
	if (fmt != im::Format::Png && fmt != im::Format::Tlg5 && fmt != im::Format::Tlg6) return fail("--format には png / tlg5 / tlg6 を指定してください");

	p.progress(0.0, "読み込み: " + krt::fromPath(src.filename()));
	im::LayerDocument doc;
	std::string err;
	if (!im::loadLayers(src, doc, err, ls.hidden)) return fail(err);

	fs::path dir = src.parent_path();
	if (!cs.outDir.empty()) {
		const fs::path o = krt::toPath(cs.outDir);
		dir = o.is_absolute() ? o : (dir / o).lexically_normal();
	}
	dir /= src.stem();
	std::error_code ec;
	const fs::path index = dir / "layers.json";
	if (!cs.force && fs::exists(index, ec)) return fail("出力先が既にあります: " + krt::fromPath(index) + " (上書きを指定するか --force)");
	fs::create_directories(dir, ec);

	Json list = Json::array();
	for (size_t i = 0; i < doc.layers.size(); ++i) {
		if (p.canceled()) return fail("中断しました");
		auto& e = doc.layers[i];
		p.progress((double)i / doc.layers.size(), e.name);
		char num[16];
		std::snprintf(num, sizeof(num), "%03d_", (int)i);
		const std::string file = num + safeName(e.name) + im::formatExtension(fmt);
		im::Image& img = e.image;
		if (cs.transparent == "remove") im::clearTransparentColor(img);
		else if (cs.transparent.rfind("expand", 0) == 0) im::expandOpaqueColor(img, std::max(1, std::atoi(cs.transparent.c_str() + 6)));
		im::setTag(img.tags, "offs_x", std::to_string(e.left));
		im::setTag(img.tags, "offs_y", std::to_string(e.top));
		im::setTag(img.tags, "offs_unit", "pixel");
		im::setTag(img.tags, "vpag_w", std::to_string(doc.width));
		im::setTag(img.tags, "vpag_h", std::to_string(doc.height));
		im::setTag(img.tags, "vpag_unit", "pixel");
		if (!e.mode.empty()) im::setTag(img.tags, "mode", e.mode);
		im::SaveOptions so;
		so.withAlpha = true;
		if (!im::save(dir / krt::toPath(file), img, fmt, so, err)) return fail(file + ": " + err);
		Json o = Json::object();
		o.set("file", Json(file));
		o.set("name", Json(e.name));
		o.set("folder", Json(e.folder));
		o.set("index", Json(e.index));
		o.set("visible", Json(e.visible));
		o.set("left", Json(e.left));
		o.set("top", Json(e.top));
		o.set("width", Json(img.width));
		o.set("height", Json(img.height));
		o.set("opacity", Json(e.opacity));
		o.set("blend", Json(e.blend));
		o.set("mode", Json(e.mode));
		list.push(std::move(o));
	}
	Json idx = Json::object();
	idx.set("source", Json(krt::fromPath(src.filename())));
	idx.set("width", Json(doc.width));
	idx.set("height", Json(doc.height));
	idx.set("layers", std::move(list));
	if (!krt::writeFile(index, idx.dump(1) + "\n")) return fail("書き込めません: " + krt::fromPath(index));
	r.set("folder", Json(krt::fromPath(dir)));
	r.set("count", Json((int)doc.layers.size()));
	r.set("ok", Json(true));
	return r;
}

std::vector<std::string> dropMaskInputs(const std::vector<std::string>& files, std::vector<std::string>* skipped)
{
	std::set<std::string> masks;
	for (const auto& f : files) {
		const fs::path m = im::findMaskFile(krt::toPath(f));
		if (!m.empty()) masks.insert(krt::fromPath(fs::absolute(m).lexically_normal()));
	}
	std::vector<std::string> out;
	for (const auto& f : files) {
		if (masks.count(krt::fromPath(fs::absolute(krt::toPath(f)).lexically_normal()))) {
			if (skipped) skipped->push_back(f);
			continue;
		}
		out.push_back(f);
	}
	return out;
}

} // namespace imagetool
