#ifndef LATIDDO_ALARMS_H
#define LATIDDO_ALARMS_H

#include <functional>
#include <string>

// Alarms (0.6.27): recurring, unlike a reminder (once). The rules and every text: latiddo_alarm_rules.
// - Up to 8, by voice only: self.alarm.set («pon una alarma todos los días a las 7», «alarma de lunes a
//   viernes a las 6:30»; the same time again changes its days) and self.alarm.delete («quita la alarma de
//   las 7», «quita todas»). self.timer.list says them (Summary). In lnvs, namespace "alarms", key "list".
// - It rings at its minute, once a day, when Latiddo is idle (busy talking: up to 3 min later): the
//   screen «Alarma 07:00 / Clic: 5 min más · Doble: parar» and the reminders' beep every 3 s, louder
//   and louder (20 % to 100 % in a minute; the user's volume is set back after, never saved meanwhile).
//   Also in the silence and the travel modes (an alarm is for waking up) and on battery; not without
//   a clock.
// - A click (or VOL+): again in 5 min. A double press, a long press, three clicks or VOL-: stopped.
//   «Latiddo» (any conversation) stops it too; then «cinco minutos más» (self.alarm.snooze, within
//   3 min) sets it again in 5 min, and «para» needs nothing more. Untouched for 15 min it stops by
//   itself and leaves «Alarma de las 07:00 sin parar» on screen until a click.
// - The logic runs in the application task (the tools, a 1 s esp_timer that only schedules the tick);
//   the buttons only read a flag and schedule the work.
namespace latiddo_alarms {

void Init();  // once, from the board's InitializeTools(): the saved alarms, the tools, the tick

// For self.timer.list (application task): "" with none, else «Alarmas: 07:00 todos los días.»
std::string Summary();

// latiddo_power: keeps the screen on and the board awake while it rings
void SetWakeHandler(std::function<void()> handler);

// Ringing now (any task): the written chat with the AI waits (0.6.28)
bool Ringing();

// The buttons (any task); true when the alarm took the press
bool HandleClick();                 // ringing: +5 min; «sin parar» on screen: dismissed
bool HandleSnoozeKey();             // VOL+: +5 min
bool HandleStop(const char* how);   // double press, long press, three clicks, VOL-: stopped

}  // namespace latiddo_alarms

#endif  // LATIDDO_ALARMS_H
