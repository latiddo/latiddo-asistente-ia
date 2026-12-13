// Unit tests of latiddo_claude_rules (when each Claude notice shows), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. claude_rules_test.cc ../latiddo_claude_rules.cc -o claude_rules_test
// The Claude Code events go through the Pulse's own logic (latiddo_cc_core.h), as on the robot.
#include <cstdio>
#include <string>

#include "latiddo_cc_core.h"
#include "latiddo_claude_rules.h"

using namespace latiddo_claude_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct Robot {
    CcCore core;
    Notices notices;
    Settings settings;
    uint32_t now = 1000;
    uint64_t ts = 1;
    bool free = true;
    bool stale = false;
    int needs_free = -1;   // -1: the same as free (only the Focus break differs)
    bool face = true;
    Screen screen = Screen::kFace;
    bool dimmed = false;
    bool silence = false;
    Robot() { ccReset(core); }
    void Event(uint32_t sid, CcInput in) { ccApply(core, sid, in, ts++, now); }
    Output Tick(uint32_t step = 250) {
        now += step;
        Input i;
        i.global = ccGlobal(core, now);
        i.needs_seq = core.needs_seq;
        i.done_seq = core.done_seq;
        i.done_fresh = core.has_final && core.final_st == CC_DONE && now - core.final_ms < kDoneFreshMs;
        i.free = free;
        i.needs_free = needs_free < 0 ? free : needs_free != 0;
        i.needs_stale = stale;
        i.face = face;
        i.screen = screen;
        i.dimmed = dimmed;
        i.silence = silence;
        return notices.Tick(i, settings);
    }
};

}  // namespace

