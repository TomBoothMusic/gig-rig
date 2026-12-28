#include "BusComp.h"
#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    // The circuit's parts (a published drawing of the desk's centre-section compressor).
    constexpr double timingFarads = 0.47e-6;
    constexpr double alwaysOhms = 3.3e6;                    // from the timing capacitor to ground, whatever Release says
    constexpr double attackOhms[6] { 820.0, 2700.0, 8200.0, 27000.0, 82000.0, 270000.0 };
    constexpr double releaseOhms[4] { 180000.0, 270000.0, 560000.0, 1200000.0 };        // 0.1, 0.3, 0.6, 1.2 s
    // Auto: two capacitors in a row, each with a resistor across it. The small one takes nearly all of a short
    // peak and lets it go in 43 ms; the big one fills only under a long squeeze and takes 5 s to let go. (The
    // drawing shows the two resistors the other way round, which would make Auto all but a fixed 0.4 s release.
    // The maker's own words for Auto, "the release depends on how long the peak lasted", and a maker of a copy,
    // "a little comes back quickly, the rest slowly", fit only this way round. docs/effects.md says so.)
    constexpr double autoFastFarads = 0.47e-6, autoFastOhms = 91000.0;
    constexpr double autoSlowFarads = 6.8e-6,  autoSlowOhms = 750000.0;

    // The later module's releases, worked out between the desk unit's own: 0.2, 0.4, 0.8, 1.6 s.
    constexpr double moduleReleaseSeconds[4] { 0.102, 0.153, 0.290, 0.533 };

    /** What the ratio switch does in the circuit: where the detector starts (against 4 to 1, as a level) and how
        steeply the reduction then grows ('steep' = dB of reduction for each time the detector's level doubles
        its start, so the ratio at the threshold is 1 + steep * ln(10) / 20). The switch's three places (2, 4, 10)
        are from its resistors; 1.5, 3 and 5 lie between them. In the order of the "ratio" choices. */
    struct RatioPlace { double start, steep; };
    constexpr RatioPlace ratioPlaces[6]
    {
        { 0.4615, 7.6 },        // 2
        { 1.0,    26.1 },       // 4
        { 1.5,    116.0 },      // 10
        { 0.335,  3.69 },       // 1.5
        { 0.7256, 16.3 },       // 3
        { 1.104,  38.9 },       // 5
    };

    constexpr double dbPerNeper = 0.11512925464970228;      // ln(10) / 20
    constexpr double vcaSecond = 0.0028;                     // the VCA's second harmonic: about 75 dB under a mix at -18 dB

    // Auto make-up: what the loud parts of the mix have lost on average, given back.
    constexpr double autoSlowSeconds = 4.0;                  // of loud mix: how long its average looks back once it has settled
    constexpr double autoQuickSeconds = 0.1;                 // ...and at switch-on, or after a turn of a knob, so most of it is back within a second
    constexpr double autoLoud = 0.25;                        // "loud" = within 12 dB of where the detector starts, or over it
    constexpr double autoEnvSeconds = 0.05;                  // how long a peak counts as the mix's level
    constexpr double autoOffSeconds = 0.03;                  // switched off, it goes without a click
}

