#include "latiddo_server_rules.h"

#include <cctype>
#include <cstdlib>

namespace latiddo_server_rules {

namespace {

std::string Lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool StartsWith(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

// The four numbers of a dotted IPv4 address; false for anything else
bool Ipv4(const std::string& host, int out[4]) {
    size_t pos = 0;
    for (int i = 0; i < 4; i++) {
        if (pos >= host.size() || !std::isdigit(static_cast<unsigned char>(host[pos]))) {
            return false;
        }
        int v = 0;
        int digits = 0;
        while (pos < host.size() && std::isdigit(static_cast<unsigned char>(host[pos]))) {
            v = v * 10 + (host[pos] - '0');
            if (++digits > 3 || v > 255) {
                return false;
            }
            pos++;
        }
        out[i] = v;
        if (i < 3) {
            if (pos >= host.size() || host[pos] != '.') {
                return false;
            }
            pos++;
        }
    }
    return pos == host.size();
}

}  // namespace

std::string Trim(const std::string& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

std::string HostPort(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return "";
    }
    const size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#", start);
    if (end == std::string::npos) {
        end = url.size();
    }
    std::string authority = url.substr(start, end - start);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) {
        authority = authority.substr(at + 1);  // never the user info
    }
    return Lower(authority);
}

std::string StripUserInfo(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return url;
    }
    const size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#", start);
    if (end == std::string::npos) {
        end = url.size();
    }
    const size_t at = url.rfind('@', end == 0 ? 0 : end - 1);
    if (at == std::string::npos || at < start) {
        return url;
    }
    return url.substr(0, start) + url.substr(at + 1);
}

bool IsLocalHost(const std::string& host_port) {
    std::string host = Lower(host_port);
    if (!host.empty() && host[0] == '[') {
        // IPv6: loopback, link-local and unique local addresses
        const size_t close = host.find(']');
        const std::string ip = host.substr(1, close == std::string::npos ? std::string::npos : close - 1);
        return ip == "::1" || StartsWith(ip, "fe80:") || StartsWith(ip, "fc") || StartsWith(ip, "fd");
    }
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        host = host.substr(0, colon);
    }
    if (!host.empty() && host.back() == '.') {
        host.pop_back();
    }
    if (host == "localhost") {
        return true;
    }
    if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0) {
        return true;
    }
    int ip[4];
    if (!Ipv4(host, ip)) {
        return false;
    }
    return ip[0] == 10 || ip[0] == 127 || (ip[0] == 192 && ip[1] == 168) ||
           (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) || (ip[0] == 169 && ip[1] == 254);
}

std::string Reject(const std::string& raw) {
    const std::string url = Trim(raw);
    const std::string low = Lower(url);
    if (StartsWith(low, "ws://") || StartsWith(low, "wss://")) {
        return "Pon la dirección del OTA (http://…/xiaozhi/ota/), no la del WebSocket: "
               "tu servidor le pasa a Latiddo la del WebSocket.";
    }
    if (!StartsWith(low, "http://") && !StartsWith(low, "https://")) {
        return "La dirección tiene que empezar por http:// o https://.";
    }
    if (url.size() > kMaxUrl) {
        return "La dirección es demasiado larga (máximo 255 caracteres).";
    }
    for (char c : url) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u >= 0x7F) {
            return "La dirección no puede llevar espacios ni acentos.";
        }
    }
    const std::string host = HostPort(url);
    if (host.empty() || host[0] == ':') {
        return "Falta el servidor en la dirección (por ejemplo http://192.168.1.20:8003/xiaozhi/ota/).";
    }
    return "";
}

const char* HeaderLabel(bool custom) {
    return custom ? "Servidor propio" : "Nube";
}

const char* ServiceName(bool custom) {
    return custom ? "tu servidor" : "xiaozhi.me";
}

const char* ActivationLine(bool custom) {
    return custom ? "Regístralo en tu servidor" : "Regístralo en xiaozhi.me";
}

