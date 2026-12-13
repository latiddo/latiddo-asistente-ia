#include "latiddo_claude.h"

#include <ctime>
#include <mutex>
#include <string_view>

#include <cJSON.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "board.h"
#include "assets/lang_config.h"
#include "mcp_server.h"
#include "settings.h"
#include "latiddo_activity.h"
#include "latiddo_cc_core.h"
#include "latiddo_claude_extras.h"
#include "latiddo_claude_mirror.h"
#include "latiddo_clock.h"
#include "latiddo_infos.h"
#include "latiddo_silence.h"
#include "latiddo_tones.h"

#define TAG "LatiddoClaude"

namespace latiddo_claude {

namespace {

constexpr const char* kNvs = "latiddo_claude";

std::mutex mutex;  // everything below
CcCore core;
bool core_ready = false;
latiddo_claude_mirror::Mirror mirror;  // when each session was last heard of, and from which bridge
latiddo_claude_extras::Extras extras;  // 0.6.15: each session's "auto" and "project" (bridge 1.4)
Settings settings;
latiddo_claude_rules::Notices notices;
latiddo_claude_rules::Usage usage;
std::string pending_bottom;   // 80 % / 90 %, "Ya tienes Claude otra vez": the bottom of the face
int64_t pending_bottom_at = 0;
Sound pending_tone = Sound::kNone;  // ... its own tone ("... con sonido"), when it shows
// "Ya tienes Claude otra vez" is found by DisplayTick, which does not run while the battery power
// save has the screen dimmed (LVGL stopped): this one-shot timer, at the session reset time,
// wakes it so the notice shows (and is said) at once
esp_timer_handle_t back_timer = nullptr;
bool pending_jump = false;
int64_t pending_jump_at = 0;
int pending_jump_session = -1;   // the session % of that data (the jump's soft beep)
latiddo_claude_rules::JumpBeep jump_beep;

uint32_t NowMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

int64_t NowS() {
    return esp_timer_get_time() / 1000000;
}

void BackTimer(void*) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!settings.back) {
            return;  // the notice is off: nothing to wake the screen for
        }
    }
    latiddo_activity::Notify("Claude session back");
}

}  // namespace

void Init() {
    {
        esp_timer_create_args_t args = {};
        args.callback = BackTimer;
        args.name = "latiddo_cc_back";
        args.dispatch_method = ESP_TIMER_TASK;
        esp_timer_create(&args, &back_timer);
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!core_ready) {
            ccReset(core);
            core_ready = true;
        }
        Settings s;
        ::Settings nvs(kNvs, false);
        s.needs = nvs.GetBool("needs", s.needs);
        s.sound = nvs.GetBool("sound", s.sound);  // 0.6.12: a new key, on for everyone ("voice" not read)
        s.wink = nvs.GetBool("wink", s.wink);
        s.working = nvs.GetBool("working", s.working);
        s.usage = nvs.GetBool("usage", s.usage);
        s.back = nvs.GetBool("back", s.back);
        s.jump = nvs.GetBool("jump", s.jump);
        s.jump_sound = nvs.GetBool("jump_sound", s.jump_sound);
        s.night_start = nvs.GetInt("night_from", s.night_start);
        s.night_end = nvs.GetInt("night_to", s.night_end);
        settings = s;
    }
    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.claude.usage",
        "Devuelve el último uso de Claude del usuario que ha enviado su ordenador: el límite de la "
        "sesión (5 h) y el semanal en %, cuándo se reinicia cada uno, Fable si lo tiene y de cuándo "
        "es el dato. Úsalo cuando pregunte «¿cuánto Claude me queda?», «¿cómo voy de Claude?», "
        "«¿cuándo se reinicia Claude?» o parecido. Contesta en una o dos frases cortas con lo que "
        "devuelva; si dice que no hay datos, díselo tal cual.",
        PropertyList(), [](const PropertyList&) -> ToolResult {
            latiddo_info_data::Claude c;
            const bool has = latiddo_infos::GetClaude(&c);
            return std::string(latiddo_info_data::ClaudeSentence(has ? &c : nullptr, latiddo_infos::MonoSeconds()));
        });
}

namespace {

// "age_ms": how old a resent event is on the PC (0: a hook, just now)
uint32_t AgeMs(const cJSON* age) {
    if (!cJSON_IsNumber(age) || age->valuedouble <= 0) {
        return 0;
    }
    return age->valuedouble >= CC_EXPIRE_MS - 1 ? CC_EXPIRE_MS - 1 : static_cast<uint32_t>(age->valuedouble);
}

uint64_t Stamp(const cJSON* ts) {
    return cJSON_IsNumber(ts) && ts->valuedouble > 0 ? static_cast<uint64_t>(ts->valuedouble) : 0;
}

}  // namespace

