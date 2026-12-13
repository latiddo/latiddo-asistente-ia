#ifndef LATIDDO_FLIGHT_RULES_H
#define LATIDDO_FLIGHT_RULES_H

#include <cstdint>
#include <string>
#include <vector>

// «Modo viaje» of the Latiddo robot (the calm flight mode), the rules only: plain C++ (no ESP-IDF),
// unit-tested on the PC (tests/flight_test.cc). latiddo_flight runs it and LatiddoDisplay draws it.
//
// - The countdown text at the bottom: "Faltan 2 h 40 min", "Faltan 45 min", "Falta 1 min".
// - The flight's duration is the ticket's (gate to gate): the countdown, from the take-off, is
//   kTaxiMinutes shorter (the taxiing before and after), so it ends about at the landing.
// - The take-off and the landing, step by step (0.6.4): one screen at a time with what is happening
//   and a button to go on; one step of each breathes 3 times with the rhythm chosen.
// - «Turbulencia»: three short screens, then the breathing Tranquila 4·6.
// - The guided breathing: inhale / hold / exhale / hold in seconds; the phase and the second of a
//   moment, and the size of the heart (0..1000: smallest .. largest).
// - «Anclarme» (5-4-3-2-1 grounding), text only: five steps, one at a time, then «Bien hecho».
namespace latiddo_flight_rules {

constexpr int kMinMinutes = 60;             // the ticket's duration (0.6.5: 1 h at least)
constexpr int kMaxMinutes = 14 * 60;
constexpr int kTaxiMinutes = 20;            // gate -> runway and runway -> gate (15-25 min)
constexpr int kMinAirMinutes = 10;
constexpr int kExtraMinutes = 10;           // PLUS during the flight: the countdown 10 min longer
constexpr int kTurbulenceSteps = 3;         // then the breathing Tranquila 4·6
constexpr int kBreathSeconds = 120;         // one guided breathing

// The countdown from the take-off for a ticket of `ticket_minutes` (kTaxiMinutes less, at least
// kMinAirMinutes), in seconds
int AirSeconds(int ticket_minutes);

// ---------------------------------------------------------------- the take-off and the landing
// Step by step (0.6.4): the text, the button that goes on («Listo», «Lo noto»...); a step with
// `breathe` shows its text kGuideBreathDelaySeconds, then kGuideBreaths breaths with the rhythm
// chosen, then its text again. The take-off starts with «Despegamos» (the countdown too) and goes
// to the flight's menu by itself kTakeoffIdleSeconds untouched; the landing never starts by itself
// (0.6.5b): kLandingGuideSeconds before the end of the countdown a soft beep and «¿Empezamos el
// aterrizaje?» Empezar / Más tarde (again kLandingAskAgainSeconds later), or «Aterrizaje» in the
// menu. Once on, it stays on its step untouched (a delay is possible). Its last step: landed; the
// countdown at 0 with the landing not started: landed too. Left half way (the take-off untouched,
// say), the flight's menu offers «Seguir despegue» / «Seguir aterrizaje» from that step.
enum class Guide { kTakeoff, kLanding };
struct GuideStep {
    const char* text;
    const char* button;
    bool breathe;
};
int GuideSteps(Guide guide);                // 7 / 8
GuideStep GuideAt(Guide guide, int step);   // 0..GuideSteps-1
constexpr int kGuideBreaths = 3;
constexpr int kGuideBreathDelaySeconds = 5;
constexpr int kTakeoffIdleSeconds = 10 * 60;
constexpr int kLandingGuideSeconds = 20 * 60;
// «Más tarde» to «¿Empezamos el aterrizaje?»: asked again this long after (0.6.5b)
constexpr int kLandingAskAgainSeconds = 10 * 60;
// When the take-off / the landing ends: the happy face, a short congratulation and a soft beep for
// kCelebrateSeconds (any key closes it), then the menu (0.6.5)
constexpr int kCelebrateSeconds = 6;
struct Celebration {
    const char* title;   // «¡Ya estás volando!»
    const char* text;    // «Lo has hecho genial»
};
Celebration CelebrationOf(Guide guide);

// «Turbulencia», step 0..kTurbulenceSteps-1: a title (or "") and its text
struct TurbulenceStep {
    const char* title;
    const char* text;
};
TurbulenceStep Turbulence(int step);

// "Faltan 1 h 20 min" (minutes rounded up), "Faltan 45 min", "Falta 1 min", "" at 0
std::string LeftText(int64_t seconds_left);
// "2 h 40 min", "45 min", "3 h": the duration as the portal and the robot say it
std::string DurationText(int minutes);

// ---------------------------------------------------------------- breathing

// Tranquila 4·6 (the default: a longer exhale, no holding), Lenta 5·5, Caja 4·4·4·4, Para dormir 4·7·8
enum class Rhythm { k46 = 0, k55 = 1, kBox = 2, k478 = 3 };
constexpr int kRhythms = 4;
const char* RhythmName(Rhythm r);           // "Tranquila 4·6", "Lenta 5·5", "Caja 4·4·4·4", "Para dormir 4·7·8"
const char* RhythmKey(Rhythm r);            // "4-6", "5-5", "box", "4-7-8" (portal and NVS)
bool ParseRhythm(const std::string& key, Rhythm* out);

enum class Breath { kIn, kHoldIn, kOut, kHoldOut };
int CycleSeconds(Rhythm r);                 // one breath: in, hold, out, hold
struct BreathView {
    Breath phase = Breath::kIn;
    const char* word = "Inspira";          // "Inspira", "Mantén", "Suelta"
    int second = 1;                         // 1.. the seconds of this phase, counting up
    int phase_seconds = 4;
    int size = 0;                           // heart size 0..1000 (smooth: eased in and out)
};
// `ms` since the breathing started (it loops for as long as it lasts)
BreathView BreathAt(Rhythm r, int64_t ms);

// ---------------------------------------------------------------- «Anclarme» (5-4-3-2-1)

constexpr int kAnchorSteps = 5;             // then the end: «Bien hecho. Sigues aquí»
constexpr int kAnchorIdleSeconds = 120;     // no press this long: back to the countdown
constexpr int kAnchorEndSeconds = 10;       // the end on screen, then back to the countdown
struct AnchorStep {
    int count;                              // 5, 4, 3, 2, 1
    const char* text;                       // "Mira 5 cosas a tu alrededor"
};
AnchorStep Anchor(int step);                // step 0..kAnchorSteps-1

// ---------------------------------------------------------------- the menu (0.6.3)
// The travel mode is used from a menu of boxes (latiddo_menu): one per moment, with the state at the
// top. «Salir del modo viaje» asks first (kConfirmExit).
// kRhythm (0.6.4): «Respirar» opens the four rhythms; the one chosen starts the breathing and is
// kept (the same setting as the portal's). kLandingAsk (0.6.5b): «¿Empezamos el aterrizaje?»
enum class Menu { kAsk, kReady, kFlying, kLanded, kConfirmExit, kRhythm, kLandingAsk };
enum class Item {
    kActivate, kPlus10, kMinus10, kCancel, kBreathe, kAnchor, kTakeOff, kTurbulence, kExit, kYes, kNo,
    kRhythm46, kRhythm55, kRhythmBox, kRhythm478, kLanding,
    kResumeTakeoff, kResumeLanding, kStartLanding, kLater,   // 0.6.5b
};
Rhythm ItemRhythm(Item item);                // the rhythm of a kRhythm* box
int RhythmBox(Rhythm rhythm);                // its box in Menu::kRhythm
// The take-off / the landing left half way: the flight's menu offers to go on with it (0.6.5b):
// «Seguir despegue» first, «Seguir aterrizaje» in the place of «Aterrizaje»
struct Resume {
    bool takeoff = false;
    bool landing = false;
};
std::vector<Item> MenuItems(Menu menu, Resume resume = {});
std::string ItemText(Item item, int ticket_minutes);   // «Activar · 2 h 45», «+10 min», «Respirar»...
// The state at the top: «Modo viaje», «Antes de volar · 2 h 25», «Faltan 1 h 20» (left_s), «Respirar»,
// «Aterrizando» (no time left, the landing on), «En tierra», «¿Salir del modo viaje?»,
// «¿Empezamos el aterrizaje?»
std::string MenuStatus(Menu menu, int ticket_minutes, int64_t left_s);
// The box chosen when a menu opens: «Activar», «Respirar»; «No» when asking to leave; «Empezar»
int MenuStart(Menu menu);
// «2 h 45», «2 h», «45 min»
std::string ShortDuration(int minutes);

}  // namespace latiddo_flight_rules

#endif  // LATIDDO_FLIGHT_RULES_H
