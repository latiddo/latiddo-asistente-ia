// Unit tests of latiddo_flight_rules (calm flight mode: countdown texts, notices, breathing), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. flight_test.cc ../latiddo_flight_rules.cc -o flight_test
#include <cstdio>
#include <string>

#include "latiddo_flight_rules.h"

using namespace latiddo_flight_rules;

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
    // ---- countdown
    Check("LeftText 2 h 40 min", LeftText(160 * 60) == "Faltan 2 h 40 min");
    Check("LeftText rounds the minutes up", LeftText(79 * 60 + 1) == "Faltan 1 h 20 min");
    Check("LeftText whole hours", LeftText(3 * 3600) == "Faltan 3 h");
    Check("LeftText 45 min", LeftText(45 * 60) == "Faltan 45 min");
    Check("LeftText the last minute", LeftText(59) == "Falta 1 min" && LeftText(60) == "Falta 1 min");
    Check("LeftText at 0", LeftText(0).empty() && LeftText(-5).empty());
    Check("DurationText", DurationText(160) == "2 h 40 min" && DurationText(45) == "45 min" && DurationText(120) == "2 h");

    {
        Check("AirSeconds: the ticket less 20 min", AirSeconds(165) == 145 * 60);
        Check("AirSeconds: at least 10 min", AirSeconds(25) == 10 * 60);
        // the take-off and the landing, step by step (0.6.4)
        Check("take-off: 7 steps, «Listo» first, «Aceptar» last", GuideSteps(Guide::kTakeoff) == 7 &&
                  std::string(GuideAt(Guide::kTakeoff, 0).button) == "Listo" &&
                  std::string(GuideAt(Guide::kTakeoff, 6).button) == "Aceptar" &&
                  std::string(GuideAt(Guide::kTakeoff, 0).text) == "Nos dan permiso para despegar. Respira hondo");
        Check("take-off: the third step breathes", GuideAt(Guide::kTakeoff, 2).breathe &&
                                                    std::string(GuideAt(Guide::kTakeoff, 2).button) == "Sigo" &&
                                                    !GuideAt(Guide::kTakeoff, 3).breathe);
        Check("landing: 8 steps, the fifth breathes, «Ya estás en tierra» last",
              GuideSteps(Guide::kLanding) == 8 && GuideAt(Guide::kLanding, 4).breathe &&
                  std::string(GuideAt(Guide::kLanding, 7).text) == "Ya estás en tierra. Lo has hecho muy bien" &&
                  std::string(GuideAt(Guide::kLanding, 0).button) == "Vale");
        Check("the congratulations", std::string(CelebrationOf(Guide::kTakeoff).title) == "¡Ya estás volando!" &&
                                         std::string(CelebrationOf(Guide::kTakeoff).text) == "Lo has hecho genial" &&
                                         std::string(CelebrationOf(Guide::kLanding).title) == "¡Ya estás en tierra!" &&
                                         std::string(CelebrationOf(Guide::kLanding).text) == "Lo has conseguido");
        Check("1 h at least; «Más tarde» asks again 10 min later", kMinMinutes == 60 && kLandingAskAgainSeconds == 600);
        Check("the take-off left half way: «Seguir despegue» first",
              MenuItems(Menu::kFlying, Resume{true, false}).size() == 8 &&
                  MenuItems(Menu::kFlying, Resume{true, false})[0] == Item::kResumeTakeoff &&
                  MenuItems(Menu::kFlying, Resume{true, false})[4] == Item::kLanding &&
                  ItemText(Item::kResumeTakeoff, 120) == "Seguir despegue");
        Check("the landing left half way: «Seguir aterrizaje» in the place of «Aterrizaje»",
              MenuItems(Menu::kFlying, Resume{false, true}).size() == 7 &&
                  MenuItems(Menu::kFlying, Resume{false, true})[3] == Item::kResumeLanding &&
                  ItemText(Item::kResumeLanding, 120) == "Seguir aterrizaje");
        Check("«¿Empezamos el aterrizaje?» Empezar (chosen) / Más tarde",
              MenuItems(Menu::kLandingAsk) == std::vector<Item>({Item::kStartLanding, Item::kLater}) &&
                  MenuStart(Menu::kLandingAsk) == 0 && ItemText(Item::kStartLanding, 120) == "Empezar" &&
                  ItemText(Item::kLater, 120) == "Más tarde" &&
                  MenuStatus(Menu::kLandingAsk, 120, 1200) == "¿Empezamos el aterrizaje?");
        Check("a step out of range stays inside", std::string(GuideAt(Guide::kLanding, 99).button) == "Aceptar" &&
                                                     std::string(GuideAt(Guide::kTakeoff, -1).button) == "Listo");
        Check("one breath: 10 s Tranquila, 16 s Caja, 19 s Para dormir",
              CycleSeconds(Rhythm::k46) == 10 && CycleSeconds(Rhythm::kBox) == 16 && CycleSeconds(Rhythm::k478) == 19);
        Check("turbulence: 3 steps", std::string(Turbulence(0).title) == "Turbulencia" &&
                                         std::string(Turbulence(1).text) == "Los aviones están hechos para atravesarla." &&
                                         std::string(Turbulence(2).text) == "Cinturón puesto y respira conmigo." &&
                                         std::string(Turbulence(7).text) == "Cinturón puesto y respira conmigo.");
    }

    // ---- breathing
    Rhythm r;
    Check("rhythm keys", ParseRhythm("4-6", &r) && r == Rhythm::k46 && ParseRhythm("5-5", &r) && r == Rhythm::k55 &&
                             ParseRhythm("box", &r) && r == Rhythm::kBox && ParseRhythm("4-7-8", &r) &&
                             r == Rhythm::k478 && !ParseRhythm("4-4", &r) && !ParseRhythm("x", &r));
    Check("rhythm names", std::string(RhythmName(Rhythm::k46)) == "Tranquila 4·6" &&
                              std::string(RhythmName(Rhythm::k55)) == "Lenta 5·5" &&
                              std::string(RhythmName(Rhythm::kBox)) == "Caja 4·4·4·4" &&
                              std::string(RhythmName(Rhythm::k478)) == "Para dormir 4·7·8");
    Check("the default rhythm (0) is Tranquila 4·6", static_cast<int>(Rhythm::k46) == 0);
    {
        BreathView v = BreathAt(Rhythm::k46, 0);
        Check("4·6 starts inhaling, small heart", v.phase == Breath::kIn && v.second == 1 && v.size == 0 &&
                                                      std::string(v.word) == "Inspira");
        v = BreathAt(Rhythm::k46, 2000);
        Check("4·6 halfway in: second 3, half size", v.second == 3 && v.size == 500);
        v = BreathAt(Rhythm::k46, 4000);
        Check("4·6 at 4 s: exhaling 6 s, no holding, full size", v.phase == Breath::kOut && v.size == 1000 &&
                                                                     std::string(v.word) == "Suelta" &&
                                                                     v.second == 1 && v.phase_seconds == 6);
        v = BreathAt(Rhythm::k46, 9999);
        Check("4·6 end of the cycle: second 6, nearly small", v.second == 6 && v.size < 10);
        v = BreathAt(Rhythm::k46, 10000);
        Check("4·6 loops after 10 s", v.phase == Breath::kIn && v.second == 1);
        v = BreathAt(Rhythm::k55, 5000);
        Check("5·5: exhaling at 5 s, then inhaling at 10 s", v.phase == Breath::kOut && v.phase_seconds == 5 &&
                                                                 BreathAt(Rhythm::k55, 10000).phase == Breath::kIn);
    }
    {
        BreathView v = BreathAt(Rhythm::kBox, 5000);
        Check("box: hold after inhaling, full size", v.phase == Breath::kHoldIn && v.size == 1000 &&
                                                         std::string(v.word) == "Mantén" && v.second == 2);
        v = BreathAt(Rhythm::kBox, 13500);  // (box)
        Check("box: hold after exhaling, small", v.phase == Breath::kHoldOut && v.size == 0 && v.second == 2);
        v = BreathAt(Rhythm::k478, 4000 + 6999);
        Check("4·7·8: hold 7 s", v.phase == Breath::kHoldIn && v.second == 7 && v.phase_seconds == 7);
        v = BreathAt(Rhythm::k478, 11000 + 7999);
        Check("4·7·8: exhale 8 s, then inhale", v.phase == Breath::kOut && v.second == 8 &&
                                                    BreathAt(Rhythm::k478, 19000).phase == Breath::kIn);
    }

    // ---- «Anclarme»
    Check("anchor: 5 steps, 5 to 1", Anchor(0).count == 5 && Anchor(4).count == 1 &&
                                         std::string(Anchor(0).text) == "Mira 5 cosas a tu alrededor" &&
                                         std::string(Anchor(1).text) == "Toca 4 cosas" &&
                                         std::string(Anchor(2).text) == "Escucha 3 sonidos" &&
                                         std::string(Anchor(3).text) == "Huele 2 cosas" &&
                                         std::string(Anchor(4).text) == "Nota 1 sabor");
    Check("anchor: out of range stays inside", Anchor(9).count == 1 && Anchor(-1).count == 5);

    // ---- the menu (0.6.3)
    Check("menu when turned on: Activar, +10, -10, Cancelar",
          MenuItems(Menu::kAsk) == std::vector<Item>({Item::kActivate, Item::kPlus10, Item::kMinus10, Item::kCancel}));
    Check("menu before the take-off", MenuItems(Menu::kReady) ==
                                          std::vector<Item>({Item::kTakeOff, Item::kBreathe, Item::kAnchor, Item::kExit}));
    Check("menu in flight: seven boxes, «Aterrizaje» just above «+10 min»", MenuItems(Menu::kFlying).size() == 7 &&
                                           MenuItems(Menu::kFlying)[1] == Item::kTurbulence &&
                                           MenuItems(Menu::kFlying)[3] == Item::kLanding &&
                                           MenuItems(Menu::kFlying)[4] == Item::kPlus10 &&
                                           MenuItems(Menu::kFlying).back() == Item::kExit &&
                                           ItemText(Item::kLanding, 0) == "Aterrizaje");
    Check("menu landed: only leave", MenuItems(Menu::kLanded) == std::vector<Item>({Item::kExit}));
    Check("leaving asks Sí / No, «No» chosen first", MenuItems(Menu::kConfirmExit).size() == 2 &&
                                                       MenuStart(Menu::kConfirmExit) == 1 && MenuStart(Menu::kReady) == 0);
    Check("ShortDuration", ShortDuration(165) == "2 h 45" && ShortDuration(120) == "2 h" &&
                               ShortDuration(45) == "45 min" && ShortDuration(65) == "1 h 05");
    Check("Activar with the duration", ItemText(Item::kActivate, 165) == "Activar · 2 h 45");
    Check("+10 / -10", ItemText(Item::kPlus10, 0) == "+10 min" && ItemText(Item::kMinus10, 0) == "-10 min");
    Check("state before the take-off", MenuStatus(Menu::kReady, 145, 0) == "Antes de volar · 2 h 25");
    Check("state in flight", MenuStatus(Menu::kFlying, 0, 80 * 60) == "Faltan 1 h 20" &&
                                 MenuStatus(Menu::kFlying, 0, 30) == "Falta 1 min" &&
                                 MenuStatus(Menu::kFlying, 0, 0) == "Aterrizando");
    Check("state landed and leaving", MenuStatus(Menu::kLanded, 0, 0) == "En tierra" &&
                                          MenuStatus(Menu::kConfirmExit, 0, 0) == "¿Salir del modo viaje?");
    // ---- «Respirar»: the four rhythms (0.6.4)
    Check("the rhythms' menu: four boxes, in the portal's order",
          MenuItems(Menu::kRhythm).size() == 4 && ItemText(Item::kRhythm46, 0) == "Tranquila 4·6" &&
              ItemText(Item::kRhythm55, 0) == "Lenta 5·5" && ItemText(Item::kRhythmBox, 0) == "Caja 4·4·4·4" &&
              ItemText(Item::kRhythm478, 0) == "Para dormir 4·7·8" && MenuStatus(Menu::kRhythm, 0, 0) == "Respirar");
    Check("the last rhythm used is the box chosen", RhythmBox(Rhythm::k46) == 0 && RhythmBox(Rhythm::kBox) == 2 &&
                                                         RhythmBox(Rhythm::k478) == 3 &&
                                                         ItemRhythm(MenuItems(Menu::kRhythm)[1]) == Rhythm::k55);

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
