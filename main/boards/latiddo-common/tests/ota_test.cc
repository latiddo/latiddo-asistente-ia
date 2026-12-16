// Unit tests of the update from the portal (latiddo_ota_rules.h, 0.6.7), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. ota_test.cc -o ota_test && ./ota_test

#include <cstdio>
#include <string>

#include "latiddo_ota_rules.h"

namespace rules = latiddo_ota_rules;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

void Order(const char* a, const char* b, int want) {
    const int got = rules::CompareVersions(a, b);
    const int sign = got < 0 ? -1 : got > 0 ? 1 : 0;
    Expect(sign == want, std::string(a) + (want < 0 ? " < " : want > 0 ? " > " : " = ") + b);
}

}  // namespace

int main() {
    printf("-- versions\n");
    Order("0.6.6", "0.6.7", -1);
    Order("0.6.6", "0.6.6.1", -1);
    Order("0.6.6.1", "0.6.6", 1);
    Order("0.6.5", "0.6.5b", -1);
    Order("0.6.5b", "0.6.6", -1);
    Order("0.6.10", "0.6.9", 1);
    Order("0.6.7", "0.6.7", 0);
    Order("1.0", "0.9.9", 1);
    Order("", "0.0.1", -1);
    Order("garbage", "0.6.7", -1);  // never throws

    printf("-- the app's address\n");
    Expect(rules::AppUrl("latiddo-proto", "latiddo-0.6.7-app.bin") ==
               "https://releases.latiddo.com/robot/latiddo-proto/latiddo-0.6.7-app.bin",
           "a name next to latest.json");
    Expect(rules::AppUrl("latiddo-proto", "https://releases.latiddo.com/robot/latiddo-proto/x.bin") ==
               "https://releases.latiddo.com/robot/latiddo-proto/x.bin",
           "an https address of releases.latiddo.com");
    Expect(rules::AppUrl("latiddo-proto", "http://releases.latiddo.com/x.bin").empty(), "http refused");
    Expect(rules::AppUrl("latiddo-proto", "https://evil.example/x.bin").empty(), "another host refused");
    Expect(rules::AppUrl("latiddo-proto", "https://releases.latiddo.com.evil.example/x.bin").empty(),
           "a host that only starts the same refused");
    Expect(rules::AppUrl("latiddo-proto", "../pulse/x.bin").empty(), "«..» refused");
    Expect(rules::AppUrl("latiddo-proto", "/x.bin").empty(), "an absolute path refused");
    Expect(rules::AppUrl("latiddo-proto", "").empty(), "empty refused");
    Expect(rules::AppUrl("latiddo-proto", "x y.bin").empty(), "a space refused");

    printf("-- SHA-256\n");
    unsigned char d[32];
    for (int i = 0; i < 32; i++) d[i] = static_cast<unsigned char>(i * 8 + 1);
    std::string hex;
    char b[3];
    for (int i = 0; i < 32; i++) {
        snprintf(b, sizeof(b), "%02x", d[i]);
        hex += b;
    }
    Expect(rules::SameSha256(hex, d), "the same digest");
    std::string upper = hex;
    for (auto& c : upper) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    Expect(rules::SameSha256(upper, d), "upper case too");
    std::string other = hex;
    other[10] = other[10] == '0' ? '1' : '0';
    Expect(!rules::SameSha256(other, d), "one digit changed");
    Expect(!rules::SameSha256(hex.substr(1), d), "63 digits");

    printf("-- keeping a new app (0.6.31)\n");
    {
        using rules::Keep;
        const int64_t c = 60000;
        Expect(rules::ReadyAt(true, true, 1234) == 1234, "audio and screen up: counts from now");
        Expect(rules::ReadyAt(false, true, 1234) == -1, "no audio: never ready");
        Expect(rules::ReadyAt(true, false, 1234) == -1, "no screen: never ready");
        Expect(rules::KeepNewApp(false, 1000, 999999, c) == Keep::kNothing, "not pending: nothing");
        Expect(rules::KeepNewApp(false, -1, 999999, c) == Keep::kNothing, "not pending, not ready: nothing");
        Expect(rules::KeepNewApp(true, -1, 999999, c) == Keep::kWait, "pending, audio or screen down: never");
        Expect(rules::KeepNewApp(true, 5000, 5000, c) == Keep::kWait, "just started: waits");
        Expect(rules::KeepNewApp(true, 5000, 64999, c) == Keep::kWait, "59.999 s: waits");
        Expect(rules::KeepNewApp(true, 5000, 65000, c) == Keep::kNow, "60 s: kept");
        Expect(rules::KeepNewApp(true, 5000, 900000, c) == Keep::kNow, "later: kept");
        Expect(rules::KeepNewApp(true, 5000, 4000, c) == Keep::kWait, "a clock before ready: waits");
        // no Wi-Fi is no input: the same with or without it
        Expect(rules::KeepNewApp(true, rules::ReadyAt(true, true, 0), c, c) == Keep::kNow, "without Wi-Fi too");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
