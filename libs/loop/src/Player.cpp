#include "krt/loop/Player.h"

#include <algorithm>
#include <cstring>

namespace krt::loop {

namespace {

constexpr int kGiveUp = 10;        // TVPWaveLoopLinkGiveUpCount
constexpr int kSmoothHalfMs = 25;  // TVP_WL_SMOOTH_TIME_HALF

enum class Token { Unknown, End, LBracket, RBracket, Integer, Equal, Plus, PlusEqual, MinusEqual, Increment, Decrement };

Token nextToken(const char*& p, int& value)
{
	while (*p && (unsigned char)*p <= 0x20) ++p;
	if (!*p) return Token::End;
	if (*p >= '0' && *p <= '9') {
		long long v = 0;
		for (; *p >= '0' && *p <= '9'; ++p) v = std::min(v * 10 + (*p - '0'), 1000000000LL);
		value = (int)v;
		return Token::Integer;
	}
	switch (*p++) {
	case '[': return Token::LBracket;
	case ']': return Token::RBracket;
	case '=': return Token::Equal;
	case '+':
		if (*p == '=') { ++p; return Token::PlusEqual; }
		if (*p == '+') { ++p; return Token::Increment; }
		return Token::Plus;
	case '-':
		if (*p == '=') { ++p; return Token::MinusEqual; }
		if (*p == '-') { ++p; return Token::Decrement; }
		return Token::Plus;
	default: return Token::Unknown;
	}
}

bool before(const Link& a, const Link& b)
{
	if (a.from != b.from) return a.from < b.from;
	if (a.condition != b.condition) return a.condition > b.condition;
	return a.condVar > b.condVar;
}

} // namespace

bool parseExpression(const std::string& name, Expression& out)
{
	const char* p = name.c_str();
	if (*p++ != ':') return false;
	Expression e;
	int v = 0;
	if (nextToken(p, v) != Token::LBracket || nextToken(p, v) != Token::Integer) return false;
	e.flag = v;
	if (e.flag >= kFlags || nextToken(p, v) != Token::RBracket) return false;
	switch (nextToken(p, v)) {
	case Token::Equal:      e.op = Expression::Set; break;
	case Token::PlusEqual:  e.op = Expression::Add; break;
	case Token::MinusEqual: e.op = Expression::Sub; break;
	case Token::Increment:  e.op = Expression::Increment; break;
	case Token::Decrement:  e.op = Expression::Decrement; break;
	default: return false;
	}
	switch (nextToken(p, v)) {
	case Token::LBracket:
		if (nextToken(p, v) != Token::Integer || v >= kFlags) return false;
		e.value = v;
		if (nextToken(p, v) != Token::RBracket) return false;
		e.indirect = e.hasValue = true;
		break;
	case Token::Integer:
		e.value = v;
		e.hasValue = true;
		break;
	case Token::End:
		if (e.op != Expression::Increment && e.op != Expression::Decrement) return false;
		break;
	default: return false;
	}
	if (nextToken(p, v) != Token::End) return false;
	out = e;
	return true;
}

void Player::load(const float* data, int64_t frames, int channels, int sampleRate)
{
	data_ = data;
	frames_ = frames;
	channels_ = channels;
	rate_ = sampleRate;
	position_ = source_ = 0;
	stop();
}

void Player::setData(const Sli& sli)
{
	links_ = sli.links;
	labels_ = sli.labels;
	std::stable_sort(links_.begin(), links_.end(), before);
	std::stable_sort(labels_.begin(), labels_.end(), [](const Label& a, const Label& b) { return a.position < b.position; });
}

void Player::setFlags(const int (&flags)[kFlags])
{
	for (int i = 0; i < kFlags; ++i) flags_[i] = std::clamp(flags[i], 0, kFlagMax);
}

void Player::start(int64_t position)
{
	position_ = source_ = std::clamp<int64_t>(position, 0, frames_);
	fade_.clear();
	playing_ = true;
}

bool Player::matches(const Link& l) const
{
	// 本体は CondVar が -1 でないときに条件を見る
	if (l.condVar == -1) return true;
	const int f = l.condVar >= 0 && l.condVar < kFlags ? flags_[l.condVar] : 0;
	switch (l.condition) {
	case Condition::None:           return true;
	case Condition::Equal:          return l.refValue == f;
	case Condition::NotEqual:       return l.refValue != f;
	case Condition::Greater:        return l.refValue < f;
	case Condition::GreaterOrEqual: return l.refValue <= f;
	case Condition::Lesser:         return l.refValue > f;
	case Condition::LesserOrEqual:  return l.refValue >= f;
	}
	return false;
}

/// current 以降で最も近いリンク (同じ位置なら先のもの)。GetNearestEvent
const Link* Player::nearest(int64_t current, bool ignoreConditions) const
{
	auto it = std::lower_bound(links_.begin(), links_.end(), current, [](const Link& l, int64_t p) { return l.from < p; });
	if (!ignoreConditions)
		while (it != links_.end() && !matches(*it)) ++it;
	return it == links_.end() ? nullptr : &*it;
}

void Player::evaluate(const std::string& name)
{
	Expression e;
	if (!parseExpression(name, e)) return;
	const int rv = e.indirect ? flags_[e.value] : e.value;
	int& f = flags_[e.flag];
	switch (e.op) {
	case Expression::Set:       f = rv; break;
	case Expression::Add:       f += rv; break;
	case Expression::Sub:       f -= rv; break;
	case Expression::Increment: ++f; break;
	case Expression::Decrement: --f; break;
	}
	f = std::clamp(f, 0, kFlagMax);
}

int64_t Player::read(float* out, int64_t n)
{
	const int64_t got = std::clamp<int64_t>(frames_ - source_, 0, n);
	if (got > 0) std::memcpy(out, data_ + source_ * channels_, (size_t)(got * channels_) * sizeof(float));
	source_ += got;
	return got;
}

/// l へのクロスフェードを用意する。before = From の何サンプル前から始めるか
void Player::crossFade(const Link& l, int64_t before)
{
	int64_t after = (int64_t)rate_ * kSmoothHalfMs / 1000;
	after = std::min({ after, frames_ - l.from, frames_ - l.to });
	if (const Link* over = nearest(l.to, true)) after = std::min(after, over->from - l.to);
	after = std::max<int64_t>(after, 0);
	fadeLen_ = before + after;
	fadePos_ = 0;
	if (fadeLen_ <= 0) return;
	const size_t size = (size_t)(fadeLen_ * channels_);
	std::vector<float> a(size), b(size);
	fade_.resize(size);
	read(a.data(), fadeLen_);
	source_ = l.to - before;
	read(b.data(), fadeLen_);
	auto blend = [&](int64_t from, int64_t n, int start, int end) {
		if (n == 0) return;
		const float step = (float)((end - start) / 100.0 / (double)n);
		float ratio = (float)(start / 100.0);
		size_t k = (size_t)(from * channels_);
		for (int64_t i = 0; i < n; ++i, ratio += step)
			for (int c = 0; c < channels_; ++c, ++k) fade_[k] = a[k] + (b[k] - a[k]) * ratio;
	};
	blend(0, before, 0, 50);
	blend(before, after, 50, 100);
}

int Player::decode(float* out, int frames)
{
	int written = 0, giveUp = 0, rewindAt = -1, stalled = 0;
	int rewindFlags[kFlags] = {};
	const int64_t half = (int64_t)rate_ * kSmoothHalfMs / 1000;
	while (written != frames) {
		const Link* link = ignoreLinks ? nullptr : nearest(position_, false);
		int64_t next = 0;
		if (link) {
			next = link->from;
			if (link->from == position_) {
				if (++giveUp >= kGiveUp) break;
				events.push_back({ Event::Jump, link->from, link->to, {} });
				position_ = link->to;
				if (fade_.empty()) source_ = position_;
				continue;
			}
			if (link->smooth) {
				const int64_t lead = std::min({ half, link->from, link->to });
				if (link->from - lead > position_) next = link->from - lead;
				else if (fade_.empty()) crossFade(*link, link->from - position_);
			}
		}
		int64_t unit = frames - written;
		if (link) unit = std::min(unit, next - position_);
		if (!fade_.empty()) unit = std::min(unit, fadeLen_ - fadePos_);
		if (unit > 0) giveUp = 0;

		for (const auto& l : labels_) {
			if (l.position >= position_ + unit) break;
			if (l.position < position_) continue;
			events.push_back({ Event::Label, l.position, 0, l.name });
			if (!l.name.empty() && l.name[0] == ':') evaluate(l.name);
		}

		float* dst = out + (size_t)written * channels_;
		if (fade_.empty()) {
			const int64_t got = read(dst, unit);
			position_ += got;
			written += (int)got;
			if (got != unit) {
				if (!looping) { playing_ = false; break; }
				if (position_ == 0) break;
				// 先頭から末尾へのリンクなどで、1 サンプルも出ないまま先頭へ戻るとき。フラグも前回と同じなら
				// 永久に終わらないので打ち切る。末尾のラベルでフラグが変わるうちは、フラグが上限に届く回数まで続ける
				if (rewindAt != written) stalled = 0;
				else if (!std::memcmp(rewindFlags, flags_, sizeof(flags_)) || ++stalled > kFlagMax) break;
				std::memcpy(rewindFlags, flags_, sizeof(flags_));
				rewindAt = written;
				events.push_back({ Event::Rewind, position_, 0, {} });
				position_ = source_ = 0;
			}
		} else {
			std::memcpy(dst, fade_.data() + (size_t)(fadePos_ * channels_), (size_t)(unit * channels_) * sizeof(float));
			fadePos_ += unit;
			position_ += unit;
			written += (int)unit;
			if (fadePos_ == fadeLen_) fade_.clear();
		}
	}
	return written;
}

} // namespace krt::loop
