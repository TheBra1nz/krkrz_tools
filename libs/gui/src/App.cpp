//---------------------------------------------------------------------------
// 窓・イベント・ダイアログ・クリップボードと、確認用の --snapshot (SDL3)
//---------------------------------------------------------------------------
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>

#include <kzpocket/sdl/AppSupport.h>

#include "Gui.h"
#include "UiLayer.h"
#include "krt/app/Text.h"

namespace ks = kzpocket::sdl;

namespace krt::gui {

namespace {

constexpr Uint64 kActiveMs = 600;   // 入力のあと、毎フレーム動かし続ける時間 (色の変化などが終わるまで)

/// 音の出力 (SDL)。開いた時点では止まっている
class SdlAudio : public AudioOut {
public:
	SdlAudio(int rate, int channels, AudioSource source) : channels_(channels), source_(std::move(source))
	{
		const SDL_AudioSpec spec{ SDL_AUDIO_F32, channels, rate };
		stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &SdlAudio::feed, this);
		if (!stream_) throw std::runtime_error(SDL_GetError());
	}
	~SdlAudio() override { SDL_DestroyAudioStream(stream_); }
	void play() override { SDL_ResumeAudioStreamDevice(stream_); }
	void stop() override
	{
		SDL_PauseAudioStreamDevice(stream_);
		SDL_ClearAudioStream(stream_);
	}

private:
	static void SDLCALL feed(void* self, SDL_AudioStream* stream, int more, int)
	{
		auto& a = *static_cast<SdlAudio*>(self);
		const int unit = a.channels_ * (int)sizeof(float), n = (more + unit - 1) / unit;
		if (n <= 0) return;
		a.buffer_.resize((size_t)n * a.channels_);
		const int got = a.source_(a.buffer_.data(), n);
		if (got > 0) SDL_PutAudioStreamData(stream, a.buffer_.data(), got * unit);
	}
	int                channels_;
	AudioSource        source_;
	std::vector<float> buffer_;
	SDL_AudioStream*   stream_ = nullptr;
};

/// 確認用 (--snapshot): 音を出さず、1 フレームごとに 1/60 秒ずつ進める
class SilentAudio : public AudioOut {
public:
	SilentAudio(std::vector<SilentAudio*>& list, int rate, int channels, AudioSource source)
		: list_(list), buffer_((size_t)(rate / 60) * channels), frames_(rate / 60), source_(std::move(source)) { list_.push_back(this); }
	~SilentAudio() override { list_.erase(std::find(list_.begin(), list_.end(), this)); }
	void play() override { on_ = true; }
	void stop() override { on_ = false; }
	void step() { if (on_) source_(buffer_.data(), frames_); }

private:
	std::vector<SilentAudio*>& list_;
	std::vector<float>         buffer_;
	int                        frames_;
	AudioSource                source_;
	bool                       on_ = false;
};

class App : public Host {
public:
	App(const CommandLine& cl, Screen& screen) : cl_(cl), screen_(screen) { screen_.attach(this); }
	~App() override
	{
		screen_.attach(nullptr);
		gui_.reset();
		screen_.closed();
		ui_.reset();   // レンダラーより先に壊す
		for (SDL_Cursor* c : cursors_) SDL_DestroyCursor(c);
		aw_.destroy();
		SDL_Quit();
	}

	int run()
	{
		SDL_SetMainReady();
		const bool snapshot = !cl_.snapshot().empty();
		const int w = cl_.viewWidth() ? cl_.viewWidth() : screen_.windowSize().first;
		const int h = cl_.viewHeight() ? cl_.viewHeight() : screen_.windowSize().second;
		if (snapshot) {
			aw_ = ks::createSnapshotTarget(w, h);
			width_ = (float)w;
			height_ = (float)h;
		} else {
			SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");   // 変換中の文字は欄の中に自分で出す
			if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
			ks::AppWindowOptions o;
			o.title = cl_.info().title.c_str();
			o.width = w;
			o.height = h;
			o.minWidth = 520;
			o.minHeight = 360;
			aw_ = ks::createAppWindow(o);
			dialogs_ = std::make_unique<ks::NativeDialogs>();
		}
		ui_ = std::make_unique<UiLayer>(aw_.renderer);
		gui_ = std::make_unique<Gui>(screen_, *ui_);
		if (aw_.window) {
			layout();
			gui_->setDark(SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK);
		}
		screen_.opened();
		return snapshot ? runSnapshot() : runWindow();
	}

