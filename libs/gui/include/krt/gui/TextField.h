//---------------------------------------------------------------------------
// TextField — 1 行の文字の欄の中身 (文字列・カーソル・選択)
//
// 位置は UTF-8 のバイト位置で、必ず文字の境目に置く。改行とタブは入らない
//---------------------------------------------------------------------------
#pragma once
#include <algorithm>
#include <string>

namespace krt::gui {

class TextField {
public:
	const std::string& text() const { return text_; }
	/// 全体を置き換える (カーソルは末尾)
	void set(const std::string& s)
	{
		text_ = oneLine(s);
		caret_ = anchor_ = text_.size();
	}
	/// 選択を置き換えて入れる
	void insert(const std::string& s)
	{
		erase();
		const std::string t = oneLine(s);
		text_.insert(caret_, t);
		caret_ = anchor_ = caret_ + t.size();
	}
	void backspace() { if (!erase() && caret_ > 0) { anchor_ = prev(caret_); erase(); } }
	void del() { if (!erase() && caret_ < text_.size()) { anchor_ = next(caret_); erase(); } }
	/// dir = -1 / 1。select なら選択を伸ばす
	void move(int dir, bool select)
	{
		if (!select && caret_ != anchor_) caret_ = dir < 0 ? from() : to();
		else caret_ = dir < 0 ? prev(caret_) : next(caret_);
		if (!select) anchor_ = caret_;
	}
	void home(bool select) { moveTo(0, select); }
	void end(bool select) { moveTo(text_.size(), select); }
	void selectAll() { anchor_ = 0; caret_ = text_.size(); }
	void moveTo(size_t pos, bool select)
	{
		caret_ = std::min(pos, text_.size());
		while (caret_ > 0 && caret_ < text_.size() && tail(text_[caret_])) --caret_;
		if (!select) anchor_ = caret_;
	}

	size_t caret() const { return caret_; }
	size_t from() const { return std::min(caret_, anchor_); }
	size_t to() const { return std::max(caret_, anchor_); }
	std::string selected() const { return text_.substr(from(), to() - from()); }
	/// p の次の文字の境目
	size_t next(size_t p) const
	{
		if (p < text_.size()) ++p;
		while (p < text_.size() && tail(text_[p])) ++p;
		return p;
	}

private:
	bool erase()
	{
		if (caret_ == anchor_) return false;
		const size_t a = from();
		text_.erase(a, to() - a);
		caret_ = anchor_ = a;
		return true;
	}
	static bool tail(char c) { return ((unsigned char)c & 0xC0) == 0x80; }
	size_t prev(size_t p) const
	{
		if (p) --p;
		while (p && tail(text_[p])) --p;
		return p;
	}
	static std::string oneLine(std::string s)
	{
		s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '\r' || c == '\n' || c == '\t' || c == '\0'; }),
		        s.end());
		return s;
	}

	std::string text_;
	size_t      caret_ = 0, anchor_ = 0;
};

} // namespace krt::gui
