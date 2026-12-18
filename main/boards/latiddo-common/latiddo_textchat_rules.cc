#include "latiddo_textchat_rules.h"

#include <algorithm>
#include <cctype>

#include "latiddo_end_mark.h"

namespace latiddo_textchat_rules {

const char* const kEndedText = "Vale, cierro la conversación.";
const char* const kClearedText = "Conversación borrada: empezamos de cero.";
const char* const kNoConversationText = "No hay ninguna conversación abierta con la IA.";
const char* const kAnsweringText = "Estoy contestando: espera un momento.";

const char* const kCloudText =
    "Para hablar por escrito con la IA necesitas tu propio servidor (Ajustes → Avanzado → Servidor de "
    "la IA).";

namespace {

constexpr const char* kTool = "\xF0\x9F\x94\xA7 ";  // "🔧 "

constexpr const char* kBad = "\xEF\xBF\xBD";  // U+FFFD, the replacement character

bool Space(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\v';
}

// How long the valid UTF-8 sequence at s[i] is; 0: not valid (an overlong form, a surrogate, past
// U+10FFFF, a stray continuation byte or one cut short)
size_t Valid(const std::string& s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return 1;
    size_t n = 0;
    unsigned char lo = 0x80, hi = 0xBF;  // the allowed range of the second byte
    if (c >= 0xC2 && c <= 0xDF) {
        n = 2;
    } else if (c >= 0xE0 && c <= 0xEF) {
        n = 3;
        if (c == 0xE0) lo = 0xA0;  // overlong
        if (c == 0xED) hi = 0x9F;  // surrogates
    } else if (c >= 0xF0 && c <= 0xF4) {
        n = 4;
        if (c == 0xF0) lo = 0x90;  // overlong
        if (c == 0xF4) hi = 0x8F;  // past U+10FFFF
    } else {
        return 0;
    }
    if (i + n > s.size()) return 0;
    const unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
    if (c1 < lo || c1 > hi) return 0;
    for (size_t k = 2; k < n; k++) {
        const unsigned char ck = static_cast<unsigned char>(s[i + k]);
        if (ck < 0x80 || ck > 0xBF) return 0;
    }
    return n;
}

}  // namespace

size_t Chars(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) n++;  // not a continuation byte
    }
    return n;
}

std::string Clean(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const size_t n = Valid(s, i);
        if (n == 0) {
            out += kBad;
            i++;
        } else if (n == 1) {
            out += Space(s[i]) ? ' ' : s[i];
            i++;
        } else {
            out.append(s, i, n);
            i += n;
        }
    }
    size_t a = 0;
    while (a < out.size() && out[a] == ' ') a++;
    size_t b = out.size();
    while (b > a && out[b - 1] == ' ') b--;
    return out.substr(a, b - a);
}

Refusal Check(const Situation& s, const std::string& cleaned) {
    if (cleaned.empty()) return Refusal::kEmpty;
    if (Chars(cleaned) > kMaxChars) return Refusal::kTooLong;
    if (!s.custom) return Refusal::kCloud;
    if (!s.wifi) return Refusal::kNoWifi;
    if (s.turn || !s.idle) return Refusal::kBusy;
    return Refusal::kNone;
}

std::string RefusalText(Refusal r) {
    switch (r) {
        case Refusal::kEmpty: return "";
        case Refusal::kTooLong: return "Es muy largo: como mucho " + std::to_string(kMaxChars) + " caracteres.";
        case Refusal::kCloud: return kCloudText;
        case Refusal::kNoWifi: return "Ahora no tengo conexión: prueba en un momento.";
        case Refusal::kBusy: return "Ahora estoy ocupado, prueba en un momento.";
        case Refusal::kNone: break;
    }
    return "";
}

bool Speaks(Channel c, bool muted, bool travel) {
    return c == Channel::kPortal && !muted && !travel;
}

const char* Source(Channel c, bool own_server) {
    return c == Channel::kTelegram && own_server ? "telegram" : "";
}

void Heard(Turn* t, const std::string& stt) {
    const std::string s = Clean(stt);
    if (s.empty() || s[0] != '%') return;  // the user's text echoed
    const std::string name = Clean(s.substr(1));
    if (name.empty()) return;
    if (std::find(t->tools.begin(), t->tools.end(), name) == t->tools.end()) {
        t->tools.push_back(name);
    }
}

void Said(Turn* t, const std::string& sentence) {
    bool ended = false;
    const std::string s = Clean(latiddo_end_mark::Strip(Clean(sentence), &ended));
    if (ended) t->farewell = true;
    if (!s.empty()) t->sentences.push_back(s);
}

