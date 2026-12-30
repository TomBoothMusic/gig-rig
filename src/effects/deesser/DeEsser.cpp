#include "DeEsser.h"
#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace gigrig::fx
{

namespace
{
    std::string sayHz (float hz)
    {
        char text[24];
        if (hz >= 1000.0f)  std::snprintf (text, sizeof (text), hz >= 9950.0f ? "%.0f kHz" : "%.1f kHz", (double) hz / 1000.0);
        else                std::snprintf (text, sizeof (text), "%.0f Hz", (double) hz);
        return text;
    }

    std::string sayRange (float db)
    {
        char text[24];
        std::snprintf (text, sizeof (text), "%.1f dB", (double) db);
        return text;
    }
}

DeEsser::DeEsser()
{
    {
        ParamInfo p;
        p.id = "frequency"; p.label = "Frequency"; p.unit = "Hz";
        p.min = 800.0f; p.max = 8000.0f; p.def = 2500.0f;      // the manual: twelve o'clock, 2.5 kHz, for an ordinary voice
        p.say = sayHz;
        pFrequency = addParam (std::move (p));
    }
    {
        ParamInfo p;
        p.id = "range"; p.label = "Range"; p.unit = "dB";
        p.min = 0.0f; p.max = 20.0f; p.def = 5.0f;              // in the panel's NORM region
        p.say = sayRange;
        pRange = addParam (std::move (p));
    }
    pMode = addChoice ("mode", "Mode", { "Normal", "HF Only" }, 0);
}

void DeEsser::onPrepare (double, int)
{
    splitHz = -1.0;
    onReset();
}

void DeEsser::onReset() noexcept
{
    split.clear();
    wholePower = highPower = 0.0;
    setMeter (0.0f);
}

void DeEsser::setSplit (double hz) noexcept
{
    if (std::abs (hz - splitHz) < 0.01)
        return;

    // Only the coefficients change: the filter's memory is kept, so a sweep of Frequency glides (Effect: in steps of 16).
    Biquad b;
    b.lowPass (sampleRate(), std::clamp (hz, 20.0, sampleRate() * 0.45), 0.7071);
    split.b0 = b.b0; split.b1 = b.b1; split.b2 = b.b2; split.a1 = b.a1; split.a2 = b.a2;
    splitHz = hz;
}

void DeEsser::processChunk (float* const* ch, int numCh, int n) noexcept
{
    setSplit (value (pFrequency));

    const double range = std::max (0.0, (double) value (pRange));
    const bool highsOnly = value (pMode) >= 0.5f;
    const double c = 1.0 - std::exp (-1.0 / (detectorMs * 0.001 * sampleRate()));
    const double floorPower = std::pow (10.0, floorDbfs / 10.0);
    const int ears = listened (numCh);        // a carried side signal is not listened to (Effect.h, SideRule)
    double most = 0.0;

    for (int i = 0; i < n; ++i)
    {
        // The split: the low-pass of each channel, and the highs as the sound less it ("phase coherent").
        double low[maxChannels] {};
        double whole2 = 0.0, high2 = 0.0;
        for (int k = 0; k < numCh && k < maxChannels; ++k)
        {
            const double x = ch[k][i];
            low[k] = split.run ((float) x, k);
            if (k < ears)
            {
                const double h = x - low[k];
                whole2 += x * x;
                high2 += h * h;
            }
        }

        // The two RMS detectors, one time for both, up and down alike.
        wholePower += c * (whole2 / std::max (1, ears) - wholePower);
        highPower += c * (high2 / std::max (1, ears) - highPower);

        double down = 0.0;
        if (range > 0.0 && wholePower > floorPower * 0.25 && highPower > 0.0)
        {
            // How loud the highs are against the whole voice, in dB, plus the offset Range sets: never below 0, never past Range.
            const double highsDb = 10.0 * std::log10 (highPower / wholePower);
            down = std::clamp (highsDb + range, 0.0, range);

            // Under the floor it eases out over 6 dB, so hiss between phrases is never de-essed.
            const double over = 10.0 * std::log10 (wholePower / floorPower);
            if (over < 0.0)
                down *= std::clamp (1.0 + over / floorEaseDb, 0.0, 1.0);
        }

        most = std::max (most, down);
        if (down <= 0.0)
            continue;          // untouched: the very samples that came in

        const double g = std::pow (10.0, -down * 0.05);
        for (int k = 0; k < numCh && k < maxChannels; ++k)
            ch[k][i] = highsOnly ? (float) (low[k] + g * ((double) ch[k][i] - low[k])) : (float) (g * ch[k][i]);
    }

    setMeter ((float) -most);
}

//==============================================================================
void deEsserChecks (const Check& check)
{
    using namespace test;
    constexpr double rate = 96000.0;
    constexpr int block = 64;

    // A made-up voice: a 200 Hz note with its harmonics falling away (the lows of a sung vowel), and a made-up s: a
    // steady 6.5 kHz hiss-like tone. Real takes are never committed (CLAUDE.md); these are the checks' own.
    const auto voice = [&] (double seconds, double db)
    {
        const double a = std::pow (10.0, db / 20.0);
        auto x = sine (200.0, seconds, a, rate);
        const auto h2 = sine (400.0, seconds, a * 0.5, rate), h3 = sine (600.0, seconds, a * 0.3, rate), h5 = sine (1000.0, seconds, a * 0.12, rate);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += h2[i] + h3[i] + h5[i];
        return x;
    };
    const auto add = [] (std::vector<float> a, const std::vector<float>& b) { for (size_t i = 0; i < a.size() && i < b.size(); ++i) a[i] += b[i]; return a; };
    const auto ess = [&] (double hz, double seconds, double db) { return sine (hz, seconds, std::pow (10.0, db / 20.0), rate); };
    const auto changeDb = [&] (Effect& fx, const std::vector<float>& x)
    {
        fx.reset();
        const size_t from = x.size() / 2;
        return 20.0 * std::log10 (std::max (rms (run (fx, x, block), from), 1.0e-12) / std::max (rms (x, from), 1.0e-12));
    };

    auto fx = makeEffect ("deesser");
    fx->prepare (rate, block);

    // Range 0 is a wire, both ways, to the last sample.
    {
        const auto x = add (voice (0.5, -12.0), ess (6500.0, 0.5, -10.0));
        bool same = true;
        for (float mode : { 0.0f, 1.0f })
        {
            fx->setParam ("mode", mode);
            fx->setParam ("range", 0.0f);
            fx->reset();
            const auto y = run (*fx, x, block);
            for (size_t i = (size_t) (0.2 * rate); i < x.size(); ++i)
                same = same && y[i] == x[i];
        }
        check (same, "deesser: Range at 0 passes the sound untouched, sample for sample, in Normal and in HF Only");
        fx->setParam ("mode", 0.0f);
        fx->setParam ("range", 5.0f);
    }

    // A sung vowel on its own is left alone; an s over it is turned down by Range, and the meter says so.
    const double vowel = changeDb (*fx, voice (0.5, -12.0));
    const double sibilant = changeDb (*fx, add (voice (0.5, -12.0), ess (6500.0, 0.5, -4.0)));
    const float lamp = fx->meterValue();
    check (std::abs (vowel) < 0.05 && std::abs (sibilant + 5.0) < 0.3 && std::abs (lamp + 5.0f) < 0.3f,
           "deesser: at Range 5 a sung vowel passes untouched (" + num (vowel, 2) + " dB) and an s over it is turned down 5 dB (" + num (sibilant, 2)
           + " dB, the lamps reading " + num (-lamp, 1) + ")");

    // No threshold: the same voice and s, whispered or belted, is de-essed the same.
    const double quiet = changeDb (*fx, add (voice (0.5, -44.0), ess (6500.0, 0.5, -36.0)));
    const double loud = changeDb (*fx, add (voice (0.5, -20.0), ess (6500.0, 0.5, -12.0)));
    fx->setParam ("range", 15.0f);
    const double quiet15 = changeDb (*fx, add (voice (0.5, -44.0), ess (6500.0, 0.5, -36.0)));
    const double loud15 = changeDb (*fx, add (voice (0.5, -20.0), ess (6500.0, 0.5, -12.0)));
    fx->setParam ("range", 5.0f);
    check (std::abs (quiet - loud) < 0.3 && std::abs (quiet15 - loud15) < 0.3 && loud15 < -5.0,
           "deesser: a voice 24 dB quieter is de-essed the same (" + num (quiet, 2) + " against " + num (loud, 2) + " dB at Range 5, " + num (quiet15, 2) + " against "
           + num (loud15, 2) + " dB at Range 15): it compares the highs with the voice, not with a level");

    // Hiss under the floor (-40 dBu) is never de-essed.
    const double hiss = changeDb (*fx, ess (6500.0, 0.5, -80.0));
    check (std::abs (hiss) < 0.05, "deesser: a quiet hiss under -40 dBu between phrases is left alone (" + num (hiss, 2) + " dB)");

    // Range is both the most it takes and how close the highs must come: past NORM, a bright vowel is pulled down too
    // (the manual's warning that sibilants are "swallowed"); at Range 20 even the made-up vowel is.
    const auto bright = add (voice (0.5, -12.0), ess (3000.0, 0.5, -24.0));
    const double bright5 = changeDb (*fx, bright);
    fx->setParam ("range", 20.0f);
    const double bright20 = changeDb (*fx, bright);
    fx->setParam ("range", 5.0f);
    check (std::abs (bright5) < 0.05 && bright20 < -2.0,
           "deesser: a bright vowel is left alone at Range 5 (" + num (bright5, 2) + " dB) and pulled down past NORM, at Range 20 (" + num (bright20, 1) + " dB)");

    // Frequency picks what counts as an s: a 3.5 kHz edge is an s with the split at 2.5 kHz and part of the voice with it at 8 kHz.
    const auto edge = add (voice (0.5, -12.0), ess (3500.0, 0.5, -8.0));
    const double at25 = changeDb (*fx, edge);
    fx->setParam ("frequency", 8000.0f);
    const double at8 = changeDb (*fx, edge);
    fx->setParam ("frequency", 2500.0f);
    check (at25 < -4.0 && at8 > -0.5,
           "deesser: a 3.5 kHz edge is turned down with Frequency at 2.5 kHz (" + num (at25, 1) + " dB) and left with it at 8 kHz (" + num (at8, 2) + " dB)");

    // Mode: Normal turns the whole sound down while the s lasts; HF Only leaves the voice under Frequency as it was.
    {
        const auto x = add (voice (0.6, -12.0), ess (6500.0, 0.6, -4.0));
        const size_t from = x.size() / 2;
        const auto keep = [&] (float mode, double hz)
        {
            fx->setParam ("mode", mode);
            fx->reset();
            const auto y = run (*fx, x, block);
            return 20.0 * std::log10 (strength (y, from, hz, rate) / strength (x, from, hz, rate));
        };
        const double lowNormal = keep (0.0f, 200.0), highNormal = keep (0.0f, 6500.0), lowHf = keep (1.0f, 200.0), highHf = keep (1.0f, 6500.0);
        fx->setParam ("mode", 0.0f);
        check (std::abs (lowNormal + 5.0) < 0.3 && std::abs (highNormal + 5.0) < 0.3 && std::abs (lowHf) < 0.2 && highHf < -4.0,
               "deesser: Normal turns the voice down with the s (200 Hz " + num (lowNormal, 1) + " dB, the s " + num (highNormal, 1) + " dB); HF Only leaves the voice (200 Hz "
               + num (lowHf, 2) + " dB) and turns the s down (" + num (highHf, 1) + " dB)");
    }

    // The specification's timing, on a low note (80 Hz, the lows of a voice, with next to nothing above the split) and an s.
    // Release 925 dB a second: an s 8 dB under the voice turns it down about 11 dB at Range 20; once the s stops, the highs'
    // detector falls 5 dB while the turning down goes from 9 to 4 dB, which is 5.4 ms at that pace. Attack: an s that brings the highs 10 dB under the whole (10 dB over where Range 20
    // starts) is 63% turned down in about 2 ms (the specification's figure; our power average of 4.7 ms gives 1.8).
    {
        fx->setParam ("range", 20.0f);
        const auto lamps = [&] (const std::vector<float>& x)
        {
            fx->reset();
            std::vector<double> down;
            std::vector<float> y = x;
            for (size_t i = 0; i < y.size(); i += 16)
            {
                float* p = y.data() + i;
                fx->process (&p, 1, (int) std::min<size_t> (16, y.size() - i));
                down.push_back (-(double) fx->meterValue());
            }
            return down;
        };
        const auto firstPast = [] (const std::vector<double>& d, size_t from, double db, bool rising)
        {
            for (size_t b = from; b < d.size(); ++b)
                if (rising ? d[b] >= db : d[b] <= db)
                    return (double) (b - from) * 16.0 / rate;
            return -1.0;
        };
        const size_t half = (size_t) (0.3 * rate / 16.0);

        auto x = sine (80.0, 0.6, std::pow (10.0, -12.0 / 20.0), rate);
        auto s = ess (6500.0, 0.3, -20.0);
        s.resize (x.size(), 0.0f);
        const auto d = lamps (add (x, s));
        const double fall = firstPast (d, half, 4.0, false) - firstPast (d, half, 9.0, false);

        auto s2 = ess (6500.0, 0.3, -22.8);
        s2.insert (s2.begin(), (size_t) (0.3 * rate), 0.0f);
        s2.resize (x.size(), 0.0f);
        const auto a = lamps (add (x, s2));
        const double settled = a[(size_t) (0.55 * rate / 16.0)];
        const double attack = firstPast (a, half, settled * 0.63, true);
        fx->setParam ("range", 5.0f);
        check (fall > 0.0045 && fall < 0.0075 && attack > 0.0014 && attack < 0.0032 && std::abs (settled - 10.0) < 1.0,
               "deesser: the specification's timing: after an s it lets go from 9 to 4 dB in " + num (fall * 1000.0, 1) + " ms (5.4 at 925 dB a second), and an s 10 dB over where it starts is "
               + "63% turned down in " + num (attack * 1000.0, 2) + " ms (about 2 wanted; " + num (settled, 1) + " dB in the end)");
    }

    // The face's scales: Frequency 800 Hz to 8 kHz, 2.5 kHz to start; Range 0 to 20 dB, in NORM to start; Mode Normal.
    {
        const auto& ps = fx->params();
        const auto& f = ps[(size_t) fx->paramIndex ("frequency")];
        const auto& r = ps[(size_t) fx->paramIndex ("range")];
        const auto& m = ps[(size_t) fx->paramIndex ("mode")];
        check (f.format (f.min) == "800 Hz" && f.format (f.max) == "8.0 kHz" && f.format (f.def) == "2.5 kHz" && r.min == 0.0f && r.max == 20.0f && r.def == 5.0f
                 && m.choices.size() == 2 && m.def == 0.0f,
               "deesser: Frequency 800 Hz to 8 kHz starting at 2.5 kHz, Range 0 to 20 dB starting at 5 (NORM) and Mode Normal, as the module's panel and manual");
    }
}

} // namespace gigrig::fx
