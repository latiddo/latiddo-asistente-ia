#include "latiddo_display.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include <esp_app_desc.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <wifi_manager.h>
#include <wifi_setup_event.h>

#include "application.h"
#include "display/lvgl_display/lvgl_theme.h"
#include "board.h"
#include "assets/lang_config.h"
#include "latiddo_activity.h"
#include "latiddo_claude.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_end_mark.h"
#include "latiddo_face.h"
#include "latiddo_flight.h"
#include "latiddo_alarms.h"
#include "latiddo_draw.h"
#include "latiddo_focus.h"
#include "latiddo_game.h"
#include "latiddo_habits.h"
#include "latiddo_reminders.h"
#include "latiddo_shopping.h"
#include "latiddo_info_data.h"
#include "latiddo_infos.h"
#include "latiddo_portal.h"
#include "latiddo_power.h"
#include "latiddo_report.h"
#include "latiddo_server.h"
#include "latiddo_server_rules.h"
#include "latiddo_idle.h"
#include "latiddo_silence.h"
#include "latiddo_textchat.h"

#define TAG "LatiddoDisplay"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(latiddo_font_segments_52);
LV_FONT_DECLARE(latiddo_font_pct_26);
LV_FONT_DECLARE(latiddo_font_bold_17);

namespace {

// Latiddo colours for the standard bars (brand amber from latiddo.com, --amber2)
constexpr uint32_t kBarAmber = 0xFFB000;     // status text, notifications and bottom message
constexpr uint32_t kBarBg = 0x2B1E00;        // top bar: the brand amber at 17 % over black
constexpr uint32_t kBarIcons = 0xFFFFFF;     // Wi-Fi, battery and mute icons
constexpr uint32_t kMessageBg = 0x000000;    // bottom message background, at 70 % opacity

// Focus band (the Focus GIFs leave y >= 180 empty; their lowest pixel is at y 152). Screen 240x240:
// band y 176..239, countdown text from y 180 (Montserrat 40: 180..224), progress bar y 229..232.
constexpr uint32_t kFocusCyan = 0x7DF0FF;    // break colours (the faces' eyes)
constexpr int kFocusBandY = 176;
// The board's keys, for the bar of the menus of boxes and the hints of the travel mode's screens
// (0.6.8: set by the board; latiddo-proto with its volume keys too)
latiddo_menu::Keys MenuKeys() {
    return latiddo_menu::BoardKeys();
}
constexpr int kFocusTextY = 4;               // in the band
constexpr int kFocusQuestionY = 12;          // the question, smaller font
constexpr int kFocusBarY = 53;               // in the band
constexpr int kFocusBarW = 180;
constexpr int kFocusBarH = 4;
#if LV_FONT_MONTSERRAT_40
const lv_font_t* const kFocusTimeFont = &lv_font_montserrat_40;  // digits and ':' only
#else
const lv_font_t* const kFocusTimeFont = &font_noto_sans_basic_30_4;
#endif
const lv_font_t* const kFocusQuestionFont = &font_noto_sans_basic_30_4;  // has the opening question mark
// Info screens: temperature (with '°'), reminder time and the bell (LV_SYMBOL_BELL)
#if LV_FONT_MONTSERRAT_40
const lv_font_t* const kInfoBigFont = &lv_font_montserrat_40;
#else
const lv_font_t* const kInfoBigFont = &font_noto_sans_basic_30_4;
#endif

bool Is(const char* a, const char* b) {
    return a != nullptr && b != nullptr && std::strcmp(a, b) == 0;
}

uint32_t NowMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Time from `since` to `now`; 0 when `since` is later (set after `now` was read). Without this
// the unsigned difference wrapped to about 49 days and the robot fell asleep at once.
uint32_t Since(uint32_t now, uint32_t since) {
    const int32_t d = static_cast<int32_t>(now - since);
    return d > 0 ? static_cast<uint32_t>(d) : 0;
}

// In idle the status bar shows the clock ("HH:MM", LvglDisplay::UpdateStatusBar calls
// SetStatus every minute): that is not activity.
bool IsClock(const char* s) {
    return s != nullptr && std::strlen(s) == 5 && std::isdigit(static_cast<unsigned char>(s[0])) &&
           std::isdigit(static_cast<unsigned char>(s[1])) && s[2] == ':' &&
           std::isdigit(static_cast<unsigned char>(s[3])) && std::isdigit(static_cast<unsigned char>(s[4]));
}

// Statuses shown as progress on the boot screen (the screen stays up)
bool IsBootStatus(const char* s) {
    return Is(s, Lang::Strings::INITIALIZING) || Is(s, Lang::Strings::CHECKING_NEW_VERSION) ||
           Is(s, Lang::Strings::LOADING_PROTOCOL) || Is(s, Lang::Strings::REGISTERING_NETWORK) ||
           Is(s, Lang::Strings::DETECTING_MODULE) || Is(s, Lang::Strings::ACTIVATION) ||
           Is(s, Lang::Strings::ERROR);
}

bool StartsWith(const char* s, const char* prefix) {
    return s != nullptr && prefix != nullptr && std::strncmp(s, prefix, std::strlen(prefix)) == 0;
}

bool WifiUp() {
    return WifiManager::GetInstance().IsConnected();
}

// Connection errors, in words anyone understands. The protocol reports them through
// Application::Alert(ERROR, "<Lang server string>[\n<host:port | url | detail>]", "cancel"),
// the version check at boot through Alert(ERROR, CHECK_NEW_VERSION_FAILED with the seconds and
// the HTTP detail, "cloud_off"): the text on screen is replaced here and the original (host,
// port, detail) only goes to the log. What the code can tell apart: Wi-Fi down, or Wi-Fi up but
// no server (DNS, refused, TLS and the like all arrive as the same SERVER_NOT_CONNECTED), or the
// server not answering in time.
// Plain "..." and not "…": the basic fonts (xiaozhi-fonts) have "·" (U+00B7) but no U+2026.
constexpr const char* kNoWifi = "Sin WiFi · reintentando...";
constexpr const char* kNoServer = "Sin conexión con el servidor · reintentando...";
constexpr const char* kServerSlow = "El servidor tarda en responder · prueba otra vez";
constexpr const char* kConnecting = "Conectando...";  // instead of CHECKING_NEW_VERSION
constexpr uint32_t kWifiEmptyMs = 4000;  // nobody on the setup network this long: step 1
constexpr uint32_t kWifiDoneMs = 3000;  // "¡Conectado!" on screen after the Wi-Fi setup

// Application::CheckNewVersion's "...retrying in %d s: <detail>": the seconds, -1 if `content`
// is not that message (the prefix before "%d" is compared, so any language works)
int VersionCheckRetrySeconds(const char* content) {
    const char* format = Lang::Strings::CHECK_NEW_VERSION_FAILED;
    const char* number = std::strstr(format, "%d");
    if (content == nullptr || number == nullptr) {
        return -1;
    }
    const size_t prefix = static_cast<size_t>(number - format);
    if (prefix == 0 || std::strncmp(content, format, prefix) != 0) {
        return -1;
    }
    return std::atoi(content + prefix);
}

// false: not a connection error (activation, upgrade and the like keep their own text)
bool FriendlyNetworkError(const char* content, std::string* text, const char** status) {
    const int retry_s = VersionCheckRetrySeconds(content);
    const bool not_connected = retry_s >= 0 ||
                               StartsWith(content, Lang::Strings::SERVER_NOT_CONNECTED) ||
                               StartsWith(content, Lang::Strings::SERVER_ERROR);
    const bool timeout = StartsWith(content, Lang::Strings::SERVER_TIMEOUT);
    if (!not_connected && !timeout) {
        return false;
    }
    if (!WifiUp()) {
        *status = "Sin WiFi";
        *text = kNoWifi;
        return true;
    }
    *status = "Sin conexión";
    if (retry_s > 0) {
        *text = "Sin conexión con el servidor · reintentando en " + std::to_string(retry_s) + " s";
    } else {
        *text = timeout ? kServerSlow : kNoServer;
    }
    return true;
}

// Network notifications from Application's network event callback: the robot did nothing,
// so they are not activity (a sleeping robot stays asleep)
bool IsNetworkNotification(const char* s) {
    return Is(s, Lang::Strings::SCANNING_WIFI) || Is(s, kNoWifi) ||
           StartsWith(s, Lang::Strings::CONNECT_TO) || StartsWith(s, Lang::Strings::CONNECTED_TO);
}

// The status bar in standby: the clock (as LvglDisplay::UpdateStatusBar), STANDBY while the
// time is not set, or the Wi-Fi message while there is no Wi-Fi
std::string StandbyBarText() {
    if (latiddo_flight::Active()) {
        // no Wi-Fi on purpose: the clock goes on without it (set at home)
        time_t now = time(nullptr);
        struct tm local;
        localtime_r(&now, &local);
        if (local.tm_year < 2025 - 1900) {
            return "Modo viaje";
        }
        char clock[8];
        strftime(clock, sizeof(clock), "%H:%M", &local);
        return std::string(clock) + " · Modo viaje";
    }
    if (!WifiUp()) {
        return kNoWifi;
    }
    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    if (local.tm_year < 2025 - 1900) {
        return Lang::Strings::STANDBY;
    }
    char clock[8];
    strftime(clock, sizeof(clock), "%H:%M", &local);
    return clock;
}

// Silence mode (latiddo_silence) in the standby bar: "12:30 · Silencio", or "Silencio" while the
// time is not set. The Wi-Fi message stays as it is.
constexpr const char* kSilence = "Silencio";
constexpr uint32_t kSceneAfterActivityMs = 500;  // a scene asked by voice (IdleTick)
std::string WithSilence(const std::string& bar) {
    if (!latiddo_silence::Active()) {
        return bar;
    }
    if (IsClock(bar.c_str())) {
        return bar + " · " + kSilence;
    }
    if (bar == Lang::Strings::STANDBY) {
        return kSilence;
    }
    return bar;
}

// The Focus title with silence: "Focus · bloque 2" -> "Bloque 2 · Silencio", "Descanso · Silencio"
std::string FocusTitleWithSilence(std::string title) {
    if (!latiddo_silence::Active() || title.empty()) {
        return title;
    }
    static const std::string kPrefix = "Focus · ";
    if (title.compare(0, kPrefix.size(), kPrefix) == 0) {
        title.erase(0, kPrefix.size());
        title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
    }
    return title + " · " + kSilence;
}

// ---- the top bar on one line
// Width of `text` in `font` (UTF-8, kerning included; no letter spacing in the bars)
int TextWidth(const lv_font_t* font, const std::string& text) {
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        uint32_t cp = n == 1 ? c : c & (0x7F >> n);
        for (int k = 1; k < n && i + k < text.size(); k++) {
            cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        cps.push_back(cp);
        i += n;
    }
    int width = 0;
    for (size_t k = 0; k < cps.size(); k++) {
        width += lv_font_get_glyph_width(font, cps[k], k + 1 < cps.size() ? cps[k + 1] : 0);
    }
    return width;
}

// Shorter forms, tried in this order until the text fits: "Focus · bloque 2 · Silencio" ->
// "Bloque 2 · Silencio" -> "B2 · Silencio" -> "B2 · Sil."; the connection messages lose their
// "· reintentando..." part. Each one only changes the text when it is there.
std::string Shorter(const std::string& text, int step) {
    std::string s = text;
    auto replace = [&s](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) {
            s.replace(at, from.size(), to);
        }
    };
    switch (step) {
        case 0: replace("Focus · bloque ", "Bloque "); break;
        case 1: {
            const size_t at = s.find(" · reintentando");
            if (at != std::string::npos) {
                s.erase(at);
            }
            replace(" · prueba otra vez", "");
            break;
        }
        case 2: replace("Sin conexión con el servidor", "Sin conexión"); break;
        case 3: replace("El servidor tarda en responder", "Servidor lento"); break;
        case 4: replace("Modo silencio", "Silencio"); break;
        case 5: replace("Bloque ", "B"); break;
        case 6: replace(" · Silencio", " · Sil."); break;
        case 7: replace("Descanso", "Desc."); break;
        default: break;
    }
    return s;
}
constexpr int kShorterSteps = 8;

// A quiet sequence (see LatiddoDisplay::quiet_) only covers the calls of one Alert/DismissAlert
constexpr uint32_t kQuietMs = 500;

// The server sends the activation code inside the message (e.g. "xiaozhi.me\n123456");
// take the first run of 6 digits.
std::string ExtractCode(const char* message) {
    std::string run;
    for (const char* p = message; ; ++p) {
        if (*p != '\0' && std::isdigit(static_cast<unsigned char>(*p))) {
            run += *p;
            continue;
        }
        if (run.size() == 6) {
            return run;
        }
        run.clear();
        if (*p == '\0') {
            return "";
        }
    }
}

}  // namespace