std::string ToolLabel(const std::string& name) {
    struct Label {
        const char* prefix;
        const char* label;
    };
    static const Label kLabels[] = {
        {"self_shopping", "lista de la compra"},
        {"self_reminder", "recordatorios"},
        {"self_timer", "temporizadores"},
        {"self_alarm", "alarmas"},
        {"self_focus", "focus"},
        {"self_habits", "hábitos"},
        {"self_web_search", "búsqueda en internet"},
        {"self_home", "casa"},
        {"self_silence", "modo silencio"},
        {"self_audio_speaker", "volumen"},
        {"self_screen_draw", "dibujo"},  // 0.6.31: before «self_screen»
        {"self_screen", "pantalla"},
        {"self_claude", "Claude"},
        {"self_portal", "portal"},
        {"self_idle", "juego"},
        {"self_get_device_status", "estado de Latiddo"},
        {"self_conversation", ""},  // «adiós»: nothing to show
        {"poner_musica", "música"},
        {"parar_musica", "música"},
        {"play_music", "música"},
        {"get_weather", "el tiempo"},
        {"get_news", "noticias"},
    };
    for (const auto& l : kLabels) {
        if (name.rfind(l.prefix, 0) == 0) return l.label;
    }
    std::string out = name;  // a tool of the server's own: its name, readable
    std::replace(out.begin(), out.end(), '_', ' ');
    return out;
}

namespace {

// «self.screen.draw» and «self_screen_draw» are the same tool
std::string ToolKey(const std::string& name) {
    std::string k = Clean(name);
    std::replace(k.begin(), k.end(), '.', '_');
    return k;
}

}  // namespace

void NotDone(Turn* t, const std::string& tool) {
    const std::string k = ToolKey(tool);
    if (k.empty()) return;
    if (std::find(t->not_done.begin(), t->not_done.end(), k) == t->not_done.end()) {
        t->not_done.push_back(k);
    }
}

const char* const kNotSentText = "No he podido enviarlo: prueba otra vez.";

End Settle(End how, bool sent) {
    return how == End::kDone && !sent ? End::kNotSent : how;
}

std::string FinalStop(const std::string& text) {
    if (text.empty()) return text;
    const unsigned char last = static_cast<unsigned char>(text.back());
    bool word = isalnum(last) != 0;
    if (!word && text.size() >= 2 && (last & 0xC0) == 0x80) {
        // a two-byte letter at the end: Latin-1 (á, é, ñ, ü… not × ÷) or Latin Extended-A
        const unsigned char lead = static_cast<unsigned char>(text[text.size() - 2]);
        word = (lead == 0xC3 && last != 0x97 && last != 0xB7) || lead == 0xC4 || lead == 0xC5;
    }
    return word ? text + "." : text;
}

std::string Answer(const Turn& t, End how) {
    std::string text;
    for (const auto& s : t.sentences) {
        if (!text.empty()) text += ' ';
        text += s;
    }
    // 0.6.32: the server sends the last sentence without its stop («…0,75 frente a 0,67»)
    if (how == End::kDone) text = FinalStop(text);
    std::vector<std::string> labels;
    for (const auto& name : t.tools) {
        if (std::find(t.not_done.begin(), t.not_done.end(), ToolKey(name)) != t.not_done.end()) {
            continue;  // 0.6.31: it did nothing
        }
        const std::string l = ToolLabel(name);
        if (!l.empty() && std::find(labels.begin(), labels.end(), l) == labels.end()) labels.push_back(l);
    }
    if (how == End::kNoServer) {
        return "Tu servidor de la IA no contesta ahora: prueba en un momento.";
    }
    if (how == End::kNotSent) {
        return kNotSentText;
    }
    if (text.empty()) {
        switch (how) {
            case End::kTimeout: text = "La IA no ha contestado a tiempo: prueba otra vez."; break;
            case End::kInterrupted: text = "Lo he dejado: me han hablado en voz alta."; break;
            default: text = labels.empty() ? "La IA no ha dicho nada." : "Hecho."; break;
        }
    } else if (how == End::kTimeout || how == End::kInterrupted) {
        text += " (…)";  // cut: what came
    }
    if (!labels.empty()) {
        text += "\n";
        text += kTool;
        for (size_t i = 0; i < labels.size(); i++) {
            if (i > 0) text += ", ";
            text += labels[i];
        }
    }
    return text;
}

int64_t WindowEndUs(int64_t answered_us, int64_t sent_us) {
    const int64_t by_answer = answered_us + static_cast<int64_t>(kWindowSeconds) * 1000000;
    const int64_t by_cap = sent_us + static_cast<int64_t>(kWindowCapSeconds) * 1000000;
    return std::min(by_answer, by_cap);
}

int LeftSeconds(int64_t end_us, int64_t now_us) {
    if (now_us >= end_us) return 0;
    return static_cast<int>((end_us - now_us + 999999) / 1000000);
}

std::string Separator(Close why) {
    const char* reason = nullptr;
    switch (why) {
        case Close::kTimeout: reason = "2 min sin escribir"; break;
        case Close::kEnded: reason = "la has terminado"; break;
        case Close::kCleared: return "";
        case Close::kVoice: reason = "sigue por voz"; break;
        case Close::kFarewell: reason = "la IA se ha despedido"; break;
        case Close::kNoAnswer: reason = "la IA no contestó"; break;
        case Close::kConnection: reason = "se cerró la conexión"; break;
        case Close::kChannel: return "— Fin de la conversación —";  // nothing of Telegram in the portal
    }
    return std::string("— Fin de la conversación (") + reason + ") —";
}

bool SameConversation(bool alive, bool connected, Channel last, Channel now) {
    return alive && connected && last == now;
}

bool AiAnswers(bool open, bool ai_last, bool local_waiting, bool complete_order) {
    return open && ai_last && !local_waiting && !complete_order;
}

}  // namespace latiddo_textchat_rules
