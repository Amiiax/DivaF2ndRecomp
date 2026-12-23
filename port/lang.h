/* The translations, lang/<code>.txt, embedded by CMakeLists.txt in the order of
 * settings.ini's Language (1 = the first; 0 = the game's English). */
#pragma once
struct DivaLang { const char* code; const unsigned char* txt; unsigned int size; };
extern "C" const DivaLang g_langs[];
extern "C" const unsigned int g_lang_count;
