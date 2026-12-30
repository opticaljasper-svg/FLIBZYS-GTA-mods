// The mods' messages on the screen, as cards at the left: a dark box with a coloured strip, a bold title, smaller text and a
// countdown. One stack for all of FLIBZY's mods.
#pragma once
#include <windows.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "main.h"

namespace toast {
constexpr size_t kLine = 70, kLines = 9;  // letters in a line of a card, and lines
inline std::vector<std::string> wrap(std::string_view text) {
    std::vector<std::string> lines;
    while (!text.empty()) {
        if (text.front() == ' ' || text.front() == '\n') {
            text.remove_prefix(1);
            continue;
        }
        size_t n = std::min(text.find('\n'), text.size());
        if (n > kLine) {
            const size_t space = text.rfind(' ', kLine);
            n = space != std::string_view::npos ? space : std::min(text.find(' '), n);  // one long word stays whole
        }
        if (lines.size() == kLines) return lines.back() += " ...", lines;
        lines.emplace_back(text.substr(0, n));
        text.remove_prefix(n);
    }
    return lines;
}
#if defined(VICEHOOK_BUILDING) && !defined(TOAST_LOOK)  // the mods' own tests, with a pretend ViceHook
inline void show(const char* text) { showNotification(text); }
inline void loaded(const char*, const char* = nullptr) {}
#else
// Any thread. A title of its own, or the mod's name, which TEXT needn't begin with then. A newer card takes the place of one with the same title.
void show(const char* text, const char* title = nullptr, int seconds = 0);
// At every start, once: that the mod is ready, or what is wrong. Cards wait until the player is in the game.
void loaded(const char* version, const char* problem = nullptr);
void attach(HMODULE module, const char* mod);  // from DllMain, once
#endif
}  // namespace toast
