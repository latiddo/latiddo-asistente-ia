#include "latiddo_habits.h"

#include <algorithm>
#include <ctime>
#include <deque>
#include <mutex>

#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_power.h"
#include "settings.h"

#define TAG "LatiddoHabits"

namespace latiddo_habits {

namespace rules = latiddo_habits_rules;

namespace {

constexpr const char* kNvs = "latiddo_hab";
constexpr const char* kKey = "data";
constexpr int64_t kContinuousS = 5 * 60;  // two checks closer than this: no minute was missed

std::mutex mu;  // everything below
std::vector<Habit> habits;
rules::State state;
int next_id = 1;
bool loaded = false;
esp_timer_handle_t timer = nullptr;

// The last check of the clock (Check)
int64_t last_check_utc = 0;
int last_check_day = -1;
int last_check_minute = -1;

// Notices waiting for the screen (or for their «En 15 min»), and the one on screen
struct Waiting {
    int id;
    int64_t since_utc;               // when it became due (dropped kMaxWaitMinutes later)
    int64_t not_before_utc;          // «En 15 min»: not before then
    bool woke = false;               // it woke the dimmed screen already (once)
};
std::deque<Waiting> waiting;
bool alert_on = false;
int alert_id = 0;
int64_t alert_not_before = 0;        // the notice on screen came back after «En 15 min» (its time)
esp_timer_handle_t snooze_timer = nullptr;  // one-shot: the second an «En 15 min» comes back
uint32_t alert_since_ms = 0;
uint32_t alert_gone_ms = 0;          // when a notice last went (three clicks begun on it)
// A celebration on screen
uint32_t celebrate_until_ms = 0;     // 0: none
std::string celebrate_name;
std::string celebrate_headline;
bool celebrate_all = false;
int celebrate_streak = 0;
bool day_pending = false;            // the day became complete (portal, voice, a countdown): its celebration
int day_pending_day = -1;
// A duration's countdown (RAM only)
int timer_id = 0;
int64_t timer_end_us = 0;
int timer_total_s = 0;
uint32_t seq = 0;

uint32_t NowMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

struct Now {
    bool valid = false;
    int day = -1;
    int minute = 0;
    int64_t utc = 0;
};

Now LocalNow() {
    Now n;
    if (!latiddo_clock::IsValid()) {
        return n;
    }
    const time_t t = time(nullptr);
    struct tm l = {};
    localtime_r(&t, &l);
    n.valid = true;
    n.day = rules::DayNumber(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
    n.minute = l.tm_hour * 60 + l.tm_min;
    n.utc = static_cast<int64_t>(t);
    return n;
}

const Habit* Find(int id) {  // mu held
    for (const auto& h : habits) {
        if (h.id == id) {
            return &h;
        }
    }
    return nullptr;
}

void Load() {  // mu held
    if (loaded) {
        return;
    }
    loaded = true;
    Settings settings(kNvs, false);
    const std::string json = settings.GetString(kKey, "");
    if (json.empty()) {
        return;
    }
    if (!rules::Deserialize(json, &habits, &state, &next_id)) {
        ESP_LOGW(TAG, "Saved habits not readable: starting empty");
        habits.clear();
        state = rules::State();
        next_id = 1;
        return;
    }
    ESP_LOGI(TAG, "%u habits from NVS, streak %d", static_cast<unsigned>(habits.size()), state.streak);
}

std::string Serialized() {  // mu held
    return rules::Serialize(habits, state, next_id);
}

void Store(const std::string& json) {  // mu NOT held
    Settings settings(kNvs, true);
    settings.SetString(kKey, json);
}

// The state moved to today (mu held); true when it changed (to be stored)
bool RollLocked(const Now& now) {
    if (!now.valid || state.day == now.day) {
        return false;
    }
    const int before = state.streak;
    rules::Roll(habits, now.day, &state);
    // 0.6.13: yesterday's notices (waiting, or snoozed) do not ring today
    if (!waiting.empty()) {
        ESP_LOGI(TAG, "New day: %d waiting notice(s) dropped", static_cast<int>(waiting.size()));
        waiting.clear();
    }
    ESP_LOGI(TAG, "New day: streak %d -> %d", before, state.streak);
    return true;
}

void Unqueue(int id) {  // mu held
    waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [id](const Waiting& w) { return w.id == id; }),
                  waiting.end());
    if (alert_on && alert_id == id) {
        alert_on = false;
        alert_gone_ms = NowMs();
    }
}

void Confirm(const std::string& text) {
    Board::GetInstance().GetDisplay()->ShowNotification(text, 2500);  // at the bottom, under the heart
}

// Application task, every kCheckEverySeconds: a new day, and the notices whose minute came
void Check() {
    const Now now = LocalNow();
    if (!now.valid) {
        return;
    }
    std::string json;
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        const bool rolled = RollLocked(now);
        int from = now.minute;  // nothing missed to ring (first check, or a jump of the clock)
        const bool continuous = last_check_utc > 0 && now.utc - last_check_utc >= 0 &&
                                now.utc - last_check_utc <= kContinuousS;
        if (continuous && last_check_day == now.day) {
            from = last_check_minute;
        } else if (continuous && last_check_day == now.day - 1) {
            from = -1;  // just after midnight: a habit at 00:00 too
        }
        for (int id : rules::Due(habits, state, from, now.minute)) {
            const Habit* h = Find(id);
            const char* name = h != nullptr ? h->name.c_str() : "?";
            const auto queued = std::find_if(waiting.begin(), waiting.end(), [id](const Waiting& w) { return w.id == id; });
            if (queued != waiting.end()) {
                // one notice of it at a time: a snoozed one gives way to this one (0.6.13); one still
                // waiting for the screen stays, and rings for both
                if (queued->not_before_utc != 0) {
                    ESP_LOGI(TAG, "Habit «%s»: notice (the snoozed one joins it)", name);
                    *queued = Waiting{id, now.utc, 0};
                } else {
                    ESP_LOGI(TAG, "Habit «%s»: notice joins the one waiting for the screen", name);
                }
            } else if (alert_on && alert_id == id) {
                ESP_LOGI(TAG, "Habit «%s»: notice, already on screen", name);
            } else if (timer_id != id) {
                ESP_LOGI(TAG, "Habit «%s»: notice", name);
                waiting.push_back({id, now.utc, 0});
            }
        }
        last_check_utc = now.utc;
        last_check_day = now.day;
        last_check_minute = now.minute;
        if (rolled) {
            json = Serialized();
        }
        // A notice whose time came, on battery with the screen dimmed: the display's tick does not
        // run then, so it is woken from here, at its time (once per notice)
        if (!alert_on && latiddo_power::Dimmed()) {
            for (auto& w : waiting) {
                if (!w.woke && (w.not_before_utc == 0 || now.utc >= w.not_before_utc)) {
                    w.woke = true;
                    wake = true;
                    break;
                }
            }
        }
        // the next «En 15 min» to come back: the one-shot timer at its second
        int64_t next = 0;
        for (const auto& w : waiting) {
            if (w.not_before_utc > now.utc && (next == 0 || w.not_before_utc < next)) {
                next = w.not_before_utc;
            }
        }
        if (snooze_timer != nullptr && next != 0) {
            esp_timer_stop(snooze_timer);
            esp_timer_start_once(snooze_timer, static_cast<uint64_t>(next - now.utc) * 1000000 + 200000);
        }
    }
    if (wake) {
        ESP_LOGI(TAG, "A habit notice wakes the dimmed screen");
        latiddo_activity::Notify("habit notice");
    }
    if (!json.empty()) {
        Store(json);
    }
}