// ---------------------------------------------------------------- «No encuentro mi servidor» (0.6.30)

ErrorKind ParseError(const std::string& detail, int* http_status, int* native) {
    *http_status = 0;
    *native = 0;
    const size_t open = detail.rfind('(');
    if (open == std::string::npos) {
        return ErrorKind::kOther;
    }
    const size_t close = detail.find(')', open);
    std::string inside = detail.substr(open + 1, close == std::string::npos ? std::string::npos : close - open - 1);
    std::string name = inside;
    const size_t comma = inside.find(',');
    if (comma != std::string::npos) {
        name = inside.substr(0, comma);
        const size_t eq = inside.find("native=", comma);
        if (eq != std::string::npos) {
            *native = std::atoi(inside.c_str() + eq + 7);
        }
    }
    name = Trim(name);
    if (name == "dns_failed") return ErrorKind::kDns;
    if (name == "connect_failed") return ErrorKind::kConnect;
    if (name == "timeout") return ErrorKind::kTimeout;
    if (name == "tls_failed") return ErrorKind::kTls;
    if (name == "protocol_error") return ErrorKind::kProtocol;
    if (name == "invalid_argument") return ErrorKind::kInvalid;
    if (name == "http_failed") {
        // "HTTP request failed 404 (http_failed)": the number before the parenthesis
        size_t end = open;
        while (end > 0 && detail[end - 1] == ' ') end--;
        size_t start = end;
        while (start > 0 && std::isdigit(static_cast<unsigned char>(detail[start - 1]))) start--;
        if (start < end) {
            *http_status = std::atoi(detail.substr(start, end - start).c_str());
        }
        return ErrorKind::kHttp;
    }
    return ErrorKind::kOther;
}

bool NeedsDnsProbe(ErrorKind kind, bool custom) {
    return kind == ErrorKind::kDns && custom;
}

Cause Classify(ErrorKind kind, int native, int http_status, bool wifi_up, bool custom, int probe) {
    if (!wifi_up) {
        return Cause::kNoWifi;
    }
    switch (kind) {
        case ErrorKind::kDns:
            // xiaozhi.me's name not resolving: the home network has no internet (or no DNS); yours
            // not resolving while releases.latiddo.com does: the name is wrong
            if (!custom || probe == 0) {
                return Cause::kNoInternet;
            }
            return probe == 1 ? Cause::kBadAddress : Cause::kNoAnswer;
        case ErrorKind::kConnect:
            // the connection failed while opening it: a reset then is a refusal (seen on the DIY:
            // native=104 against a closed port of the router)
            return native == kEconnrefused || native == kEconnreset ? Cause::kRefused : Cause::kNoAnswer;
        case ErrorKind::kHttp:
            if (http_status >= 400 && http_status < 500) return Cause::kBadPath;
            if (http_status >= 500 && http_status < 600) return Cause::kServerError;
            return Cause::kNotXiaozhi;  // a 2xx/3xx that is not 200: not an OTA
        case ErrorKind::kTls:
            return Cause::kTls;
        case ErrorKind::kProtocol:
            return Cause::kNotXiaozhi;
        case ErrorKind::kInvalid:
            return Cause::kBadAddress;
        default:
            return Cause::kNoAnswer;
    }
}

const char* CauseName(Cause c) {
    switch (c) {
        case Cause::kNoWifi: return "no_wifi";
        case Cause::kNoInternet: return "no_internet";
        case Cause::kBadAddress: return "bad_address";
        case Cause::kBadPath: return "bad_path";
        case Cause::kRefused: return "refused";
        case Cause::kNoAnswer: return "no_answer";
        case Cause::kServerError: return "server_error";
        case Cause::kNotXiaozhi: return "not_xiaozhi";
        case Cause::kTls: return "tls";
        default: return "";
    }
}

