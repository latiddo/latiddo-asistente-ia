#include "latiddo_flight_rules.h"

namespace latiddo_flight_rules {

namespace {

struct Steps {
    int in, hold_in, out, hold_out;  // seconds
};

Steps StepsOf(Rhythm r) {
    switch (r) {
        case Rhythm::k55: return {5, 0, 5, 0};
        case Rhythm::kBox: return {4, 4, 4, 4};
        case Rhythm::k478: return {4, 7, 8, 0};
        default: return {4, 0, 6, 0};
    }
}

// Smooth step 0..1000 over 0..total (ease in and out)
int Ease(int64_t ms, int64_t total) {
    if (total <= 0) {
        return 1000;
    }
    const double t = static_cast<double>(ms) / static_cast<double>(total);
    const double s = t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t);
    return static_cast<int>(s * 1000 + 0.5);
}

}  // namespace

std::string LeftText(int64_t seconds_left) {
    if (seconds_left <= 0) {
        return "";
    }
    const int64_t minutes = (seconds_left + 59) / 60;
    if (minutes == 1) {
        return "Falta 1 min";
    }
    return "Faltan " + DurationText(static_cast<int>(minutes));
}

std::string DurationText(int minutes) {
    const int h = minutes / 60, m = minutes % 60;
    if (h == 0) {
        return std::to_string(m) + " min";
    }
    if (m == 0) {
        return std::to_string(h) + " h";
    }
    return std::to_string(h) + " h " + std::to_string(m) + " min";
}

int AirSeconds(int ticket_minutes) {
    const int air = ticket_minutes - kTaxiMinutes;
    return (air < kMinAirMinutes ? kMinAirMinutes : air) * 60;
}

Celebration CelebrationOf(Guide guide) {
    return guide == Guide::kTakeoff ? Celebration{"¡Ya estás volando!", "Lo has hecho genial"}
                                    : Celebration{"¡Ya estás en tierra!", "Lo has conseguido"};
}

int GuideSteps(Guide guide) {
    return guide == Guide::kTakeoff ? 7 : 8;
}

GuideStep GuideAt(Guide guide, int step) {
    static const GuideStep kTakeoff[7] = {
        {"Nos dan permiso para despegar. Respira hondo", "Listo", false},
        {"Los motores se ponen a tope: vas a notar el empujón en la espalda. Es normal", "Lo noto", false},
        {"Ya subimos. Cierra los ojos y respira despacio conmigo", "Sigo", true},
        {"Un golpe abajo: se guardan las ruedas", "Lo he oído", false},
        {"Los motores suenan más suaves: ya no hace falta tanta fuerza", "Lo noto", false},
        {"Dos pitidos: pasamos de 10.000 pies. Señal para la tripulación", "Lo he oído", false},
        {"Ya estás volando. Lo has hecho muy bien", "Aceptar", false},
    };
    static const GuideStep kLanding[8] = {
        {"Empezamos a bajar. Puede que se te tapen los oídos: traga saliva o bosteza", "Vale", false},
        {"Dos pitidos: pasamos de nuevo por 10.000 pies. Señal para la tripulación", "Lo he oído", false},
        {"Un zumbido en las alas: salen los flaps para ir más despacio", "Lo he oído", false},
        {"Un golpe y un ruido abajo: salen las ruedas", "Lo he oído", false},
        {"Ya casi estamos. Respira despacio conmigo", "Sigo", true},
        {"Un toque al tocar tierra: es normal", "Lo noto", false},
        {"Los motores rugen otra vez: es para frenar", "Lo noto", false},
        {"Ya estás en tierra. Lo has hecho muy bien", "Aceptar", false},
    };
    const int n = GuideSteps(guide);
    step = step < 0 ? 0 : step >= n ? n - 1 : step;
    return guide == Guide::kTakeoff ? kTakeoff[step] : kLanding[step];
}

TurbulenceStep Turbulence(int step) {
    static const TurbulenceStep kSteps[kTurbulenceSteps] = {
        {"Turbulencia", "Es como un bache en la carretera. Es normal."},
        {"", "Los aviones están hechos para atravesarla."},
        {"", "Cinturón puesto y respira conmigo."},
    };
    return kSteps[step < 0 ? 0 : step >= kTurbulenceSteps ? kTurbulenceSteps - 1 : step];
}

const char* RhythmName(Rhythm r) {
    switch (r) {
        case Rhythm::k55: return "Lenta 5·5";
        case Rhythm::kBox: return "Caja 4·4·4·4";
        case Rhythm::k478: return "Para dormir 4·7·8";
        default: return "Tranquila 4·6";
    }
}

const char* RhythmKey(Rhythm r) {
    switch (r) {
        case Rhythm::k55: return "5-5";
        case Rhythm::kBox: return "box";
        case Rhythm::k478: return "4-7-8";
        default: return "4-6";
    }
}

bool ParseRhythm(const std::string& key, Rhythm* out) {
    for (int k = 0; k < kRhythms; k++) {
        const Rhythm r = static_cast<Rhythm>(k);
        if (key == RhythmKey(r)) {
            *out = r;
            return true;
        }
    }
    return false;
}

int CycleSeconds(Rhythm r) {
    const Steps st = StepsOf(r);
    return st.in + st.hold_in + st.out + st.hold_out;
}