std::string NamesOfToday() {  // mu held
    std::vector<std::string> names;
    for (const Habit* h : rules::Today(habits, state.day)) {
        names.push_back(h->name);
    }
    std::string s;
    for (size_t i = 0; i < names.size(); i++) {
        s += (i == 0 ? "" : i + 1 == names.size() ? " y " : ", ") + names[i];
    }
    return s;
}

// A change of today's progress (mu held): the answer, and the day's celebration when it became
// complete now (not for the robot's own click, whose celebration already says it)
std::string Changed(const Habit& h, bool was_counted, const char* how, bool* day_done) {
    const int due = rules::DueCount(habits, state.day);
    const int left = due - rules::DoneCount(habits, state);
    *day_done = !was_counted && state.counted;
    if (*day_done && std::string(how) != "click") {
        day_pending = true;
        day_pending_day = state.day;
    }
    if (!rules::IsDone(h, state)) {
        if (h.kind == Kind::kAmount) {
            return h.name + ": " + std::to_string(rules::Amount(state, h.id)) + " de " + std::to_string(rules::Goal(h)) + ".";
        }
        return h.name + " vuelve a estar pendiente.";
    }
    if (left == 0) {
        return "Hecho: " + h.name + ". ¡Todos los de hoy! Racha: " + rules::StreakText(rules::Streak(state)) + ".";
    }
    return "Hecho: " + h.name + ". Te " + (left == 1 ? std::string("queda 1") : "quedan " + std::to_string(left)) + " hoy.";
}

