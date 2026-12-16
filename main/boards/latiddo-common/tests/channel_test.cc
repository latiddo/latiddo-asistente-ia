// Latiddo (0.6.31): when the audio channel counts as timed out (main/protocols/channel_timeout.h).
// The bug: the first written message (portal or Telegram) after more than 2 min without talking got
// «Tu servidor de la IA no contesta ahora», because the channel just opened was judged by the time of
// the last message of the previous connection.
#include <cstdio>
#include <string>

#include "../../../protocols/channel_generation.h"
#include "../../../protocols/channel_timeout.h"

namespace {

int checks = 0;
int failures = 0;

void Check(const std::string& what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok   " : "FAIL ", what.c_str());
}

}  // namespace

int main() {
    using channel_timeout::SilentMs;
    using channel_timeout::TimedOut;
    const int64_t s = 1000;
    const int64_t t0 = 5'000'000;  // any steady-clock origin

    printf("-- a channel opened after a silence\n");
    // the last thing of the previous connection 3 min ago; the new channel opened now: the server's
    // hello wakes the opener before its time is noted, so the check sees the old «last incoming»
    Check("3 min without talking, the channel just opened: alive", !TimedOut(t0 - 180 * s, t0, t0 + 10));
    Check("the same, 138 s (seen on the DIY): alive", !TimedOut(t0 - 138 * s, t0, t0 + 10));
    Check("1 h without talking: alive when just opened", !TimedOut(t0 - 3600 * s, t0, t0 + 50));
    Check("its silence counts from the opening", SilentMs(t0 - 180 * s, t0, t0 + 10) == 10);
    Check("opened 120 s ago and nothing since: still alive", !TimedOut(t0 - 180 * s, t0, t0 + 120 * s));
    Check("opened 121 s ago and nothing since: timed out", TimedOut(t0 - 180 * s, t0, t0 + 121 * s));

    printf("-- an open channel, as before\n");
    Check("never reopened, last message 121 s ago: timed out", TimedOut(t0 - 121 * s, 0, t0));
    Check("never reopened, last message 120.9 s ago: alive", !TimedOut(t0 - 120'900, 0, t0));
    Check("a message after the opening counts", SilentMs(t0 + 30 * s, t0, t0 + 40 * s) == 10 * s);
    Check("opened 5 min ago, last message 100 s ago: alive", !TimedOut(t0 - 100 * s, t0 - 300 * s, t0));
    Check("opened 5 min ago, last message 130 s ago: timed out", TimedOut(t0 - 130 * s, t0 - 300 * s, t0));
    Check("no time noted yet (origin 0): opened now, alive", !TimedOut(0, t0, t0 + 1));

    printf("-- 17:45 on the DIY: a timed-out channel, then a new one (channel_generation.h)\n");
    {
        using channel_generation::Current;
        using channel_generation::Next;
        // 17:42:40 the last answer of a written conversation; 17:44:41 (121 s) the text chat ends it,
        // but the channel already counts as timed out: before 0.6.31 it was then never closed
        const int64_t answer = t0, over = t0 + 121 * s, telegram = t0 + 159 * s;
        Check("17:44:41: the channel already counts as timed out (why it was not closed)", TimedOut(answer, 0, over));
        Check("17:45:19: still timed out (159 s): a new channel is opened", TimedOut(answer, 0, telegram));
        std::atomic<uint32_t> latest{0};
        const uint32_t old_one = Next(&latest);
        const uint32_t new_one = Next(&latest);  // the Telegram message's channel
        Check("two openings, two numbers", old_one != new_one && new_one != 0);
        // the old socket's «disconnected» comes after the new channel opened
        Check("the old socket's close: ignored (the device stays connecting)", !Current(old_one, latest.load()));
        Check("the new channel's own close: counts", Current(new_one, latest.load()));
        Check("the new channel, just opened: not timed out", !TimedOut(answer, telegram, telegram + 10));
        std::atomic<uint32_t> wrap{0xFFFFFFFFu};
        Check("the number never comes back as 0", Next(&wrap) == 1);
        Check("a close with no number (0) is never the current one", !Current(0, latest.load()));
    }

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
