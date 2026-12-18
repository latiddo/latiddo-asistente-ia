// Unit tests of the update from the portal (latiddo_ota_rules.h, 0.6.7), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. ota_test.cc -o ota_test && ./ota_test

#include <cstdio>
#include <cstring>
#include <string>

#include "latiddo_app_desc.h"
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

    // 0.6.32: Latiddo's description in the image, «Volver a la X» and why it went back
    {
        auto desc = [](const char* v, const char* b) {
            latiddo_app_desc_t d = {};
            d.magic = LATIDDO_APP_DESC_MAGIC;
            d.layout = LATIDDO_APP_DESC_LAYOUT;
            strncpy(d.version, v, sizeof(d.version) - 1);
            strncpy(d.board, b, sizeof(d.board) - 1);
            return d;
        };
        auto parse = [](const latiddo_app_desc_t& d) {
            return rules::ParseAppDesc(reinterpret_cast<const unsigned char*>(&d), sizeof(d));
        };
        Expect(sizeof(latiddo_app_desc_t) == 88, "the description is 88 bytes");
        latiddo_app_desc_t d = desc("0.6.32", "latiddo-proto");
        Expect(memcmp(&d, "LTDD", 4) == 0, "the mark reads «LTDD» in the image");
        rules::AppDesc a = parse(d);
        Expect(a.marked && a.version == "0.6.32" && a.board == "latiddo-proto", "marked: version and board");
        latiddo_app_desc_t bad = d;
        bad.magic = 0;
        Expect(!parse(bad).marked, "no LTDD: not marked");
        bad = d;
        bad.layout = 2;
        Expect(!parse(bad).marked, "another layout: not marked");
        bad = d;
        memset(bad.version, 'x', sizeof(bad.version));
        Expect(!parse(bad).marked, "a version with no NUL: not marked");
        bad = d;
        bad.board[3] = '\n';
        Expect(!parse(bad).marked, "a board with a control character: not marked");
        bad = d;
        bad.version[0] = 0;
        Expect(!parse(bad).marked, "an empty version: not marked");
        unsigned char erased[88];
        memset(erased, 0xFF, sizeof(erased));
        Expect(!rules::ParseAppDesc(erased, sizeof(erased)).marked, "erased flash: not marked");
        Expect(!rules::ParseAppDesc(reinterpret_cast<const unsigned char*>(&d), 40).marked, "too short: not marked");

        const std::string sha(64, 'a'), sha2(64, 'b');
        const rules::AppDesc none;  // 0.6.31 or older in the other slot
        auto prev = [](bool valid, const rules::AppDesc& o, const std::string& osha, const std::string& nvs,
                       const std::string& nsha, const std::string& rolled = "") {
            return rules::PreviousVersion(valid, o, osha, nvs, nsha, "0.6.33", "latiddo-proto", rolled);
        };
        rules::AppDesc m32 = parse(desc("0.6.32", "latiddo-proto"));
        Expect(prev(true, m32, sha, "0.6.12", "") == "0.6.32", "marked: its own version, not the NVS one");
        Expect(prev(false, m32, sha, "", "") == "", "other slot not valid: no button");
        Expect(prev(true, parse(desc("0.6.32", "latiddo-waveshare-154")), sha, "", "") == "", "the other board: no button");
        Expect(prev(true, parse(desc("0.6.33", "latiddo-proto")), sha, "", "") == "", "the same version: no button");
        Expect(prev(true, m32, sha, "", "", "0.6.32") == "", "the one that failed: no button");
        // the move from 0.6.31: no mark there, the name of the NVS with its hash
        Expect(prev(true, none, sha, "0.6.31", sha) == "0.6.31", "0.6.31 by Wi-Fi: the NVS name, same hash");
        Expect(prev(true, none, sha2, "0.6.31", sha) == "", "flashed by esptool since: hash differs, no button");
        Expect(prev(true, none, sha, "0.6.12", "") == "", "an old name with no hash (the DIY's «0.6.12»): no button");
        Expect(prev(true, none, sha, "", sha) == "", "no name: no button");
        Expect(prev(true, none, sha, "0.6.31", "abc") == "", "a broken hash: no button");

        using rules::BackWhy;
        using rules::Reset;
        Expect(rules::WhyBack(false, true, Reset::kPanic) == BackWhy::kNone, "not rolled back: nothing");
        Expect(rules::WhyBack(true, false, Reset::kPanic) == BackWhy::kNotStarted, "a crash before it came up: not started");
        Expect(rules::WhyBack(true, false, Reset::kSoftware) == BackWhy::kNotStarted, "a restart before it came up: not started");
        Expect(rules::WhyBack(true, false, Reset::kPowerOn) == BackWhy::kSwitchedOff, "unplugged while it was starting: switched off");
        Expect(rules::WhyBack(true, true, Reset::kPowerOn) == BackWhy::kSwitchedOff, "unplugged in the minute: switched off");
        Expect(rules::WhyBack(true, true, Reset::kBrownout) == BackWhy::kSwitchedOff, "a power dip: switched off");
        Expect(rules::WhyBack(true, true, Reset::kSoftware) == BackWhy::kRestarted, "esp_restart in the minute: restarted");
        Expect(rules::WhyBack(true, true, Reset::kExternal) == BackWhy::kRestarted, "the reset pin or USB: restarted");
        Expect(rules::WhyBack(true, true, Reset::kOther) == BackWhy::kRestarted, "anything else: restarted");
        Expect(rules::WhyBack(true, true, Reset::kPanic) == BackWhy::kFailed, "a crash: failed");
        Expect(rules::WhyBack(true, true, Reset::kWatchdog) == BackWhy::kFailed, "a watchdog: failed");
        Expect(std::string(rules::BackWhyId(BackWhy::kSwitchedOff)) == "off" &&
                   std::string(rules::BackWhyId(BackWhy::kRestarted)) == "restart" &&
                   std::string(rules::BackWhyId(BackWhy::kFailed)) == "failed" &&
                   std::string(rules::BackWhyId(BackWhy::kNotStarted)) == "not_started" &&
                   std::string(rules::BackWhyId(BackWhy::kNone)).empty(),
               "the ids of /api/ota");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
