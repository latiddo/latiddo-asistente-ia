// Unit tests of «Reflejos» (latiddo_game_rules.h: the race start with five lights, 0.6.13), on the
// PC. Standard library only.
//
//   g++ -std=c++20 -I.. game_test.cc -o game_test && ./game_test

#include <cstdio>
#include <string>

#include "latiddo_game_rules.h"

using namespace latiddo_game_rules;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

constexpr int64_t S = 1000000;   // 1 s in µs
constexpr int64_t MS = 1000;

// From a click at `t0`: through the five lights up to the lights out on screen at `out`
int64_t LightsOut(Game& g, int64_t t0) {
    const int64_t out = g.out_at_us();
    g.Tick(out);
    g.Shown(out);
    (void)t0;
    return out;
}

}  // namespace

int main() {
    printf("-- the wait with the five lights on\n");
    Expect(Game::WaitMs(0) == kMinWaitMs, "random 0: 0.5 s");
    Expect(Game::WaitMs(kMaxWaitMs - kMinWaitMs) == kMaxWaitMs, "the top: 3 s");
    bool in = true;
    for (uint32_t r = 0; r < 100000; r += 37) {
        const int w = Game::WaitMs(r * 2654435761u);
        in = in && w >= kMinWaitMs && w <= kMaxWaitMs;
    }
    Expect(in, "always 0.5-3 s");

    printf("-- the start screen and the lights\n");
    Game g;
    g.Open(0);
    Expect(g.view().state == State::kStart && g.view().lights == 0, "«Juega»: the start screen, five lights off");
    Expect(g.PressDown(1 * S), "its press down is the game's");
    Expect(g.view().state == State::kStart, "the press down alone does not start");
    Expect(g.Click(1 * S + 100 * MS, 1000) && g.view().state == State::kLights, "the click: the lights");
    const int64_t t0 = 1 * S + 100 * MS;
    Expect(g.out_at_us() == t0 + 5 * S + Game::WaitMs(1000) * MS && g.wait_ms() == Game::WaitMs(1000),
           "out after the five lights and the wait");
    Expect(!g.Tick(t0 + 999 * MS) && g.view().lights == 0, "none in the first second");
    int beeps = 0;
    uint32_t seq = g.view().seq;
    bool redrawn = true;
    for (int i = 1; i <= 5; i++) {
        beeps += g.Tick(t0 + i * S) ? 1 : 0;
        redrawn = redrawn && g.view().seq != seq && g.view().lights == i;
        seq = g.view().seq;
        beeps += g.Tick(t0 + i * S + 300 * MS) ? 1 : 0;  // no new light in between
    }
    Expect(beeps == 5 && redrawn, "one light a second, one beep each, a redraw each");
    Expect(g.view().state == State::kLights && g.view().lights == 5, "all five on, waiting");
    g.Tick(g.out_at_us() - 1);
    Expect(g.view().state == State::kLights, "not out before the wait ends");
    g.Tick(g.out_at_us());
    Expect(g.view().state == State::kGo && !g.view().shown && g.view().lights == 0, "all out at once");
    const int64_t out = g.out_at_us() + 20 * MS;
    g.Shown(out);
    Expect(g.view().shown, "on screen");
    Expect(g.PressDown(out + 212 * MS), "the press is the game's");
    Expect(g.view().state == State::kResult && g.view().ms == 212, "212 ms, from the lights out on screen");
    Expect(g.view().record && g.view().best == 212, "the first time: a record");

    printf("-- the button's bounce\n");
    const int64_t res = out + 212 * MS;
    Expect(g.PressDown(res + 40 * MS) && g.view().state == State::kResult, "a bounce 40 ms later: nothing");
    Expect(g.Click(res + 120 * MS, 0) && g.view().state == State::kResult, "the click of that press: swallowed");
    Expect(g.Click(res + 250 * MS, 0) && g.view().state == State::kResult, "a bounce click 250 ms after the result: not «otra»");
    Expect(g.Click(res + 600 * MS, 7) && g.view().state == State::kLights, "a real click: again, the lights at once");
    const int64_t t1 = res + 600 * MS;
    Expect(g.PressDown(t1 + 60 * MS) && g.view().state == State::kLights, "a bounce of that click: no false start");

    printf("-- the record\n");
    int64_t o = LightsOut(g, t1);
    g.PressDown(o + 400 * MS);
    Expect(g.view().ms == 400 && !g.view().record && g.view().best == 212, "slower: no record, 212 kept");
    g.Click(o + 500 * MS, 0);  // the click of that press
    g.Click(o + 2 * S, 3);
    const int64_t t2 = o + 2 * S;
    o = LightsOut(g, t2);
    g.PressDown(o + 190 * MS);
    Expect(g.view().record && g.view().best == 190, "faster: a new record");

    printf("-- false start, too slow, left alone\n");
    Game e;
    e.SetBest(300);
    e.Open(0);
    e.Click(0, 0);
    e.Tick(3 * S);
    Expect(e.view().lights == 3, "three on");
    Expect(e.PressDown(3 * S + 500 * MS) && e.view().state == State::kEarly && e.view().ms == -1,
           "pressed with the lights on: «Salida en falso», no time");
    Expect(e.view().early == Early::kLightsOn && e.view().early_ms == (e.out_at_us() - 3 * S - 500 * MS) / MS,
           "why: the lights on, so many ms before they were due out");
    Expect(e.Click(3 * S + 600 * MS, 0) && e.view().state == State::kEarly, "its click swallowed");
    e.Click(5 * S, 0);
    e.Tick(e.out_at_us());
    Expect(e.view().state == State::kGo, "again, out");
    e.PressDown(e.out_at_us() + 10 * MS);
    Expect(e.view().state == State::kEarly && e.view().early == Early::kLightsOn && e.view().early_ms == -10,
           "out but not on screen yet: false start (the lights still on screen)");
    e.Click(19 * S, 0);  // the click of that press
    e.Click(20 * S, 0);
    o = LightsOut(e, 20 * S);
    e.PressDown(o + 30 * MS);
    Expect(e.view().state == State::kEarly && e.view().best == 300 && e.view().early == Early::kTooSoon &&
               e.view().early_ms == 30,
           "30 ms: a guess, false start (too soon, 30 ms); the record kept");
    Game h;
    h.Open(0);
    h.Click(0, 0);
    o = LightsOut(h, 0);
    h.PressDown(o + 99 * MS);
    Expect(h.view().state == State::kEarly && h.view().early == Early::kTooSoon && h.view().early_ms == 99,
           "99 ms: under 100, a false start");
    h.Click(o + 2 * S, 0);  // the click of that press
    h.Click(o + 3 * S, 0);
    o = LightsOut(h, o + 3 * S);
    h.PressDown(o + 100 * MS);
    Expect(h.view().state == State::kResult && h.view().ms == 100 && h.view().early == Early::kNone,
           "100 ms: a time");
    Expect(h.wait_ms() == Game::WaitMs(0), "the round's wait is kept for the log");
    Game s;
    s.Open(0);
    s.Click(0, 0);
    o = LightsOut(s, 0);
    s.Tick(o + kSlowMs * MS + 1);
    Expect(s.view().state == State::kSlow, "no press in 5 s: too slow");
    s.Tick(o + kSlowMs * MS + kIdleMs * MS + 2);
    Expect(!s.Active(), "left alone 30 s: it ends");
    Expect(!s.Click(1000 * S, 0), "after the end a click is not the game's");
    Game idle;
    idle.Open(0);
    idle.Tick(kIdleMs * MS + 1);
    Expect(!idle.Active(), "the start screen left alone 30 s: it ends");

    printf("-- leaving\n");
    Game x;
    x.Open(0);
    x.Click(0, 0);
    const uint32_t before = x.view().seq;
    x.Exit();
    Expect(!x.Active() && x.view().seq != before, "held 1 s: off, redrawn");
    Expect(!x.PressDown(1 * S), "off: a press is not the game's");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
