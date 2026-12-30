#include "TubeScreamer.h"
#include "../Chain.h"
#include "../EffectChecks.h"
#include "../Oversampler.h"
#include "../Shapers.h"

#include <cmath>
#include <complex>
#include <cstring>
#include <random>

// The green overdrive's tone stage from its circuit (30 Dec 2026): the checks.
//  - With the Circuit switch off the pedal is the samples of every build before: held against a copy of that code,
//    kept here and never to be changed (Tom's sounds must not move until he has listened).
//  - With it on, a quiet sound follows the circuit's true analog answer at both sample rates and across the Tone knob,
//    and the stage has the figures of the published analysis.
//  - The switch thrown while playing does not click (the standard checks jump it too).

namespace gigrig::fx
{

using namespace test;

namespace
{
    // THE PEDAL AS IT WAS BEFORE THE CIRCUIT SWITCH: a copy of TubeScreamer's update() and processChunk() as they
    // stood in every build up to 30 Dec 2026. Never change this: it is what "off" is held to.
    std::vector<float> asBefore (std::vector<float> x, float driveKnob, float toneKnob, float levelDb, float lowKnob, double rate)
    {
        Oversampler os;
        OnePole clipHp, clipLp, fixedLp;
        Biquad toneShelf, outHp;
        os.prepare (rate, 64);

        const double inner = rate * os.getFactor();
        const double drive = driveKnob / 10.0;
        const double rDrive = 51.0e3 + 500.0e3 * std::pow (drive, 2.2);
        const float gain = (float) (rDrive / 4.7e3);
        const double corner = 720.0 - 470.0 * (lowKnob / 10.0);
        clipHp.highPass (inner, corner);
        clipLp.lowPass (inner, 1.0 / (2.0 * 3.14159265 * rDrive * 51.0e-12));
        fixedLp.lowPass (rate, 723.0 * 4.0);
        const double tone = toneKnob / 10.0;
        toneShelf.highShelf (rate, 1200.0, -14.0 + 20.0 * tone, 0.8);
        outHp.highPass (rate, 30.0);
        const float level = dbToGain (levelDb) * 0.27f;

        for (size_t at = 0; at < x.size(); at += 16)
        {
            const int n = (int) std::min<size_t> (16, x.size() - at);
            float* p = x.data() + at;
            float* u = os.up (p, n, 0);
            const int m = n * os.getFactor();
            for (int i = 0; i < m; ++i)
            {
                const float v = u[i] * 2.0f;
                const float boosted = clipLp.run (clipHp.run (v, 0) * gain, 0);
                u[i] = v + shape::diodePair (boosted, 0.55f);
            }
            os.down (p, n, 0);
            for (int i = 0; i < n; ++i)
            {
                float y = fixedLp.run (p[i], 0);
                y = toneShelf.run (y, 0);
                p[i] = outHp.run (y, 0) * 0.5f * level;
            }
        }
        return x;
    }

    // Something like a guitar: a chord of decaying notes with their overtones and a little hiss, struck twice.
    std::vector<float> strummed (double rate)
    {
        std::vector<float> x ((size_t) (0.6 * rate));
        std::mt19937 gen (7);
        std::uniform_real_distribution<float> hiss (-0.002f, 0.002f);
        const double notes[] { 110.0, 164.8, 220.0, 277.2, 329.6 };
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate, since = t < 0.3 ? t : t - 0.3;
            double v = 0.0;
            for (double hz : notes)
                for (int k = 1; k <= 5; ++k)
                    v += 0.06 / k * std::exp (-since * (2.0 + k)) * std::sin (2.0 * 3.14159265358979 * hz * k * t);
            x[i] = (float) v + hiss (gen);
        }
        return x;
    }

    double throughDb (bool circuit, float tone, double hz, double rate)
    {
        constexpr double level = 0.001;
        TubeScreamer ts;
        ts.setParam ("drive", 0.0f);
        ts.setParam ("tone", tone);
        ts.setParam ("level", 0.0f);
        ts.setParam ("circuit", circuit ? 1.0f : 0.0f);
        ts.prepare (rate, 64);
        const auto y = run (ts, sine (hz, 0.5, level, rate));
        return 20.0 * std::log10 (strength (y, (size_t) (0.3 * rate), hz, rate) / level);
    }

    // What the old tone stage (the roll-off, the shelf and the 30 Hz cut) does to one frequency.
    double oldToneDb (float toneKnob, double hz, double rate)
    {
        OnePole fixedLp;
        Biquad toneShelf, outHp;
        fixedLp.lowPass (rate, 723.0 * 4.0);
        toneShelf.highShelf (rate, 1200.0, -14.0 + 20.0 * (toneKnob / 10.0), 0.8);
        outHp.highPass (rate, 30.0);
        auto x = sine (hz, 0.5, 0.5, rate);
        for (auto& v : x) v = outHp.run (toneShelf.run (fixedLp.run (v, 0), 0), 0);
        return 20.0 * std::log10 (strength (x, (size_t) (0.3 * rate), hz, rate) / 0.5);
    }

