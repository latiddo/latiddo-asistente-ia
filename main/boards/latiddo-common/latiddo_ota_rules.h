#ifndef LATIDDO_OTA_RULES_H
#define LATIDDO_OTA_RULES_H

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The rules of the update from the portal (0.6.7), without ESP-IDF (tests/ota_test.cc); the robot's
// part is latiddo_ota.h.
namespace latiddo_ota_rules {

// Where each board's updates are: <kBase><board>/latest.json, and the app it names
constexpr const char* kHost = "releases.latiddo.com";
constexpr const char* kBase = "https://releases.latiddo.com/robot/";

// "0.6.5b" < "0.6.6" < "0.6.6.1" < "0.6.7": dot-separated numbers; a letter after a number counts
// after it ("0.6.5" < "0.6.5b" < "0.6.6"). <0, 0, >0 as strcmp. Never throws.
inline int CompareVersions(const std::string& a, const std::string& b) {
    auto parts = [](const std::string& v) {
        std::vector<std::pair<long, std::string>> out;
        size_t i = 0;
        while (i <= v.size()) {
            size_t j = v.find('.', i);
            if (j == std::string::npos) j = v.size();
            const std::string p = v.substr(i, j - i);
            size_t k = 0;
            long n = 0;
            while (k < p.size() && isdigit(static_cast<unsigned char>(p[k])) && n < 100000000) {
                n = n * 10 + (p[k] - '0');
                k++;
            }
            out.push_back({k == 0 && !p.empty() ? -1 : n, p.substr(k)});  // no number: before any
            i = j + 1;
        }
        return out;
    };
    const auto x = parts(a), y = parts(b);
    for (size_t i = 0; i < x.size() || i < y.size(); i++) {
        const std::pair<long, std::string> none{0, ""};
        const auto& p = i < x.size() ? x[i] : none;
        const auto& q = i < y.size() ? y[i] : none;
        if (p.first != q.first) return p.first < q.first ? -1 : 1;
        if (p.second != q.second) return p.second < q.second ? -1 : 1;
    }
    return 0;
}

// The app's address from latest.json: a name next to it ("latiddo-0.6.7-app.bin", resolved against
// <kBase><board>/) or https://releases.latiddo.com/...; anything else is refused ("")
inline std::string AppUrl(const std::string& board, const std::string& url) {
    if (url.empty() || url.find("..") != std::string::npos) {
        return "";
    }
    const std::string https = std::string("https://") + kHost + "/";
    if (url.compare(0, https.size(), https) == 0) {
        return url;
    }
    if (url.find("://") != std::string::npos || url[0] == '/' || url.find('\\') != std::string::npos) {
        return "";
    }
    for (char c : url) {
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '/')) {
            return "";
        }
    }
    return std::string(kBase) + board + "/" + url;
}

// A SHA-256 written as 64 hex digits (either case) equals these 32 bytes
inline bool SameSha256(const std::string& hex, const unsigned char* digest) {
    if (hex.size() != 64) {
        return false;
    }
    static const char* kHex = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        const char hi = static_cast<char>(tolower(static_cast<unsigned char>(hex[2 * i])));
        const char lo = static_cast<char>(tolower(static_cast<unsigned char>(hex[2 * i + 1])));
        if (hi != kHex[digest[i] >> 4] || lo != kHex[digest[i] & 0xF]) {
            return false;
        }
    }
    return true;
}

// 0.6.31: when a new app (pending, after an update) is kept. Only Latiddo confirms it, never the
// answer of the AI's server: confirm_ms after the audio service and the screen are up, with or
// without Wi-Fi (a good version never goes back for being switched off without Wi-Fi). A crash or a
// restart before that: the bootloader starts the previous app again.
// ReadyAt: the time it counts from (now), or -1 when the audio or the screen did not start (then
// it is never confirmed: the next restart goes back).
inline int64_t ReadyAt(bool audio_started, bool display_started, int64_t now_ms) {
    return audio_started && display_started ? now_ms : -1;
}
enum class Keep { kNothing, kWait, kNow };  // not pending: nothing to do
inline Keep KeepNewApp(bool pending, int64_t ready_ms, int64_t now_ms, int64_t confirm_ms) {
    if (!pending) return Keep::kNothing;
    if (ready_ms < 0 || now_ms < ready_ms) return Keep::kWait;
    return now_ms - ready_ms >= confirm_ms ? Keep::kNow : Keep::kWait;
}

