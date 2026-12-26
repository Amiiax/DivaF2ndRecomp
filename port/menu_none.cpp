/* The F1 menu (options_menu.cpp) is drawn with Windows' own tools: elsewhere,
 * for now, the game has none. Settings come from settings.ini. */
#include <string>
#include <vector>

extern "C" void diva_options_select_to_game(int) {}
/* -2: no menu to choose in; the game goes on as if the player had backed out. */
int diva_menu_pick(const wchar_t*, const std::vector<std::wstring>&, int) { return -2; }
