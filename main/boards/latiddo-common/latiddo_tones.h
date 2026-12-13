#ifndef LATIDDO_TONES_H
#define LATIDDO_TONES_H

#include <cstdint>
#include <vector>

// The Claude notices' own sounds (0.6.12, in place of the recorded voice): short tones made by
// code, no files. Plain C++ (no ESP-IDF), unit-tested on the PC (tests/tones_test.cc).
// latiddo_claude::Play hands them to AudioService::PlayPcm at the codec's output rate; the robot's
// volume is applied after, by the codec (as for every sound), and on battery the limiter
// (latiddo_audio_out) as well.
//
// Each note: a sine with a soft start (kAttackMs) and a bell-like decay to the end (no click), at
// kPeak of full scale: softer than the old recorded voice (RMS -17 dBFS).
namespace latiddo_tones {

enum class Tone {
    kNeeds,  // "Claude te necesita": two notes going up, twice
    kDone,   // "Claude ha terminado" (with "Listo"): two notes going down, once
    kBack,   // "Ya tienes Claude otra vez": three cheerful notes going up
    k80,     // "Llevas el 80 % de Claude": one short note
    k90,     // "Llevas el 90 % de Claude": two short notes
    kLight,  // «Reflejos» (0.6.13): each red light of the race start, one short high note
};

constexpr double kPeak = 0.18;  // of full scale (-15 dBFS peak, about -18 dBFS RMS)
constexpr int kAttackMs = 6;

struct Note {
    int hz;   // 0: silence
    int ms;
};

// The notes of a tone (for the tests and the log)
std::vector<Note> Notes(Tone t);
const char* Name(Tone t);

// The samples, mono, at sample_rate
std::vector<int16_t> Make(Tone t, int sample_rate);

}  // namespace latiddo_tones

#endif  // LATIDDO_TONES_H