LatiddoDisplay::LatiddoDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                               int width, int height, int offset_x, int offset_y, bool mirror_x,
                               bool mirror_y, bool swap_xy)
    : SpiLcdDisplay(panel_io, panel, width, height, offset_x, offset_y, mirror_x, mirror_y,
                    swap_xy),
      ui_(LatiddoUiFonts{&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4,
                         &font_noto_sans_basic_30_4, &lv_font_montserrat_14}),
      info_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                &lv_font_montserrat_14}),
      claude_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                  &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                  &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                  &lv_font_montserrat_14}),
      habit_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                 &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                 &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                 &lv_font_montserrat_14}),
      flight_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                  &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                  &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                  &lv_font_montserrat_14}),
      flight_menu_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                    &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                    &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                    &lv_font_montserrat_14}),
      game_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                &lv_font_montserrat_14}),
      server_ui_(LatiddoInfoFonts{&latiddo_font_segments_52, kInfoBigFont, &latiddo_font_pct_26,
                                  &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                  &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                  &lv_font_montserrat_14}) {
    flight_ui_.SetKeys(MenuKeys());  // the hints of its screens: the board's keys
    // self.screen.draw (0.6.31): its fonts, for the layout in the tool and the painting here
    latiddo_draw::SetFonts({&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4});
}

void LatiddoDisplay::SetupUI() {
    latiddo_face::Init();      // the eyes' colour, before the first face GIF (0.6.6)
    SpiLcdDisplay::SetupUI();  // standard UI underneath
    DisplayLockGuard lock(this);
    if (battery_label_ != nullptr) {
        info_ui_.set_icon_font(lv_obj_get_style_text_font(battery_label_, LV_PART_MAIN));
    }
    if (battery_label_ != nullptr && battery_number_ == nullptr) {
        // The battery number, left of the battery icon (same container), hidden until it is low
        lv_obj_t* icons = lv_obj_get_parent(battery_label_);
        battery_number_ = lv_label_create(icons);
        lv_obj_move_to_index(battery_number_, lv_obj_get_index(battery_label_));
        lv_obj_set_style_text_font(battery_number_, &font_noto_sans_basic_16_4, 0);
        lv_obj_set_style_margin_left(battery_number_, 4, 0);
        lv_label_set_text(battery_number_, "");
        lv_obj_add_flag(battery_number_, LV_OBJ_FLAG_HIDDEN);
    }
    ApplyLatiddoBars();
    CreateFocusBand();  // above the standard UI, below the Latiddo screens (boot, Wi-Fi, activation)
    ui_.ShowBoot(lv_screen_active(), esp_app_get_description()->version);
    Activity();
    if (idle_timer_ == nullptr) {
        idle_timer_ = lv_timer_create(IdleTimerCb, latiddo_idle::kTickMs, this);
    }
}

// LcdDisplay::SetTheme repaints the bars with the theme colours (at boot, when the assets
// are applied, and when the theme changes): put the Latiddo colours back afterwards.
void LatiddoDisplay::SetTheme(Theme* theme) {
    SpiLcdDisplay::SetTheme(theme);
    DisplayLockGuard lock(this);
    ApplyLatiddoBars();
}

void LatiddoDisplay::UpdateStatusBar(bool update_all) {
    SpiLcdDisplay::UpdateStatusBar(update_all);  // asks the board for the battery (icon) first
    const latiddo_power::Battery battery = latiddo_power::GetBattery();
    std::string text;
    if (battery.known && battery.level < latiddo_power::kNumberBelow) {
        text = std::to_string(battery.level) + " %";
    } else if (battery.absent) {
        text = "USB";  // 0.6.11: no battery fitted (portal setting), where its icon would be
    }
    DisplayLockGuard lock(this);
    if (static_cast<int32_t>(NowMs() - notification_until_ms_) < 0) {
        text.clear();  // "Cargando 10 %" / "Batería baja" on the bar: the number would touch it
    }
    ShowBatteryNumber(text);
}

void LatiddoDisplay::ShowBatteryNumber(const std::string& text) {
    if (battery_number_ == nullptr || text == battery_number_text_) {
        return;
    }
    battery_number_text_ = text;
    lv_label_set_text(battery_number_, text.c_str());
    if (text.empty()) {
        lv_obj_add_flag(battery_number_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(battery_number_, LV_OBJ_FLAG_HIDDEN);
    }
}

void LatiddoDisplay::ApplyLatiddoBars() {
    if (top_bar_ != nullptr) {
        lv_obj_set_style_bg_color(top_bar_, lv_color_hex(kBarBg), 0);
        lv_obj_set_style_bg_opa(top_bar_, LV_OPA_COVER, 0);
    }
    for (lv_obj_t* icon : {network_label_, battery_label_, mute_label_, battery_number_}) {
        if (icon != nullptr) {
            lv_obj_set_style_text_color(icon, lv_color_hex(kBarIcons), 0);
        }
    }
    for (lv_obj_t* text : {status_label_, notification_label_, chat_message_label_}) {
        if (text != nullptr) {
            lv_obj_set_style_text_color(text, lv_color_hex(kBarAmber), 0);
        }
    }
    // The status and the notification never take two lines: one line high, clipped (the texts
    // are shortened to fit first, see FitBar)
    for (lv_obj_t* text : {status_label_, notification_label_}) {
        if (text != nullptr) {
            lv_label_set_long_mode(text, LV_LABEL_LONG_CLIP);
            lv_obj_set_height(text, lv_font_get_line_height(lv_obj_get_style_text_font(text, LV_PART_MAIN)));
        }
    }
    if (bottom_bar_ != nullptr) {
        lv_obj_set_style_bg_color(bottom_bar_, lv_color_hex(kMessageBg), 0);
        lv_obj_set_style_bg_opa(bottom_bar_, LV_OPA_70, 0);
        lv_obj_set_style_text_color(bottom_bar_, lv_color_hex(kBarAmber), 0);
    }
}

// The text as it fits the label on one line: shorter forms first (Shorter), then cut with "..."
std::string LatiddoDisplay::FitBar(lv_obj_t* label, const std::string& text) const {
    if (label == nullptr || text.empty()) {
        return text;
    }
    DisplayLockGuard lock(const_cast<LatiddoDisplay*>(this));
    const lv_font_t* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const int32_t set_width = lv_obj_get_style_width(label, LV_PART_MAIN);
    const int max_width = set_width > 0 && set_width <= LV_HOR_RES ? set_width : LV_HOR_RES * 3 / 4;
    if (font == nullptr || TextWidth(font, text) <= max_width) {
        return text;
    }
    std::string s = text;
    for (int step = 0; step < kShorterSteps; step++) {
        s = Shorter(s, step);
        if (TextWidth(font, s) <= max_width) {
            ESP_LOGI(TAG, "Bar text \"%s\" shown as \"%s\"", text.c_str(), s.c_str());
            return s;
        }
    }
    // Still too long: cut at a character boundary and add "..."
    while (!s.empty() && TextWidth(font, s + "...") > max_width) {
        do {
            s.pop_back();
        } while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);
        if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0) {
            s.pop_back();  // a lead byte left alone
        }
    }
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    ESP_LOGI(TAG, "Bar text \"%s\" cut to \"%s...\"", text.c_str(), s.c_str());
    return s + "...";
}

void LatiddoDisplay::SetBar(const char* text) {
    const std::string fitted = FitBar(status_label_, text != nullptr ? text : "");
    SpiLcdDisplay::SetStatus(fitted.c_str());
}

void LatiddoDisplay::SetStatus(const char* status) {
    const bool idle = Application::GetInstance().GetDeviceState() == kDeviceStateIdle;
    DisplayLockGuard lock(this);
    quiet_ = false;
    if (idle && ui_.screen() == LatiddoUi::Screen::kNone) {
        if (Is(status, Lang::Strings::STANDBY) && (status_standby_ || network_error_shown_)) {
            // Application::DismissAlert with nothing to dismiss but, at most, a connection error:
            // the MQTT link came back (Protocol::OnConnected). Not activity: the clock (or the
            // Wi-Fi message) stays in the bar instead of "En espera", and the face is not touched
            // (SetEmotion), so a sleeping robot stays asleep.
            if (network_error_shown_) {
                ESP_LOGI(TAG, "Connection back: error cleared (not activity)");
            }
            network_error_shown_ = false;
            status_standby_ = true;
            last_status_error_ = false;
            quiet_ = true;
            quiet_since_ms_ = NowMs();
            SetBar(BarText().c_str());
            return;
        }
        if (Is(status, Lang::Strings::ERROR) && status_standby_) {
            // A protocol error in standby that nobody asked for: the MQTT client reconnecting in
            // the background (a conversation that fails sets the error before the idle STANDBY,
            // so status_standby_ is false then). Only the texts change (SetChatMessage): no face,
            // not activity.
            last_status_error_ = true;
            quiet_ = true;
            quiet_since_ms_ = NowMs();
            SetBar(status);
            return;
        }
        std::string focus_title;
        if ((IsClock(status) || Is(status, Lang::Strings::STANDBY)) && latiddo_flight::Active()) {
            SetBar(StandbyBarText().c_str());  // "10:30 · Modo viaje", not "Sin WiFi"
        } else if ((IsClock(status) || Is(status, Lang::Strings::STANDBY)) && !WifiUp()) {
            SetBar(kNoWifi);  // no Wi-Fi: the message instead of the clock
        } else if ((IsClock(status) || Is(status, Lang::Strings::STANDBY)) && FocusOwnsBar(&focus_title)) {
            SetBar(focus_title.c_str());  // "Focus · bloque N" instead of the clock
        } else if ((IsClock(status) || Is(status, Lang::Strings::STANDBY)) && latiddo_silence::Active()) {
            SetBar(WithSilence(status).c_str());  // "12:30 · Silencio"
        } else if (Is(status, Lang::Strings::STANDBY)) {
            // In standby the bar shows the clock, never "En espera" (only while the time is not
            // set yet, just after start-up)
            SetBar(StandbyBarText().c_str());
        } else {
            SetBar(status);
        }
    } else {
        SetBar(Is(status, Lang::Strings::CHECKING_NEW_VERSION) ? kConnecting
                                                                                 : status);
    }
    if (network_error_shown_) {
        if (Is(status, Lang::Strings::LISTENING) || Is(status, Lang::Strings::SPEAKING)) {
            // A conversation reached the server again. After a timeout the MQTT link never
            // dropped, so nothing else would clear the error: forget it now, so the next idle
            // shows the normal standby screen.
            ESP_LOGI(TAG, "Connection back (%s): error cleared", status);
            network_error_shown_ = false;
            Application::GetInstance().Schedule([]() { Application::GetInstance().DismissAlert(); });
        } else if (Is(status, Lang::Strings::STANDBY)) {
            network_error_shown_ = false;  // DismissAlert: reconnected
        }
    }
    if (!IsClock(status)) {
        const bool was_standby = status_standby_;
        status_standby_ = Is(status, Lang::Strings::STANDBY);
        Activity();
        if (status_standby_ && !was_standby && latiddo_power::Present()) {
            // Back in standby after a conversation (also one closed by itself after an order) or
            // an alert: the battery power save counts it as activity, so the normal face comes
            // back and the idle count starts from here (not the "sleepy" face at once)
            ESP_LOGI(TAG, "Back in standby: power save count restarted");
            Application::GetInstance().Schedule([]() { latiddo_power::WakeUp(); });
        }
    }
    last_status_error_ = Is(status, Lang::Strings::ERROR);
    if (focus_shown_ && !status_standby_) {
        HideFocus(true);  // a conversation or an alert: the Focus comes back afterwards
    } else if (idle && status_standby_ && latiddo_focus::Active() && ui_.screen() == LatiddoUi::Screen::kNone) {
        FocusTick();      // back in standby: the Focus screen at once
    }

    if (Is(status, Lang::Strings::WIFI_CONFIG_MODE)) {
        wifi_ssid_ = WifiManager::GetInstance().GetApSsid();
        ESP_LOGI(TAG, "Wi-Fi setup screen, step 1, SSID %s", wifi_ssid_.c_str());
        if (!wifi_events_on_) {
            // Default event loop; the handlers only raise flags for WifiSetupTick
            wifi_events_on_ =
                esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED,
                                                    &OnWifiSetupEvent, this, nullptr) == ESP_OK &&
                esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED,
                                                    &OnWifiSetupEvent, this, nullptr) == ESP_OK &&
                esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                    &OnWifiSetupEvent, this, nullptr) == ESP_OK &&
                esp_event_handler_instance_register(WIFI_SETUP_EVENT, ESP_EVENT_ANY_ID,
                                                    &OnWifiSetupEvent, this, nullptr) == ESP_OK;
            if (!wifi_events_on_) {
                ESP_LOGW(TAG, "Wi-Fi setup: events not registered, step 1 only");
            }
        }
        wifi_ap_changed_ = true;  // a phone may already be on the setup network
        wifi_got_ip_ = false;
        wifi_test_ok_ = false;
        ui_.ShowWifi(lv_screen_active(), wifi_ssid_.c_str());
        return;
    }
    if (Is(status, Lang::Strings::ACTIVATION)) {
        activation_pending_ = true;
    }
    switch (ui_.screen()) {
        case LatiddoUi::Screen::kWifi:
            return;  // WifiSetupTick leaves it after "¡Conectado!"
        case LatiddoUi::Screen::kActivation:
            // the activation loop goes back to "checking version" between attempts
            if (Is(status, Lang::Strings::CHECKING_NEW_VERSION) ||
                Is(status, Lang::Strings::ACTIVATION)) {
                return;
            }
            break;
        case LatiddoUi::Screen::kNoServer:
            // the version check's loop (CHECKING, ERROR, the STANDBY of a click) keeps it;
            // NoServerTick closes it after a good check
            if (!Is(status, Lang::Strings::LOADING_PROTOCOL)) {
                return;
            }
            ui_.ShowBoot(lv_screen_active(), esp_app_get_description()->version);
            ui_.SetProgress(status);
            return;
        case LatiddoUi::Screen::kBoot:
            if (latiddo_server::GetFailure().failures > 0 &&
                (Is(status, Lang::Strings::STANDBY) || IsClock(status))) {
                // a click while the version check waits to retry (Idle): the boot screen stays,
                // not the standard UI with nothing behind it (0.6.30)
                return;
            }
            if (IsBootStatus(status)) {
                ui_.SetProgress(Is(status, Lang::Strings::CHECKING_NEW_VERSION) ? kConnecting
                                                                                : status);
                return;
            }
            break;
        case LatiddoUi::Screen::kNone:
            return;
    }
    activation_pending_ = false;
    if (ui_.screen() == LatiddoUi::Screen::kActivation && Is(status, Lang::Strings::LOADING_PROTOCOL)) {
        // activated: back to the boot screen while connecting to the server
        ui_.ShowBoot(lv_screen_active(), esp_app_get_description()->version);
        ui_.SetProgress(status);
        return;
    }
    // Ready (standby, listening...), upgrading or an activation error: the standard UI
    ui_.Clear();
}

