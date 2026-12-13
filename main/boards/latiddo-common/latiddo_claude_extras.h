#ifndef LATIDDO_CLAUDE_EXTRAS_H
#define LATIDDO_CLAUDE_EXTRAS_H

// What the bridge (1.4) says of each Claude Code session besides its state (0.6.15), kept beside
// CcCore so that latiddo_cc_core.h stays the Pulse's copy. Plain C++ (tests/claude_mirror_test.cc):
// - "auto": a turn Claude Code started by itself (a background task's notice): it does not count
//   as «trabajando» (the line at the bottom, the portal's state). «Claude te necesita» and «Listo»
//   still come from it as from any other;
// - "project": the name of the session's folder (only the folder, never the path), only when the
//   bridge's switch «Nombre del proyecto en «trabajando»» is on for this Latiddo (off by default).
// An older bridge sends neither: every session counts and no project, as in 0.6.14.
#include <cstdint>
#include <cstring>
#include <string>

#include "latiddo_cc_core.h"

namespace latiddo_claude_extras {

constexpr size_t kProjectMaxBytes = 48;  // the bridge sends at most 24 characters, 48 bytes

// The project as it may be shown: without control characters, at most kProjectMaxBytes bytes cut
// at a UTF-8 character boundary, without spaces at the ends; "" for nullptr
inline std::string CleanProject(const char* s) {
    std::string out;
    if (s == nullptr) {
        return out;
    }
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p != 0; p++) {
        if (*p < 0x20 || *p == 0x7F) {
            continue;
        }
        out.push_back(static_cast<char>(*p));
    }
    if (out.size() > kProjectMaxBytes) {
        size_t n = kProjectMaxBytes;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) {
            n--;  // out[n] continues a character: cut before that character
        }
        out.resize(n);
    }
    const size_t a = out.find_first_not_of(' ');
    if (a == std::string::npos) {
        return std::string();
    }
    return out.substr(a, out.find_last_not_of(' ') - a + 1);
}

// The sessions working now that count (not automatic) and, when there is only one, its project
struct Working {
    int count = 0;
    std::string project;  // "" when not sent, or with count != 1
};

class Extras {
public:
    // The last event applied of session sid (after ccApply / Mirror): its "auto" and "project".
    // Slots of sessions CcCore no longer has are freed first.
    void Set(const CcCore& c, uint32_t sid, bool auto_turn, const std::string& project) {
        Prune(c);
        Slot* slot = nullptr;
        for (Slot& s : slots_) {
            if (s.used && s.sid == sid) {
                slot = &s;
                break;
            }
        }
        for (int i = 0; slot == nullptr && i < CC_MAX_SESS; i++) {
            if (!slots_[i].used) {
                slot = &slots_[i];
            }
        }
        if (slot == nullptr) {
            return;  // never: CcCore has at most CC_MAX_SESS sessions, all of them here
        }
        slot->used = true;
        slot->sid = sid;
        slot->auto_turn = auto_turn;
        slot->project = project;
    }

    bool Auto(uint32_t sid) const {
        const Slot* s = Find(sid);
        return s != nullptr && s->auto_turn;
    }

    Working Count(const CcCore& c, uint32_t now) const {
        Working w;
        for (int i = 0; i < CC_MAX_SESS; i++) {
            if (ccSessEff(c.s[i], now) != CC_WORKING || Auto(c.s[i].sid)) {
                continue;
            }
            w.count++;
            const Slot* s = Find(c.s[i].sid);
            w.project = s != nullptr ? s->project : std::string();
        }
        if (w.count != 1) {
            w.project.clear();
        }
        return w;
    }

    // ccGlobal without the automatic turns: needs_you as always; working only when a session that
    // counts works; else, as ccGlobal, the last done / error while recent, else none
    CcState Global(const CcCore& c, uint32_t now) const {
        bool work = false;
        for (int i = 0; i < CC_MAX_SESS; i++) {
            const CcState e = ccSessEff(c.s[i], now);
            if (e == CC_NEEDS) {
                return CC_NEEDS;
            }
            if (e == CC_WORKING && !Auto(c.s[i].sid)) {
                work = true;
            }
        }
        if (work) {
            return CC_WORKING;
        }
        if (c.has_final && now - c.final_ms < CC_RECENT_MS) {
            return c.final_st;
        }
        return CC_NONE;
    }

private:
    struct Slot {
        bool used = false;
        uint32_t sid = 0;
        bool auto_turn = false;
        std::string project;
    };
    Slot slots_[CC_MAX_SESS];

    const Slot* Find(uint32_t sid) const {
        for (const Slot& s : slots_) {
            if (s.used && s.sid == sid) {
                return &s;
            }
        }
        return nullptr;
    }

    void Prune(const CcCore& c) {
        for (Slot& s : slots_) {
            if (s.used && ccFind(c, s.sid) < 0) {
                s = Slot();
            }
        }
    }
};

}  // namespace latiddo_claude_extras

#endif  // LATIDDO_CLAUDE_EXTRAS_H
