#ifndef LATIDDO_INFO_UI_H
#define LATIDDO_INFO_UI_H

// The info screens of the double press (latiddo_infos): Inicio, Próximo recordatorio and
// Claude, 240x240, black, large type. Plain LVGL only (no ESP-IDF): the same code renders the
// previews on the PC (tools/ui-preview/info_screens.cc). The views are plain texts and numbers,
// already worked out by the caller (latiddo_info_data); a Show* call with the same view as the
// one on screen does nothing, so it can be called on every tick.

#include <string>
#include <vector>

#include <lvgl.h>

LV_IMAGE_DECLARE(latiddo_wx_sun);
LV_IMAGE_DECLARE(latiddo_wx_moon);
LV_IMAGE_DECLARE(latiddo_wx_partly_day);
LV_IMAGE_DECLARE(latiddo_wx_partly_night);
LV_IMAGE_DECLARE(latiddo_wx_cloud);
LV_IMAGE_DECLARE(latiddo_wx_fog);
LV_IMAGE_DECLARE(latiddo_wx_rain);
LV_IMAGE_DECLARE(latiddo_wx_snow);
LV_IMAGE_DECLARE(latiddo_wx_thunder);
LV_IMAGE_DECLARE(latiddo_claude_warning);   // latiddo_claude_images.c (tools/gen_claude_images.py)
LV_IMAGE_DECLARE(latiddo_claude_wink);
LV_FONT_DECLARE(latiddo_font_claude_bold_60);  // the bold "Claude" (tools/gen_claude_font.py)

struct LatiddoInfoFonts {
    const lv_font_t* clock;  // 7-segment digits and ':' (latiddo_font_segments_52)
    const lv_font_t* big;    // 40 px with '°' and LV_SYMBOL_BELL (lv_font_montserrat_40)
    const lv_font_t* pct;    // 26 px, digits and '%' (latiddo_font_pct_26)
    const lv_font_t* bold;   // 17 px bold, reset times (latiddo_font_bold_17)
    const lv_font_t* text;   // 16 px text with accents, '·' and '°'
    const lv_font_t* title;  // 20 px text with accents
    const lv_font_t* large;  // 30 px text with accents (the city)
    const lv_font_t* icons;  // the board's status icons (Wi-Fi, battery)
};

// Inicio, in the style of the Latiddo Pulse's home screen
struct LatiddoInfoHome {
    std::string city;                    // "" (no city)
    std::string wifi, battery;           // status icons (glyphs of fonts.icons), may be ""
    std::string hours, minutes;          // "20", "31"; both "" while the clock is not set
    std::string date;                    // "20/11/2026" ("Esperando la hora..." without clock)
    std::string day;                     // "vie"
    // Weather (city and data): icon, state label, "Máx", "Sensación" and the two bars. Without
    // it, the clock and the date are centred.
    bool weather = false;
    const lv_image_dsc_t* icon = nullptr;
    std::string state;                   // "Nubes"
    std::string max;                     // "Máx 18°", "" unknown
    std::string feels;                   // "Sensación 10°", "" unknown
    std::string temp;                    // "14°"
    int temp_fill = 0;                   // TEMP bar, 0-100 (-10..40 °C)
    std::string hum;                     // "81 %", "" unknown (empty bar)
    int hum_fill = 0;                    // HUM bar, 0-100
    int claude = -1;                     // session %, -1: no Claude line
    // No city and the zone «Automática»: the time may be another country's (Spain's by default).
    // Two lines in amber under the date: «Pon tu ciudad en Ajustes / para tener la hora bien».
    bool city_hint = false;
    bool operator==(const LatiddoInfoHome&) const = default;
};

struct LatiddoInfoReminder {
    bool any = false;                    // false: «Sin recordatorios»
    std::string time;                    // "18:30"
    std::string text;
    std::string day;                     // "hoy", "mañana", "vie 27/11"
    std::string more;                    // "y 2 más", ""
    bool operator==(const LatiddoInfoReminder&) const = default;
};

struct LatiddoInfoClaude {
    bool live = true;                    // "● en vivo", else `age` in grey
    std::string age;                     // "hace 12 min"
    int session = 0;
    int week = 0;
    // Under each ring, as the Pulse (0.6.14): a small line and the countdown big
    std::string session_reset;           // "1h 05m", "45m" (latiddo_info_data::Countdown), "" unknown; small «se reinicia en»
    std::string week_reset;              // "3d 16h" (an old bridge: "lun 02:00"), "" unknown
    std::string week_when;               // small over it: "lun 02:00" (the day and time of the reset), "" unknown
    int fable = -1;                      // -1: no Fable line
    bool operator==(const LatiddoInfoClaude&) const = default;
};

