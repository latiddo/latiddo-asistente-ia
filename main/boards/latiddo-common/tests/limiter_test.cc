// Unit tests of the peak limiter on battery (latiddo_limiter.h, 0.6.9), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. limiter_test.cc -o limiter_test && ./limiter_test

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "latiddo_limiter.h"

namespace {

int failures = 0;
int checks = 0;

void Expect(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

std::vector<int16_t> Sine(double amp, int n, int rate = 24000, double hz = 440) {
    std::vector<int16_t> v(n);
    for (int i = 0; i < n; i++) v[i] = static_cast<int16_t>(std::lround(amp * 32767.0 * std::sin(2 * 3.14159265358979 * hz * i / rate)));
    return v;
}

int Peak(const std::vector<int16_t>& v, size_t from = 0) {
    int p = 0;
    for (size_t i = from; i < v.size(); i++) p = std::max(p, std::abs(static_cast<int>(v[i])));
    return p;
}

}  // namespace

int main() {
    using latiddo_limiter::PeakLimiter;
    const int t = static_cast<int>(latiddo_limiter::kThreshold * 32767.0f);

    printf("-- quiet speech passes untouched\n");
    {
        PeakLimiter l;
        l.SetSampleRate(24000);
        auto v = Sine(0.30, 2400);
        const auto before = v;
        const int db = l.Process(v.data(), v.size());
        Expect(v == before && db == 0, "a 30 % sine: the same samples, no reduction");
    }
    printf("-- loud peaks come down to the threshold\n");
    {
        PeakLimiter l;
        l.SetSampleRate(24000);
        auto v = Sine(1.0, 4800);
        const int db = l.Process(v.data(), v.size());
        Expect(Peak(v) <= t + 1, "a full-scale sine: no sample above the threshold (" + std::to_string(Peak(v)) + ")");
        Expect(db >= 60 && db <= 80, "the reduction reported, about 7 dB (" + std::to_string(db) + " tenths)");
    }
    printf("-- a single click\n");
    {
        PeakLimiter l;
        l.SetSampleRate(24000);
        std::vector<int16_t> v(480, 1000);
        v[100] = 32000;
        l.Process(v.data(), v.size());
        Expect(std::abs(v[100]) <= t + 1, "the click limited at once (instant attack)");
        Expect(v[0] == 1000 && v[99] == 1000, "the samples before it untouched");
    }
    printf("-- it lets go after the peak\n");
    {
        PeakLimiter l;
        l.SetSampleRate(24000);
        auto loud = Sine(1.0, 2400);
        l.Process(loud.data(), loud.size());
        auto quiet = Sine(0.2, 24000);
        const auto before = quiet;
        l.Process(quiet.data(), quiet.size());
        bool same_tail = true;
        for (size_t i = 12000; i < quiet.size(); i++) same_tail = same_tail && quiet[i] == before[i];
        Expect(same_tail, "0.5 s after a loud passage, quiet speech untouched again (release 80 ms)");
    }
    printf("-- never overflows\n");
    {
        PeakLimiter l;
        std::vector<int16_t> v = {32767, -32768, 32767, -32768};
        l.Process(v.data(), v.size());
        Expect(Peak(v) <= t + 1, "extremes limited, no wrap-around");
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
