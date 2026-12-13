#include "latiddo_report_rules.h"

#include <cstdio>

namespace latiddo_report_rules {

namespace {

// SHA-256 (FIPS 180-4), small and plain: the device's summary only (a few dozen bytes)
constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t Rotr(uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

}  // namespace

std::string Sha256Hex(const std::string& bytes) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::string m = bytes;
    const uint64_t bits = static_cast<uint64_t>(bytes.size()) * 8;
    m += static_cast<char>(0x80);
    while (m.size() % 64 != 56) {
        m += static_cast<char>(0);
    }
    for (int i = 7; i >= 0; i--) {
        m += static_cast<char>((bits >> (i * 8)) & 0xff);
    }
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            w[i] = (static_cast<uint32_t>(static_cast<uint8_t>(m[off + i * 4])) << 24) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(m[off + i * 4 + 1])) << 16) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(m[off + i * 4 + 2])) << 8) |
                   static_cast<uint32_t>(static_cast<uint8_t>(m[off + i * 4 + 3]));
        }
        for (int i = 16; i < 64; i++) {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
        for (int i = 0; i < 64; i++) {
            const uint32_t t1 = k + (Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25)) + ((e & f) ^ (~e & g)) + kK[i] + w[i];
            const uint32_t t2 = (Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            k = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += k;
    }
    char out[65];
    for (int i = 0; i < 8; i++) {
        snprintf(out + i * 8, 9, "%08lx", static_cast<unsigned long>(h[i]));
    }
    return std::string(out, 64);
}

std::string DeviceId(const uint8_t mac[6]) {
    char buf[18];
    snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return Sha256Hex(std::string("latiddo-device:") + buf).substr(0, 16);
}

std::string CleanText(const std::string& in, size_t max_chars) {
    std::string out;
    size_t chars = 0;
    size_t i = 0;
    while (i < in.size() && chars < max_chars) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        if (len == 0 || i + len > in.size()) {
            i++;  // not UTF-8: left out
            continue;
        }
        bool ok = true;
        for (size_t k = 1; k < len; k++) {
            ok = ok && (static_cast<unsigned char>(in[i + k]) & 0xC0) == 0x80;
        }
        if (!ok) {
            i++;
            continue;
        }
        if (len == 1) {
            if (c == '\r') {
                if (i + 1 < in.size() && in[i + 1] == '\n') {
                    i++;
                    continue;  // CR LF: the LF comes next
                }
                out += '\n';
                chars++;
                i++;
                continue;
            }
            if ((c < 0x20 && c != '\n' && c != '\t') || c == 0x7F) {
                i++;
                continue;
            }
        }
        out.append(in, i, len);
        chars++;
        i += len;
    }
    // trimmed (spaces, tabs and line breaks at both ends)
    const size_t a = out.find_first_not_of(" \t\n");
    if (a == std::string::npos) {
        return "";
    }
    const size_t b = out.find_last_not_of(" \t\n");
    return out.substr(a, b - a + 1);
}

std::string JsonString(const std::string& s) {
    std::string out = "\"";
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += ch;
                }
        }
    }
    return out + "\"";
}

std::string BoardKey(const std::string& board_name) {
    // the board's name without the other board's full name as a literal: make_robot_release.py
    // refuses an app that carries the other board's name (0.6.13)
    constexpr const char* kPrefix = "latiddo-";
    if (board_name.rfind(kPrefix, 0) != 0) {
        return "";
    }
    const std::string rest = board_name.substr(8);
    if (rest == "proto") {
        return "diy";
    }
    if (rest == "waveshare-154") {
        return "waveshare";
    }
    return "";
}

const char* ResetName(int reason) {
    // esp_reset_reason_t
    switch (reason) {
        case 1: return "power_on";
        case 2: return "external";
        case 3: return "software";
        case 4: return "panic";
        case 5: return "int_watchdog";
        case 6: return "task_watchdog";
        case 7: return "watchdog";
        case 8: return "deep_sleep";
        case 9: return "brownout";
        case 10: return "sdio";
        case 11: return "usb";
        case 12: return "jtag";
        case 13: return "efuse";
        case 14: return "power_glitch";
        case 15: return "cpu_lockup";
        default: return "unknown";
    }
}

std::string Payload(const std::string& device, const std::string& board, const std::string& version,
                    const std::string& commit, const std::string& text_json, const Tech* tech) {
    std::string out = "{\"device\":" + JsonString(device) + ",\"board\":" + JsonString(board) +
                      ",\"version\":" + JsonString(version) + ",\"commit\":" + JsonString(commit) +
                      ",\"text\":" + text_json + ",\"tech\":";
    if (tech == nullptr) {
        return out + "null}";
    }
    out += "{\"reset\":" + JsonString(tech->reset) + ",\"uptime_s\":" + std::to_string(tech->uptime_s) +
           ",\"heap_internal\":" + std::to_string(tech->heap_internal) +
           ",\"heap_internal_min\":" + std::to_string(tech->heap_internal_min) +
           ",\"psram_free\":" + std::to_string(tech->psram_free) + ",\"rssi\":" + std::to_string(tech->rssi) +
           ",\"events\":" + (tech->events_json.empty() ? std::string("[]") : tech->events_json) + "}";
    return out + "}";
}

int SentToday(const DayCount& c, int today) {
    return c.day == today ? c.sent : 0;
}

bool CanSend(const DayCount& c, int today) {
    return SentToday(c, today) < kMaxPerDay;
}

bool RetryAfter(int attempt, int code) {
    return attempt == 0 && code < 0;
}

DayCount AfterSend(const DayCount& c, int today) {
    DayCount n;
    n.day = today;
    n.sent = SentToday(c, today) + 1;
    return n;
}

}  // namespace latiddo_report_rules
