#include "latiddo_menu.h"

namespace latiddo_menu {

void Fit(Nav* nav, int count) {
    if (count <= 0) {
        *nav = Nav();
        return;
    }
    if (nav->selected < 0) {
        nav->selected = 0;
    }
    if (nav->selected >= count) {
        nav->selected = count - 1;
    }
    const int max_first = count > kVisible ? count - kVisible : 0;
    if (nav->first > max_first) {
        nav->first = max_first;
    }
    if (nav->first < 0) {
        nav->first = 0;
    }
    if (nav->selected < nav->first) {
        nav->first = nav->selected;
    }
    if (nav->selected >= nav->first + kVisible) {
        nav->first = nav->selected - kVisible + 1;
    }
}

bool Move(Nav* nav, int count, int delta, bool wrap) {
    if (count <= 0 || delta == 0) {
        return false;
    }
    const Nav before = *nav;
    int s = nav->selected + delta;
    if (wrap) {
        s %= count;
        if (s < 0) {
            s += count;
        }
    } else {
        s = s < 0 ? 0 : s >= count ? count - 1 : s;
    }
    nav->selected = s;
    Fit(nav, count);
    return !(*nav == before);
}

namespace {
Keys board_keys =
#if CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
    Keys::kVolume;
#else
    Keys::kOneButton;
#endif
}  // namespace

void SetBoardKeys(Keys keys) {
    board_keys = keys;
}

Keys BoardKeys() {
    return board_keys;
}

bool Wraps(Key key, Keys keys) {
    return key == Key::kDown && keys == Keys::kOneButton;
}

}  // namespace latiddo_menu
