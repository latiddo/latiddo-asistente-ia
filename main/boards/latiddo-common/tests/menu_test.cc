// Unit tests of latiddo_menu (the navigation of the menus of boxes), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. menu_test.cc ../latiddo_menu.cc -o menu_test
#include <cstdio>

#include "latiddo_menu.h"

using namespace latiddo_menu;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

}  // namespace

int main() {
    {
        Nav n;
        Check("down: the second box, no scroll", Move(&n, 6, 1, false) && n.selected == 1 && n.first == 0);
        Move(&n, 6, 1, false);
        Check("third box: still the first page", n.selected == 2 && n.first == 0);
        Move(&n, 6, 1, false);
        Check("fourth box: the list scrolls one", n.selected == 3 && n.first == 1);
        Move(&n, 6, 2, false);
        Check("last box", n.selected == 5 && n.first == 3);
        Check("down at the end without wrap: nothing", !Move(&n, 6, 1, false) && n.selected == 5);
        Check("down at the end with wrap: the first, back to the top", Move(&n, 6, 1, true) && n.selected == 0 &&
                                                                          n.first == 0);
        Check("up at the top without wrap: nothing", !Move(&n, 6, -1, false));
        Check("up at the top with wrap: the last one", Move(&n, 6, -1, true) && n.selected == 5 && n.first == 3);
        Move(&n, 6, -3, false);
        Check("up past the page: it scrolls up", n.selected == 2 && n.first == 2);
    }
    {
        Nav n;
        Check("a list of 2: down wraps to the first", Move(&n, 2, 1, true) && Move(&n, 2, 1, true) &&
                                                          n.selected == 0 && n.first == 0);
        Check("an empty list: nothing", !Move(&n, 0, 1, true));
        Check("three clicks of the one-button board: three boxes", Move(&n, 4, 3, true) && n.selected == 3 &&
                                                                       n.first == 1);
    }
    {
        Nav n{5, 3};
        Fit(&n, 4);
        Check("Fit after the list got shorter", n.selected == 3 && n.first == 1);
        n = Nav{2, 0};
        Fit(&n, 2);
        Check("Fit: a short list never scrolls", n.selected == 1 && n.first == 0);
    }
    Check("Wraps: the one button's down", Wraps(Key::kDown, Keys::kOneButton));
    Check("Wraps: not the volume keys", !Wraps(Key::kDown, Keys::kVolume) && !Wraps(Key::kUp, Keys::kVolume));

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
