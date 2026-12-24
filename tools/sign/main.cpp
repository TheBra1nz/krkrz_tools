//---------------------------------------------------------------------------
// krkrsign — キー生成・署名ツール
//
//   krkrsign                                   … 画面を開く
//   krkrsign --cli keygen [--bits=1024] [--public=FILE] [--private=FILE] [--force]
//   krkrsign --cli sign   --key=<秘密鍵> <ファイル>...
//   krkrsign --cli verify --key=<公開鍵> <ファイル>...
//   krkrsign -sign <ファイル> <秘密鍵>         … 吉里吉里2 版の書式 (--cli sign と同じ署名をする)
//
// 吉里吉里2 の krkrsign と同じ書式の鍵・署名を作る。吉里吉里の exe (署名領域を
// 持つもの) は exe の中へ、それ以外は «ファイル名.sig» へ署名を書く。
//
// CLI の終了コード: 0 = 成功 / 1 = 検証で破損あり / 2 = 失敗
//---------------------------------------------------------------------------
#include <cstdio>

#include "SignScreen.h"
#include "krt/app/Json.h"
#include "krt/app/Text.h"
#include "krt/app/CommandLine.h"
#include "krt/app/Progress.h"
#include "krt/sig/Signature.h"

namespace fs = std::filesystem;
using krt::Json;
namespace sig = krt::sig;

#ifndef KRT_VERSION
#define KRT_VERSION "0.1.0"
#endif