// Hábitos: today's complete / due in an amber ring, «Te quedan 2» or «¡Todo hecho!» under it, the
// streak in a lighter amber
struct LatiddoInfoHabits {
    bool clock = true;                   // false: «Esperando la hora...»
    int due = 0;                         // 0: «Hoy no toca ninguno»
    int done = 0;
    int streak = 0;
    std::string left;                    // «Te quedan 2», «¡Todo hecho!»
    bool operator==(const LatiddoInfoHabits&) const = default;
};
// Hoy: today's habits, one per row, with a ✓ when complete and their progress or time
struct LatiddoInfoHabitList {
    struct Row {
        std::string name;
        std::string detail;              // "3/8", "20 min", "09:00", "hoy no", ""
        bool done = false;
        bool skipped = false;            // «hoy no»: all in grey
        bool operator==(const Row&) const = default;
    };
    std::vector<Row> rows;
    bool operator==(const LatiddoInfoHabitList&) const = default;
};

// «Portal» (0.6.18): «¿cuál es tu IP?» shows a QR to open the portal from the phone by its IP (no
// name lookup, so it also works when the Latiddo is on battery), the IP and the name
struct LatiddoInfoPortal {
    std::string url;                     // in the QR: "http://192.168.1.115/"
    std::string ip;                      // large: "192.168.1.115"
    std::string name;                    // small: "latiddo-a1b2.local"
    bool operator==(const LatiddoInfoPortal&) const = default;
};

// The shopping list (0.6.16, latiddo_shopping): for a few seconds after a voice change or question
struct LatiddoInfoShopping {
    struct Row {
        std::string text;
        std::string store;               // on the right, muted ("" none)
        int mark = 0;                    // 0 plain, 1 added (amber «+»), 2 removed (crossed out), 3 moved (amber), 4 muted,
                                         // 5 a store's name (0.6.22: the whole list, in pages)
        bool operator==(const Row&) const = default;
    };
    std::string title;                   // «Lista de la compra» or the store
    std::string note;                    // «5 cosas», «Pasado a Carrefour»...
    std::vector<Row> rows;               // all: what fits (6, or 5 and «y N más»); a page of the list: 6 at most
    std::string empty;                   // instead of rows: «La lista está vacía»...
    std::string hint;
    bool operator==(const LatiddoInfoShopping&) const = default;
};

class LatiddoInfoUi {
public:
    explicit LatiddoInfoUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}

    // All calls with the LVGL lock held. Each Show* replaces the info screen on `parent` (the
    // active screen), on top of everything.
    void ShowHome(lv_obj_t* parent, const LatiddoInfoHome& v);
    void ShowReminder(lv_obj_t* parent, const LatiddoInfoReminder& v);
    void ShowClaude(lv_obj_t* parent, const LatiddoInfoClaude& v);
    void ShowHabits(lv_obj_t* parent, const LatiddoInfoHabits& v);
    void ShowHabitList(lv_obj_t* parent, const LatiddoInfoHabitList& v);
    void ShowShopping(lv_obj_t* parent, const LatiddoInfoShopping& v);
    void ShowPortal(lv_obj_t* parent, const LatiddoInfoPortal& v);
    void Clear();
    bool shown() const { return overlay_ != nullptr; }
    // The board's status icon font is only known once the standard UI exists
    void set_icon_font(const lv_font_t* font) { fonts_.icons = font; }

    static constexpr uint32_t kOrange = 0xFF9A1F;  // Claude, and the city and minutes of Inicio
    static constexpr uint32_t kAmber = 0xFFB000;
    static constexpr uint32_t kTeal = 0x3ED8C3;    // Inicio: weekday and bars
    static constexpr uint32_t kSky = 0x8CC8FF;     // Inicio: "Máx"
    static constexpr uint32_t kGrey = 0x7F8292;    // Inicio: ':' of the clock, bar labels, state border
    static constexpr uint32_t kText = 0xF6EFE4;
    static constexpr uint32_t kMuted = 0x9A98AC;
    static constexpr uint32_t kPulseGrey = 0xAFB9C3;  // the Pulse's small grey (175, 185, 195), Claude screen
    static constexpr uint32_t kGreen = 0x3DDC84;
    static constexpr uint32_t kTrack = 0x2C2E3A;  // ring and bar background
    // Habits: Latiddo's amber, and a lighter amber for the streak
    static constexpr uint32_t kHabit = kAmber;
    static constexpr uint32_t kStreak = 0xFFD27A;
    static constexpr uint32_t kHabitDim = 0x4A3600;  // the amber, faint: rings to fill

