#include "latiddo_websearch_rules.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "latiddo_json.h"

namespace latiddo_websearch_rules {

namespace {

bool IsCont(unsigned char c) {
    return (c & 0xC0) == 0x80;
}

size_t CharLen(unsigned char c) {
    return c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
}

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

void PutUtf8(std::string* out, unsigned long cp) {
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return;
    }
    if (cp < 0x80) {
        *out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        *out += static_cast<char>(0xC0 | (cp >> 6));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        *out += static_cast<char>(0xE0 | (cp >> 12));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        *out += static_cast<char>(0xF0 | (cp >> 18));
        *out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// ---- a small scanner: the first items of the top-level "results" array, without reading the rest
// (a SearXNG answer may be tens of KB; a cut answer still gives its whole items)

size_t SkipWs(const std::string& s, size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
    return i;
}

// The end of the string starting at s[i] == '"' (one past its closing quote), npos when cut
size_t SkipString(const std::string& s, size_t i) {
    for (i++; i < s.size(); i++) {
        if (s[i] == '\\') {
            i++;
        } else if (s[i] == '"') {
            return i + 1;
        }
    }
    return std::string::npos;
}

// One past the value at s[i], npos when cut
size_t SkipValue(const std::string& s, size_t i) {
    if (i >= s.size()) return std::string::npos;
    if (s[i] == '"') return SkipString(s, i);
    if (s[i] == '{' || s[i] == '[') {
        int depth = 0;
        while (i < s.size()) {
            const char c = s[i];
            if (c == '"') {
                i = SkipString(s, i);
                if (i == std::string::npos) return i;
                continue;
            }
            if (c == '{' || c == '[') depth++;
            if (c == '}' || c == ']') {
                if (--depth == 0) return i + 1;
            }
            i++;
        }
        return std::string::npos;
    }
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' &&
           s[i] != '\t') {
        i++;
    }
    return i < s.size() ? i : std::string::npos;
}

// The raw text of the first n items of the top-level array `key`; false when there is none
bool FirstItems(const std::string& s, const std::string& key, int n, std::vector<std::string>* items) {
    size_t i = SkipWs(s, 0);
    if (i >= s.size() || s[i] != '{') return false;
    i++;
    while (true) {
        i = SkipWs(s, i);
        if (i >= s.size() || s[i] == '}') return false;
        if (s[i] != '"') return false;
        const size_t end = SkipString(s, i);
        if (end == std::string::npos) return false;
        const std::string name = s.substr(i + 1, end - i - 2);
        i = SkipWs(s, end);
        if (i >= s.size() || s[i] != ':') return false;
        i = SkipWs(s, i + 1);
        if (name == key) {
            if (i >= s.size() || s[i] != '[') return false;
            i++;
            while (static_cast<int>(items->size()) < n) {
                i = SkipWs(s, i);
                if (i >= s.size() || s[i] == ']') break;
                const size_t v = SkipValue(s, i);
                if (v == std::string::npos) break;  // cut: the whole ones only
                items->push_back(s.substr(i, v - i));
                i = SkipWs(s, v);
                if (i < s.size() && s[i] == ',') i++;
            }
            return true;
        }
        const size_t v = SkipValue(s, i);
        if (v == std::string::npos) return false;
        i = SkipWs(s, v);
        if (i < s.size() && s[i] == ',') i++;
    }
}

}  // namespace

const char* ProviderId(Provider p) {
    switch (p) {
        case Provider::kTavily: return "tavily";
        case Provider::kExa: return "exa";
        case Provider::kSearxng: return "searxng";
        default: return "xiaozhi";
    }
}

const char* ProviderName(Provider p) {
    switch (p) {
        case Provider::kTavily: return "Tavily";
        case Provider::kExa: return "Exa";
        case Provider::kSearxng: return "SearXNG";
        default: return "xiaozhi.me";
    }
}

bool ParseProvider(const std::string& id, Provider* out) {
    for (Provider p : {Provider::kXiaozhi, Provider::kTavily, Provider::kExa, Provider::kSearxng}) {
        if (id == ProviderId(p)) {
            *out = p;
            return true;
        }
    }
    return false;
}

bool NeedsKey(Provider p) {
    return p == Provider::kTavily || p == Provider::kExa;
}

std::string CleanQuery(const std::string& text) {
    std::string spaced;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const size_t len = CharLen(c);
        bool ok = i + len <= text.size() && !(len == 1 && c >= 0x80);
        for (size_t k = 1; ok && k < len; k++) ok = IsCont(static_cast<unsigned char>(text[i + k]));
        if (!ok) {
            i++;  // a broken byte: out
            continue;
        }
        if (len == 1 && (c < 0x20 || c == 0x7F)) {
            spaced += ' ';
        } else {
            spaced.append(text, i, len);
        }
        i += len;
    }
    std::string out;
    for (char c : Trim(spaced)) {
        if (c == ' ' && !out.empty() && out.back() == ' ') continue;
        out += c;
    }
    if (out.size() > kMaxQuery) {
        size_t cut = kMaxQuery;
        while (cut > 0 && IsCont(static_cast<unsigned char>(out[cut]))) cut--;
        out.resize(cut);
        out = Trim(out);
    }
    return out;
}

