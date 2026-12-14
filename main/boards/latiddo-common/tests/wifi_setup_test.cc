// Unit tests of the Wi-Fi setup page's rules (0.6.30, esp-wifi-connect/wifi_setup_rules): why a
// test connection failed, said for a person; the SSIDs in JSON; the security of a network. On the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. wifi_setup_test.cc ../esp-wifi-connect/wifi_setup_rules.cc -o wifi_setup_test
#include <cstdio>
#include <string>

#include "esp-wifi-connect/include/wifi_setup_rules.h"

using namespace wifi_setup;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

void Same(const char* what, const std::string& got, const std::string& want) {
    const bool ok = got == want;
    Check(what, ok);
    if (!ok) printf("      got  «%s»\n      want «%s»\n", got.c_str(), want.c_str());
}

// Valid UTF-8 from start to end (what a browser needs to read the JSON)
bool ValidUtf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        if (n == 0 || i + n > s.size()) return false;
        for (size_t k = 1; k < n; k++) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += n;
    }
    return true;
}

}  // namespace

int main() {
    // ---------------------------------------------------------------- the reason of a failure
    Check("4-way handshake timeout: wrong password", FailureOf(15, false) == Failure::kWrongPassword);
    Check("handshake timeout: wrong password", FailureOf(204, false) == Failure::kWrongPassword);
    Check("auth fail (WPA3): wrong password", FailureOf(202, false) == Failure::kWrongPassword);
    Check("MIC failure: wrong password", FailureOf(14, false) == Failure::kWrongPassword);
    Check("no AP found: not found", FailureOf(201, false) == Failure::kNotFound);
    Check("no AP with compatible security: not found", FailureOf(210, false) == Failure::kNotFound);
    Check("no AP in the authmode threshold: not found", FailureOf(211, false) == Failure::kNotFound);
    Check("no AP in the RSSI threshold: not found", FailureOf(212, false) == Failure::kNotFound);
    Check("beacon timeout: timeout", FailureOf(200, false) == Failure::kTimeout);
    Check("reason TIMEOUT (39): timeout", FailureOf(39, false) == Failure::kTimeout);
    Check("no event in time: timeout", FailureOf(0, true) == Failure::kTimeout);
    Check("no event, no timeout (esp_wifi_connect failed): other", FailureOf(0, false) == Failure::kOther);
    Check("association failed (203): other", FailureOf(203, false) == Failure::kOther);
    Check("connection failed (205): other", FailureOf(205, false) == Failure::kOther);
    Check("unspecified (1): other", FailureOf(1, false) == Failure::kOther);
    Check("a reason wins over the time running out", FailureOf(15, true) == Failure::kWrongPassword);

    // ---------------------------------------------------------------- two attempts
    Check("wrong password, then timeout: wrong password", Worse(Failure::kWrongPassword, Failure::kTimeout) == Failure::kWrongPassword);
    Check("timeout, then wrong password: wrong password", Worse(Failure::kTimeout, Failure::kWrongPassword) == Failure::kWrongPassword);
    Check("not found, then other: not found", Worse(Failure::kNotFound, Failure::kOther) == Failure::kNotFound);
    Check("other, then not found: not found", Worse(Failure::kOther, Failure::kNotFound) == Failure::kNotFound);
    Check("timeout, then other: other", Worse(Failure::kTimeout, Failure::kOther) == Failure::kOther);
    Check("none, then timeout: timeout", Worse(Failure::kNone, Failure::kTimeout) == Failure::kTimeout);
    Check("same: same", Worse(Failure::kNotFound, Failure::kNotFound) == Failure::kNotFound);

    // ---------------------------------------------------------------- names and messages
    Same("name, wrong password", FailureName(Failure::kWrongPassword), "wrong_password");
    Same("name, not found", FailureName(Failure::kNotFound), "not_found");
    Same("name, timeout", FailureName(Failure::kTimeout), "timeout");
    Same("name, other", FailureName(Failure::kOther), "other");
    Same("name, none", FailureName(Failure::kNone), "");
    Same("message, wrong password", FailureMessage(Failure::kWrongPassword, "Casa", 15),
         "La contraseña de «Casa» no es correcta. Revísala (distingue mayúsculas y minúsculas) y vuelve a probar.");
    Same("message, not found", FailureMessage(Failure::kNotFound, "Casa", 201),
         "No encuentro la red «Casa». Revisa el nombre y que sea de 2,4 GHz; si está lejos, acerca Latiddo al router.");
    Same("message, timeout", FailureMessage(Failure::kTimeout, "Casa", 0),
         "«Casa» no ha contestado a tiempo. Acerca Latiddo al router y vuelve a probar.");
    Same("message, other: with its reason", FailureMessage(Failure::kOther, "Casa", 205),
         "No he podido conectar con «Casa» (motivo 205). Vuelve a probar.");
    Same("message, other without a reason", FailureMessage(Failure::kOther, "Casa", 0),
         "No he podido conectar con «Casa». Vuelve a probar.");
    Same("message, none", FailureMessage(Failure::kNone, "Casa", 0), "");
    Same("message keeps the SSID as it is", FailureMessage(Failure::kTimeout, "Wi-Fi de María", 0),
         "«Wi-Fi de María» no ha contestado a tiempo. Acerca Latiddo al router y vuelve a probar.");

    // ---------------------------------------------------------------- SSIDs in JSON
    Same("plain", JsonEscape("MiCasa_5"), "MiCasa_5");
    Same("quotes", JsonEscape("say \"hi\""), "say \\\"hi\\\"");
    Same("backslash", JsonEscape("a\\b"), "a\\\\b");
    Same("an SSID that would close the JSON", JsonEscape("x\",\"rssi\":0,\"y\":\""),
         "x\\\",\\\"rssi\\\":0,\\\"y\\\":\\\"");
    Same("control characters", JsonEscape(std::string("a\nb\tc\x01", 6)), "a\\u000ab\\u0009c\\u0001");
    Same("DEL", JsonEscape("a\x7f"), "a\\u007f");
    Same("a zero byte inside", JsonEscape(std::string("a\0b", 3)), "a\\u0000b");
    Same("UTF-8 kept: ñ, €, emoji", JsonEscape("Año € \xF0\x9F\x98\x80"), "Año € \xF0\x9F\x98\x80");
    Same("Latin-1 byte: U+FFFD", JsonEscape("Caf\xE9"), "Caf\xEF\xBF\xBD");
    Same("cut UTF-8 at the end: U+FFFD", JsonEscape("ab\xC3"), "ab\xEF\xBF\xBD");
    Same("overlong form: U+FFFD each", JsonEscape("\xC0\xAF"), "\xEF\xBF\xBD\xEF\xBF\xBD");
    Same("surrogate: U+FFFD each", JsonEscape("\xED\xA0\x80"), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    Same("empty", JsonEscape(""), "");
    {
        std::string all;
        for (int c = 0; c < 256; c++) all += static_cast<char>(c);
        const std::string out = JsonEscape(all);
        Check("any 256 bytes give valid UTF-8", ValidUtf8(out));
        bool raw_control = false;
        for (unsigned char c : out) raw_control = raw_control || c < 0x20;
        Check("and no raw control character", !raw_control);
    }

    // ---------------------------------------------------------------- the security of a network
    Same("open", SecurityOf(0), "open");
    Same("OWE: no password either", SecurityOf(9), "open");
    Same("WEP", SecurityOf(1), "wep");
    Same("WPA2-PSK", SecurityOf(3), "psk");
    Same("WPA/WPA2-PSK", SecurityOf(4), "psk");
    Same("WPA3-PSK", SecurityOf(6), "psk");
    Same("WPA2/WPA3-PSK", SecurityOf(7), "psk");
    Same("WPA2-Enterprise", SecurityOf(5), "enterprise");
    Same("WPA3-Enterprise", SecurityOf(14), "enterprise");
    Same("WPA2/WPA3-Enterprise", SecurityOf(15), "enterprise");
    Same("WPA-Enterprise", SecurityOf(16), "enterprise");
    Same("WPA3-Enterprise 192", SecurityOf(10), "enterprise");
    Check("the automatic exit waits a minute", kAutoExitAfterOkS == 60);

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
