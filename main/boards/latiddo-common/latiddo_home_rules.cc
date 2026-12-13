#include "latiddo_home_rules.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "latiddo_json.h"

namespace latiddo_home_rules {

namespace ws = latiddo_websearch_rules;

namespace {

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

std::string Lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EndsWith(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

std::string JsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

// "http://host:8123/path" -> the scheme's length (7 / 8), 0 when there is none
size_t SchemeLen(const std::string& url) {
    return url.rfind("https://", 0) == 0 ? 8 : url.rfind("http://", 0) == 0 ? 7 : 0;
}

// The host without the port, from "host:port"
std::string NameOf(const std::string& host_port) {
    const size_t colon = host_port.find(':');
    return colon == std::string::npos ? host_port : host_port.substr(0, colon);
}

// Control characters (line breaks too) to spaces, spaces collapsed, trimmed
std::string OneLine(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        const bool space = c < 0x20 || c == 0x7F || c == ' ';
        if (space) {
            if (!out.empty() && out.back() != ' ') out += ' ';
        } else {
            out += static_cast<char>(c);
        }
    }
    return Trim(out);
}

std::string Speech(const latiddo_json::Value& response) {
    const latiddo_json::Value* sp = response.Get("speech");
    const latiddo_json::Value* plain = sp != nullptr ? sp->Get("plain") : nullptr;
    std::string text;
    if (plain != nullptr && plain->String("speech", &text)) {
        return ws::Cut(OneLine(text), kMaxSpeech);
    }
    return "";
}

std::string Join(const std::vector<std::string>& v) {
    std::string out;
    for (const auto& s : v) out += (out.empty() ? "" : ", ") + s;
    return out;
}

}  // namespace

bool CleanUrl(const std::string& in, std::string* out, std::string* error) {
    std::string s = Trim(in);
    if (s.empty()) {
        *error = "Escribe la dirección de tu Home Assistant (http://192.168.1.20:8123).";
        return false;
    }
    if (s.find('@') != std::string::npos) {
        *error = "La dirección no puede llevar usuario ni clave: el token va en su campo.";
        return false;
    }
    if (SchemeLen(Lower(s)) == 0) {
        if (s.find("://") != std::string::npos) {
            *error = "La dirección empieza por http:// o https://.";
            return false;
        }
        s = "http://" + s;  // «192.168.1.20:8123»
    }
    // «…/api», «…/api/» and the trailing «/» go: Latiddo adds /api/… itself
    while (!s.empty() && s.back() == '/') s.pop_back();
    if (EndsWith(Lower(s), "/api")) s.resize(s.size() - 4);
    while (!s.empty() && s.back() == '/') s.pop_back();
    std::string clean;
    if (!ws::CleanBaseUrl(s, &clean, error)) {
        if (s.size() > ws::kMaxBaseUrl) *error = "La dirección es demasiado larga.";
        return false;
    }
    if (clean.size() > kMaxUrl) {
        *error = "La dirección es demasiado larga.";
        return false;
    }
    *out = clean;
    return true;
}

bool CleanToken(const std::string& in, std::string* out, std::string* error) {
    std::string t = Trim(in);
    if (Lower(t.substr(0, 7)) == "bearer ") t = Trim(t.substr(7));
    for (unsigned char c : t) {
        if (c < 0x21 || c > 0x7E) {
            *error = "El token solo puede llevar letras, números y signos, sin espacios.";
            return false;
        }
    }
    if (t.size() < kMinToken || t.size() > kMaxToken) {
        *error = "El token no parece completo: cópialo entero.";
        return false;
    }
    *out = t;
    return true;
}

std::string Mask(const std::string& token) {
    return ws::MaskKey(token);
}

std::string HostPort(const std::string& url) {
    const size_t start = SchemeLen(url);
    const size_t slash = url.find('/', start);
    return url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
}

bool MdnsHost(const std::string& url, std::string* host) {
    if (url.rfind("http://", 0) != 0) return false;  // https: the certificate is for the name, not the IP
    const std::string name = NameOf(HostPort(url));
    if (!EndsWith(name, ".local") || name.size() <= 6) return false;
    *host = name;
    return true;
}

std::string WithHost(const std::string& url, const std::string& host) {
    const size_t start = SchemeLen(url);
    const std::string hp = HostPort(url);
    const size_t colon = hp.find(':');
    const std::string port = colon == std::string::npos ? "" : hp.substr(colon);
    return url.substr(0, start) + host + port + url.substr(start + hp.size());
}

std::string CleanText(const std::string& text) {
    return ws::CleanQuery(text);  // the same rules as a search (kMaxQuery == kMaxText)
}

bool ApplySave(const Stored& now, const std::string& action, const std::string& url, bool has_url,
               const std::string& token, bool has_token, Stored* next, std::string* message) {
    if (action == "forget") {
        *next = Stored();
        *message = now.url.empty() && now.token.empty() ? "No había nada guardado."
                                                        : "Quitado: Latiddo ya no controla tu Home Assistant.";
        return true;
    }
    if (action != "save") {
        *message = "Acción desconocida.";
        return false;
    }
    Stored s = now;
    if (has_url) {
        if (!CleanUrl(url, &s.url, message)) return false;
    }
    if (s.url.empty()) {
        *message = "Falta la dirección de tu Home Assistant.";
        return false;
    }
    const bool new_token = has_token && !Trim(token).empty();
    if (new_token) {
        if (!CleanToken(token, &s.token, message)) return false;
    }
    // Another address: the old token never goes to it (the portal has no password)
    const bool erased = !new_token && s.url != now.url && !now.token.empty();
    if (s.url != now.url && !new_token) s.token.clear();
    *next = s;
    if (s.token.empty()) {
        *message = erased ? "Dirección guardada. Al cambiar la dirección se borra el token: vuelve a escribirlo."
                          : "Dirección guardada. Falta el token.";
    } else {
        *message = "Guardado. Pulsa «Probar» para comprobar la conexión.";
    }
    return true;
}

bool BuildProcess(const Stored& s, const std::string& text, Request* out, std::string* error) {
    *out = Request();
    if (!s.Ready()) {
        *error = "Home Assistant no está configurado: ponlo en el portal (Ajustes → Conexiones).";
        return false;
    }
    const std::string t = CleanText(text);
    if (t.empty()) {
        *error = "No hay ninguna orden para Home Assistant.";
        return false;
    }
    out->method = "POST";
    out->url = s.url + "/api/conversation/process";
    out->headers.push_back({"Authorization", "Bearer " + s.token});
    out->headers.push_back({"Content-Type", "application/json"});
    out->body = "{\"text\":" + JsonString(t) + ",\"language\":\"" + kLanguage + "\"}";
    return true;
}

bool BuildConfig(const Stored& s, Request* out, std::string* error) {
    *out = Request();
    if (s.url.empty()) {
        *error = "Falta la dirección de tu Home Assistant.";
        return false;
    }
    if (s.token.empty()) {
        *error = "Falta el token de Home Assistant.";
        return false;
    }
    out->method = "GET";
    out->url = s.url + "/api/config";
    out->headers.push_back({"Authorization", "Bearer " + s.token});
    return true;
}

bool ParseProcess(const std::string& body, Answer* out, std::string* error) {
    *out = Answer();
    latiddo_json::Value v;
    const latiddo_json::Value* r = nullptr;
    std::string type;
    if (!latiddo_json::Parse(body, &v) || (r = v.Get("response")) == nullptr || !r->IsObject() ||
        !r->String("response_type", &type)) {
        *error = "Home Assistant respondió algo que Latiddo no entiende";
        return false;
    }
    out->speech = Speech(*r);
    const latiddo_json::Value* data = r->Get("data");
    if (type == "action_done" || type == "query_answer") {
        out->kind = type == "action_done" ? Kind::kDone : Kind::kAnswer;
        const latiddo_json::Value* ok = data != nullptr ? data->Get("success") : nullptr;
        if (ok != nullptr && ok->IsArray()) {
            // the devices first; an area or a floor only when no device is named
            for (int pass = 0; pass < 2 && out->names.empty(); pass++) {
                for (const auto& t : ok->array) {
                    std::string name, kind;
                    if (!t.String("name", &name) || Trim(name).empty()) continue;
                    t.String("type", &kind);
                    if (pass == 0 && kind != "entity") continue;
                    if (out->names.size() < 3) out->names.push_back(ws::Cut(Trim(name), 40));
                }
            }
        }
        return true;
    }
    out->kind = Kind::kError;
    if (data != nullptr) data->String("code", &out->code);
    return true;
}

bool ParseConfig(const std::string& body, std::string* name, std::string* version) {
    name->clear();
    version->clear();
    latiddo_json::Value v;
    if (!latiddo_json::Parse(body, &v) || !v.IsObject()) return false;
    std::string n, ver;
    v.String("location_name", &n);
    v.String("version", &ver);
    *name = ws::Cut(Trim(ws::CleanQuery(n)), 40);
    *version = ws::Cut(Trim(ws::CleanQuery(ver)), 20);
    return !name->empty() || !version->empty();
}

std::string AnswerError(const Answer& a) {
    if (a.code == "no_intent_match") return "Home Assistant no ha entendido la orden";
    if (a.code == "no_valid_targets") return "Home Assistant no encuentra ese dispositivo (¿está expuesto a Assist?)";
    if (!a.speech.empty()) return "Home Assistant dice: «" + a.speech + "»";
    if (a.code == "failed_to_handle") return "Home Assistant no ha podido hacerlo";
    return "Home Assistant respondió con un error";
}

std::string ToolText(const Answer& a) {
    switch (a.kind) {
        case Kind::kDone: {
            std::string t = "Hecho en Home Assistant";
            if (!a.speech.empty()) t += ": «" + a.speech + "»";
            if (!a.names.empty()) t += " (" + Join(a.names) + ")";
            return t + ". Confírmaselo al usuario en una frase corta.";
        }
        case Kind::kAnswer:
            return a.speech.empty() ? "Home Assistant no ha dado ninguna respuesta. Díselo al usuario en una frase."
                                    : "Home Assistant responde: «" + a.speech + "». Díselo al usuario en una frase.";
        case Kind::kError:
        default:
            return "No se ha podido: " + AnswerError(a) + ". Díselo al usuario en una frase.";
    }
}

std::string ScreenLine(const Answer& a) {
    switch (a.kind) {
        case Kind::kDone:
            if (!a.names.empty()) return ws::Cut("Hecho: " + Join(a.names), kMaxScreen);
            return a.speech.empty() ? "Hecho" : ws::Cut(a.speech, kMaxScreen);
        case Kind::kAnswer: return a.speech.empty() ? "Home Assistant no responde nada" : ws::Cut(a.speech, kMaxScreen);
        case Kind::kError:
        default:
            if (a.code == "no_valid_targets") return "Home Assistant no encuentra ese dispositivo";
            if (a.code == "no_intent_match") return "Home Assistant no ha entendido la orden";
            return a.speech.empty() ? "Home Assistant no ha podido" : ws::Cut(a.speech, kMaxScreen);
    }
}

std::string FailText(Failure f, int code, const std::string& host, bool test) {
    const std::string name = NameOf(host);
    switch (f) {
        case Failure::kNone: return "";
        case Failure::kNoWifi: return "Latiddo no tiene wifi ahora";
        case Failure::kMemory: return "Latiddo no tiene memoria libre ahora";
        case Failure::kDns:
            return EndsWith(name, ".local") ? "No encuentro " + name + ": prueba con la IP" : "No encuentro " + name;
        case Failure::kConnect:
        case Failure::kTimeout: return "Home Assistant no contesta en " + host;
        case Failure::kTls: return "El certificado de tu Home Assistant no vale: usa la dirección local http://…";
        case Failure::kTlsMemory: return "Error TLS con Home Assistant: falta memoria";
        case Failure::kHttp:
            if (code == 401 || code == 403) return "Home Assistant no acepta el token";
            if (code == 404) return test ? "Esa dirección no parece un Home Assistant" : "Tu Home Assistant no tiene Assist activado";
            if (code == 400) return "Home Assistant no entendió la petición";
            if (code < 0) return "Home Assistant no contesta en " + host;
            return "Home Assistant respondió con error " + std::to_string(code);
        case Failure::kAnswer: return "Home Assistant respondió algo que Latiddo no entiende";
        case Failure::kBusy: return "Latiddo ya está hablando con Home Assistant";
        case Failure::kNoSocket: return "Latiddo no tiene conexiones libres ahora: prueba en unos segundos";
    }
    return "Home Assistant no contesta en " + host;
}

std::string PortalHint(Failure f, int code) {
    switch (f) {
        case Failure::kConnect:
        case Failure::kTimeout:
            return "¿Está encendido y en esa dirección? Si su IP cambia, resérvala en el router o usa homeassistant.local.";
        case Failure::kDns: return "Comprueba el nombre o usa la IP de tu Home Assistant.";
        case Failure::kTls: return "Con https hace falta un certificado válido (Nabu Casa, DuckDNS…).";
        case Failure::kHttp:
            if (code == 401 || code == 403) {
                return "Crea uno nuevo en Home Assistant → tu perfil → Seguridad → Tokens de acceso de larga duración.";
            }
            if (code == 404) return "Comprueba la dirección: suele acabar en :8123.";
            return "";
        default: return "";
    }
}

std::string TestOkText(const std::string& name, const std::string& version) {
    if (!name.empty()) {
        return "Conectado a «" + name + "»" + (version.empty() ? "" : " (Home Assistant " + version + ")");
    }
    return "Conectado a Home Assistant" + (version.empty() ? "" : " " + version);
}

std::string PortalJson(const View& v) {
    std::string out = "{\"url\":" + JsonString(v.stored.url) + ",\"token\":" + JsonString(Mask(v.stored.token)) +
                      ",\"ready\":" + (v.stored.Ready() ? "true" : "false");
    if (!v.test_state.empty()) {
        out += ",\"test\":{\"state\":" + JsonString(v.test_state) + ",\"message\":" + JsonString(v.test_message) + "}";
    }
    if (!v.apply_state.empty()) {
        out += ",\"apply\":{\"state\":" + JsonString(v.apply_state) + "}";
    }
    return out + "}";
}

}  // namespace latiddo_home_rules