// A hook ({event, state, sid, ts, bridge_version}, from bridges of this branch also "src" and, in
// a resend, "age_ms") or the bridge's snapshot every 2 min ({"event": "Snapshot", "src",
// "sessions": [{sid, state, ts, age_ms}, ...]}): latiddo_claude_mirror.h
bool ApplyState(const std::string& json, std::string* error) {
    cJSON* root = cJSON_Parse(json.c_str());
    if (root == nullptr || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        *error = "JSON no válido";
        return false;
    }
    const cJSON* src_json = cJSON_GetObjectItemCaseSensitive(root, "src");
    uint32_t src = 0;
    if (!cJSON_IsString(src_json) || !ccParseSid(src_json->valuestring, src)) {
        src = 0;  // an older bridge
    }
    const cJSON* event = cJSON_GetObjectItemCaseSensitive(root, "event");
    const std::string event_name = cJSON_IsString(event) ? std::string(event->valuestring).substr(0, 32) : "";
    const cJSON* sessions = cJSON_GetObjectItemCaseSensitive(root, "sessions");
    latiddo_claude_mirror::Item items[CC_MAX_SESS];
    // 0.6.15 (bridge 1.4): "auto" (a turn Claude Code started by itself) and "project" (the folder
    // name, only with the bridge's switch on), of the hook or of each session of the snapshot
    bool autos[CC_MAX_SESS] = {};
    std::string projects[CC_MAX_SESS];
    bool hook_auto = false;
    std::string hook_project;
    int n = 0;
    uint32_t id = 0;
    CcInput in = CI_BAD;
    uint64_t stamp = 0;
    uint32_t age_ms = 0;
    const bool snapshot = cJSON_IsArray(sessions);
    if (snapshot) {
        const cJSON* item = nullptr;
        cJSON_ArrayForEach(item, sessions) {
            const cJSON* sid = cJSON_GetObjectItemCaseSensitive(item, "sid");
            const cJSON* state = cJSON_GetObjectItemCaseSensitive(item, "state");
            latiddo_claude_mirror::Item it;
            it.in = ccParseState(cJSON_IsString(state) ? state->valuestring : nullptr);
            if (n >= CC_MAX_SESS || it.in == CI_BAD || !cJSON_IsString(sid) || !ccParseSid(sid->valuestring, it.sid)) {
                continue;
            }
            it.ts = Stamp(cJSON_GetObjectItemCaseSensitive(item, "ts"));
            it.age_ms = AgeMs(cJSON_GetObjectItemCaseSensitive(item, "age_ms"));
            autos[n] = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "auto"));
            const cJSON* project = cJSON_GetObjectItemCaseSensitive(item, "project");
            projects[n] = latiddo_claude_extras::CleanProject(cJSON_IsString(project) ? project->valuestring : nullptr);
            items[n++] = it;
        }
    } else {
        const cJSON* state = cJSON_GetObjectItemCaseSensitive(root, "state");
        const cJSON* sid = cJSON_GetObjectItemCaseSensitive(root, "sid");
        in = ccParseState(cJSON_IsString(state) ? state->valuestring : nullptr);
        const bool sid_ok = cJSON_IsString(sid) && ccParseSid(sid->valuestring, id);
        stamp = Stamp(cJSON_GetObjectItemCaseSensitive(root, "ts"));
        age_ms = AgeMs(cJSON_GetObjectItemCaseSensitive(root, "age_ms"));
        hook_auto = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "auto"));
        const cJSON* project = cJSON_GetObjectItemCaseSensitive(root, "project");
        hook_project = latiddo_claude_extras::CleanProject(cJSON_IsString(project) ? project->valuestring : nullptr);
        if (in == CI_BAD || !sid_ok) {
            cJSON_Delete(root);
            *error = "Faltan «state» (working, needs_you, done, error, end o idle) y «sid» (8 cifras hex)";
            return false;
        }
    }
    cJSON_Delete(root);
    bool needs_new = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!core_ready) {
            ccReset(core);
            core_ready = true;
        }
        const uint32_t before = core.needs_seq;
        const uint32_t now = NowMs();
        if (snapshot) {
            const int ended = mirror.Snapshot(core, items, n, src, now);
            // each listed session's auto / project, unless a newer hook of it came meanwhile
            for (int k = 0; k < n; k++) {
                const int i = ccFind(core, items[k].sid);
                if (i >= 0 && (items[k].ts == 0 || core.s[i].ts <= items[k].ts)) {
                    extras.Set(core, items[k].sid, autos[k], projects[k]);
                }
            }
            ESP_LOGI(TAG, "Claude Code snapshot (%08lx): %d sessions, %d ended, now %s", static_cast<unsigned long>(src), n,
                     ended, ccStateName(extras.Global(core, now)));
        } else if (mirror.Apply(core, id, in, stamp, age_ms, src, now)) {
            if (in != CI_END) {
                extras.Set(core, id, hook_auto, hook_project);
            }
            ESP_LOGI(TAG, "Claude Code %s (%08lx)%s, now %s", event_name.c_str(), static_cast<unsigned long>(id),
                     hook_auto ? " auto" : "", ccStateName(extras.Global(core, now)));
        } else {
            ESP_LOGI(TAG, "Claude Code %s (%08lx): older than the last one, ignored", event_name.c_str(),
                     static_cast<unsigned long>(id));
        }
        needs_new = core.needs_seq != before && settings.needs;
    }
    if (needs_new) {
        latiddo_activity::Notify("Claude needs you");  // wakes the dimmed screen on battery
    }
    return true;
}