// Application task: a duration's countdown ended
void FinishTimer(int id) {
    (void)AddAmount(id, 1, "countdown");
    std::lock_guard<std::mutex> lock(mu);
    const Habit* h = Find(id);
    if (h != nullptr && !day_pending) {
        celebrate_name = h->name;
        celebrate_headline = "¡Hecho!";
        celebrate_all = false;
        celebrate_streak = rules::Streak(state);
        celebrate_until_ms = NowMs() + kCelebrateMs;
        if (celebrate_until_ms == 0) {
            celebrate_until_ms = 1;
        }
        seq++;
    }
}

ToolResult TodayTool() {
    const Now now = LocalNow();
    if (!now.valid) {
        return std::unexpected(std::string("Latiddo todavía no tiene la hora: no sé qué día es."));
    }
    std::string json, answer;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        if (RollLocked(now)) {
            json = Serialized();
        }
        answer = rules::TodaySentence(habits, state, now.minute);
    }
    if (!json.empty()) {
        Store(json);
    }
    return answer;
}

ToolResult DoneTool(const std::string& said, int amount) {
    int id = 0;
    std::string names;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(LocalNow());
        if (habits.empty()) {
            return std::unexpected(std::string(
                "El usuario no tiene hábitos. Ofrécele crear uno (self.habits.create)."));
        }
        id = rules::Match(habits, said);
        names = NamesOfToday();
    }
    if (id == 0) {
        return std::unexpected("No encuentro ese hábito. " +
                               (names.empty() ? std::string("Hoy no le toca ninguno.")
                                              : "Los de hoy son: " + names + ". Pregúntale cuál ha hecho."));
    }
    if (id < 0) {
        return std::unexpected("Hay varios hábitos parecidos (" + names +
                               "). Pregúntale al usuario cuál ha hecho y vuelve a llamar con su nombre exacto.");
    }
    return latiddo_conversation::Closing(AddAmount(id, amount > 0 ? amount : 1, "self.habits.done"));
}

ToolResult SkipTool(const std::string& said) {
    int id = 0;
    std::string names;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(LocalNow());
        if (habits.empty()) {
            return std::unexpected(std::string("El usuario no tiene hábitos."));
        }
        id = rules::Match(habits, said);
        names = NamesOfToday();
    }
    if (id == 0) {
        return std::unexpected("No encuentro ese hábito. " +
                               (names.empty() ? std::string("Hoy no le toca ninguno.")
                                              : "Los de hoy son: " + names + ". Pregúntale cuál."));
    }
    if (id < 0) {
        return std::unexpected("Hay varios hábitos parecidos (" + names +
                               "). Pregúntale al usuario cuál y vuelve a llamar con su nombre exacto.");
    }
    return latiddo_conversation::Closing(Skip(id, true, "self.habits.skip"));
}

ToolResult CreateTool(const PropertyList& p) {
    rules::VoiceArgs a;
    a.name = p["name"].value<std::string>();
    a.kind = p["kind"].value<std::string>();
    a.goal = p["goal"].value<int>();
    a.unit = p["unit"].value<std::string>();
    a.time = p["time"].value<std::string>();
    a.until = p["until"].value<std::string>();
    a.days = p["days"].value<std::string>();
    a.remind = p["remind"].value<std::string>();
    ESP_LOGI(TAG, "self.habits.create args: name=%s kind=%s goal=%d unit=%s time=%s until=%s days=%s remind=%s",
             a.name.c_str(), a.kind.c_str(), a.goal, a.unit.c_str(), a.time.c_str(), a.until.c_str(), a.days.c_str(),
             a.remind.c_str());
    Habit h;
    std::string ask;
    if (!rules::FromVoice(a, &h, &ask)) {
        return std::unexpected(ask);
    }
    return latiddo_conversation::Closing(Save(h));
}

}  // namespace

