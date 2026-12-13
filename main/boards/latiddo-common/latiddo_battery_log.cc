#include "latiddo_battery_log.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace latiddo_battery_log {

namespace {

constexpr uint16_t kMarker = 0x5AA5;

uint16_t Crc16(const uint8_t* p, size_t n) {  // CRC-16/CCITT-FALSE
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        crc ^= static_cast<uint16_t>(p[i]) << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

void Put16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void Put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint16_t Get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
uint32_t Get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

// [0..3] sequence, [4..7] time, [8..9] mV, [10] %, [11] flags, [12..13] CRC of 0..11,
// [14..15] marker. Erased flash (0xFF) never decodes: the marker and the CRC do not match.
void Encode(uint32_t seq, const Entry& e, uint8_t out[kEntrySize]) {
    Put32(out, seq);
    Put32(out + 4, e.time);
    Put16(out + 8, e.mv);
    out[10] = e.pct;
    out[11] = e.flags;
    Put16(out + 12, Crc16(out, 12));
    Put16(out + 14, kMarker);
}

bool Decode(const uint8_t in[kEntrySize], uint32_t* seq, Entry* e) {
    if (Get16(in + 14) != kMarker || Get16(in + 12) != Crc16(in, 12)) {
        return false;
    }
    *seq = Get32(in);
    if (*seq == 0 || *seq == 0xFFFFFFFF) {
        return false;
    }
    e->time = Get32(in + 4);
    e->mv = Get16(in + 8);
    e->pct = in[10];
    e->flags = in[11];
    return true;
}

size_t Log::Load() {
    std::vector<std::pair<uint32_t, Entry>> found;
    uint32_t best_seq = 0;
    size_t best_slot = 0;
    std::vector<uint8_t> sector(kSectorSize);
    const size_t per_sector = kSectorSize / kEntrySize;
    for (size_t s = 0; s * kSectorSize < flash_.size; s++) {
        if (!flash_.read(s * kSectorSize, sector.data(), kSectorSize)) {
            continue;
        }
        for (size_t i = 0; i < per_sector; i++) {
            uint32_t seq = 0;
            Entry e;
            if (!Decode(sector.data() + i * kEntrySize, &seq, &e)) {
                continue;
            }
            found.emplace_back(seq, e);
            if (seq > best_seq) {
                best_seq = seq;
                best_slot = s * per_sector + i;
            }
        }
    }
    if (found.empty()) {
        seq_ = 1;
        next_ = 0;
        entries_.clear();
        return 0;
    }
    seq_ = best_seq + 1;
    next_ = (best_slot + 1) % slots();
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    entries_.clear();
    const size_t from = found.size() > kKeep ? found.size() - kKeep : 0;
    for (size_t i = from; i < found.size(); i++) {
        entries_.push_back(found[i].second);
    }
    return found.size();
}

bool Log::Append(const Entry& e) {
    if (slots() == 0) {
        return false;
    }
    // Flash can only be written where it is erased: a slot left half-written by a power cut is
    // skipped (the sector of the next slot is erased when the ring enters it)
    size_t offset = next_ * kEntrySize;
    for (size_t tries = 0; offset % kSectorSize != 0 && tries < kSectorSize / kEntrySize; tries++) {
        uint8_t probe[kEntrySize];
        bool erased = flash_.read(offset, probe, kEntrySize);
        for (size_t i = 0; erased && i < kEntrySize; i++) {
            erased = probe[i] == 0xFF;
        }
        if (erased) {
            break;
        }
        next_ = (next_ + 1) % slots();
        offset = next_ * kEntrySize;
    }
    if (offset % kSectorSize == 0 && !flash_.erase_sector(offset)) {
        return false;
    }
    uint8_t raw[kEntrySize];
    Encode(seq_, e, raw);
    if (!flash_.write(offset, raw, kEntrySize)) {
        return false;
    }
    seq_++;
    next_ = (next_ + 1) % slots();
    entries_.push_back(e);
    if (entries_.size() > kKeep) {
        entries_.erase(entries_.begin());
    }
    return true;
}

const char* BootName(Boot b) {
    switch (b) {
        case Boot::kPowerOn: return "power_on";
        case Boot::kRestart: return "restart";
        case Boot::kFault: return "fault";
        case Boot::kBrownout: return "brownout";
        case Boot::kOther: return "other";
        case Boot::kNone: break;
    }
    return "";
}

std::vector<Entry> Log::Since(uint32_t from) const {
    std::vector<Entry> out;
    for (const Entry& e : entries_) {
        if (e.time >= from) {
            out.push_back(e);
        }
    }
    return out;
}

Summary Analyse(const std::vector<Entry>& entries, int low, int empty) {
    Summary s;
    for (size_t i = 1; i < entries.size(); i++) {
        const Entry& a = entries[i - 1];
        const Entry& b = entries[i];
        const bool down = !(b.flags & kCharging);
        if (down && b.pct <= low && a.pct > low) s.crossed_low = b.time;
        if (down && b.pct <= empty && a.pct > empty) s.crossed_empty = b.time;
        const Boot boot = BootOf(b.flags);
        if (boot != Boot::kNone ||
            (b.time > a.time && b.time - a.time > static_cast<uint32_t>(kOffGapSeconds))) {
            s.last_off = a.time;
            s.back_on = b.time;
            s.off_reason = boot;
        }
    }
    return s;
}

}  // namespace latiddo_battery_log
