#include "MasterLimiter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gigrig::fx
{

MasterLimiter::MasterLimiter()
{
    pThreshold = addParam ("threshold", "Thresh", "dB", -24.0f, 0.0f, 0.0f);
    pCeiling   = addParam ("ceiling", "Ceiling", "dB", -12.0f, 0.0f, -1.0f);
    pRelease   = addParam ("release", "Release", "ms", 1.0f, 1000.0f, 100.0f);
    pAuto      = addToggle ("auto", "Auto", true);
}

void MasterLimiter::onPrepare (double rate, int)
{
    look = std::max (2, (int) std::lround (lookMs * 0.001 * rate));
    for (auto& h : held)
        h.assign ((size_t) (look - 1), 0.0f);
    need.assign ((size_t) look, 1.0);
    minRing.assign ((size_t) look, 1.0);
    onReset();
}

void MasterLimiter::onReset() noexcept
{
    for (auto& h : held)
        std::fill (h.begin(), h.end(), 0.0f);
    std::fill (need.begin(), need.end(), 1.0);
    std::fill (minRing.begin(), minRing.end(), 1.0);
    at = 0;
    heldAt = 0;
    sum = (double) look;
    gain = 1.0;
    slowDb = 0.0;
    setMeter (0.0f);
}

void MasterLimiter::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double pre = dbToGain (-value (pThreshold));
    const double ceiling = dbToGain (value (pCeiling));
    const bool autoRelease = value (pAuto) >= 0.5f;
    const double releaseMs = value (pRelease);
    const double slowC = 1.0 - std::exp (-1.0 / (1.5 * rate));       // the reduction averaged over about a second and a half
    const size_t L = (size_t) look;
    double lowest = 1.0;

    for (int i = 0; i < n; ++i)
    {
        double peak = 0.0;
        for (int c = 0; c < numCh; ++c)
            peak = std::max (peak, std::abs ((double) ch[c][i] * pre));

        // The gain this sample needs, the lowest of the last `look` of them, and that lowest averaged over `look`: a
        // smooth turn-down that reaches each peak's own gain exactly as the peak (held back by look - 1) plays.
        need[(size_t) at] = peak > ceiling ? ceiling / peak : 1.0;
        double low = 1.0;
        for (size_t k = 0; k < L; ++k)
            low = std::min (low, need[k]);
        sum += low - minRing[(size_t) at];
        minRing[(size_t) at] = low;
        const double smooth = std::min (1.0, sum / (double) look);

        // Letting go: Release, or with Auto, quicker after a single peak and slower under steady limiting.
        double ms = releaseMs;
        if (autoRelease)
            ms *= 0.5 + std::min (4.0, slowDb / 2.0);
        const double up = 1.0 - std::exp (-1.0 / (std::max (1.0, ms) * 0.001 * rate));
        gain = smooth < gain ? smooth : gain + (smooth - gain) * up;

        slowDb += (-20.0 * std::log10 (std::max (1.0e-6, gain)) - slowDb) * slowC;
        lowest = std::min (lowest, gain);

        for (int c = 0; c < numCh; ++c)
        {
            auto& h = held[(size_t) c];
            // The sound look - 1 samples back: the one whose need the smoothing has now reached in full.
            const double out = (double) h[(size_t) heldAt] * gain;
            h[(size_t) heldAt] = (float) ((double) ch[c][i] * pre);
            ch[c][i] = (float) std::clamp (out, -ceiling, ceiling);
        }

        at = (at + 1) % look;
        heldAt = (heldAt + 1) % (look - 1);
    }

    setMeter (gainToDb ((float) lowest));
}

//==============================================================================
void masterLimiterChecks (const std::function<void (bool, const std::string&)>& check)
{
    constexpr double rate = 48000.0;

    // A loud mix pulled 12 dB into it: nothing over the Ceiling, and no sample changed but by one gain for both sides.
    MasterLimiter lim; lim.setParam ("threshold", -12.0f); lim.setParam ("ceiling", -1.0f); lim.prepare (rate, 64);
    const int len = 96000;
    std::vector<float> l (len), r (len);
    for (int i = 0; i < len; ++i)
    {
        const double t = i / rate, beat = std::fmod (t, 0.5) < 0.02 ? 1.0 : 0.3;
        l[(size_t) i] = (float) (beat * 0.5 * std::sin (2 * std::numbers::pi * 80 * t) + 0.1 * std::sin (2 * std::numbers::pi * 1000 * t));
        r[(size_t) i] = (float) (beat * 0.4 * std::sin (2 * std::numbers::pi * 80 * t) - 0.1 * std::sin (2 * std::numbers::pi * 1300 * t));
    }
    auto l0 = l, r0 = r;
    for (int a = 0; a < len; a += 64) { float* c[2] { l.data() + a, r.data() + a }; lim.process (c, 2, 64); }

    const double ceiling = dbToGain (-1.0f);
    double most = 0.0, sameGain = 0.0;
    const int late = lim.latencySamples();
    for (int i = late; i < len; ++i)
    {
        most = std::max ({ most, (double) std::abs (l[(size_t) i]), (double) std::abs (r[(size_t) i]) });
        const double gl = std::abs (l0[(size_t) (i - late)]) > 0.05 ? l[(size_t) i] / (l0[(size_t) (i - late)] * 3.981) : -1.0;
        const double gr = std::abs (r0[(size_t) (i - late)]) > 0.05 ? r[(size_t) i] / (r0[(size_t) (i - late)] * 3.981) : -1.0;
        if (gl > 0.0 && gr > 0.0)
            sameGain = std::max (sameGain, std::abs (gl - gr));
    }
    check (most <= ceiling + 1.0e-6, "master limiter: nothing passes the Ceiling (" + std::to_string (gainToDb ((float) most)) + " dB)");
    check (sameGain < 1.0e-3, "master limiter: both sides are turned down together, so the stereo picture stays put");
    check (late == (int) std::lround (MasterLimiter::lookMs * 0.001 * rate) - 1, "master limiter: it looks 1.5 ms ahead and says so");
}

} // namespace gigrig::fx
