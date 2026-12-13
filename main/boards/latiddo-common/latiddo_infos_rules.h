#ifndef LATIDDO_INFOS_RULES_H
#define LATIDDO_INFOS_RULES_H

// The round of the info screens (0.6.17), pure so the PC test checks it (tests/infos_test.cc).
// latiddo_infos keeps the page on screen and calls Following() for the double press and for the
// single press on a page.
//
// The round, in its order: Inicio -> Próximo recordatorio -> Hábitos -> Hoy -> Claude -> Lista de la
// compra, and the standby screen. Hábitos and Hoy only with habits, Claude only with data from the
// bridge, the list only with something to buy.
//
// Until 0.6.16 the double press always opened Inicio and, on a page, went back to the face. With
// «En reposo, mostrar: Tiempo» (0.6.14) the standby screen is Inicio itself, so the double press
// went from Tiempo to Tiempo and back: it seemed to do nothing. Now every press goes to the screen
// after the one on view, and the standby screen is a step of the round in the place of its page:
// - Tiempo: Tiempo -> Recordatorio -> [Hábitos -> Hoy] -> [Claude] -> [Lista] -> Tiempo;
// - Claude: Claude -> [Lista] -> Inicio -> Recordatorio -> [Hábitos -> Hoy] -> Claude;
// - the face, the fixed face and Reloj (Inicio without the weather nor the Claude line): face ->
//   Inicio -> Recordatorio -> [Hábitos -> Hoy] -> [Claude] -> [Lista] -> face.
// The page of the standby screen is never opened again in the round: it is on screen already.

#include "latiddo_face_rules.h"

namespace latiddo_infos {

// kShopping (0.6.16): by voice (ShowShopping) and in the round after Claude (skipped with nothing
// to buy). kPortal (0.6.18): only by voice (ShowPortal, «¿cuál es tu IP?»), never in the round; a
// press on it closes it (latiddo_infos). kNone: no page opened (the face, or the standby screen of
// «En reposo, mostrar»).
enum class Page { kNone, kHome, kReminder, kHabits, kHabitList, kClaude, kShopping, kPortal };

// What the round can show now
struct RoundData {
    bool habits = false;    // Hábitos and Hoy (today's habits)
    bool claude = false;    // data from the bridge has arrived
    bool shopping = false;  // something to buy
};

// The page the standby screen draws («En reposo, mostrar»): Tiempo is Inicio, Claude (with data) is
// Claude. The face, the fixed face and Reloj are no page of the round, and nor is anything in the
// travel mode (its own face).
inline Page RestPage(latiddo_face_rules::Rest rest, bool has_claude, bool flight) {
    if (flight) return Page::kNone;
    switch (rest) {
        case latiddo_face_rules::Rest::kWeather: return Page::kHome;
        case latiddo_face_rules::Rest::kClaude: return has_claude ? Page::kClaude : Page::kNone;
        default: return Page::kNone;
    }
}

// The screen after the one on view: `open` is the page opened (kNone: none, so the standby screen
// or the face is on view); `rest` is RestPage(). kNone: back to the standby screen or the face.
inline Page Following(Page open, Page rest, const RoundData& d) {
    // The round as a circle; kNone is the face's place, just before Inicio
    constexpr Page kCircle[] = {Page::kNone,      Page::kHome,   Page::kReminder, Page::kHabits,
                                Page::kHabitList, Page::kClaude, Page::kShopping};
    constexpr int kSize = sizeof(kCircle) / sizeof(kCircle[0]);
    const Page on_view = open != Page::kNone ? open : rest;
    int at = 0;
    for (int i = 0; i < kSize; i++) {
        if (kCircle[i] == on_view) at = i;
    }
    for (int step = 1; step <= kSize; step++) {
        const Page p = kCircle[(at + step) % kSize];
        if (p == rest) return Page::kNone;  // the standby screen's place (with no standby page: the face's)
        switch (p) {
            case Page::kNone: break;  // the face's place, taken by the standby page: on
            case Page::kHome:
            case Page::kReminder: return p;
            case Page::kHabits:
            case Page::kHabitList:
                if (d.habits) return p;
                break;
            case Page::kClaude:
                if (d.claude) return p;
                break;
            case Page::kShopping:
                if (d.shopping) return p;
                break;
            case Page::kPortal:  // not in kCircle
                break;
        }
    }
    return Page::kNone;
}

}  // namespace latiddo_infos

#endif  // LATIDDO_INFOS_RULES_H