void OnUsage(const latiddo_info_data::Claude& c, int64_t mono) {
    bool notice = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        const int64_t left = latiddo_info_data::SessionLeft(c, mono);
        const latiddo_claude_rules::UsageEvent e = usage.Data(c.session, c.week, c.fable, left, NowS());
        if (settings.usage && (e.warn_first || e.warn_second)) {
            pending_bottom = latiddo_claude_rules::WarnText(e.warn_second ? latiddo_claude_rules::kWarnSecond
                                                                          : latiddo_claude_rules::kWarnFirst);
            pending_bottom_at = NowS();
            pending_tone = e.warn_second ? Sound::kTone90 : Sound::kTone80;
            notice = true;
            ESP_LOGI(TAG, "Usage notice: %s", pending_bottom.c_str());
        }
        if (settings.jump && e.changed) {
            pending_jump = true;
            pending_jump_at = NowS();
            pending_jump_session = c.session;
        }
        if (back_timer != nullptr && left >= 0 && c.session > 0) {
            esp_timer_stop(back_timer);   // the reset time of the latest data
            esp_timer_start_once(back_timer, static_cast<uint64_t>(left + 1) * 1000000);
        }
    }
    if (notice) {
        latiddo_activity::Notify("Claude usage notice");  // wakes the dimmed screen on battery
    }
}

Settings GetSettings() {
    std::lock_guard<std::mutex> lock(mutex);
    return settings;
}

void SetSettings(const Settings& s) {
    {
        ::Settings nvs(kNvs, true);
        nvs.SetBool("needs", s.needs);
        nvs.SetBool("sound", s.sound);
        nvs.SetBool("wink", s.wink);
        nvs.SetBool("working", s.working);
        nvs.SetBool("usage", s.usage);
        nvs.SetBool("back", s.back);
        nvs.SetBool("jump", s.jump);
        nvs.SetBool("jump_sound", s.jump_sound);
        nvs.SetInt("night_from", s.night_start);
        nvs.SetInt("night_to", s.night_end);
    }
    std::lock_guard<std::mutex> lock(mutex);
    settings = s;
    ESP_LOGI(TAG, "Settings: needs %d sound %d wink %d working %d usage %d back %d jump %d (sound %d, night %d-%d)",
             s.needs, s.sound, s.wink, s.working, s.usage, s.back, s.jump, s.jump_sound, s.night_start, s.night_end);
}

Status GetStatus() {
    std::lock_guard<std::mutex> lock(mutex);
    Status st;
    if (!core_ready) {
        return st;
    }
    const uint32_t now = NowMs();
    st.state = ccStateName(extras.Global(core, now));  // 0.6.15: the automatic turns do not work
    st.sessions = ccCount(core, now);
    st.last_event_s = core.has_event ? static_cast<int64_t>((now - core.last_ms) / 1000) : -1;
    return st;
}

