#ifndef CHANNEL_GENERATION_H
#define CHANNEL_GENERATION_H

#include <atomic>
#include <cstdint>

// Latiddo (0.6.31): which socket is «the channel» (WebsocketProtocol), without ESP-IDF
// (main/boards/latiddo-common/tests/channel_test.cc). Every opening gets a number; a socket's «closed»
// counts only while no newer channel has replaced it. Seen (DIY, 17:45): a timed-out channel was never
// closed; the next written message opened a new one, the old socket's «disconnected» came after it
// and put the device back to idle, so the message was dropped and the answer was «La IA no ha dicho
// nada.».
namespace channel_generation {

// The number of the channel being opened (never 0)
inline uint32_t Next(std::atomic<uint32_t>* current) {
    uint32_t n = current->fetch_add(1) + 1;
    if (n == 0) {
        n = current->fetch_add(1) + 1;
    }
    return n;
}

// A socket's close is the channel's close only if it is still the latest one opened
inline bool Current(uint32_t mine, uint32_t latest) {
    return mine == latest;
}

}  // namespace channel_generation

#endif  // CHANNEL_GENERATION_H
