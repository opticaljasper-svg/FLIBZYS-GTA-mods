// What the settings panel asks of the mod (plugin.cpp). No game calls in these, so they work on any thread.
#pragma once
#include <atomic>
#include <cstdint>

namespace vt {

void say(const char* format, ...);          // a line in the log
void detail(const char* format, ...);       // the same, only with detailed_log=1 in config.ini
extern bool detailed;
int levelOf(int row);
void setLevel(int row, int level);          // where that level was on the slider
int amountOf(int row);                      // 0 to 200, 100 the game's usual
void setAmount(int row, int amount);
void resetLevels();
bool onlyAdded();                           // none of the game's own on the road
void setOnlyAdded(bool on);
bool onlyPatriots();                         // the TEST tab's "Nothin' but Patriots". Not saved
void setOnlyPatriots(bool on);
void saveIfDue();                           // the settings, if something changed
int previewCount();
int previewStep(int step);                  // the vehicle the TEST tab is at, after moving that many
const char* previewName(int index, const char** model);
void previewShow();                         // it is put in front of the player once out of the menus

// What opens the panel. 0: none.
constexpr int kDefaultKey = 0x24, kDefaultPad = 0x0088;  // Home; right stick click + d-pad right

// Whether the two buttons were pressed just now. With one of the d-pad and one that isn't, the d-pad one comes last (or both at once):
// the other way round belongs to the game, as Left and then the right stick click, which turns the page of the car's info in slow motion.
constexpr bool pressedTogether(uint32_t two, uint32_t now, uint32_t was) {
    const uint32_t dpad = two & 0xF, other = two & ~0xFu;
    return two && (now & two) == two && (was & two) != two && !(dpad && other && (was & dpad));
}
struct Openers {
    std::atomic<int> key{kDefaultKey}, mods{0}, pad{kDefaultPad};
    std::atomic<bool> padOn{true};
};
extern Openers openers;
void openersChanged();                      // to be saved
bool usableKey(int vk);                     // FALSE: it can't be used, or something else here has it
bool usablePad(int buttons);

// Kerosene, if it is there. Only on the game's script thread.
bool keroseneMenuOpen();
void keroseneCapture(uint32_t what);        // KEROSENE_CAPTURE_*
void notify(const char* text);

}  // namespace vt
