#pragma once

// The loudness meter of the recording mix (Tom, 28 Dec 2026: "get that LUFS level a bit higher"; docs/recording.md, "The
// loudness meter"). The broadcast standard's measure (ITU-R BS.1770, EBU R128): the sound through its K filter (a high shelf
// for how the head hears, and a low cut), the two sides' power added, as LUFS. Momentary is the last 0.4 s, Short-term the last
// 3 s, and Integrated the whole of it since the last reset, with the standard's two gates (anything under -70 LUFS, then anything
// 10 LU under the level so far, is left out), so the quiet gaps between songs do not pull the figure down.
//
// The sound thread only filters and adds up squares, and hands one number every 100 ms to the message thread through a ring
// (no lock, no memory asked for). Everything else is the message thread's (poll, every tick). It only ever reads the sound.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <vector>

namespace gigrig
{

class LoudnessMeter
{
public:
    struct Reading
    {
        float momentary = -100.0f, shortTerm = -100.0f, integrated = -100.0f;     // LUFS; -100 = nothing yet
        double seconds = 0.0;                                                       // measured since the reset
    };

    /** Message thread, sound stopped. */
    void prepare (double sampleRate)
    {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        stepLength = std::max (1, (int) std::lround (rate / 10.0));
        shelf.shelf (rate);
        cut.cut (rate);
        shelf.clear(); cut.clear();
        filled = 0; sum = 0.0;
        reset();
    }

    // ---- sound thread ----
    void add (const float* left, const float* right, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const double l = cut.run (shelf.run (left[i], 0), 0), r = cut.run (shelf.run (right[i], 1), 1);
            sum += l * l + r * r;
            if (++filled >= stepLength)
            {
                const auto w = written.load (std::memory_order_relaxed);
                ring[(size_t) (w % ringSize)] = (float) (sum / (double) stepLength);
                written.store (w + 1, std::memory_order_release);
                filled = 0;
                sum = 0.0;
            }
        }
    }

    // ---- message thread ----
    void reset() noexcept
    {
        recent.fill (0.0); recentCount = 0; recentAt = 0;
        counts.fill (0); energies.fill (0.0);
        steps = 0;
        read = written.load (std::memory_order_acquire);
    }

    void poll() noexcept
    {
        const auto w = written.load (std::memory_order_acquire);
        if (w - read > ringSize)
            read = w - ringSize;            // fell behind: the oldest are gone (never in use: tick is ten times a second)

        for (; read < w; ++read)
        {
            recent[(size_t) recentAt] = (double) ring[(size_t) (read % ringSize)];
            recentAt = (recentAt + 1) % (int) recent.size();
            recentCount = std::min (recentCount + 1, (int) recent.size());
            ++steps;

            if (recentCount >= 4)
            {
                const double e = mean (4);
                const double lufs = toLufs (e);
                if (lufs > -70.0)
                {
                    const int bin = std::clamp ((int) std::floor ((lufs + 70.0) * 10.0), 0, numBins - 1);
                    ++counts[(size_t) bin];
                    energies[(size_t) bin] += e;
                }
            }
        }
    }

    Reading reading() const noexcept
    {
        Reading r;
        r.seconds = steps * 0.1;
        if (recentCount >= 4)  r.momentary = (float) std::max (-100.0, toLufs (mean (4)));
        if (recentCount >= 30) r.shortTerm = (float) std::max (-100.0, toLufs (mean (30)));
        else if (recentCount >= 4) r.shortTerm = (float) std::max (-100.0, toLufs (mean (recentCount)));

        double e = 0.0; long n = 0;
        for (int b = 0; b < numBins; ++b) { e += energies[(size_t) b]; n += counts[(size_t) b]; }
        if (n > 0)
        {
            const double gate = toLufs (e / (double) n) - 10.0;
            double e2 = 0.0; long n2 = 0;
            for (int b = std::clamp ((int) std::floor ((gate + 70.0) * 10.0), 0, numBins - 1); b < numBins; ++b) { e2 += energies[(size_t) b]; n2 += counts[(size_t) b]; }
            if (n2 > 0)
                r.integrated = (float) std::max (-100.0, toLufs (e2 / (double) n2));
        }
        return r;
    }

    static double toLufs (double meanSquare) noexcept   { return -0.691 + 10.0 * std::log10 (std::max (1.0e-12, meanSquare)); }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<double, 2> z1 {}, z2 {};
        double run (double x, int c) noexcept
        {
            const double y = b0 * x + z1[(size_t) c];
            z1[(size_t) c] = b1 * x - a1 * y + z2[(size_t) c];
            z2[(size_t) c] = b2 * x - a2 * y;
            return y;
        }
        void clear() noexcept { z1 = {}; z2 = {}; }
        // The standard's two filters, worked out for any sample rate (the published 48 kHz figures come back exactly).
        void shelf (double fs) noexcept
        {
            const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan (std::numbers::pi * f0 / fs), vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            b0 = (vh + vb * k / q + k * k) / a0; b1 = 2.0 * (k * k - vh) / a0; b2 = (vh - vb * k / q + k * k) / a0;
            a1 = 2.0 * (k * k - 1.0) / a0; a2 = (1.0 - k / q + k * k) / a0;
        }
        void cut (double fs) noexcept
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan (std::numbers::pi * f0 / fs), a0 = 1.0 + k / q + k * k;
            b0 = 1.0; b1 = -2.0; b2 = 1.0;
            a1 = 2.0 * (k * k - 1.0) / a0; a2 = (1.0 - k / q + k * k) / a0;
        }
    };

    double mean (int last) const noexcept
    {
        double e = 0.0;
        for (int k = 1; k <= last; ++k)
            e += recent[(size_t) ((recentAt - k + (int) recent.size()) % (int) recent.size())];
        return e / (double) last;
    }

    static constexpr unsigned ringSize = 512;
    static constexpr int numBins = 800;     // a tenth of an LU each, -70 to +10 LUFS

    double rate = 48000.0;
    int stepLength = 4800, filled = 0;
    double sum = 0.0;
    Biquad shelf, cut;
    std::array<float, ringSize> ring {};
    std::atomic<unsigned> written { 0 };

    unsigned read = 0;
    std::array<double, 30> recent {};
    int recentCount = 0, recentAt = 0;
    std::array<long, numBins> counts {};
    std::array<double, numBins> energies {};
    long steps = 0;
};

} // namespace gigrig