void Init() {
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
    }
    if (timer == nullptr) {
        esp_timer_create_args_t args = {};
        // esp_timer task: only hand the work over to the application task
        args.callback = [](void*) { Application::GetInstance().Schedule([]() { Check(); }); };
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "latiddo_habits";
        args.skip_unhandled_events = true;
        ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
        esp_timer_start_periodic(timer, static_cast<uint64_t>(kCheckEverySeconds) * 1000000);
    }
    if (snooze_timer == nullptr) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) { Application::GetInstance().Schedule([]() { Check(); }); };
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "latiddo_hab_snz";
        ESP_ERROR_CHECK(esp_timer_create(&args, &snooze_timer));
    }

    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.habits.create",
        "Crea un hábito: «beber agua, 8 vasos al día», «meditar a las 8», «leer 20 minutos a las 22». Si falta "
        "la hora del aviso, la cantidad o los minutos, PREGÚNTALO.\n"
        "- name: corto.\n"
        "- kind: «si_no», «cantidad» o «duracion» (minutos).\n"
        "- goal: la cantidad al día o los minutos; 0 en si_no. unit: «vasos», o vacío.\n"
        "- remind: vacío, «a una hora» o «sin aviso».\n"
        "- time, until: «HH:MM» (until solo en cantidad: reparte los avisos). «8 vasos de 9 a 21» = cantidad, "
        "goal 8, unit «vasos», time «09:00», until «21:00».\n"
        "- days: «todos los días» (si no lo dice), «laborables», «fin de semana» o «lunes y jueves».\n"
        "Di la frase que devuelve; si pide un dato, pregúntalo.",
        PropertyList({Property("name", kPropertyTypeString), Property("kind", kPropertyTypeString, std::string("")),
                      Property("goal", kPropertyTypeInteger, 0, 0, rules::kMaxTimerMinutes),
                      Property("unit", kPropertyTypeString, std::string("")),
                      Property("time", kPropertyTypeString, std::string("")),
                      Property("until", kPropertyTypeString, std::string("")),
                      Property("days", kPropertyTypeString, std::string("")),
                      Property("remind", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult { return CreateTool(properties); });
    mcp.AddTool(
        "self.habits.today",
        "Dice qué hábitos le quedan hoy al usuario (con su hora o su progreso, «3 de 8»), cuántos lleva hechos y "
        "su racha (días seguidos con todos los hábitos completos). Úsalo para «¿qué hábitos me quedan hoy?», "
        "«¿qué me falta hoy?», «¿cómo voy con mis hábitos?», «¿cuál es mi racha?». Devuelve una frase en "
        "español que termina con la racha («..., y llevas una racha de 2 días»): dísela al usuario corta y "
        "di SIEMPRE la racha, también cuando solo pregunte qué le queda.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult { return TodayTool(); });
    mcp.AddTool(
        "self.habits.done",
        "Apunta un hábito hecho hoy: «ya he meditado», «ya he bebido agua», «marca el gimnasio como hecho».\n"
        "- name: como lo dice («meditar», «agua»).\n"
        "- amount: en uno de cantidad, cuánto suma (1; «dos vasos» = 2).\n"
        "Di la frase que devuelve; si da error, pregunta cuál.",
        PropertyList({Property("name", kPropertyTypeString), Property("amount", kPropertyTypeInteger, 1, 1, rules::kMaxAmount)}),
        [](const PropertyList& properties) -> ToolResult {
            const std::string name = properties["name"].value<std::string>();
            const int amount = properties["amount"].value<int>();
            ESP_LOGI(TAG, "self.habits.done args: name=%s amount=%d", name.c_str(), amount);
            return DoneTool(name, amount);
        });
    mcp.AddTool(
        "self.habits.skip",
        "Deja un hábito para hoy: «hoy no voy a meditar», «hoy paso del gimnasio». No avisa hasta mañana y "
        "cuenta como no hecho (la racha vuelve a 0).\n"
        "- name: como lo dice.\n"
        "Di la frase que devuelve; si da error, pregunta cuál.",
        PropertyList({Property("name", kPropertyTypeString)}),
        [](const PropertyList& properties) -> ToolResult {
            const std::string name = properties["name"].value<std::string>();
            ESP_LOGI(TAG, "self.habits.skip args: name=%s", name.c_str());
            return SkipTool(name);
        });
}

Snapshot Get() {
    const Now now = LocalNow();
    Snapshot s;
    std::string json;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        if (RollLocked(now)) {
            json = Serialized();
        }
        s.clock = now.valid;
        s.habits = habits;
        if (now.valid) {
            for (const Habit* h : rules::Today(habits, state.day)) {
                s.today.push_back(h->id);
            }
            s.amounts = state.progress;
            s.skipped = state.skipped;
        }
        s.streak = rules::Streak(state);
        s.counted = state.counted;
        if (timer_id != 0) {
            s.timer_id = timer_id;
            const int64_t left = (timer_end_us - esp_timer_get_time()) / 1000000;
            s.timer_left_s = left > 0 ? static_cast<int>(left) : 0;
        }
    }
    if (!json.empty()) {
        Store(json);
    }
    return s;
}

ToolResult TodayAnswer() {
    return TodayTool();
}

ToolResult Save(const Habit& in) {
    Habit h = in;
    std::string error;
    if (!rules::Validate(&h, &error)) {
        return std::unexpected(error);
    }
    std::string json, answer;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(LocalNow());
        for (const auto& other : habits) {
            if (other.id != h.id && rules::Normalize(other.name) == rules::Normalize(h.name)) {
                return std::unexpected("Ya hay un hábito «" + other.name + "»");
            }
        }
        if (h.id == 0) {
            if (static_cast<int>(habits.size()) >= kMaxHabits) {
                return std::unexpected("Ya tienes " + std::to_string(kMaxHabits) + " hábitos: borra uno para añadir otro");
            }
            h.id = next_id++;
            habits.push_back(h);
        } else {
            auto it = std::find_if(habits.begin(), habits.end(), [&h](const Habit& x) { return x.id == h.id; });
            if (it == habits.end()) {
                return std::unexpected(std::string("Ese hábito ya no existe"));
            }
            *it = h;
        }
        Unqueue(h.id);  // a new time rings at the new time
        rules::Forget(habits, &state, h.id);  // its progress clamped to a new goal; the streak follows
        const std::string goal = rules::GoalText(h);
        ESP_LOGI(TAG, "Habit %d saved: «%s», kind %d, goal %d %s, %s, days 0x%02x", h.id, h.name.c_str(),
                 static_cast<int>(h.kind), h.goal, h.unit.c_str(), rules::ScheduleText(h).c_str(), h.days);
        answer = "Hábito guardado: " + h.name + (goal.empty() ? "" : " (" + goal + ")") + ", " +
                 rules::DaysText(h.days) + ", " + rules::ScheduleText(h) + ".";
        json = Serialized();
    }
    Store(json);
    return answer;
}