namespace {

struct Settings {
	std::string key;                       ///< --key
	int         bits = 1024;               ///< --bits
	std::string publicOut = "public.txt";  ///< --public
	std::string privateOut = "private.txt";///< --private
	bool        force = false;
	bool        quiet = false;
	bool        json = false;
};

Json signEntryJson(const std::string& path, const sig::SignResult& r)
{
	Json o = Json::object();
	o.set("path", Json(path));
	o.set("ok", Json(r.ok));
	o.set("embedded", Json(r.embedded));
	o.set("written", Json(r.written));
	o.set("message", Json(r.message));
	return o;
}

Json verifyEntryJson(const std::string& path, const sig::VerifyResult& r)
{
	Json o = Json::object();
	o.set("path", Json(path));
	o.set("status", Json(sig::statusName(r.status)));
	o.set("label", Json(signtool::statusLabel(r.status)));
	o.set("message", Json(r.message));
	return o;
}

int runCli(const Settings& s, const std::vector<std::string>& args)
{
	if (args.empty()) {
		std::fprintf(stderr, "usage: krkrsign --cli keygen|sign|verify ... (--help 参照)\n");
		return 2;
	}
	const std::string cmd = args.front();
	const std::vector<std::string> files(args.begin() + 1, args.end());
	krt::ConsoleProgress progress(s.quiet);

	if (cmd == "keygen") {
		sig::KeyPair kp;
		std::string err;
		if (!sig::generateKeyPair(s.bits, kp, err) ||
		    !signtool::saveKeys(kp, krt::toPath(s.publicOut), krt::toPath(s.privateOut), s.force, err)) {
			std::fprintf(stderr, "error: %s\n", err.c_str());
			return 2;
		}
		std::printf("公開鍵: %s\n秘密鍵: %s\n", s.publicOut.c_str(), s.privateOut.c_str());
		std::printf("%s", kp.publicKey.c_str());
		return 0;
	}

	if (cmd != "sign" && cmd != "verify") {
		std::fprintf(stderr, "error: 不明なコマンド: %s (keygen / sign / verify)\n", cmd.c_str());
		return 2;
	}
	std::string key, err;
	if (!signtool::readKey(s.key, key, err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 2; }
	if (files.empty()) { std::fprintf(stderr, "error: 対象のファイルを指定してください\n"); return 2; }

	int rc = 0;
	Json arr = Json::array();
	for (const auto& f : files) {
		if (cmd == "sign") {
			const auto r = sig::signFile(krt::toPath(f), key, &progress);
			progress.finish();
			if (!r.ok) rc = 2;
			if (s.json) arr.push(signEntryJson(f, r));
			else if (r.ok) std::printf("署名\t%s\t%s\n", f.c_str(), r.embedded ? "(exe に埋め込み)" : r.written.c_str());
			else std::printf("失敗\t%s\t%s\n", f.c_str(), r.message.c_str());
		} else {
			const auto r = sig::verifyFile(krt::toPath(f), key, &progress);
			progress.finish();
			if (r.status == sig::Status::Broken && rc == 0) rc = 1;
			if (r.status == sig::Status::Error || r.status == sig::Status::Canceled) rc = 2;
			if (s.json) arr.push(verifyEntryJson(f, r));
			else std::printf("%s\t%s%s%s\n", signtool::statusLabel(r.status), f.c_str(),
			                 r.message.empty() ? "" : "\t", r.message.c_str());
		}
	}
	if (s.json) std::printf("%s\n", arr.dump(1).c_str());
	return rc;
}

// 吉里吉里2 版の書式: krkrsign -sign <ファイル> <秘密鍵>
// make などから呼ばれ、出力は Shift-JIS のほかのツールと混ざって読まれることがある。
// 文字化けしないように、成功したら何も出さず、失敗は ASCII だけで出す (パスも出さない)
int runLegacySign(const std::vector<std::string>& args)
{
	if (args.size() != 2) {
		std::fprintf(stderr, "error: wrong number of arguments\nusage: krkrsign -sign <file> <private key file>\n");
		return 2;
	}
	std::string key, err;
	if (!signtool::readKey(args[1], key, err)) {
		std::fprintf(stderr, "error: cannot read the private key file\n");
		return 2;
	}
	std::error_code ec;
	if (!fs::is_regular_file(krt::toPath(args[0]), ec)) {
		std::fprintf(stderr, "error: the file to sign does not exist\n");
		return 2;
	}
	krt::ConsoleProgress progress(true);
	if (!sig::signFile(krt::toPath(args[0]), key, &progress).ok) {
		std::fprintf(stderr, "error: failed to sign the file (run \"krkrsign --cli sign\" to see the reason)\n");
		return 2;
	}
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	// 吉里吉里2 版の書式。make などから呼ばれるので、引数が違っていても画面は開かない
	const std::vector<std::string> raw = krt::utf8Args(argc, argv);
	if (raw.size() > 1 && raw[1] == "-sign")
		return runLegacySign({ raw.begin() + 2, raw.end() });

	krt::CommandLine tool({ "krkrsign", "キー生成・署名ツール", KRT_VERSION });
	Settings s;
	tool.addOption({ "key", "FILE", "署名には秘密鍵、検証には公開鍵のファイル (--cli sign / verify)",
	                 [&s](const std::string& v) { s.key = v; return true; } });
	tool.addOption({ "bits", "N", "鍵の長さ 1024 (既定・旧ツール互換) / 2048 / 3072 / 4096 (--cli keygen)",
	                 [&s](const std::string& v) { s.bits = std::atoi(v.c_str()); return s.bits > 0; } });
	tool.addOption({ "public", "FILE", "公開鍵の出力先 (既定 public.txt)",
	                 [&s](const std::string& v) { s.publicOut = v; return true; } });
	tool.addOption({ "private", "FILE", "秘密鍵の出力先 (既定 private.txt)",
	                 [&s](const std::string& v) { s.privateOut = v; return true; } });
	tool.addOption({ "force", "", "鍵ファイルを上書きする",
	                 [&s](const std::string&) { s.force = true; return true; } });
	tool.addOption({ "json", "", "結果を JSON で出す",
	                 [&s](const std::string&) { s.json = true; return true; } });
	tool.addOption({ "quiet", "", "進捗を出さない",
	                 [&s](const std::string&) { s.quiet = true; return true; } });
	if (!tool.parse(argc, argv)) return tool.exitCode();

	if (tool.cli()) return runCli(s, tool.args());

	SignScreen screen(s.key);
	return krt::gui::run(tool, screen);
}
