//---------------------------------------------------------------------------
// ループ再生 — .sli のリンクをたどって音声を読み出す
//
// 本体の tTVPWaveLoopManager::Decode / GetNearestEvent / GetLabelAt / EvalLabelExpression
// (krkrz_dev/src/core/common/sound/WaveLoopManager.cpp) の移植。リンクのたどり方
// (条件・同じ From のリンクの優先順・Smooth の 50ms クロスフェード・10 回続けてリンクだけが
// 続いたら打ち切り) は本体と同じで、float の音声なら出力もビット単位で同じになる。変えないこと。
//---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "krt/loop/Sli.h"

namespace krt::loop {

constexpr int kFlags = 16;
constexpr int kFlagMax = 9999;

/// ラベルの式 (":[0]=1" ":[0]+=1" ":[0]-=[1]" ":[0]++" ":[0]--")
struct Expression {
	enum Op { Set, Add, Sub, Increment, Decrement } op = Set;
	int  flag = 0;            ///< 変えるフラグの番号
	int  value = 0;           ///< 右辺の値。indirect ならフラグの番号
	bool indirect = false;
	bool hasValue = false;    ///< 右辺がある (++ と -- では省ける)
};
/// 本体が式として受けるものなら true
bool parseExpression(const std::string& name, Expression& out);

/// 再生中に通ったもの
struct Event {
	enum Kind { Jump, Label, Rewind } kind;
	int64_t     from = 0, to = 0;   ///< Jump = 飛び先まで / Label = from が位置
	std::string name;
};

class Player {
public:
	/// 音声 (チャンネル交互)。data は Player より長く生きていること
	void load(const float* data, int64_t frames, int channels, int sampleRate);
	/// リンクとラベル。再生中に差し替えてよい
	void setData(const Sli& sli);
	void setFlags(const int (&flags)[kFlags]);
	const int (&flags() const)[kFlags] { return flags_; }

	/// 再生を始める位置を決める
	void start(int64_t position);
	void stop() { playing_ = false; fade_.clear(); }
	bool playing() const { return playing_; }
	int64_t position() const { return position_; }

	bool looping = false;       ///< 末尾まで来たら先頭へ戻る (WaveSoundBuffer.looping)
	bool ignoreLinks = false;

	/// out (チャンネル交互) に frames 分を書く。戻り値 = 書いた数。
	/// 少なければ、末尾に来た (playing() が false) か、リンクだけが続いて進めない
	int decode(float* out, int frames);

	std::vector<Event> events;  ///< 通ったもの。受け取った側が空にする

private:
	const Link* nearest(int64_t current, bool ignoreConditions) const;
	bool matches(const Link& l) const;
	void evaluate(const std::string& name);
	void crossFade(const Link& l, int64_t before);
	int64_t read(float* out, int64_t n);   ///< source_ から読んで進める。戻り値 = 読めた数

	const float* data_ = nullptr;
	int64_t      frames_ = 0;
	int          channels_ = 0, rate_ = 0;
	std::vector<Link>  links_;    // 本体の operator < の順
	std::vector<Label> labels_;   // 位置の順
	int          flags_[kFlags] = {};
	int64_t      position_ = 0;
	int64_t      source_ = 0;     // 本体のデコーダの位置 (クロスフェードの後は position_ とずれることがある)
	bool         playing_ = false;
	std::vector<float> fade_;     // 用意したクロスフェード (空 = 無し)
	int64_t      fadePos_ = 0, fadeLen_ = 0;
};

} // namespace krt::loop