ToolResult Delete(int id) {
    std::string json, name;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        auto it = std::find_if(habits.begin(), habits.end(), [id](const Habit& h) { return h.id == id; });
        if (it == habits.end()) {
            return std::unexpected(std::string("Ese hábito ya no existe"));
        }
        name = it->name;
        habits.erase(it);
        Unqueue(id);
        if (timer_id == id) {
            timer_id = 0;
        }
        rules::Forget(habits, &state, id);
        json = Serialized();
    }
    ESP_LOGI(TAG, "Habit %d deleted: «%s»", id, name.c_str());
    Store(json);
    return "Hábito borrado: " + name + ".";
}

ToolResult SetDone(int id, bool done, const char* how) {
    const Now now = LocalNow();
    if (!now.valid) {
        return std::unexpected(std::string("Latiddo todavía no tiene la hora: no sé qué día es."));
    }
    std::string json, answer;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(now);
        const Habit* h = Find(id);
        if (h == nullptr) {
            return std::unexpected(std::string("Ese hábito ya no existe"));
        }
        if (!rules::On(*h, state.day)) {
            return "«" + h->name + "» no toca hoy (" + rules::DaysText(h->days) + ").";
        }
        const bool was = state.counted;
        const bool changed = rules::Mark(habits, &state, id, done);
        if (done) {
            Unqueue(id);
        }
        if (timer_id == id) {
            timer_id = 0;
        }
        bool day_done = false;
        answer = Changed(*h, was, how, &day_done);
        ESP_LOGI(TAG, "Habit «%s» %s (%s)%s; streak %d", h->name.c_str(), done ? "done" : "not done", how,
                 changed ? "" : ", already so", state.streak);
        if (changed) {
            json = Serialized();
        }
    }
    if (!json.empty()) {
        Store(json);
    }
    return answer;
}

ToolResult AddAmount(int id, int amount, const char* how) {
    const Now now = LocalNow();
    if (!now.valid) {
        return std::unexpected(std::string("Latiddo todavía no tiene la hora: no sé qué día es."));
    }
    std::string json, answer;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(now);
        const Habit* h = Find(id);
        if (h == nullptr) {
            return std::unexpected(std::string("Ese hábito ya no existe"));
        }
        if (!rules::On(*h, state.day)) {
            return "«" + h->name + "» no toca hoy (" + rules::DaysText(h->days) + ").";
        }
        const bool was = state.counted;
        const bool changed = rules::Add(habits, &state, id, amount);
        if (rules::IsDone(*h, state)) {
            Unqueue(id);
        }
        if (timer_id == id && amount < 0) {
            timer_id = 0;
        }
        bool day_done = false;
        answer = Changed(*h, was, how, &day_done);
        ESP_LOGI(TAG, "Habit «%s» %+d (%s): %d of %d%s; streak %d", h->name.c_str(), amount, how,
                 rules::Amount(state, id), rules::Goal(*h), changed ? "" : ", unchanged", state.streak);
        if (changed) {
            json = Serialized();
        }
    }
    if (!json.empty()) {
        Store(json);
    }
    return answer;
}

