// Latiddo (0.6.30): see include/wifi_setup_rules.h
#include "include/wifi_setup_rules.h"  // also from the PC tests (-I..)

#include <cstdint>
#include <cstdio>

namespace wifi_setup {

namespace {

int Rank(Failure f) {
    switch (f) {
        case Failure::kWrongPassword: return 4;
        case Failure::kNotFound: return 3;
        case Failure::kOther: return 2;
        case Failure::kTimeout: return 1;
        case Failure::kNone: break;
    }
    return 0;
}

// The length of the UTF-8 sequence at s[i] (1-4), or 0 if it is not valid UTF-8 there
size_t Utf8Length(std::string_view s, size_t i) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    size_t n;
    uint32_t cp;
    if (b0 < 0x80) {
        return 1;
    } else if (b0 >= 0xC2 && b0 <= 0xDF) {
        n = 2;
        cp = b0 & 0x1F;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        n = 3;
        cp = b0 & 0x0F;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        n = 4;
        cp = b0 & 0x07;
    } else {
        return 0;
    }
    if (i + n > s.size()) {
        return 0;
    }
    for (size_t k = 1; k < n; k++) {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xC0) != 0x80) {
            return 0;
        }
        cp = (cp << 6) | (b & 0x3F);
    }
    // no overlong forms, no surrogates, nothing above U+10FFFF
    if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return 0;
    }
    return n;
}

std::string Quoted(std::string_view ssid) {
    return "«" + std::string(ssid) + "»";
}

}  // namespace

Failure FailureOf(int reason, bool timed_out) {
    switch (reason) {
        case kReasonMicFailure:
        case kReason4WayHandshakeTimeout:
        case kReasonAuthFail:
        case kReasonHandshakeTimeout:
            return Failure::kWrongPassword;
        case kReasonNoApFound:
        case kReasonNoApFoundCompatibleSecurity:
        case kReasonNoApFoundAuthmodeThreshold:
        case kReasonNoApFoundRssiThreshold:
            return Failure::kNotFound;
        case kReasonTimeout:
        case kReasonBeaconTimeout:
            return Failure::kTimeout;
        case 0:
            return timed_out ? Failure::kTimeout : Failure::kOther;
        default:
            return Failure::kOther;
    }
}

Failure Worse(Failure a, Failure b) {
    return Rank(b) > Rank(a) ? b : a;
}

const char* FailureName(Failure f) {
    switch (f) {
        case Failure::kWrongPassword: return "wrong_password";
        case Failure::kNotFound: return "not_found";
        case Failure::kTimeout: return "timeout";
        case Failure::kOther: return "other";
        case Failure::kNone: break;
    }
    return "";
}

std::string FailureMessage(Failure f, std::string_view ssid, int reason) {
    switch (f) {
        case Failure::kWrongPassword:
            return "La contraseña de " + Quoted(ssid) +
                   " no es correcta. Revísala (distingue mayúsculas y minúsculas) y vuelve a probar.";
        case Failure::kNotFound:
            return "No encuentro la red " + Quoted(ssid) +
                   ". Revisa el nombre y que sea de 2,4 GHz; si está lejos, acerca Latiddo al router.";
        case Failure::kTimeout:
            return Quoted(ssid) + " no ha contestado a tiempo. Acerca Latiddo al router y vuelve a probar.";
        case Failure::kOther: {
            char code[32];
            snprintf(code, sizeof(code), " (motivo %d)", reason);
            return "No he podido conectar con " + Quoted(ssid) + (reason > 0 ? code : "") + ". Vuelve a probar.";
        }
        case Failure::kNone:
            break;
    }
    return "";
}

std::string JsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
            i++;
        } else if (c < 0x20 || c == 0x7F) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
            i++;
        } else {
            const size_t n = Utf8Length(s, i);
            if (n == 0) {
                out += "\xEF\xBF\xBD";  // U+FFFD
                i++;
            } else {
                out.append(s.substr(i, n));
                i += n;
            }
        }
    }
    return out;
}

const char* SecurityOf(int authmode) {
    switch (authmode) {
        case 0:   // WIFI_AUTH_OPEN
        case 9:   // WIFI_AUTH_OWE
            return "open";
        case 1:   // WIFI_AUTH_WEP
            return "wep";
        case 5:   // WIFI_AUTH_ENTERPRISE (WPA2)
        case 10:  // WIFI_AUTH_WPA3_ENT_192
        case 14:  // WIFI_AUTH_WPA3_ENTERPRISE
        case 15:  // WIFI_AUTH_WPA2_WPA3_ENTERPRISE
        case 16:  // WIFI_AUTH_WPA_ENTERPRISE
            return "enterprise";
        default:
            return "psk";
    }
}

}  // namespace wifi_setup
