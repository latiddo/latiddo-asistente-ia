// The robot's copy of Claude Code's sessions kept equal to the bridge's (latiddo_claude_mirror.h),
// with the notices of latiddo_claude_rules on top: lost hooks, the snapshot every 2 min, two PCs.
//   (latiddo-common/tests) g++ -std=c++20 -Wall -Wextra -I.. claude_mirror_test.cc ../latiddo_claude_rules.cc -o claude_mirror_test
// (o "python -m ziglang c++ ..." si no hay g++). Sale con 0 si todo pasa.
#include <cstdio>
#include <string>

#include "latiddo_claude_extras.h"
#include "latiddo_claude_mirror.h"
#include "latiddo_claude_rules.h"

using namespace latiddo_claude_rules;
using latiddo_claude_mirror::Item;
using latiddo_claude_mirror::Mirror;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) {
        failures++;
    }
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

constexpr uint32_t kPc = 0xA1B2C3D4;     // this PC's bridge
constexpr uint32_t kOther = 0x0BADF00D;  // another PC's
constexpr uint32_t kMin = 60 * 1000;

struct Robot {
    CcCore core;
    Mirror mirror;
    Notices notices;
    Settings settings;
    uint32_t now = 1000;
    uint64_t ts = 1;
    Robot() { ccReset(core); }
    void Hook(uint32_t sid, CcInput in, uint32_t src = kPc) { mirror.Apply(core, sid, in, ts++, 0, src, now); }
    int Snap(const Item* items, int n, uint32_t src = kPc) { return mirror.Snapshot(core, items, n, src, now); }
    Output Tick(uint32_t step = 250) {
        now += step;
        Input i;
        i.global = ccGlobal(core, now);
        i.needs_seq = core.needs_seq;
        i.done_seq = core.done_seq;
        i.done_fresh = core.has_final && core.final_st == CC_DONE && now - core.final_ms < kDoneFreshMs;
        i.free = true;
        i.needs_free = true;
        i.needs_stale = mirror.NeedsStale(core, now);
        i.face = true;
        return notices.Tick(i, settings);
    }
    void Wait(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 1000) {
            Tick(1000);
        }
    }
};

}  // namespace