	// ---- Host
	JobRunner& jobs() override { return jobs_; }
	void pickFolder(const std::string& id, const std::string& initial) override
	{
		if (!dialogs_) return;
		const std::string dir = dialogPath(initial, true);
		dialogs_->openFolder(aw_.window, request(id), dir.empty() ? nullptr : dir.c_str());
	}
	void pickFile(const std::string& id, const std::string& initial, bool many) override
	{
		if (!dialogs_) return;
		const std::string at = dialogPath(initial, true);
		dialogs_->openFile(aw_.window, request(id), nullptr, 0, at.empty() ? nullptr : at.c_str(), many);
	}
	void pickSave(const std::string& id, const std::string& initial) override
	{
		if (!dialogs_) return;
		const std::string at = dialogPath(initial, false);
		dialogs_->saveFile(aw_.window, request(id), nullptr, 0, at.empty() ? nullptr : at.c_str());
	}
	void focus(const std::string& id) override { gui_->requestFocus(id); }
	bool copyText(const std::string& text) override
	{
		if (!aw_.window) {   // 確認のときに、使っている人のクリップボードを書き換えない
			copied_ = text;
			return true;
		}
		return SDL_SetClipboardText(text.c_str());
	}

	std::string focusedField() const override { return gui_ && gui_->focusedField() ? gui_->focusedId() : std::string(); }
	std::unique_ptr<AudioOut> openAudio(int rate, int channels, AudioSource source, std::string& error) override
	{
		if (!aw_.window) return std::make_unique<SilentAudio>(silent_, rate, channels, std::move(source));
		try {
			if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) throw std::runtime_error(SDL_GetError());
			return std::make_unique<SdlAudio>(rate, channels, std::move(source));
		} catch (const std::exception& e) {
			error = e.what();
			return nullptr;
		}
	}
	void close() override { quit_ = true; }

private:
	int request(const std::string& id)
	{
		requests_.push_back(id);
		return (int)requests_.size() - 1;
	}

	/// ダイアログを開く場所。OS のダイアログは、絶対パスで OS の区切りのものしか受けない。
	/// folder なら、ある所までさかのぼったフォルダ。そうでなければファイル名を残す (フォルダが無ければ空)
	static std::string dialogPath(const std::string& initial, bool folder)
	{
		const std::string s = trim(initial);
		if (s.empty()) return {};
		std::error_code ec;
		std::filesystem::path p = std::filesystem::absolute(toPath(s), ec);
		if (ec) return {};
		if (folder) {
			while (!std::filesystem::is_directory(p, ec)) {
				if (p == p.parent_path()) return {};
				p = p.parent_path();
			}
		} else if (!std::filesystem::is_directory(p.parent_path(), ec)) {
			return {};
		}
		return p.make_preferred().u8string();
	}

	// 大きさの単位は 3 つ: 窓の座標 (SDL のイベント)・画素 (描画)・論理 px (UI)
	void layout()
	{
		int ww = 0, wh = 0, pw = 0, ph = 0;
		SDL_GetWindowSize(aw_.window, &ww, &wh);
		SDL_GetWindowSizeInPixels(aw_.window, &pw, &ph);
		if (ww <= 0 || pw <= 0) return;   // 最小化
		scale_ = SDL_GetWindowDisplayScale(aw_.window);
		if (scale_ <= 0) scale_ = 1;
		winPerPt_ = scale_ * (float)ww / (float)pw;
		width_ = std::floor((float)pw / scale_);
		height_ = std::floor((float)ph / scale_);
	}

	/// 1 フレーム: 終わった処理を受け、状態を送って進め、押されたボタンを伝える
	void pump()
	{
		jobs_.poll();
		for (SilentAudio* a : silent_) a->step();
		gui_->resize(width_, height_);
		moving_ = screen_.frame();
		ui_->setState(gui_->update(now()));
		ui_->setPointer(mouseX_, mouseY_, mouseDown_);
		ui_->tick();
		std::string id;
		while (ui_->receive(id))
			if (!gui_->blocked()) gui_->press(id);
		if (aw_.window) {
			if (gui_->title() != title_) {
				title_ = gui_->title();
				SDL_SetWindowTitle(aw_.window, title_.c_str());
			}
			syncTextInput();
			syncCursor();
		}
	}
	Uint64 now() const { return aw_.window ? SDL_GetTicks() : 0; }   // snapshot は動きの無い絵にする

