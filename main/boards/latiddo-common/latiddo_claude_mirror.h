#ifndef LATIDDO_CLAUDE_MIRROR_H
#define LATIDDO_CLAUDE_MIRROR_H

// The robot's copy of Claude Code's sessions (CcCore, latiddo_cc_core.h) kept equal to the
// bridge's, whatever hooks got lost on the way. Plain C++ (tests/claude_mirror_test.cc):
// - every event says which bridge sent it ("src", a short hash of the PC; 0: an older bridge) and
//   when the robot last heard of each session;
// - a resent event brings age_ms, how old it is on the PC: the session ages from then, so a
//   resend never keeps it alive longer than on the PC;
// - the snapshot (the bridge, every 2 min: every live session it knows, with its state) applies
//   them and ends the sessions of that bridge (or of an older one, without src) that are not in
//   it: a session whose last hook was lost ("te necesita" that never went), one of --test-hook,
//   one from before a reinstall. Never one heard in the last kSnapshotGraceMs (its hook may
//   have overtaken the snapshot) nor one of another bridge;
// - NeedsStale: "te necesita" no session in needs_you has been heard of for kNeedsStaleMs (the
//   bridge confirms it in every snapshot while it runs): only the dot.
#include <cstdint>

#include "latiddo_cc_core.h"
#include "latiddo_claude_rules.h"

namespace latiddo_claude_mirror {

constexpr uint32_t kSnapshotGraceMs = 15 * 1000;

struct Item {
    uint32_t sid = 0;
    CcInput in = CI_BAD;
    uint64_t ts = 0;
    uint32_t age_ms = 0;
};

class Mirror {
public:
    // One event (a hook or a resend). True if applied (not older than the session's last).
    bool Apply(CcCore& c, uint32_t sid, CcInput in, uint64_t ts, uint32_t age_ms, uint32_t src, uint32_t now) {
        const bool applied = ccApply(c, sid, in, ts, now);
        if (in == CI_END) {
            Forget(sid);
            return applied;
        }
        Hear(sid, src, now);  // news of the session, even an event older than its last one
        if (applied && age_ms > 0) {
            const int i = ccFind(c, sid);
            if (i >= 0) {
                c.s[i].seen = now - (age_ms >= CC_EXPIRE_MS ? CC_EXPIRE_MS - 1 : age_ms);
            }
        }
        return applied;
    }

    // The bridge's snapshot. Returns how many sessions it ended.
    int Snapshot(CcCore& c, const Item* items, int n, uint32_t src, uint32_t now) {
        for (int k = 0; k < n; k++) {
            Apply(c, items[k].sid, items[k].in, items[k].ts, items[k].age_ms, src, now);
        }
        int ended = 0;
        for (int i = 0; i < CC_MAX_SESS; i++) {
            if (!c.s[i].used) {
                continue;
            }
            const uint32_t sid = c.s[i].sid;
            bool listed = false;
            for (int k = 0; k < n && !listed; k++) {
                listed = items[k].sid == sid;
            }
            if (listed) {
                continue;
            }
            const Heard* h = Find(sid);
            if (h != nullptr && h->src != 0 && h->src != src) {
                continue;  // another bridge's (another PC)
            }
            if (h != nullptr && now - h->ms < kSnapshotGraceMs) {
                continue;  // just heard: its hook may have overtaken the snapshot
            }
            c.s[i].used = false;
            Forget(sid);
            ended++;
        }
        Prune(c);
        return ended;
    }

    // Some session needs you and none of those has been heard of for kNeedsStaleMs
    bool NeedsStale(const CcCore& c, uint32_t now) const {
        bool any = false;
        for (int i = 0; i < CC_MAX_SESS; i++) {
            if (ccSessEff(c.s[i], now) != CC_NEEDS) {
                continue;
            }
            any = true;
            const Heard* h = Find(c.s[i].sid);
            if (h != nullptr && now - h->ms < latiddo_claude_rules::kNeedsStaleMs) {
                return false;
            }
        }
        return any;
    }

private:
    struct Heard {
        bool used = false;
        uint32_t sid = 0;
        uint32_t src = 0;
        uint32_t ms = 0;
    };
    static constexpr int kSlots = CC_MAX_SESS * 2;
    Heard heard_[kSlots];

    const Heard* Find(uint32_t sid) const {
        for (const Heard& h : heard_) {
            if (h.used && h.sid == sid) {
                return &h;
            }
        }
        return nullptr;
    }

    void Hear(uint32_t sid, uint32_t src, uint32_t now) {
        Heard* slot = nullptr;
        for (Heard& h : heard_) {
            if (h.used && h.sid == sid) {
                slot = &h;
                break;
            }
        }
        if (slot == nullptr) {
            for (Heard& h : heard_) {
                if (!h.used) {
                    slot = &h;
                    break;
                }
            }
        }
        if (slot == nullptr) {  // full: the one heard of longest ago
            slot = &heard_[0];
            for (Heard& h : heard_) {
                if (now - h.ms > now - slot->ms) {
                    slot = &h;
                }
            }
        }
        if (!slot->used || slot->sid != sid) {
            *slot = Heard();  // a free slot, or another session's
        }
        slot->used = true;
        slot->sid = sid;
        if (src != 0 || slot->src == 0) {
            slot->src = src;  // an event without src (an older bridge) does not forget the src
        }
        slot->ms = now;
    }

    void Forget(uint32_t sid) {
        for (Heard& h : heard_) {
            if (h.used && h.sid == sid) {
                h = Heard();
            }
        }
    }

    // Only the sessions the core still has
    void Prune(const CcCore& c) {
        for (Heard& h : heard_) {
            if (h.used && ccFind(c, h.sid) < 0) {
                h = Heard();
            }
        }
    }
};

}  // namespace latiddo_claude_mirror

#endif  // LATIDDO_CLAUDE_MIRROR_H