void LatiddoDisplay::ShowNotification(const char* notification, int duration_ms) {
    // 0.6.29: Telegram stays out of what is seen at home: during its turn no notice (a tool's
    // «Buscando en internet...», its source...) on the screen
    if (latiddo_textchat::Private()) {
        return;
    }
    // Wi-Fi lost after start-up: "Escaneando Wi-Fi..." -> the plain message (at boot the boot
    // screen shows the scan as progress, as before)
    if (Is(notification, Lang::Strings::SCANNING_WIFI) && ui_.screen() == LatiddoUi::Screen::kNone) {
        notification = kNoWifi;
    }
    // A short confirmation (volume, silence, battery, a habit, a reminder...): at the bottom, under
    // the heart, like the Claude notices. The Wi-Fi messages and the version stay in the top bar.
    if (notification != nullptr && notification[0] != '\0' && !IsNetworkNotification(notification) &&
        !StartsWith(notification, Lang::Strings::VERSION)) {
        bool standard = false;
        {
            DisplayLockGuard lock(this);
            standard = ui_.screen() == LatiddoUi::Screen::kNone;
        }
        if (standard) {
            ShowConfirmation(notification, duration_ms);
            return;
        }
    }
    const std::string fitted = FitBar(notification_label_, notification != nullptr ? notification : "");
    SpiLcdDisplay::ShowNotification(fitted.c_str(), duration_ms);
    DisplayLockGuard lock(this);
    notification_until_ms_ = NowMs() + static_cast<uint32_t>(duration_ms > 0 ? duration_ms : 0);
    ShowBatteryNumber("");
    if (!IsNetworkNotification(notification)) {
        Activity();  // volume and the like: someone pressed a button
        if (info_ui_.shown()) {
            latiddo_infos::Close();  // the notification is in the top bar, under the info screen
            info_ui_.Clear();
        }
    }
    ui_.SetProgress(notification);  // only does something on the boot screen
}

void LatiddoDisplay::ShowNotification(const std::string& notification, int duration_ms) {
    ShowNotification(notification.c_str(), duration_ms);
}

void LatiddoDisplay::ShowConfirmation(const std::string& text, int duration_ms) {
    if (text.empty()) {
        return;
    }
    DisplayLockGuard lock(this);
    ESP_LOGI(TAG, "Confirmation at the bottom: \"%s\"", text.c_str());
    confirm_ = text;
    confirm_until_ms_ = NowMs() + static_cast<uint32_t>(duration_ms > 500 ? duration_ms : 500);
    if (confirm_until_ms_ == 0) {
        confirm_until_ms_ = 1;
    }
    Activity();  // someone pressed a button, said something...
    if (info_ui_.shown()) {
        latiddo_infos::Close();  // back to the face, where the line goes
        info_ui_.Clear();
    }
    ConfirmTick();  // at once, not at the next tick
}