std::string UrlEncode(const std::string& text) {
    static const char* const kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}

bool CleanBaseUrl(const std::string& in, std::string* out, std::string* error) {
    const std::string s = Trim(in);
    if (s.empty()) {
        *error = "Escribe la dirección de tu SearXNG (http://192.168.1.20:8080).";
        return false;
    }
    if (s.size() > kMaxBaseUrl) {
        *error = "La dirección es demasiado larga.";
        return false;
    }
    for (unsigned char c : s) {
        if (c <= 0x20 || c >= 0x7F || c == '?' || c == '#' || c == '@' || c == '\\' || c == '"' || c == '<' ||
            c == '>' || c == '\'') {
            *error = "La dirección no puede llevar espacios, «?», «#», «@» ni caracteres raros.";
            return false;
        }
    }
    const std::string low = Lower(s);
    size_t start = 0;
    std::string scheme;
    if (low.rfind("http://", 0) == 0) {
        scheme = "http://";
        start = 7;
    } else if (low.rfind("https://", 0) == 0) {
        scheme = "https://";
        start = 8;
    } else {
        *error = "La dirección empieza por http:// o https://.";
        return false;
    }
    const size_t slash = s.find('/', start);
    const std::string authority = Lower(s.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
    std::string path = slash == std::string::npos ? "" : s.substr(slash);
    std::string host = authority;
    std::string port;
    const size_t colon = authority.find(':');
    if (colon != std::string::npos) {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
        if (port.empty() || port.size() > 5 ||
            port.find_first_not_of("0123456789") != std::string::npos || std::atoi(port.c_str()) < 1 ||
            std::atoi(port.c_str()) > 65535) {
            *error = "El puerto no es válido.";
            return false;
        }
    }
    if (host.empty() || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos ||
        host.front() == '.' || host.front() == '-' || host.back() == '.' || host.find("..") != std::string::npos) {
        *error = "El nombre o la IP de la dirección no es válido.";
        return false;
    }
    for (char c : path) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~')) {
            *error = "La ruta de la dirección solo puede llevar letras, números, «/», «-», «_», «.» y «~».";
            return false;
        }
    }
    if (path.find("..") != std::string::npos) {
        *error = "La ruta de la dirección no puede llevar «..».";
        return false;
    }
    while (!path.empty() && path.back() == '/') path.pop_back();
    *out = scheme + host + (port.empty() ? "" : ":" + port) + path;
    return true;
}

bool CleanKey(const std::string& in, std::string* out, std::string* error) {
    const std::string k = Trim(in);
    for (unsigned char c : k) {
        if (c < 0x21 || c > 0x7E) {
            *error = "La clave solo puede llevar letras, números y signos, sin espacios.";
            return false;
        }
    }
    if (k.size() < kMinKey || k.size() > kMaxKey) {
        *error = "La clave no parece completa: cópiala entera.";
        return false;
    }
    *out = k;
    return true;
}

