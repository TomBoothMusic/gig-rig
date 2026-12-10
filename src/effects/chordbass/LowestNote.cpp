#include "LowestNote.h"
#include <algorithm>
#include <cmath>

namespace gigrig::fx::chordbass
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double semitone = 1.0594630943592953;
    constexpr double firstHz = 65.41, lastHz = 500.0;       // the C under the low E, to the B above the octave of the highest note followed
    constexpr double stageHalfOfPitch = 0.12, stageHalfLeast = 12.0, stageHalfMost = 24.0;  // each of a filter's four stages, Hz either side
    constexpr double innerRateWanted = 12000.0;
    constexpr int lookEvery = 8;
    constexpr double keepAwake = 1.0e-18;                   // far below hearing: keeps idle filters out of slow "denormal" numbers
    constexpr double tiny = 1.0e-12;
    constexpr double sameNote = 0.03;                       // readings within 3% are one note
    constexpr double steadyTone = 0.012;                    // a note's reading moves less than this between looks 30 ms apart
    constexpr double steadyFor = 0.012;                     // and has to hold still this long to be believed
    constexpr double standClear = 2.5;                      // a note stands this far over what the middle filter holds
    constexpr double octaveLeast = 0.1;                     // a string sounds its octave too, within 20 dB
    constexpr double longSteady = 0.12;                     // (a tone that has held this long needs no octave)
    constexpr double confirmWaiting = 0.060;                // ... or this long while something lower is still swelling
    constexpr double confirmNew = 0.018, confirmLower = 0.015, confirmHigher = 0.025;
    constexpr double goneUnder = 0.4, goneFor = 0.060;      // the held note is let go 8 dB under where a new one would be taken, after this long
    constexpr double struckJump = 1.6, struckWithin = 0.150;     // a note taken up must have jumped to 1.6 times its level of 30 ms before, within the last 150 ms
    constexpr double strikeJump = 1.8, strikeGap = 0.060;

    constexpr double combTopHz = 1500.0;
    constexpr double wideHz = 16.0, narrowHz = 7.0, narrowSeconds = 0.060, perHarmonic = 0.004;
    constexpr double pullIn = 0.012, stiff = 1.5e-4;

    double dbToGain (double db)     { return std::pow (10.0, db / 20.0); }
}

//==============================================================================
void NoteFinder::prepare (double innerRate)
{
    rate = innerRate;
    lookSeconds = lookEvery / rate;
    count = 0;

    for (double hz = firstHz; hz <= lastHz && count < most; hz *= semitone)
    {
        auto& b = bands[(size_t) count++];
        const double half = std::clamp (stageHalfOfPitch * hz, stageHalfLeast, stageHalfMost);
        const double r = std::exp (-2.0 * pi * half / rate), turn = 2.0 * pi * hz / rate;
        b.hz = b.tone = b.toneWas = hz;
        b.halfHz = half;
        b.pole = std::polar (r, turn);
        b.centre = std::polar (1.0, turn);
        b.gain = 1.0 - r;
        b.perHalf = r / (1.0 - r);
        b.followCoeff = 1.0 - std::exp (-1.0 / (0.010 * rate));
        b.lagCoeff = 1.0 - std::exp (-lookSeconds / 0.030);
        b.perGapDown = half / (hz * (1.0 - 1.0 / semitone));
        b.perGapUp = half / (hz * (semitone - 1.0));
    }

    topFall = 1.0 - std::exp (-lookSeconds / 0.150);
    reset();
}

void NoteFinder::reset() noexcept
{
    for (auto& b : bands)
    {
        for (auto& s : b.s) s = 0.0;
        b.last = b.turn = 0.0;
        b.size = b.raw = b.rawWas = 0.0;
        b.tone = b.toneWas = b.hz;
        b.steadyRuns = 0;
        b.sinceStruck = 1 << 20;
        b.between = false;
    }

    rootHz = rootPeak = rootLevelWas = pendingHz = top = 0.0;
    pendingRuns = goneRuns = heldRuns = phase = 0;
    strike = false;
}

void NoteFinder::run (double x) noexcept
{
    for (int k = 0; k < count; ++k)
    {
        auto& b = bands[(size_t) k];
        b.s[0] = b.gain * x + b.pole * b.s[0];
        b.s[1] = b.gain * b.s[0] + b.pole * b.s[1];
        b.s[2] = b.gain * b.s[1] + b.pole * b.s[2];
        b.s[3] = b.gain * b.s[2] + b.pole * b.s[3];

        const cd z = b.s[3];
        const cd d = z * std::conj (b.last);
        b.last = z;
        b.turn += b.followCoeff * (d - b.turn);
    }

    if (++phase >= lookEvery)
    {
        phase = 0;
        look();
    }
}