ToolResult Skip(int id, bool on, const char* how) {
    const Now now = LocalNow();
    if (!now.valid) {
        return std::unexpected(std::string("Latiddo todavía no tiene la hora: no sé qué día es."));
    }
    std::string json, answer;
    {
        std::lock_guard<std::mutex> lock(mu);
        Load();
        RollLocked(now);
        const Habit* h = Find(id);
        if (h == nullptr) {
            return std::unexpected(std::string("Ese hábito ya no existe"));
        }
        if (!rules::On(*h, state.day)) {
            return "«" + h->name + "» no toca hoy (" + rules::DaysText(h->days) + ").";
        }
        if (on && rules::IsDone(*h, state)) {
            return "«" + h->name + "» ya está hecho hoy.";
        }
        const bool changed = rules::Skip(habits, &state, id, on);
        if (on) {
            Unqueue(id);  // no more notices for it today
            if (timer_id == id) {
                timer_id = 0;
                seq++;
            }
        }
        ESP_LOGI(TAG, "Habit «%s»: %s (%s)%s; streak shown %d", h->name.c_str(), on ? "hoy no" : "hoy no taken away",
                 how, changed ? "" : ", already so", rules::Streak(state));
        answer = on ? "Vale, hoy no: " + h->name + ". Mañana te lo vuelvo a recordar. Hoy la racha vuelve a 0."
                    : h->name + " vuelve a estar pendiente hoy.";
        if (changed) {
            json = Serialized();
        }
    }
    if (!json.empty()) {
        Store(json);
    }
    return answer;
}

Alert DisplayTick(bool free, bool dimmed) {
    Alert a;
    const uint32_t now = NowMs();
    const int64_t now_us = esp_timer_get_time();
    const int64_t now_utc = static_cast<int64_t>(time(nullptr));
    std::lock_guard<std::mutex> lock(mu);
    // a duration's countdown that ended: done (in the application task) and its beep
    if (timer_id != 0 && now_us >= timer_end_us) {
        const int id = timer_id;
        timer_id = 0;
        ESP_LOGI(TAG, "Countdown of habit %d over: done", id);
        Application::GetInstance().Schedule([id]() { FinishTimer(id); });
        a.beep = true;
        a.wake = dimmed;
    }
    if (celebrate_until_ms != 0 && (static_cast<int32_t>(now - celebrate_until_ms) >= 0 || !free)) {
        celebrate_until_ms = 0;
    }
    if (day_pending && day_pending_day != state.day) {
        day_pending = false;  // a day that is over
    }
    if (alert_on) {
        if (!free) {
            // something more important took the screen: the notice waits again
            ESP_LOGI(TAG, "Habit notice put back: the screen is busy");
            waiting.push_front({alert_id, now_utc, alert_not_before, true});
            alert_on = false;
            alert_gone_ms = now;
        } else if (now - alert_since_ms >= static_cast<uint32_t>(kAlertSeconds) * 1000) {
            const Habit* h = Find(alert_id);
            ESP_LOGI(TAG, "Habit notice «%s» gone by itself: still pending", h != nullptr ? h->name.c_str() : "?");
            alert_on = false;
            alert_gone_ms = now;
        }
    }
    if (!alert_on && celebrate_until_ms == 0 && free) {
        if (day_pending) {
            if (dimmed) {
                a.wake = true;
            } else {
                day_pending = false;
                celebrate_name.clear();
                celebrate_headline.clear();
                celebrate_all = true;
                celebrate_streak = rules::Streak(state);
                celebrate_until_ms = now + kDayCelebrateMs;
                if (celebrate_until_ms == 0) {
                    celebrate_until_ms = 1;
                }
                seq++;
                ESP_LOGI(TAG, "The day complete: celebration, streak %d", state.streak);
            }
        }
    }
    if (!alert_on && celebrate_until_ms == 0 && free) {
        for (auto it = waiting.begin(); it != waiting.end();) {
            const Habit* h = Find(it->id);
            const bool stale = h == nullptr || rules::IsDone(*h, state) || !rules::On(*h, state.day) ||
                               it->id == timer_id ||
                               (it->not_before_utc == 0 && now_utc - it->since_utc > static_cast<int64_t>(kMaxWaitMinutes) * 60) ||
                               // a snoozed one waits for the screen as long as the others (0.6.13)
                               (it->not_before_utc != 0 && now_utc - it->not_before_utc > static_cast<int64_t>(kMaxWaitMinutes) * 60);
            if (stale) {
                it = waiting.erase(it);
                continue;
            }
            if (it->not_before_utc != 0 && now_utc < it->not_before_utc) {
                ++it;  // «En 15 min»: not yet
                continue;
            }
            if (dimmed) {
                a.wake = true;  // never under the dimmed screen: wake it, it shows on a next tick
                break;
            }
            alert_id = it->id;
            alert_not_before = it->not_before_utc;
            waiting.erase(it);
            alert_on = true;
            alert_since_ms = now;
            seq++;
            a.beep = true;
            break;
        }
    }
    a.seq = seq;
    if (!free) {
        return a;  // nothing of ours on screen (the countdown goes on)
    }
    if (alert_on) {
        const Habit* h = Find(alert_id);
        a.mode = Alert::Mode::kNotice;
        a.id = alert_id;
        if (h != nullptr) {
            a.name = h->name;
            a.kind = h->kind;
            a.progress = rules::ProgressText(*h, state);
            a.goal = rules::GoalText(*h);
            if (alert_not_before != 0) {
                // back after «En 15 min»: its new time, «pospuesto»
                const time_t at = static_cast<time_t>(alert_not_before);
                struct tm l = {};
                localtime_r(&at, &l);
                a.time = rules::TimeText(l.tm_hour * 60 + l.tm_min);
                a.snoozed = true;
            } else {
                // the notice's own time: the last one of its times that came
                int t = h->minute;
                for (int x : rules::Times(*h)) {
                    if (x <= last_check_minute) {
                        t = x;
                    }
                }
                a.time = rules::TimeText(t);
            }
        }
    } else if (celebrate_until_ms != 0) {
        a.mode = Alert::Mode::kCelebrate;
        a.name = celebrate_name;
        a.headline = celebrate_headline;
        a.all_done = celebrate_all;
        a.streak = celebrate_streak;
    } else if (timer_id != 0) {
        const Habit* h = Find(timer_id);
        a.mode = Alert::Mode::kTimer;
        a.id = timer_id;
        a.name = h != nullptr ? h->name : "";
        const int64_t left = (timer_end_us - now_us + 999999) / 1000000;
        a.left_s = left > 0 ? static_cast<int>(left) : 0;
        a.total_s = timer_total_s;
    }
    return a;
}

