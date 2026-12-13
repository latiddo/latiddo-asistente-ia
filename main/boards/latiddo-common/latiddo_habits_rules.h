#ifndef LATIDDO_HABITS_RULES_H
#define LATIDDO_HABITS_RULES_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Habits of the Latiddo robot, the rules only: plain C++ (no ESP-IDF), unit-tested on the PC
// (tests/habits_test.cc). latiddo_habits keeps them in NVS, rings them and draws them.
//
// - Up to kMaxHabits habits, of three kinds: yes / no («Meditar»: done or not), an amount
//   («Beber agua · 8 vasos»: each mark adds 1, «3/8») and a duration («Leer · 20 min»: marking it
//   starts a countdown, done when it ends).
// - Their notices, on the days of the week chosen: at one time of the day; spread between two times
//   (an amount only, what repeats: as many notices as its goal, «8 vasos de 09:00 a 21:00» = one
//   every 1 h 30, 09:00 ... 19:30; one rings only while the amount is behind); or none. A notice
//   only rings while the habit's goal for today is not complete.
// - Today's progress per habit (the amount done, or done / not done). A habit is complete when its
//   goal is reached.
// - The streak: the number of days in a row on which every habit due that day was complete. A day
//   with no habit counts neither way. Today counts as soon as it is complete (and stops counting if
//   it is not any more). A day that passed incomplete, with the robot on or off, sets it back to 0.
// - «Hoy no» (0.6.2): a habit left out today. No more notices for it until tomorrow; for the streak
//   it is not done: the day cannot be complete, and the streak shown (Streak) is 0 at once. Marking
//   it done (or adding to it) takes the «hoy no» away again.
namespace latiddo_habits_rules {

constexpr int kMaxHabits = 8;
constexpr size_t kMaxName = 40;        // bytes of UTF-8
constexpr size_t kMaxUnit = 16;        // "vasos"
constexpr int kMaxAmount = 50;         // an amount's goal
constexpr int kMaxTimerMinutes = 240;  // a duration's goal
constexpr int kAllDays = 0x7F;         // bit 0 Monday ... bit 6 Sunday
constexpr int kMaxGapDays = 400;       // a longer gap (clock jump) is not walked day by day

enum class Kind { kCheck = 0, kAmount = 1, kTimer = 2 };
// The notices: one time, spread (an amount only), none. kEvery («cada X horas», 0.6.1) is only read
// from NVS and the portal: Validate turns it into kSpread (an amount) or kOnce at its first time.
enum class Remind { kOnce = 0, kEvery = 1, kSpread = 2, kNone = 3 };

struct Habit {
    int id = 0;                        // stable (the portal and today's progress use it)
    std::string name;
    int days = kAllDays;               // bit 0 Monday ... bit 6 Sunday
    Kind kind = Kind::kCheck;
    int goal = 1;                      // amount: how many (1..kMaxAmount); duration: minutes; yes / no: 1
    std::string unit;                  // amount: "vasos" (may be "")
    Remind remind = Remind::kOnce;
    int minute = 9 * 60;               // the notice; spread: the start
    int every_h = 0;                   // only from 0.6.1's «cada X horas» (0 once validated)
    int until = 21 * 60;               // spread: the end
    bool operator==(const Habit&) const = default;
};

struct State {
    int day = -1;                      // local day number (DayNumber) of `progress`; -1: none yet
    std::vector<std::pair<int, int>> progress;  // (id, amount done) on `day`; absent: 0
    int streak = 0;                    // complete days in a row, `day` included once `counted`
    bool counted = false;              // `day` is complete and already in `streak`
    std::vector<int> skipped;          // «hoy no» on `day`: the ids
    bool operator==(const State&) const = default;
};

// ---------------------------------------------------------------- days and times

// Days since 1970-01-01 of a calendar date (proleptic Gregorian), and back
int DayNumber(int year, int month, int mday);
void DateOf(int day, int* year, int* month, int* mday);
int Weekday(int day);                  // 0 Monday ... 6 Sunday
bool On(const Habit& h, int day);      // the habit is due on that day

// "21:05" <-> 1265; false when not a time
bool ParseTime(const std::string& text, int* minute);
std::string TimeText(int minute);
std::string DaysText(int days);        // "todos los días", "de lunes a viernes", "sábados y domingos", "lun, mié y vie"
// "todos los días", "laborables", "fin de semana", "lunes, miércoles y viernes", "lun mié vie": the
// mask; false when no day is found
bool ParseDays(const std::string& text, int* days);

// The notices of a day, in order
std::vector<int> Times(const Habit& h);
std::string ScheduleText(const Habit& h);  // "a las 21:00", "8 avisos de 09:00 a 21:00, uno cada
                                           // 1 h 30", "sin aviso"
std::string SpreadText(const Habit& h);    // spread: "1 h 30", "45 min", "2 h" (between two notices)
std::string GoalText(const Habit& h);      // "8 vasos", "20 min", "" (yes / no)

// ---------------------------------------------------------------- today and the streak

int Goal(const Habit& h);              // the amount that completes it: amount goal, else 1
int Amount(const State& s, int id);    // done today
bool IsDone(const Habit& h, const State& s);  // complete today
std::string ProgressText(const Habit& h, const State& s);  // "3/8", "" (not an amount)
bool Skipped(const State& s, int id);  // «hoy no» today
int SkippedCount(const std::vector<Habit>& habits, const State& s);  // among today's
int Streak(const State& s);            // the streak as shown: 0 with a «hoy no» today

std::vector<const Habit*> Today(const std::vector<Habit>& habits, int day);  // by first notice
int DueCount(const std::vector<Habit>& habits, int day);
int DoneCount(const std::vector<Habit>& habits, const State& s);  // complete among today's

// Moves the state to `today`: the day kept in it and the days in between (with something due
// and not complete) set the streak back to 0. Today starts with nothing done.
void Roll(const std::vector<Habit>& habits, int today, State* s);
// Today complete or not (after a mark, an edit or a deletion): the streak follows
void Recount(const std::vector<Habit>& habits, State* s);
// Adds `amount` today (an amount habit: clamped to 0..goal; yes / no and duration: > 0 done,
// < 0 not done). False when nothing changed.
bool Add(const std::vector<Habit>& habits, State* s, int id, int amount);
// Complete or not complete today. False when nothing changed.
bool Mark(const std::vector<Habit>& habits, State* s, int id, bool done);
// «Hoy no» on (only a habit due today and not complete) or off. False when nothing changed.
bool Skip(const std::vector<Habit>& habits, State* s, int id, bool on);
// A habit deleted (or changed): its progress out of today, or clamped to its new goal
void Forget(const std::vector<Habit>& habits, State* s, int id);

// The habits with a notice in (from_minute, to_minute] today and not complete, by time
std::vector<int> Due(const std::vector<Habit>& habits, const State& s, int from_minute, int to_minute);
// The next one still to do today from `minute` on (any time if none is later), nullptr if none
const Habit* NextPending(const std::vector<Habit>& habits, const State& s, int minute);

// «En 15 min» on a notice of `h` shown at `minute` (0.6.13): it comes back at the soonest of
// `minute` + `snooze_minutes`, the habit's next notice that would ring, and the end of its window
// (spread: `until`; one time: 23:59), never later:
// - kNext: not kept; the next notice (at *at) rings at its own time instead, as a normal one
// - kAt: back at *at, «pospuesto» (now + snooze, or the end of the window if that comes first)
// - kNone: the window is over: no more notices for it today
enum class Snooze { kNext, kAt, kNone };
Snooze SnoozeTo(const Habit& h, const State& s, int minute, int snooze_minutes, int* at);

// ---------------------------------------------------------------- checks and names

// The habit as it will be saved (name and unit cleaned, the goal and the times checked); false and
// a short Spanish reason when it cannot be
bool Validate(Habit* h, std::string* error);
// Trimmed, inner spaces collapsed; false (and a Spanish reason) when empty or too long
bool CleanName(const std::string& in, std::string* out, std::string* error);
// For comparing: lower case, no accents, only letters, digits and single spaces
std::string Normalize(const std::string& text);
// The habit the user means ("ya he hecho la meditación" -> "Meditar"): exact, then contained
// either way, then a word in common (stems of 5 letters). 0: none, -1: more than one fits.
int Match(const std::vector<Habit>& habits, const std::string& said);

// ---------------------------------------------------------------- by voice (self.habits.create)

// A time as the voice model may send it: "21:00", "9:30", "9", "21 h", "21h", "9.30"
bool ParseLooseTime(const std::string& text, int* minute);
// "de 9 a 21", "9-21", "09:00 - 21:00", "entre las 9 y las 21": both ends
bool ParseRange(const std::string& text, int* from, int* until);

struct VoiceArgs {
    std::string name, kind, unit, time, until, days, remind;
    int goal = 0;
};
// The habit the voice tool asked for. An amount (kind «cantidad», or a unit, or a goal over 1)
// spreads its notices between `time` and `until` unless remind says «a una hora» / «sin aviso»; a
// range inside `time` («de 9 a 21») is taken too. False and a Spanish sentence for the model
// (what to ask the user) when something is missing.
bool FromVoice(const VoiceArgs& a, Habit* h, std::string* ask);

// ---------------------------------------------------------------- texts

std::string StreakText(int streak);    // "1 día", "5 días"
// The answer to "¿qué hábitos me quedan hoy?"
std::string TodaySentence(const std::vector<Habit>& habits, const State& s, int minute);
// Under the ring of the info screen: "Te quedan 2", "Te queda 1", "¡Todo hecho!", "" nothing due
std::string LeftText(const std::vector<Habit>& habits, const State& s);

// ---------------------------------------------------------------- storage (NVS)
// {"n":next_id,"h":[[id,"name",days,minute,kind,goal,"unit",every_h,until,remind],...],"d":day,
//  "x":[[id,amount],...],"s":streak,"c":0|1,"k":[ids «hoy no»]}; the 0.6.0 format ([id,"name",days,minute] and
//  "x":[ids]) and the 0.6.1 one (no remind: every_h > 0 every, else once) are read too
std::string Serialize(const std::vector<Habit>& habits, const State& s, int next_id);
bool Deserialize(const std::string& json, std::vector<Habit>* habits, State* s, int* next_id);

}  // namespace latiddo_habits_rules

#endif  // LATIDDO_HABITS_RULES_H
