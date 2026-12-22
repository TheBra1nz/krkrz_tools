//---------------------------------------------------------------------------
// krkrimg — 画像フォーマットコンバータ (旧 krkrtpc の後継)
//
//   krkrimg                                    … 画面を開く
//   krkrimg --cli info    <ファイル>...
//   krkrimg --cli convert <ファイル>... [--opaque=tlg5|tlg6|png|bmp|jpg]
//                         [--alpha=tlg5|tlg6|png|bmp|sep] [--sep-main=jpg|png|bmp] [--sep-mask=jpg|png|bmp]
//                         [--quality=90] [--main-quality=90] [--mask-quality=90]
//                         [--transparent=remove|keep|expand1..8] [--input-addalpha] [--addalpha]
//                         [--out=DIR] [--force]
//   krkrimg --cli layers  <PSD / CLIP>... [--format=png|tlg5|tlg6] [--hidden] [--out=DIR] [--force]
//
// 入力: BMP / PNG / JPEG / TLG5 / TLG6 / PSD・CLIP STUDIO (.clip) (レイヤから合成)。
//       «foo_m.bmp/png/jpg» があればメイン/マスク分離形式として読む。
// 出力: 不透明な画像と透明部分のある画像で別々の形式を選ぶ (旧版と同じ)。
//       透明度を持つ形式でも全画素が不透明なら «不透明な画像» として扱う。
//
// 前処理 (旧版と同じ規則):
//   --transparent   完全透明部分の色: remove = 黒にする (既定) / keep = そのまま /
//                   expandN = N ピクセル以内の不透明な部分の色で埋める (JPEG のにじみ対策)
//   --input-addalpha 入力を ltAddAlpha 形式とみなす (--addalpha も付く)
//   --addalpha      ltAddAlpha 形式で出力する (色にアルファを掛ける)
//   TLG には mode タグ (opaque / alpha / addalpha) を書く。PNG の oFFs / vpAg / pHYs は
//   offs_* / vpag_* / reso_* タグとして TLG・PNG へ引き継ぐ。
//
// layers: レイヤを 1 枚ずつ «ファイル名/番号_レイヤ名.png» に書き出し、位置などを
//   «ファイル名/layers.json» にまとめる。各画像には文書上の位置 (offs_*) と文書の大きさ
//   (vpag_*) のタグを、TLG には加えてブレンドモードに対応する mode タグを書く。
//   PSD はレイヤー効果込み。非表示のレイヤは --hidden を付けたときだけ。
//
// --out (CLI) の相対パスはカレントフォルダ基準 (他のツールと同じ)。画面の出力フォルダ欄は
// 旧版と同じく入力ファイルのフォルダ基準。
// CLI の終了コード: 0 = 成功 / 2 = 失敗
//---------------------------------------------------------------------------
#include <cstdio>

#include "Convert.h"
#include "ImageScreen.h"
#include "krt/app/CommandLine.h"
#include "krt/app/Json.h"
#include "krt/app/Progress.h"
#include "krt/app/Text.h"
#include "krt/image/Image.h"

namespace fs = std::filesystem;
using krt::Json;
namespace im = krt::image;
using namespace imagetool;

#ifndef KRT_VERSION
#define KRT_VERSION "0.1.0"
#endif

