#ifndef LATIDDO_MENU_H
#define LATIDDO_MENU_H

// The menus of boxes of the Latiddo robot (0.6.3: the travel mode; 0.7: the main menu and the
// notices): the navigation only, plain C++ (no ESP-IDF, no LVGL), unit-tested on the PC
// (tests/menu_test.cc). LatiddoMenuUi (latiddo_menu_ui.*) draws them.
//
// The same keys everywhere, from the buttons of each board (latiddo_buttons):
//   latiddo-waveshare-154: VOL+ up, VOL- down, PWR accept, PWR held 1 s back
//   latiddo-proto (one button): a click down (from the last box to the first), a double click
//   accept, held 1 s back
// kVisible boxes at a time; the list scrolls so that the one chosen is always on screen.
namespace latiddo_menu {

constexpr int kVisible = 3;

enum class Key { kUp, kDown, kAccept, kBack };

// Which keys the board has: its bar at the bottom says them
enum class Keys { kVolume, kOneButton };

struct Nav {
    int selected = 0;   // the box chosen, 0..count-1
    int first = 0;      // the first box on screen
    bool operator==(const Nav&) const = default;
};

// `delta` boxes down (> 0) or up (< 0). wrap: past the last one to the first (and back); without
// it, it stops at the ends. False when nothing changed.
bool Move(Nav* nav, int count, int delta, bool wrap);
// After the list changed (count, or a box chosen from outside): selected in range and on screen
void Fit(Nav* nav, int count);
// Down (Key::kDown) wraps on the one-button board, so a click always moves; up and down stop at
// the ends with the volume keys
bool Wraps(Key key, Keys keys);

// The board's keys for the menus (0.6.8): latiddo-waveshare-154 kVolume; latiddo-proto kOneButton,
// or kVolume with the portal's «Botones: 3» (0.6.11, latiddo_tuning::Buttons; VOL+ GPIO 38 and VOL-
// GPIO 39 wired): its constructor calls SetBoardKeys before the display exists
void SetBoardKeys(Keys keys);
Keys BoardKeys();

}  // namespace latiddo_menu

#endif  // LATIDDO_MENU_H