	/// 欄に入力があるときだけ IME を受け、候補の窓をカーソルに合わせる
	void syncTextInput()
	{
		const bool want = gui_->focusedField() != nullptr;
		if (want != SDL_TextInputActive(aw_.window)) {
			if (want) SDL_StartTextInput(aw_.window);
			else SDL_StopTextInput(aw_.window);
		}
		if (!want) return;
		const Rect c = gui_->caretRect();
		const SDL_Rect a{ (int)(c.x * winPerPt_), (int)(c.y * winPerPt_), 1, (int)(c.h * winPerPt_) };
		if (a.x == area_.x && a.y == area_.y && a.h == area_.h) return;
		area_ = a;
		SDL_SetTextInputArea(aw_.window, &a, 0);
	}

	void syncCursor()
	{
		static const SDL_SystemCursor kinds[] = { SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_CROSSHAIR, SDL_SYSTEM_CURSOR_POINTER,
		                                          SDL_SYSTEM_CURSOR_EW_RESIZE };
		if (mouseDown_) return;   // 掴んでいる間は変えない
		const int n = (int)gui_->cursor(mouseX_, mouseY_);
		if (n == cursor_) return;
		cursor_ = n;
		if (!cursors_[n]) cursors_[n] = SDL_CreateSystemCursor(kinds[n]);
		SDL_SetCursor(cursors_[n]);
	}

	/// Screen が自分で描く領域。画素にぴったり合うように、領域の左上は画素に揃える
	void drawCanvases(SDL_Renderer* r)
	{
		std::vector<SDL_Vertex> vs;
		for (const auto& c : gui_->canvases()) {
			if (c.vertices.empty()) continue;
			const SDL_Rect clip{ (int)std::lround(c.rect.x * scale_), (int)std::lround(c.rect.y * scale_),
			                     (int)std::lround(c.rect.w * scale_), (int)std::lround(c.rect.h * scale_) };
			const float dx = (float)clip.x - c.rect.x * scale_, dy = (float)clip.y - c.rect.y * scale_;
			vs.clear();
			for (const auto& v : c.vertices) {
				const auto ch = [&](int shift) { return (float)(v.rgba >> shift & 0xff) / 255; };
				vs.push_back({ { v.x * scale_ + dx, v.y * scale_ + dy }, { ch(24), ch(16), ch(8), ch(0) }, { 0, 0 } });
			}
			SDL_SetRenderClipRect(r, &clip);
			SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
			SDL_RenderGeometry(r, nullptr, vs.data(), (int)vs.size(), nullptr, 0);
		}
		SDL_SetRenderClipRect(r, nullptr);
	}

	void draw()
	{
		SDL_Renderer* r = aw_.renderer;
		if (gui_->dark()) SDL_SetRenderDrawColor(r, 0x17, 0x19, 0x1d, 255);
		else SDL_SetRenderDrawColor(r, 0xf6, 0xf7, 0xf9, 255);
		SDL_RenderClear(r);
		drawCanvases(r);
		ui_->draw(scale_);
		if (aw_.window) SDL_RenderPresent(r);
	}

	void movePointer(float x, float y)
	{
		mouseX_ = x / winPerPt_;
		mouseY_ = y / winPerPt_;
	}

	void picked(const std::string& id, std::vector<std::string> paths)
	{
		for (auto& p : paths) p = fromPath(toPath(p));   // 区切りを '/' に揃える
		if (paths.empty()) return;
		screen_.picked(id, paths);
		gui_->refresh();
	}

	void paste(const std::string& text)
	{
		std::vector<std::string> lines(1);
		for (const char c : text) {
			if (c == '\n') lines.emplace_back();
			else if (c != '\r') lines.back() += c;
		}
		if (lines.size() > 1 && lines.back().empty()) lines.pop_back();
		if (lines.size() > 1 && screen_.pastedLines(gui_->focusedId(), lines)) gui_->refresh();
		else if (TextField* f = gui_->focusedField()) f->insert(text);
	}

