// Unit tests of latiddo_infos_rules.h (0.6.17: the round of the info screens with the double press,
// from the screen on view and with the standby screen of «En reposo, mostrar»), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. infos_test.cc -o infos_test
#include <cstdio>
#include <string>

#include "latiddo_infos_rules.h"

using latiddo_face_rules::Rest;
using latiddo_infos::Following;
using latiddo_infos::Page;
using latiddo_infos::RestPage;
using latiddo_infos::RoundData;

namespace {

int failures = 0;
int checks = 0;

void Same(const char* what, const std::string& got, const std::string& want) {
    checks++;
    if (got == want) {
        printf("ok    %-44s %s\n", what, got.c_str());
    } else {
        failures++;
        printf("FAIL  %-44s %s\n      %-44s %s (wanted)\n", what, got.c_str(), "", want.c_str());
    }
}

void True(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

RoundData Data(bool habits, bool claude, bool shopping) {
    RoundData d;
    d.habits = habits;
    d.claude = claude;
    d.shopping = shopping;
    return d;
}

const char* PageName(Page p) {
    switch (p) {
        case Page::kNone: return "-";
        case Page::kHome: return "Inicio";
        case Page::kReminder: return "Recordatorio";
        case Page::kHabits: return "Hábitos";
        case Page::kHabitList: return "Hoy";
        case Page::kClaude: return "Claude";
        case Page::kShopping: return "Lista";
        case Page::kPortal: return "Portal";
    }
    return "?";
}

const char* RestName(Rest r) {
    switch (r) {
        case Rest::kFace: return "cara";
        case Rest::kFixed: return "cara fija";
        case Rest::kClaude: return "Claude";
        case Rest::kClock: return "Reloj";
        case Rest::kWeather: return "Tiempo";
    }
    return "?";
}

// What the screen shows: the page opened, else the standby screen (or the face)
std::string OnView(Page open, Rest rest, const RoundData& d) {
    if (open != Page::kNone) return PageName(open);
    return (rest == Rest::kClaude && !d.claude) ? "cara" : RestName(rest);  // Claude without data: the face
}

// Double press after double press from standby, until the standby screen (or the face) comes back
std::string Walk(Rest rest, const RoundData& d) {
    const Page rest_page = RestPage(rest, d.claude, false);
    Page open = Page::kNone;
    std::string out = OnView(open, rest, d);
    for (int i = 0; i < 10; i++) {
        open = Following(open, rest_page, d);
        out += " > " + OnView(open, rest, d);
        if (open == Page::kNone) return out;
    }
    return out + " ... (no vuelve)";
}

}  // namespace

int main() {
    const RoundData all = Data(true, true, true);
    const RoundData claude_only = Data(false, true, false);
    const RoundData nothing = Data(false, false, false);

    printf("-- RestPage: the page the standby screen draws\n");
    Same("Cara", PageName(RestPage(Rest::kFace, true, false)), "-");
    Same("Cara fija", PageName(RestPage(Rest::kFixed, true, false)), "-");
    Same("Reloj (Inicio sin tiempo: no es página)", PageName(RestPage(Rest::kClock, true, false)), "-");
    Same("Tiempo = Inicio", PageName(RestPage(Rest::kWeather, true, false)), "Inicio");
    Same("Claude con datos", PageName(RestPage(Rest::kClaude, true, false)), "Claude");
    Same("Claude sin datos: la cara", PageName(RestPage(Rest::kClaude, false, false)), "-");
    Same("Tiempo en modo viaje: su cara", PageName(RestPage(Rest::kWeather, true, true)), "-");

    printf("\n-- The bug of 0.6.16: «En reposo: Tiempo», the double press stayed on Tiempo\n");
    Same("Tiempo: 1.er doble clic", PageName(Following(Page::kNone, Page::kHome, claude_only)), "Recordatorio");
    True("Tiempo: nunca abre Inicio (ya está en pantalla)",
         Following(Page::kNone, Page::kHome, all) != Page::kHome &&
             Following(Page::kShopping, Page::kHome, all) != Page::kHome);

    printf("\n-- The 4 standby modes, double press after double press\n");
    Same("Tiempo (con Claude)", Walk(Rest::kWeather, claude_only), "Tiempo > Recordatorio > Claude > Tiempo");
    Same("Tiempo (todo)", Walk(Rest::kWeather, all),
         "Tiempo > Recordatorio > Hábitos > Hoy > Claude > Lista > Tiempo");
    Same("Tiempo (nada más)", Walk(Rest::kWeather, nothing), "Tiempo > Recordatorio > Tiempo");
    Same("Claude (con Claude)", Walk(Rest::kClaude, claude_only), "Claude > Inicio > Recordatorio > Claude");
    Same("Claude (todo)", Walk(Rest::kClaude, all),
         "Claude > Lista > Inicio > Recordatorio > Hábitos > Hoy > Claude");
    Same("Claude sin datos: como la cara", Walk(Rest::kClaude, nothing), "cara > Inicio > Recordatorio > cara");
    Same("Reloj (con Claude)", Walk(Rest::kClock, claude_only), "Reloj > Inicio > Recordatorio > Claude > Reloj");
    Same("Reloj (todo)", Walk(Rest::kClock, all),
         "Reloj > Inicio > Recordatorio > Hábitos > Hoy > Claude > Lista > Reloj");
    Same("Cara (con Claude)", Walk(Rest::kFace, claude_only), "cara > Inicio > Recordatorio > Claude > cara");
    Same("Cara (todo)", Walk(Rest::kFace, all),
         "cara > Inicio > Recordatorio > Hábitos > Hoy > Claude > Lista > cara");
    Same("Cara fija (con Claude)", Walk(Rest::kFixed, claude_only),
         "cara fija > Inicio > Recordatorio > Claude > cara fija");

    printf("\n-- From a page opened in another way\n");
    Same("lista fija, reposo Tiempo: vuelve a Tiempo", PageName(Following(Page::kShopping, Page::kHome, all)), "-");
    Same("lista fija, reposo cara: vuelve a la cara", PageName(Following(Page::kShopping, Page::kNone, all)), "-");
    Same("salto de Claude, reposo cara: la lista", PageName(Following(Page::kClaude, Page::kNone, all)), "Lista");
    Same("salto de Claude, reposo Claude: la lista", PageName(Following(Page::kClaude, Page::kClaude, all)),
         "Lista");
    Same("en Hábitos sin hábitos ya: Claude", PageName(Following(Page::kHabits, Page::kNone, claude_only)),
         "Claude");
    Same("en la lista ya vacía, reposo Claude: Inicio",
         PageName(Following(Page::kShopping, Page::kClaude, claude_only)), "Inicio");

    printf("\n-- Every standby, every data, every page on view\n");
    const Rest rests[] = {Rest::kFace, Rest::kFixed, Rest::kClaude, Rest::kClock, Rest::kWeather};
    const Page pages[] = {Page::kNone,     Page::kHome,      Page::kReminder, Page::kHabits,
                          Page::kHabitList, Page::kClaude, Page::kShopping, Page::kPortal};
    int combos = 0;
    bool never_rest = true, only_available = true, closes = true, each_once = true, never_portal = true;
    for (Rest rest : rests) {
        for (int bits = 0; bits < 8; bits++) {
            const RoundData d = Data(bits & 1, bits & 2, bits & 4);
            const Page rest_page = RestPage(rest, d.claude, false);
            for (Page open : pages) {
                combos++;
                const Page p = Following(open, rest_page, d);
                if (rest_page != Page::kNone && p == rest_page) never_rest = false;
                if (p == Page::kPortal) never_portal = false;
                if (((p == Page::kHabits || p == Page::kHabitList) && !d.habits) || (p == Page::kClaude && !d.claude) ||
                    (p == Page::kShopping && !d.shopping)) {
                    only_available = false;
                }
            }
            // the walk from standby: every page there is, but the standby's, once; then back
            int seen[8] = {};
            Page open = Page::kNone;
            int steps = 0;
            do {
                open = Following(open, rest_page, d);
                seen[static_cast<int>(open)]++;
            } while (open != Page::kNone && ++steps < 10);
            if (open != Page::kNone) closes = false;
            const bool there[7] = {true, true, true, d.habits, d.habits, d.claude, d.shopping};
            for (int i = 1; i < 7; i++) {
                const int want = (there[i] && static_cast<Page>(i) != rest_page) ? 1 : 0;
                if (seen[i] != want) each_once = false;
            }
        }
    }
    printf("      (%d combinations)\n", combos);
    True("nunca abre la página del reposo", never_rest);
    True("nunca abre una página sin datos", only_available);
    True("la ronda siempre vuelve al reposo (o la cara)", closes);
    True("cada página que hay, una vez (menos la del reposo)", each_once);
    True("la ronda nunca abre la tarjeta del Portal (solo por voz)", never_portal);

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
