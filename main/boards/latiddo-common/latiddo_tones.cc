#include "latiddo_tones.h"

#include <cmath>

namespace latiddo_tones {

namespace {

// G5, A5, B5, C6, D6: high enough for the small speakers, never shrill
constexpr int kG5 = 784;
constexpr int kA5 = 880;
constexpr int kB5 = 988;
constexpr int kC6 = 1047;
constexpr int kD6 = 1175;

constexpr double kPi = 3.14159265358979323846;

}  // namespace

std::vector<Note> Notes(Tone t) {
    switch (t) {
        case Tone::kNeeds:
            return {{kG5, 110}, {0, 30}, {kC6, 160}, {0, 220}, {kG5, 110}, {0, 30}, {kC6, 160}};
        case Tone::kDone:
            return {{kC6, 120}, {0, 30}, {kG5, 220}};
        case Tone::kBack:
            return {{kG5, 100}, {0, 25}, {kB5, 100}, {0, 25}, {kD6, 220}};
        case Tone::k80:
            return {{kA5, 120}};
        case Tone::k90:
            return {{kA5, 100}, {0, 90}, {kA5, 100}};
        case Tone::kLight:
            return {{kC6, 80}};
    }
    return {};
}

const char* Name(Tone t) {
    switch (t) {
        case Tone::kNeeds:
            return "needs";
        case Tone::kDone:
            return "done";
        case Tone::kBack:
            return "back";
        case Tone::k80:
            return "80";
        case Tone::k90:
            return "90";
        case Tone::kLight:
            return "light";
    }
    return "?";
}

std::vector<int16_t> Make(Tone t, int sample_rate) {
    std::vector<int16_t> out;
    if (sample_rate <= 0) {
        return out;
    }
    size_t total = 0;
    for (const Note& n : Notes(t)) {
        total += static_cast<size_t>(sample_rate) * n.ms / 1000;
    }
    out.reserve(total);
    const int attack = sample_rate * kAttackMs / 1000;
    for (const Note& n : Notes(t)) {
        const int len = sample_rate * n.ms / 1000;
        if (n.hz <= 0) {
            out.insert(out.end(), static_cast<size_t>(len), 0);
            continue;
        }
        const double step = 2 * kPi * n.hz / sample_rate;
        for (int i = 0; i < len; ++i) {
            // up in kAttackMs, then down like a bell: exp to about 30 % at the end, times a short
            // linear fade over the last 20 % so the very last sample is 0
            double env = i < attack ? static_cast<double>(i) / attack : 1.0;
            env *= std::exp(-1.2 * i / len);
            const int tail = len / 5;
            if (i > len - tail && tail > 0) {
                env *= static_cast<double>(len - i) / tail;
            }
            const double v = kPeak * env * std::sin(step * i) * 32767.0;
            out.push_back(static_cast<int16_t>(std::lround(v)));
        }
    }
    return out;
}

}  // namespace latiddo_tones
