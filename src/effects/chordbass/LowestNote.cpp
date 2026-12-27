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
    constexpr double settleSeconds = 0.100;                 // a note just taken follows its reading this long (27 Dec 2026: taken sooner, it may still be rising to pitch)
    constexpr double steadyFor = 0.012;                     // and has to hold still this long to be believed
    constexpr double standClear = 2.5;                      // a note stands this far over what the middle filter holds
    constexpr double octaveLeast = 0.1;                     // a string sounds its octave too, within 20 dB
    constexpr double longSteady = 0.12;                     // (a tone that has held this long needs no octave)
    constexpr double confirmWaiting = 0.030;                // ... or this long while something lower is still swelling (60 ms until 27 Dec 2026: every pick swells the filters under it)
    constexpr double confirmUnsettled = 0.075;              // ... or this long while a note under it, loud enough, has not settled (150 ms until 27 Dec 2026)
    constexpr double lowerApart = 0.92;                     // (something lower: reading at least a semitone and a half under the note)
    constexpr double confirmNew = 0.018, confirmLower = 0.015, confirmHigher = 0.025;
    constexpr double goneUnder = 0.4, goneFor = 0.060;      // the held note is let go 8 dB under where a new one would be taken, after this long
    constexpr double struckJump = 1.6, struckWithin = 0.150;     // a note taken up must have jumped to 1.6 times its level of 30 ms before, within the last 150 ms
    constexpr double strikeJump = 1.8, strikeGap = 0.060;

    // Stay: what tells a strum (a new chord) from one string picked over a chord that is still ringing.
    constexpr double companyJump = 1.8, ownJump = 1.35, jumpLag = 0.200;   // a string just struck is this many times what its filter held a fifth of a second before
    constexpr int strumCompany = 1;                         // a strum over a ringing low string: this many other strings struck with the new low note
    constexpr double strumNew = 2.0;                        // the new low note was not sounding before (a string of the same chord struck again is no new chord)
    constexpr double strumLeast = 0.5;                      // and the new low note at least this share of the ringing one
    constexpr double strumAfter = 0.25;                     // and never within this long of the held note's own start
    constexpr double companyLeast = 0.3;                    // another struck note counts from this share of the note's own level
    constexpr double bedLeast = 0.5;                        // a note still ringing counts from this share
    constexpr double backWithin = 1.0;                      // how long the note before is remembered
    constexpr double settledAfter = 0.50;                   // Change: the bass has settled this long after its note was taken
    constexpr double stoppedFall = 2.5, stoppedLag = 0.150; // a string that was stopped fell to under 1 / 2.5 of its level of 150 ms before

    constexpr double combTopHz = 1500.0;
    constexpr double wideHz = 16.0, narrowHz = 7.0, narrowSeconds = 0.060, perHarmonic = 0.004;
    constexpr double pullIn = 0.012, stiff = 1.5e-4;

    // What a low string alone gives (Tom's own single notes, and the made-up guitar): its octave about as strong as
    // the note, the harmonics above that falling away. A harmonic stronger than this against the note's own first
    // harmonic is not the low string's: it is another string of the chord sounding at the same place.
    constexpr double ownOctaveDb = 3.0, ownThirdDb = -6.0, ownFallDb = 5.0, ownTopFallDb = 15.0;   // harmonic 2; harmonic 3; less for each doubling above 3; and above 8
    constexpr double tighterDb = 6.0, looserDb = 30.0;      // Clean at 1 holds them this much tighter still; each tenth under 1 allows 3 dB more, and 0 is no limit at all
    constexpr double ringFallDb = 8.0, ringSlow = 0.060, ringLongest = 3.0;   // Ring on: dB it falls over half a second; the size it starts from is of this long before; and never longer than this
    // A harmonic of the held note may grow only as its first harmonic grows (a re-strike of the low string); a note an
    // octave up picked over it cannot swell the bass again (Tom, 27 Dec 2026). After the note is taken, or its first
    // harmonic jumps, each harmonic is free for this long; after that it is held to its share of the first harmonic
    // (with this much room, let up this slowly), and never turned down more than this.
    constexpr double learnSeconds = 0.080, ratioHead = 1.25, ratioRoom = 1.0003, ratioFloor = 0.5, firstJump = 1.15;
    constexpr double heldBackSeconds = 0.025, ownHoldSeconds = 1.0;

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
        b.hz = b.tone = b.toneWas = b.quickWas = hz;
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
    quickCoeff = 1.0 - std::exp (-lookSeconds / 0.005);
    slowCoeff = 1.0 - std::exp (-lookSeconds / stoppedLag);
    slowerCoeff = 1.0 - std::exp (-lookSeconds / jumpLag);
    reset();
}