std::string MaskKey(const std::string& key) {
    if (key.empty()) return "";
    return "••••••••" + (key.size() <= 4 ? std::string() : key.substr(key.size() - 4));
}

bool BuildRequest(Provider p, const std::string& base_url, const std::string& key, const std::string& query,
                  Request* out, std::string* error) {
    *out = Request();
    const std::string q = CleanQuery(query);
    if (q.empty()) {
        *error = "No hay nada que buscar.";
        return false;
    }
    switch (p) {
        case Provider::kTavily:
        case Provider::kExa:
            if (key.empty()) {
                *error = std::string("Falta la clave de ") + ProviderName(p) + ": ponla en el portal (Ajustes → Conexiones).";
                return false;
            }
            out->method = "POST";
            out->headers.push_back({"Content-Type", "application/json"});
            if (p == Provider::kTavily) {
                out->url = kTavilyUrl;
                out->headers.push_back({"Authorization", "Bearer " + key});
                out->body = "{\"query\":" + JsonString(q) + ",\"max_results\":" + std::to_string(kMaxResults) +
                            ",\"search_depth\":\"basic\",\"include_answer\":false,\"include_raw_content\":false,"
                            "\"include_images\":false}";
            } else {
                out->url = kExaUrl;
                out->headers.push_back({"x-api-key", key});
                out->body = "{\"query\":" + JsonString(q) + ",\"numResults\":" + std::to_string(kMaxResults) +
                            ",\"contents\":{\"text\":{\"maxCharacters\":" + std::to_string(kMaxSnippet) + "}}}";
            }
            return true;
        case Provider::kSearxng: {
            std::string base;
            if (!CleanBaseUrl(base_url, &base, error)) {
                *error = "Falta la dirección de tu SearXNG: ponla en el portal (Ajustes → Conexiones).";
                return false;
            }
            out->method = "GET";
            out->url = base + "/search?q=" + UrlEncode(q) + "&format=json";
            out->headers.push_back({"Accept", "application/json"});
            return true;
        }
        default:
            *error = "Con xiaozhi.me busca el servidor, no Latiddo.";
            return false;
    }
}

std::string StripHtml(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '<') {
            const size_t end = text.find('>', i);
            if (end != std::string::npos) {
                i = end;
                out += ' ';
                continue;
            }
        }
        if (c == '&') {
            const size_t semi = text.find(';', i);
            if (semi != std::string::npos && semi - i <= 10) {
                const std::string e = text.substr(i + 1, semi - i - 1);
                std::string put;
                if (e == "amp") put = "&";
                else if (e == "lt") put = "<";
                else if (e == "gt") put = ">";
                else if (e == "quot") put = "\"";
                else if (e == "apos") put = "'";
                else if (e == "nbsp") put = " ";
                else if (e.size() > 1 && e[0] == '#') {
                    const bool hex = e[1] == 'x' || e[1] == 'X';
                    const std::string digits = e.substr(hex ? 2 : 1);
                    if (!digits.empty() &&
                        digits.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") == std::string::npos) {
                        PutUtf8(&put, std::strtoul(digits.c_str(), nullptr, hex ? 16 : 10));
                    }
                }
                if (!put.empty()) {
                    out += put;
                    i = semi;
                    continue;
                }
            }
        }
        out += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    }
    std::string collapsed;
    for (char c : Trim(out)) {
        if (c == ' ' && !collapsed.empty() && collapsed.back() == ' ') continue;
        collapsed += c;
    }
    return collapsed;
}

std::string Cut(const std::string& text, size_t max_chars) {
    size_t chars = 0;
    size_t keep = 0;  // bytes of the first max_chars - 1 characters
    for (size_t i = 0; i < text.size(); i += CharLen(static_cast<unsigned char>(text[i]))) {
        if (chars + 1 == max_chars) keep = i;
        chars++;
    }
    if (chars <= max_chars) return text;
    return max_chars == 0 ? std::string() : Trim(text.substr(0, keep)) + "…";
}

