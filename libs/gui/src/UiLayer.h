//---------------------------------------------------------------------------
// UiLayer — 埋め込んだ UI (ui/main.tsx を固めた data/krtools.pkb) を SDL_Renderer の上で動かす
//
// kzpocket の SdlUiLayer と同じ組み立て。あちらは .pkb をファイルからしか読めず、exe 1 本で
// 配れなくなるので、ここで PocketView へメモリから渡す。
//---------------------------------------------------------------------------
#pragma once
#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include <unordered_map>
#include "Gui.h"

namespace kzpocket {
class PocketView;
class GlyphwareTextSource;
}

namespace krt::gui {

class UiLayer : public TextMeasure {
public:
	/// 使えるフォントが無いなどで作れなければ std::runtime_error
	explicit UiLayer(SDL_Renderer* renderer);
	~UiLayer() override;

	float width(const std::string& s, bool bold, int px) override;
	std::string wrap(const std::string& s, float w) override;

	/// 状態を送る (前と同じなら送らない)
	void setState(const Json& state);
	void setPointer(float x, float y, bool down);
	bool tick();
	void draw(float scale);
	/// 押されたボタンの id。無ければ false
	bool receive(std::string& id);

private:
	std::unique_ptr<kzpocket::GlyphwareTextSource> text_;
	std::unique_ptr<kzpocket::PocketView>          view_;
	std::string                                    last_;
	std::unordered_map<uint32_t, std::unordered_map<std::string, float>> widths_;   // フォントの番号 → 文字列 → 幅
};

} // namespace krt::gui
