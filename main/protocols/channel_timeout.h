#ifndef CHANNEL_TIMEOUT_H
#define CHANNEL_TIMEOUT_H

#include <algorithm>
#include <cstdint>

// Latiddo (0.6.31): when the audio channel counts as dead (Protocol::IsTimeout), without ESP-IDF
// (main/boards/latiddo-common/tests/channel_test.cc). The silence counts from the last thing the
// server sent OR from when this channel was opened, whichever is later. Before, only from the last
// thing that came: the server's «hello» wakes the opener (ParseServerHello sets the event) before
// OnData notes its time, so a channel opened after more than 2 min of silence was «timed out» at
// once (seen: «Channel timeout 138 seconds» right after the handshake, and the first written message
// of the portal or Telegram answered «Tu servidor de la IA no contesta ahora»; the second went).
namespace channel_timeout {

constexpr int64_t kTimeoutSeconds = 120;

// Milliseconds of silence (steady clock, any origin)
inline int64_t SilentMs(int64_t last_incoming_ms, int64_t opened_ms, int64_t now_ms) {
    return now_ms - std::max(last_incoming_ms, opened_ms);
}

// As before: more than 120 whole seconds
inline bool TimedOut(int64_t last_incoming_ms, int64_t opened_ms, int64_t now_ms) {
    return SilentMs(last_incoming_ms, opened_ms, now_ms) / 1000 > kTimeoutSeconds;
}

}  // namespace channel_timeout

#endif  // CHANNEL_TIMEOUT_H
