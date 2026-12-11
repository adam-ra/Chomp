#pragma once

#include <array>
#include <cmath>
#include <numbers>

// Windowed-sinc interpolator with a precomputed polyphase table.
//
// read() returns the band-limited value of `data` at fractional position `pos`.
// Frames outside [0, length) are treated as silence.
//
// Known limitation (v1): the cut-off is fixed, so pitching up by more than a few
// semitones can alias. The fix is to lower the cut-off by the playback ratio
// (several tables, or a Kaiser kernel evaluated per ratio band). See CLAUDE.md.
class SincResampler
{
public:
    static constexpr int halfTaps = 8;
    static constexpr int taps = halfTaps * 2;
    static constexpr int phases = 512;

    SincResampler() { buildTable(); }

    float read (const float* data, int length, double pos) const noexcept
    {
        const auto base = (int) std::floor (pos);
        const auto frac = pos - base;
        const auto phasePos = frac * phases;
        const auto p0 = (int) phasePos;
        const auto pf = (float) (phasePos - p0);

        const float* c0 = &table[(size_t) p0 * taps];
        const float* c1 = c0 + taps;
        const int first = base - halfTaps + 1;

        float acc = 0.0f;

        if (first >= 0 && first + taps <= length) // fast path, no bounds checks
        {
            const float* d = data + first;
            for (int k = 0; k < taps; ++k)
                acc += d[k] * (c0[k] + pf * (c1[k] - c0[k]));
        }
        else
        {
            for (int k = 0; k < taps; ++k)
            {
                const int i = first + k;
                if (i >= 0 && i < length)
                    acc += data[i] * (c0[k] + pf * (c1[k] - c0[k]));
            }
        }

        return acc;
    }

private:
    // (phases + 1) rows so the last phase can interpolate towards the next.
    std::array<float, (size_t) (phases + 1) * taps> table {};

    void buildTable()
    {
        constexpr double cutoff = 0.46; // fraction of the sample rate, a little below Nyquist
        constexpr double pi = std::numbers::pi;

        for (int p = 0; p <= phases; ++p)
        {
            const double frac = (double) p / phases;
            double sum = 0.0;
            float* row = &table[(size_t) p * taps];

            for (int k = 0; k < taps; ++k)
            {
                const double x = (k - halfTaps + 1) - frac; // distance from read position
                const double arg = 2.0 * cutoff * x;
                const double sinc = std::abs (arg) < 1.0e-9 ? 1.0 : std::sin (pi * arg) / (pi * arg);

                // Blackman-Harris window over [-halfTaps, halfTaps]
                const double w = (x + halfTaps) / (2.0 * halfTaps);
                const double win = 0.35875 - 0.48829 * std::cos (2 * pi * w)
                                 + 0.14128 * std::cos (4 * pi * w) - 0.01168 * std::cos (6 * pi * w);

                const double v = 2.0 * cutoff * sinc * win;
                row[k] = (float) v;
                sum += v;
            }

            // Normalise each phase to unity DC gain
            for (int k = 0; k < taps; ++k)
                row[k] = (float) (row[k] / sum);
        }
    }
};
