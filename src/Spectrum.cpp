#include "Spectrum.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace gigrig
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    /** What is the same for every picture at one window size: the window's shape and the turns of the transform. */
    struct Plan
    {
        int size = 0;
        std::vector<float> window;
        std::vector<std::complex<float>> turn;
        std::vector<int> swap;
        double windowPower = 0.0;

        void make (int n)
        {
            size = n;
            window.resize ((size_t) n);
            windowPower = 0.0;

            for (int i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * pi * i / n);       // a Hann window
                window[(size_t) i] = (float) w;
                windowPower += w * w;
            }

            // The turns of every pass, one pass after another, so the transform reads them straight through
            // (16 Dec 2026: with both pictures worked out for every look, the sums were made cheaper).
            turn.clear();
            turn.reserve ((size_t) n);
            for (int len = 2; len <= n; len <<= 1)
                for (int k = 0; k < len / 2; ++k)
                    turn.emplace_back ((float) std::cos (-2.0 * pi * k / len), (float) std::sin (-2.0 * pi * k / len));

            int bits = 0;
            while ((1 << bits) < n) ++bits;

            swap.resize ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                int r = 0;
                for (int b = 0; b < bits; ++b)
                    if (i & (1 << b))
                        r |= 1 << (bits - 1 - b);
                swap[(size_t) i] = r;
            }
        }
    };

    /** The plain radix-2 transform, in place. */
    void transform (std::vector<std::complex<float>>& x, const Plan& plan)
    {
        const int n = plan.size;

        for (int i = 0; i < n; ++i)
            if (const int j = plan.swap[(size_t) i]; j > i)
                std::swap (x[(size_t) i], x[(size_t) j]);

        const std::complex<float>* turns = plan.turn.data();

        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2;

            for (int start = 0; start < n; start += len)
            {
                auto* a = x.data() + start;
                auto* b = a + half;

                for (int k = 0; k < half; ++k)
                {
                    // (written out: the library's own multiply stops to look for not-a-number at every step)
                    const float tr = b[k].real() * turns[k].real() - b[k].imag() * turns[k].imag();
                    const float ti = b[k].real() * turns[k].imag() + b[k].imag() * turns[k].real();
                    const auto u = a[k];
                    a[k] = { u.real() + tr, u.imag() + ti };
                    b[k] = { u.real() - tr, u.imag() - ti };
                }
            }

            turns += half;
        }
    }
}

double spectrumBandHz (int band) noexcept
{
    return spectrumLowHz * std::pow (2.0, (double) band / spectrumBandsPerOctave);
}

int spectrumWindow (double sampleRate) noexcept
{
    return sampleRate > 50000.0 ? 32768 : 16384;
}