double NoteFinder::levelAt (double hz, double within, double* tone) const noexcept
{
    double sum = 0.0, weighed = 0.0;

    for (int k = 0; k < count; ++k)
    {
        const auto& b = bands[(size_t) k];
        if (b.raw > 0.0 && std::abs (b.tone - hz) < within * hz)
        {
            sum += b.raw;
            weighed += b.raw * b.tone;
        }
    }

    if (tone != nullptr)
        *tone = sum > 0.0 ? weighed / sum : hz;

    return sum;
}

int NoteFinder::looks (Look* out, int room) const noexcept
{
    const int n = std::min (room, count);
    for (int k = 0; k < n; ++k)
        out[k] = { bands[(size_t) k].hz, bands[(size_t) k].tone, bands[(size_t) k].raw };
    return n;
}

void NoteFinder::look() noexcept
{
    strike = false;

    // What each filter hears: where its tone sits and how strong, the filter's own loss put
    // back, and each tone spoken for only by the filter (or the two) nearest to it.
    std::array<double, most> sorted {};
    double loudest = 0.0;

    for (int k = 0; k < count; ++k)
    {
        auto& b = bands[(size_t) k];
        const double m = std::sqrt (std::norm (b.s[3]));
        const cd rot = b.turn * std::conj (b.centre);

        if (m < tiny || rot.real() < tiny * tiny)
        {
            b.raw = 0.0;
            b.tone = b.hz;
        }
        else
        {
            const double offset = std::clamp (rot.imag() / rot.real() * b.perHalf, -2.0, 2.0);
            const double near = std::max (0.0, 1.0 - std::abs (offset) * (offset < 0.0 ? b.perGapDown : b.perGapUp));
            const double back = 1.0 + offset * offset;
            b.tone = b.hz + offset * b.halfHz;
            b.raw = 2.0 * m * back * back * near;
        }

        const bool still = b.raw > 0.0 && std::abs (b.tone - b.toneWas) < steadyTone * b.tone && b.raw > 0.7 * b.rawWas;
        b.steadyRuns = still ? std::min (b.steadyRuns + 1, 1 << 20) : 0;
        b.sinceStruck = b.raw > struckJump * b.rawWas && b.raw > 0.0 ? 0 : std::min (b.sinceStruck + 1, 1 << 24);
        b.rawWas += b.lagCoeff * (b.raw - b.rawWas);
        b.toneWas += b.lagCoeff * (b.tone - b.toneWas);

        sorted[(size_t) k] = b.raw;
        // Only notes it may follow set what "loud" means: picking above High must not push the held low note under the floor.
        if (b.hz <= settings.highHz * (1.0 + sameNote))
            loudest = std::max (loudest, b.raw);
    }

    // A filter midway between two notes a tone apart hears both and reads a note that is not
    // there, between them. It gives itself away by having a strong note in the filter on each side.
    for (int k = 1; k + 1 < count; ++k)
    {
        auto& b = bands[(size_t) k];
        const auto& under = bands[(size_t) (k - 1)];
        const auto& over = bands[(size_t) (k + 1)];
        b.between = under.raw > 0.5 * b.raw && over.raw > 0.5 * b.raw
                    && under.tone < b.tone * (1.0 - 0.5 * sameNote) && over.tone > b.tone * (1.0 + 0.5 * sameNote);
    }

    std::nth_element (sorted.begin(), sorted.begin() + count / 2, sorted.begin() + count);
    const double middle = sorted[(size_t) (count / 2)];
    top = loudest > top ? loudest : top + topFall * (loudest - top);

    const double quiet = dbToGain (settings.quietDb);
    const double need = std::max ({ top * dbToGain (-settings.floorDb), standClear * middle, quiet });

    // ---- the held note ----
    double rootLevel = 0.0;

    if (rootHz > 0.0)
    {
        double tone = rootHz;
        rootLevel = levelAt (rootHz, sameNote, &tone);
        heldRuns = std::min (heldRuns + 1, 1 << 24);

        // A held string does not change note: the reading may only settle, within a quarter tone of where it was taken.
        if (rootLevel > 0.0)
            rootHz = std::clamp (rootHz + 0.02 * (tone - rootHz), takenHz * (1.0 - 0.5 * sameNote), takenHz * (1.0 + 0.5 * sameNote));

        if (rootLevel > strikeJump * rootLevelWas && rootLevel > need && heldRuns * lookSeconds > strikeGap)
        {
            strike = true;
            heldRuns = 0;
            rootPeak = rootLevel;
        }

        rootPeak = std::max (rootPeak, rootLevel);
        rootLevelWas += (1.0 - std::exp (-lookSeconds / 0.020)) * (rootLevel - rootLevelWas);
        goneRuns = rootLevel < goneUnder * need ? goneRuns + 1 : 0;

        if (goneRuns * lookSeconds > goneFor)
        {
            rootHz = rootLevel = 0.0;
            goneRuns = 0;
        }
    }

    // ---- who could take over: the lowest tone that is a note, if under the held one;
    //      or the lowest over it, if the held one has sunk far enough beneath it ----
    const double takeOver = dbToGain (settings.holdDb);
    double wantHz = 0.0;
    bool lower = false, waitForLower = false;

    bool lowerComing = false;      // something under this band is still swelling: the low filters are the slow ones, so wait for it

    for (int k = 0; k < count; ++k)
    {
        const auto& b = bands[(size_t) k];

        if (k > 0)
        {
            const auto& u = bands[(size_t) (k - 1)];
            lowerComing = lowerComing || (u.hz >= settings.lowHz * 0.97 && u.raw > 0.3 * need && u.raw > 1.25 * u.rawWas);
        }

        if (b.raw <= 0.0 || b.between || b.tone < settings.lowHz * (1.0 - 0.5 * sameNote) || b.steadyRuns * lookSeconds < steadyFor)
            continue;

        if (b.tone > settings.highHz * (1.0 + 0.5 * sameNote))
            break;

        const double level = levelAt (b.tone, 0.02);
        if (level < need)
            continue;

        if (b.steadyRuns * lookSeconds < longSteady && levelAt (2.0 * b.tone, sameNote) < octaveLeast * level)
            continue;

        // A bass note starts where a string is struck: a note that has only been ringing on
        // underneath never takes the bass over when the one above or below it stops.
        if (b.sinceStruck * lookSeconds > struckWithin)
            continue;

        waitForLower = lowerComing;

        if (rootHz <= 0.0 || b.tone < rootHz * (1.0 - 1.3 * sameNote))
        {
            wantHz = b.tone;
            lower = true;
            break;
        }

        if (b.tone > rootHz * (1.0 + 1.3 * sameNote) && (rootLevel * takeOver < rootPeak || rootLevel < need) && level > 2.0 * rootLevel)
        {
            wantHz = b.tone;
            break;
        }
    }

    if (wantHz > 0.0)
    {
        pendingRuns = pendingRuns > 0 && std::abs (wantHz - pendingHz) < sameNote * pendingHz ? pendingRuns + 1 : 1;
        pendingHz = wantHz;

        if (pendingRuns * lookSeconds >= (waitForLower ? confirmWaiting : (rootHz <= 0.0 ? confirmNew : (lower ? confirmLower : confirmHigher))))
        {
            rootHz = takenHz = wantHz;
            rootPeak = rootLevelWas = levelAt (rootHz, sameNote);
            pendingRuns = goneRuns = heldRuns = 0;
            strike = true;
        }
    }
    else
        pendingRuns = 0;
}