bool LatiddoDisplay::ConfirmTick() {
    const uint32_t now = NowMs();
    if (!confirm_.empty() && static_cast<int32_t>(now - confirm_until_ms_) >= 0) {
        confirm_.clear();
    }
    // Not over a full screen («Claude te necesita», a habit's notice or its celebration, the
    // flight's screens, the boot / Wi-Fi setup screens): it waits there until its time ends
    const bool place = !confirm_.empty() && ui_.screen() == LatiddoUi::Screen::kNone &&
                       !claude_ui_.needs_shown() && !habit_ui_.shown() && !latiddo_flight::Busy() &&
                       !latiddo_flight::TakesKeys();
    if (!place) {
        if (confirm_label_ != nullptr) {
            lv_obj_delete(confirm_label_);
            confirm_label_ = nullptr;
            confirm_shown_text_.clear();
        }
        if (chat_hidden_) {
            chat_hidden_ = false;
            const char* chat = chat_message_label_ != nullptr ? lv_label_get_text(chat_message_label_) : nullptr;
            if (bottom_bar_ != nullptr && chat != nullptr && chat[0] != '\0') {
                lv_obj_remove_flag(bottom_bar_, LV_OBJ_FLAG_HIDDEN);
            }
        }
        confirm_shown_ = false;
        return false;
    }
    // the chat text (a conversation) under it: hidden while it is on
    if (bottom_bar_ != nullptr && !lv_obj_has_flag(bottom_bar_, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(bottom_bar_, LV_OBJ_FLAG_HIDDEN);
        chat_hidden_ = true;
    }
    if (confirm_label_ == nullptr) {
        confirm_label_ = lv_label_create(lv_layer_top());
        lv_obj_set_style_text_font(confirm_label_, &font_noto_sans_basic_16_4, 0);
        lv_obj_set_style_text_color(confirm_label_, lv_color_hex(kBarAmber), 0);
        lv_obj_set_style_text_align(confirm_label_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(confirm_label_, LV_HOR_RES);
        lv_obj_set_style_pad_ver(confirm_label_, 3, 0);
        lv_obj_set_pos(confirm_label_, 0, LV_VER_RES - 29);  // the line of the Claude notices
        lv_label_set_long_mode(confirm_label_, LV_LABEL_LONG_CLIP);
        confirm_shown_text_.clear();
    }
    // over a band (Focus, flight): a dark background so the band's text does not show through
    const bool band = latiddo_focus::Active() || flight_shown_;
    lv_obj_set_style_bg_color(confirm_label_, lv_color_hex(kMessageBg), 0);
    lv_obj_set_style_bg_opa(confirm_label_, band ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (confirm_ != confirm_shown_text_) {
        confirm_shown_text_ = confirm_;
        lv_obj_set_width(confirm_label_, LV_HOR_RES - 16);  // FitBar measures the set width
        const std::string fitted = FitBar(confirm_label_, confirm_);
        lv_obj_set_width(confirm_label_, LV_HOR_RES);
        lv_label_set_text(confirm_label_, fitted.c_str());
    }
    lv_obj_move_foreground(confirm_label_);
    confirm_shown_ = true;
    return true;
}

void LatiddoDisplay::SetChatMessage(const char* role, const char* content) {
    if (latiddo_textchat::Private()) {
        return;  // 0.6.29: nothing of a Telegram turn on the screen (its message, its answer)
    }
    std::string cleaned;
    if (Is(role, "assistant") && content != nullptr && content[0] != '\0') {
        // "END", "[END]", "hasta luegoEND"... never on screen (latiddo_end_mark); an answer that
        // ends with one is a farewell: the conversation closes after it, as with "adiós"
        bool ended = false;
        cleaned = latiddo_end_mark::Strip(content, &ended);
        if (cleaned != content) {
            ESP_LOGI(TAG, "End mark dropped from the answer: \"%s\" -> \"%s\"", content, cleaned.c_str());
            content = cleaned.c_str();
        }
        if (ended && Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking) {
            ESP_LOGI(TAG, "The answer ends with an end mark: farewell, closing after it");
            latiddo_conversation::CloseAfterAnswer();
        }
        if (cleaned.empty()) {
            return;  // only a mark: the text on screen stays
        }
    }
    bool quiet = false;  // the last call of a quiet Alert/DismissAlert (see SetStatus)
    {
        DisplayLockGuard lock(this);
        quiet = quiet_ && NowMs() - quiet_since_ms_ < kQuietMs;
        quiet_ = false;
    }
    const char* status = nullptr;
    std::string friendly;
    if (Is(role, "system") && FriendlyNetworkError(content, &friendly, &status)) {
        std::string detail = content;
        std::replace(detail.begin(), detail.end(), '\n', ' ');
        ESP_LOGW(TAG, "Connection error \"%s\" (Wi-Fi %s) shown as \"%s\"%s", detail.c_str(),
                 WifiUp() ? "up" : "down", friendly.c_str(), quiet ? " (not activity)" : "");
        content = friendly.c_str();
        // instead of "Error" (in flight mode the MQTT client's last try is expected: the flight bar)
        SetBar(latiddo_flight::Active() ? BarText().c_str() : status);
        DisplayLockGuard lock(this);
        network_error_shown_ = true;
        if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
            status_standby_ = true;  // still standby: a robot left alone falls asleep as usual
        }
    }
    SpiLcdDisplay::SetChatMessage(role, content);
    if (content != nullptr && content[0] != '\0' && !quiet) {
        DisplayLockGuard lock(this);
        Activity();
    }
    if (!Is(role, "system") || content == nullptr || content[0] == '\0') {
        return;
    }
    DisplayLockGuard lock(this);
    if (activation_pending_) {
        std::string code = ExtractCode(content);
        if (!code.empty()) {
            activation_pending_ = false;
            // 0.6.20: «Regístralo en tu servidor» with the user's own server
            ui_.ShowActivation(lv_screen_active(), code.c_str(),
                               latiddo_server_rules::ActivationLine(latiddo_server::Custom()));
            return;
        }
        ESP_LOGW(TAG, "No 6-digit code in the activation message: %s", content);
    }
    if (last_status_error_ && ui_.screen() == LatiddoUi::Screen::kBoot) {
        ui_.SetProgress(content);  // the error detail, on the boot screen
    }
}

// The application's emotion (or the power-save face) replaces any scene and counts as activity.
bool LatiddoDisplay::SetEmotion(const char* emotion) {
    // Errors come with "cancel" (no such face: a plain X). The "confused" face instead
    // (thinking.gif), already in emoji/.
    if (Is(emotion, "cancel")) {
        emotion = "confused";
    }
    {
        DisplayLockGuard lock(this);
        if (Is(emotion, "neutral") && latiddo_focus::Active() && FocusScreenFree()) {
            // Standby during the Focus (after a conversation, an alert, the power save): the Focus
            // face stays or comes back; not activity
            app_emotion_ = "neutral";
            if (!focus_shown_ || focus_face_.empty()) {
                FocusTick();
            }
            return true;
        }
        if (Is(emotion, "neutral") && latiddo_flight::Active() && FocusScreenFree()) {
            // Standby in flight mode (after the power save, an alert...): the flight face stays or
            // comes back; not activity
            app_emotion_ = "neutral";
            flight_face_.clear();  // FlightTick puts it back
            return true;
        }
        focus_face_.clear();  // any other face replaces the Focus face (drawn again later)
        flight_face_.clear();
        face_until_ms_ = 0;   // and the face asked from the portal
        if (quiet_ && NowMs() - quiet_since_ms_ < kQuietMs) {
            // Part of a quiet Alert/DismissAlert (see SetStatus): connection changes are not
            // activity. A background error leaves the face alone, and so does the dismiss while
            // a scene, the sleep or the power-save "sleepy" face is on. A dismiss after an error
            // the user saw (confused face, awake) puts the neutral face back, count unchanged.
            const bool asleep = scene_ != Scene::kNone || app_emotion_ == "sleepy";
            if (last_status_error_ || asleep) {
                ESP_LOGI(TAG, "Face \"%s\" not applied: connection change, not activity",
                         emotion != nullptr ? emotion : "");
                return true;
            }
            app_emotion_ = emotion != nullptr ? emotion : "neutral";
            return ShowFace(emotion);
        }
        app_emotion_ = emotion != nullptr ? emotion : "neutral";
        scene_ = Scene::kNone;  // the base call below replaces the scene GIF
        Activity();
    }
    ESP_LOGI(TAG, "Face from the application: %s", emotion != nullptr ? emotion : "(none)");
    return ShowFace(emotion);
}

// «Dejar esta cara fija» (0.6.14): in standby (idle, no Focus, no travel mode) the standby face
// is the chosen one; every face the display draws goes through here
bool LatiddoDisplay::ShowFace(const char* emotion) {
    const bool standby = Application::GetInstance().GetDeviceState() == kDeviceStateIdle &&
                         !latiddo_focus::Active() && !latiddo_flight::Active();
    const std::string chosen = latiddo_face::Chosen();
    return SpiLcdDisplay::SetEmotion(
        latiddo_face_rules::FixedFace(emotion, latiddo_face::Fixed(), chosen.c_str(), standby));
}

// ---------------------------------------------------------------- idle scenes
// Only counts while the device is idle (standby), on Wi-Fi, with no notification and the
// standard UI on screen. After T1 an idle_run / idle_hum every T2..T3 (never the same twice in
// a row), after T4 idle_search once, after T5 idle_sleep and then sleepy.gif until there is
// activity. Scenes are one-pass GIFs (no loop block): they stop on their last frame, which is
// neutral.gif frame 0 (sleepy.gif frame 0 for idle_sleep). Times: latiddo_idle.h.

void LatiddoDisplay::IdleTimerCb(lv_timer_t* timer) {
    static_cast<LatiddoDisplay*>(lv_timer_get_user_data(timer))->IdleTick();
}

void LatiddoDisplay::Activity() {
    const uint32_t now = NowMs();
    idle_since_ms_ = now;
    next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
    search_done_ = false;
    if (scene_ != Scene::kNone) {
        EndScene(app_emotion_.c_str());  // back to the face the application wants
    }
}

bool LatiddoDisplay::IdleAllowed() const {
    return Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_ &&
           ui_.screen() == LatiddoUi::Screen::kNone &&
           (!latiddo_power::Present() || app_emotion_ == "neutral");
}

// No Wi-Fi, a connection error or a notification on screen: no new idle_run / idle_hum /
// idle_search, but the count goes on (it is not activity) and the robot still falls asleep.
bool LatiddoDisplay::IdleHeld() const {
    return !WifiUp() || network_error_shown_ || !confirm_.empty() ||
           static_cast<int32_t>(NowMs() - notification_until_ms_) < 0;
}

// Wi-Fi lost or back after start-up: only the status bar changes ("Sin WiFi · reintentando..."
// instead of the clock, and back). Esp-wifi-connect only reports Disconnected after a drop
// (Scanning comes only at boot), so the state is watched here.
void LatiddoDisplay::WatchWifi() {
    const bool up = WifiUp();
    if (up == wifi_up_) {
        return;
    }
    wifi_up_ = up;
    if (ui_.screen() != LatiddoUi::Screen::kNone) {
        return;  // boot, Wi-Fi setup or activation screen
    }
    ESP_LOGI(TAG, "Wi-Fi %s: status bar only, not activity", up ? "back" : "lost");
    if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_) {
        SetBar(BarText().c_str());
    }
}

// Silence mode on / off (by voice, a button or its time running out): the standby bar only
void LatiddoDisplay::WatchSilence() {
    const bool on = latiddo_silence::Active();
    if (on == silence_shown_) {
        return;
    }
    silence_shown_ = on;
    ESP_LOGI(TAG, "Silence mode %s: status bar", on ? "on" : "off");
    if (ui_.screen() == LatiddoUi::Screen::kNone &&
        Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_) {
        SetBar(BarText().c_str());
    }
}

bool LatiddoDisplay::PlayScene(Scene scene) {
    const char* name = scene == Scene::kRun    ? "idle_run"
                     : scene == Scene::kHum    ? "idle_hum"
                     : scene == Scene::kSearch ? "idle_search"
                                               : "idle_sleep";
    if (!ShowFace(name)) {  // a new GIF controller: starts at frame 0
        ESP_LOGW(TAG, "Idle scene %s not available", name);
        return false;
    }
    ESP_LOGI(TAG, "Idle scene %s", name);
    scene_ = scene;
    scene_start_ms_ = NowMs();
    return true;
}

void LatiddoDisplay::EndScene(const char* emotion) {
    scene_ = Scene::kNone;
    ShowFace(emotion);  // a new GIF controller: neutral.gif from frame 0
}

// An activity notice (latiddo_activity::Notify: conversation closed after an order or a farewell,
// the Focus, a button, an alert), taken once the device is back in standby: the idle count starts
// again and a sleeping robot (scene, sleepy.gif or the power-save face) gets the normal face. The
// Focus face is left to FocusTick.
void LatiddoDisplay::TakeActivityNotice() {
    if (!latiddo_activity::Pending() ||
        Application::GetInstance().GetDeviceState() != kDeviceStateIdle || !status_standby_ ||
        ui_.screen() != LatiddoUi::Screen::kNone) {
        return;  // not in standby yet: the notice waits (Activity() runs every tick meanwhile)
    }
    const char* why = latiddo_activity::Take();
    if (why == nullptr) {
        return;
    }
    const bool asleep = scene_ != Scene::kNone || app_emotion_ == "sleepy";
    ESP_LOGI(TAG, "Activity (%s): idle count restarted%s", why,
             asleep ? ", awake with the normal face" : "");
    if (app_emotion_ == "sleepy") {
        app_emotion_ = "neutral";
    }
    if (asleep && !latiddo_focus::Active() && !latiddo_flight::Active()) {
        scene_ = Scene::kNone;
        ShowFace("neutral");
    }
    Activity();
}

void LatiddoDisplay::OnWifiSetupEvent(void* arg, esp_event_base_t base, int32_t id,
                                      void* /*data*/) {
    auto* self = static_cast<LatiddoDisplay*>(arg);
    if (base == IP_EVENT) {
        self->wifi_got_ip_ = true;
    } else if (base == WIFI_SETUP_EVENT) {
        self->wifi_test_ok_ = id == WIFI_SETUP_TEST_OK;
    } else {
        self->wifi_ap_changed_ = true;
    }
}

void LatiddoDisplay::WifiSetupTick() {
    if (ui_.screen() != LatiddoUi::Screen::kWifi) {
        return;
    }
    const uint32_t now = NowMs();
    if (ui_.wifi_step() == 3) {
        if (Since(now, wifi_done_ms_) < kWifiDoneMs) {
            return;
        }
        if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
            ESP_LOGI(TAG, "Wi-Fi setup done: standard screen");
            ui_.Clear();
            Activity();
        } else {
            ESP_LOGI(TAG, "Wi-Fi setup done: boot screen while connecting");
            ui_.ShowBoot(lv_screen_active(), esp_app_get_description()->version);
            ui_.SetProgress(kConnecting);
        }
        return;
    }
    if (wifi_got_ip_.exchange(false)) {
        // The setup page tried the chosen network and got an IP: the credentials work
        ESP_LOGI(TAG, "Wi-Fi setup: connected to the chosen network");
        wifi_test_ok_ = false;
        ui_.ShowWifiDone(lv_screen_active());
        wifi_done_ms_ = now;
        return;
    }
    if (wifi_ap_changed_.exchange(false)) {
        wifi_sta_list_t list = {};
        wifi_phones_ = esp_wifi_ap_get_sta_list(&list) == ESP_OK ? list.num : 0;
        wifi_empty_since_ms_ = now;
    }
    // The setup page's test worked: "¡Conectado!" while the setup ends (the page's /exit, or a
    // minute later if the phone's page is gone), whoever is or is not on the setup network; no
    // step 1 when the setup network goes away just before the IP (0.6.30)
    if (wifi_test_ok_) {
        if (ui_.wifi_step() != 4) {
            ESP_LOGI(TAG, "Wi-Fi setup: the test worked, connected while the setup ends");
            ui_.ShowWifiDone(lv_screen_active(), true);
        }
        return;
    }
    if (ui_.wifi_step() == 4) {
        // a new test (the page came back): the steps again
        ESP_LOGI(TAG, "Wi-Fi setup: a new test, back to the steps");
        if (wifi_phones_ > 0) {
            ui_.ShowWifiStep2(lv_screen_active(), wifi_ssid_.c_str());
        } else {
            ui_.ShowWifi(lv_screen_active(), wifi_ssid_.c_str());
        }
        return;
    }
    if (wifi_phones_ > 0 && ui_.wifi_step() == 1) {
        ESP_LOGI(TAG, "Wi-Fi setup: %d phone(s) on the setup network, step 2", wifi_phones_);
        ui_.ShowWifiStep2(lv_screen_active(), wifi_ssid_.c_str());
    } else if (wifi_phones_ == 0 && ui_.wifi_step() == 2 &&
               Since(now, wifi_empty_since_ms_) >= kWifiEmptyMs) {
        // Not at once: while the setup page tries the chosen network the robot changes channel
        // and the phone may drop for a moment, just before "¡Conectado!"
        ESP_LOGI(TAG, "Wi-Fi setup: nobody on the setup network, step 1");
        ui_.ShowWifi(lv_screen_active(), wifi_ssid_.c_str());
    }
}

// sleepy.gif, stopped at half its frames (50 %): the face of «No encuentro mi servidor»
constexpr int kNoServerFaceFrames = 25;  // sleepy.gif has 50
constexpr uint32_t kNoServerFaceMs = 5000;  // 25 frames of 80 ms: 2 s; later, the still heart

void LatiddoDisplay::PrepareNoServerFace() {
    if (noserver_face_ready_) {
        return;
    }
    if (noserver_gif_) {
        if (noserver_gif_stopped_) {
            // never from its own frame callback: the GIF is deleted here
            const bool copied = ui_.SetNoServerFace(noserver_gif_->image_dsc());
            noserver_gif_.reset();
            noserver_face_ready_ = true;
            ESP_LOGI(TAG, "No server: face %s (%d px), GIF freed", copied ? "copied" : "not copied (the still heart)",
                     LatiddoUi::kNoServerFacePx);
        } else if (Since(NowMs(), noserver_gif_since_ms_) >= kNoServerFaceMs) {
            ESP_LOGW(TAG, "No server: sleepy.gif did not stop in %u ms, the still heart", static_cast<unsigned>(kNoServerFaceMs));
            noserver_gif_.reset();
            noserver_face_ready_ = true;
        }
        return;
    }
    auto collection = static_cast<LvglTheme*>(current_theme_)->emoji_collection();
    auto image = collection != nullptr ? collection->GetEmojiImage("sleepy") : nullptr;
    if (image == nullptr || !image->IsGif()) {
        noserver_face_ready_ = true;  // the still heart
        return;
    }
    noserver_gif_ = std::make_unique<LvglGif>(image->image_dsc());
    if (!noserver_gif_->IsLoaded()) {
        // no memory for its decoder (about 290 KB of LVGL's pool): never stuck, the still heart
        ESP_LOGW(TAG, "No server: sleepy.gif not loaded, the still heart");
        noserver_gif_.reset();
        noserver_face_ready_ = true;
        return;
    }
    noserver_frames_ = 0;
    noserver_gif_stopped_ = false;
    noserver_gif_since_ms_ = NowMs();
    noserver_gif_->SetFrameCallback([this]() {
        if (++noserver_frames_ >= kNoServerFaceFrames && noserver_gif_ && !noserver_gif_stopped_) {
            noserver_gif_->Pause();
            noserver_gif_stopped_ = true;
        }
    });
    noserver_gif_->Start();
}