	void handleKey(const SDL_KeyboardEvent& k)
	{
		if (gui_->composing()) return;   // 変換中のキーは IME のもの
		const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
#ifdef __APPLE__
		const bool cmd = (k.mod & SDL_KMOD_GUI) != 0;
#else
		const bool cmd = (k.mod & SDL_KMOD_CTRL) != 0;
#endif
		if (!gui_->popupOpen()) {
			const bool field = gui_->focusedField() != nullptr;
			const bool editing = field && (!cmd || k.key == SDLK_A || k.key == SDLK_C || k.key == SDLK_X || k.key == SDLK_V ||
			                               k.key == SDLK_Z || k.key == SDLK_Y);
			const bool pressing = gui_->buttonFocused() && (k.key == SDLK_RETURN || k.key == SDLK_SPACE);
			if (!editing && !pressing && screen_.key({ SDL_GetKeyName(k.key), cmd, shift })) {
				gui_->refresh();
				return;
			}
		}
		if (cmd) {
			TextField* f = gui_->focusedField();
			if (!f) return;
			switch (k.key) {
			case SDLK_A: f->selectAll(); break;
			case SDLK_C:
			case SDLK_X:
				if (f->from() == f->to()) break;
				copyText(f->selected());
				if (k.key == SDLK_X) f->del();
				break;
			case SDLK_V:
				if (char* s = SDL_GetClipboardText()) {
					const std::string text = s;
					SDL_free(s);
					paste(text);
				}
				break;
			default: break;
			}
			return;
		}
		static const struct { SDL_Keycode code; Key key; } keys[] = {
			{ SDLK_LEFT, Key::Left }, { SDLK_RIGHT, Key::Right }, { SDLK_UP, Key::Up }, { SDLK_DOWN, Key::Down },
			{ SDLK_HOME, Key::Home }, { SDLK_END, Key::End }, { SDLK_PAGEUP, Key::PageUp }, { SDLK_PAGEDOWN, Key::PageDown },
			{ SDLK_BACKSPACE, Key::Backspace }, { SDLK_DELETE, Key::Delete }, { SDLK_RETURN, Key::Enter },
			{ SDLK_KP_ENTER, Key::Enter }, { SDLK_ESCAPE, Key::Escape }, { SDLK_SPACE, Key::Space }, { SDLK_TAB, Key::Tab },
		};
		for (const auto& e : keys)
			if (e.code == k.key) gui_->key(e.key, shift);
	}