BusComp::BusComp()
{
    // -40 to +2 dB here is -22 to +20 on the original's knob (its 0 is 18 dB under full level).
    pThreshold = addParam ("threshold", "Thresh", "dB", -40.0f, 2.0f, -14.0f);
    pRatio     = addChoice ("ratio", "Ratio", { "2", "4", "10", "1.5", "3", "5" }, 1);
    pAttack    = addChoice ("attack", "Attack", { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 4);
    pRelease   = addChoice ("release", "Release", { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "Auto", "0.2 s", "0.4 s", "0.8 s", "1.6 s" }, 4);
    pMakeup    = addParam ("makeup", "Makeup", "dB", 0.0f, 20.0f, 0.0f);
    // Same knob as every compressor's SC HPF, and like them it starts at Off (Tom, 5 Dec 2026: it
    // used to start at 60 Hz, and he does not want a filter he did not set). It still cuts at
    // 6 dB per octave, as it always has.
    pListenCut = addListenCut();
    pMix       = addParam ("mix", "Mix", "%", 0.0f, 100.0f, 100.0f);
    // Ours, under the face, and off to start (Tom, 28 Dec 2026). Added after every older setting.
    pAutoMakeup = addToggle ("automakeup", "Auto Make Up", false);
}

void BusComp::onPrepare (double, int)   { onReset(); }

void BusComp::onReset() noexcept
{
    listen.clear();
    g1 = g2 = 0.0;
    dc = {};
    autoDb = autoEnv = 0.0;
    autoLoudCount = 0.0;
    setMeter (0.0f);
}

void BusComp::processChunk (float* const* ch, int numCh, int n) noexcept
{
    const double rate = sampleRate();
    const double dt = 1.0 / rate;
    const auto place = ratioPlaces[std::clamp ((int) std::lround (value (pRatio)), 0, 5)];
    const double steep = place.steep / place.start;                     // dB of reduction for each 'threshold' of level over the start
    const int releaseChoice = std::clamp ((int) std::lround (value (pRelease)), 0, 8);
    const bool autoRelease = releaseChoice == 4;

    // The attack resistor fills the timing capacitor (in Auto, the two in a row).
    const double autoFarads = autoFastFarads * autoSlowFarads / (autoFastFarads + autoSlowFarads);
    const double fill = dt / (attackOhms[std::clamp ((int) std::lround (value (pAttack)), 0, 5)] * (autoRelease ? autoFarads : timingFarads));
    const double toFast = autoFarads / autoFastFarads, toSlow = autoFarads / autoSlowFarads;       // how a charge is shared by the two

    // What empties it again.
    double leak = 0.0;
    if (! autoRelease)
        leak = releaseChoice < 4 ? dt / (timingFarads * releaseOhms[releaseChoice] * alwaysOhms / (releaseOhms[releaseChoice] + alwaysOhms))
                                 : dt / moduleReleaseSeconds[releaseChoice - 5];
    const double leakFast = dt / (autoFastFarads * autoFastOhms), leakSlow = dt / (autoSlowFarads * autoSlowOhms);
    const double alwaysFast = dt / (autoFastFarads * alwaysOhms), alwaysSlow = dt / (autoSlowFarads * alwaysOhms);

    const double perThreshold = 1.0 / std::pow (10.0, value (pThreshold) * 0.05);
    const double makeup = dbToGain (value (pMakeup));

    // Auto make-up. A knob that changes what the unit does starts its average afresh, so the level is back
    // about a second after the hand comes off, not four.
    const bool autoOn = value (pAutoMakeup) >= 0.5f;
    const double settings = value (pThreshold) + 100.0 * (value (pRatio) + 10.0 * (value (pAttack) + 10.0 * value (pRelease)));
    if (settings != autoSettings)
    {
        autoSettings = settings;
        autoLoudCount = 0.0;
    }
    const double autoC = std::max (dt / autoSlowSeconds, 1.0 / (autoLoudCount + autoQuickSeconds * rate));
    const double autoEnvFall = 1.0 - dt / autoEnvSeconds;
    const double autoGate = autoLoud * place.start;
    const double autoOffC = dt / autoOffSeconds;
    int loudNow = 0;
    const double wet = value (pMix) * 0.01;
    const double dcC = 1.0 - std::exp (-1.0 / (0.03 * rate));
    const double sides = numCh > 0 ? 1.0 / (double) numCh : 1.0;
    double deepest = 0.0;

    if (anyChanged())
    {
        const bool was = listenOff;
        listenOff = ListenCut::isOff (value (pListenCut));
        if (! listenOff)        listen.highPass (rate, value (pListenCut));
        if (was != listenOff)   listen.clear();
    }

    for (int i = 0; i < n; ++i)
    {
        // What it listens to: both sides added, with the deep bass taken out if HPF is set...
        double heard = 0.0;
        for (int c = 0; c < numCh; ++c)
            heard += ch[c][i];
        heard *= sides;
        if (! listenOff)
            heard = listen.run ((float) heard, 0);

        // ...turned down as the mix is being turned down (its own VCA follows the others), and rectified.
        const double gr = g1 + g2;
        const double gain = gr > 0.0 ? std::exp (-gr * dbPerNeper) : 1.0;
        const double level = std::abs (heard) * perThreshold * gain;

        if (level > place.start)
        {
            // Over the start: the detector's output is ahead of the capacitor, and fills it through the attack
            // resistor. Worked out with the loop closed (the more it fills, the less the detector hears), so it
            // can never overshoot, however fast the attack.
            const double target = steep * (level - place.start);
            if (target > gr)
            {
                const double charge = fill * (target - gr) / (1.0 + fill * (1.0 + steep * level * dbPerNeper));
                if (autoRelease)    { g1 += charge * toFast; g2 += charge * toSlow; }
                else                g1 += charge;
            }
        }

        if (autoRelease)
        {
            const double all = g1 + g2;
            g1 -= g1 * leakFast + all * alwaysFast;
            g2 -= g2 * leakSlow + all * alwaysSlow;
            if (g1 < 1.0e-9) g1 = 0.0;
            if (g2 < 1.0e-9) g2 = 0.0;
        }
        else
        {
            g1 -= g1 * leak;
            if (g1 < 1.0e-9) g1 = 0.0;
            g2 = 0.0;
        }

        const double now = g1 + g2;
        deepest = std::max (deepest, now);

        // Auto make-up: the average of the reduction over the loud parts of the mix, given back. It stands still
        // through a quiet passage or a silence, so nothing creeps up between songs.
        if (autoOn)
        {
            autoEnv = std::max (std::abs (heard) * perThreshold, autoEnv * autoEnvFall);
            if (autoEnv > autoGate)
            {
                autoDb += autoC * (now - autoDb);
                ++loudNow;
            }
        }
        else if (autoDb != 0.0)
        {
            autoDb -= autoDb * autoOffC;
            if (autoDb < 1.0e-6) autoDb = 0.0;
        }

        const double net = now - autoDb;                     // with Auto make-up off, autoDb is exactly 0 and this is 'now'
        const double g = (net != 0.0 ? std::exp (-net * dbPerNeper) : 1.0) * makeup;

        for (int c = 0; c < numCh; ++c)
        {
            const double dry = ch[c][i];
            const double y = dry * g;
            const double d = vcaSecond * y * y;
            dc[(size_t) c] += dcC * (d - dc[(size_t) c]);
            ch[c][i] = (float) ((y + d - dc[(size_t) c]) * wet + dry * (1.0 - wet));
        }
    }

    autoLoudCount += loudNow;
    setMeter ((float) -deepest);
}

//==============================================================================
void busCompChecks (const Check& check)
{
    using namespace test;
    constexpr double rate = 96000.0;
    const size_t from = (size_t) (0.6 * rate);

    auto fx = makeEffect ("buscomp");
    fx->prepare (rate, 64);
    const auto set = [&] (const char* id, float v) { fx->setParam (id, v); };

    // Choices by their numbers, as saved mixes hold them. They are only ever added at the end.
    constexpr float ratio2 = 0.0f, ratio4 = 1.0f, ratio10 = 2.0f, ratio3 = 4.0f;
    constexpr float attackFast = 0.0f, attack1ms = 2.0f, attack30ms = 5.0f;
    constexpr float release01 = 0.0f, release12 = 3.0f, releaseAuto = 4.0f, release04 = 6.0f;

    const auto changeDb = [&] (double hz, double inDb)
    {
        fx->reset();
        const auto x = sine (hz, 1.0, std::pow (10.0, inDb / 20.0), rate);
        return 20.0 * std::log10 (std::max (rms (run (*fx, x), from), 1.0e-12) / rms (x, from));
    };

    const double quiet = changeDb (1000.0, -40.0);
    check (std::abs (quiet) < 0.05 && fx->meterValue() > -0.05f, "buscomp: a quiet mix passes untouched (" + num (quiet, 2) + " dB)");

    // As it starts (4 to 1, 10 ms, Auto), threshold -14: a mix at -2 dB is 12 dB over, and about 9 dB comes off.
    const double loud = changeDb (1000.0, -2.0);
    check (loud < -7.0 && loud > -10.0 && fx->meterValue() < -7.0f, "buscomp: at ratio 4, a mix 12 dB over the threshold is turned down by about 9 dB (" + num (loud, 1) + " dB)");

    // The ratio on the knob is the ratio at the threshold, and it grows the harder the unit works (the detector
    // hears the mix after the reduction). Read with the fastest attack and the slowest release, so the detector
    // sits on the peaks: 1 and 3 dB over the threshold, then 12 and 14 dB over.
    set ("attack", attackFast);
    set ("release", release12);
    set ("threshold", -20.0f);
    const auto ratioAt = [&] (double overDb) { return 2.0 / (2.0 + changeDb (1000.0, -20.0 + overDb + 2.0) - changeDb (1000.0, -20.0 + overDb)); };
    const double gentle = ratioAt (0.5), firm = ratioAt (12.0);
    check (gentle > 3.3 && gentle < 4.6 && firm > gentle + 0.6,
           "buscomp: 4 to 1 is the ratio at the threshold (" + num (gentle, 2) + " to 1 just over it) and it grows as the unit works harder (" + num (firm, 2) + " to 1 from 12 dB over), as the original's does");

    // The ratio switch moves the threshold too: 2 starts 6.7 dB lower than 4, and 10 starts 3.5 dB higher. Each
    // place is about its own ratio just over its own threshold.
    const auto touched = [&] (double inDb) { changeDb (1000.0, inDb); return fx->meterValue() < -0.03f; };
    const bool four = ! touched (-20.3) && touched (-19.5);
    set ("ratio", ratio2);
    const bool two = ! touched (-27.2) && touched (-26.2);
    const double at2 = ratioAt (-6.7 + 0.5);
    set ("ratio", ratio10);
    const bool ten = ! touched (-17.0) && touched (-16.0);
    const double at10 = ratioAt (3.5 + 0.5);
    set ("ratio", ratio3);
    const bool three = ! touched (-23.3) && touched (-22.3);
    const double at3 = ratioAt (-2.8 + 0.5);
    set ("ratio", ratio4);
    const double middle = changeDb (1000.0, -8.0);
    check (four && two && ten && three && at2 > 1.6 && at2 < 2.4 && at3 > 2.5 && at3 < 3.6 && at10 > 8.0 && at10 < 20.0,
           "buscomp: the ratio switch moves the threshold as the original's does (2 starts 6.7 dB lower than 4, 10 starts 3.5 dB higher, 3 lies between), and just over its own threshold each place is its ratio: "
               + num (at2, 2) + " at 2, " + num (at3, 2) + " at 3, " + num (at10) + " at 10");

    // Attack and release pull against each other on one capacitor: a slow attack with a quick release lets a
    // mix through nearly untouched, where a quick attack with a slow release holds it down.
    set ("attack", attack30ms);
    set ("release", release01);
    const double loose = changeDb (1000.0, -8.0);
    check (loose > middle + 3.0, "buscomp: with the slowest attack and the quickest release the same mix comes down only " + num (-loose) + " dB (" + num (-middle)
                                     + " dB with the quickest attack and the slowest release): one capacitor, filled and emptied");

    // The times. How far down the mix is held, read from a quiet note that follows a loud one.
    const auto heldAfter = [&] (double loudSeconds, double seconds)
    {
        fx->reset();
        auto x = sine (1000.0, loudSeconds + seconds + 0.1, std::pow (10.0, -8.0 / 20.0), rate);
        const size_t stop = (size_t) (loudSeconds * rate);
        for (size_t i = stop; i < x.size(); ++i)
            x[i] *= 0.003f;
        const auto y = run (*fx, x);
        const size_t at = stop + (size_t) (seconds * rate), half = (size_t) (0.002 * rate);
        double in = 0.0, out = 0.0;
        for (size_t i = at - half; i < at + half; ++i)
        {
            in += (double) x[i] * x[i];
            out += (double) y[i] * y[i];
        }
        return -10.0 * std::log10 (std::max (out, 1.0e-30) / in);
    };

    set ("attack", attackFast);
    const double r01 = heldAfter (0.5, 0.0802) / heldAfter (0.5, 0.003);
    set ("release", release12);
    const double r12 = heldAfter (0.5, 0.414) / heldAfter (0.5, 0.003);
    set ("release", release04);
    const double r04 = heldAfter (0.5, 0.153) / heldAfter (0.5, 0.003);
    check (std::abs (r01 - 0.368) < 0.04 && std::abs (r12 - 0.368) < 0.04 && std::abs (r04 - 0.368) < 0.04,
           "buscomp: the releases are the circuit's: at 0.1 s the reduction is down to " + num (100.0 * r01, 0) + "% after 80 ms, at 1.2 s to " + num (100.0 * r12, 0)
               + "% after 414 ms, and at the later module's 0.4 s to " + num (100.0 * r04, 0) + "% after 153 ms (37% by the sums)");

    // The attack times on the knob are what the loop makes of the resistors at 4 to 1.
    const auto reachedAt = [&] (double seconds)
    {
        fx->reset();
        auto x = sine (5000.0, 0.6, std::pow (10.0, -8.0 / 20.0), rate);
        const size_t start = (size_t) (0.1 * rate);
        for (size_t i = 0; i < start; ++i)
            x[i] = 0.0f;
        const auto y = run (*fx, x);
        const auto down = [&] (size_t at, size_t half)
        {
            double in = 0.0, out = 0.0;
            for (size_t i = at - half; i < at + half; ++i)
            {
                in += (double) x[i] * x[i];
                out += (double) y[i] * y[i];
            }
            return -10.0 * std::log10 (std::max (out, 1.0e-30) / in);
        };
        return down (start + (size_t) (seconds * rate), (size_t) (0.0002 * rate)) / down (x.size() - (size_t) (0.02 * rate), (size_t) (0.01 * rate));
    };
    set ("release", release12);
    set ("attack", attack1ms);
    const double a1 = reachedAt (0.001);
    set ("attack", attack30ms);
    const double a30 = reachedAt (0.030);
    check (a1 > 0.4 && a1 < 0.85 && a30 > 0.4 && a30 < 0.85,
           "buscomp: the attack times are the knob's at 4 to 1: 1 ms after a loud mix starts the 1 ms attack is " + num (100.0 * a1, 0) + "% of the way down, and 30 ms after it the 30 ms attack is "
               + num (100.0 * a30, 0) + "% of the way");

    // Auto: a short peak is let go quickly, what a long squeeze has built up is let go slowly.
    set ("attack", attackFast);
    set ("release", releaseAuto);
    const double peakLeft = heldAfter (0.02, 0.2) / heldAfter (0.02, 0.003);
    const double squeezeLeft = heldAfter (6.0, 0.2) / heldAfter (6.0, 0.003);
    const double squeezeLater = heldAfter (6.0, 2.0) / heldAfter (6.0, 0.003);
    check (peakLeft < 0.25 && squeezeLeft > 0.6 && squeezeLater > 0.35 && squeezeLater < squeezeLeft,
           "buscomp: Auto lets a short peak go quickly and a long squeeze slowly: 0.2 s after a 20 ms peak " + num (100.0 * peakLeft, 0) + "% of the reduction is left, 0.2 s after six seconds of loud mix "
               + num (100.0 * squeezeLeft, 0) + "%, and 2 s after it " + num (100.0 * squeezeLater, 0) + "%");

    // One compressor for the whole mix: it hears both sides added, and turns both down alike.
    {
        set ("attack", attackFast);
        set ("release", release12);
        fx->reset();
        auto left = sine (300.0, 1.0, 0.8, rate);
        auto right = sine (2000.0, 1.0, 0.02, rate);
        const double before = rms (right, from);
        for (size_t i = 0; i + 64 <= left.size(); i += 64)
        {
            float* both[2] { left.data() + i, right.data() + i };
            fx->process (both, 2, 64);
        }
        const double quietSide = 20.0 * std::log10 (rms (right, from) / before);
        check (quietSide < -3.0, "buscomp: both sides are turned down together (a loud left side takes the quiet right side down " + num (-quietSide) + " dB)");
    }

    // The low cut on what it listens to: a deep bass note at the same level moves it far less.
    set ("threshold", -14.0f);
    set ("attack", 4.0f);
    set ("release", releaseAuto);
    set ("listencut", 200.0f);
    const double bass = changeDb (45.0, -2.0);
    check (bass > loud + 4.0, "buscomp: with the bass ignored below 200 Hz, a 45 Hz note at the same level is turned down far less (" + num (bass, 1) + " dB), so a kick does not make the mix duck");
    set ("listencut", ListenCut::offHz);

    // The VCA's trace of second harmonic: about 75 dB under a mix at -18 dB, as the original's.
    set ("threshold", 2.0f);
    fx->reset();
    const auto y = run (*fx, sine (1000.0, 1.0, 0.126, rate));
    const double second = 20.0 * std::log10 (strength (y, from, 2000.0, rate) / strength (y, from, 1000.0, rate));
    check (second < -70.0 && second > -80.0, "buscomp: its VCA leaves the original's trace of second harmonic (" + num (second) + " dB under a mix at -18 dB)");
    set ("threshold", -14.0f);

    set ("mix", 0.0f);
    const double dry = changeDb (1000.0, -2.0);
    check (std::abs (dry) < 0.05, "buscomp: with Mix at 0 the mix passes untouched (" + num (dry, 2) + " dB)");
    set ("mix", 100.0f);

    // Auto make-up (Tom, 28 Dec 2026): what the loud parts of the mix lose is given back, whatever level the mix
    // runs at; it stands still through a quiet passage; under the threshold, and switched off again, it is not there.
    {
        set ("attack", 4.0f);
        set ("release", release01);
        const auto longChange = [&] (double inDb, double seconds)
        {
            fx->reset();
            const auto x = sine (1000.0, seconds, std::pow (10.0, inDb / 20.0), rate);
            const size_t late = x.size() - (size_t) (0.5 * rate);
            return 20.0 * std::log10 (std::max (rms (run (*fx, x), late), 1.0e-12) / rms (x, late));
        };
        const double without = longChange (-2.0, 6.0);
        set ("automakeup", 1.0f);
        const double with = longChange (-2.0, 6.0), soon = longChange (-2.0, 1.5);
        set ("threshold", -26.0f);
        const double lower = longChange (-14.0, 6.0);
        set ("threshold", -14.0f);
        check (without < -7.0 && std::abs (with) < 0.6 && std::abs (soon) < 1.5 && std::abs (lower - with) < 0.05,
               "buscomp: Auto make-up gives back what the mix loses: a mix turned down " + num (-without) + " dB comes out " + num (with, 2) + " dB from where it went in ("
                   + num (soon, 2) + " dB a second after it starts), and the same mix 12 dB quieter under a threshold 12 dB lower comes out the same (" + num (lower, 2) + " dB)");

        // A loud passage, then a quiet one far under the threshold: what it gives back stands still.
        fx->reset();
        auto x = sine (1000.0, 10.0, std::pow (10.0, -2.0 / 20.0), rate);
        const size_t quietFrom = (size_t) (3.0 * rate);
        for (size_t i = quietFrom; i < x.size(); ++i)
            x[i] *= 0.01f;
        const auto y = run (*fx, x);
        const auto gainAt = [&] (double seconds)
        {
            const size_t at = (size_t) (seconds * rate), half = (size_t) (0.05 * rate);
            double in = 0.0, out = 0.0;
            for (size_t i = at - half; i < at + half; ++i)
            {
                in += (double) x[i] * x[i];
                out += (double) y[i] * y[i];
            }
            return 10.0 * std::log10 (std::max (out, 1.0e-30) / in);
        };
        const double early = gainAt (4.5), late = gainAt (9.5);
        check (early > -without - 1.5 && early < -without + 0.5 && std::abs (late - early) < 0.02,
               "buscomp: Auto make-up stands still through a quiet passage: a second and a half into it the mix is " + num (early, 2) + " dB up, and five seconds later " + num (late, 2) + " dB");

        // Under the threshold there is nothing to give back: the same samples as with the switch off.
        const auto under = sine (700.0, 1.0, 0.02, rate);
        fx->reset();
        const auto on = run (*fx, under);
        set ("automakeup", 0.0f);
        fx->reset();
        const auto off = run (*fx, under);
        bool same = on.size() == off.size();
        for (size_t i = 0; same && i < on.size(); ++i)
            same = on[i] == off[i];
        check (same, "buscomp: with nothing over the threshold, Auto make-up on is Auto make-up off, sample for sample");

        // Switched off again in the middle of a loud mix, it leaves, and the unit is one that never had it on.
        auto twin = makeEffect ("buscomp");
        twin->prepare (rate, 64);
        twin->setParam ("attack", 4.0f);
        twin->setParam ("release", release01);
        const auto loudMix = sine (1000.0, 6.0, std::pow (10.0, -2.0 / 20.0), rate);
        const auto plain = run (*twin, loudMix);
        fx->reset();
        set ("automakeup", 1.0f);
        const size_t offAt = (size_t) (2.0 * rate);
        auto first = std::vector<float> (loudMix.begin(), loudMix.begin() + (long) offAt);
        auto rest = std::vector<float> (loudMix.begin() + (long) offAt, loudMix.end());
        run (*fx, first);
        set ("automakeup", 0.0f);
        const auto restOut = run (*fx, rest);
        float jump = 0.0f, before = 0.0f;
        for (size_t i = 0; i < (size_t) (0.2 * rate); ++i)
            if (std::abs (rest[i]) > 0.3f)
            {
                const float gainNow = restOut[i] / rest[i];
                if (before != 0.0f)
                    jump = std::max (jump, std::abs (gainNow - before));
                before = gainNow;
            }
        bool gone = true;
        for (size_t i = restOut.size() - (size_t) (0.5 * rate); i < restOut.size(); ++i)
            gone = gone && restOut[i] == plain[offAt + i];
        check (gone && jump < 0.03f, "buscomp: Auto make-up switched off in the middle of a loud mix leaves without a click, and the unit is then one that never had it on, sample for sample");
    }
}

} // namespace gigrig::fx