std::string ScreenLine(Cause c, bool custom, int http_status) {
    switch (c) {
        case Cause::kNoWifi: return "Sin WiFi";
        case Cause::kNoInternet: return "Sin internet";
        case Cause::kBadAddress: return "Dirección no encontrada";
        case Cause::kBadPath: return "Ruta incorrecta (" + std::to_string(http_status) + ")";
        case Cause::kRefused: return "Conexión rechazada";
        case Cause::kServerError: return "Error " + std::to_string(http_status) + " del servidor";
        case Cause::kNotXiaozhi: return "No es un servidor Xiaozhi";
        case Cause::kTls: return "Falla la conexión segura";
        default: return custom ? "Tu servidor no responde" : "xiaozhi.me no responde";
    }
}

std::string PortalText(Cause c, bool custom, int http_status, const std::string& host) {
    const std::string who = custom ? "Tu servidor" : "xiaozhi.me";
    const std::string at = host.empty() ? "esa dirección" : host;
    switch (c) {
        case Cause::kNoWifi: return "Latiddo se ha quedado sin WiFi.";
        case Cause::kNoInternet: return "Tu red no tiene internet (o su DNS no responde).";
        case Cause::kBadAddress: {
            // the name alone, without its port
            std::string name = host.empty() ? "esa dirección" : host;
            if (!name.empty() && name[0] != '[' && name.find(':') != std::string::npos) {
                name.resize(name.find(':'));
            }
            return "El nombre " + name + " no existe: revisa la dirección.";
        }
        case Cause::kBadPath:
            return who + " contesta, pero no en esa ruta (error " + std::to_string(http_status) +
                   "): suele ser /xiaozhi/ota/.";
        case Cause::kRefused:
            return "Puerto cerrado en " + at + ": revisa el puerto (suele ser 8003) y que el servidor esté en marcha.";
        case Cause::kServerError: return who + " contesta con un fallo interno (error " + std::to_string(http_status) + ").";
        case Cause::kNotXiaozhi: return at + " contesta, pero no como el OTA de un servidor Xiaozhi.";
        case Cause::kTls: return "No se puede abrir la conexión https con " + at + ".";
        case Cause::kNone: return "";
        default: return who + " no responde.";
    }
}

bool ShowNoServer(int failures_in_a_row) {
    return failures_in_a_row >= kNoServerAfter;
}

std::string RetryLine(int seconds_left) {
    if (seconds_left <= 0) {
        return "Reintentando...";
    }
    return "Reintento en " + std::to_string(seconds_left) + " s...";
}

int64_t RetryNowAt(int64_t failed_at_s, int64_t now_s) {
    const int64_t earliest = failed_at_s + kMinRetryGapS;
    return now_s > earliest ? now_s : earliest;
}

const char* ResultName(Result r) {
    switch (r) {
        case Result::kPending: return "pending";
        case Result::kConfirmed: return "confirmed";
        case Result::kCancelled: return "cancelled";
        case Result::kExpired: return "expired";
        default: return "none";
    }
}

bool Confirmation::Start(const std::string& url, int64_t now_s) {
    if (pending()) {
        return false;
    }
    url_ = url;
    until_s_ = now_s + kConfirmSeconds;
    result_ = Result::kPending;
    seq_++;
    return true;
}

bool Confirmation::Tick(int64_t now_s) {
    if (pending() && now_s >= until_s_) {
        result_ = Result::kExpired;
        url_.clear();
        return true;
    }
    return false;
}

bool Confirmation::Accept(std::string* url) {
    if (!pending()) {
        return false;
    }
    *url = url_;
    url_.clear();
    result_ = Result::kConfirmed;
    return true;
}

bool Confirmation::Cancel() {
    if (!pending()) {
        return false;
    }
    url_.clear();
    result_ = Result::kCancelled;
    return true;
}

int Confirmation::SecondsLeft(int64_t now_s) const {
    if (!pending()) {
        return 0;
    }
    const int64_t left = until_s_ - now_s;
    return left < 0 ? 0 : static_cast<int>(left);
}

}  // namespace latiddo_server_rules