	void handleEvent(const SDL_Event& e)
	{
		ks::NativeDialogs::Result r;
		if (dialogs_ && dialogs_->take(e, r)) {
			if (r.request >= 0 && r.request < (int)requests_.size()) picked(requests_[(size_t)r.request], r.paths);
			return;
		}
		switch (e.type) {
		case SDL_EVENT_QUIT: if (screen_.closing()) quit_ = true; break;
		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: layout(); break;
		case SDL_EVENT_SYSTEM_THEME_CHANGED: gui_->setDark(SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK); break;
		case SDL_EVENT_WINDOW_MOUSE_LEAVE: if (!mouseDown_) mouseX_ = mouseY_ = -1; break;
		case SDL_EVENT_MOUSE_MOTION:
			movePointer(e.motion.x, e.motion.y);
			gui_->pointerMove(mouseX_, mouseY_);
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
			movePointer(e.button.x, e.button.y);
			if (e.button.button != SDL_BUTTON_LEFT) break;
			mouseDown_ = e.button.down;
			if (aw_.window) SDL_CaptureMouse(mouseDown_);   // 窓の外まで引いても離したことが分かるように
			if (mouseDown_) gui_->pointerDown(mouseX_, mouseY_, e.button.clicks, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
			else gui_->pointerUp();
			break;
		case SDL_EVENT_MOUSE_WHEEL: gui_->wheel(mouseX_, mouseY_, -e.wheel.y * kWheelStep, (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0); break;
		case SDL_EVENT_TEXT_EDITING: gui_->setPreedit(gui_->focusedField() && e.edit.text ? e.edit.text : ""); break;
		case SDL_EVENT_TEXT_INPUT:
			gui_->setPreedit("");
			if (TextField* f = gui_->focusedField()) f->insert(e.text.text);
			break;
		case SDL_EVENT_KEY_DOWN: handleKey(e.key); break;
		case SDL_EVENT_DROP_FILE:
			if (!e.drop.data) break;
			screen_.dropped(fromPath(toPath(e.drop.data)));
			gui_->refresh();
			break;
		default: break;
		}
	}

	int runWindow()
	{
		Uint64 last = SDL_GetTicks();
		while (!quit_) {
			// 入力のあとしばらくと処理中は毎フレーム、ほかはイベントを待つ (CPU を使わない)
			const bool active = jobs_.running() || moving_ || SDL_GetTicks() - last < kActiveMs;
			SDL_Event e;
			const bool got = active ? SDL_PollEvent(&e)
				: gui_->focusedField() ? SDL_WaitEventTimeout(&e, 250)   // カーソルの点滅
				: SDL_WaitEvent(&e);
			if (got) {
				last = SDL_GetTicks();
				do {
					handleEvent(e);
					// 押す・離すが同じフレームに入ると UI に押下が見えない。ボタンの変化ごとに 1 フレーム進める
					if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) pump();
				} while (SDL_PollEvent(&e));
			}
			if (SDL_GetWindowFlags(aw_.window) & SDL_WINDOW_MINIMIZED) {
				jobs_.poll();
				SDL_Delay(16);
				continue;
			}
			pump();
			draw();   // vsync で待つ
		}
		return 0;
	}

	// ---- 確認用: 窓を出さずに操作を流して、画面を BMP に、状態を JSON で標準出力に書く
	int runSnapshot()
	{
		frames(10);   // UI が組み上がるまで
		waitJobs();
		for (const auto& s : cl_.steps()) {
			step(s);
			frames(5);
		}
		frames(20);   // 色の変化が終わるまで
		draw();
		if (!ks::saveSnapshotBmp(aw_, cl_.snapshot())) throw std::runtime_error("書き込めません: " + cl_.snapshot());
		Json state = gui_->update(now());
		state.set("title", Json(gui_->title()));
		if (!state_.empty()) state.set("close", Json(state_));
		if (!copied_.empty()) state.set("copied", Json(copied_));
		std::printf("%s\n", state.dump(1).c_str());
		jobs_.cancel();
		return 0;
	}

	void frames(int n)
	{
		for (int i = 0; i < n; ++i) pump();
	}

	/// ホイールを回し続けて、1 フレームの時間 (描画を除く) を標準エラーに出す
	void bench(float x, float y, int n)
	{
		double sum = 0, worst = 0;
		for (int i = 0; i < n; ++i) {
			const Uint64 t = SDL_GetPerformanceCounter();
			gui_->wheel(x, y, i < n / 2 ? 23.0f : -23.0f);
			pump();
			const double ms = (double)(SDL_GetPerformanceCounter() - t) * 1000.0 / (double)SDL_GetPerformanceFrequency();
			sum += ms;
			worst = std::max(worst, ms);
		}
		std::fprintf(stderr, "bench: 平均 %.2f ms / 最大 %.2f ms (%d フレーム)\n", sum / std::max(1, n), worst, n);
	}

	void step(const std::string& s)
	{
		const size_t colon = s.find(':');
		const std::string op = s.substr(0, colon), arg = colon == std::string::npos ? "" : s.substr(colon + 1);
		const size_t eq = arg.find('=');
		const std::string id = arg.substr(0, eq), value = eq == std::string::npos ? "" : arg.substr(eq + 1);
		auto fail = [&] { throw std::runtime_error("--step を実行できません: " + s); };
		float x = 0, y = 0, d = 0;
		SDL_Event e{};
		float x2 = 0;
		if ((op == "click" || op == "dblclick") && std::sscanf(arg.c_str(), "%f,%f", &x, &y) == 2) {
			// 窓のときと同じ道 (SDL のイベント → UI) を通す
			for (const bool down : { true, false }) {
				e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
				e.button.button = SDL_BUTTON_LEFT;
				e.button.down = down;
				e.button.clicks = op == "click" ? 1 : 2;
				e.button.x = x;
				e.button.y = y;
				handleEvent(e);
				frames(2);
			}
		} else if (op == "drag" && std::sscanf(arg.c_str(), "%f,%f,%f", &x, &y, &d) == 3) {
			gui_->pointerDown(x, y, 1, false);
			gui_->pointerMove(x, y + d);
			gui_->pointerUp();
		} else if (op == "move" && std::sscanf(arg.c_str(), "%f,%f,%f,%f", &x, &y, &x2, &d) == 4) {   // 掴んで動かして放す
			gui_->pointerDown(x, y, 1, false);
			gui_->pointerMove((x + x2) / 2, (y + d) / 2);
			frames(1);
			gui_->pointerMove(x2, d);
			frames(1);
			gui_->pointerUp();
		} else if (op == "zoom" && std::sscanf(arg.c_str(), "%f,%f,%f", &x, &y, &d) == 3) {   // Ctrl+ホイール
			gui_->wheel(x, y, d * kWheelStep, true);
		} else if (op == "frames") {
			frames(std::atoi(arg.c_str()));
		} else if (op == "close") {
			state_ = screen_.closing() ? "closed" : "open";
		} else if (op == "hover" && std::sscanf(arg.c_str(), "%f,%f", &x, &y) == 2) {
			movePointer(x, y);
		} else if (op == "wheel" && std::sscanf(arg.c_str(), "%f,%f,%f", &x, &y, &d) == 3) {
			gui_->wheel(x, y, d);
		} else if (op == "press" || op == "start") {
			if (!gui_->press(arg)) fail();
			if (op == "start") return;   // 処理が終わるのを待たない
		} else if (op == "focus") {
			if (!gui_->focusField(arg)) fail();
		} else if (op == "set") {
			if (!gui_->focusField(id)) fail();
			gui_->focusedField()->set(value);
		} else if (op == "select") {
			if (!gui_->select(id, value)) fail();
		} else if (op == "paste") {
			std::string text = arg;
			for (size_t p; (p = text.find("\\n")) != std::string::npos;) text.replace(p, 2, "\n");
			paste(text);
		} else if (op == "bench" && std::sscanf(arg.c_str(), "%f,%f,%f", &x, &y, &d) == 3) {
			bench(x, y, (int)d);
		} else if (op == "interrupt") {   // 押して、決めた時間 (ms) が過ぎたら «中断» を押す
			if (!gui_->press(id)) fail();
			const Uint64 end = SDL_GetTicks() + (Uint64)std::max(0, std::atoi(value.c_str()));
			while (jobs_.running() && SDL_GetTicks() < end) {
				SDL_Delay(1);
				pump();
			}
			if (jobs_.running()) gui_->press("cancel");
		} else if (op == "text" || op == "preedit") {
			e.type = op == "text" ? SDL_EVENT_TEXT_INPUT : SDL_EVENT_TEXT_EDITING;
			if (op == "text") e.text.text = arg.c_str();
			else e.edit.text = arg.c_str();
			handleEvent(e);
		} else if (op == "key") {
			e.type = SDL_EVENT_KEY_DOWN;
			std::string name = arg;
			SDL_Keymod mod = SDL_KMOD_NONE;
			if (name.rfind("Ctrl+", 0) == 0) { mod |= SDL_KMOD_LCTRL | SDL_KMOD_LGUI; name.erase(0, 5); }
			if (name.rfind("Shift+", 0) == 0) { mod |= SDL_KMOD_LSHIFT; name.erase(0, 6); }
			e.key.mod = mod;
			e.key.key = SDL_GetKeyFromName(name.c_str());
			if (e.key.key == SDLK_UNKNOWN) fail();
			handleEvent(e);
		} else if (op == "pick") {
			picked(id, { value });
		} else if (op == "drop") {
			screen_.dropped(fromPath(toPath(arg)));
			gui_->refresh();
		} else if (op == "dark") {
			gui_->setDark(true);
		} else {
			fail();
		}
		frames(1);
		waitJobs();
	}

	void waitJobs()
	{
		while (jobs_.running()) {
			SDL_Delay(2);
			pump();
		}
	}

	const CommandLine& cl_;
	Screen&            screen_;
	JobRunner          jobs_;
	ks::AppWindow      aw_;
	std::unique_ptr<UiLayer>           ui_;
	std::unique_ptr<Gui>               gui_;
	std::unique_ptr<ks::NativeDialogs> dialogs_;
	std::vector<std::string>           requests_;   // ダイアログの番号 → id
	std::string title_, copied_, state_;
	std::vector<SilentAudio*> silent_;
	SDL_Cursor* cursors_[4] = {};
	int         cursor_ = 0;
	bool        moving_ = false;   // Screen が動き続けている (再生中など)
	SDL_Rect    area_{ -1, -1, 0, 0 };
	float       scale_ = 1, winPerPt_ = 1, width_ = 0, height_ = 0;
	float       mouseX_ = -1, mouseY_ = -1;
	bool        mouseDown_ = false, quit_ = false;
};

} // namespace

bool available() { return true; }

int run(const CommandLine& cl, Screen& screen)
{
	const bool snapshot = !cl.snapshot().empty();
	if (!snapshot) hideConsoleIfOwned();
	try {
		return App(cl, screen).run();
	} catch (const std::exception& e) {
		if (snapshot) {
			std::fprintf(stderr, "error: %s\n", e.what());
			return 2;
		}
		const std::string msg = std::string("画面を開けません: ") + e.what() +
		                        "\n--cli を付けると画面を使わずに実行できます (--help 参照)";
		std::fprintf(stderr, "error: %s\n", msg.c_str());
		// ダブルクリックで起動したときは標準エラーが見えない
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, cl.info().title.c_str(), msg.c_str(), nullptr);
		return 2;
	}
}

} // namespace krt::gui