std::string Domain(const std::string& url) {
    size_t start = url.find("://");
    start = start == std::string::npos ? 0 : start + 3;
    size_t end = url.find_first_of("/?#", start);
    std::string host = Lower(url.substr(start, end == std::string::npos ? std::string::npos : end - start));
    const size_t at = host.rfind('@');
    if (at != std::string::npos) host = host.substr(at + 1);
    const size_t colon = host.find(':');
    if (colon != std::string::npos) host.resize(colon);
    if (host.rfind("www.", 0) == 0) host = host.substr(4);
    return host;
}

bool ParseResults(Provider p, const std::string& body, std::vector<Result>* out, std::string* error) {
    out->clear();
    std::vector<std::string> items;
    // a few more than kMaxResults: empty ones are skipped
    if (!FirstItems(body, "results", kMaxResults + 3, &items)) {
        *error = std::string("La respuesta de ") + ProviderName(p) + " no trae resultados.";
        return false;
    }
    for (const std::string& raw : items) {
        latiddo_json::Value v;
        if (!latiddo_json::Parse(raw, &v) || !v.IsObject()) continue;
        Result r;
        std::string title, snippet, url;
        v.String("title", &title);
        v.String("url", &url);
        if (p == Provider::kExa) {
            if (!v.String("text", &snippet) || snippet.empty()) {
                if (!v.String("summary", &snippet)) {
                    const latiddo_json::Value* h = v.Get("highlights");
                    if (h != nullptr && h->IsArray() && !h->array.empty() && h->array[0].IsString()) {
                        snippet = h->array[0].string;
                    }
                }
            }
        } else {
            v.String("content", &snippet);
        }
        r.title = Cut(StripHtml(title), kMaxTitle);
        r.snippet = Cut(StripHtml(snippet), kMaxSnippet);
        r.domain = Domain(url);
        if (r.title.empty() && r.snippet.empty()) continue;
        out->push_back(r);
        if (static_cast<int>(out->size()) == kMaxResults) break;
    }
    return true;
}

std::string ToolText(const std::string& query, const std::vector<Result>& results) {
    const std::string q = Cut(CleanQuery(query), 80);
    if (results.empty()) {
        return "No he encontrado nada en internet sobre «" + q + "».";
    }
    for (size_t snippet = kMaxSnippet;; snippet = snippet > 60 ? snippet - 40 : 20) {
        std::string out = "Resultados de internet sobre «" + q +
                          "» (cuéntaselo al usuario en una o dos frases, sin leer las direcciones):";
        for (size_t i = 0; i < results.size(); i++) {
            const Result& r = results[i];
            out += "\n" + std::to_string(i + 1) + ". " + (r.title.empty() ? std::string("(sin título)") : r.title);
            const std::string s = Cut(r.snippet, snippet);
            if (!s.empty()) out += " — " + s;
            if (!r.domain.empty()) out += " (" + r.domain + ")";
        }
        if (out.size() <= kMaxToolText || snippet <= 20) {
            if (out.size() > kMaxToolText) {
                size_t cut = kMaxToolText;
                while (cut > 0 && IsCont(static_cast<unsigned char>(out[cut]))) cut--;
                out.resize(cut);
            }
            return out;
        }
    }
}

std::string SourceLine(const std::vector<Result>& results) {
    for (const auto& r : results) {
        if (!r.domain.empty()) return "Fuente: " + r.domain;
    }
    return "";
}

bool EnoughMemory(const Memory& m, std::string* why) {
    auto kb = [](size_t b) { return std::to_string(b / 1024); };
    std::string what;
    if (m.internal_free < kMinInternalFree) {
        what = "RAM libre: " + kb(m.internal_free) + " KB; hacen falta " + kb(kMinInternalFree);
    } else if (m.internal_block < kMinInternalBlock) {
        what = "bloque libre más grande: " + kb(m.internal_block) + " KB; hacen falta " + kb(kMinInternalBlock);
    } else if (m.psram_block < kMinPsramBlock) {
        what = "bloque libre más grande de PSRAM: " + kb(m.psram_block) + " KB; hacen falta " + kb(kMinPsramBlock);
    } else {
        return true;
    }
    if (why != nullptr) {
        *why = "Latiddo no tiene memoria libre ahora (" + what + ")";
    }
    return false;
}