int main() {
    printf("-- «Claude te necesita»\n");
    {
        Robot r;
        r.Tick();
        r.Event(0xA1, CI_WORKING);
        Output o = r.Tick();
        Check("working: only the bottom text (on by default since 0.6.15)", !o.needs && o.working && !o.dot);
        r.Event(0xA1, CI_NEEDS);
        o = r.Tick();
        Check("needs you, screen free: full screen", o.needs && o.needs_new);
        Check("... with its own tone («… con sonido» on by default)", o.sound == Sound::kToneNeeds);
        o = r.Tick();
        Check("next tick: still on, no second beep", o.needs && !o.needs_new && o.sound == Sound::kNone);
        r.Event(0xA1, CI_NEEDS);  // PermissionRequest + Notification: one notice
        o = r.Tick();
        Check("the same need twice: one notice", o.needs && !o.needs_new);
        r.Event(0xA1, CI_WORKING);
        o = r.Tick();
        Check("Claude Code goes on: it goes", !o.needs);
    }
    {
        Robot r;
        r.Tick();
        r.Event(1, CI_NEEDS);
        Output o = r.Tick();
        Check("a click takes it away", o.needs && r.notices.Dismiss() && !r.Tick().needs);
        Check("... and it does not come back for the same need", !r.Tick(60000).needs);
        r.Event(1, CI_WORKING);
        r.Tick();
        r.Event(1, CI_NEEDS);
        o = r.Tick();
        Check("needs you again later: it comes again", o.needs && o.needs_new);
        Check("a click when it is not on: not used up", r.notices.Dismiss() && !r.notices.Dismiss());
    }
    {
        Robot r;
        r.Tick();
        r.free = false;  // a conversation, the Focus or an alert
        r.Event(2, CI_NEEDS);
        Output o = r.Tick();
        Check("screen busy (Focus, conversation, alert): only the dot", !o.needs && o.dot);
        Check("... no beep then", o.sound == Sound::kNone);
        o = r.Tick(60000);
        Check("still busy a minute later: still the dot", o.dot && !o.needs);
        r.free = true;
        o = r.Tick();
        Check("screen free again and still needed: it comes, with its beep", o.needs && o.needs_new && o.sound == Sound::kToneNeeds && !o.dot);
        r.free = false;
        o = r.Tick();
        Check("a conversation over it: it hides (the dot)", !o.needs && o.dot);
        r.free = true;
        Check("... and comes back afterwards", r.Tick().needs);
    }
    {
        Robot r;
        r.Tick();
        r.free = false;
        r.Event(3, CI_NEEDS);
        r.Tick();
        r.Event(3, CI_WORKING);  // Claude Code went on while the robot was busy
        r.free = true;
        Output o = r.Tick();
        Check("no longer needed when the screen is free: nothing", !o.needs && !o.dot);
    }
    {
        Robot r;
        r.Tick();
        r.silence = true;
        r.Event(4, CI_NEEDS);
        Output o = r.Tick();
        Check("silence mode: on screen, without beep or voice", o.needs && o.sound == Sound::kNone);
        Robot v;
        v.settings.sound = false;
        v.Tick();
        v.Event(5, CI_NEEDS);
        const Output q = v.Tick();
        Check("«… con sonido» off: on screen, no sound at all", q.needs && q.sound == Sound::kNone);
        Robot d;
        d.Tick();
        d.dimmed = true;
        d.Event(6, CI_NEEDS);
        Check("dimmed on battery: it shows (latiddo_claude wakes the screen)", d.Tick().needs_new);
    }
    {
        Robot r;
        r.settings.needs = false;
        r.Tick();
        r.Event(7, CI_NEEDS);
        Output o = r.Tick();
        Check("«Claude te necesita» off: nothing, not even the dot", !o.needs && !o.dot);
        r.settings.needs = true;
        Check("switched on later: the old need does not come back", !r.Tick().needs);
        Robot b;
        b.Event(8, CI_NEEDS);  // before the first tick (before start-up)
        Check("a need from before the first tick: not shown", !b.Tick().needs);
    }

    printf("\n-- no news from the bridge for 10 min: only the dot\n");
    {
        Robot r;
        r.Tick();
        r.Event(40, CI_NEEDS);
        Output o = r.Tick();
        Check("needs you: full screen", o.needs && o.needs_new);
        r.stale = true;
        o = r.Tick();
        Check("... 10 min without news: no full screen, the dot, no sound",
              !o.needs && o.dot && o.sound == Sound::kNone);
        o = r.Tick();
        Check("... still the dot", !o.needs && o.dot);
        r.stale = false;      // the bridge confirms it (its resend)
        o = r.Tick();
        Check("... news confirm it: full screen again, with its beep", o.needs && o.needs_new && o.sound == Sound::kToneNeeds);
        r.stale = true;
        r.Tick();
        r.Event(40, CI_WORKING);   // then Claude Code goes on
        r.stale = false;
        o = r.Tick();
        Check("... resolved while stale: nothing (no screen, no dot)", !o.needs && !o.dot);
        Robot s;
        s.Tick();
        s.stale = true;
        s.Event(41, CI_NEEDS);
        o = s.Tick();
        Check("a needs you that arrives stale (cannot, but): only the dot", !o.needs && o.dot);
    }

    printf("\n-- the Focus: never over a block, yes in the break\n");
    {
        Robot r;
        r.Tick();
        r.free = false;       // the Focus is on: not free for the other notices
        r.needs_free = 0;     // a block
        r.Event(30, CI_NEEDS);
        Output o = r.Tick();
        Check("needs you during a Focus block: only the dot", !o.needs && o.dot);
        r.needs_free = 1;     // the break begins
        o = r.Tick();
        Check("... the break begins: it shows, with its beep", o.needs && o.needs_new && o.sound == Sound::kToneNeeds && !o.dot);
        r.needs_free = 0;     // the next block
        o = r.Tick();
        Check("... the next block: hidden again, the dot", !o.needs && o.dot);
        Robot b;
        b.settings.working = true;
        b.Tick();
        b.free = false;
        b.needs_free = 1;     // in the break
        b.Event(31, CI_WORKING);
        Check("in the break: no «trabajando» (only «te necesita» shows in the Focus)", !b.Tick().working);
        b.Event(31, CI_DONE);
        Check("in the break: no wink", !b.Tick().wink);
    }

    printf("\n-- «Listo» (the winking face)\n");
    {
        Robot r;
        r.Tick();
        r.Event(9, CI_WORKING);
        r.Tick();
        r.Event(9, CI_DONE);
        Output o = r.Tick();
        Check("done, on the face: wink", o.wink);
        Check("... the «terminado» tone", o.sound == Sound::kToneDone);
        Check("only once", !r.Tick().wink);
        r.Event(9, CI_IDLE);
        Check("idle_prompt after it: no second wink", !r.Tick().wink);
    }
    {
        Robot r;
        r.Tick();
        r.free = false;
        r.Event(10, CI_DONE);
        r.Tick();
        r.free = true;
        Check("done during a conversation: not kept for later", !r.Tick().wink);
        Robot i;
        i.Tick();
        i.face = false;  // an info screen on
        i.Event(11, CI_DONE);
        Check("done on an info screen: no wink", !i.Tick().wink);
        Robot d;
        d.Tick();
        d.dimmed = true;
        d.Event(12, CI_DONE);
        Check("done with the screen dimmed: no wink (it does not wake it)", !d.Tick().wink);
        Robot off;
        off.settings.wink = false;
        off.Tick();
        off.Event(13, CI_DONE);
        Check("«Listo» off: no wink", !off.Tick().wink);
        Robot v;
        v.settings.sound = false;
        v.Tick();
        v.Event(14, CI_DONE);
        const Output o = v.Tick();
        Check("«… con sonido» off: wink, no sound", o.wink && o.sound == Sound::kNone);
        Robot n;
        n.Tick();
        n.Event(15, CI_NEEDS);
        n.Event(16, CI_DONE);
        Check("another session needs you: no wink over the full screen", !n.Tick().wink);
    }

    printf("\n-- «Trabajando» (bottom of the face)\n");
    {
        Robot r;
        r.settings.working = true;
        r.Tick();
        r.Event(17, CI_WORKING);
        Check("working, setting on: the bottom text", r.Tick().working);
        r.face = false;
        r.screen = Screen::kOther;
        Check("... not over an info screen (Inicio, Reloj, reminders, habits)", !r.Tick().working);
        r.screen = Screen::kClaude;
        Check("... on the Claude screen, the double press's (0.6.15)", r.Tick().working);
        r.face = true;
        Check("... and the standby one (no page open: face true under it)", r.Tick().working);
        r.screen = Screen::kOther;
        Check("... not over the standby Inicio or Reloj", !r.Tick().working);
        r.screen = Screen::kFace;
        r.settings.working = false;
        Check("... setting off: never", !r.Tick().working);
        r.settings.working = true;
        r.free = false;
        Check("... not during a conversation or the Focus", !r.Tick().working);
        r.free = true;
        Check("working with no news for 10 min: it goes", !r.Tick(CC_WORK_STALE_MS).working);
    }

    printf("\n-- usage: 80 %% and 90 %% once per session, «Ya tienes Claude otra vez»\n");
    {
        Usage u;
        int64_t t = 1000;
        UsageEvent e = u.Data(50, 30, -1, 3 * 3600, t);
        Check("50 %: nothing", !e.warn_first && !e.warn_second && !e.changed);
        e = u.Data(50, 30, -1, 3 * 3600 - 120, t += 120);
        Check("the same data again (heartbeat): not a change", !e.changed);
        e = u.Data(80, 31, -1, 3 * 3600 - 240, t += 120);
        Check("80 %: «Llevas el 80 % de Claude», and a change", e.warn_first && !e.warn_second && e.changed);
        e = u.Data(85, 31, -1, 3 * 3600 - 360, t += 120);
        Check("85 %: no second notice", !e.warn_first && !e.warn_second);
        e = u.Data(90, 32, -1, 3 * 3600 - 480, t += 120);
        Check("90 %: «Llevas el 90 % de Claude»", e.warn_second && !e.warn_first);
        e = u.Data(97, 33, -1, 3 * 3600 - 600, t += 120);
        Check("97 %: nothing more this session", !e.warn_first && !e.warn_second);
        Check("before the reset time: not back yet", !u.SessionBack(t + 3 * 3600 - 601));
        Check("the reset time passes: «Ya tienes Claude otra vez»", u.SessionBack(t + 3 * 3600 - 600));
        Check("... once", !u.SessionBack(t + 4 * 3600));
        t += 3 * 3600;
        e = u.Data(0, 33, -1, -1, t);
        Check("the new session at 0 %: nothing", !e.warn_first && !e.warn_second);
        e = u.Data(81, 40, -1, 4 * 3600, t += 3600);
        Check("the new session reaches 80 %: the notice again", e.warn_first);
    }
    {
        Usage u;
        UsageEvent e = u.Data(93, 50, -1, 3600, 100);
        Check("started at 93 %: only the 90 % notice", e.warn_second && !e.warn_first);
        e = u.Data(95, 50, -1, 3500, 200);
        Check("... then nothing", !e.warn_first && !e.warn_second);
        e = u.Data(85, 50, -1, 5 * 3600, 300);
        Check("a later reset time (over 30 min): a new session, 80 % again", e.warn_first);
        Usage d;
        d.Data(85, 10, -1, -1, 100);
        e = d.Data(40, 10, -1, -1, 200);
        e = d.Data(82, 10, -1, -1, 300);
        Check("the session % dropped 45 points: a new session", e.warn_first);
        Usage z;
        z.Data(0, 10, -1, 600, 100);
        Check("a session with no use: no «otra vez» at its reset", !z.SessionBack(800));
        Usage l;
        l.Data(60, 10, -1, 600, 100);
        l.Data(89, 10, -1, 500, 200);
        Check("a session that stayed under 90 % (89): no «otra vez», no sound", !l.SessionBack(800));
        Usage h;
        h.Data(88, 10, -1, 600, 100);
        h.Data(90, 10, -1, 500, 200);
        h.Data(70, 10, -1, 400, 300);  // a lower reading later in the same session
        Check("a session that reached 90 %: «otra vez» at its reset", h.SessionBack(800));
        h.Data(5, 12, -1, 5 * 3600, 900);
        h.Data(40, 12, -1, 4 * 3600, 4500);
        Check("... the next session, at 40 %: none", !h.SessionBack(5 * 3600 + 1000));
        Usage f;
        f.Data(10, 10, 0, 600, 100);
        Check("Fable changes count as a change", f.Data(10, 10, 5, 590, 110).changed);
        Check("the notice text", WarnText(80) == "Llevas el 80 % de Claude");
    }

    {
        // "Saltar a la pantalla de Claude ... con un sonido suave": 5 points or more since it last sounded
        JumpBeep j;
        Check("jump beep: the first jump sounds", j.At(20));
        Check("jump beep: +2 and +4 points: quiet", !j.At(22) && !j.At(24));
        Check("jump beep: +5 since it sounded: sounds", j.At(25));
        Check("jump beep: +4 then: quiet", !j.At(29));
        Check("jump beep: +6: sounds", j.At(31));
        Check("jump beep: a new session (lower): quiet, counted from there", !j.At(3) && !j.At(7) && j.At(8));
        Check("jump beep: no data: quiet", !j.At(-1));
        Settings def;
        Check("«Mostrar Claude cuando cambie el uso» on by default (0.6.14), its soft beep off",
              def.jump && !def.jump_sound);
        Check("... night 23:00-08:00 by default", def.night_start == 23 * 60 && def.night_end == 8 * 60);
    }

    printf("\n-- «Mostrar Claude cuando cambie el uso»: night, silence, Fable (0.6.14)\n");
    {
        const int s = 23 * 60, e = 8 * 60;
        Check("22:59: not night", !AtNight(22 * 60 + 59, s, e));
        Check("23:00: night", AtNight(23 * 60, s, e));
        Check("03:00: night (across midnight)", AtNight(3 * 60, s, e));
        Check("07:59: night", AtNight(7 * 60 + 59, s, e));
        Check("08:00: not night", !AtNight(8 * 60, s, e));
        Check("13:00: not night", !AtNight(13 * 60, s, e));
        Check("a night that does not cross midnight (01:00-06:00): 03:00 yes, 23:30 no",
              AtNight(3 * 60, 60, 360) && !AtNight(23 * 60 + 30, 60, 360));
        Check("start == end: never night", !AtNight(0, 600, 600) && !AtNight(600, 600, 600));
        Check("clock not set (-1): not night", !AtNight(-1, s, e));
        Settings def;
        Check("jump at 12:00, no silence: yes", JumpAllowed(false, 12 * 60, def));
        Check("jump at 12:00 in silence mode: no", !JumpAllowed(true, 12 * 60, def));
        Check("jump at 02:00: no", !JumpAllowed(false, 2 * 60, def));
        Check("jump with the clock not set: yes (no night known)", JumpAllowed(false, -1, def));
        Settings late = def;
        late.night_start = 0;
        late.night_end = 6 * 60;
        Check("night changed to 00:00-06:00: 23:30 yes, 05:00 no",
              JumpAllowed(false, 23 * 60 + 30, late) && !JumpAllowed(false, 5 * 60, late));

        Usage u;
        u.Data(40, 20, -1, 3600, 100);
        Check("Fable appears: not a change", !u.Data(40, 20, 30, 3600, 200).changed);
        Check("Fable goes (data without it): not a change", !u.Data(40, 20, -1, 3600, 300).changed);
        Check("Fable back with the same value: not a change", !u.Data(40, 20, 30, 3600, 400).changed);
        Check("Fable 30 -> 35: a change", u.Data(40, 20, 35, 3600, 500).changed);
        Check("the two scripts (Fable, none, Fable...): never a change",
              !u.Data(40, 20, -1, 3600, 600).changed && !u.Data(40, 20, 35, 3600, 700).changed &&
              !u.Data(40, 20, -1, 3600, 800).changed);
        Check("... 35, none, 38: a change (the last value is kept)", u.Data(40, 20, 38, 3600, 900).changed);
        Check("the session changes (Fable not sent): a change", u.Data(41, 20, -1, 3600, 1000).changed);
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
