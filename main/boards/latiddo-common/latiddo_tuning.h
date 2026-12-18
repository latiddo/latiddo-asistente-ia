#ifndef LATIDDO_TUNING_H
#define LATIDDO_TUNING_H

// Ajustes → Pantalla y voz: how readily the wake word is heard, and the screen's brightness.
// - Sensitivity: kSteps steps from Baja (1) to Alta (kSteps), on the scale of the detector the assets
//   carry (latiddo_wake_rules.h, 0.6.32): «Latido» (MultiNet, CustomWakeWord; factory 0.07,
//   CONFIG_CUSTOM_WAKE_WORD_THRESHOLD=7) or «Hey Gigi» (WakeNet, AfeAudioEngine; factory = the
//   model's own). Each its own step: NVS "latiddo_tune"/"wake" and "wake_wn". Both are read before
//   the models start (Init, from the board constructor); a change applies at once to the one in use.
// - Brightness: upstream's backlight setting (NVS "display"/"brightness", 75 % when never set),
//   10-100 %, applied at once; the battery power save dims from it and comes back to it. On the
//   DIY (0.6.11) the portal offers three levels, kBrightHigh / kBrightMid / kBrightLow, done by
//   software (LatiddoDisplay::SetSoftDim): its display modules do not all follow the PWM.
// - Buttons (0.6.11, DIY only): 1 (BOOT alone, the one-button menus) or 3 (BOOT + VOL+ on GPIO 38
//   + VOL- on GPIO 39, the Waveshare's scheme). NVS "latiddo_tune"/"keys", 1 when never set; read
//   once at start-up (the menus' keys are fixed then): the portal restarts the robot to apply it.
// - Battery (0.6.11, Waveshare only): fitted (the default) or not. Without one the robot runs on
//   USB: no battery level, no battery modes, «Sin batería · por USB» (no «100 %, cargando», which
//   is what the charger reports with no battery). NVS "latiddo_tune"/"battery"; read at start-up,
//   the portal restarts the robot to apply it.
namespace latiddo_tuning {

constexpr int kSteps = 9;
constexpr int kFactory = 5;
constexpr int kMinBrightness = 10;
constexpr int kDefaultBrightness = 75;  // upstream's when never set
constexpr int kBrightHigh = 100;        // DIY levels (0.6.11): no black layer
constexpr int kBrightMid = 50;          // a 50 % black layer
constexpr int kBrightLow = 10;          // a 90 % black layer

float Threshold(int step);   // 1 .. kSteps, on the scale of the detector in use
const char* WakeWordLog();    // «Latido» / «Hey Gigi» / "wake word" (before the audio starts)

void Init();                  // from the board constructor
int Sensitivity();            // any task
void SetSensitivity(int step);
int Brightness();             // the saved one (any task)
void SetBrightness(int percent);

int Buttons();                // 1 or 3, as read at start-up (any task)
int SavedButtons();           // 1 or 3, as saved (applies at the next start-up)
void SaveButtons(int n);      // 1 or 3
bool HasBattery();            // as read at start-up (any task)
bool SavedHasBattery();
void SaveHasBattery(bool fitted);
void RestartSoon();           // esp_restart in 2.5 s (after the portal's answer)

}  // namespace latiddo_tuning

#endif  // LATIDDO_TUNING_H
