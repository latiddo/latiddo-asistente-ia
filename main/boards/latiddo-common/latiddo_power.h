#ifndef LATIDDO_POWER_H
#define LATIDDO_POWER_H

#include <string>

// Battery power save of the Latiddo boards, the same on every board that can run on a battery
// (latiddo-waveshare-154 always; latiddo-proto only with LATIDDO_BATTERY in its config.h).
// A board without a battery never calls Init(), and then everything here does nothing.
//
// Only while the board says it runs on its battery (SetOnBattery); on cable everything is as
// before (screen as it is, "Latido" always heard):
// - after kDimSeconds idle: the screen dimmed to kDimBrightness and the "sleepy" face, still: the
//   face animation stops and LVGL is stopped too (lvgl_port_stop), except a moment every minute
//   to draw the clock of the top bar;
// - "Latido" (wake word) only with the setting "Con batería, escuchar «Latido»" (portal, Ajustes
//   → Batería; on by default since 0.6.6, it was off until 0.6.5b; a robot where the user saved it
//   off keeps it off): without it the wake word detection is off in standby, and the
//   conversation starts with the button; back in standby it is switched off again. With the
//   microphone unused, upstream's AudioService powers the input codec down after 15 s (and the
//   button then takes longer to start listening);
// - Wi-Fi in upstream's power save in standby (WIFI_PS) and the speaker amplifier off after 15 s
//   of silence (upstream's AudioService), as before;
// - no light sleep: on the ESP32-S3, ESP-IDF isolates every GPIO in light sleep, and on
//   latiddo-waveshare-154 that releases the battery hold pin (the board powers off) and the
//   backlight pin. CONFIG_PM_ENABLE stays off on both boards;
// - a click of the main button on the dimmed screen only wakes it (latiddo_buttons);
// - it NEVER powers off by itself (a reminder must not be lost): no shutdown step, so a shutdown
//   time saved from the web config does nothing. Power off is the board's own business (button);
// - never dimmed during the Focus (latiddo_focus wake handler, every second while it is on);
// - a timer or reminder that ends wakes it up (latiddo_reminders wake handler);
// - back in standby after a conversation (closed by the user, by a timeout or by itself after an
//   order): normal face and brightness, and the idle count starts again from there
//   (LatiddoDisplay calls WakeUp()).
// The idle count, the dimming and the sleep-time settings of the web config are upstream's
// PowerSaveTimer (main/boards/common/power_save_timer.*), with no CPU frequency change of its own.
//
// Battery level (Report, from the board's GetBatteryLevel, about every second; the percentage
// itself comes from latiddo_battery_level): kept for the top bar number (LatiddoDisplay), the
// chat and the web portal, and
// - cable in / out: "Cargando 78 %" / "Batería 78 %" in the top bar for kSourceNoticeMs;
// - low battery (latiddo_battery_level::LowAlerts): "Batería baja" at 15 %, "Conéctame al
//   cargador" at 5 %, once each per discharge (again only after charging over 20 %), never on
//   cable; one soft beep, except in silence mode or during a conversation
//   (its notice is on screen; at night too since 0.6.2);
// - the battery log: one entry every 5 min (latiddo_battery_log) in the "batlog" flash area,
//   the last 24 h for the portal (BatteryLogJson);
// - the voltage and the level in the console log every minute.
// The voice gets the level from upstream's self.get_device_status ("battery": level, charging),
// which asks the board's GetBatteryLevel too: no tool of our own for it.
namespace latiddo_power {

constexpr int kDimSeconds = 60;    // idle time before dimming (the web config may change it)
constexpr int kDimBrightness = 5;  // backlight while dimmed (% of PWM; the eye sees it as about
                                   // a fifth of full: the clock can still be read in a room)

constexpr int kLowLevel = 15;          // "Batería baja" and a soft beep
constexpr int kEmptyLevel = 5;         // "Conéctame al cargador"
constexpr int kNumberBelow = 20;       // top bar: the number next to the icon below this level
constexpr int kSourceNoticeMs = 3000;  // "Cargando 78 %" / "Batería 78 %"
constexpr int kWarningMs = 10000;      // the low battery warnings
constexpr int kStillAfterMs = 1500;    // dimmed: the face stops after this (the dimming is done)

// Once, from the board constructor (the display and the backlight are only used later, from the
// timer). on_battery: the board's power source at boot.
void Init(bool on_battery);

// The board's power source changed (e.g. from GetBatteryLevel): true = battery, false = cable or
// charging. Any task.
void SetOnBattery(bool on_battery);

bool Present();  // Init() was called: a board that can run on a battery
bool OnBattery();
// The Wi-Fi power save level last asked of the board (0.6.14, its SetPowerSaveLevel): when the
// source changes, SetOnBattery asks it again, so the board sets LOW_POWER on battery and no power
// save on cable (latiddo_wifi_rules)
void NoteWifiAsked(int level);
// A request of the portal (0.6.14; any task): no Wi-Fi power save until 2 min after the last one,
// also on battery (latiddo_wifi_rules::PortalWindow). Nothing on a board without a battery.
void PortalRequest();
bool PortalAwake();

// The board's battery, from its GetBatteryLevel (any task): level 1-100, charging, on battery
// (false: on cable) and the voltage behind the level (mV, -1 unknown); full: on cable with the
// charge finished (latiddo_battery_level::Source). Also does SetOnBattery(on_battery). Boards
// that do not measure a battery never call it.
void Report(int level, bool charging, bool on_battery, int millivolts, bool full = false);

struct Battery {
    bool known = false;  // the board measures its battery (Report was called)
    int level = 0;
    bool charging = false;
    bool on_battery = false;
    bool full = false;   // on cable, charged
    int millivolts = -1; // the last 1 s reading behind the level (0.6.9), -1 unknown
    bool absent = false; // 0.6.11: the board has none (portal «Batería: No»): USB only, not known
};
Battery GetBattery();  // any task

// 0.6.11 (Waveshare, «Batería: No» in the portal): the robot runs on USB with no battery. Instead of
// Init: no power save, no battery level or notices, «Sin batería · por USB». From the constructor.
void InitNoBattery();

// The voltage during a spoken answer (0.6.9, latiddo_answer): the board gives a fast reading
// (SetFastMillivolts: a single ADC read or two, no averaging); SagStart reads it every kSagMs on
// battery and SagStop returns the lowest (-1 none). False / nothing when the board has no fast
// reading or no battery. 0.6.13: on any source (cable or battery), and SagStart notes
// in the diary the lowest fast reading at rest (the robot idle, about once a second) since the
// last answer (battery_rest_min_mv): the dip of an answer against the rest, on cable and on
// battery, to see later whether it tells the cable apart.
constexpr int kSagMs = 20;
void SetFastMillivolts(int (*read)());
bool SagStart();
int SagStop();

// Ajustes → Pantalla y voz «Escucharte siempre mientras habla» (0.6.13; 0.6.10-0.6.12 «Con batería,
// escucharte mientras habla»; NVS "talk_batt" and the portal's "talk_over_battery" keep their names).
// Only boards that can listen while they talk (CONFIG_USE_DEVICE_AEC: the Waveshare). Off (the
// default): never listening while it talks, on cable or on battery (Application::
// GetDefaultListeningMode: auto stop): its own voice can never cut its answer, the echo canceller
// is not enough even on cable (0.6.13 test); «Latido» or the button stop it. On: always realtime,
// any speech cuts it (its own voice too, now and then). The Waveshare's VOL- twice in standby
// changes it too (as upstream's VOL- twice switched the echo canceller).
bool TalkOver();
void SetTalkOver(bool on);

// "Me queda un 78 %", "Estoy cargando, voy por el 78 %", "No puedo saber mi batería"
std::string BatterySentence();

// "Con batería, escuchar «Latido»" (NVS "latiddo_power"/"listen_batt", off by default). Any task.
bool ListenOnBattery();
void SetListenOnBattery(bool on);

// The dimmed face must not move (LatiddoDisplay pauses the face GIF and plays no scene). Any task.
bool FaceStill();

// The screen is dimmed now (the power save's sleep mode). Any task.
bool Dimmed();

// The battery log of the last 24 h and what the portal shows under its chart, as JSON:
// {"interval":300,"entries":[[time,pct,mv,flags],...],"crossed_15":t|null,"crossed_5":t|null,
//  "last_off":t|null,"back_on":t|null,"off_reason":"power_on"|"restart"|"fault"|"brownout"|
//  "other"|null}. Flags: 1 charging, 2 talking, 4 on battery, 8 dimmed; bits 4-6 (0x70): the first
//  entry after start-up, with why it started (1 power on, 2 restart, 3 fault, 4 brownout, 5 other).
//  "Último apagado" is the latest start-up mark (however short the time off) or gap over 11 min.
std::string BatteryLogJson();

// Activity: restart the idle count and leave the dimmed screen / "sleepy" face. Any task; does
// nothing without Init() or on cable.
void WakeUp();

}  // namespace latiddo_power

#endif  // LATIDDO_POWER_H
