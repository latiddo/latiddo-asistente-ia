#include "latiddo_focus.h"

#include <atomic>
#include <ctime>
#include <mutex>
#include <string>
#include <utility>
#include <variant>

#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "assets/lang_config.h"
#include "backlight.h"
#include "board.h"
#include "latiddo_focus_rules.h"
#include "latiddo_activity.h"
#include "latiddo_conversation.h"
#include "latiddo_reminders.h"
#include "latiddo_server.h"
#include "latiddo_silence.h"
#include "mcp_server.h"

#define TAG "LatiddoFocus"

namespace latiddo_focus {

namespace {

constexpr int64_t kUsPerS = 1000000;
constexpr int64_t kSettleUs = kUsPerS;    // idle this long before the end of a phase is presented

// Only touched from the application task (see the header)
Phase phase = Phase::kOff;
int work_minutes = kDefaultWorkMinutes;
int break_minutes = kDefaultBreakMinutes;
int64_t phase_start_us = 0;
int64_t phase_end_us = 0;
bool shown = false;              // kWorkDone / kBreakDone: presented (chime, question on screen)
int64_t shown_us = 0;
int done_today = 0;              // blocks finished today
int today_key = -1;              // local date of done_today (-1: clock not set yet)
uint32_t done_seq = 0;           // +1 every time a block ends (bloque_hecho.gif plays once per value)
int64_t idle_since_us = 0;       // first tick that saw idle (0: not idle)
esp_timer_handle_t tick_timer = nullptr;
std::function<void()> wake_handler;

// 0.6.26: music during a block, the server's own (poner_musica_concentracion), only with the user's own
// server, only when asked for («focus con música»: self.focus.start music=true; «pon música» during the
// Focus: self.focus.continue what=«música»; «sin música» forgets it) and only for a block started by voice
// (self.focus.start, self.focus.continue to a block): the Focus without music by default. The AI does not
// chain a second tool call after a tool's result, so Latiddo asks for the music itself: the tool's
// answer closes the conversation as after any order (kPending), and once idle the tick sends kMusicOrder
// as a new turn (Application::WakeWordInvoke, as the reminders do; kAsked): one plain order, the AI
// calls poner_musica_concentracion and that conversation stays open while it plays. At the end of the
// block, or when the Focus is stopped by the button or the portal, it ends (abort + close). No music
// kMusicWaitUs after the order (a server without that function): that conversation closes. Not idle
// within kMusicPendingUs (the user goes on talking): no order.
enum class Music : uint8_t { kOff, kPending, kAsked, kPlaying };
Music music = Music::kOff;
bool music_wanted = false;  // this Focus asked for music: its blocks started by voice get it
int64_t music_asked_us = 0;  // kPending: the tool's answer; kAsked: the order sent
constexpr int64_t kMusicWaitUs = 20 * kUsPerS;
constexpr int64_t kMusicPendingUs = 60 * kUsPerS;
constexpr int64_t kMusicIdleUs = 1 * kUsPerS;  // idle this long after the answer before the order
constexpr const char* kMusicOrder = "Pon la música de concentración con el estilo de siempre, sin preguntar";
int64_t music_idle_since_us = 0;

// Published for the display (LVGL task) and the button (button task)
std::mutex view_mutex;
View view;
std::atomic<bool> active_flag{false};
std::atomic<bool> asking_flag{false};

int64_t NowUs() {
    return esp_timer_get_time();
}

bool Asking() {
    return shown && (phase == Phase::kWorkDone || phase == Phase::kBreakDone);
}

// Local date as a number, -1 while the clock is not set
int TodayKey() {
    time_t t = time(nullptr);
    struct tm local;
    localtime_r(&t, &local);
    if (local.tm_year < 2025 - 1900) {
        return -1;
    }
    return local.tm_year * 400 + local.tm_yday;
}

// "Bloque N" counts the blocks of today: back to 0 after midnight
void CheckDay() {
    const int key = TodayKey();
    if (key < 0) {
        return;
    }
    if (today_key >= 0 && key != today_key && done_today > 0) {
        ESP_LOGI(TAG, "New day: block count reset (%d yesterday)", done_today);
        done_today = 0;
    }
    today_key = key;
}

std::string Minutes(int m) {
    return std::to_string(m) + (m == 1 ? " minuto" : " minutos");
}

// "12 minutos y 30 segundos", "40 segundos"
std::string Left(int64_t us) {
    const int s = us <= 0 ? 0 : static_cast<int>((us + kUsPerS - 1) / kUsPerS);
    const int m = s / 60, r = s % 60;
    if (m == 0) {
        return std::to_string(r) + (r == 1 ? " segundo" : " segundos");
    }
    return Minutes(m) + (r == 0 ? "" : " y " + std::to_string(r) + (r == 1 ? " segundo" : " segundos"));
}

const char* PhaseName(Phase p) {
    switch (p) {
        case Phase::kWork: return "work";
        case Phase::kWorkDone: return "work done";
        case Phase::kBreak: return "break";
        case Phase::kBreakDone: return "break done";
        default: return "off";
    }
}

void Publish() {
    const int64_t now = NowUs();
    View v;
    v.phase = phase;
    v.shown = shown;
    v.face_seq = done_seq;
    const bool cyan = phase == Phase::kBreak || phase == Phase::kBreakDone;
    v.cyan = cyan;
    if (phase == Phase::kWork || (phase == Phase::kWorkDone && !shown)) {
        // Until the end is presented (it waits for idle), the countdown stays at 00:00
        v.face = "focus";
        v.title = "Focus · bloque " + std::to_string(phase == Phase::kWork ? done_today + 1 : done_today);
        v.end_us = phase_end_us;
        v.total_us = phase_end_us - phase_start_us;
    } else if (phase == Phase::kWorkDone) {
        v.face = "bloque_hecho";
        v.face_once = true;
        v.title = "Focus · bloque " + std::to_string(done_today);
        v.prompt = now - shown_us < static_cast<int64_t>(kDoneTextMs) * 1000 ? "Bloque hecho" : "¿Descanso?";
    } else if (phase == Phase::kBreak || (phase == Phase::kBreakDone && !shown)) {
        v.face = "descanso";
        v.title = "Descanso";
        v.end_us = phase_end_us;
        v.total_us = phase_end_us - phase_start_us;
    } else if (phase == Phase::kBreakDone) {
        v.face = "descanso";
        v.title = "Descanso";
        v.prompt = "¿Otro bloque?";
    }
    {
        std::lock_guard<std::mutex> lock(view_mutex);
        view = v;
    }
    active_flag = phase != Phase::kOff;
    asking_flag = Asking();
}

void Tick();

// The 1 s tick runs only while the Focus is on
void Rearm() {
    const bool running = esp_timer_is_active(tick_timer);
    if (phase != Phase::kOff && !running) {
        esp_timer_start_periodic(tick_timer, kUsPerS);
    } else if (phase == Phase::kOff && running) {
        esp_timer_stop(tick_timer);
    }
}

void StartPhase(Phase p, int minutes, const char* how) {
    const int64_t now = NowUs();
    phase = p;
    shown = false;
    phase_start_us = now;
    phase_end_us = now + static_cast<int64_t>(minutes) * 60 * kUsPerS;
    ESP_LOGI(TAG, "%s: %d min (%s); blocks today %d", p == Phase::kWork ? "Block" : "Break", minutes, how,
             done_today);
    latiddo_activity::Notify(p == Phase::kWork ? "Focus block" : "Focus break");
    if (wake_handler) {
        wake_handler();
    }
    Publish();
    Rearm();
}

// The block's music, over: the conversation it plays in ends (abort + close). The voice tools clear
// `music` first: their own conversation goes on (the wake word already stopped the music).
void EndMusic(const char* why) {
    if (music == Music::kOff) {
        return;
    }
    const bool asked = music != Music::kPending;  // kPending: no music conversation yet
    music = Music::kOff;
    ESP_LOGI(TAG, "Focus music off (%s)", why);
    if (asked) {
        Application::GetInstance().LatiddoEndConversation("focus music off");
    }
}

// The answer of a voice tool that starts a block: closed after the answer, as any order; music asked
// for and the user's own server: once idle, Latiddo asks for the music itself (CheckMusic)
ToolResult WithMusic(ToolResult result) {
    if (!result || !music_wanted) {
        return latiddo_conversation::Closing(std::move(result), false);
    }
    auto* text = std::get_if<std::string>(&result.value());
    if (text == nullptr) {
        return latiddo_conversation::Closing(std::move(result), false);
    }
    if (!latiddo_server::Custom()) {
        *text += " La música de concentración solo va con un servidor propio de la IA.";
        return latiddo_conversation::Closing(std::move(result), false);
    }
    music = Music::kPending;
    music_asked_us = NowUs();
    music_idle_since_us = 0;
    ESP_LOGI(TAG, "Focus music: asked for once idle after the answer");
    return latiddo_conversation::Closing(std::move(result), false);  // no 2 s of mic: the order comes
}

// Every tick: the order for the music once idle after the answer; the music that never came (or has
// ended) lets the conversation go
void CheckMusic(int64_t now) {
    if (music == Music::kOff) {
        return;
    }
    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();
    if (music == Music::kPending) {
        if (phase != Phase::kWork || now - music_asked_us >= kMusicPendingUs) {
            music = Music::kOff;
            ESP_LOGI(TAG, "Focus music: not asked for (%s)", phase != Phase::kWork ? "no block" : "never idle");
        } else if (state != kDeviceStateIdle) {
            music_idle_since_us = 0;
        } else if (music_idle_since_us == 0) {
            music_idle_since_us = now;
        } else if (now - music_idle_since_us >= kMusicIdleUs) {
            music = Music::kAsked;
            music_asked_us = now;
            ESP_LOGI(TAG, "Focus music: Latiddo asks the server for it");
            latiddo_activity::Notify("Focus music asked");
            app.WakeWordInvoke(kMusicOrder);
        }
        return;
    }
    if (music == Music::kAsked && now - music_asked_us >= kMusicWaitUs) {
        if (state == kDeviceStateSpeaking) {
            music = Music::kPlaying;
            ESP_LOGI(TAG, "Focus music playing");
        } else {
            music = Music::kOff;
            ESP_LOGI(TAG, "No focus music came: the conversation closes");
            if (state == kDeviceStateListening) {
                app.LatiddoEndConversation("no focus music");
            }
        }
    } else if (music == Music::kPlaying && state == kDeviceStateIdle) {
        music = Music::kOff;  // it ended (the server's 30 min, the wake word and a conversation...)
        ESP_LOGI(TAG, "Focus music over");
    }
}

void Stop(const char* why) {
    if (phase == Phase::kOff) {
        return;
    }
    EndMusic(why);
    music_wanted = false;
    ESP_LOGI(TAG, "Focus off (%s) in phase %s; blocks today %d", why, PhaseName(phase), done_today);
    latiddo_activity::Notify("Focus off");
    phase = Phase::kOff;
    shown = false;
    Publish();
    Rearm();
}

// End of a block or a break, once the device is idle: wake the screen, soft chime, the question
void Present() {
    latiddo_activity::Notify("Focus question");
    shown = true;
    shown_us = NowUs();
    ESP_LOGI(TAG, "%s: chime, asking \"%s\"", phase == Phase::kWorkDone ? "Block done" : "Break over",
             phase == Phase::kWorkDone ? "¿Descanso?" : "¿Otro bloque?");
    if (wake_handler) {
        wake_handler();
    }
    auto backlight = Board::GetInstance().GetBacklight();
    if (backlight != nullptr) {
        backlight->RestoreBrightness();
    }
    if (latiddo_silence::Muted()) {
        ESP_LOGI(TAG, "Silence mode: no chime");
        return;
    }
    Application::GetInstance().PlaySound(Lang::Sounds::OGG_LATIDDO_FOCUS);
}

void Tick() {
    if (phase == Phase::kOff) {
        Rearm();
        return;
    }
    const int64_t now = NowUs();
    CheckDay();
    if (phase == Phase::kWork && now >= phase_end_us) {
        phase = Phase::kWorkDone;
        shown = false;
        done_today++;
        done_seq++;
        ESP_LOGI(TAG, "Block %d done", done_today);
        EndMusic("block done");  // then idle: the chime and «¿Descanso?» as always
    } else if (phase == Phase::kBreak && now >= phase_end_us) {
        phase = Phase::kBreakDone;
        shown = false;
        ESP_LOGI(TAG, "Break over");
    }
    CheckMusic(now);

    auto& app = Application::GetInstance();
    const bool idle = app.GetDeviceState() == kDeviceStateIdle;
    if (!idle) {
        idle_since_us = 0;
    } else if (idle_since_us == 0) {
        idle_since_us = now;
    }
    if ((phase == Phase::kWorkDone || phase == Phase::kBreakDone) && !shown && idle &&
        now - idle_since_us >= kSettleUs && !latiddo_reminders::AlertShown()) {
        Present();
    }
    if (Asking() && now - shown_us >= static_cast<int64_t>(kAskSeconds) * kUsPerS) {
        Stop("nobody answered the question");
        return;
    }
    if (wake_handler) {
        wake_handler();  // no dimming or power-save sleep during the Focus
    }
    Publish();
}

// ---------------------------------------------------------------- tools

ToolResult StartFocus(int minutes, int pause, bool with_music = false) {
    music_wanted = with_music;
    if (pause <= 0) {
        pause = latiddo_focus_rules::DefaultBreakMinutes(minutes);  // not said: a fifth, 1-15 min
    }
    CheckDay();
    work_minutes = minutes;
    break_minutes = pause;
    StartPhase(Phase::kWork, work_minutes, "self.focus.start");
    return "Vale, " + Minutes(work_minutes) + " de concentración. Te aviso al terminar.";
}

ToolResult StopFocus() {
    if (phase == Phase::kOff) {
        return std::string("No había ningún focus en marcha.");
    }
    Stop("self.focus.stop");
    return std::string("Focus terminado.");
}

// what: "" = what the robot proposes (or the other phase), "descanso", "bloque"
ToolResult Continue(const std::string& what, const char* how) {
    if (phase == Phase::kOff) {
        return std::unexpected(std::string(
            "No hay ningún focus en marcha. Para empezar uno usa self.focus.start."));
    }
    bool to_break;
    if (what == "descanso") {
        to_break = true;
    } else if (what == "bloque") {
        to_break = false;
    } else {
        to_break = phase == Phase::kWork || phase == Phase::kWorkDone;
    }
    if (to_break) {
        StartPhase(Phase::kBreak, break_minutes, how);
        return "Vale, " + Minutes(break_minutes) + " de descanso.";
    }
    StartPhase(Phase::kWork, work_minutes, how);
    return "Vale, otro bloque de " + Minutes(work_minutes) + ". Te aviso al terminar.";
}

// «pon música» / «sin música» with the Focus on (self.focus.continue): this block's music now, or the
// next block's (breaks have none; «¿Otro bloque?» on screen: that block, with music)
ToolResult MusicChoice(bool off) {
    if (phase == Phase::kOff) {
        return std::unexpected(std::string(
            "No hay ningún focus en marcha. Para uno con música usa self.focus.start con music true."));
    }
    if (off) {
        music_wanted = false;
        return latiddo_conversation::Closing(std::string("Vale, el focus sigue sin música."), false);
    }
    music_wanted = true;
    if (phase == Phase::kWork) {
        return WithMusic(std::string("Vale, música para lo que queda del bloque."));
    }
    if (phase == Phase::kBreakDone) {
        return WithMusic(Continue("bloque", "self.focus.continue"));
    }
    return latiddo_conversation::Closing(
        std::string("Vale, música en el próximo bloque; en el descanso no hay."), false);
}

ToolResult Status() {
    CheckDay();
    const int64_t now = NowUs();
    const std::string today = " Bloques hechos hoy: " + std::to_string(done_today) + ".";
    switch (phase) {
        case Phase::kWork:
            return "Fase: concentración, bloque " + std::to_string(done_today + 1) + " de " +
                   Minutes(work_minutes) + ". Quedan " + Left(phase_end_us - now) + ". Luego, " +
                   Minutes(break_minutes) + " de descanso." + today;
        case Phase::kWorkDone:
            return "Fase: bloque terminado. Latiddo pregunta «¿Descanso?» (" + Minutes(break_minutes) +
                   "): si el usuario dice que sí, llama a self.focus.continue." + today;
        case Phase::kBreak:
            return "Fase: descanso de " + Minutes(break_minutes) + ". Quedan " + Left(phase_end_us - now) +
                   ". Luego, otro bloque de " + Minutes(work_minutes) + " si el usuario quiere." + today;
        case Phase::kBreakDone:
            return "Fase: descanso terminado. Latiddo pregunta «¿Otro bloque?» (" + Minutes(work_minutes) +
                   "): si el usuario dice que sí, llama a self.focus.continue." + today;
        default:
            return "El modo focus está apagado." + today;
    }
}

}  // namespace

std::string Summary() {
    if (phase == Phase::kOff) {
        return "";
    }
    const int64_t now = NowUs();
    switch (phase) {
        case Phase::kWork:
            return "Modo focus en marcha: bloque " + std::to_string(done_today + 1) + " de " +
                   Minutes(work_minutes) + ", quedan " + Left(phase_end_us - now) + ".";
        case Phase::kBreak:
            return "Modo focus en marcha: descanso de " + Minutes(break_minutes) + ", quedan " +
                   Left(phase_end_us - now) + ".";
        case Phase::kWorkDone:
            return "Modo focus: bloque terminado, Latiddo pregunta «¿Descanso?».";
        default:
            return "Modo focus: descanso terminado, Latiddo pregunta «¿Otro bloque?».";
    }
}

View GetView() {
    std::lock_guard<std::mutex> lock(view_mutex);
    return view;
}

bool Active() {
    return active_flag.load();
}

void SetWakeHandler(std::function<void()> handler) {
    wake_handler = std::move(handler);
}

bool HandleButton() {
    if (!asking_flag.load()) {
        return false;
    }
    asking_flag = false;  // a second click before the answer is not taken twice
    Application::GetInstance().Schedule([]() {
        if (Asking()) {
            (void)Continue("", "button");
        }
    });
    return true;
}

bool HandleLongPress() {
    if (!active_flag.load()) {
        return false;
    }
    Application::GetInstance().Schedule([]() { Stop("long press"); });
    return true;
}

ToolResult Start(int work_minutes, int break_minutes) {
    return StartFocus(work_minutes, break_minutes);
}

ToolResult Off() {
    return StopFocus();
}

ToolResult Next(const std::string& what) {
    return Continue(what, "text");
}

bool HandleDoubleClick() {
    if (!active_flag.load()) {
        return false;
    }
    Application::GetInstance().Schedule([]() { Stop("double click"); });
    return true;
}

void RegisterTools() {
    if (tick_timer != nullptr) {
        return;
    }
    esp_timer_create_args_t args = {};
    // Runs in the esp_timer task: only hand the work over to the application task
    args.callback = [](void*) { Application::GetInstance().Schedule([]() { Tick(); }); };
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "latiddo_focus";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &tick_timer));

    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.focus.start",
        "Modo focus (pomodoro): un bloque de concentración con cuenta atrás y luego un descanso. SIEMPRE este "
        "(nunca self.timer.start) con focus, concentración, pomodoro o descanso, aunque dé minutos: «modo "
        "focus de 1 minuto», «focus de 25 con 5 de descanso», «concéntrate 10 minutos», «vamos a trabajar 25 "
        "minutos».\n"
        "- minutes: el bloque (25 si no lo dice).\n"
        "- break_minutes: el descanso («con 5 de descanso» = 5); 0 si no lo dice.\n"
        "- music: true solo si pide música («focus con música»); si no, false.\n"
        "Si ya hay uno, empieza otro. Di la frase que devuelve.",
        PropertyList({Property("minutes", kPropertyTypeInteger, kDefaultWorkMinutes, 1, kMaxWorkMinutes),
                      Property("break_minutes", kPropertyTypeInteger, 0, 0, kMaxBreakMinutes),
                      Property("music", kPropertyTypeBoolean, false)}),
        [](const PropertyList& properties) -> ToolResult {
            music = Music::kOff;  // a block before had music: this conversation goes on (0.6.26)
            return WithMusic(StartFocus(properties["minutes"].value<int>(),
                                        properties["break_minutes"].value<int>(),
                                        properties["music"].value<bool>()));
        });

    mcp.AddTool(
        "self.focus.stop",
        "Termina el modo focus de Latiddo (vuelve a la pantalla normal). Úsalo cuando el usuario diga "
        "«para el focus», «quita el modo focus», «se acabó el pomodoro», «termina la concentración» o "
        "«ya no quiero más bloques». Devuelve «Focus terminado.»: dísela al usuario tal cual.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult {
            const bool was_on = phase != Phase::kOff;
            music = Music::kOff;  // its own conversation goes on: it closes after the answer
            ToolResult result = StopFocus();
            if (was_on) {
                latiddo_conversation::CloseAfterAnswer();
            }
            return result;
        });

    mcp.AddTool(
        "self.focus.status",
        "Dice en qué fase está el modo focus de Latiddo (concentración, descanso, o esperando "
        "respuesta a «¿Descanso?» / «¿Otro bloque?»), cuánto le queda y cuántos bloques lleva hoy el "
        "usuario. Úsalo para «¿cuánto me queda?» (con el focus en marcha, esa pregunta es por el "
        "focus; self.timer.list también lo incluye), «¿cuántos bloques llevo?», «¿en qué estoy?», y "
        "también cuando el usuario conteste solo «vale», «sí» o «venga» y no sepas a qué se refiere.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult { return Status(); });

    mcp.AddTool(
        "self.focus.continue",
        "Sigue el focus tras «¿Descanso?» u «¿Otro bloque?» si acepta («vale», «sí», «venga», «seguimos»), o "
        "si pide «quiero descansar ya» u «otro bloque».\n"
        "- what: «descanso», «bloque» o vacío (lo que Latiddo propone); «música» si pide «pon música» con "
        "el focus en marcha (Latiddo la pide solo), «sin música» si ya no la quiere.\n"
        "Sin focus da error: usa self.focus.start. Di la frase que devuelve.",
        PropertyList({Property("what", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            music = Music::kOff;
            const std::string what = properties["what"].value<std::string>();
            if (what == "música" || what == "musica" || what == "sin música" || what == "sin musica") {
                return MusicChoice(what.starts_with("sin"));  // the music of this Focus (0.6.26)
            }
            ToolResult result = Continue(what, "self.focus.continue");
            if (result && phase == Phase::kWork) {
                return WithMusic(std::move(result));  // a block: its music (0.6.26); a break has none
            }
            return latiddo_conversation::Closing(std::move(result), false);
        });

    Publish();
}

}  // namespace latiddo_focus