bool AlertShown() {
    std::lock_guard<std::mutex> lock(mu);
    return alert_on || celebrate_until_ms != 0;
}

Page GetPage() {
    const Now now = LocalNow();
    Page p;
    std::lock_guard<std::mutex> lock(mu);
    p.any = !habits.empty();
    p.clock = now.valid && state.day == now.day;
    p.streak = rules::Streak(state);
    if (!p.clock) {
        return p;
    }
    p.due = rules::DueCount(habits, state.day);
    p.done = rules::DoneCount(habits, state);
    p.left = rules::LeftText(habits, state);
    for (const Habit* h : rules::Today(habits, state.day)) {
        Page::Row r;
        r.name = h->name;
        r.done = rules::IsDone(*h, state);
        r.skipped = !r.done && rules::Skipped(state, h->id);
        r.detail = r.skipped                          ? std::string("hoy no")
                 : h->kind == Kind::kAmount           ? rules::ProgressText(*h, state)
                 : h->kind == Kind::kTimer            ? rules::GoalText(*h)
                 : h->remind == rules::Remind::kOnce  ? rules::TimeText(h->minute)
                                                      : std::string("");
        p.rows.push_back(r);
    }
    return p;
}

bool Any() {
    std::lock_guard<std::mutex> lock(mu);
    return !habits.empty();
}

bool HandleButton() {
    int id = 0;
    int amount = 0;
    std::string confirm;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (celebrate_until_ms != 0 && !alert_on) {
            return true;  // a click during the celebration: nothing else
        }
        if (!alert_on) {
            return timer_id != 0;  // the countdown on screen: nothing (a double press stops it)
        }
        id = alert_id;
        alert_on = false;  // a second click is not taken twice
        alert_gone_ms = NowMs();
        const Habit* h = Find(id);
        if (h == nullptr) {
            return true;
        }
        if (h->kind == Kind::kTimer) {
            // its countdown starts; done by itself when it ends
            timer_id = id;
            timer_total_s = h->goal * 60;
            timer_end_us = esp_timer_get_time() + static_cast<int64_t>(timer_total_s) * 1000000;
            seq++;
            ESP_LOGI(TAG, "Habit «%s»: countdown of %d min", h->name.c_str(), h->goal);
            latiddo_activity::Notify("habit countdown");
            return true;
        }
        // complete now: the celebration at once (the mark itself runs in the application task);
        // a +1 that does not complete it: «+1 · 4/8» at the bottom, under the heart
        amount = 1;
        rules::State after = state;
        rules::Add(habits, &after, id, amount);
        if (rules::IsDone(*h, after)) {
            celebrate_name = h->name;
            celebrate_all = after.counted && !state.counted;
            celebrate_streak = rules::Streak(after);
            celebrate_headline = "¡Hecho!";
            celebrate_until_ms = NowMs() + (celebrate_all ? kDayCelebrateMs : kCelebrateMs);
            if (celebrate_until_ms == 0) {
                celebrate_until_ms = 1;
            }
        } else {
            confirm = "+1 · " + rules::ProgressText(*h, after);
        }
        seq++;
    }
    latiddo_activity::Notify("habit done");
    if (!confirm.empty()) {
        Confirm(confirm);
    }
    Application::GetInstance().Schedule([id, amount]() { (void)AddAmount(id, amount, "click"); });
    return true;
}