Failure Classify(Stage stage, int native, const Memory& after) {
    if (native == kNoSocketNative) {  // before any byte was sent: not TLS nor memory
        return Failure::kNoSocket;
    }
    switch (stage) {
        case Stage::kDns: return Failure::kDns;
        case Stage::kTimeout: return Failure::kTimeout;
        case Stage::kTls:
            if (native == kTlsSetupFailed || after.psram_block < kMinPsramBlock ||
                after.internal_block < kMinInternalBlock / 2) {
                return Failure::kTlsMemory;
            }
            return Failure::kTls;
        case Stage::kConnect:
        case Stage::kOther:
        default: return Failure::kConnect;
    }
}

const char* FailureId(Failure f) {
    switch (f) {
        case Failure::kNone: return "none";
        case Failure::kNoWifi: return "no_wifi";
        case Failure::kMemory: return "memory";
        case Failure::kDns: return "dns";
        case Failure::kConnect: return "connect";
        case Failure::kTls: return "tls";
        case Failure::kTlsMemory: return "tls_memory";
        case Failure::kTimeout: return "timeout";
        case Failure::kHttp: return "http";
        case Failure::kAnswer: return "answer";
        case Failure::kBusy: return "busy";
        case Failure::kNoSocket: return "no_socket";
    }
    return "?";
}

std::string FailText(Provider p, Failure f, int code) {
    const std::string name = ProviderName(p);
    char hex[16];
    switch (f) {
        case Failure::kNone: return "";
        case Failure::kNoWifi: return "Sin Wi-Fi";
        case Failure::kMemory: return "Latiddo no tiene memoria libre ahora";
        case Failure::kDns: return "Sin DNS: Latiddo no encuentra " + name;
        case Failure::kConnect: return "No conecta con " + name;
        case Failure::kTls:
            snprintf(hex, sizeof(hex), "0x%X", static_cast<unsigned>(code));
            return code != 0 ? "Error TLS con " + name + " (" + hex + ")" : "Error TLS con " + name;
        case Failure::kTlsMemory: return "Error TLS con " + name + ": falta memoria";
        case Failure::kTimeout: return name + " tarda más de " + std::to_string(kTimeoutMs / 1000) + " s";
        case Failure::kHttp: return ErrorText(p, code);
        case Failure::kAnswer: return name + " respondió algo que Latiddo no entiende";
        case Failure::kBusy: return "Ya está buscando otra cosa";
        case Failure::kNoSocket: return "Latiddo no tiene conexiones libres ahora: prueba en unos segundos";
    }
    return name + " no responde";
}

std::string ErrorText(Provider p, int status) {
    const std::string name = ProviderName(p);
    if (status < 0) return name + " no responde";
    if (p == Provider::kSearxng) {
        if (status == 403) return "SearXNG no tiene activado el formato json";
        if (status == 404) return "SearXNG: esa dirección no tiene /search";
        if (status == 429) return "SearXNG no deja buscar tan seguido";
    } else {
        if (status == 401 || status == 403) return "Clave de " + name + " no válida";
        if (status == 402 || status == 429 || status == 432 || status == 433) return "Sin búsquedas disponibles en " + name;
    }
    if (status == 400 || status == 422) return name + " no entendió la búsqueda";
    return name + " respondió con error " + std::to_string(status);
}

// ---------------------------------------------------------------- Tavily's balance (0.6.17)

bool BuildUsageRequest(const std::string& key, Request* out, std::string* error) {
    *out = Request();
    if (key.empty()) {
        *error = "Falta la clave de Tavily: ponla en el portal (Ajustes → Conexiones).";
        return false;
    }
    out->method = "GET";
    out->url = kTavilyUsageUrl;
    out->headers.push_back({"Authorization", "Bearer " + key});  // the same as the searches
    return true;
}