void LatiddoDisplay::NoServerTick() {
    namespace rules = latiddo_server_rules;
    const latiddo_server::Failure f = latiddo_server::GetFailure();
    const LatiddoUi::Screen screen = ui_.screen();
    const bool shown = screen == LatiddoUi::Screen::kNoServer;
    if (f.failures == 0) {
        if (shown) {
            ESP_LOGI(TAG, "No server: the check worked, boot screen");
            ui_.ShowBoot(lv_screen_active(), esp_app_get_description()->version);
            ui_.SetProgress(kConnecting);
        }
        if (noserver_gif_ || noserver_face_ready_) {
            noserver_gif_.reset();
            ui_.FreeNoServerFace();  // after the screen that used it (ShowBoot above)
            noserver_face_ready_ = false;
            noserver_gif_stopped_ = false;
            noserver_key_.clear();
        }
        return;
    }
    PrepareNoServerFace();  // from the first failure: copied by the second
    const bool want = rules::ShowNoServer(f.failures) && noserver_face_ready_ &&
                      screen != LatiddoUi::Screen::kWifi && screen != LatiddoUi::Screen::kActivation &&
                      !latiddo_flight::Active() &&
                      Application::GetInstance().GetDeviceState() != kDeviceStateWifiConfiguring;
    if (!want) {
        if (shown) {
            ui_.Clear();  // the travel mode or the Wi-Fi setup draw theirs
            noserver_key_.clear();
        }
        return;
    }
    // the Wi-Fi as it is now (the cause is from the last check)
    const bool wifi = WifiUp();
    const rules::Cause cause = !wifi ? rules::Cause::kNoWifi
                               : f.cause == rules::Cause::kNoWifi ? rules::Cause::kNoAnswer : f.cause;
    const std::string ip = wifi ? WifiManager::GetInstance().GetIpAddress() : "";
    const std::string key = std::string(rules::CauseName(cause)) + "|" + std::to_string(f.http_status) + "|" +
                            (f.custom ? "1" : "0") + "|" + ip;
    const std::string retry = rules::RetryLine(f.retry_left_s);
    if (!shown || key != noserver_key_) {
        const std::string line = rules::ScreenLine(cause, f.custom, f.http_status);
        const std::string name = latiddo_portal::Hostname() + ".local";
        // capitals: the QR's alphanumeric mode, a smaller code (the scheme is not case-sensitive)
        const std::string qr = ip.empty() ? "" : "HTTP://" + ip;
#if CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
        const char* hint = "3 clics en PWR";  // EnterWifiConfigMode
#else
        const char* hint = "Reinícialo y espera 1 min";  // no Wi-Fi in 60 s: the setup by itself
#endif
        lv_mem_monitor_t before;
        lv_mem_monitor(&before);  // with the face copied (it is part of the screen)
        const uint32_t face_bytes = ui_.has_noserver_face() ? LatiddoUi::kNoServerFacePx * LatiddoUi::kNoServerFacePx * 2 : 0;
        ui_.ShowNoServer(lv_screen_active(), line.c_str(), wifi ? "Revísalo en el portal:" : "¿Cambiaste de red?",
                         wifi ? name.c_str() : hint, qr.empty() ? nullptr : qr.c_str(), retry.c_str());
        lv_mem_monitor_t mon;
        lv_mem_monitor(&mon);
        // what the screen takes from LVGL's pool (a rebuild: the old screen was freed first, so
        // only an estimate then); the face, copied before, counted apart
        const int32_t screen_bytes = shown ? -1 : static_cast<int32_t>(before.free_size) - static_cast<int32_t>(mon.free_size);
        ESP_LOGI(TAG, "No server: screen %d B + face %u B in LVGL", static_cast<int>(screen_bytes),
                 static_cast<unsigned>(face_bytes));
        ESP_LOGI(TAG, "No server (%d failures): %s · RAM free: internal %u, PSRAM %u, LVGL %u of %u",
                 f.failures, rules::CauseName(cause),
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                 static_cast<unsigned>(mon.free_size), static_cast<unsigned>(mon.total_size));
        noserver_key_ = key;
        noserver_retry_ = f.retry_left_s;
        return;
    }
    if (f.retry_left_s != noserver_retry_) {
        noserver_retry_ = f.retry_left_s;
        ui_.SetNoServerRetry(retry.c_str());
    }
}