    double analogDb (double hz, double tone)    { return 20.0 * std::log10 (std::abs (TubeScreamer::toneResponse (hz, tone))); }
}

void tubeScreamerCircuitChecks (const Check& check)
{
    // ---- Off is the pedal of every build before, to the last sample ----
    {
        struct Setting { float drive, tone, level, low; const char* name; };
        const Setting settings[] { { 5.0f, 5.0f, 0.0f, 0.0f, "its starting settings" },
                                   { 6.65f, 6.6f, -13.1f, 3.0f, "Tom's saved sound" },
                                   { 10.0f, 0.0f, 6.0f, 10.0f, "everything at an end" } };
        size_t different = 0, compared = 0;
        for (double rate : { 96000.0, 48000.0 })
            for (const auto& s : settings)
            {
                const auto x = strummed (rate);
                for (int how = 0; how < 2; ++how)
                {
                    // Once with the switch never touched (a preset saved before it has no line for it), once set to off.
                    TubeScreamer ts;
                    ts.setParam ("drive", s.drive);
                    ts.setParam ("tone", s.tone);
                    ts.setParam ("level", s.level);
                    ts.setParam ("low", s.low);
                    if (how == 1) ts.setParam ("circuit", 0.0f);
                    ts.prepare (rate, 64);
                    const auto now = run (ts, x);
                    const auto then = asBefore (x, s.drive, s.tone, s.level, s.low, rate);
                    for (size_t i = 0; i < now.size(); ++i)
                    {
                        ++compared;
                        if (std::memcmp (&now[i], &then[i], sizeof (float)) != 0) ++different;
                    }
                }
            }
        check (different == 0 && compared > 100000,
               "ts: with Circuit off it is the pedal of every build before, sample for sample (" + std::to_string (compared)
               + " samples at 96 and 48 kHz, at its starting settings, Tom's saved sound and the knobs' ends: " + std::to_string (different) + " differ)");

        // A preset saved before the switch has no line for it, and reads as off.
        const auto old = ChainModel::fromText ("slot=ts\non=1\nlevel=-13.1\ndrive=6.65\nlow=3\ntone=6.6\n");
        TubeScreamer fresh;
        const int at = fresh.paramIndex ("circuit");
        const bool last = at == (int) fresh.params().size() - 1;
        check (old.slots.size() == 1 && old.slots[0].param ("circuit", -1.0f) < 0.0f && at >= 0 && fresh.getParam (at) < 0.5f && last,
               "ts: Circuit starts off, is the last setting in the list, and a preset saved before it has no line for it: every saved sound keeps the old tone stage");
    }

    // ---- On: a quiet sound follows the circuit's true answer ----
    // The clipping stage is the same either way, so the circuit stage is what the pedal does with the switch on,
    // less what it does with it off, plus what the old tone stage did.
    for (double rate : { 96000.0, 48000.0 })
    {
        double worst = 0.0;
        std::string where;
        for (float tone : { 0.0f, 2.5f, 5.0f, 7.5f, 10.0f })
            for (double hz : { 100.0, 400.0, 723.0, 1500.0, 3288.0, 6000.0, 10000.0 })
            {
                const double got = throughDb (true, tone, hz, rate) - throughDb (false, tone, hz, rate) + oldToneDb (tone, hz, rate);
                const double d = std::abs (got - analogDb (hz, tone / 10.0));
                if (d > worst) { worst = d; where = "Tone " + num (tone) + ", " + num (hz, 0) + " Hz"; }
            }
        check (worst < 0.3, "ts: with Circuit on a quiet sound follows the tone circuit's true answer at " + num (rate / 1000.0, 0) + " kHz (worst "
                            + num (worst, 3) + " dB, at " + where + ")");
    }

    // ---- The stage against its published figures ----
    {
        // The first roll-off: 1k and 0.22 uF make 723 Hz by themselves; the 10k to the bias beside them makes it
        // 796 Hz and takes 0.83 dB off everything. Seen with the Tone pot half way, at a frequency where its
        // network is still out of the way.
        const double low = analogDb (60.0, 0.5), want = 20.0 * std::log10 (10.0 / 11.0);
        check (std::abs (low - want) < 0.15, "ts: the tone circuit passes the lows " + num (low, 2) + " dB down (10k over 10k + 1k: " + num (want, 2) + " dB), whatever the Tone knob");
        check (std::abs (analogDb (60.0, 0.0) - analogDb (60.0, 1.0)) < 0.2, "ts: the Tone knob leaves 60 Hz alone (" + num (analogDb (60.0, 0.0) - analogDb (60.0, 1.0), 2) + " dB end to end)");

        // Half way, the Tone pot's network is out of the way and the stage is the first roll-off alone: 3 dB down
        // (on top of the 0.83) at 796 Hz.
        const double corner = analogDb (795.8, 0.5) - low;
        check (std::abs (corner + 3.01) < 0.4, "ts: with Tone half way the stage is its first roll-off alone: " + num (corner, 2) + " dB at 796 Hz (1k beside 10k, and 0.22 uF; 723 Hz without the 10k)");

        // Tone up, the network is in the feedback and lifts the top back: level from the roll-off's corner to
        // 2 kHz, and falling again above its own corner at 3.3 kHz. Tone down, it is one more roll-off across the
        // + input: darker than half way from a few hundred hertz up.
        const double upAt1500 = analogDb (1500.0, 1.0), upSlope = analogDb (8000.0, 1.0) - analogDb (16000.0, 1.0);
        const double downAt1000 = analogDb (1000.0, 0.0) - analogDb (1000.0, 0.5);
        check (std::abs (upAt1500) < 1.5 && std::abs (analogDb (800.0, 1.0)) < 1.5 && upSlope > 4.5 && upSlope < 6.5 && downAt1000 < -4.0,
               "ts: Tone up, the top is lifted back level to 2 kHz (" + num (upAt1500) + " dB at 1.5 kHz, where half way is " + num (analogDb (1500.0, 0.5))
               + ") and falls " + num (upSlope) + " dB an octave above 8 kHz; Tone down, 1 kHz is " + num (-downAt1000) + " dB under half way");

        const double span = analogDb (4000.0, 1.0) - analogDb (4000.0, 0.0);
        const double middle = analogDb (4000.0, 0.5) - analogDb (4000.0, 0.0);
        check (span > 15.0 && middle > 0.15 * span && middle < 0.85 * span,
               "ts: the Tone knob moves 4 kHz by " + num (span) + " dB end to end, " + num (middle) + " dB of it by half way");

        check (std::abs (TubeScreamer::toneTaper (0.5) - 0.5) < 1.0e-9 && TubeScreamer::toneTaper (0.25) > 0.03 && TubeScreamer::toneTaper (0.25) < 0.15
               && std::abs (TubeScreamer::toneTaper (0.75) + TubeScreamer::toneTaper (0.25) - 1.0) < 1.0e-9
               && std::abs (TubeScreamer::toneTaper (0.0)) < 1.0e-12 && std::abs (TubeScreamer::toneTaper (1.0) - 1.0) < 1.0e-12,
               "ts: the Tone pot's track is slow near both ends and quick through the middle (a quarter turn is " + num (TubeScreamer::toneTaper (0.25) * 100.0, 0) + "% of it, half is half), which spreads its work over the whole turn");
    }

    // ---- The switch thrown while playing ----
    {
        constexpr double rate = 96000.0;
        TubeScreamer ts;
        ts.prepare (rate, 64);
        auto x = sine (220.0, 1.0, 0.1, rate);
        float biggest = 0.0f, steady = 0.0f, last = 0.0f;
        bool on = false;
        for (size_t i = 0; i + 64 <= x.size(); i += 64)
        {
            if (i > 0 && (i / 64) % 150 == 0) ts.setParam ("circuit", (on = ! on) ? 1.0f : 0.0f);
            float* p = x.data() + i;
            ts.process (&p, 1, 64);
            for (int k = 0; k < 64; ++k)
            {
                const float step = std::abs (p[k] - last);
                last = p[k];
                if (i > (size_t) (0.05 * rate)) { biggest = std::max (biggest, step); if (i < 64 * 149) steady = std::max (steady, step); }
            }
        }
        check (biggest <= steady * 2.0f + 1.0e-4f, "ts: the Circuit switch thrown while playing does not click (biggest step " + num (biggest, 4) + ", the note alone " + num (steady, 4) + ")");
    }

    // ---- The mid hump and the tone knob, as the first copy is held to, with the switch on ----
    {
        constexpr double rate = 96000.0;
        const double humpDb = throughDb (true, 5.0f, 1000.0, rate) - throughDb (true, 5.0f, 100.0, rate);
        check (humpDb > 4.0, "ts: with Circuit on the mid hump is still there: 1 kHz comes through " + num (humpDb) + " dB stronger than 100 Hz");
    }
}

} // namespace gigrig::fx
