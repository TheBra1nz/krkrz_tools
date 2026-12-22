#include "krt/gui/Screen.h"

namespace krt::gui {

View::Block& View::add(Block::Kind kind)
{
	auto& list = inRow_ ? blocks_.back().children : blocks_;
	list.emplace_back();
	list.back().kind = kind;
	return list.back();
}

void View::title(const std::string& text) { add(Block::Title).text = text; }

void View::text(const std::string& text, Tone tone)
{
	if (text.empty()) return;
	auto& b = add(Block::Text);
	b.text = text;
	b.tone = tone;
}

void View::beginRow()
{
	add(Block::Row);
	inRow_ = true;
}

void View::endRow() { inRow_ = false; }

void View::caption(const std::string& text) { add(Block::Caption).text = text; }

void View::field(const std::string& id, TextField& field, bool enabled, float width, const std::string& hint)
{
	auto& b = add(Block::Field);
	b.id = id;
	b.field = &field;
	b.enabled = enabled;
	b.width = width;
	b.hint = hint;
}

void View::check(const std::string& id, const std::string& label, bool& value, bool enabled)
{
	auto& b = add(Block::Check);
	b.id = id;
	b.text = label;
	b.flag = &value;
	b.enabled = enabled;
}

void View::select(const std::string& id, std::vector<std::string> options, int& value, bool enabled)
{
	auto& b = add(Block::Select);
	b.id = id;
	b.options = std::move(options);
	b.choice = &value;
	b.enabled = enabled;
}

void View::tabs(const std::string& id, std::vector<std::string> labels, int& value, bool enabled)
{
	auto& b = add(Block::Tabs);
	b.id = id;
	b.options = std::move(labels);
	b.choice = &value;
	b.enabled = enabled;
}

void View::heading(const std::string& text) { add(Block::Heading).text = text; }

void View::unit(const std::string& text) { add(Block::Unit).text = text; }

void View::button(const std::string& id, const std::string& label, bool enabled, bool primary)
{
	auto& b = add(Block::Button);
	b.id = id;
	b.text = label;
	b.enabled = enabled;
	b.primary = primary;
}

void View::label(const std::string& text, Tone tone)
{
	auto& b = add(Block::Label);
	b.text = text;
	b.tone = tone;
}

void View::progress(bool active, double ratio)
{
	auto& b = add(Block::Progress);
	b.enabled = active;
	b.ratio = ratio;
}

void View::table(const std::string& id, std::vector<Column> columns, int rows, CellFunc cell, float height, int selected)
{
	auto& b = add(Block::Table);
	b.id = id;
	b.columns = std::move(columns);
	b.rows = rows;
	b.cell = std::move(cell);
	b.height = height;
	b.selected = selected;
}

void View::canvas(const std::string& id, float height, float minHeight)
{
	auto& b = add(Block::Canvas);
	b.id = id;
	b.height = height;
	b.minHeight = minHeight;
}

void Screen::jobStatus(View& v, bool done, const std::string& message, Tone tone)
{
	const bool running = host().jobs().running();
	double ratio = done ? 1.0 : 0.0;
	std::string text = message;
	if (running) {
		host().jobs().progress(ratio, text);
		if (text.empty()) text = "処理中…";
		tone = Tone::Muted;
	}
	v.progress(running, ratio);
	v.text(text.empty() ? " " : text, tone);   // 空でも 1 行ぶん空けて、下の表を動かさない
}

} // namespace krt::gui
