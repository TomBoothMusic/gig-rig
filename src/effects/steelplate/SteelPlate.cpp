#include "SteelPlate.h"
#include "PlateOnset.h"

#include <algorithm>
#include <cmath>

namespace gigrig::fx
{

namespace
{
    constexpr double pi = 3.141592653589793, twoPi = 6.283185307179586;
    constexpr int block = 32, fftSize = 64, lines = 32;

    // The Input Filter's places, as the plug-in has them: a low cut (12 dB an octave) at one of six pitches,
    // or a shelf cut at 80 Hz of 4, 10 or 16 dB.
    constexpr double cutHz[6] { 90.0, 125.0, 160.0, 250.0, 270.0, 350.0 };
    constexpr double shelfCutDb[3] { -4.0, -10.0, -16.0 };

    // Mix at 100 % puts the reverb of steady hiss level with the hiss itself at a time of 2 s (about where the old plate's
    // top was); the knob's law is the 1.5th power, so 50 %, where it starts, is 9 dB under that and 30 % nearly 16 dB.
    constexpr float wetAtFull = 0.0588f;

    /** How fast a pitch dies away, in dB per second: a level and two first-order shelves (tools/make_plate_onset.py). */
    double shelfShape (double hz, double corner) noexcept
    {
        const double r = (hz / corner) * (hz / corner);
        return r / (1.0 + r);
    }

    double rateAt (double hz, const double c[3]) noexcept
    {
        return c[0] + c[1] * shelfShape (hz, plateonset::shelfHz[0]) + c[2] * shelfShape (hz, plateonset::shelfHz[1]);
    }

    /** Reverberation Time (seconds at 500 Hz) as how much of the sheet's own decay there is and how much of the damper's.
        With the damper far away the sheet rings about 4 s at 500 Hz; a longer time than that is the sheet's own decay made slower. */
    void damperFor (int plate, double seconds, double c[3]) noexcept
    {
        const auto& p = plateonset::plate[std::clamp (plate, 0, plateonset::plates - 1)];
        const double sheet[3] { p.sheet[0], p.sheet[1], p.sheet[2] };
        const double damper[3] { plateonset::damper[0], plateonset::damper[1], plateonset::damper[2] };
        const double own = rateAt (500.0, sheet), added = rateAt (500.0, damper);
        const double need = 60.0 / std::max (0.1, seconds);
        const double s = need >= own ? 1.0 : need / own;
        const double d = need >= own ? (need - own) / added : 0.0;
        for (int j = 0; j < 3; ++j)
            c[j] = s * sheet[j] + d * damper[j];
    }

    /** A 64-point transform, forwards or back (back also divides by 64). Small enough to do in place with no tables but these. */
    struct Fft
    {
        Fft()
        {
            for (int i = 0; i < fftSize; ++i)
            {
                int r = 0;
                for (int b = 0; b < 6; ++b)
                    if (i & (1 << b))
                        r |= 1 << (5 - b);
                swap[(size_t) i] = r;
            }
            for (int i = 0; i < fftSize / 2; ++i)
            {
                co[(size_t) i] = (float) std::cos (twoPi * i / fftSize);
                si[(size_t) i] = (float) std::sin (twoPi * i / fftSize);
            }
        }

        void run (float* re, float* im, bool back) const noexcept
        {
            for (int i = 0; i < fftSize; ++i)
            {
                const int j = swap[(size_t) i];
                if (j > i) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
            }

            for (int span = 1; span < fftSize; span <<= 1)
            {
                const int step = fftSize / (2 * span);
                for (int i = 0; i < fftSize; i += 2 * span)
                    for (int j = 0; j < span; ++j)
                    {
                        const float wr = co[(size_t) (j * step)], wi = back ? si[(size_t) (j * step)] : -si[(size_t) (j * step)];
                        const int a = i + j, b = a + span;
                        const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                        re[b] = re[a] - tr; im[b] = im[a] - ti;
                        re[a] += tr;        im[a] += ti;
                    }
            }

            if (back)
                for (int i = 0; i < fftSize; ++i) { re[i] *= 1.0f / fftSize; im[i] *= 1.0f / fftSize; }
        }

