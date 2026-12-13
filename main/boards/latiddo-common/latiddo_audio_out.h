#ifndef LATIDDO_AUDIO_OUT_H
#define LATIDDO_AUDIO_OUT_H

#include <cstdint>
#include <vector>

// The robot's sound on its way to the codec (AudioService::AudioOutputTask, 0.6.9): on battery
// its peaks are brought down (latiddo_limiter) so the speaker amplifier does not clip when its
// supply dips; on cable, untouched. Only the audio output task calls it.
namespace latiddo_audio_out {

void Process(std::vector<int16_t>& pcm, int sample_rate);

}  // namespace latiddo_audio_out

#endif  // LATIDDO_AUDIO_OUT_H
