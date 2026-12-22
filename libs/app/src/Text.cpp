#include "krt/app/Text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#include <windows.h>
#else
#include <climits>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace krt {

fs::path toPath(const std::string& utf8)
{
#ifdef _WIN32
	if (utf8.empty()) return fs::path();
	const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring w(n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), w.data(), n);
	return fs::path(w);
#else
	return fs::path(utf8);
#endif
}

std::string fromPath(const fs::path& p)
{
#ifdef _WIN32
	const std::wstring& w = p.native();
	if (w.empty()) return std::string();
	const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s(n, '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
	for (auto& c : s) if (c == '\\') c = '/';
	return s;
#else
	return p.string();
#endif
}

std::string trim(const std::string& s)
{
	const char* ws = " \t\r\n";
	const auto b = s.find_first_not_of(ws);
	if (b == std::string::npos) return std::string();
	const auto e = s.find_last_not_of(ws);
	return s.substr(b, e - b + 1);
}

bool readFile(const fs::path& p, std::string& out)
{
	std::ifstream f(p, std::ios::binary);
	if (!f) return false;
	out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
	return !f.bad();
}

bool writeFile(const fs::path& p, const std::string& data)
{
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	if (!f) return false;
	f.write(data.data(), (std::streamsize)data.size());
	return (bool)f;
}

bool parseNumber(const std::string& s, double& out)
{
	const std::string t = trim(s);
	char* end = nullptr;
	const double v = std::strtod(t.c_str(), &end);
	if (t.empty() || *end || !std::isfinite(v)) return false;
	out = v;
	return true;
}

std::string formatSize(int64_t n)
{
	char buf[32];
	if (n < 1024) std::snprintf(buf, sizeof(buf), "%lld B", (long long)n);
	else if (n < 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.1f KB", n / 1024.0);
	else if (n < 1024LL * 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.1f MB", n / 1024.0 / 1024.0);
	else std::snprintf(buf, sizeof(buf), "%.2f GB", n / 1024.0 / 1024.0 / 1024.0);
	return buf;
}

std::string formatTime(int64_t unixMs)
{
	const std::time_t tt = (std::time_t)(unixMs / 1000);
	std::tm tm{};
#ifdef _WIN32
	localtime_s(&tm, &tt);
#else
	localtime_r(&tt, &tm);
#endif
	char buf[32];
	std::strftime(buf, sizeof(buf), "%Y/%m/%d %H:%M:%S", &tm);
	return buf;
}

fs::path selfPath()
{
#ifdef _WIN32
	std::wstring buf(32768, L'\0');
	const DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
	buf.resize(n);
	return fs::path(buf);
#elif defined(__APPLE__)
	char buf[PATH_MAX];
	uint32_t size = sizeof(buf);
	if (_NSGetExecutablePath(buf, &size) == 0) return fs::weakly_canonical(fs::path(buf));
	return fs::path();
#else
	std::error_code ec;
	return fs::read_symlink("/proc/self/exe", ec);
#endif
}

void hideConsoleIfOwned()
{
#ifdef _WIN32
	DWORD pids[2];
	// コンソールに繋がっているのが自分だけ = エクスプローラ等から起動された
	if (GetConsoleProcessList(pids, 2) == 1) {
		if (HWND w = GetConsoleWindow()) ShowWindow(w, SW_HIDE);
	}
#endif
}

} // namespace krt