        std::array<int, fftSize> swap {};
        std::array<float, fftSize / 2> co {}, si {};
    };

    const Fft& fft()
    {
        static const Fft f;
        return f;
    }

    /** Which way the start goes into each line and how the lines are heard: the two pickups together (mid) go into every
        other line and are heard from half the lines, half their difference (side) the other half. As in the tool. */
    struct Wiring
    {
        Wiring()
        {
            for (int i = 0; i < lines; ++i)
            {
                int bits = 0;
                for (int b = 0; b < 5; ++b)
                    bits += (i >> b) & 1;
                const float sign = (bits & 1) ? -1.0f : 1.0f;
                const float flip = ((i / 4) & 1) ? -1.0f : 1.0f;
                inMid[(size_t) i]   = (i & 1) ? 0.0f : sign;
                inSide[(size_t) i]  = (i & 1) ? sign : 0.0f;
                tapMid[(size_t) i]  = ((i / 2) & 1) ? 0.0f : flip;
                tapSide[(size_t) i] = ((i / 2) & 1) ? flip : 0.0f;
            }
        }
        std::array<float, lines> inMid {}, inSide {}, tapMid {}, tapSide {};
    };

    const Wiring& wiring()
    {
        static const Wiring w;
        return w;
    }

    /** The lines mixed into each other, every one into every one, the energy kept (a Hadamard matrix). */
    inline void mixLines (float* v) noexcept
    {
        for (int span = 1; span < lines; span <<= 1)
            for (int i = 0; i < lines; i += span << 1)
                for (int j = i; j < i + span; ++j)
                {
                    const float a = v[j], b = v[j + span];
                    v[j] = a + b;
                    v[j + span] = a - b;
                }
        for (int i = 0; i < lines; ++i)
            v[i] *= 0.17677669f;        // 1 / sqrt (32)
    }

