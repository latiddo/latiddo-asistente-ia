#ifndef LATIDDO_LIMITER_H
#define LATIDDO_LIMITER_H

#include <cmath>
#include <cstddef>
#include <cstdint>

// A peak limiter for the robot's voice on battery (0.6.9, latiddo_audio_out): only the loud peaks
// are brought down to kThreshold of full scale, the rest passes untouched. On battery the speaker
// amplifier's supply dips on those peaks and it clips; its sound then no longer matches the copy
// the echo canceller takes before the amplifier, the robot's own voice reaches the server and it
// interrupts the answer. Instant attack (no peak gets through), a release of kReleaseMs.
// Without ESP-IDF (tests/limiter_test.cc).
namespace latiddo_limiter {

constexpr float kThreshold = 0.45f;   // about -7 dBFS
constexpr float kReleaseMs = 80.0f;

class PeakLimiter {
public:
    void SetSampleRate(int rate) {
        rate_ = rate > 0 ? rate : 24000;
        release_ = std::exp(-1.0f / (kReleaseMs / 1000.0f * static_cast<float>(rate_)));
    }
    void Reset() { env_ = 0.0f; }

    // In place. Returns the largest reduction in this block, in tenths of a dB (0: none)
    int Process(int16_t* x, size_t n) {
        if (rate_ == 0) {
            SetSampleRate(24000);
        }
        const float t = kThreshold * 32767.0f;
        float min_gain = 1.0f;
        for (size_t i = 0; i < n; i++) {
            const float a = std::fabs(static_cast<float>(x[i]));
            env_ = a > env_ ? a : env_ * release_ + a * (1.0f - release_);
            if (env_ > t) {
                const float g = t / env_;
                if (g < min_gain) {
                    min_gain = g;
                }
                float y = static_cast<float>(x[i]) * g;
                y = y > 32767.0f ? 32767.0f : y < -32768.0f ? -32768.0f : y;
                x[i] = static_cast<int16_t>(std::lround(y));
            }
        }
        return min_gain < 1.0f ? static_cast<int>(std::lround(-200.0f * std::log10(min_gain))) : 0;
    }

private:
    int rate_ = 0;
    float release_ = 0.0f;
    float env_ = 0.0f;
};

}  // namespace latiddo_limiter

#endif  // LATIDDO_LIMITER_H