namespace
{
    /** One picture from the last `n` of the samples (a power of two). Bands narrower than three bins of this window
        are left at `floorDb` when `onlyWide` is set (the quick picture has no business down there). */
    void bandsOf (const float* samples, int n, double sampleRate, float floorDb, bool onlyWide, std::vector<float>& bands)
    {
        // Message thread only, so one plan for each window size in use (three at a sample rate), kept between calls, is enough.
        static Plan plans[4];
        static int nextPlan = 0;
        static std::vector<std::complex<float>> work;
        static std::vector<double> power, total;

        Plan* found = nullptr;
        for (auto& p : plans)
            if (p.size == n)
                found = &p;

        if (found == nullptr)
        {
            found = &plans[nextPlan];
            nextPlan = (nextPlan + 1) % 4;
            found->make (n);
        }

        auto& plan = *found;

        work.resize ((size_t) n);
        power.resize ((size_t) n / 2 + 1);

        for (int i = 0; i < n; ++i)
            work[(size_t) i] = { samples[i] * plan.window[(size_t) i], 0.0f };

        transform (work, plan);

        for (int k = 0; k <= n / 2; ++k)
            power[(size_t) k] = k < n / 2 ? (double) std::norm (work[(size_t) k]) : 0.0;

        // Running totals, so a band's share is two look-ups (a part of a bin counts as that part).
        total.resize ((size_t) n / 2 + 2);
        total[0] = 0.0;
        for (int k = 0; k <= n / 2; ++k)
            total[(size_t) k + 1] = total[(size_t) k] + power[(size_t) k];

        const auto upTo = [&] (double bin)       // the power in bins below this point; bin k covers k - 0.5 to k + 0.5
        {
            const double x = std::clamp (bin + 0.5, 0.0, (double) (n / 2 + 1));
            const int whole = (int) x;
            return total[(size_t) whole] + (whole <= n / 2 ? (x - whole) * power[(size_t) whole] : 0.0);
        };

        const double binHz = sampleRate / n;
        const double edge = std::pow (2.0, 0.5 * spectrumBandOctaves);
        // A sine of height A puts A*A/4 x n x windowPower into the bins around it.
        const double scale = 4.0 / ((double) n * plan.windowPower);

        for (int b = 0; b < spectrumBandCount; ++b)
        {
            const double hz = spectrumBandHz (b);
            double low = hz / edge / binHz, high = hz * edge / binHz;

            // A windowed sine spreads over about three bins: a band never looks at less than that.
            if (high - low < 3.0)
            {
                if (onlyWide)
                    continue;

                const double mid = 0.5 * (low + high);
                low = mid - 1.5;
                high = mid + 1.5;
            }

            if (low >= n / 2)
                continue;

            const double p = (upTo (high) - upTo (low)) * scale;
            bands[(size_t) b] = p > 1.0e-10 ? std::max (floorDb, (float) (10.0 * std::log10 (p))) : floorDb;
        }
    }
}

namespace
{
    /** The first band wide enough (three bins) for a window `divide` times shorter than the whole one. */
    int firstBandFor (double sampleRate, int divide) noexcept
    {
        const double binHz = sampleRate / (spectrumWindow (sampleRate) / divide);
        const double edge = std::pow (2.0, 0.5 * spectrumBandOctaves);

        for (int b = 0; b < spectrumBandCount; ++b)
            if (spectrumBandHz (b) * (edge - 1.0 / edge) / binHz >= 3.0)
                return b;

        return spectrumBandCount;
    }

    /** The quick picture, given the slow one of the same samples (Tom, 8 Dec 2026: a whole mix was hard to read): every
        band takes the shortest stretch of the newest samples that is still wide enough for it, a half from about 300 Hz
        and a quarter from about 600 Hz, so it follows the sound two and four times as closely. The low bands need the
        whole window to tell their notes apart, so they stay as they are. */
    void quickFrom (const float* samples, int n, double sampleRate, float floorDb, const std::vector<float>& slow, std::vector<float>& fast)
    {
        static std::vector<float> part;
        fast = slow;

        for (const int divide : { 2, spectrumFastDivide })
        {
            const int shortN = n / divide;
            part.assign ((size_t) spectrumBandCount, floorDb);
            bandsOf (samples + (n - shortN), shortN, sampleRate, floorDb, true, part);

            for (int b = firstBandFor (sampleRate, divide); b < spectrumBandCount; ++b)
                fast[(size_t) b] = part[(size_t) b];
        }
    }
}

int spectrumFastFirstBand (double sampleRate) noexcept
{
    return firstBandFor (sampleRate, 2);
}

std::vector<float> spectrumBands (const float* samples, double sampleRate, float floorDb, bool fast)
{
    const int n = spectrumWindow (sampleRate);
    std::vector<float> bands ((size_t) spectrumBandCount, floorDb);
    bandsOf (samples, n, sampleRate, floorDb, false, bands);

    if (fast)
    {
        std::vector<float> quick;
        quickFrom (samples, n, sampleRate, floorDb, bands, quick);
        return quick;
    }

    return bands;
}

void spectrumPictures (const float* samples, double sampleRate, SpectrumPictures& into, float floorDb)
{
    const int n = spectrumWindow (sampleRate);
    into.slow.assign ((size_t) spectrumBandCount, floorDb);
    bandsOf (samples, n, sampleRate, floorDb, false, into.slow);
    quickFrom (samples, n, sampleRate, floorDb, into.slow, into.fast);
}

} // namespace gigrig