int main() {
    printf("-- a lost hook: the snapshot puts it right\n");
    {
        Robot r;
        r.Tick();
        r.Hook(0x7E57C0DE, CI_NEEDS);  // --test-hook needs_you reached the robot ...
        Output o = r.Tick();
        Check("needs you: full screen", o.needs && o.needs_new);
        // ... its "done" did not. The bridge's snapshot, 1 min later: that session is done (idle)
        r.Wait(kMin);
        Item it{0x7E57C0DE, CI_IDLE, r.ts++, 30 * 1000};
        r.Snap(&it, 1);
        o = r.Tick();
        Check("snapshot says idle: «te necesita» goes", !o.needs && !o.dot);
        Check("... no wink (a snapshot is never news)", !o.wink);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x11111111, CI_NEEDS);
        r.Tick();
        r.Wait(kMin);
        Item it{0x11111111, CI_WORKING, r.ts++, 20 * 1000};
        r.Snap(&it, 1);
        Check("snapshot says working: it goes", !r.Tick().needs);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x22222222, CI_NEEDS);  // a session the bridge no longer has (test, before a reinstall)
        r.Tick();
        r.Wait(kMin);
        Item it{0x33333333, CI_IDLE, r.ts++, 5000};   // the bridge only knows another one
        const int ended = r.Snap(&it, 1);
        Output o = r.Tick();
        Check("a session not in the snapshot: ended, «te necesita» goes", ended == 1 && !o.needs && !o.dot);
        Check("... the listed one stays", ccFind(r.core, 0x33333333) >= 0 && ccFind(r.core, 0x22222222) < 0);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x22222222, CI_NEEDS);
        r.Tick();
        r.Wait(kMin);
        r.Snap(nullptr, 0);
        Check("an empty snapshot (no live session on the PC): it goes", !r.Tick().needs && r.core.s[0].used == false);
    }

    printf("\n-- what a snapshot never does\n");
    {
        Robot r;
        r.Tick();
        r.Hook(0x44444444, CI_NEEDS);
        r.Tick();
        r.Wait(5000);   // heard 5 s ago: the snapshot was built before its hook
        r.Snap(nullptr, 0);
        Check("a session heard in the last 15 s: kept", r.Tick().needs);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x55555555, CI_NEEDS, kOther);   // from another PC
        r.Tick();
        r.Wait(kMin);
        r.Snap(nullptr, 0, kPc);
        Check("another PC's session: kept", r.Tick().needs && ccFind(r.core, 0x55555555) >= 0);
        r.Snap(nullptr, 0, kOther);
        Check("... its own bridge's snapshot ends it", !r.Tick().needs);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x66666666, CI_NEEDS, 0);   // an older bridge, without src
        r.Tick();
        r.Wait(kMin);
        r.Snap(nullptr, 0, kPc);
        Check("a session from an older bridge (no src): ended", !r.Tick().needs);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x77777777, CI_NEEDS);
        Output o = r.Tick();
        Check("needs you: its tone once", o.needs_new && o.sound == Sound::kToneNeeds);
        r.Wait(kMin);
        Item it{0x77777777, CI_NEEDS, 1, 60 * 1000};   // the same event resent
        r.Snap(&it, 1);
        o = r.Tick();
        Check("the snapshot confirms it: still on, no second beep", o.needs && !o.needs_new && o.sound == Sound::kNone);
    }
    {
        Robot r;
        r.Tick();
        r.Wait(kMin);
        Item it{0x88888888, CI_NEEDS, r.ts++, 30 * 1000};   // its hook was lost: the snapshot brings it
        r.Snap(&it, 1);
        Output o = r.Tick();
        Check("a lost needs_you hook: the snapshot shows it, with its tone", o.needs && o.needs_new && o.sound == Sound::kToneNeeds);
    }
    {
        Robot r;
        r.Tick();
        r.Hook(0x99999999, CI_DONE);
        r.Tick();
        r.Wait(3 * kMin);
        Item it{0x99999999, CI_IDLE, 1, 3 * kMin};   // done, resent as idle (older ts: ignored)
        r.Snap(&it, 1);
        Check("done resent as idle: no second wink", !r.Tick().wink);
    }

    printf("\n-- age: a resend never keeps a session alive longer than on the PC\n");
    {
        Robot r;
        r.Tick();
        r.Wait(kMin);
        Item it{0xAAAAAAAA, CI_WORKING, r.ts++, 9 * kMin};   // working for 9 min on the PC
        r.Snap(&it, 1);
        Check("working 9 min old: working", ccGlobal(r.core, r.now) == CC_WORKING);
        r.Wait(2 * kMin);
        Check("... 2 min later (11 min on the PC): stopped, as on the PC", ccGlobal(r.core, r.now) == CC_NONE);
    }

    printf("\n-- no news of «te necesita» for 10 min: the dot\n");
    {
        Robot r;
        r.Tick();
        r.Hook(0xBBBBBBBB, CI_NEEDS);
        r.Tick();
        r.Hook(0xCCCCCCCC, CI_WORKING);   // another session keeps sending hooks
        r.Wait(9 * kMin);
        r.Hook(0xCCCCCCCC, CI_WORKING);
        Output o = r.Tick();
        Check("9 min: still full screen", o.needs);
        r.Wait(90 * 1000);
        r.Hook(0xCCCCCCCC, CI_WORKING);
        o = r.Tick();
        Check("10.5 min with no news of that session (others do not count): only the dot", !o.needs && o.dot);
        Item items[2] = {{0xBBBBBBBB, CI_NEEDS, 2, 11 * kMin}, {0xCCCCCCCC, CI_WORKING, r.ts++, 0}};
        r.Snap(items, 2);
        o = r.Tick();
        Check("... the snapshot confirms it: full screen again", o.needs);
    }

    printf("\n-- 0.6.15 (bridge 1.4): automatic turns and the project (latiddo_claude_extras.h)\n");
    {
        using latiddo_claude_extras::CleanProject;
        using latiddo_claude_extras::Extras;
        using latiddo_claude_extras::Working;
        Check("project: as it comes", CleanProject("latiddo-web") == "latiddo-web");
        Check("project: nullptr -> empty", CleanProject(nullptr).empty());
        Check("project: control characters out, spaces at the ends out", CleanProject("  a\tb\x07" "c  ") == "abc");
        std::string ene;
        for (int i = 0; i < 30; i++) ene += "\xC3\xB1";   // ñ x 30 = 60 bytes
        Check("project: at most 48 bytes, never half a character", CleanProject(ene.c_str()).size() == 48);
        std::string jp;
        for (int i = 0; i < 20; i++) jp += "\xE6\x97\xA5";  // 日 x 20 = 60 bytes
        Check("project: 3-byte characters cut at 48 (16 of them)", CleanProject(jp.c_str()) == jp.substr(0, 48));
        Check("project: only spaces -> empty", CleanProject("   ").empty());

        Robot r;
        Extras x;
        auto hook = [&](uint32_t sid, CcInput in, bool a, const char* project) {
            if (r.mirror.Apply(r.core, sid, in, r.ts++, 0, kPc, r.now) && in != CI_END) {
                x.Set(r.core, sid, a, CleanProject(project));
            }
        };
        hook(0x11111111, CI_WORKING, false, "latiddo-web");
        Working w = x.Count(r.core, r.now);
        Check("one session of yours working: 1, with its project", w.count == 1 && w.project == "latiddo-web");
        Check("... global working", x.Global(r.core, r.now) == CC_WORKING);
        hook(0x22222222, CI_WORKING, true, "otro");
        w = x.Count(r.core, r.now);
        Check("plus an automatic turn: still 1 and the same project", w.count == 1 && w.project == "latiddo-web");
        hook(0x33333333, CI_WORKING, false, nullptr);
        w = x.Count(r.core, r.now);
        Check("two of yours: 2, no project", w.count == 2 && w.project.empty());
        hook(0x11111111, CI_DONE, false, nullptr);
        hook(0x33333333, CI_DONE, false, nullptr);
        w = x.Count(r.core, r.now);
        Check("only the automatic one working: 0", w.count == 0);
        Check("... global: done (as if it were not there), not working", x.Global(r.core, r.now) == CC_DONE);
        Check("... while ccGlobal says working (the Pulse's logic, unchanged)", ccGlobal(r.core, r.now) == CC_WORKING);
        hook(0x22222222, CI_NEEDS, true, nullptr);
        Check("an automatic turn that needs you: needs_you", x.Global(r.core, r.now) == CC_NEEDS);
        hook(0x22222222, CI_DONE, true, nullptr);
        hook(0x22222222, CI_WORKING, false, "latiddo-web");
        w = x.Count(r.core, r.now);
        Check("your next turn in that session: it counts again", w.count == 1 && w.project == "latiddo-web");
        hook(0x22222222, CI_WORKING, false, nullptr);
        Check("a working hook without project (switch off): no project", x.Count(r.core, r.now).project.empty());
        hook(0x22222222, CI_END, false, nullptr);
        Check("ended: 0", x.Count(r.core, r.now).count == 0);

        // An older bridge (no auto, no project): as 0.6.14
        Robot o;
        Extras y;
        o.mirror.Apply(o.core, 0x44444444, CI_WORKING, o.ts++, 0, 0, o.now);
        Check("older bridge: counts, no project", y.Count(o.core, o.now).count == 1 && y.Global(o.core, o.now) == CC_WORKING);

        // Eight sessions and more: the slots follow CcCore
        Robot m;
        Extras z;
        for (uint32_t k = 1; k <= 12; k++) {
            m.now += 1000;
            m.mirror.Apply(m.core, 0x50000000 + k, CI_WORKING, m.ts++, 0, kPc, m.now);
            z.Set(m.core, 0x50000000 + k, k % 2 == 0, "p");
        }
        Check("12 sessions in 8 places: the 8 newest, 4 of them yours", z.Count(m.core, m.now).count == 4);
        // A working session stopped (10 min without news): it does not count
        Robot s;
        Extras q;
        s.mirror.Apply(s.core, 0x66666666, CI_WORKING, s.ts++, 0, kPc, s.now);
        q.Set(s.core, 0x66666666, false, "p");
        s.now += 11 * kMin;
        Check("working with no news for 11 min: 0, global none", q.Count(s.core, s.now).count == 0 &&
                                                                    q.Global(s.core, s.now) == CC_NONE);
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
