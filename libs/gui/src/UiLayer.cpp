#include "UiLayer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <vector>

#include <glyphware/Face.h>
#include <kzpocket/GlyphwareTextSource.h>
#include <kzpocket/PocketGpu.h>
#include <kzpocket/PocketView.h>
#include <kzpocket/sdl/SdlMesh2D.h>

#include "pocket_profile.h"

// CMake が data/krtools.pkb から作る
extern const unsigned char krt_ui_package[];
extern const size_t        krt_ui_package_size;

namespace krt::gui {

namespace {

void pocketLog(int level, const char* message)
{
	if (level <= 1) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "ui: %s", message);
}

#if !defined(_WIN32) && !defined(__APPLE__)
/// 日本語を出せるフォントを fontconfig に聞く。無ければ空
std::string fontconfigFont()
{
	const char* args[] = { "fc-match", "-f", "%{file}", "sans-serif:lang=ja", nullptr };
	SDL_Process* p = SDL_CreateProcess(args, true);
	if (!p) return "";
	size_t size = 0;
	void* data = SDL_ReadProcess(p, &size, nullptr);
	SDL_DestroyProcess(p);
	std::string path(data ? (const char*)data : "", data ? size : 0);
	SDL_free(data);
	return path;
}
#endif

/// UI の文字のフォント。組ごとに、最初に開けたものを使う (先頭の組が主、残りは足りない文字のため)
std::vector<std::vector<std::string>> fontGroups()
{
#ifdef _WIN32
	const char* windir = std::getenv("WINDIR");
	const std::string f = std::string(windir ? windir : "C:/Windows") + "/Fonts/";
	return { { f + "YuGothM.ttc", f + "meiryo.ttc", f + "msgothic.ttc", f + "segoeui.ttf" },
	         { f + "seguisym.ttf" }, { f + "msyh.ttc" }, { f + "malgun.ttf" } };
#elif defined(__APPLE__)
	return { { "/System/Library/Fonts/ヒラギノ角ゴシック W4.ttc", "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc",
	           "/System/Library/Fonts/Hiragino Sans GB.ttc", "/System/Library/Fonts/Helvetica.ttc" },
	         { "/System/Library/Fonts/Apple Symbols.ttf" } };
#else
	return { { "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
	           "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
	           "/usr/share/fonts/google-noto-sans-cjk-fonts/NotoSansCJK-Regular.ttc",
	           "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf", "/usr/share/fonts/truetype/fonts-japanese-gothic.ttf",
	           fontconfigFont(), "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf" } };
#endif
}

std::shared_ptr<glyphware::Face> openFont(const std::string& path)
{
	if (path.empty()) return nullptr;
	size_t size = 0;
	void* data = SDL_LoadFile(path.c_str(), &size);
	if (!data) return nullptr;
	std::vector<uint8_t> bytes((const uint8_t*)data, (const uint8_t*)data + size);
	SDL_free(data);
	return kzpocket::GlyphwareTextSource::OpenFace(std::move(bytes), path);
}

// PocketJS のフォントの番号 (0 = 12px、1 = 14px、2 = 16px。+7 で太字)
uint32_t slotOf(bool bold, int px) { return (px <= 12 ? 0u : px <= 14 ? 1u : 2u) + (bold ? 7u : 0u); }

} // namespace

UiLayer::UiLayer(SDL_Renderer* renderer)
{
	std::vector<std::shared_ptr<glyphware::Face>> faces;
	for (const auto& group : fontGroups()) {
		for (const auto& path : group) {
			if (auto face = openFont(path)) {
				faces.push_back(std::move(face));
				break;
			}
		}
	}
	if (faces.empty()) throw std::runtime_error("画面に使えるフォントが見つかりません");
	if (std::none_of(faces.begin(), faces.end(), [](const auto& f) { return f->covers(U'あ'); }))
		SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "日本語のフォントが見つからないため、画面の文字が欠けます (Noto Sans CJK などを入れてください)");

	kzpocket::SetLogFunc(&pocketLog);
	text_ = std::make_unique<kzpocket::GlyphwareTextSource>(std::move(faces));
	view_ = std::make_unique<kzpocket::PocketView>(
		KZPOCKET_PROFILE(pocket_profile), text_.get(),
		std::vector<uint8_t>(krt_ui_package, krt_ui_package + krt_ui_package_size),
		kzpocket::PocketView::FlushFunc{}, kzpocket::sdl::sdlMesh2DApi(renderer));
	view_->SetTransparent(true);
}

UiLayer::~UiLayer()
{
	view_.reset();
	text_.reset();
}

float UiLayer::width(const std::string& s, bool bold, int px)
{
	if (s.empty()) return 0;
	// 毎フレーム同じ文字列を測るので覚えておく
	const uint32_t slot = slotOf(bold, px);
	auto& known = widths_[slot];
	const auto it = known.find(s);
	if (it != known.end()) return it->second;
	if (known.size() > 4096) known.clear();
	float w = 0, h = 0;
	text_->Measure(validUtf8(s), slot, 0, NAN, w, h);
	known.emplace(s, w);
	return w;
}

std::string UiLayer::wrap(const std::string& s, float w)
{
	std::vector<uint32_t> breaks;   // UTF-16 の位置
	text_->Wrap(s, slotOf(false, 14), w, breaks);
	std::string out;
	uint32_t u16 = 0;
	size_t b = 0;
	for (size_t i = 0; i < s.size();) {
		if (b < breaks.size() && breaks[b] == u16) {
			out += '\n';
			++b;
		}
		const unsigned char c = (unsigned char)s[i];
		const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
		out.append(s, i, n);
		i += n;
		u16 += n == 4 ? 2 : 1;
	}
	return out;
}

void UiLayer::setState(const Json& state)
{
	std::string line = "{\"type\":\"state\",\"value\":" + state.dump() + "}";
	if (line == last_) return;
	view_->Post(line);
	last_ = std::move(line);
}

void UiLayer::setPointer(float x, float y, bool down) { view_->SetPointer(x, y, down); }
bool UiLayer::tick() { return view_->Tick(); }
void UiLayer::draw(float scale) { view_->DrawGpu(0, 0, scale); }

bool UiLayer::receive(std::string& id)
{
	std::string line;
	while (view_->Receive(line)) {
		const Json c = Json::parse(line);
		if (c["type"].asStr() == "press") {
			id = c["id"].asStr();
			return true;
		}
	}
	return false;
}

} // namespace krt::gui
