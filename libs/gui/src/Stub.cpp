// KRT_GUI=OFF のときの中身 (画面の無い exe)
#include "krt/gui/Screen.h"

#include <cstdio>

namespace krt::gui {

bool available() { return false; }

int run(const CommandLine& cl, Screen&)
{
	std::fprintf(stderr, "error: この実行ファイルには画面がありません。--cli を付けて実行してください (--help 参照)\n");
	(void)cl;
	return 2;
}

} // namespace krt::gui