    /** One pickup's start at another rate than the table's 48 kHz (a windowed sinc; only where the rig runs at 44.1 or 88.2 kHz). */
    std::vector<double> atRate (const float* table, int length, double rate)
    {
        std::vector<double> out;
        if (std::abs (rate - plateonset::rate) < 1.0)
        {
            out.assign (table, table + length);
            return out;
        }

        const double ratio = plateonset::rate / rate, cut = std::min (1.0, rate / plateonset::rate);
        const int n = (int) std::floor ((length - 1) / ratio);
        constexpr int reach = 24;
        out.assign ((size_t) n, 0.0);
        for (int i = 0; i < n; ++i)
        {
            const double t = i * ratio;
            const int k0 = (int) std::floor (t);
            double sum = 0.0;
            for (int k = k0 - reach + 1; k <= k0 + reach; ++k)
            {
                if (k < 0 || k >= length) continue;
                const double x = t - k;
                const double sinc = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (pi * cut * x) / (pi * cut * x);
                const double window = 0.5 + 0.5 * std::cos (pi * x / reach);
                sum += table[k] * sinc * window * cut;
            }
            out[(size_t) i] = sum * ratio;
        }

        // The first piece must be silence (the convolution answers one piece late): fade in what follows it.
        for (int i = 0; i < std::min (n, block); ++i) out[(size_t) i] = 0.0;
        for (int i = 0; i < 16 && block + i < n; ++i) out[(size_t) (block + i)] *= 0.5 - 0.5 * std::cos (pi * (i + 0.5) / 16.0);
        return out;
    }
}

SteelPlate::SteelPlate()
{
    // Ids never change: they are saved in presets, songs and mixer set-ups. New settings go at the end.
    // The names and ranges are the plug-in's own (docs/labels.md, "Copies of real gear").
    pPlate   = addChoice ("plate",  "Plate Select", { "A", "B", "C" }, 1);
    pTimeA   = addParam ("timea",   "Time A", "s", timeMin, timeMax, 1.5f);
    pTimeB   = addParam ("timeb",   "Time B", "s", timeMin, timeMax, 2.0f);
    pTimeC   = addParam ("timec",   "Time C", "s", timeMin, timeMax, 3.0f);
    pFilter  = addChoice ("filter", "Input Filter", { "Off", "90", "125", "160", "250", "270", "350", "-4", "-10", "-16" }, 0);
    pWidth   = addParam ("width",   "Width",   "%",  0.0f, 100.0f, 100.0f);
    pBalance = addParam ("balance", "Balance", "",   -100.0f, 100.0f, 0.0f);
    pRate    = addParam ("rate",    "Rate",    "Hz", 0.01f, 1.0f, 0.1f);
    pDepth   = addParam ("depth",   "Depth",   "c",  0.0f, 10.0f, 0.0f);
    pEq      = addToggle ("eq",     "EQ", false);
    pLoFreq  = addParam ("lofreq",  "LF",      "Hz", 20.0f, 2000.0f, 200.0f);
    pLoGain  = addParam ("logain",  "LF Gain", "dB", -12.0f, 12.0f, 0.0f);
    pHiFreq  = addParam ("hifreq",  "HF",      "Hz", 200.0f, 20000.0f, 2000.0f);
    pHiGain  = addParam ("higain",  "HF Gain", "dB", -12.0f, 12.0f, 0.0f);
    pPre     = addParam ("predelay", "Pre Delay", "ms", 0.0f, 250.0f, 0.0f, 0.0f);     // glides on its own
    pMix     = addParam ("reverb",  "Mix",     "%",  0.0f, 100.0f, 50.0f);
}

double SteelPlate::decayRate (int plate, double seconds, double hz) noexcept
{
    double c[3];
    damperFor (plate, seconds, c);
    return rateAt (hz, c);
}

double SteelPlate::sheetTime (int plate) noexcept
{
    const auto& p = plateonset::plate[std::clamp (plate, 0, plateonset::plates - 1)];
    const double sheet[3] { p.sheet[0], p.sheet[1], p.sheet[2] };
    return 60.0 / rateAt (500.0, sheet);
}

void SteelPlate::onPrepare (double rate, int maxBlock)
{
    useSide (maxBlock);

    factor = rate >= 88000.0 ? 2 : 1;
    coreRate = rate / factor;
    const auto c = HalfBand::design (0.04);
    down.setCoefs (c);
    upMid.setCoefs (c);
    upSide.setCoefs (c);

    // ---- the start of each plate, cut in pieces of 32 samples and turned into spectra ----
    const int keep = (int) std::ceil (plateonset::fadeEnd * coreRate);
    parts = (keep - block + block - 1) / block;
    feedParts = (int) (plateonset::feedEnd * coreRate) / block - 1;

    for (int p = 0; p < numPlates; ++p)
    {
        const auto left = atRate (plateonset::plate[p].left, plateonset::length, coreRate);
        const auto right = atRate (plateonset::plate[p].right, plateonset::length, coreRate);
        auto& re = baseRe[(size_t) p];
        auto& im = baseIm[(size_t) p];
        re.assign ((size_t) (parts * fftSize), 0.0f);
        im.assign ((size_t) (parts * fftSize), 0.0f);

        for (int q = 0; q < parts; ++q)
        {
            float* r = re.data() + q * fftSize;
            float* i = im.data() + q * fftSize;
            for (int k = 0; k < block; ++k)
            {
                const int n = (q + 1) * block + k;          // the first piece, silence, is left out: the convolution's own delay stands in for it
                if (n >= (int) left.size() || n >= (int) right.size())
                    break;
                // The start fades away as the network of lines fills in (the two together keep the plate's level).
                const double t = n / coreRate;
                const double u = std::clamp ((t - plateonset::feedEnd) / (plateonset::fadeEnd - plateonset::feedEnd), 0.0, 1.0);
                const double w = std::cos (0.5 * pi * u);
                r[k] = (float) (0.5 * (left[(size_t) n] + right[(size_t) n]) * w);      // the two pickups together
                i[k] = (float) (0.5 * (left[(size_t) n] - right[(size_t) n]) * w);      // half their difference
            }
            fft().run (r, i, false);
        }
    }

    startRe.assign ((size_t) (parts * fftSize), 0.0f);
    startIm.assign ((size_t) (parts * fftSize), 0.0f);
    pastRe.assign ((size_t) (parts * fftSize), 0.0f);
    pastIm.assign ((size_t) (parts * fftSize), 0.0f);

    // ---- the lines ----
    const int swingRoom = (int) (0.008 * coreRate) + 8;
    for (int i = 0; i < lines; ++i)
    {
        int len = (int) std::lround (plateonset::lineLength[i] * coreRate / plateonset::rate);
        if (std::abs (coreRate - plateonset::rate) >= 1.0)
        {
            len |= 1;                                           // odd, and no two alike
            while (i > 0 && len <= length[(size_t) (i - 1)])
                len += 2;
        }
        length[(size_t) i] = len;
        line[(size_t) i].setMaxSamples (len + swingRoom);
    }

    for (int j = 0; j < 2; ++j)
        shelfTan[j] = std::tan (pi * plateonset::shelfHz[j] / coreRate);

    pre.setMaxSamples ((int) (0.25 * coreRate) + 16);
    (void) wiring();
    lastRate = lastLoF = lastHiF = lastEqAmount = -1.0f;
    lastLoG = lastHiG = -100.0f;
    filterNow = -1;
    plateNow = -1;
    onReset();
}

void SteelPlate::onReset() noexcept
{
    for (auto& l : line) l.clear();
    pre.clear();
    std::fill (pastRe.begin(), pastRe.end(), 0.0f);
    std::fill (pastIm.begin(), pastIm.end(), 0.0f);
    before = {}; now = {};
    outMid = {}; outSide = {}; feedMid = {}; feedSide = {};
    xa = {}; ya = {}; xb = {}; yb = {};
    head = 0; at = 0;
    meterSquare = 0.0f;
    setMeter (-60.0f);

    down.clear(); upMid.clear(); upSide.clear();
    haveCarry = false;
    carry = 0.0f;
    hereMid.fill (0.0f); hereSide.fill (0.0f);
    hereCount = factor == 2 ? 1 : 0;        // one sample of slack, so an odd-sized chunk always has one to give

    filter.clear(); eqLow.clear(); eqHigh.clear();
    eqAmount = value (pEq) > 0.5f ? 1.0f : 0.0f;
    sideWas = false;

    for (int k = 0; k < wobbled; ++k)
    {
        const double start = twoPi * (double) k / (double) wobbled;      // spread round the circle
        lfoRe[(size_t) k] = std::cos (start);
        lfoIm[(size_t) k] = std::sin (start);
    }

    preNow = std::round (value (pPre) * 0.001 * coreRate);
    duck = feedIn = 1.0f;
    hold = 0;
    changing = 0;
    setPlate ((int) std::lround (value (pPlate)));
}

void SteelPlate::setPlate (int plate) noexcept
{
    plateNow = std::clamp (plate, 0, numPlates - 1);
    timeNow = value (plateNow == 0 ? pTimeA : plateNow == 1 ? pTimeB : pTimeC);
    setDamping();
}

/** Each line's loss once round, the tail's level and the start's own decay, from the plate and its Reverberation Time. */
void SteelPlate::setDamping() noexcept
{
    double c[3];
    damperFor (plateNow, timeNow, c);

    const auto shelf = [] (double g, double tanHalf, float& n0, float& n1, float& d1)
    {
        const double k = tanHalf * std::sqrt (g);       // half its dB at the corner, whatever the gain
        n0 = (float) ((g + k) / (1.0 + k));
        n1 = (float) ((k - g) / (1.0 + k));
        d1 = (float) ((k - 1.0) / (1.0 + k));
    };

    for (int i = 0; i < lines; ++i)
    {
        const auto s = (size_t) i;
        const double tau = length[s] / coreRate;
        g0[s] = (float) std::pow (10.0, -tau * c[0] / 20.0);
        shelf (std::pow (10.0, -tau * c[1] / 20.0), shelfTan[0], a0[s], a1[s], a2[s]);
        shelf (std::pow (10.0, -tau * c[2] / 20.0), shelfTan[1], b0[s], b1[s], b2[s]);
    }

    const auto& p = plateonset::plate[plateNow];
    tailLevel = (float) std::pow (10.0, (p.levelDb - p.slopeDb * 60.0 / std::max (0.1f, timeNow)) / 20.0);
    scaleStart();
}

/** The start was worked out with the damper far away: at another setting each pitch of it dies away faster (or, past
    about 4 s, slower) by the same figures the lines use, piece by piece. */
void SteelPlate::scaleStart() noexcept
{
    double c[3];
    damperFor (plateNow, timeNow, c);
    const auto& p = plateonset::plate[plateNow];
    const double sheet[3] { p.sheet[0], p.sheet[1], p.sheet[2] };

    float g[fftSize], e[fftSize];
    const double binHz = coreRate / fftSize, piece = block / coreRate;
    for (int k = 0; k <= fftSize / 2; ++k)
    {
        const double hz = k == 0 ? 0.3 * binHz : k * binHz;
        const double extra = (rateAt (hz, c) - rateAt (hz, sheet)) * 0.11512925465;     // dB per second, as a natural log
        g[k] = (float) std::exp (-extra * 1.5 * piece);                                  // the middle of the first piece kept
        e[k] = (float) std::exp (-extra * piece);
        if (k > 0 && k < fftSize / 2) { g[fftSize - k] = g[k]; e[fftSize - k] = e[k]; }
    }

    const float* fromRe = baseRe[(size_t) plateNow].data();
    const float* fromIm = baseIm[(size_t) plateNow].data();
    float* toRe = startRe.data();
    float* toIm = startIm.data();
    for (int q = 0; q < parts; ++q)
    {
        for (int k = 0; k < fftSize; ++k)
        {
            toRe[q * fftSize + k] = fromRe[q * fftSize + k] * g[k];
            toIm[q * fftSize + k] = fromIm[q * fftSize + k] * g[k];
            g[k] *= e[k];
        }
    }
}

void SteelPlate::setFilter (int choice) noexcept
{
    filterNow = choice;
    const bool on = choice >= 1 && choice <= 9;
    if (choice >= 1 && choice <= 6)      filter.highPass (coreRate, cutHz[choice - 1]);
    else if (choice >= 7 && choice <= 9) filter.lowShelf (coreRate, 80.0, shelfCutDb[choice - 7]);
    if (on != filterOn) filter.clear();
    filterOn = on;
}

void SteelPlate::setEq() noexcept
{
    lastLoF = value (pLoFreq); lastLoG = value (pLoGain);
    lastHiF = value (pHiFreq); lastHiG = value (pHiGain);
    lastEqAmount = eqAmount;
    eqLow.lowShelf (coreRate, lastLoF, lastLoG * eqAmount);
    eqHigh.highShelf (coreRate, std::min ((double) lastHiF, 0.45 * coreRate), lastHiG * eqAmount);
    const bool runs = eqAmount > 0.0f;
    if (! runs && eqRuns) { eqLow.clear(); eqHigh.clear(); }
    eqRuns = runs;
}

/** One piece of 32 samples is in: what the start makes of it and of the pieces before it, for the next 32 samples. */
void SteelPlate::runBlock() noexcept
{
    float re[fftSize], im[fftSize];
    for (int i = 0; i < block; ++i)
    {
        re[i] = before[(size_t) i];
        re[block + i] = now[(size_t) i];
        im[i] = im[block + i] = 0.0f;
    }
    before = now;
    fft().run (re, im, false);

    head = head + 1 < parts ? head + 1 : 0;
    std::copy (re, re + fftSize, pastRe.begin() + head * fftSize);
    std::copy (im, im + fftSize, pastIm.begin() + head * fftSize);

    // The first 31 ms of the start is also what the lines are fed, so it is added up on its own.
    float feedRe[fftSize] {}, feedIm[fftSize] {}, restRe[fftSize] {}, restIm[fftSize] {};
    const float* const hRe = startRe.data();
    const float* const hIm = startIm.data();
    const float* const xRe = pastRe.data();
    const float* const xIm = pastIm.data();

    for (int q = 0; q < parts; ++q)
    {
        const int slot = head - q >= 0 ? head - q : head - q + parts;
        const float* const xr = xRe + slot * fftSize;
        const float* const xi = xIm + slot * fftSize;
        const float* const hr = hRe + q * fftSize;
        const float* const hi = hIm + q * fftSize;
        float* const yr = q < feedParts ? feedRe : restRe;
        float* const yi = q < feedParts ? feedIm : restIm;
        for (int k = 0; k < fftSize; ++k)
        {
            yr[k] += xr[k] * hr[k] - xi[k] * hi[k];
            yi[k] += xr[k] * hi[k] + xi[k] * hr[k];
        }
    }

    fft().run (feedRe, feedIm, true);
    fft().run (restRe, restIm, true);
    for (int i = 0; i < block; ++i)
    {
        feedMid[(size_t) i]  = feedRe[block + i];
        feedSide[(size_t) i] = feedIm[block + i];
        outMid[(size_t) i]   = feedRe[block + i] + restRe[block + i];
        outSide[(size_t) i]  = feedIm[block + i] + restIm[block + i];
    }
}

/** The plate itself, at its own rate: m samples in, the two pickups together and half their difference out. */
void SteelPlate::core (const float* in, int m, float* mid, float* side, bool wantSide) noexcept
{
    const auto& w = wiring();
    const double preTarget = std::round (value (pPre) * 0.001 * coreRate);
    const int plateWanted = std::clamp ((int) std::lround (value (pPlate)), 0, numPlates - 1);
    const float timeWanted = value (plateNow == 0 ? pTimeA : plateNow == 1 ? pTimeB : pTimeC);
    const float duckStep = (float) (1.0 / (0.02 * coreRate));

    // Mod: eight of the lines are read a little nearer and further in turn, each at its own pace, so the tail's pitch
    // drifts by Depth cents each way (no more than 8 ms of travel, which a slow Rate reaches before 10 cents).
    const double depth = value (pDepth), rateHz = std::max (0.005, (double) value (pRate));
    const double swing = depth > 0.0 ? std::min (0.008, depth / (1731.234 * twoPi * rateHz)) * coreRate : 0.0;
    if (swing > 0.0 && value (pRate) != lastRate)
    {
        lastRate = value (pRate);
        for (int k = 0; k < wobbled; ++k)
        {
            const double turn = twoPi * rateHz * (1.0 + 0.083 * k) / coreRate;
            lfoStepRe[(size_t) k] = std::cos (turn);
            lfoStepIm[(size_t) k] = std::sin (turn);
        }
    }

    const float amount = wetAtFull * std::pow (value (pMix) * 0.01f, 1.5f);
    const float width = value (pWidth) * 0.01f, lean = value (pBalance) * 0.01f;
    float square = 0.0f;

    for (int j = 0; j < m; ++j)
    {
        // A new plate. What goes into the plate fades out, the start is given time to play out what it has heard (so the
        // change cannot throw a click into the lines, which would ring on as a tail), the reverb fades out, the plate is
        // changed, and both fade in again. A tenth of a second in all; the lines keep ringing, at the new plate's decay.
        if (changing == 0 && plateWanted != plateNow)
            changing = 1;

        if (changing == 1)
        {
            feedIn = std::max (0.0f, feedIn - duckStep);
            if (feedIn <= 0.0f) { changing = 2; hold = (parts + 2) * block; }
        }
        else if (changing == 2)
        {
            if (--hold < (int) (0.02 * coreRate))
                duck = std::max (0.0f, duck - duckStep);
            if (hold <= 0)
            {
                duck = 0.0f;
                setPlate (plateWanted);
                changing = 3;
                hold = block;
            }
        }
        else if (changing == 3)
        {
            if (hold > 0)
                --hold;
            else
            {
                duck = std::min (1.0f, duck + duckStep);
                feedIn = std::min (1.0f, feedIn + duckStep);
                if (duck >= 1.0f && feedIn >= 1.0f)
                    changing = 0;
            }
        }

        // Pre Delay (it glides when the knob moves, at most a sixteenth off real time, so the pitch barely bends).
        pre.write (in[j]);
        float x;
        if (preNow != preTarget)
        {
            preNow += std::clamp (preTarget - preNow, -0.0625, 0.0625);
            x = pre.read (preNow);
        }
        else
            x = pre.readWhole ((int) preNow);

        if (filterOn)
            x = filter.run (x, 0);
        x *= feedIn;

        // The start: this sample goes in, and the answer to the last piece comes out.
        const auto a = (size_t) at;
        now[a] = x;
        const float startMid = outMid[a], startSide = outSide[a], fm = feedMid[a], fs = feedSide[a];
        if (++at == block)
        {
            at = 0;
            runBlock();
            if (timeWanted != timeNow && changing == 0)                 // once a piece is often enough, and never heard as steps
            {
                timeNow = timeWanted;
                setDamping();
            }
        }

        // The tail: every line read, turned down as the plate turns each pitch down once round, mixed into each other and written back with the start.
        float v[lines];
        float tailMid = 0.0f, tailSide = 0.0f;
        for (int i = 0; i < lines; ++i)
        {
            const auto s = (size_t) i;
            float o;
            if (swing > 0.0 && (i & 3) == 3)
            {
                const auto k = (size_t) (i >> 2);
                const double re = lfoRe[k] * lfoStepRe[k] - lfoIm[k] * lfoStepIm[k];
                lfoIm[k] = lfoRe[k] * lfoStepIm[k] + lfoIm[k] * lfoStepRe[k];
                lfoRe[k] = re;
                o = line[s].read ((double) (length[s] - 1) + swing * lfoIm[k]);
            }
            else
                o = line[s].readWhole (length[s] - 1);

            tailMid += w.tapMid[s] * o;
            tailSide += w.tapSide[s] * o;

            float y1 = a0[s] * o + a1[s] * xa[s] - a2[s] * ya[s];
            if (std::abs (y1) < 1.0e-20f) y1 = 0.0f;
            xa[s] = o; ya[s] = y1;
            float y2 = b0[s] * y1 + b1[s] * xb[s] - b2[s] * yb[s];
            if (std::abs (y2) < 1.0e-20f) y2 = 0.0f;
            xb[s] = y1; yb[s] = y2;
            v[i] = y2 * g0[s];
        }

        mixLines (v);
        for (int i = 0; i < lines; ++i)
            line[(size_t) i].write (v[i] + w.inMid[(size_t) i] * fm + w.inSide[(size_t) i] * fs);

        float wetMid = startMid + tailLevel * tailMid;
        float wetSide = startSide + tailLevel * tailSide;

        if (eqRuns)
        {
            wetMid = eqHigh.run (eqLow.run (wetMid, 0), 0);
            if (wantSide)
                wetSide = eqHigh.run (eqLow.run (wetSide, 1), 1);
        }

        // Width is how far apart the two pickups are heard; Balance leans the reverb left or right. Neither touches the two together.
        const float level = amount * duck;
        mid[j] = level * wetMid;
        side[j] = level * (width * wetSide - lean * wetMid);
        square += mid[j] * mid[j];
    }

    // The VU (28 Dec 2026, Tom: "VU - yes"): the reverb leaving the unit, averaged over about 60 ms as a meter's rectifier
    // does (the needle's own weight is the page's), against 0 = 18 dB under full scale. It only reads what was just made.
    if (m > 0)
    {
        meterSquare += (square / (float) m - meterSquare) * (1.0f - std::exp (-(float) m / (float) (0.06 * coreRate)));
        if (meterSquare < 1.0e-12f) meterSquare = 0.0f;
        setMeter (std::clamp (10.0f * std::log10 (std::max (meterSquare, 1.0e-12f) / (meterZero * meterZero)), -60.0f, 6.0f));
    }

    if (swing > 0.0)
        for (int k = 0; k < wobbled; ++k)       // the wobbles' circles drift off size with rounding: put them back on it once a piece
        {
            const auto s = (size_t) k;
            const double r = std::sqrt (lfoRe[s] * lfoRe[s] + lfoIm[s] * lfoIm[s]);
            if (r > 0.0) { lfoRe[s] /= r; lfoIm[s] /= r; }
        }
}

void SteelPlate::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const int choice = (int) std::lround (value (pFilter));
    if (choice != filterNow)
        setFilter (choice);