BreathView BreathAt(Rhythm r, int64_t ms) {
    const Steps st = StepsOf(r);
    const int64_t cycle = static_cast<int64_t>(st.in + st.hold_in + st.out + st.hold_out) * 1000;
    int64_t t = ms < 0 ? 0 : ms % cycle;
    BreathView v;
    const int64_t in = st.in * 1000, hold_in = st.hold_in * 1000, out = st.out * 1000;
    if (t < in) {
        v.phase = Breath::kIn;
        v.word = "Inspira";
        v.phase_seconds = st.in;
        v.size = Ease(t, in);
    } else if (t < in + hold_in) {
        t -= in;
        v.phase = Breath::kHoldIn;
        v.word = "Mantén";
        v.phase_seconds = st.hold_in;
        v.size = 1000;
    } else if (t < in + hold_in + out) {
        t -= in + hold_in;
        v.phase = Breath::kOut;
        v.word = "Suelta";
        v.phase_seconds = st.out;
        v.size = 1000 - Ease(t, out);
    } else {
        t -= in + hold_in + out;
        v.phase = Breath::kHoldOut;
        v.word = "Mantén";
        v.phase_seconds = st.hold_out;
        v.size = 0;
    }
    v.second = static_cast<int>(t / 1000) + 1;
    return v;
}

AnchorStep Anchor(int step) {
    static const AnchorStep kSteps[kAnchorSteps] = {
        {5, "Mira 5 cosas a tu alrededor"},
        {4, "Toca 4 cosas"},
        {3, "Escucha 3 sonidos"},
        {2, "Huele 2 cosas"},
        {1, "Nota 1 sabor"},
    };
    if (step < 0) {
        step = 0;
    }
    return kSteps[step < kAnchorSteps ? step : kAnchorSteps - 1];
}

// ---------------------------------------------------------------- the menu

std::vector<Item> MenuItems(Menu menu, Resume resume) {
    switch (menu) {
        case Menu::kAsk: return {Item::kActivate, Item::kPlus10, Item::kMinus10, Item::kCancel};
        case Menu::kReady: return {Item::kTakeOff, Item::kBreathe, Item::kAnchor, Item::kExit};
        case Menu::kFlying: {
            std::vector<Item> items;
            if (resume.takeoff) {
                items.push_back(Item::kResumeTakeoff);
            }
            for (Item i : {Item::kBreathe, Item::kTurbulence, Item::kAnchor,
                           resume.landing ? Item::kResumeLanding : Item::kLanding, Item::kPlus10, Item::kMinus10,
                           Item::kExit}) {
                items.push_back(i);
            }
            return items;
        }
        case Menu::kLanded: return {Item::kExit};
        case Menu::kConfirmExit: return {Item::kYes, Item::kNo};
        case Menu::kRhythm: return {Item::kRhythm46, Item::kRhythm55, Item::kRhythmBox, Item::kRhythm478};
        case Menu::kLandingAsk: return {Item::kStartLanding, Item::kLater};
    }
    return {};
}

std::string ShortDuration(int minutes) {
    const int h = minutes / 60, m = minutes % 60;
    if (h == 0) {
        return std::to_string(m) + " min";
    }
    if (m == 0) {
        return std::to_string(h) + " h";
    }
    return std::to_string(h) + " h " + (m < 10 ? "0" : "") + std::to_string(m);
}

std::string ItemText(Item item, int ticket_minutes) {
    switch (item) {
        case Item::kActivate: return "Activar · " + ShortDuration(ticket_minutes);
        case Item::kPlus10: return "+" + std::to_string(kExtraMinutes) + " min";
        case Item::kMinus10: return "-" + std::to_string(kExtraMinutes) + " min";
        case Item::kCancel: return "Cancelar";
        case Item::kBreathe: return "Respirar";
        case Item::kAnchor: return "Anclarme";
        case Item::kTakeOff: return "Despegamos";
        case Item::kTurbulence: return "Turbulencia";
        case Item::kLanding: return "Aterrizaje";
        case Item::kExit: return "Salir del modo viaje";
        case Item::kYes: return "Sí, salir";
        case Item::kNo: return "No";
        case Item::kResumeTakeoff: return "Seguir despegue";
        case Item::kResumeLanding: return "Seguir aterrizaje";
        case Item::kStartLanding: return "Empezar";
        case Item::kLater: return "Más tarde";
        case Item::kRhythm46:
        case Item::kRhythm55:
        case Item::kRhythmBox:
        case Item::kRhythm478: return RhythmName(ItemRhythm(item));
    }
    return "";
}

std::string MenuStatus(Menu menu, int ticket_minutes, int64_t left_s) {
    switch (menu) {
        case Menu::kAsk: return "Modo viaje";
        case Menu::kReady: return "Antes de volar · " + ShortDuration(ticket_minutes);
        case Menu::kFlying: {
            if (left_s <= 0) {
                return "Aterrizando";
            }
            const int minutes = static_cast<int>((left_s + 59) / 60);
            return minutes == 1 ? std::string("Falta 1 min") : "Faltan " + ShortDuration(minutes);
        }
        case Menu::kLanded: return "En tierra";
        case Menu::kConfirmExit: return "¿Salir del modo viaje?";
        case Menu::kRhythm: return "Respirar";
        case Menu::kLandingAsk: return "¿Empezamos el aterrizaje?";
    }
    return "";
}

Rhythm ItemRhythm(Item item) {
    switch (item) {
        case Item::kRhythm55: return Rhythm::k55;
        case Item::kRhythmBox: return Rhythm::kBox;
        case Item::kRhythm478: return Rhythm::k478;
        default: return Rhythm::k46;
    }
}

int RhythmBox(Rhythm rhythm) {
    const std::vector<Item> items = MenuItems(Menu::kRhythm);
    for (size_t i = 0; i < items.size(); i++) {
        if (ItemRhythm(items[i]) == rhythm) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

int MenuStart(Menu menu) {
    return menu == Menu::kConfirmExit ? 1 : 0;
}

}  // namespace latiddo_flight_rules
