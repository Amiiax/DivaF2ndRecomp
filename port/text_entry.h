#pragma once
/* What the player is writing (cellOskDialog): the text and its caret, in UTF-16
 * units as the game counts them, and the letters offered to a controller. The
 * window is options_menu.cpp's. */
#include <algorithm>
#include <string>
#include <tuple>
#include <vector>

struct TextEntry {
    std::wstring text;
    size_t caret = 0, limit = 0;
    bool no_space = false;

    static bool high(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
    static bool low(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

    void start(const wchar_t* initial, size_t max, bool nospace)
    {
        text = initial; limit = max; no_space = nospace;
        if (text.size() > limit) text.resize(limit);
        caret = text.size();
    }
    /* Never half of a letter made of two units: the first one waits for room for both. */
    void insert(wchar_t c)
    {
        if (c < 0x20 || c == 0x7F || (c == L' ' && no_space)) return;
        if (low(c) && (!caret || !high(text[caret - 1]))) return;
        if (text.size() + (high(c) ? 2 : 1) > limit) return;
        text.insert(caret++, 1, c);
    }
    void left()  { if (caret) caret -= caret > 1 && low(text[caret - 1]) ? 2 : 1; }
    void right() { if (caret < text.size()) caret += high(text[caret]) && caret + 1 < text.size() ? 2 : 1; }
    void del()   { const size_t a = caret; right(); text.erase(a, caret - a); caret = a; }
    void back()  { if (caret) { left(); del(); } }
};

enum { TEXT_COLS = 10, TEXT_ROWS = 4 };

/* Pages of TEXT_COLS x TEXT_ROWS letters: Latin, signs, then the player's own
 * language. `sample` is all its texts: the letters found there are the ones it needs
 * (not its "letters" line: those drawn for the game's font, more than it uses). */
inline std::vector<std::wstring> text_pages(const std::wstring& sample)
{
    std::vector<std::wstring> p = {
        L"1234567890qwertyuiopasdfghjkl'zxcvbnm,.-",
        L"1234567890QWERTYUIOPASDFGHJKL!ZXCVBNM?:_",
        L"1234567890!?&@#%+=*/()[]<>{}\"';:~^$|\\,.-",
    };
    std::wstring more;
    bool kana = false;
    const size_t drawn = sample.find(L"\nletters\t"), after = drawn == sample.npos ? drawn : sample.find(L'\n', drawn + 1);
    for (size_t i = 0; i < sample.size(); i++) {
        if (i == drawn && after != sample.npos) i = after;
        const wchar_t c = sample[i];
        if (c >= 0x3041 && c <= 0x30FE) kana = true;
        else if ((c >= 0xC0 && c < 0x530 && c != 0xD7 && c != 0xF7) || (c >= 0x1E00 && c < 0x1F00)) more += c;
    }
    std::sort(more.begin(), more.end());
    more.erase(std::unique(more.begin(), more.end()), more.end());
    /* A smiley's letters, not the language's: only an alphabet that is there whole */
    for (const auto& [first, from, to] : { std::tuple{ 0x3B1, 0x370, 0x400 }, std::tuple{ 0x430, 0x400, 0x530 } })
        if (more.find((wchar_t)first) == more.npos) std::erase_if(more, [from = from, to = to](wchar_t c) { return c >= from && c < to; });
    if (kana) {
        more.clear();
        for (wchar_t c = 0x3041; c <= 0x3093; c++) more += c;
        for (wchar_t c = 0x30A1; c <= 0x30F6; c++) more += c;
        more += 0x30FC;
    }
    for (size_t i = 0; i < more.size(); i += TEXT_COLS * TEXT_ROWS) p.push_back(more.substr(i, TEXT_COLS * TEXT_ROWS));
    return p;
}