Tick DisplayTick(bool free, bool needs_free, bool face, bool dimmed, bool rest,
                 latiddo_claude_rules::Screen screen) {
    Tick t;
    const bool silence = latiddo_silence::Muted();
    std::lock_guard<std::mutex> lock(mutex);
    if (!core_ready) {
        ccReset(core);
        core_ready = true;
    }
    const uint32_t now = NowMs();
    latiddo_claude_rules::Input in;
    in.global = extras.Global(core, now);  // 0.6.15: an automatic turn is not «trabajando»
    in.needs_seq = core.needs_seq;
    in.done_seq = core.done_seq;
    in.done_fresh = core.has_final && core.final_st == CC_DONE && now - core.final_ms < latiddo_claude_rules::kDoneFreshMs;
    in.free = free;
    in.needs_free = needs_free;
    in.needs_stale = mirror.NeedsStale(core, now);
    in.face = face;
    in.screen = screen;
    in.dimmed = dimmed;
    in.silence = silence;
    t.out = notices.Tick(in, settings);
    if (t.out.working) {
        const latiddo_claude_extras::Working w = extras.Count(core, now);
        t.working_count = w.count;
        t.working_project = w.project;
    }

    // The usage notices: "Ya tienes Claude otra vez" when the session reset time passes
    const int64_t now_s = NowS();
    if (usage.SessionBack(now_s) && settings.back) {
        pending_bottom = latiddo_claude_rules::kBackText;
        pending_bottom_at = now_s;
        pending_tone = Sound::kToneBack;
        ESP_LOGI(TAG, "Usage notice: %s", pending_bottom.c_str());
    }
    if (!pending_bottom.empty() && now_s - pending_bottom_at > kMaxPendingSeconds) {
        pending_bottom.clear();
        pending_tone = Sound::kNone;
    }
    if (dimmed && !pending_bottom.empty()) {
        t.wake = true;   // never under the dimmed screen: wake it, it shows on a next tick
    } else if (face && !t.out.needs && !t.out.wink && !pending_bottom.empty()) {
        t.bottom = pending_bottom;   // under the heart, the place of "trabajando"
        pending_bottom.clear();
        // the setting as it is now (it may have changed while the notice waited): its own tone
        // with "... con sonido" (0.6.12; off: none), never in silence mode
        if (!silence && settings.sound && t.out.sound == Sound::kNone && pending_tone != Sound::kNone) {
            t.out.sound = pending_tone;
        }
        pending_tone = Sound::kNone;
    }
    if (pending_jump && now_s - pending_jump_at > kMaxJumpWaitSeconds) {
        pending_jump = false;
    }
    // «Mostrar Claude cuando cambie el uso» (0.6.14): never in silence mode nor at night; the one
    // waiting is dropped (later it would show an old change)
    if (pending_jump) {
        int minute = -1;
        if (latiddo_clock::IsValid()) {
            const time_t now_t = time(nullptr);
            struct tm local;
            localtime_r(&now_t, &local);
            minute = local.tm_hour * 60 + local.tm_min;
        }
        if (!latiddo_claude_rules::JumpAllowed(silence, minute, settings)) {
            pending_jump = false;
        }
    }
    if (free && face && rest && !dimmed && !t.out.needs && !t.out.wink && t.bottom.empty() && pending_jump) {
        // (not while dimmed: the usage changes every few minutes, it would never stay dimmed)
        t.jump = true;
        pending_jump = false;
        // "... con un sonido suave": only after 5 points more than when it last sounded, never in
        // silence mode (nor in flight mode, latiddo_silence::Muted)
        if (settings.jump_sound && !silence && t.out.sound == Sound::kNone && jump_beep.At(pending_jump_session)) {
            ESP_LOGI(TAG, "Jump to the Claude screen: soft beep (session %d %%)", pending_jump_session);
            t.out.sound = Sound::kBeep;
        }
    }
    return t;
}

void Forget() {
    std::lock_guard<std::mutex> lock(mutex);
    ccReset(core);
    core_ready = true;
    mirror = latiddo_claude_mirror::Mirror();
    extras = latiddo_claude_extras::Extras();
    notices = latiddo_claude_rules::Notices();
    pending_bottom.clear();
    pending_tone = Sound::kNone;
    pending_jump = false;
    ESP_LOGI(TAG, "Claude Code's sessions and notices forgotten (flight mode)");
}

bool HandleButton() {
    std::lock_guard<std::mutex> lock(mutex);
    if (!notices.Dismiss()) {
        return false;
    }
    ESP_LOGI(TAG, "«Claude te necesita» dismissed with a click");
    return true;
}

void Play(Sound s) {
    if (s == Sound::kNone) {
        return;
    }
    Application::GetInstance().Schedule([s]() {
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() != kDeviceStateIdle) {
            return;  // a conversation started meanwhile: no sound over it
        }
        if (s == Sound::kBeep) {
            app.PlaySound(Lang::Sounds::OGG_POPUP);
            return;
        }
        // 0.6.12: each notice its own tone, made here (no recorded voice any more)
        latiddo_tones::Tone tone = latiddo_tones::Tone::kNeeds;
        switch (s) {
            case Sound::kToneDone:
                tone = latiddo_tones::Tone::kDone;
                break;
            case Sound::kToneBack:
                tone = latiddo_tones::Tone::kBack;
                break;
            case Sound::kTone80:
                tone = latiddo_tones::Tone::k80;
                break;
            case Sound::kTone90:
                tone = latiddo_tones::Tone::k90;
                break;
            default:
                break;
        }
        const int rate = Board::GetInstance().GetAudioCodec()->output_sample_rate();
        ESP_LOGI(TAG, "Notice tone: %s (%d Hz)", latiddo_tones::Name(tone), rate);
        app.GetAudioService().PlayPcm(latiddo_tones::Make(tone, rate));
    });
}

}  // namespace latiddo_claude
