#ifndef LATIDDO_REMINDERS_H
#define LATIDDO_REMINDERS_H

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "mcp_server.h"  // ToolResult

// Voice timers and reminders of the Latiddo boards.
// - Timers (MCP self.timer.start / list / cancel): durations, RAM only (lost on a restart).
// - Reminders (MCP self.reminder.add / list / update / delete): a date and time in Spanish local time,
//   kept in NVS (namespace "latiddo_rem", compact JSON, times in UTC). They need a valid clock
//   (SNTP or the server time); timers do not.
//
// Everything runs in the application task: the tool callbacks already do, and the single
// esp_timer only schedules Tick() there. No task of its own, no mutex (only HandleButton()
// may be called from another task).
// When something ends in idle (idle scenes and the sleepy face included): Alert with the text
// and the alarm sound. While talking, listening or connecting: a short notification first and
// the Alert once the device is back to idle.
// - Timer: surprised face, kAlertShowSeconds on screen.
// - Reminder: "aviso" face and "Recordatorio: <text>" kept on screen (no idle scenes over it)
//   until seen: wake word, button, or an answer in the conversation it started. The latest one
//   and "(+N)" when several wait. A beep every kRingEverySeconds, kReminderRings in all.
//   kReminderVoice (off): the first time, ask the server to say it.
namespace latiddo_reminders {

constexpr int kMaxTimers = 5;                // at the same time
constexpr int kMaxSeconds = 24 * 60 * 60;    // per timer
constexpr int kAlertShowSeconds = 10;        // then back to the standby screen

constexpr int kMaxReminders = 20;            // stored
constexpr int kReminderTextChars = 60;       // characters (not bytes); longer texts are cut
constexpr int kMaxReminderDays = 366;        // how far ahead
constexpr int kReminderRings = 3;            // alerts in all while nobody reacts
constexpr int kRingEverySeconds = 60;
constexpr int kMissedWindowSeconds = 3 * 60 * 60;  // on boot: older missed ones are dropped

// Voice the first time a reminder rings (idle and connected): ask the server to say it with
// Application::WakeWordInvoke("<recordatorio>Recuérdale al usuario: ...</recordatorio>").
// OFF: tested on the device (1634c6f), xiaozhi.me answers "Detect is only for wake words, do not
// send long texts" and says nothing. With false the code is never reached: beeps and text only.
constexpr bool kReminderVoice = false;

void RegisterTools();          // timers; call once from the board's InitializeTools()
void RegisterReminderTools();  // reminders; after RegisterTools()

// Optional: called (in the application task) right before the Alert, so a board with a
// power-save timer can leave its dimmed "sleepy" mode and restart its idle countdown. The
// backlight brightness is restored afterwards in any case.
void SetWakeHandler(std::function<void()> handler);

// From the board's button click (any task). True when an alert is on screen or a reminder is
// waiting on screen: it is dismissed / marked as seen, and the click must do nothing else.
bool HandleButton();

// Application task: a timer alert or a reminder is on screen (latiddo_focus waits for it to go
// before its own chime). Read only.
bool AlertShown();

// For the web portal (latiddo_portal). Application task only, like everything here.
// Read-only snapshots:
struct TimerInfo {
    uint32_t id = 0;
    uint32_t seconds = 0;      // requested duration
    uint32_t left = 0;         // seconds left (0 once it has ended)
    bool due = false;          // ended, its alert waits for the end of the conversation
    std::string label;
};
struct ReminderInfo {
    uint32_t id = 0;
    int64_t at = 0;            // UTC seconds
    std::string text;
};
std::vector<TimerInfo> Timers();        // running ones, in slot order
std::vector<ReminderInfo> Reminders();  // stored ones, sorted by time
std::vector<ReminderInfo> Ringing();    // ended and still on screen (not seen yet)
// The same code as self.reminder.add (at = "YYYY-MM-DD HH:MM", Spanish local time; or, with at "",
// in_minutes from now) and self.reminder.delete (by id): same checks, same messages, same NVS save.
// exact: the text is stored as it is (only spaces and length), without taking "recuérdame",
// "recordatorio" or a time off it (the chat's own "Recordatorio", Telegram).
ToolResult Add(const std::string& text, const std::string& at, bool exact = false, int in_minutes = 0);
ToolResult Delete(int id);

// ---- 0.6.25 (Telegram): one reminder at a time, and what happens to them.
// How a reminder stopped ringing
enum class Closed : uint8_t {
    kSeen,      // on Latiddo: button, wake word, an answer in its conversation (all of them at once)
    kTelegram,  // ✓ Hecho in Telegram (Dismiss)
    kSnoozed,   // ⏰ in Telegram (Snooze)
    kDeleted,   // deleted while ringing (voice, portal)
};
struct Event {
    enum class Kind : uint8_t {
        kRang,    // it started ringing at its time
        kMissed,  // it ended while Latiddo was off (rings now, "Tenías un recordatorio…")
        kClosed,  // it stopped ringing: `how`
    };
    Kind kind = Kind::kRang;
    uint32_t id = 0;
    int64_t at = 0;  // UTC seconds it was set for
    std::string text;
    Closed how = Closed::kSeen;
};
// Called in the application task for every event. It must not block (latiddo_telegram only queues them).
void SetListener(std::function<void(const Event&)> listener);
// The reminder `id` set for `at` (UTC seconds, compared by the minute) that is ringing: attended, only that
// one (the others stay on screen with their "(+N)"). False when it is not ringing (seen already, deleted,
// or Latiddo restarted since). Application task.
bool Dismiss(uint32_t id, int64_t at, Closed how);
// ⏰: the same text again in `minutes` (Add) and the ringing one attended (Closed::kSnoozed). *new_at: the
// new time. When it is not ringing (*gone) or cannot be added (20 stored...): an error, nothing changes.
ToolResult Snooze(uint32_t id, int64_t at, int minutes, int64_t* new_at, bool* gone);
// The same code as self.timer.start (seconds 1..kMaxSeconds) and self.timer.cancel (id 0: the
// last one started)
ToolResult StartTimer(int seconds, const std::string& label);
ToolResult CancelTimer(int id);

}  // namespace latiddo_reminders

#endif  // LATIDDO_REMINDERS_H
