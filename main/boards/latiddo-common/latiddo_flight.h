#ifndef LATIDDO_FLIGHT_H
#define LATIDDO_FLIGHT_H

#include <cstdint>
#include <string>
#include <vector>

#include "board.h"  // NetworkEventCallback
#include "latiddo_flight_rules.h"
#include "latiddo_menu.h"
#include "mcp_server.h"  // ToolResult

// «Modo viaje» of the Latiddo robot (the calm flight mode). It works with no Wi-Fi at all: the
// countdown runs on the robot's own clock (esp_timer), and the clock of the top bar keeps running
// without SNTP (the system clock was set at home; it survives a restart too, not a power cut). The
// rules and the texts: latiddo_flight_rules.
//
// Since 0.6.3 it is used from a MENU of boxes (latiddo_menu, LatiddoMenuUi), the same keys on every
// screen (latiddo_buttons): latiddo-waveshare-154 (VOL- left, PWR middle, VOL+ right on its top edge;
// 0.6.5) VOL- up, VOL+ down, PWR accept, PWR held 1 s back;
// latiddo-proto a click down (from the last box to the first), a double click accept, held 1 s back.
// In the take-off and the landing the main button held 1 s asks «¿Salir del modo viaje?» (0.6.5b).
// At the top of the menu, the state; at the bottom, always, the bar of the keys (0.6.5: also on
// Respirar, Anclarme, Turbulencia and the steps, with «Volver» / «Mantén ... para volver»).
// 1. Turned on with 5 clicks (no Wi-Fi needed): «Activar · 2 h» (always 2 h to start with, 1 h
//    to 14 h since 0.6.5), «+10 min», «-10 min», «Cancelar» (or back, or kAskSeconds untouched). «Activar»: phase
//    kReady; the Wi-Fi off a few seconds later: no reconnection tries, no portal, no wake word
//    ("Latido"), no sound at all (latiddo_silence::Muted). A Focus on is stopped; Claude's notices
//    are forgotten. The portal only chooses the breathing's rhythm (Ajustes → Viaje).
// 2. Before the take-off («✈ Antes de volar · 2 h 25»): Despegamos (first, 0.6.4), Respirar,
//    Anclarme, Salir del modo viaje. «Respirar» (here and in flight, 0.6.4) opens the four rhythms (Tranquila 4·6, Lenta
//    5·5, Caja 4·4·4·4, Para dormir 4·7·8) with the last one used chosen; the one accepted starts the
//    breathing and is kept, the same setting as the portal's; back returns to the menu.
//    «Despegamos»: the countdown starts (the ticket's duration less kTaxiMinutes,
//    latiddo_flight_rules::AirSeconds) and the take-off step by step (0.6.4): 7 screens, one at a
//    time, with what is happening and a button to go on (accept: PWR, the one button's double
//    click; 0.6.12: its click, a series of clicks one step only); up (VOL- / ▲) or the one
//    button's double click (0.6.12) goes to the step before; the third breathes 3 times with the rhythm chosen;
//    10 min untouched, the flight's menu, with «Seguir despegue» first (0.6.5b: from that step, until
//    the landing starts). The last one accepted: the
//    congratulation (0.6.5): happy face, «¡Ya estás volando! Lo has hecho genial», a soft beep,
//    kCelebrateSeconds (any key closes it), then the flight's menu.
// 3. During the flight («✈ Faltan 1 h 20», with its progress; «≈» when resumed without a clock):
//    Respirar, Turbulencia, Anclarme, Aterrizaje, +10 min, -10 min, Salir del modo viaje. The guided breathing
//    (kBreathSeconds, the rhythm chosen) closes with accept or back; «Turbulencia» (three short
//    screens, then the breathing Tranquila 4·6): accept goes on, back closes. «Anclarme» (0.6.4) counts down: «Mira 5 cosas a tu
//    alrededor» with a big 5, each PWR (the one button: a click) one found, one less; at 0 «Toca 4 cosas» from
//    4, then 3 sounds, 2 smells, 1 taste, then «Bien hecho. Sigues aquí»; back leaves at any moment.
// 4. Arrival, step by step (0.6.4): 8 screens like the take-off's. Never by themselves (0.6.5b):
//    kLandingGuideSeconds before the end of the countdown a soft beep and «¿Empezamos el
//    aterrizaje?» Empezar / Más tarde (again kLandingAskAgainSeconds later), over the take-off's
//    steps too; or «Aterrizaje» in the menu (just above «+10 min»; «Seguir aterrizaje» when left half
//    way). The countdown at 0 with the landing never started: «En tierra».
//    The fifth breathes 3 times. Untouched, each step stays; with it on, at 0 nothing jumps (a delay
//    is possible): «Aterrizando». The last one («Ya estás en tierra. Lo has hecho muy bien») accepted:
//    its congratulation («¡Ya estás en tierra! Lo has conseguido»), then the menu «✈ En tierra»:
//    Salir del modo viaje. They replace 0.6.3's take-off screen and arrival
//    notices by times.
// «Salir del modo viaje» asks «¿Salir del modo viaje?» Sí, salir / No («No» chosen). Back never
// leaves the travel mode: it only closes what is open (and «¿Activar?»). A 3 s press of the main button
// asks «¿Salir del modo viaje?» («No» chosen) over any screen, never leaves at once (0.6.5). Leaving: the Wi-Fi comes back, retrying in the
// background with «Sin WiFi» in the top bar (away from home there is no known network: the robot
// works without it). One restart at most: when a saved network was seen and there is still no
// connection 2 min later. After a start-up in travel mode the robot restarts to connect.
// On latiddo-waveshare-154 the power button's long press does not power off in travel mode, and its
// 3 clicks (Wi-Fi setup) do nothing there.
// Saved in NVS (namespace "latiddo_flight"): a restart during the trip comes back in travel mode,
// with no Wi-Fi (the board's StartNetwork asks OfflineBoot()). The countdown goes on from the
// take-off time when the clock survived (a restart keeps it: exact), else from what was left at the
// last checkpoint (every minute; the time off is lost): then «≈ Faltan ...» until the travel mode
// ends, and +10 / -10 correct it.
namespace latiddo_flight {

using latiddo_flight_rules::Rhythm;

enum class Phase { kOff, kReady, kFlying, kLanded };

constexpr int kWifiOffDelayMs = 2500;  // the portal's answer first
constexpr int kExtraShowMs = 2000;     // "+10 min"
constexpr int kCheckpointSeconds = 60;
constexpr int kDefaultTicketMinutes = 120;  // the 5 clicks without a duration ever saved
constexpr int kAskSeconds = 30;             // «¿Activar?» untouched this long: cancelled

// Once, from the board constructor (NVS is ready): the saved trip, if any
void Init();
// The board's StartNetwork: true = a travel mode was saved, the network stays off (this module
// takes the device to standby without it)
bool OfflineBoot();

struct View {
    Phase phase = Phase::kOff;
    int duration_s = 0;                 // the countdown from the take-off
    int64_t left_s = 0;                 // flying: seconds to its end
    int progress = 0;                   // flying: 0..1000 of it done
    bool extra = false;                 // a change of duration just now (for a moment): extra_text
    std::string extra_text;             // "+10 min", "-10 min"
    bool approx = false;                // resumed from the last checkpoint: «≈ Faltan ...»
    bool asking = false;                // «¿Modo viaje?» (the 5 clicks), phase still kOff
    int ticket_min = 0;                 // the flight's duration (the ticket's), before the take-off
    bool breathing = false;
    Rhythm rhythm = Rhythm::k46;        // of this breathing (Tranquila 4·6 after «Turbulencia»)
    int64_t breath_ms = 0;              // since the breathing started
    int anchor = -1;                    // «Anclarme»: -1 off, 0..4 its steps, 5 the end
    int anchor_left = 0;                // things still to find in this step: the big number
    int turbulence = -1;                // «Turbulencia»: -1 off, 0..2 its screens
    int breath_total_s = latiddo_flight_rules::kBreathSeconds;  // this breathing's length
    bool breath_step = false;           // the breaths of a step (its bar: «Seguir»)
    bool celebrate = false;             // the take-off / the landing ended: its congratulation (0.6.5)
    latiddo_flight_rules::Guide celebrate_kind = latiddo_flight_rules::Guide::kTakeoff;
    // The take-off / the landing step by step (0.6.4): its step (its breaths: `breathing`)
    bool guide = false;
    latiddo_flight_rules::Guide guide_kind = latiddo_flight_rules::Guide::kTakeoff;
    int guide_step = -1;
    std::string countdown;              // «Faltan 2 h 05», «Aterrizando» (at the top of its steps)
    // The menu (when no screen of its own is on): its state line, its boxes and the one chosen
    bool menu = false;
    latiddo_flight_rules::Menu menu_kind = latiddo_flight_rules::Menu::kReady;
    std::string status;
    std::vector<std::string> items;
    latiddo_menu::Nav nav;
};
View GetView();                         // any task
bool Active();                          // any phase but kOff (any task)
// Breathing, «Anclarme», «Turbulencia», the take-off screen, a notice or the landing on screen:
// other notices (habits) wait
bool Busy();
Rhythm GetRhythm();                     // the last one chosen (portal default)

// The travel mode on, phase kReady (application task; «Activar»). minutes: the ticket's duration.
ToolResult Prepare(int minutes, Rhythm rhythm);
// The portal: the breathing's rhythm (saved; the next breathing uses it)
void SetRhythm(Rhythm rhythm);

// Buttons (any task)
bool InGuide();                         // the take-off / the landing step by step on screen (0.6.12)
bool TakesKeys();                       // the travel mode or «¿Activar?» is on: the keys are the menu's
// A key of the menu (or of the screen on: breathing, «Anclarme»...). True: used up (any phase of
// the travel mode, and «¿Activar?»); false outside it.
bool HandleKey(latiddo_menu::Key key, latiddo_menu::Keys keys);
bool HandleFiveClicks();                // outside it: «¿Activar?» (true: the press is used up)
void HandleHold();                      // the 3 s press: «¿Salir del modo viaje?» (No chosen), never at once
// The main button held 1 s (0.6.5b): in the take-off / the landing «¿Salir del modo viaje?» at once;
// elsewhere back (HandleKey kBack); a screen of its own closed by it: that press's 3 s asks nothing
void HandleHoldBack(latiddo_menu::Keys keys);
// The board's network event callback, passed on unchanged: after leaving the travel mode it notes
// whether a saved network was seen (for its only restart, see kReconnectMs)
NetworkEventCallback WithFlight(NetworkEventCallback callback);

}  // namespace latiddo_flight

#endif  // LATIDDO_FLIGHT_H