//==============================================================================
void HarmonicComb::prepare (double innerRate)
{
    rate = innerRate;
    gainUp = 1.0 - std::exp (-1.0 / (0.003 * rate));
    gainDown = 1.0 - std::exp (-1.0 / (0.050 * rate));
    narrowCoeff = 1.0 - std::exp (-(8.0 / rate) / narrowSeconds);
    reset();
}

void HarmonicComb::reset() noexcept
{
    for (auto& t : teeth)
        t = Tooth();

    f0 = wantHz = gain = gainTo = 0.0;
    width = wideHz;
    tick = 0;
}

void HarmonicComb::tune() noexcept
{
    for (int k = 0; k < most; ++k)
    {
        auto& t = teeth[(size_t) k];
        const double h = k + 1.0;
        t.hz = h * f0;
        t.on = t.hz <= combTopHz;
        // The note's octaves (harmonics 1, 2, 4, 8, 16) belong to it alone. The others are also where the
        // chord's fifth and third have theirs, and halved they come out as those notes: they are turned down.
        t.share = ((k + 1) & k) == 0 ? 1.0 : others;
        t.step = std::polar (1.0, 2.0 * pi * t.hz / rate);
    }
}

void HarmonicComb::aim (double noteHz, bool fresh) noexcept
{
    if (noteHz <= 0.0)
    {
        gainTo = 0.0;
        return;
    }

    gainTo = 1.0;
    wantHz = noteHz;

    if (f0 <= 0.0 || std::abs (noteHz / f0 - 1.0) > 0.03)
    {
        f0 = noteHz;
        tune();
        width = wideHz;
    }
    else if (fresh)
        width = wideHz;

    width += narrowCoeff * (narrowHz - width);

    // Each tooth leans to where its harmonic really is (a string's harmonics run a little
    // sharp, and the note is never known to the hertz), within a small pull-in range.
    double sum = 0.0, weight = 0.0;

    for (int k = 0; k < most; ++k)
    {
        auto& t = teeth[(size_t) k];
        if (! t.on)
            continue;

        const double h = k + 1.0;
        const double amp = std::norm (t.a2);

        if (amp > tiny)
        {
            const double off = std::atan2 (t.turn.imag(), t.turn.real()) * rate / (2.0 * pi);
            t.hz = std::clamp (t.hz + 0.02 * off, h * f0 * (1.0 - pullIn), h * f0 * (1.0 + pullIn + stiff * h * h));
            t.step = std::polar (1.0, 2.0 * pi * t.hz / rate);

            if (k < 3)
            {
                sum += amp * t.hz / h;
                weight += amp;
            }
        }

        t.coeff = 1.0 - std::exp (-2.0 * pi * (width + perHarmonic * t.hz) / rate);
    }

    if (weight > 0.0)
        f0 = std::clamp (f0 + 0.01 * (sum / weight - f0), wantHz * 0.975, wantHz * 1.025);
}