    // The Equalizer's In switch fades the two shelves in and out over 30 ms; out, the reverb does not pass through them at all.
    const float eqWanted = value (pEq) > 0.5f ? 1.0f : 0.0f;
    if (eqAmount != eqWanted)
    {
        const float step = (float) n / (float) (0.03 * sampleRate());
        eqAmount = eqWanted > eqAmount ? std::min (eqWanted, eqAmount + step) : std::max (eqWanted, eqAmount - step);
    }
    if (eqAmount != lastEqAmount || (eqAmount > 0.0f && (value (pLoFreq) != lastLoF || value (pLoGain) != lastLoG || value (pHiFreq) != lastHiF || value (pHiGain) != lastHiG)))
        setEq();

    // The side signal (half of left minus right) is made only while Width or Balance is off zero.
    float* const side = (value (pWidth) > 0.0f || value (pBalance) != 0.0f) && n <= chunk ? sideChunk() : nullptr;
    const bool wantSide = side != nullptr;
    if (! wantSide && sideWas)
    {
        upSide.clear();
        hereSide.fill (0.0f);
        eqLow.z1[1] = eqLow.z2[1] = eqHigh.z1[1] = eqHigh.z2[1] = 0.0;
    }
    sideWas = wantSide;

    float low[chunk], lowMid[chunk], lowSide[chunk];
    const float* const x = ch[0];