// ---------------------------------------------------------------- 0.6.32: «Volver a la X»
// Latiddo's description of an app (latiddo_app_desc.h), read from the bytes at its offset 288: the
// mark «LTDD», the layout, the version and the board, both NUL-terminated and printable. Anything
// else (an app before 0.6.32, another firmware, an erased slot): not marked.
struct AppDesc {
    bool marked = false;
    std::string version, board;
};
inline AppDesc ParseAppDesc(const unsigned char* b, size_t n) {
    AppDesc d;
    if (b == nullptr || n < 72) return d;
    auto u32 = [b](size_t i) {
        return static_cast<uint32_t>(b[i]) | static_cast<uint32_t>(b[i + 1]) << 8 |
               static_cast<uint32_t>(b[i + 2]) << 16 | static_cast<uint32_t>(b[i + 3]) << 24;
    };
    if (u32(0) != 0x4444544Cu || u32(4) != 1u) return d;
    auto text = [b](size_t at, size_t size, std::string* out) {
        for (size_t i = 0; i < size; i++) {
            const unsigned char c = b[at + i];
            if (c == 0) return i > 0;
            if (c < 0x20 || c > 0x7e) return false;
            out->push_back(static_cast<char>(c));
        }
        return false;  // no NUL
    };
    std::string v, bd;
    if (!text(8, 24, &v) || !text(32, 40, &bd)) return d;
    d.marked = true;
    d.version = v;
    d.board = bd;
    return d;
}

// The version «Volver a la X» names, or "" (no button). The other slot must hold an app that can be
// started (other_valid). Marked (0.6.32 or later): its own version, if it is this board and not
// this same version nor the one that just failed. Not marked (0.6.31 or older): the name kept in
// the NVS ("other") only when it was written for that very app: the ELF SHA-256 kept with it
// ("other_sha", from 0.6.32) equals the other slot's. Otherwise (written by esptool or the web
// installer, or a name from before 0.6.32): unknown, no button (until 0.6.31 it showed an old name).
inline std::string PreviousVersion(bool other_valid, const AppDesc& other, const std::string& other_sha,
                                   const std::string& nvs_other, const std::string& nvs_sha,
                                   const std::string& own_version, const std::string& own_board,
                                   const std::string& rolled_back) {
    if (!other_valid) return "";
    std::string v;
    if (other.marked) {
        if (other.board != own_board) return "";
        v = other.version;
    } else {
        if (nvs_sha.size() != 64 || nvs_sha != other_sha) return "";
        v = nvs_other;
    }
    if (v.empty() || v == own_version || v == rolled_back) return "";
    return v;
}

// 0.6.32: why it went back to the previous app (the update did not stay). reset: why this start
// happened; started: the new app reached latiddo_ota::OnStarted before it went back. Switched off
// (power-on: unplugged, the battery button, a power cut; started or not: an app that fails does not
// cut the power) or restarted (esp_restart, the reset pin, the USB) within the minute before it is
// kept: the version may be good, it can be installed again. Failed (a crash, a watchdog after it
// came up): it did not work here. Not started: any other way, it never came up.
enum class Reset { kPowerOn, kBrownout, kSoftware, kExternal, kPanic, kWatchdog, kOther };
enum class BackWhy { kNone, kNotStarted, kSwitchedOff, kRestarted, kFailed };
inline BackWhy WhyBack(bool rolled_back, bool started, Reset reset) {
    if (!rolled_back) return BackWhy::kNone;
    if (reset == Reset::kPowerOn || reset == Reset::kBrownout) return BackWhy::kSwitchedOff;
    if (!started) return BackWhy::kNotStarted;
    switch (reset) {
        case Reset::kPanic:
        case Reset::kWatchdog: return BackWhy::kFailed;
        default: return BackWhy::kRestarted;
    }
}
inline const char* BackWhyId(BackWhy w) {  // /api/ota "back_why"
    switch (w) {
        case BackWhy::kNotStarted: return "not_started";
        case BackWhy::kSwitchedOff: return "off";
        case BackWhy::kRestarted: return "restart";
        case BackWhy::kFailed: return "failed";
        default: return "";
    }
}

}  // namespace latiddo_ota_rules

#endif  // LATIDDO_OTA_RULES_H