private:
    enum class Page { kNone, kHome, kReminder, kClaude, kHabits, kHabitList, kShopping, kPortal };
    lv_obj_t* Begin(lv_obj_t* parent, Page page);
    lv_obj_t* Label(const lv_font_t* font, uint32_t color, const std::string& text);
    lv_obj_t* Centered(const lv_font_t* font, uint32_t color, const std::string& text, int32_t y,
                       int32_t cx = 120, int32_t width = 0);
    void Ring(int32_t cx, int32_t cy, int value, const char* name, const std::string& small, const std::string& big);
    void Bar(int32_t y, const char* name, int fill, const std::string& value);
    lv_obj_t* Box(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color, bool filled);

    LatiddoInfoFonts fonts_;
    Page page_ = Page::kNone;
    lv_obj_t* overlay_ = nullptr;
    LatiddoInfoHome home_;
    LatiddoInfoReminder reminder_;
    LatiddoInfoClaude claude_;
    LatiddoInfoHabits habits_;
    LatiddoInfoHabitList habit_list_;
    LatiddoInfoShopping shopping_;
    LatiddoInfoPortal portal_;
    uint8_t* qr_pixels_ = nullptr;  // the «Portal» QR (LatiddoQrBuild), freed by Clear()
    lv_image_dsc_t qr_dsc_ = {};
};

// The Claude Code notices (latiddo_claude, latiddo_claude_rules) on LVGL's top layer, above the
// face and the info screens. Plain LVGL too: the previews render them on the PC. All calls with
// the LVGL lock held; a call with the same state as on screen does nothing.
class LatiddoClaudeUi {
public:
    explicit LatiddoClaudeUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    // "Claude te necesita" over the whole screen: the warning sign (fixed) over the text, and only
    // the text blinks (bright / dim); the click that takes it away is not announced
    void ShowNeeds(lv_obj_t* layer, bool bright);
    void HideNeeds();
    bool needs_shown() const { return needs_ != nullptr; }
    // A line at the bottom of the face, under the heart (never in the top bar): small,
    // "Llevas el 90 % de Claude", "Ya tienes Claude otra vez"; big (30 px, the size of "Claude te
    // necesita"), "Listo"; "" hides it
    void ShowBottom(lv_obj_t* layer, const std::string& text, bool big = false);
    // The small dot in the bottom right corner: a notice waits for the screen (blinking)
    void ShowDot(lv_obj_t* layer, bool on);
    // While Claude Code works (0.6.14, as the Pulse's indicator): at the very bottom, centred, a
    // dot that beats like the heart (radius 3 to 5, «lub-dub» once a second, #FFB000) + «Claude
    // Code» in light grey + «trabajando» in amber. 0.6.15 (bridge 1.4): count, the sessions working
    // that count (not the automatic turns), and project, with one: «● latiddo-web · trabajando»
    // (the project in grey in place of «Claude Code», cut with dots when it does not fit); with 2 or
    // more «● Claude Code · 2 trabajando». It is drawn again when the text changes. On the face and
    // on the Claude screen (its own row, under Fable).
    void ShowWorking(lv_obj_t* layer, bool on, int count = 1, const std::string& project = std::string());
    static constexpr int32_t kWorkingY = 240 - 21;  // top of its 16 px text: 219-237

    static constexpr uint32_t kOrange = LatiddoInfoUi::kOrange;  // #FF9A1F
    static constexpr uint32_t kOrangeDim = 0x5C3709;

private:
    LatiddoInfoFonts fonts_;
    lv_obj_t* needs_ = nullptr;
    lv_obj_t* needs_title_ = nullptr;
    lv_obj_t* needs_text_ = nullptr;
    int needs_bright_ = -1;
    lv_obj_t* bottom_ = nullptr;
    std::string bottom_text_;
    int bottom_big_ = -1;
    lv_obj_t* dot_ = nullptr;
    lv_obj_t* working_ = nullptr;
    lv_obj_t* working_dot_ = nullptr;
    lv_timer_t* working_timer_ = nullptr;
    int working_r_ = -1;
    std::string working_text_;  // what is drawn: count and project
    static void WorkingBeat(lv_timer_t* timer);
};

#endif  // LATIDDO_INFO_UI_H