// Opacity of the black layer for a brightness: (100 - brightness) % black. The DIY's levels:
// 100 none, 50 a 50 % layer, 10 a 90 % layer; 0 is all black (and the backlight off: PWM 0).
void LatiddoDisplay::SoftDimTick() {
    const uint8_t b = soft_dim_.load();
    if (b == soft_dim_shown_) {
        return;
    }
    soft_dim_shown_ = b;
    const lv_opa_t opa = static_cast<lv_opa_t>((100u - b) * 255u / 100u);
    ESP_LOGI(TAG, "Brightness by software: %u %% -> black layer %u/255", static_cast<unsigned>(b),
             static_cast<unsigned>(opa));
    if (opa == 0) {
        if (dim_layer_ != nullptr) {
            lv_obj_add_flag(dim_layer_, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    if (dim_layer_ == nullptr) {
        dim_layer_ = lv_obj_create(lv_layer_sys());  // over the screens and the top layer
        lv_obj_remove_style_all(dim_layer_);
        lv_obj_set_size(dim_layer_, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(dim_layer_, lv_color_black(), 0);
        lv_obj_remove_flag(dim_layer_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(dim_layer_, LV_OBJ_FLAG_SCROLLABLE);
    }
    lv_obj_set_style_bg_opa(dim_layer_, opa, 0);
    lv_obj_remove_flag(dim_layer_, LV_OBJ_FLAG_HIDDEN);
}

void LatiddoDisplay::IdleTick() {
    using namespace latiddo_idle;
    SoftDimTick();  // first: the ticks below may return early
    {
        auto& app = Application::GetInstance();  // «Contar un fallo»: the RAM's lowest since the start-up (0.6.13)
        latiddo_report::BootTick(app.GetDeviceState() == kDeviceStateIdle, app.GetAudioService().IsWakeWordRunning());
    }
    WifiSetupTick();
    NoServerTick();
    WatchWifi();
    WatchSilence();
    TakeActivityNotice();
    ConfirmTick();
    if (latiddo_face::TakeEyesChanged()) {
        // New eyes (0.6.6): every face opened from now has them; the Focus and the travel mode
        // draw theirs again, the standby face below
        focus_face_.clear();
        flight_face_.clear();
        eyes_redraw_ = true;
    }
    if (ServerTick()) {
        return;  // «¿Cambiar de servidor?» on: over everything until the click or its time ends
    }
    if (GameTick()) {
        return;  // «Reflejos» on: no notices over it, no scenes, no sleep
    }
    if (DrawTick()) {
        return;  // a drawing while it explains (0.6.31): no notices over it, no scenes, no sleep
    }
    if (ClaudeTick()) {
        return;  // "Claude te necesita" or the wink on screen: no scenes, no sleep under it
    }
    if (HabitTick()) {
        return;  // a habit's notice or its celebration: no scenes, no sleep under it
    }
    // Before StillTick: dimmed in flight mode, its band is still drawn (every minute)
    const bool flight = FlightTick();
    if (StillTick()) {
        if (rest_shown_) {
            InfoTick();  // «En reposo, mostrar»: its screen still drawn (every minute while dimmed)
        }
        return;  // dimmed on battery: the face stays still, no scenes
    }
    if (InfoTick()) {
        return;  // an info screen on: no idle scenes and no sleep
    }
    if (flight) {
        return;  // flight mode: no idle scenes and no sleep
    }
    if (FocusTick()) {
        return;  // Focus on: no idle scenes and no sleep
    }
    if (!IdleAllowed()) {
        Activity();
        return;
    }
    // Read after anything above that may have restarted the count (leaving the Focus does)
    const uint32_t now = NowMs();
    // «Cara: …» from the portal (latiddo_face, 0.6.6): that face for kShowMs, then the one of before
    if (const std::string face = latiddo_face::TakeRequest(); !face.empty()) {
        scene_ = Scene::kNone;
        if (latiddo_face::Fixed()) {
            // «Cara fija»: the portal saved it as the chosen face; it stays
            face_until_ms_ = 0;
            portal_face_.clear();
            eyes_redraw_ = false;
            ShowFace(app_emotion_.c_str());
            ESP_LOGI(TAG, "Fixed face from the portal: %s", face.c_str());
            return;
        }
        if (ShowFace(face.c_str())) {
            ESP_LOGI(TAG, "Face from the portal: %s", face.c_str());
            portal_face_ = face;
            face_until_ms_ = now + latiddo_face::kShowMs;
            if (face_until_ms_ == 0) {
                face_until_ms_ = 1;
            }
            eyes_redraw_ = false;
        }
        return;
    }
    if (face_until_ms_ != 0) {
        if (static_cast<int32_t>(now - face_until_ms_) < 0) {
            if (eyes_redraw_) {
                // New eyes while the portal's face is on (0.6.11): that same face again with them,
                // for its whole time (it used to wait and then go back to the standby face)
                eyes_redraw_ = false;
                if (!portal_face_.empty() && ShowFace(portal_face_.c_str())) {
                    face_until_ms_ = now + latiddo_face::kShowMs;
                    if (face_until_ms_ == 0) {
                        face_until_ms_ = 1;
                    }
                }
            }
            return;  // no scenes, no sleep under it
        }
        face_until_ms_ = 0;
        eyes_redraw_ = false;
        ESP_LOGI(TAG, "Face from the portal ended: back to %s", app_emotion_.c_str());
        ShowFace(app_emotion_.c_str());
        Activity();
        return;
    }
    if (eyes_redraw_) {
        eyes_redraw_ = false;
        if (scene_ == Scene::kSleeping && !latiddo_face_rules::IdleScenes(latiddo_face::GetRest())) {
            scene_ = Scene::kNone;  // «En reposo, mostrar» changed while asleep: awake
            if (app_emotion_ == "sleepy") {
                app_emotion_ = "neutral";
            }
        }
        if (scene_ == Scene::kNone) {
            ShowFace(app_emotion_.c_str());  // a new GIF: the new eyes (or the fixed face)
        } else if (scene_ == Scene::kSleeping) {
            ShowFace("sleepy");
        }  // a scene: its end opens the standby face with them
    }
    // A scene asked by voice (self.idle.play): now, whatever the idle count. Half a second after
    // the last activity, so the faces set when the conversation closes do not cut it short.
    if (Since(now, idle_since_ms_) < kSceneAfterActivityMs) {
        // wait
    } else if (const int asked = latiddo_conversation::TakeSceneRequest(); asked != 0) {
        const Scene scene = asked == 1   ? Scene::kRun
                          : asked == 2   ? Scene::kHum
                          : asked == 3   ? Scene::kSearch
                                         : Scene::kSleep;  // then sleepy.gif until activity
        ESP_LOGI(TAG, "Idle scene asked by voice");
        scene_ = Scene::kNone;
        if (PlayScene(scene) && (scene == Scene::kRun || scene == Scene::kHum)) {
            last_random_ = scene;
        } else if (scene == Scene::kSleep && scene_ != Scene::kSleep) {
            scene_ = Scene::kSleeping;  // no idle_sleep.gif: straight to sleepy
            ShowFace("sleepy");
        }
        return;
    }
    if (scene_ == Scene::kSleeping) {
        return;  // sleepy.gif in a loop until there is activity
    }
    if (scene_ != Scene::kNone) {
        const bool done = gif_controller_ == nullptr || !gif_controller_->IsPlaying() ||
                          Since(now, scene_start_ms_) > kSceneTimeoutMs;
        if (!done) {
            return;
        }
        if (scene_ == Scene::kSleep) {
            scene_ = Scene::kSleeping;
            ShowFace("sleepy");
            return;
        }
        EndScene("neutral");
        next_random_ms_ = now + kT2GapMinMs + esp_random() % (kT3GapMaxMs - kT2GapMinMs + 1);
        return;
    }
    if (!latiddo_face_rules::IdleScenes(latiddo_face::GetRest())) {
        return;  // «En reposo, mostrar» (0.6.14): no idle scenes, no sleep but with the plain face
    }
    const uint32_t idle = Since(now, idle_since_ms_);
    if (idle >= kT5SleepMs) {
        ESP_LOGI(TAG, "Idle %u s: falling asleep", static_cast<unsigned>(idle / 1000));
        if (!PlayScene(Scene::kSleep)) {
            scene_ = Scene::kSleeping;  // no idle_sleep.gif: straight to sleepy
            ShowFace("sleepy");
        }
        return;
    }
    if (IdleHeld()) {
        return;
    }
    if (!search_done_ && idle >= kT4SearchMs) {
        search_done_ = true;
        PlayScene(Scene::kSearch);
        return;
    }
    if (idle >= kT1FirstSceneMs && static_cast<int32_t>(now - next_random_ms_) >= 0) {
        Scene next = last_random_ == Scene::kRun   ? Scene::kHum
                   : last_random_ == Scene::kHum   ? Scene::kRun
                   : (esp_random() & 1)            ? Scene::kRun
                                                   : Scene::kHum;
        if (PlayScene(next)) {
            last_random_ = next;
        } else {
            next_random_ms_ = now + kT2GapMinMs;
        }
    }
}

// ---------------------------------------------------------------- Claude notices

bool LatiddoDisplay::ServerTick() {
    const latiddo_server::View v = latiddo_server::GetView();
    if (!v.pending) {
        if (server_ui_.shown()) {
            server_ui_.Hide();
            Activity();  // back to what was under it, with a fresh idle count
        }
        return false;
    }
    if (!server_ui_.shown()) {
        ESP_LOGI(TAG, "«¿Cambiar de servidor?» on screen");
        Activity();  // stops any scene, wakes the screen
    }
    server_ui_.Show(lv_layer_top(), v.host, v.local, v.left_s);
    return true;
}

bool LatiddoDisplay::DrawTick() {
    // Only the screens that must win take a drawing away: the Wi-Fi setup, the activation code,
    // «No encuentro mi servidor», the travel mode, an alarm, a timer or reminder alert, «Reflejos»
    // («¿Cambiar de servidor?» and «Reflejos» return before this tick, on top of it)
    const LatiddoUi::Screen screen = ui_.screen();
    const bool allowed = screen != LatiddoUi::Screen::kWifi && screen != LatiddoUi::Screen::kActivation &&
                         screen != LatiddoUi::Screen::kNoServer && !latiddo_flight::Active() &&
                         Application::GetInstance().GetDeviceState() != kDeviceStateWifiConfiguring &&
                         !latiddo_alarms::Ringing() && !latiddo_reminders::AlertShown() && !latiddo_game::Active();
    bool woke = false;
    const bool on = latiddo_draw::Tick(allowed, &woke);
    if (woke) {
        Activity();  // stops any scene, wakes a dimmed screen
    }
    return on;
}

bool LatiddoDisplay::ClaudeTick() {
    using latiddo_claude_rules::kBlinkMs;
    const uint32_t now = NowMs();
    // In flight mode no Claude notice at all (they were forgotten, nothing comes without Wi-Fi)
    const bool flight = latiddo_flight::Active();
    const bool free = Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_ &&
                      ui_.screen() == LatiddoUi::Screen::kNone && !latiddo_focus::Active() && !flight;
    const bool face = free && latiddo_infos::Current() == latiddo_infos::Page::kNone;
    const bool dimmed = latiddo_power::Dimmed() && !flight;
    // "Claude te necesita" also in the Focus break (and its "¿Otro bloque?"), never in a block
    bool needs_free = free;
    if (!free && !flight && latiddo_focus::Active() && Application::GetInstance().GetDeviceState() == kDeviceStateIdle &&
        status_standby_ && ui_.screen() == LatiddoUi::Screen::kNone) {
        const latiddo_focus::Phase phase = latiddo_focus::GetView().phase;
        needs_free = phase == latiddo_focus::Phase::kBreak || phase == latiddo_focus::Phase::kBreakDone;
    }
    // The jump to the Claude screen only from the plain standby face (0.6.13): never over a habit's
    // notice, countdown or celebration, a timer / reminder alert, an idle scene, the game or the
    // travel menu (the Focus, a conversation and the info screens are out already: free and face)
    const bool rest = face && !habit_ui_.shown() && !latiddo_habits::AlertShown() &&
                      !latiddo_reminders::AlertShown() && !latiddo_game::Active() && scene_ == Scene::kNone &&
                      !latiddo_flight::TakesKeys();
    // Where «trabajando» may go (0.6.15): the face and the Claude screen, the double press's or the
    // standby one («En reposo, mostrar»: no info page open, so face is true under it); never over
    // Inicio, Reloj, the reminders or the habits
    using latiddo_claude_rules::Screen;
    const latiddo_infos::Page page = latiddo_infos::Current();
    const Screen screen = page == latiddo_infos::Page::kClaude ? Screen::kClaude
                          : page != latiddo_infos::Page::kNone ? Screen::kOther
                          : rest_shown_                        ? (rest_claude_ ? Screen::kClaude : Screen::kOther)
                                                               : Screen::kFace;
    const latiddo_claude::Tick t = latiddo_claude::DisplayTick(free, needs_free, face, dimmed, rest, screen);
    const auto& o = t.out;
    if (t.wake) {
        latiddo_activity::Notify("Claude notice");  // a usage notice waits for the dimmed screen
    }
    lv_obj_t* layer = lv_layer_top();

    // "Claude te necesita"
    if (o.needs_new) {
        ESP_LOGI(TAG, "Claude needs you: full screen");
        latiddo_infos::Close();
        claude_bright_ = true;
        claude_blink_ms_ = now;
        wink_until_ms_ = 0;
        Activity();
    }
    if (o.needs) {
        if (Since(now, claude_blink_ms_) >= kBlinkMs) {
            claude_blink_ms_ = now;
            claude_bright_ = !claude_bright_;
        }
        if (!claude_ui_.needs_shown()) {
            // Wi-Fi without power save while it is on screen: in standby upstream puts it in
            // WIFI_PS_MAX_MODEM (listen interval 10, the radio wakes about once a second), and
            // the bridge's next hook (working, done), the one that takes it away, would wait
            Application::GetInstance().Schedule(
                []() { Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE); });
        }
        claude_ui_.ShowNeeds(layer, claude_bright_);
        idle_since_ms_ = now;  // no scenes and no sleep under it
    } else if (claude_ui_.needs_shown()) {
        ESP_LOGI(TAG, "Claude needs you: off");
        claude_ui_.HideNeeds();
        // Standby's power save again (a conversation sets its own level)
        Application::GetInstance().Schedule([]() {
            if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
                Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
            }
        });
    }

    // The dot: a notice waits for the screen (blinks every half second)
    if (o.dot) {
        if (Since(now, claude_dot_ms_) >= 500) {
            claude_dot_ms_ = now;
            claude_dot_on_ = !claude_dot_on_;
        }
    } else {
        claude_dot_on_ = false;
    }
    claude_ui_.ShowDot(layer, claude_dot_on_);

    // "Listo": the wink of the existing face winking.gif (latiddo_claude_wink, its whole frame 21),
    // still, from the first instant, in the face's own image object (centred like the GIF). Whole
    // 240 x 240 like the GIF: a smaller image would leave the screen's white theme background around
    if (o.wink) {
        ESP_LOGI(TAG, "Claude Code done: wink");
        if (scene_ != Scene::kNone) {
            scene_ = Scene::kNone;
        }
        if (gif_controller_) {
            gif_controller_->Stop();
            gif_controller_.reset();
        }
        if (emoji_image_ != nullptr) {
            lv_image_set_src(emoji_image_, latiddo_face::Wink());  // with the eyes' colour (0.6.6)
            lv_obj_remove_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
        }
        wink_until_ms_ = now + latiddo_claude_rules::kWinkMs;
        if (wink_until_ms_ == 0) {
            wink_until_ms_ = 1;
        }
    }
    if (wink_until_ms_ != 0 && (static_cast<int32_t>(now - wink_until_ms_) >= 0 || !face)) {
        wink_until_ms_ = 0;
        if (face) {
            ESP_LOGI(TAG, "Wink ended: back to %s", app_emotion_.c_str());
            ShowFace(app_emotion_.c_str());
        }
    }

    // The bottom of the face: "listo" with the wink, else a usage notice for a moment, else
    // "trabajando"
    if (!t.bottom.empty()) {
        claude_notice_ = t.bottom;
        claude_notice_until_ms_ = now + latiddo_claude::kNoticeMs;
    }
    if (!claude_notice_.empty() && (static_cast<int32_t>(now - claude_notice_until_ms_) >= 0 || !face)) {
        claude_notice_.clear();
    }
    const bool listo = face && wink_until_ms_ != 0;
    // «En reposo, mostrar» (0.6.14): «Listo» and the bottom notices bring the face for their seconds
    face_notice_ = listo || (face && !claude_notice_.empty());
    if (face_notice_ && rest_shown_ && info_ui_.shown()) {
        ESP_LOGI(TAG, "Claude notice: the face over the standby screen");
        info_ui_.Clear();
        rest_shown_ = false;
    }
    const std::string bottom = !face                       ? std::string()
                               : listo                     ? std::string("Listo")
                               : !claude_notice_.empty()   ? claude_notice_
                                                           : std::string();
    claude_ui_.ShowBottom(layer, o.needs || confirm_shown_ ? std::string() : bottom, listo);
    // «Claude Code trabajando» as the Pulse (0.6.14): its own line at the very bottom, with the dot
    // 0.6.15: the automatic turns do not count; with one session its project, with more «2 trabajando»;
    // on the face and on the Claude screen (o.working says where: Screen)
    claude_ui_.ShowWorking(layer, bottom.empty() && o.working && !o.needs && !confirm_shown_,
                           t.working_count, t.working_project);
    // «Mostrar Claude cuando cambie el uso»: not with Claude already the standby screen (nor its beep)
    const bool jump = t.jump && latiddo_face_rules::JumpWanted(latiddo_face::GetRest());
    if (o.sound != latiddo_claude::Sound::kNone && (jump || !t.jump || o.sound != latiddo_claude::Sound::kBeep)) {
        latiddo_claude::Play(o.sound);
    }
    if (jump) {
        latiddo_infos::ShowClaude(latiddo_claude::kJumpMs);
    }
    const bool claude_on = o.needs || wink_until_ms_ != 0;
    if (claude_on) {
        // A Claude notice on screen counts as activity: on battery the screen is not dimmed under
        // it (dimming stops LVGL: the blink would freeze, and this tick too, so the notice could
        // not go). When it goes, the idle count starts again and the power save is as always.
        latiddo_power::WakeUp();
    }
    return claude_on;
}

// ---------------------------------------------------------------- «Reflejos» (0.6.8)

// While it is on, its own LVGL timer runs GameTick every 20 ms (0.6.13): the lights come on and go
// out on time (the idle tick, every 250 ms, made them up to a quarter of a second late)
constexpr uint32_t kGameTickMs = 20;

void LatiddoDisplay::GameTimerCb(lv_timer_t* timer) {
    static_cast<LatiddoDisplay*>(lv_timer_get_user_data(timer))->GameTick();
}

bool LatiddoDisplay::GameTick() {
    const bool free = Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_ &&
                      ui_.screen() == LatiddoUi::Screen::kNone && !latiddo_reminders::AlertShown() &&
                      !latiddo_flight::Active() && !latiddo_focus::Active() && !habit_ui_.shown() &&
                      !claude_ui_.needs_shown();
    const latiddo_game_rules::View v = latiddo_game::Tick(free);
    if (v.state == latiddo_game_rules::State::kOff) {
        if (game_timer_ != nullptr) {
            lv_timer_delete(game_timer_);  // also from its own callback (LVGL allows it)
            game_timer_ = nullptr;
        }
        if (game_ui_.shown()) {
            game_ui_.Hide();
            Activity();  // the face again, the idle count from here
        }
        return false;
    }
    if (game_timer_ == nullptr) {
        game_timer_ = lv_timer_create(GameTimerCb, kGameTickMs, this);
    }
    if (!game_ui_.shown()) {
        latiddo_infos::Close();
        scene_ = Scene::kNone;
        ShowFace(app_emotion_.c_str());  // under it, the face of standby
    }
    const bool go_now = v.state == latiddo_game_rules::State::kGo && !v.shown;
    if (game_ui_.shown() && v.seq != game_seq_ && !go_now && game_ui_.SetLights(v)) {
        // one more light (0.6.13): only its circle, and on the panel now (no screen made again)
        game_seq_ = v.seq;
        lv_refr_now(nullptr);
    } else if (!game_ui_.shown() || v.seq != game_seq_ || go_now) {
        game_ui_.Show(lv_layer_top(), v, MenuKeys());
        game_seq_ = v.seq;
        if (go_now) {
            lv_refr_now(nullptr);  // the lights out on the panel now: the time runs from here
            latiddo_game::Shown();
        }
    }
    Activity();
    return true;
}

// ---------------------------------------------------------------- habits

bool LatiddoDisplay::HabitTick() {
    const auto& app = Application::GetInstance();
    bool free = app.GetDeviceState() == kDeviceStateIdle && status_standby_ &&
                ui_.screen() == LatiddoUi::Screen::kNone && !claude_ui_.needs_shown() && wink_until_ms_ == 0 &&
                !latiddo_reminders::AlertShown() && !latiddo_flight::Busy() && !latiddo_flight::TakesKeys();
    if (free && latiddo_focus::Active()) {
        // never over a Focus block; its break is free time (as for «Claude te necesita»)
        const latiddo_focus::Phase phase = latiddo_focus::GetView().phase;
        free = phase == latiddo_focus::Phase::kBreak || phase == latiddo_focus::Phase::kBreakDone;
    }
    const latiddo_habits::Alert a = latiddo_habits::DisplayTick(free, latiddo_power::Dimmed());
    if (a.wake) {
        latiddo_activity::Notify("habit notice");  // the notice waits for the dimmed screen
    }
    lv_obj_t* layer = lv_layer_top();
    using Mode = latiddo_habits::Alert::Mode;
    if (a.beep) {
        // a new notice, or a habit's countdown that ended: the soft beep (popup)
        latiddo_activity::Notify("habit notice");
        if (!latiddo_silence::Muted()) {
            latiddo_claude::Play(latiddo_claude::Sound::kBeep);
        } else {
            ESP_LOGI(TAG, "Habit: silence or travel mode, no beep");
        }
    }
    if (a.mode != Mode::kNone) {
        if (a.mode == Mode::kNotice && !habit_ui_.shown()) {
            ESP_LOGI(TAG, "Habit notice «%s» (%s)", a.name.c_str(), a.time.c_str());
            latiddo_infos::Close();
        }
        switch (a.mode) {
            case Mode::kNotice: {
                LatiddoHabitUi::Notice n;
                n.name = a.name;
                n.time = a.time;
                n.snoozed = a.snoozed;
#if CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
                n.vol_keys = true;  // PWR / VOL+ / VOL- (latiddo_buttons)
#endif
                n.kind = static_cast<int>(a.kind);
                n.progress = a.progress;
                n.goal = a.goal;
                habit_ui_.ShowAlert(layer, n, a.seq);
                break;
            }
            case Mode::kCelebrate:
                habit_ui_.ShowCelebration(layer, a.name, a.headline, a.all_done, a.streak, a.seq);
                break;
            default:
                habit_ui_.ShowTimer(layer, a.name, a.left_s, a.total_s);
                break;
        }
        latiddo_power::WakeUp();  // never dimmed under it
        const uint32_t now = NowMs();
        idle_since_ms_ = now;
        next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
        if (scene_ != Scene::kNone) {
            EndScene(app_emotion_.c_str());
        }
        return true;
    }
    if (habit_ui_.shown()) {
        habit_ui_.Hide();
    }
    return false;
}

// ---------------------------------------------------------------- flight mode

void LatiddoDisplay::HideFlight() {
    flight_ui_.HideBand();
    flight_ui_.HideNotice();
    flight_ui_.HideBreath();
    flight_ui_.HideAnchor();
    flight_ui_.HideGuide();
    flight_ui_.HideTurbulence();
    flight_ui_.HideAsk();
    flight_menu_.Hide();
    flight_shown_ = false;
    flight_face_.clear();
}

void LatiddoDisplay::ShowFlightMenu(const latiddo_flight::View& v) {
    using latiddo_flight_rules::Menu;
    LatiddoMenuView m;
    m.icon = v.menu_kind == Menu::kConfirmExit || v.menu_kind == Menu::kLandingAsk ? LatiddoMenuView::Icon::kNone
                                                                                  : LatiddoMenuView::Icon::kPlane;
    m.status_color = v.menu_kind == Menu::kConfirmExit || v.menu_kind == Menu::kLandingAsk ? LatiddoMenuUi::kAmber
                                                                                         : LatiddoFlightUi::kCyan;
    m.status = v.status;
    m.approx = v.menu_kind == Menu::kFlying && v.approx && v.left_s > 0;
    m.progress = v.menu_kind == Menu::kFlying ? v.progress : -1;
    m.items = v.items;
    m.nav = v.nav;
    m.keys = MenuKeys();
    flight_menu_.Show(lv_screen_active(), m);
}

bool LatiddoDisplay::FlightTick() {
    const latiddo_flight::View v = latiddo_flight::GetView();
    const bool active = v.phase != latiddo_flight::Phase::kOff;
    // «¿Activar?» (the 5 clicks): its menu, before the travel mode itself
    if (v.asking && v.menu && FocusScreenFree()) {
        ShowFlightMenu(v);
        const uint32_t now = NowMs();
        idle_since_ms_ = now;
        next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
        return true;
    }
    if (!active) {
        flight_menu_.Hide();
        if (flight_shown_) {
            HideFlight();
        }
        if (flight_on_) {
            flight_on_ = false;
            if (FocusScreenFree()) {
                ESP_LOGI(TAG, "Flight mode off: standby screen back");
                app_emotion_ = "neutral";
                ShowFace("neutral");
                SetBar(BarText().c_str());
                Activity();
            }
        }
        return false;
    }
    flight_on_ = true;
    if (!FocusScreenFree()) {
        if (flight_shown_) {
            HideFlight();  // an alert (a reminder...): the flight screen comes back afterwards
        }
        return true;
    }
    // No idle scenes and no sleep in flight mode: the idle count stays at zero (the power save
    // still dims the screen on battery: its own count)
    const uint32_t now = NowMs();
    idle_since_ms_ = now;
    next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
    search_done_ = false;
    scene_ = Scene::kNone;
    if (!flight_shown_) {
        ESP_LOGI(TAG, "Flight screen on");
        flight_shown_ = true;
    }
    lv_obj_t* screen = lv_screen_active();

    // The calm face (under the menu); the happy one under the congratulation (0.6.5)
    const char* face = v.celebrate ? "bloque_hecho" : "descanso";
    if (flight_face_ != face) {
        if (!ShowFace(face)) {
            ESP_LOGW(TAG, "Flight face %s not available", face);
        }
        flight_face_ = face;
    }

    // The full screens, one at a time: the take-off / the landing step by step, «Anclarme»,
    // «Turbulencia», the breathing (also a step's breaths)
    const int full = v.guide ? 1 : v.anchor >= 0 ? 3 : v.turbulence >= 0 ? 4 : v.breathing ? 5 : 0;
    if (full != 1) flight_ui_.HideGuide();
    if (full != 3) flight_ui_.HideAnchor();
    if (full != 4) flight_ui_.HideTurbulence();
    if (full != 5) flight_ui_.HideBreath();
    switch (full) {
        case 1: flight_ui_.ShowGuide(screen, v.guide_kind, v.guide_step, v.countdown); break;
        case 3: flight_ui_.ShowAnchor(screen, v.anchor, v.anchor_left); break;
        case 4: flight_ui_.ShowTurbulence(screen, v.turbulence); break;
        case 5: flight_ui_.ShowBreath(screen, v.rhythm, v.breath_ms, v.breath_total_s, v.breath_step); break;
        default: break;
    }

    // Under no full screen of its own: the congratulation (the happy face, its words at the bottom,
    // for a few seconds) or the menu
    if (full != 0) {
        flight_ui_.HideBand();
        flight_menu_.Hide();
    } else if (v.celebrate) {
        flight_menu_.Hide();
        const latiddo_flight_rules::Celebration c = latiddo_flight_rules::CelebrationOf(v.celebrate_kind);
        flight_ui_.ShowBand(screen, LatiddoFlightUi::Band{c.title, c.text, -1});
    } else {
        flight_ui_.HideBand();
        if (v.menu) {
            ShowFlightMenu(v);
        }
    }

    // The top bar, unless a notification (volume...) is on it right now
    const std::string bar = BarText();
    if (static_cast<int32_t>(now - notification_until_ms_) >= 0 && status_label_ != nullptr &&
        FitBar(status_label_, bar) != lv_label_get_text(status_label_)) {
        SetBar(bar.c_str());
    }
    return true;
}

// ---------------------------------------------------------------- Focus mode

std::string LatiddoDisplay::BarText() const {
    std::string title;
    return FocusOwnsBar(&title) ? title : WithSilence(StandbyBarText());
}

bool LatiddoDisplay::FocusScreenFree() const {
    return Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_ &&
           ui_.screen() == LatiddoUi::Screen::kNone;
}

// The top bar shows the Focus title in standby, unless there is no Wi-Fi or a connection error
// (those messages stay)
bool LatiddoDisplay::FocusOwnsBar(std::string* title) const {
    if (!latiddo_focus::Active() || ui_.screen() != LatiddoUi::Screen::kNone || network_error_shown_ ||
        !WifiUp()) {
        return false;
    }
    *title = FocusTitleWithSilence(latiddo_focus::GetView().title);
    return !title->empty();
}

void LatiddoDisplay::CreateFocusBand() {
    if (focus_band_ != nullptr) {
        return;
    }
    focus_band_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(focus_band_);
    lv_obj_set_size(focus_band_, LV_HOR_RES, LV_VER_RES - kFocusBandY);
    lv_obj_set_pos(focus_band_, 0, kFocusBandY);
    lv_obj_set_style_bg_color(focus_band_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(focus_band_, LV_OPA_COVER, 0);  // hides the bottom message behind it
    lv_obj_remove_flag(focus_band_, LV_OBJ_FLAG_SCROLLABLE);

    focus_big_ = lv_label_create(focus_band_);  // the question
    lv_obj_set_width(focus_big_, LV_HOR_RES);
    lv_obj_set_style_text_align(focus_big_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(focus_big_, kFocusQuestionFont, 0);
    lv_label_set_text(focus_big_, "");
    lv_obj_set_pos(focus_big_, 0, kFocusQuestionY);

    // The countdown "MM:SS", one label per character in a fixed cell (the widest digit), so the
    // text does not move sideways when the digits change (Montserrat digits are not all as wide)
    int cell = 0;
    for (uint32_t c = '0'; c <= '9'; c++) {
        cell = std::max<int>(cell, lv_font_get_glyph_width(kFocusTimeFont, c, 0));
    }
    const int colon = lv_font_get_glyph_width(kFocusTimeFont, ':', 0);
    int x = (LV_HOR_RES - (4 * cell + colon)) / 2;
    for (int k = 0; k < 5; k++) {
        const int w = k == 2 ? colon : cell;
        focus_chars_[k] = lv_label_create(focus_band_);
        lv_label_set_long_mode(focus_chars_[k], LV_LABEL_LONG_CLIP);
        lv_obj_set_width(focus_chars_[k], w);
        lv_obj_set_style_text_align(focus_chars_[k], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(focus_chars_[k], kFocusTimeFont, 0);
        lv_label_set_text(focus_chars_[k], k == 2 ? ":" : "0");
        lv_obj_set_pos(focus_chars_[k], x, kFocusTextY);
        x += w;
    }
    ESP_LOGI(TAG, "Focus countdown: digit cell %d px, colon %d px", cell, colon);

    focus_track_ = lv_obj_create(focus_band_);
    lv_obj_remove_style_all(focus_track_);
    lv_obj_set_size(focus_track_, kFocusBarW, kFocusBarH);
    lv_obj_set_pos(focus_track_, (LV_HOR_RES - kFocusBarW) / 2, kFocusBarY);
    lv_obj_set_style_radius(focus_track_, kFocusBarH / 2, 0);
    lv_obj_set_style_bg_opa(focus_track_, LV_OPA_30, 0);  // the colour, faint
    lv_obj_remove_flag(focus_track_, LV_OBJ_FLAG_SCROLLABLE);

    focus_fill_ = lv_obj_create(focus_track_);
    lv_obj_remove_style_all(focus_fill_);
    lv_obj_set_size(focus_fill_, 0, kFocusBarH);
    lv_obj_set_pos(focus_fill_, 0, 0);
    lv_obj_set_style_radius(focus_fill_, kFocusBarH / 2, 0);
    lv_obj_set_style_bg_opa(focus_fill_, LV_OPA_COVER, 0);

    lv_obj_add_flag(focus_band_, LV_OBJ_FLAG_HIDDEN);
}

// The Focus face. bloque_hecho.gif is a one-pass GIF: it plays once per finished block; drawn again
// later (after a conversation or an alert) it stays still on its first frame (the heart at rest).
void LatiddoDisplay::ApplyFocusFace(const latiddo_focus::View& v) {
    const bool played = v.face_once && focus_played_seq_ == v.face_seq;
    if (!ShowFace(v.face)) {
        ESP_LOGW(TAG, "Focus face %s not available", v.face);
    }
    if (v.face_once) {
        if (played) {
            if (gif_controller_ != nullptr) {
                gif_controller_->Pause();  // Start() already drew frame 0
            }
        } else {
            focus_played_seq_ = v.face_seq;
        }
    }
    focus_face_ = v.face;
    focus_face_seq_ = v.face_seq;
    ESP_LOGI(TAG, "Focus face %s%s", v.face, played ? " (still: already played)" : "");
}

void LatiddoDisplay::UpdateFocusBand(const latiddo_focus::View& v) {
    const uint32_t colour = v.cyan ? kFocusCyan : kBarAmber;
    std::string text;
    int kind;
    int fill_w = -1;  // -1: no progress bar
    if (!v.prompt.empty()) {
        text = v.prompt;
        kind = 1;
    } else {
        const int64_t left_us = v.end_us - esp_timer_get_time();
        const int left = left_us <= 0 ? 0 : static_cast<int>((left_us + 999999) / 1000000);
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d", left / 60, left % 60);
        text = buf;
        kind = 0;
        if (v.total_us > 0) {
            const int64_t done_us =
                std::clamp<int64_t>(v.total_us - std::max<int64_t>(left_us, 0), 0, v.total_us);
            fill_w = static_cast<int>(done_us * kFocusBarW / v.total_us);
        }
    }
    if (kind != focus_text_kind_) {
        focus_text_kind_ = kind;
        focus_text_.clear();  // set the new text below
        if (kind == 0) {
            lv_obj_add_flag(focus_big_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(focus_big_, LV_OBJ_FLAG_HIDDEN);
        }
        for (lv_obj_t* c : focus_chars_) {
            if (kind == 0) {
                lv_obj_remove_flag(c, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    if (v.cyan != focus_cyan_ || focus_text_.empty()) {
        focus_cyan_ = v.cyan;
        lv_obj_set_style_text_color(focus_big_, lv_color_hex(colour), 0);
        for (lv_obj_t* c : focus_chars_) {
            lv_obj_set_style_text_color(c, lv_color_hex(colour), 0);
        }
        lv_obj_set_style_bg_color(focus_track_, lv_color_hex(colour), 0);
        lv_obj_set_style_bg_color(focus_fill_, lv_color_hex(colour), 0);
    }
    if (text != focus_text_) {
        if (kind == 0 && text.size() == 5) {
            for (int k = 0; k < 5; k++) {
                if (focus_text_.size() != 5 || focus_text_[k] != text[k]) {
                    const char one[2] = {text[k], '\0'};
                    lv_label_set_text(focus_chars_[k], one);
                }
            }
        } else {
            lv_label_set_text(focus_big_, text.c_str());
        }
        focus_text_ = text;
    }
    if (fill_w != focus_fill_w_) {
        if (fill_w < 0) {
            lv_obj_add_flag(focus_track_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(focus_track_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_width(focus_fill_, fill_w);
        }
        focus_fill_w_ = fill_w;
    }
}

void LatiddoDisplay::HideFocus(bool still_active) {
    if (focus_band_ != nullptr) {
        lv_obj_add_flag(focus_band_, LV_OBJ_FLAG_HIDDEN);
    }
    focus_shown_ = false;
    focus_face_.clear();
    focus_text_.clear();
    focus_text_kind_ = -1;
    focus_fill_w_ = -1;
    if (!still_active && FocusScreenFree()) {
        ESP_LOGI(TAG, "Focus off: standby screen back");
        app_emotion_ = "neutral";
        ShowFace("neutral");
        SetBar(BarText().c_str());
        Activity();
    }
}

// ---------------------------------------------------------------- still face (battery)

bool LatiddoDisplay::StillTick() {
    const bool still = latiddo_power::FaceStill();
    if (still) {
        if (gif_controller_ != nullptr && gif_controller_->IsPlaying()) {
            gif_controller_->Pause();
            gif_paused_ = true;
            ESP_LOGI(TAG, "Dimmed: face still");
        }
        // No scenes: the idle count stays where it is (the power save keeps the sleepy face)
        scene_ = Scene::kNone;
        return true;
    }
    if (gif_paused_) {
        gif_paused_ = false;
        if (gif_controller_ != nullptr) {
            gif_controller_->Resume();
        }
    }
    return false;
}

// ---------------------------------------------------------------- info screens

bool LatiddoDisplay::InfoTick() {
    const latiddo_infos::Page page = latiddo_infos::Current();
    const bool free = Application::GetInstance().GetDeviceState() == kDeviceStateIdle && status_standby_ &&
                      ui_.screen() == LatiddoUi::Screen::kNone && !latiddo_focus::Active() &&
                      !latiddo_flight::Busy() && !latiddo_flight::TakesKeys();
    // The shopping list (0.6.16) and the «Portal» card (0.6.18) also during the conversation: it is
    // what the user just asked for. Never over a full screen, the Focus or the flight's screens.
    const bool page_free = page == latiddo_infos::Page::kShopping || page == latiddo_infos::Page::kPortal
                               ? ui_.screen() == LatiddoUi::Screen::kNone && !latiddo_focus::Active() &&
                                     !latiddo_flight::Busy() && !latiddo_flight::TakesKeys()
                               : free;
    if (page != latiddo_infos::Page::kNone && !page_free) {
        latiddo_infos::Close();  // a conversation, an alert, the Focus...: the face at once
    }
    // the shopping list opened in standby, or left fixed after its conversation: «Latido» closes it
    latiddo_infos::ShoppingTick(Application::GetInstance().GetDeviceState() == kDeviceStateIdle);
    // «En reposo, mostrar» (0.6.14): with nothing opened, the chosen screen instead of the face
    using latiddo_face_rules::RestView;
    RestView rest = RestView::kNone;
    if (page == latiddo_infos::Page::kNone && free) {
        const uint32_t ms = NowMs();
        latiddo_info_data::Claude c;
        latiddo_face_rules::RestState s;
        s.rest = latiddo_face::GetRest();
        s.has_claude = latiddo_infos::GetClaude(&c);
        s.free = true;
        s.flight = latiddo_flight::Active();
        s.face_busy = face_notice_ || face_until_ms_ != 0 || latiddo_face::HasRequest() || confirm_shown_ ||
                      static_cast<int32_t>(ms - notification_until_ms_) < 0;
        rest = latiddo_face_rules::RestViewNow(s);
    }
    if ((page == latiddo_infos::Page::kNone && rest == RestView::kNone) ||
        !(page != latiddo_infos::Page::kNone ? page_free : free)) {
        if (info_ui_.shown()) {
            ESP_LOGI(TAG, "Info screen off");
            info_ui_.Clear();
        }
        rest_shown_ = false;
        rest_claude_ = false;
        return false;
    }
    // On screen: the idle count stays at zero (no scenes, no sleep under it)
    const uint32_t now = NowMs();
    idle_since_ms_ = now;
    next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
    search_done_ = false;
    if (scene_ != Scene::kNone) {
        EndScene(app_emotion_.c_str());
    }
    if (page != latiddo_infos::Page::kNone) {
        rest_shown_ = false;
        ShowInfoPage(page, false);
    } else {
        if (!rest_shown_) {
            ESP_LOGI(TAG, "Standby screen: %s", latiddo_face_rules::RestId(latiddo_face::GetRest()));
        }
        rest_shown_ = true;
        rest_claude_ = rest == RestView::kClaude;
        ShowInfoPage(rest == RestView::kClaude ? latiddo_infos::Page::kClaude : latiddo_infos::Page::kHome,
                     rest == RestView::kClock);
    }
    return true;
}

// The view of the current page from the data (LVGL task: only thread-safe sources), drawn by
// LatiddoInfoUi only when it changed (the clock every minute, the Claude age...)
void LatiddoDisplay::ShowInfoPage(latiddo_infos::Page page, bool clock_only) {
    if (page != latiddo_infos::Page::kClaude) {
        // «trabajando» only on the face and the Claude screen (0.6.15): away at once, not a tick later
        claude_ui_.ShowWorking(lv_layer_top(), false);
    }
    using namespace latiddo_info_data;
    lv_obj_t* screen = lv_screen_active();
    const time_t now = time(nullptr);
    const bool clock = latiddo_clock::IsValid();
    latiddo_info_data::Claude claude;
    const bool has_claude = latiddo_infos::GetClaude(&claude);
    const int64_t mono = latiddo_infos::MonoSeconds();
    switch (page) {
        case latiddo_infos::Page::kHome: {
            LatiddoInfoHome v;
            latiddo_infos::City city;
            if (clock_only) {
                // «Reloj»: the clock and the date only, centred
            } else if (latiddo_infos::GetCity(&city)) {
                v.city = city.name;
            } else {
                // no city and the zone «Automática»: Spain's time, perhaps not the user's
                v.city_hint = latiddo_clock::GetZone().setting == "auto";
            }
            v.wifi = network_label_ != nullptr ? lv_label_get_text(network_label_) : "";
            v.battery = battery_label_ != nullptr ? lv_label_get_text(battery_label_) : "";
            if (clock) {
                const std::string hm = Clock(now);  // "20:31"
                v.hours = hm.substr(0, 2);
                v.minutes = hm.substr(3, 2);
                v.date = NumericDate(now);
                v.day = ShortDay(now);
            } else {
                v.date = "Esperando la hora...";
            }
            Weather w;
            int64_t age = 0;
            if (!v.city.empty() && latiddo_infos::GetWeather(&w, &age)) {
                static const lv_image_dsc_t* const kIcons[] = {
                    &latiddo_wx_sun,   &latiddo_wx_moon, &latiddo_wx_partly_day, &latiddo_wx_partly_night,
                    &latiddo_wx_cloud, &latiddo_wx_fog,  &latiddo_wx_rain,       &latiddo_wx_snow,
                    &latiddo_wx_thunder};
                v.weather = true;
                v.icon = kIcons[static_cast<int>(IconFor(w.code, w.day))];
                v.state = ShortWord(w.code);
                v.max = w.has_max ? "Máx " + Degrees(w.max) : "";
                v.feels = w.has_feels ? "Sensación " + Degrees(w.feels) : "";
                v.temp = Degrees(w.temp);
                v.temp_fill = static_cast<int>((w.temp + 10.0) * 2.0);  // -10..40 °C -> 0..100
                if (w.has_humidity) {
                    v.hum = std::to_string(w.humidity) + " %";
                    v.hum_fill = w.humidity;
                }
            }
            v.claude = has_claude && !clock_only ? claude.session : -1;
            info_ui_.ShowHome(screen, v);
            break;
        }
        case latiddo_infos::Page::kReminder: {
            const latiddo_infos::NextReminder r = latiddo_infos::Reminder();
            LatiddoInfoReminder v;
            v.any = r.any;
            if (r.any) {
                v.time = Clock(static_cast<time_t>(r.at));
                v.text = r.text;
                v.day = DayWord(static_cast<time_t>(r.at), now);
                v.more = r.more > 0 ? "y " + std::to_string(r.more) + " más" : "";
            }
            info_ui_.ShowReminder(screen, v);
            break;
        }
        case latiddo_infos::Page::kHabits: {
            const latiddo_habits::Page h = latiddo_habits::GetPage();
            LatiddoInfoHabits v;
            v.clock = h.clock;
            v.due = h.due;
            v.done = h.done;
            v.streak = h.streak;
            v.left = h.left;
            info_ui_.ShowHabits(screen, v);
            break;
        }
        case latiddo_infos::Page::kHabitList: {
            const latiddo_habits::Page h = latiddo_habits::GetPage();
            LatiddoInfoHabitList v;
            for (const auto& r : h.rows) {
                v.rows.push_back({r.name, r.detail, r.done, r.skipped});
            }
            info_ui_.ShowHabitList(screen, v);
            break;
        }
        case latiddo_infos::Page::kClaude: {
            if (!has_claude) {
                info_ui_.Clear();
                break;
            }
            LatiddoInfoClaude v;
            v.live = Live(claude, mono);
            v.age = v.live ? "" : Ago(claude, mono);
            v.session = claude.session;
            v.week = claude.week;
            v.session_reset = Countdown(SessionLeft(claude, mono));  // "1h 05m" (0.6.14; before "1 h 05")
            v.week_reset = WeekReset(claude, mono);  // "3d 16h" (0.6.14; before "lun 02:00")
            v.week_when = claude.week_reset;         // "lun 02:00", small over it
            v.fable = claude.fable;
            info_ui_.ShowClaude(screen, v);
            break;
        }
        case latiddo_infos::Page::kShopping: {
            const latiddo_shopping::View s = latiddo_shopping::GetView();
            LatiddoInfoShopping v;
            v.title = s.title;
            v.note = s.note;
            v.empty = s.empty;
            v.hint = s.hint;
            for (const auto& r : s.rows) {
                v.rows.push_back({r.text, r.store, r.mark});
            }
            info_ui_.ShowShopping(screen, v);
            break;
        }
        case latiddo_infos::Page::kPortal: {
            const latiddo_infos::PortalView p = latiddo_infos::Portal();
            LatiddoInfoPortal v;
            v.url = "http://" + p.ip + "/";
            v.ip = p.ip;
            v.name = p.name;
            info_ui_.ShowPortal(screen, v);
            break;
        }
        case latiddo_infos::Page::kNone:
            info_ui_.Clear();
            break;
    }
}

// Every idle tick (and from SetStatus / SetEmotion when standby comes back). Draws the Focus while
// it is on and the screen is free; true while a Focus is on (visible or not).
bool LatiddoDisplay::FocusTick() {
    const latiddo_focus::View v = latiddo_focus::GetView();
    const bool active = v.phase != latiddo_focus::Phase::kOff;
    if (!active || !FocusScreenFree()) {
        if (focus_shown_) {
            HideFocus(active);
        }
        return active;
    }
    // No idle scenes and no sleep during the Focus: the idle count stays at zero
    const uint32_t now = NowMs();
    idle_since_ms_ = now;
    next_random_ms_ = now + latiddo_idle::kT1FirstSceneMs;
    search_done_ = false;
    scene_ = Scene::kNone;

    if (!focus_shown_) {
        ESP_LOGI(TAG, "Focus screen on");
        lv_obj_remove_flag(focus_band_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(focus_band_);
        focus_shown_ = true;
    }
    if (focus_face_ != v.face || focus_face_seq_ != v.face_seq) {
        ApplyFocusFace(v);
    }
    UpdateFocusBand(v);

    // The title in the top bar, unless a notification (volume...) is on it right now
    std::string title;
    if (static_cast<int32_t>(now - notification_until_ms_) >= 0 && FocusOwnsBar(&title) &&
        status_label_ != nullptr && FitBar(status_label_, title) != lv_label_get_text(status_label_)) {
        SetBar(title.c_str());
    }
    return true;
}