void NoteFinder::reset() noexcept
{
    for (auto& b : bands)
    {
        for (auto& s : b.s) s = 0.0;
        b.last = b.turn = 0.0;
        b.size = b.raw = b.rawWas = b.slow = 0.0;
        b.tone = b.toneWas = b.quickWas = b.hz;
        b.quickRuns = 0;
        b.steadyRuns = 0;
        b.sinceStruck = 1 << 20;
        b.between = false;
    }

    rootHz = rootPeak = rootLevelWas = rootSlow = diedHz = beforeHz = pendingHz = top = 0.0;
    sinceBefore = 0;
    pendingRuns = goneRuns = heldRuns = phase = takenRuns = 0;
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
        const bool quick = b.raw > 0.0 && std::abs (b.tone - b.quickWas) < steadyTone * b.tone && b.raw > 0.7 * b.rawWas;
        b.quickRuns = quick ? std::min (b.quickRuns + 1, 1 << 20) : 0;
        b.quickWas += quickCoeff * (b.tone - b.quickWas);
        b.sinceStruck = b.raw > struckJump * b.rawWas && b.raw > 0.0 ? 0 : std::min (b.sinceStruck + 1, 1 << 24);
        b.rawWas += b.lagCoeff * (b.raw - b.rawWas);
        b.slow += slowerCoeff * (b.size - b.slow);
        b.size = m;
        b.toneWas += b.lagCoeff * (b.tone - b.toneWas);

        sorted[(size_t) k] = b.raw;
        // Only notes it may follow set what "loud" means: picking above High must not push the held low note under the floor.
        if (b.hz <= settings.highHz * (1.0 + sameNote))
            loudest = std::max (loudest, b.raw * tiltAt (b.tone));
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
    heardNow = loudest;
    quietNow = quiet;
    const double need = std::max ({ top * dbToGain (-settings.floorDb), standClear * middle, quiet });

    // ---- the held note ----
    double rootLevel = 0.0;

    if (rootHz > 0.0)
    {
        double tone = rootHz;
        rootLevel = levelAt (rootHz, sameNote, &tone);
        heldRuns = std::min (heldRuns + 1, 1 << 24);
        takenRuns = std::min (takenRuns + 1, 1 << 24);

        // A held string does not change note: the reading may only settle, within a quarter tone of where it was taken.
        if (rootLevel > 0.0)
        {
            // Just taken, the reading may still be rising to pitch (a string read before it settled): the note
            // follows it closely for a moment, and where it settles is the note taken.
            if (takenRuns * lookSeconds < settleSeconds)
            {
                rootHz = std::clamp (rootHz + 0.2 * (tone - rootHz), settleFromHz * (1.0 - 0.67 * sameNote), settleFromHz * (1.0 + 0.67 * sameNote));
                takenHz = rootHz;
            }
            else
                rootHz = std::clamp (rootHz + 0.02 * (tone - rootHz), takenHz * (1.0 - 0.5 * sameNote), takenHz * (1.0 + 0.5 * sameNote));
        }

        if (rootLevel > strikeJump * rootLevelWas && rootLevel > need && heldRuns * lookSeconds > strikeGap)
        {
            strike = true;
            heldRuns = 0;
            rootPeak = rootLevel;
        }

        rootPeak = std::max (rootPeak, rootLevel);
        rootLevelWas += (1.0 - std::exp (-lookSeconds / 0.020)) * (rootLevel - rootLevelWas);
        rootSlow += slowCoeff * (rootLevel - rootSlow);
        rootStopped = rootSlow > stoppedFall * rootLevel;
        goneRuns = rootLevel < goneUnder * need ? goneRuns + 1 : 0;

        if (goneRuns * lookSeconds > goneFor)
        {
            // A string that was stopped ends its chord. One that only died away, or was drowned, is remembered:
            // the chord it was the bass of may still be ringing, and notes picked out of it are not a new bass (Stay).
            diedHz = rootStopped ? 0.0 : rootHz;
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
    double lowestSwelling = 0.0;   // where the lowest swelling filter's tone reads
    bool lowerLoud = false, waitLonger = false;

    for (int k = 0; k < count; ++k)
    {
        const auto& b = bands[(size_t) k];

        if (k > 0)
        {
            const auto& u = bands[(size_t) (k - 1)];
            // ... or a note there already loud enough to be the bass and just struck, whose reading has not held still
            // long enough yet: on Tom's guitar a weak root's reading is shaken by its stronger fifth, which then took
            // the bass for a moment before the root did (his chord take of 26 Dec 2026).
            const bool unsettled = u.raw > need && ! u.between && u.sinceStruck * lookSeconds < struckWithin
                                   && u.tone >= settings.lowHz * (1.0 - 0.5 * sameNote);
            if (u.hz >= settings.lowHz * 0.97 && ((u.raw > 0.3 * need && u.raw > 1.25 * u.rawWas) || unsettled))
            {
                lowestSwelling = lowestSwelling > 0.0 ? std::min (lowestSwelling, u.tone) : u.tone;
                lowerLoud = lowerLoud || unsettled;
            }
        }

        // Only something at least a whole tone under this note is a lower note coming. The filters just under a note
        // swell with that very note as it rings up (their readings pulled towards their own middles, up to a semitone
        // and a bit under it), and waiting on them held every new single note back 25 to 40 ms (25 Dec 2026).
        lowerComing = lowestSwelling > 0.0 && lowestSwelling < b.tone * lowerApart;

        if (b.raw <= 0.0 || b.between || b.tone < settings.lowHz * (1.0 - 0.5 * sameNote) || b.quickRuns * lookSeconds < steadyFor)
            continue;

        if (b.tone > settings.highHz * (1.0 + 0.5 * sameNote))
            break;

        const double level = levelAt (b.tone, 0.02);
        if (level * tiltAt (b.tone) < need)
            continue;

        if (b.steadyRuns * lookSeconds < longSteady && levelAt (2.0 * b.tone, sameNote) < octaveLeast * level)
            continue;

        // Stay: the note the bass was on a moment ago, before something lower and short-lived took it (an open
        // string brushed on the way to the chord), gets the bass back when that dies, with no new strike asked for.
        const bool back = settings.stay && beforeHz > 0.0 && sinceBefore * lookSeconds < backWithin
                          && std::abs (b.tone - beforeHz) < sameNote * beforeHz;

        // A bass note starts where a string is struck: a note that has only been ringing on
        // underneath never takes the bass over when the one above or below it stops.
        if (! back && b.sinceStruck * lookSeconds > struckWithin)
            continue;

        waitForLower = lowerComing;
        waitLonger = lowerComing && lowerLoud;

        if (rootHz <= 0.0 || b.tone < rootHz * (1.0 - 1.3 * sameNote))
        {
            // A lower note taking the bass from one that is held is judged on the slower steadiness too: a ringing
            // low string shaken by the next strum must not snatch the bass back (27 Dec 2026). From nothing, the quick one.
            if (rootHz > 0.0 && b.steadyRuns * lookSeconds < steadyFor)
                continue;

            // Change (Tom, 26 Dec 2026): a lower string caught by accident on a strum of the chord in hand is weak against
            // the bass note still ringing; one picked on purpose is strong. So once the bass has settled on its note, and only
            // while that note is still sounding, a lower note takes the bass only if it is no more than 3 dB a step of Change
            // under the held note as it sounds now (Change 10: as loud; 7: 9 dB under; 5: 15 dB under). After a gap between
            // chords, or once the held note has faded that far, nothing is held back. (Only a strike the finder hears, a jump
            // of 1.8 times, restarts the held note's clock, and a strum over a ringing string rarely is one, so the test does
            // not ask for the held note to have been struck again.) The two levels as heard, without Tilt: Tilt is there to
            // let a weak root be the bass at all, and would make the caught string count 3 dB nearer. 0 = no test: the
            // finder of before.
            if (settings.change > 0.0 && rootHz > 0.0 && rootLevel > need && takenRuns * lookSeconds > settledAfter
                && level < rootLevel * dbToGain (-3.0 * (10.0 - std::min (10.0, settings.change))))
                continue;

            wantHz = b.tone;
            lower = true;
            break;
        }

        if (b.tone <= rootHz * (1.0 + 1.3 * sameNote))
            continue;

        // A higher note taking over a held one is still judged on the slower steadiness (30 ms): it keeps
        // a note picked over a ringing bass from taking it before it has settled.
        if (b.steadyRuns * lookSeconds < steadyFor)
            continue;

        // Stay: a new chord strummed over a low string that still rings takes the bass at once, with no wait
        // for that string to die Hold dB (Tom, 18 Dec 2026). It has to be a strum (other strings struck with it)
        // and the held string itself not struck again, or it is still the chord's low note.
        int with = 0;
        const bool sunk = (rootLevel * takeOver < rootPeak || rootLevel < need) && level * tiltAt (b.tone) > 2.0 * rootLevel * tiltAt (rootHz);
        const bool fresh = settings.stay && newChord (k, level, &with);
        const bool strumOver = fresh && with >= strumCompany && b.size > strumNew * b.slow && level > strumLeast * rootLevel && rootLevel < ownJump * rootSlow
                               && heldRuns * lookSeconds > strumAfter;

        if ((sunk && (! settings.stay || back || rootStopped || fresh)) || strumOver)
        {
            wantHz = b.tone;
            break;
        }
    }

    // Stay, with no note held: the last bass note died away under a chord that may still ring. A string picked
    // out of that chord, above where the bass was, is an arpeggio and not a new bass note.
    if (wantHz > 0.0 && rootHz <= 0.0 && settings.stay && diedHz > 0.0 && wantHz > diedHz * (1.0 + 1.3 * sameNote))
    {
        int k = 0;
        while (k + 1 < count && std::abs (bands[(size_t) k].tone - wantHz) > 1.0e-9)
            ++k;

        if (! (beforeHz > 0.0 && sinceBefore * lookSeconds < backWithin && std::abs (wantHz - beforeHz) < sameNote * beforeHz)
            && ! newChord (k, levelAt (wantHz, 0.02)))
            wantHz = 0.0;
    }

    sinceBefore = std::min (sinceBefore + 1, 1 << 24);

    if (wantHz > 0.0)
    {
        pendingRuns = pendingRuns > 0 && std::abs (wantHz - pendingHz) < sameNote * pendingHz ? pendingRuns + 1 : 1;
        pendingHz = wantHz;

        if (pendingRuns * lookSeconds >= (waitForLower ? (waitLonger ? confirmUnsettled : confirmWaiting) : (rootHz <= 0.0 ? confirmNew : (lower ? confirmLower : confirmHigher))))
        {
            beforeHz = lower && rootHz > 0.0 ? rootHz : 0.0;
            sinceBefore = 0;
            rootHz = takenHz = settleFromHz = wantHz;
            rootPeak = rootLevelWas = rootSlow = levelAt (rootHz, sameNote);
            diedHz = 0.0;
            rootStopped = false;
            pendingRuns = goneRuns = heldRuns = takenRuns = 0;
            strike = true;
        }
    }
    else
        pendingRuns = 0;
}

/** Is the note in band k (at this level) the start of something new: struck together with another note
    above it that is not one of its own harmonics (a strum), or struck with nothing else left ringing (a
    fresh start)? One string picked while the others ring on is neither. */
bool NoteFinder::newChord (int k, double level, int* with) const noexcept
{
    const double hz = bands[(size_t) k].tone;
    bool company = false, bed = false;

    // It was struck itself: a string that only rings on is shaken by its neighbours' picks, never doubled.
    if (bands[(size_t) k].size < ownJump * bands[(size_t) k].slow)
        return false;

    for (int j = 0; j < count; ++j)
    {
        const auto& o = bands[(size_t) j];
        if (o.raw <= 0.0 || o.between || std::abs (o.tone - hz) < 2.0 * sameNote * hz || o.steadyRuns * lookSeconds < steadyFor)
            continue;

        // One note is heard by two filters at most: the stronger speaks for it.
        if ((j > 0 && bands[(size_t) (j - 1)].raw > o.raw && std::abs (bands[(size_t) (j - 1)].tone - o.tone) < sameNote * o.tone)
            || (j + 1 < count && bands[(size_t) (j + 1)].raw >= o.raw && std::abs (bands[(size_t) (j + 1)].tone - o.tone) < sameNote * o.tone))
            continue;

        const bool jumped = o.size > companyJump * o.slow;

        if (o.tone < hz)
        {
            // A string just struck below it: that one is the low note of whatever this is, and it is asked on its own.
            if (jumped && o.raw > companyLeast * level)
                return false;

            bed = bed || o.raw > bedLeast * level;
            continue;
        }

        // The note's own harmonics are not other notes.
        const double ratio = o.tone / hz, whole = std::round (ratio);
        if (ratio > 1.5 && std::abs (ratio - whole) < 1.5 * sameNote * whole)
            continue;

        if (jumped)
        {
            if (o.raw > companyLeast * level)
            {
                company = true;
                if (with != nullptr)
                    ++*with;
            }
        }
        else
            bed = bed || o.raw > bedLeast * level;
    }

    return company || ! bed;
}

//==============================================================================
void HarmonicComb::prepare (double innerRate)
{
    rate = innerRate;
    gainUp = 1.0 - std::exp (-1.0 / (0.003 * rate));
    gainDown = 1.0 - std::exp (-1.0 / (0.050 * rate));
    narrowCoeff = 1.0 - std::exp (-(8.0 / rate) / narrowSeconds);
    heldCoeff = 1.0 - std::exp (-1.0 / (heldBackSeconds * rate));
    ownHolds = std::exp (-(8.0 / rate) / ownHoldSeconds);
    firstLagCoeff = 1.0 - std::exp (-(8.0 / rate) / 0.020);
    slowSizeCoeff = 1.0 - std::exp (-(8.0 / rate) / ringSlow);
    ringFall = std::pow (10.0, -ringFallDb / 20.0 * (8.0 / rate) / 0.5);
    ringGlide = 1.0 - std::exp (-(8.0 / rate) / 0.010);
    reset();
}

void HarmonicComb::reset() noexcept
{
    for (auto& t : teeth)
        t = Tooth();

    f0 = wantHz = gain = gainTo = own = t0Was = 0.0;
    ringing = false;
    ringLevel = 1.0;
    learn = 0;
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

        // And none of them, octaves included, may be stronger than the low string itself would make it (Clean).
        const double ownDb = k == 0 ? 0.0 : (k == 1 ? ownOctaveDb : ownThirdDb - ownFallDb * std::log2 (std::min (h, 8.0) / 3.0) - ownTopFallDb * std::log2 (std::max (h, 8.0) / 8.0));
        t.most = k == 0 || clean <= 0.0 ? 0.0 : dbToGain (ownDb - tighterDb + looserDb * (1.0 - clean));
        if (t.most <= 0.0)
            t.heldTo = 1.0;
        t.step = std::polar (1.0, 2.0 * pi * t.hz / rate);
    }
}

void HarmonicComb::aim (double noteHz, bool fresh, bool heardNow) noexcept
{
    if (noteHz <= 0.0)
    {
        if (ringing)
            keepRinging();
        else
            gainTo = 0.0;
        return;
    }

    if (ringing && (fresh || f0 <= 0.0 || std::abs (noteHz / f0 - 1.0) > 0.03))
        ringing = false;

    if (ringing)
    {
        gainTo = heardNow ? 1.0 : 0.0;
        keepRinging();
        return;
    }

    gainTo = heardNow ? 1.0 : 0.0;
    wantHz = noteHz;

    if (f0 <= 0.0 || std::abs (noteHz / f0 - 1.0) > 0.03)
    {
        f0 = noteHz;
        tune();
        width = wideHz;
        own = 0.0;
        learn = (int) (learnSeconds * rate / 8.0);
    }
    else if (fresh)
    {
        width = wideHz;
        learn = (int) (learnSeconds * rate / 8.0);
    }

    width += narrowCoeff * (narrowHz - width);

    // Each tooth leans to where its harmonic really is (a string's harmonics run a little
    // sharp, and the note is never known to the hertz), within a small pull-in range.
    double sum = 0.0, weight = 0.0;

    // What every harmonic is held against (Clean): the note's own first harmonic, which only the low string makes.
    // It is let down slowly, so the bass does not drop out when the low string is stopped a moment before the
    // rest of the chord, or dips for an instant: it fades as a held bass note would.
    // The first harmonic jumping is the low string struck again: its harmonics may grow with it.
    const double t0 = std::sqrt (std::norm (teeth[0].a2));
    if (t0Was > 0.0 && t0 > firstJump * t0Was)
        learn = std::max (learn, (int) (learnSeconds * rate / 8.0));
    t0Was += firstLagCoeff * (t0 - t0Was);

    own = std::max (std::sqrt (std::norm (teeth[0].a2)), own * ownHolds);
    const double first = own;

    for (int k = 0; k < most; ++k)
    {
        auto& t = teeth[(size_t) k];
        if (! t.on)
            continue;

        const double h = k + 1.0;
        const double amp = std::norm (t.a2);
        t.slowSize += slowSizeCoeff * (std::sqrt (amp) - t.slowSize);

        if (t.most > 0.0)
        {
            const double size = std::sqrt (amp);
            t.heldTo = size > t.most * first ? t.most * first / size : 1.0;
        }

        if (k > 0)
        {
            const double r = t0 > tiny ? std::sqrt (amp) / t0 : 0.0;
            t.ratio = learn > 0 || t.ratio <= 0.0 ? r : std::min (r, t.ratio * ratioRoom);
            t.cap = learn <= 0 && r > ratioHead * t.ratio ? std::max (ratioFloor, ratioHead * t.ratio / r) : 1.0;
        }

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

    if (learn > 0)
        --learn;

    if (weight > 0.0)
        f0 = std::clamp (f0 + 0.01 * (sum / weight - f0), wantHz * 0.975, wantHz * 1.025);
}

void HarmonicComb::ringOn() noexcept
{
    if (ringing || f0 <= 0.0)
        return;
    ringing = true;
    ringLevel = 1.0;
    for (auto& t : teeth)
        t.ringTo = std::max (t.slowSize, std::sqrt (std::norm (t.a2)));
}

void HarmonicComb::keepRinging() noexcept
{
    // Each tooth glides to its ring size (from where the stopped string left it) and the whole falls together.
    ringLevel *= ringFall;
    for (auto& t : teeth)
    {
        if (! t.on)
            continue;
        const double size = std::sqrt (std::norm (t.a2));
        const double want = t.ringTo * ringLevel;
        const double next = size + ringGlide * (want - size);
        t.a2 = size > tiny ? t.a2 * (next / size) : cd (next, 0.0);
        t.a1 = t.a2;
        t.was = t.a2;
    }
}

double HarmonicComb::run (double x) noexcept
{
    double y = 0.0;

    for (auto& t : teeth)
    {
        if (! t.on)
            continue;

        t.osc *= t.step;
        if (! ringing)
        {
            const cd u = x * std::conj (t.osc);
            t.a1 += t.coeff * (u - t.a1);
            t.a2 += t.coeff * (t.a1 - t.a2);
            t.turn += 0.02 * (t.a2 * std::conj (t.was) - t.turn);
            t.was = t.a2;
        }
        t.held += heldCoeff * (t.heldTo - t.held);
        y += 2.0 * t.share * t.held * t.cap * (t.a2 * t.osc).real();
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
    ringMostLooks = std::max (1, (int) (ringLongest * sampleRate / step / lookEvery));
    for (auto& c : combs)
        c.prepare (sampleRate / step);
    evUp   = 1.0 - std::exp (-1.0 / (0.030 * sampleRate / step));
    evDown = 1.0 - std::exp (-1.0 / (0.300 * sampleRate / step));
    reset();
}

void LowestNote::reset() noexcept
{
    finder.reset();
    for (auto& c : combs)
        c.reset();
    heard = 0;
    readyHz = 0.0;
    hist1.fill (0.0);
    hist2.fill (0.0);
    hist3.fill (0.0);
    box1 = box2 = box3 = before = now = 0.0;
    at = looks = 0;
    lastNote = 0.0;
    beganAt = -1;
    evEnv = 0.0;
}

void LowestNote::process (const float* in, float* out, int numSamples) noexcept
{
    beganAt = -1;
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
                const double note = finder.noteHz(), coming = finder.comingHz();
                if (note > 0.0 && (lastNote <= 0.0 || std::abs (note / lastNote - 1.0) > 0.03 || finder.struck()))
                    beganAt = i;
                lastNote = note;

                // Ring on: the held string stopped while the guitar plays on. Never past the guitar stopping, never longer than ringLongest.
                auto& h = combs[(size_t) heard];
                if (finder.stopping() && finder.playing() && ! h.isRinging())
                {
                    h.ringOn();
                    ringHz = note;
                    ringLooks = 0;
                }
                if (h.isRinging())
                {
                    ++ringLooks;
                    if (! finder.playing() || ringLooks > ringMostLooks
                        || (note > 0.0 && std::abs (note / ringHz - 1.0) > 0.03))
                    {
                        h.ringOff();
                        if (note <= 0.0 || std::abs (note / ringHz - 1.0) > 0.03)
                            h.aim (0.0, false);
                    }
                    // Still held and no longer falling: it was a dip, not a stop. The comb listens again.
                    else if (note > 0.0 && ! finder.stopping())
                        h.ringOff();
                }

                // The note the spare comb is ready on has been taken: it is heard now, and the other one fades out.
                if (note > 0.0 && readyHz > 0.0 && std::abs (note / readyHz - 1.0) < 0.03
                    && std::abs (note / std::max (combs[(size_t) heard].aimedHz(), 1.0) - 1.0) > 0.03)
                {
                    combs[(size_t) heard].aim (0.0, false);
                    heard = 1 - heard;
                    readyHz = 0.0;
                }

                combs[(size_t) heard].aim (note, finder.struck());

                // The spare rings up on what is coming, once whatever it played before has faded right out.
                auto& other = combs[(size_t) (1 - heard)];
                if (coming > 0.0 && (other.level() < 0.01 || std::abs (coming / std::max (readyHz, 1.0) - 1.0) < 0.03))
                {
                    other.aim (coming, std::abs (coming / std::max (readyHz, 1.0) - 1.0) > 0.03, false);
                    readyHz = coming;
                }
                else if (other.level() >= 0.01 || coming <= 0.0)
                {
                    other.aim (0.0, false);
                    if (coming <= 0.0)
                        readyHz = 0.0;
                }
            }

            before = now;
            now = combs[0].run (v) + combs[1].run (v);

            // Even: the note's power followed (30 ms up, 300 ms down) and the note pulled toward one level. A lift fades
            // out near the bass's gate so quiet stays quiet; a cut always applies. At 0 not one sample changes.
            if (even > 0.0)
            {
                const double p = now * now;
                evEnv += (p > evEnv ? evUp : evDown) * (p - evEnv);
                const double envDb = 10.0 * std::log10 (evEnv + 1.0e-30);
                double g = std::min (evenMostLiftDb, even * (evenTargetDb - envDb));
                if (g > 0.0)
                    g *= std::clamp ((envDb - (gateDb + evenEaseDb)) / evenEaseDb, 0.0, 1.0);
                now *= std::pow (10.0, g / 20.0);
            }
        }

        // And back up along a straight line; the bass machine's own filters do the rest.
        out[i] = (float) (before + (now - before) * ((double) (at + 1) * perStep));
    }
}

} // namespace gigrig::fx::chordbass
