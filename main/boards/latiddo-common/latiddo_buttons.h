#ifndef LATIDDO_BUTTONS_H
#define LATIDDO_BUTTONS_H

// What the physical buttons of the Latiddo boards do, in one place: the boards' button callbacks
// and the web portal (latiddo_portal, POST /api/action) call these same functions.
// Any task (they only use thread-safe calls or hand the work to the application task).
//
// In the travel mode (and its «¿Activar?») every key goes to its menu of boxes (latiddo_flight,
// latiddo_menu), the same on every screen:
//   latiddo-waveshare-154: its three buttons on the top edge, VOL- left, PWR middle, VOL+ right
//                          (0.6.5, as the bar of the keys shows them): VOL- up, VOL+ down (at once,
//                          on the press), PWR accept (a click or a double click), PWR held 1 s back
//                          (in the take-off / the landing «¿Salir del modo viaje?», 0.6.5b);
//                          its 3, 4, 5 clicks do nothing
//   latiddo-proto:         a click down (from the last box to the first; 3, 4, 5 clicks that many),
//                          a double click accept, held 1 s back (VOL- / VOL+, if wired, up / down)
// The main button held 3 s asks «¿Salir del modo viaje?» (No chosen): never at once (0.6.5).
namespace latiddo_buttons {

constexpr int kVolumeStep = 10;
constexpr int kVolumeNoticeMs = 1500;  // "Volumen 60 %", then the clock again

// The main button's press down (the boards call it before the button component decides what
// the press is): activity (latiddo_activity::Notify, which wakes the dimmed screen at once), and
// whether this press found the screen dimmed (latiddo_power::Dimmed).
void MainPressDown(const char* who);

// The main button's single click: if its press found the screen dimmed, only that (the screen
// woke up); else dismiss a timer / reminder alert, else the travel mode's menu (accept / down),
// else mark the habit of a habit notice done, else on an info screen the next one, else accept the
// Focus question ("¿Descanso?" / "¿Otro bloque?"), else start or stop a conversation.
constexpr int kWakeClickMs = 2000;  // a click this long after a waking press down still only wakes
void MainClick();

// The main button's double press: the travel mode's menu: accept; else leave the Focus
// (latiddo_focus); else on an info screen back to the face, and on the face the info screens.
void DoubleClick();

// The main button held kBackHoldMs: back in the travel mode's menu (it closes what is open; it never
// leaves the travel mode); in the take-off / the landing «¿Salir del modo viaje?» (0.6.5b,
// latiddo_flight::HandleHoldBack); nothing outside it
constexpr int kBackHoldMs = 1000;
void MainHoldBack();
// The main button held kHoldMs: «¿Salir del modo viaje?» (latiddo_flight); otherwise nothing
constexpr int kHoldMs = 3000;
void MainHold();
// latiddo-waveshare-154's long press powers off, except in travel mode (the 3 s press would power
// it off at 1.5 s instead of leaving the travel mode)
bool PowerOffAllowed();

// The main button's 3 clicks: in the travel mode's menu, 3 boxes down on the one-button board
// (nothing on the Waveshare, never its Wi-Fi setup); on a habit's notice «Hoy no» (latiddo_habits;
// also when the notice went during the series: never the Wi-Fi setup then); false otherwise
// (latiddo-waveshare-154: then the Wi-Fi setup)
bool TripleClick();
// The main button's 4 clicks: in the travel mode's menu, 4 boxes down on the one-button board
void QuadClick();
// The main button's 5 clicks: «¿Activar?» the travel mode (in it: 5 boxes down on the one button)
void FiveClicks();

// PLUS (Vol+). In the travel mode's menu: down, at once on the press. Otherwise the volume, at once on
// the press (no wait for the end of a click series; a quick double press is two steps) and its long
// press the volume at 100 % (PlusMaxAllowed). On a habit's notice PLUS is «En 15 min» (no volume
// step, no 100 % on its long press).
void PlusPressDown();
bool PlusMaxAllowed();

// Vol-: in the travel mode's menu up, at once on the press (MinusPressDown; its click then does
// nothing). Otherwise its click: on a habit's notice «Hoy no» (latiddo_habits), else the volume down
// a step.
void MinusPressDown();
void MinusClick();

// "Callar": dismiss a timer / reminder alert; if there is none and the robot is speaking or
// listening, end that (as a click does then). False when there was nothing to quiet.
bool Quiet();

// Vol+ / Vol- (delta = +kVolumeStep / -kVolumeStep): new volume 0-100, "Volumen N %" on screen.
// Returns the new volume.
int Volume(int delta);
// The volume set to `value` (0-100), same notice. Returns it.
int SetVolume(int value);

// Silence mode on (for `minutes`, latiddo_silence default time when 0) or off, with its
// notice on screen ("Modo silencio: 60 min" / "Modo silencio quitado").
void Silence(bool on, int minutes = 0);

}  // namespace latiddo_buttons

#endif  // LATIDDO_BUTTONS_H
