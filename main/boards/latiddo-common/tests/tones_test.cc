// Unit tests of the Claude notices' tones (latiddo_tones, 0.6.12), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. tones_test.cc ../latiddo_tones.cc -o tones_test && ./tones_test [OUT_FOLDER]
//
// With OUT_FOLDER it also writes one WAV per tone (24 kHz), to listen to them.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "latiddo_tones.h"

namespace {

using latiddo_tones::Note;
using latiddo_tones::Tone;

int failures = 0;
int checks = 0;

void Expect(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

int Peak(const std::vector<int16_t>& v) {
    int p = 0;
    for (int16_t s : v) p = std::max(p, std::abs(static_cast<int>(s)));
    return p;
}

// The notes that sound, without the silences
std::vector<int> Pitches(Tone t) {
    std::vector<int> p;
    for (const Note& n : latiddo_tones::Notes(t)) {
        if (n.hz > 0) p.push_back(n.hz);
    }
    return p;
}

int Ms(Tone t) {
    int ms = 0;
    for (const Note& n : latiddo_tones::Notes(t)) ms += n.ms;
    return ms;
}

void WriteWav(const std::string& path, const std::vector<int16_t>& pcm, int rate) {
    FILE* f = fopen(path.c_str(), "wb");
    if (f == nullptr) return;
    auto u32 = [f](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { fwrite(&v, 2, 1, f); };
    const uint32_t bytes = static_cast<uint32_t>(pcm.size() * 2);
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    fwrite("data", 1, 4, f); u32(bytes); fwrite(pcm.data(), 2, pcm.size(), f);
    fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    const Tone all[] = {Tone::kNeeds, Tone::kDone, Tone::kBack, Tone::k80, Tone::k90, Tone::kLight};
    const int limit = static_cast<int>(std::lround(latiddo_tones::kPeak * 32767.0)) + 1;

    printf("-- each notice, its own pattern\n");
    {
        const auto needs = Pitches(Tone::kNeeds);
        Expect(needs.size() == 4 && needs[0] < needs[1] && needs[2] == needs[0] && needs[3] == needs[1],
               "Claude te necesita: two notes going up, twice");
        const auto done = Pitches(Tone::kDone);
        Expect(done.size() == 2 && done[0] > done[1], "Claude ha terminado: two notes going down, once");
        const auto back = Pitches(Tone::kBack);
        Expect(back.size() == 3 && back[0] < back[1] && back[1] < back[2], "Ya tienes Claude otra vez: three notes going up");
        Expect(Pitches(Tone::k80).size() == 1, "80 %: one note");
    Expect(Pitches(Tone::kLight).size() == 1 && Ms(Tone::kLight) <= 100, "a light of «Reflejos»: one short note");
        const auto n90 = Pitches(Tone::k90);
        Expect(n90.size() == 2 && n90[0] == n90[1], "90 %: two short notes");
        bool distinct = true;
        for (Tone a : all)
            for (Tone b : all)
                if (a != b && latiddo_tones::Make(a, 24000) == latiddo_tones::Make(b, 24000)) distinct = false;
        Expect(distinct, "five different sounds");
    }

    for (int rate : {16000, 24000, 48000}) {
        printf("-- at %d Hz\n", rate);
        for (Tone t : all) {
            const auto pcm = latiddo_tones::Make(t, rate);
            const std::string name = latiddo_tones::Name(t);
            const size_t want = static_cast<size_t>(rate) * Ms(t) / 1000;
            Expect(pcm.size() >= want - 8 && pcm.size() <= want + 8,
                   name + ": " + std::to_string(Ms(t)) + " ms long (" + std::to_string(pcm.size()) + " samples)");
            Expect(Peak(pcm) <= limit && Peak(pcm) > limit / 2,
                   name + ": soft, peak " + std::to_string(Peak(pcm)) + " of 32767");
            Expect(std::abs(pcm.front()) < 200 && std::abs(pcm.back()) < 200, name + ": starts and ends near 0 (no click)");
        }
    }
    Expect(latiddo_tones::Make(Tone::k80, 0).empty(), "no sample rate: nothing");
    Expect(Ms(Tone::kNeeds) <= 1000, "the longest one under a second");

    if (argc > 1) {
        for (Tone t : all) {
            WriteWav(std::string(argv[1]) + "/tono-" + latiddo_tones::Name(t) + ".wav", latiddo_tones::Make(t, 24000), 24000);
        }
        printf("WAVs in %s\n", argv[1]);
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
