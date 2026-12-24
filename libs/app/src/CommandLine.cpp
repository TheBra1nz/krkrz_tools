#include "krt/app/CommandLine.h"

#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

// CMake が使用許諾の一覧 (cmake/KrtLicenses.cmake) から作る
extern const unsigned char krt_licenses[];
extern const size_t        krt_licenses_size;

namespace krt {

namespace {

#ifdef _WIN32
// main の argv は ANSI なので、UTF-8 で取り直す
bool wideArgs(std::vector<std::string>& out)
{
	int n = 0;
	LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
	if (!w) return false;
	out.clear();
	for (int i = 0; i < n; ++i) {
		const int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
		std::string s(len > 1 ? (size_t)len - 1 : 0, '\0');
		if (len > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), len, nullptr, nullptr);
		out.push_back(std::move(s));
	}
	LocalFree(w);
	return true;
}
#endif

void printOptions(const std::vector<OptionSpec>& specs)
{
	for (const auto& c : specs) {
		std::string left = "  --" + c.name;
		if (!c.valueHint.empty()) left += "=" + c.valueHint;
		while (left.size() < 24) left += ' ';
		std::printf("%s%s\n", left.c_str(), c.help.c_str());
	}
}

} // namespace

std::vector<std::string> utf8Args(int argc, char** argv)
{
	std::vector<std::string> args;
	for (int i = 0; i < argc; ++i) args.push_back(argv[i] ? argv[i] : "");
#ifdef _WIN32
	// 結果やログは UTF-8 で出す
	SetConsoleOutputCP(CP_UTF8);
	std::vector<std::string> wide;
	if (wideArgs(wide) && wide.size() == args.size()) args.swap(wide);
#endif
	return args;
}

CommandLine::CommandLine(ToolInfo info) : info_(std::move(info))
{
	common_ = {
		{ "cli", "", "画面を開かずにコマンドラインで処理して終了する",
		  [this](const std::string&) { cli_ = true; return true; } },
		{ "snapshot", "FILE", "画面の確認用: 窓を出さずに画面を BMP に書いて終了する",
		  [this](const std::string& v) { snapshot_ = v; return !v.empty(); } },
		{ "step", "OP", "画面の確認用: --snapshot の前に行う操作 (何度でも。docs/gui.md)",
		  [this](const std::string& v) { steps_.push_back(v); return !v.empty(); } },
		{ "view", "WxH", "画面の大きさ",
		  [this](const std::string& v) {
			  return std::sscanf(v.c_str(), "%dx%d", &viewWidth_, &viewHeight_) == 2 && viewWidth_ >= 200 &&
			         viewHeight_ >= 200 && viewWidth_ <= 3840 && viewHeight_ <= 2160;
		  } },
	};
}

void CommandLine::printHelp() const
{
	std::printf("%s %s — %s\n\nUsage: %s [options] [args...]\n\n",
	            info_.id.c_str(), info_.version.c_str(), info_.title.c_str(), info_.id.c_str());
	printOptions(custom_);
	std::printf("\n");
	printOptions(common_);
	std::printf("  --version             版を表示して終了する\n"
	            "  --licenses            使っているソフトウェアの使用許諾を表示して終了する\n"
	            "  --help                この説明を表示して終了する\n");
}

bool CommandLine::parse(int argc, char** argv)
{
	const std::vector<std::string> args = utf8Args(argc, argv);

	for (size_t i = 1; i < args.size(); ++i) {
		const std::string& a = args[i];
		if (a.empty()) continue;
		if (a.size() < 2 || a[0] != '-') { args_.push_back(a); continue; }

		// "--name=value" / "--name" ("-name" も受ける)
		std::string name = a.substr(a[1] == '-' && a.size() > 2 ? 2 : 1), value;
		const size_t eq = name.find('=');
		if (eq != std::string::npos) {
			value = name.substr(eq + 1);
			name.resize(eq);
		}
		if (name == "help" || name == "h") { printHelp(); return false; }
		if (name == "version") {
			std::printf("%s %s\n", info_.id.c_str(), info_.version.c_str());
			return false;
		}
		if (name == "licenses") {
			std::fwrite(krt_licenses, 1, krt_licenses_size, stdout);
			return false;
		}
		const OptionSpec* spec = nullptr;
		for (const auto* list : { &common_, &custom_ })
			for (const auto& c : *list)
				if (!spec && c.name == name) spec = &c;
		if (!spec) {
			std::fprintf(stderr, "error: unknown option '%s' (try --help)\n", a.c_str());
			exitCode_ = 2;
			return false;
		}
		if (!spec->apply(value)) {
			std::fprintf(stderr, "error: invalid value for --%s\n", name.c_str());
			exitCode_ = 2;
			return false;
		}
	}
	return true;
}

} // namespace krt
