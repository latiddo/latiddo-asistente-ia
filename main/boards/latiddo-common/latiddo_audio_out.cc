#include "latiddo_audio_out.h"

#include "latiddo_answer.h"
#include "latiddo_limiter.h"
#include "latiddo_power.h"

namespace latiddo_audio_out {

namespace {

latiddo_limiter::PeakLimiter limiter;
int limiter_rate = 0;
bool limiting = false;

}  // namespace

void Process(std::vector<int16_t>& pcm, int sample_rate) {
    if (!latiddo_power::OnBattery()) {
        if (limiting) {
            limiter.Reset();
            limiting = false;
        }
        return;
    }
    if (sample_rate != limiter_rate) {
        limiter.SetSampleRate(sample_rate);
        limiter_rate = sample_rate;
    }
    limiting = true;
    const int db10 = limiter.Process(pcm.data(), pcm.size());
    if (db10 > 0) {
        latiddo_answer::Limited(db10);
    }
}

}  // namespace latiddo_audio_out