namespace {

// A count: a whole number, 0 or more and not absurd; else -1 (not said)
long Count(const latiddo_json::Value* o, const char* name) {
    double d = 0;
    if (o == nullptr || !o->Number(name, &d) || !(d >= 0) || d > 2e9) {
        return -1;
    }
    return static_cast<long>(d);
}

}  // namespace

bool ParseUsage(const std::string& body, Usage* out, std::string* error) {
    *out = Usage();
    const std::string bad = "Tavily respondió algo que Latiddo no entiende";
    latiddo_json::Value v;
    if (!latiddo_json::Parse(body, &v) || !v.IsObject()) {
        *error = bad;
        return false;
    }
    const latiddo_json::Value* key = v.Get("key");
    const latiddo_json::Value* account = v.Get("account");
    if (key != nullptr && !key->IsObject()) key = nullptr;
    if (account != nullptr && !account->IsObject()) account = nullptr;
    if (key == nullptr && account == nullptr) {
        *error = bad;
        return false;
    }
    out->key_used = Count(key, "usage");
    out->key_limit = Count(key, "limit");  // null: no limit of its own
    out->plan_used = Count(account, "plan_usage");
    out->plan_limit = Count(account, "plan_limit");
    out->paygo_used = Count(account, "paygo_usage");
    out->paygo_limit = Count(account, "paygo_limit");
    // a limit of 0 is no limit to show
    if (out->key_limit == 0) out->key_limit = -1;
    if (out->plan_limit == 0) out->plan_limit = -1;
    if (out->paygo_limit == 0) out->paygo_limit = -1;
    std::string plan;
    if (account != nullptr && account->String("current_plan", &plan)) {
        for (auto& c : plan) {
            if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';  // one line, for the portal
        }
        out->plan = Cut(Trim(plan), kMaxPlanName);
    }
    if (out->plan_used < 0 && out->key_used < 0) {
        *error = bad;
        return false;
    }
    return true;
}

std::string UsageLog(const Usage& u) {
    auto n = [](long v) { return v < 0 ? std::string("-") : std::to_string(v); };
    std::string out = "plan " + n(u.plan_used) + "/" + n(u.plan_limit);
    if (!u.plan.empty()) out += " (" + u.plan + ")";
    return out + ", key " + n(u.key_used) + "/" + n(u.key_limit) + ", paygo " + n(u.paygo_used) + "/" +
           n(u.paygo_limit);
}

int ParseRetryAfter(const std::string& header) {
    const std::string t = Trim(header);
    if (t.empty() || t.size() > 6) {
        return -1;  // none, or the HTTP-date form (Tavily sends seconds)
    }
    int s = 0;
    for (char c : t) {
        if (c < '0' || c > '9') return -1;
        s = s * 10 + (c - '0');
    }
    return std::min(s, 24 * 3600);
}

bool UsageMayAsk(int since_s, int retry_after_s, int* wait_s) {
    if (since_s < 0) {
        return true;  // never asked
    }
    const int need = std::max(kUsageMinSeconds, retry_after_s);
    if (since_s >= need) {
        return true;
    }
    if (wait_s != nullptr) *wait_s = need - since_s;
    return false;
}

std::string WaitText(int seconds) {
    if (seconds < 60) {
        return std::to_string(std::max(1, seconds)) + " s";
    }
    return std::to_string((seconds + 59) / 60) + " min";
}

std::string UsageErrorText(int status, int retry_after_s) {
    if (status == 401 || status == 403) return "Tavily no acepta la clave";
    if (status == 429) {
        return "Tavily pide esperar " + (retry_after_s > 0 ? WaitText(retry_after_s) : std::string("un poco")) +
               " para volver a consultar el saldo";
    }
    if (status < 0) return "Tavily no responde";
    return "Tavily respondió con error " + std::to_string(status);
}

}  // namespace latiddo_websearch_rules
