#ifndef LATIDDO_ALARM_RULES_H
#define LATIDDO_ALARM_RULES_H

#include <cstdint>
#include <string>
#include <vector>

// The rules of the alarms (0.6.27), plain C++ (tests/alarm_test.cc); latiddo_alarms keeps them in lnvs,
// rings them and takes the buttons.
// - An alarm repeats: a time of the day and the days of the week (the habits' days:
//   latiddo_habits_rules::ParseDays / DaysText). Up to kMaxAlarms; one per time (the same time again
//   changes its days).
// - It rings at its minute (a Latiddo busy talking or with no clock yet: up to kLateMinutes later),
//   once a day. The crescendo: Volume(), from kStartVolume to kEndVolume in kRampSeconds, a beep every
//   kBeepEverySeconds; untouched for kRingMinutes, it stops by itself.
namespace latiddo_alarm_rules {

constexpr int kMaxAlarms = 8;
constexpr int kAllDays = 0x7F;            // bit 0 Monday ... bit 6 Sunday
constexpr int kSnoozeMinutes = 5;         // a click, VOL+
constexpr int kRingMinutes = 15;          // untouched: it stops by itself («sin parar»)
constexpr int kBeepEverySeconds = 3;
constexpr int kRampSeconds = 60;
constexpr int kStartVolume = 20;          // %
constexpr int kEndVolume = 100;
constexpr int kLateMinutes = 3;

struct Alarm {
    int minute = 0;        // of the day, local time
    int days = kAllDays;
    int rang_day = -1;     // RAM only: the day (latiddo_habits_rules::DayNumber) it last rang
};

// self.alarm.set: `time` «07:00» / «7:30» / «7», `days` «todos los días», «de lunes a viernes»,
// «sábados y domingos», «lunes y miércoles»... ("" every day). The same time again: its days change (the
// same days: true, «Ya tenías…»). False and why when it cannot be set.
bool Set(std::vector<Alarm>* alarms, const std::string& time, const std::string& days, std::string* answer);
// self.alarm.delete: «07:00», or «todas»
bool Delete(std::vector<Alarm>* alarms, const std::string& time, std::string* answer);
// For self.timer.list: "" with none; «Alarmas: 06:30 de lunes a viernes; 07:00 todos los días.»
std::string ListText(const std::vector<Alarm>& alarms);

// The alarm to ring on `day` at `minute` (index), or -1: due that weekday, from its minute to kLateMinutes
// later, and not rung that day yet
int Due(const std::vector<Alarm>& alarms, int day, int minute);
// The crescendo after `ringing_ms`
int Volume(int64_t ringing_ms);

// "420:127,390:31" (minute:days, by time)
std::string Serialize(const std::vector<Alarm>& alarms);
bool Deserialize(const std::string& text, std::vector<Alarm>* out);

// The screen
std::string RingTitle();                    // «Alarma»
std::string RingMessage(int minute);        // «07:00\nClic: 5 min más · Doble: parar»
std::string SnoozedText(int minute);        // «Alarma: otra vez a las 07:05»
std::string MissedMessage(int minute);      // «Alarma de las 07:00 sin parar»

}  // namespace latiddo_alarm_rules

#endif  // LATIDDO_ALARM_RULES_H