    if (factor == 1)
    {
        core (x, n, lowMid, lowSide, wantSide);
        for (int i = 0; i < n; ++i)
        {
            const float out = x[i] + lowMid[i];
            for (int c = 0; c < numCh; ++c)
                ch[c][i] = out;
        }
        if (wantSide)
            std::copy (lowSide, lowSide + n, side);
        return;
    }

    // At 88.2 or 96 kHz: down to half the rate, through the plate, and back up. The dry sound stays where it is.
    int m = 0;
    for (int i = 0; i < n; ++i)
    {
        if (! haveCarry) { carry = x[i]; haveCarry = true; }
        else             { low[m++] = (float) down.down (carry, x[i]); haveCarry = false; }
    }

    core (low, m, lowMid, lowSide, wantSide);

    for (int i = 0; i < m; ++i)
    {
        double a, b;
        upMid.up (lowMid[i], a, b);
        hereMid[(size_t) hereCount] = (float) a;
        hereMid[(size_t) hereCount + 1] = (float) b;
        if (wantSide)
        {
            upSide.up (lowSide[i], a, b);
            hereSide[(size_t) hereCount] = (float) a;
            hereSide[(size_t) hereCount + 1] = (float) b;
        }
        else
            hereSide[(size_t) hereCount] = hereSide[(size_t) hereCount + 1] = 0.0f;
        hereCount += 2;
    }

    const int give = std::min (n, hereCount);
    for (int i = 0; i < n; ++i)
    {
        const float out = x[i] + (i < give ? hereMid[(size_t) i] : 0.0f);
        for (int c = 0; c < numCh; ++c)
            ch[c][i] = out;
    }
    if (wantSide)
        for (int i = 0; i < n; ++i)
            side[i] = i < give ? hereSide[(size_t) i] : 0.0f;

    std::copy (hereMid.begin() + give, hereMid.begin() + hereCount, hereMid.begin());
    std::copy (hereSide.begin() + give, hereSide.begin() + hereCount, hereSide.begin());
    hereCount -= give;
}

} // namespace gigrig::fx