namespace {

// The notice on screen: «En 15 min» (mu held); "" no notice
std::string SnoozeLocked() {
    if (!alert_on) {
        return "";
    }
    const Habit* h = Find(alert_id);
    const char* name = h != nullptr ? h->name.c_str() : "?";
    const int64_t now_utc = static_cast<int64_t>(time(nullptr));
    alert_on = false;
    alert_gone_ms = NowMs();
    // 0.6.13: back at the soonest of +15 min, its next notice and the end of its window, never later
    struct tm l = {};
    const time_t t = static_cast<time_t>(now_utc);
    localtime_r(&t, &l);
    const int minute = l.tm_hour * 60 + l.tm_min;
    int at = minute + kSnoozeMinutes;
    const rules::Snooze how = h != nullptr ? rules::SnoozeTo(*h, state, minute, kSnoozeMinutes, &at) : rules::Snooze::kAt;
    if (how == rules::Snooze::kNone) {
        ESP_LOGI(TAG, "Habit «%s»: snoozed after the end of its notices: no more today", name);
        return "Hoy ya no hay más avisos";
    }
    if (how == rules::Snooze::kNext) {
        // nothing kept: its next notice rings at its own time
        ESP_LOGI(TAG, "Habit «%s»: snoozed into its next notice, at %s", name, rules::TimeText(at).c_str());
        return "Te lo recuerdo a las " + rules::TimeText(at);
    }
    // the start of minute `at` today (at - minute minutes from the start of this minute)
    const int64_t back_utc = now_utc - l.tm_sec + static_cast<int64_t>(at - minute) * 60;
    waiting.push_back({alert_id, now_utc, back_utc});
    if (snooze_timer != nullptr && back_utc > now_utc) {
        // the second it comes back: the check then (and the dimmed screen woken), not up to 10 s later
        esp_timer_stop(snooze_timer);
        esp_timer_start_once(snooze_timer, static_cast<uint64_t>(back_utc - now_utc) * 1000000 + 200000);
    }
    if (at - minute < kSnoozeMinutes) {
        ESP_LOGI(TAG, "Habit «%s»: again at %s, the end of its notices", name, rules::TimeText(at).c_str());
        return "Te lo recuerdo a las " + rules::TimeText(at);
    }
    ESP_LOGI(TAG, "Habit «%s»: again in %d min", name, kSnoozeMinutes);
    return "En " + std::to_string(kSnoozeMinutes) + " min te lo recuerdo";
}

// The notice on screen: «Hoy no»; false no notice
bool SkipNotice(const char* how) {
    int id = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (!alert_on) {
            return false;
        }
        id = alert_id;
        alert_on = false;
        alert_gone_ms = NowMs();
    }
    latiddo_activity::Notify("habit hoy no");
    Confirm("Vale, hoy no");
    Application::GetInstance().Schedule([id, how]() { (void)Skip(id, true, how); });
    return true;
}

}  // namespace

bool NoticeShown() {
    std::lock_guard<std::mutex> lock(mu);
    return alert_on;
}

bool HandleSnoozeKey() {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(mu);
        text = SnoozeLocked();
    }
    if (text.empty()) {
        return false;
    }
    Confirm(text);
    return true;
}

bool HandleSkipKey() {
    return SkipNotice("VOL-");
}

bool HandleTripleClick() {
    if (SkipNotice("three clicks")) {
        return true;
    }
    // the series began on a notice that went meanwhile (by itself, or the first click's own):
    // the three clicks are used up, never the Wi-Fi setup
    std::lock_guard<std::mutex> lock(mu);
    return alert_gone_ms != 0 && NowMs() - alert_gone_ms < 3000;
}

bool HandleDoubleClick() {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (alert_on) {
            text = SnoozeLocked();
        } else if (timer_id != 0) {
            const Habit* h = Find(timer_id);
            ESP_LOGI(TAG, "Habit «%s»: countdown stopped (not counted)", h != nullptr ? h->name.c_str() : "?");
            timer_id = 0;
            seq++;
            text = "Cuenta atrás parada";
        } else {
            return false;
        }
    }
    Confirm(text);
    return true;
}

}  // namespace latiddo_habits
