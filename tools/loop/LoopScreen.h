// krkrloop の画面。波形の表示と操作は LoopWave.cpp、それ以外は LoopScreen.cpp
#pragma once
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "LoopFile.h"
#include "krt/gui/Screen.h"

/// 開いている音声。処理のスレッドとも共有するので、作ったあとは変えない
struct LoopAudio {
	static constexpr int kBlock = 256;   ///< 波形の縮約の単位 (サンプル)
	std::string       file;
	krt::audio::Pcm   pcm;
	krt::audio::Info  info;
	std::vector<std::vector<std::pair<float, float>>> peaks;   ///< チャンネルごとの kBlock 単位の最小・最大

	int64_t frames() const { return (int64_t)pcm.frames(); }
	float at(int64_t frame, int ch) const { return pcm.data[(size_t)(frame * pcm.channels + ch)]; }
	void buildPeaks();
};

class LoopScreen : public krt::gui::Screen {
public:
	explicit LoopScreen(std::vector<std::string> args) : args_(std::move(args)) {}

	std::pair<int, int> windowSize() const override { return { 1100, 780 }; }
	void opened() override;
	void build(krt::gui::View& v) override;
	void press(const std::string& id) override;
	void changed(const std::string& id) override;
	void row(const std::string& id, int row, int clicks) override;
	void submit(const std::string& id) override;
	void picked(const std::string& id, const std::vector<std::string>& paths) override;
	void dropped(const std::string& path) override;
	bool frame() override;
	bool key(const krt::gui::KeyPress& k) override;
	bool closing() override;
	void closed() override { out_.reset(); }

	void paint(const std::string& id, krt::gui::Painter& p) override;
	void pointer(const std::string& id, const krt::gui::Pointer& p) override;
	bool wheel(const std::string& id, float x, float steps, bool ctrl) override;
	krt::gui::Cursor cursor(const std::string& id, const krt::gui::Pointer& p) override;

private:
	using Tone = krt::gui::Tone;
	enum Page { Links, Labels, Flags, Export };
	enum class Kind { None, Link, Label };
	/// 選んでいるリンク・ラベル
	struct Selection { Kind kind = Kind::None; size_t index = 0; };

	/// 音声用のスレッドと共有する再生の状態
	struct Playback {
		std::mutex        mu;
		krt::loop::Player player;
		int64_t           remaining = -1;   ///< 残りのサンプル数 (-1 = 制限なし)
	};

	bool has() const { return audio_ != nullptr; }
	int64_t frames() const { return audio_ ? audio_->frames() : 0; }
	int rate() const { return audio_ ? audio_->pcm.sampleRate : 44100; }
	bool idle() { return !host().jobs().running(); }
	std::string time(int64_t samples, int digits = 3) const;
	std::string place(int64_t samples) const;
	void report(const std::string& text, Tone tone = Tone::Muted) { status_ = text; tone_ = tone; done_ = false; }

	// 読み込み・保存・書き出し
	void open(const std::string& file);
	void load(const std::string& file);
	bool save();
	void exportWav();
	/// 未保存の変更をどうするか聞いてからすることがあるとき
	enum class Ask { None, Open, Close };
	void answer(bool goOn);
	std::string defaultOut() const;
	void syncOut();

	// 編集
	void beginEdit();
	void endEdit();
	void undo(bool redo);
	void addLink();
	void addLabel();
	void removeSelected();
	void select(Kind kind, size_t index);
	void loadFields();
	std::string fieldsKey() const;
	/// 欄に書いた内容を、選んでいるリンク・ラベルに反映する。正しくなければ false (わけは知らせる)
	bool commitFields();
	bool commitLink();
	bool commitLabel();
	void commitFlags();
	void showFlags();
	std::vector<size_t> linkOrder() const;
	std::vector<size_t> labelOrder() const;

	// 再生
	void play(int64_t position, int64_t length = -1);
	void stop();
	void togglePlay() { if (playing_) stop(); else play(caret_); }
	void preview();
	void sendData();
	void sendOptions();

	// 表示範囲 (LoopWave.cpp)
	struct Layout { std::vector<int> tier; float waveTop, waveH, linkTop; };
	struct Hit { enum Where { Nothing, Ruler, Wave, Link, Label } where = Nothing; size_t index = 0; int end = 0; };   // end: 0 = 線, 1 = From, 2 = To
	Layout layout(float h) const;
	Hit hitTest(float x, float y, float h) const;
	float xOf(int64_t s) const { return (float)(((double)s - start_) / spp_); }
	int64_t sampleAt(float x) const;
	void clampView();
	void setViewStart(double s) { start_ = s; clampView(); }
	void zoomAt(double factor, float x);
	void zoomAll();
	void reveal(int64_t pos);
	int64_t snapZero(int64_t pos) const;
	bool range(int64_t& a, int64_t& b) const;
	void paintWave(krt::gui::Painter& p);
	void paintLane(krt::gui::Painter& p, int ch, float top, float h);
	void paintOverview(krt::gui::Painter& p);

	std::vector<std::string>          args_;
	std::shared_ptr<const LoopAudio>  audio_;
	krt::loop::Sli                    sli_;
	Selection                         sel_;
	std::vector<krt::loop::Sli>       undo_, redo_;
	bool                              modified_ = false;
	Ask                               ask_ = Ask::None;
	std::string                       askFile_;

	// 再生。out_ は playback_ より先に壊す (音声用のスレッドが止まってから)
	std::shared_ptr<Playback>          playback_;
	std::unique_ptr<krt::gui::AudioOut> out_;
	bool                              playing_ = false, outOn_ = false;
	std::chrono::steady_clock::time_point ended_;
	int64_t                           playPos_ = -1;
	bool                              looping_ = false, ignoreLinks_ = false, follow_ = true, snap_ = true;
	int                               flags_[krt::loop::kFlags] = {};

	// 波形の表示と操作
	double                            start_ = 0, spp_ = 1;   ///< 左端の位置と、1px あたりのサンプル数
	bool                              whole_ = true;          ///< 全体を表示している (窓の大きさに合わせ続ける)
	float                             waveW_ = 1;
	int64_t                           caret_ = 0, rangeA_ = -1, rangeB_ = -1;
	enum class Drag { None, Range, Item, Overview };
	Drag                              drag_ = Drag::None;
	Hit                               dragHit_;
	krt::loop::Sli                    dragBefore_;
	bool                              dragMoved_ = false;

	// 欄
	int                               page_ = Links;
	krt::gui::TextField               file_, from_, to_, condVar_, refValue_, position_, name_;
	bool                              smooth_ = false;
	int                               condition_ = 0;
	std::string                       fieldsKey_;             ///< 最後に反映した (または誤りを知らせた) 欄の内容
	bool                              fieldsBad_ = false;
	krt::gui::TextField               flagFields_[krt::loop::kFlags];
	int                               exportMode_ = 0, exportFrom_ = 0, exportBits_ = 0;
	bool                              exportLooping_ = false, overwrite_ = false;
	krt::gui::TextField               seconds_, outFile_;
	std::string                       outAuto_;               ///< 自動で入れた出力先 (手で直したら変えない)

	std::string                       status_;
	Tone                              tone_ = Tone::Muted;
	bool                              done_ = false;
};
