/* The translations, lang/<code>.txt, embedded by CMakeLists.txt in the order of
 * settings.ini's Language (1 = the first; 0 = the game's English). */
#pragma once
struct DivaLang {
    const char* code;
    const unsigned char* txt; unsigned int size;
    const unsigned char* game; unsigned int game_size;   /* what the game gets: the same, or lang/shaped/<code>.txt (tools/shape.py) */
};
extern "C" const DivaLang g_langs[];
extern "C" const unsigned int g_lang_count;
