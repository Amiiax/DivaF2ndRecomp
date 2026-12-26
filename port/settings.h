/* The player's settings in the running game, whatever the system: read, put in
 * the environment and applied (settings.cpp). The F1 menu edits them. */
#pragma once
#include <map>
#include <string>
#include "launcher/options.h"

extern DivaOptions g_opt;
extern wchar_t g_settings_ini[MAX_PATH];
/* Reads settings.ini; what the environment already sets still wins. */
void settings_init();
void settings_apply();
/* The "<prefix><key><TAB>text" lines of language n (1..), key -> text. */
std::map<std::wstring, std::wstring> lang_lines(int n, const std::string& prefix);
/* A text of the port in the player's language (settings.ini Language). */
const wchar_t* diva_tr(const wchar_t* en);