double HarmonicComb::run (double x) noexcept
{
    double y = 0.0;

    for (auto& t : teeth)
    {
        if (! t.on)
            continue;

        t.osc *= t.step;
        const cd u = x * std::conj (t.osc);
        t.a1 += t.coeff * (u - t.a1);
        t.a2 += t.coeff * (t.a1 - t.a2);
        t.turn += 0.02 * (t.a2 * std::conj (t.was) - t.turn);
        t.was = t.a2;
        y += 2.0 * t.share * (t.a2 * t.osc).real();
    }

    if (++tick >= 4096)
    {
        tick = 0;
        for (auto& t : teeth)
            t.osc /= std::sqrt (std::norm (t.osc));
    }

    gain += (gainTo > gain ? gainUp : gainDown) * (gainTo - gain);
    return y * gain;
}

//==============================================================================
void LowestNote::prepare (double sampleRate)
{
    step = std::clamp ((int) std::lround (sampleRate / innerRateWanted), 1, mostStep);
    perStep = 1.0 / step;
    finder.prepare (sampleRate / step);
    comb.prepare (sampleRate / step);
    reset();
}

void LowestNote::reset() noexcept
{
    finder.reset();
    comb.reset();
    hist1.fill (0.0);
    hist2.fill (0.0);
    hist3.fill (0.0);
    box1 = box2 = box3 = before = now = 0.0;
    at = looks = 0;
}

void LowestNote::process (const float* in, float* out, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        // Down to the inner rate through three running averages, each one step long.
        const double x = in[i];
        box1 += x - hist1[(size_t) at];
        hist1[(size_t) at] = x;
        const double a1 = box1 * perStep;
        box2 += a1 - hist2[(size_t) at];
        hist2[(size_t) at] = a1;
        const double a2 = box2 * perStep;
        box3 += a2 - hist3[(size_t) at];
        hist3[(size_t) at] = a2;

        if (++at >= step)
        {
            at = 0;
            const double v = box3 * perStep + keepAwake;
            finder.run (v);

            if (++looks >= lookEvery)
            {
                looks = 0;
                comb.aim (finder.noteHz(), finder.struck());
            }

            before = now;
            now = comb.run (v);
        }

        // And back up along a straight line; the bass machine's own filters do the rest.
        out[i] = (float) (before + (now - before) * ((double) (at + 1) * perStep));
    }
}

} // namespace gigrig::fx::chordbass
