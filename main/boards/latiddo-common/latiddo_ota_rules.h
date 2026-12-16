#ifndef LATIDDO_OTA_RULES_H
#define LATIDDO_OTA_RULES_H

#include <cctype>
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

}  // namespace latiddo_ota_rules

#endif  // LATIDDO_OTA_RULES_H