namespace {

struct Settings {
	ConvertSettings conv;
	LayerSettings layer;
	bool json = false;
	bool quiet = false;
};

Json infoJson(const std::string& path, const im::Image& img, const im::LoadInfo& li, const fs::path& mask)
{
	Json o = Json::object();
	o.set("path", Json(path));
	o.set("format", Json(im::formatName(li.format)));
	o.set("width", Json(img.width));
	o.set("height", Json(img.height));
	o.set("hasAlpha", Json(li.hasAlpha));
	o.set("transparent", Json(im::hasTransparency(img)));
	if (li.format == im::Format::Psd || li.format == im::Format::Clip) o.set("layers", Json(li.layers));
	if (!mask.empty()) o.set("mask", Json(krt::fromPath(mask)));
	Json tags = Json::object();
	for (const auto& [k, v] : img.tags) tags.set(k, Json(v));
	o.set("tags", std::move(tags));
	return o;
}

int runCli(const Settings& s, const std::vector<std::string>& args)
{
	if (args.size() < 2) {
		std::fprintf(stderr, "usage: krkrimg --cli info|convert|layers <ファイル>... (--help 参照)\n");
		return 2;
	}
	const std::string cmd = args[0];
	const std::vector<std::string> files(args.begin() + 1, args.end());
	krt::ConsoleProgress progress(s.quiet);
	int rc = 0;
	Json arr = Json::array();
	// CLI の --out はカレント基準 (convertOne / exportLayers は相対なら入力のフォルダ基準なので、
	// ここで絶対パスにしておく)
	ConvertSettings conv = s.conv;
	if (!conv.outDir.empty() && krt::toPath(conv.outDir).is_relative())
		conv.outDir = krt::fromPath(fs::absolute(krt::toPath(conv.outDir)));

	if (cmd == "info") {
		for (const auto& f : files) {
			im::Image img;
			im::LoadInfo li;
			std::string err;
			if (!im::load(krt::toPath(f), img, err, &li)) { std::fprintf(stderr, "error: %s: %s\n", f.c_str(), err.c_str()); rc = 2; continue; }
			const fs::path mask = (li.format == im::Format::Bmp || li.format == im::Format::Png || li.format == im::Format::Jpeg)
				? im::findMaskFile(krt::toPath(f)) : fs::path();
			const Json o = infoJson(f, img, li, mask);
			if (s.json) { arr.push(o); continue; }
			std::printf("%s: %s %dx%d %s", f.c_str(), im::formatName(li.format), img.width, img.height,
			            im::hasTransparency(img) ? "透明部分あり" : "不透明");
			if (li.format == im::Format::Psd || li.format == im::Format::Clip) std::printf(" レイヤ %d 枚", li.layers);
			if (!mask.empty()) std::printf(" マスク %s", krt::fromPath(mask.filename()).c_str());
			std::printf("\n");
			for (const auto& [k, v] : img.tags) std::printf("    %s=%s\n", k.c_str(), v.c_str());
		}
	} else if (cmd == "convert") {
		const std::string e = checkSettings(conv);
		if (!e.empty()) { std::fprintf(stderr, "error: %s\n", e.c_str()); return 2; }
		std::vector<std::string> skipped;
		const auto list = dropMaskInputs(files, &skipped);
		for (const auto& f : skipped)
			if (!s.json) std::printf("省略\t%s\t(メイン画像のマスクとして読む)\n", f.c_str());
		for (const auto& f : list) {
			const Json r = convertOne(krt::toPath(f), conv, progress);
			progress.finish();
			if (!r["ok"].asBool()) rc = 2;
			if (s.json) { arr.push(r); continue; }
			if (r["ok"].asBool()) {
				std::printf("変換\t%s\t→", f.c_str());
				for (size_t i = 0; i < r["outputs"].size(); ++i) std::printf(" %s", r["outputs"][i].asStr().c_str());
				std::printf("\t(%s)\n", r["mode"].asStr().c_str());
			} else {
				std::printf("失敗\t%s\t%s\n", f.c_str(), r["message"].asStr().c_str());
			}
		}
	} else if (cmd == "layers") {
		for (const auto& f : files) {
			const Json r = exportLayers(krt::toPath(f), conv, s.layer, progress);
			progress.finish();
			if (!r["ok"].asBool()) rc = 2;
			if (s.json) { arr.push(r); continue; }
			if (r["ok"].asBool()) std::printf("書出\t%s\t→ %s (%d 枚)\n", f.c_str(), r["folder"].asStr().c_str(), (int)r["count"].asInt());
			else std::printf("失敗\t%s\t%s\n", f.c_str(), r["message"].asStr().c_str());
		}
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
	krt::CommandLine tool({ "krkrimg", "画像フォーマットコンバータ", KRT_VERSION });
	Settings s;
	auto q = [](const std::string& v, int& out) { out = std::atoi(v.c_str()); return out >= 1 && out <= 100; };
	tool.addOption({ "opaque", "FORMAT", "不透明な画像の形式 tlg5 / tlg6 / png / bmp / jpg (既定 tlg5)",
	                 [&s](const std::string& v) { s.conv.opaque = v; return true; } });
	tool.addOption({ "alpha", "FORMAT", "透明部分のある画像の形式 tlg5 / tlg6 / png / bmp / sep (既定 tlg5。sep = メイン/マスク分離)",
	                 [&s](const std::string& v) { s.conv.alpha = v; return true; } });
	tool.addOption({ "sep-main", "FORMAT", "分離形式のメイン jpg / png / bmp (既定 jpg)",
	                 [&s](const std::string& v) { s.conv.sepMain = v; return true; } });
	tool.addOption({ "sep-mask", "FORMAT", "分離形式のマスク jpg / png / bmp (既定 jpg)",
	                 [&s](const std::string& v) { s.conv.sepMask = v; return true; } });
	tool.addOption({ "quality", "Q", "不透明な画像を JPEG にするときの品質 1..100 (既定 90)",
	                 [&s, q](const std::string& v) { return q(v, s.conv.quality); } });
	tool.addOption({ "main-quality", "Q", "分離形式のメインの JPEG 品質 (既定 90)",
	                 [&s, q](const std::string& v) { return q(v, s.conv.mainQuality); } });
	tool.addOption({ "mask-quality", "Q", "分離形式のマスクの JPEG 品質 (既定 90)",
	                 [&s, q](const std::string& v) { return q(v, s.conv.maskQuality); } });
	tool.addOption({ "transparent", "METHOD", "完全透明部分の色 remove / keep / expand1〜expand8 (既定 remove)",
	                 [&s](const std::string& v) { s.conv.transparent = v; return true; } });
	tool.addOption({ "input-addalpha", "", "入力を ltAddAlpha 形式とみなす",
	                 [&s](const std::string&) { s.conv.inputAddAlpha = true; return true; } });
	tool.addOption({ "addalpha", "", "ltAddAlpha 形式で出力する",
	                 [&s](const std::string&) { s.conv.addAlpha = true; return true; } });
	tool.addOption({ "format", "FORMAT", "layers: 書き出す形式 png / tlg5 / tlg6 (既定 png)",
	                 [&s](const std::string& v) { s.layer.format = v; return true; } });
	tool.addOption({ "hidden", "", "layers: 非表示のレイヤも書き出す",
	                 [&s](const std::string&) { s.layer.hidden = true; return true; } });
	tool.addOption({ "out", "DIR", "出力フォルダ (相対パスはカレントフォルダから)",
	                 [&s](const std::string& v) { s.conv.outDir = v; return true; } });
	tool.addOption({ "force", "", "出力先を上書きする",
	                 [&s](const std::string&) { s.conv.force = true; return true; } });
	tool.addOption({ "json", "", "結果を JSON で出す",
	                 [&s](const std::string&) { s.json = true; return true; } });
	tool.addOption({ "quiet", "", "進捗を出さない",
	                 [&s](const std::string&) { s.quiet = true; return true; } });
	if (!tool.parse(argc, argv)) return tool.exitCode();

	if (tool.cli()) return runCli(s, tool.args());

	ImageScreen screen(tool.args());
	return krt::gui::run(tool, screen);
}
