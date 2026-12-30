#include "Vibrato.h"
#include "VibratoCircuit.h"
#include "../EffectChecks.h"

#include <chrono>
#include <cmath>
#include <random>

// The vibrato's Circuit switch (30 Dec 2026): the checks.
//  - With the switch off the vibrato is the samples of every build before: held against a copy of that code, kept
//    here and never to be changed (Tom's sounds must not move until he has listened), and it is found again exactly
//    after the switch has been on and off.
//  - With it on: the band is the specification's (40 Hz to 17 kHz at -3 dB) and follows the filters' true analog
//    answer; the delay rests at 4 ms; the LFO is a sine of the Hz set, 2 to 15 as the pedal and slower; full Depth
//    sweeps the delay from 2.8 to 6.8 ms; the sound that comes out is what went into the chip 512 turns of the clock
//    before (worked again here from the clock alone); Rise Time is the capacitor's curve, 95% in the time set.

namespace gigrig::fx
{

using namespace test;

namespace
{
    constexpr double pi = 3.14159265358979323846;

    // THE VIBRATO AS IT WAS BEFORE THE CIRCUIT SWITCH (and before Rise Time): a copy of Vibrato's onPrepare() and
    // processChunk() as they stood in every build up to 30 Dec 2026. Never change this: it is what "off" is held to.
    std::vector<float> asBefore (std::vector<float> x, float speed, float depthKnob, double rate)
    {
        DelayLine line;
        Lfo lfo;
        const int centre = (int) std::lround (0.0005 * rate);
        line.setMaxSamples ((int) (0.008 * rate) + 16);
        const double swing = depthKnob * 0.01 * 0.0025 * rate;
        const double hz = speed;

        for (auto& s : x)
        {
            line.write (s);
            s = line.read ((double) centre + swing * (1.0 + lfo.next (hz, rate)));
        }

        return x;
    }

    /** Something like a guitar: a few notes with their harmonics dying away, and a little hiss. Made up. */
    std::vector<float> strummed (double seconds, double rate)
    {
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        std::mt19937 rng (7);
        std::uniform_real_distribution<float> hiss (-0.001f, 0.001f);
        const double notes[] = { 110.0, 164.8, 220.0, 277.2, 329.6 };

        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / rate, since = std::fmod (t, 0.5);
            double v = 0.0;
            for (int k = 0; k < 5; ++k)
                for (int h = 1; h <= 6; ++h)
                    v += 0.04 / h * std::exp (-since * (2.0 + h)) * std::sin (2.0 * pi * notes[k] * h * t + k);
            x[i] = (float) v + hiss (rng);
        }

        return x;
    }

    std::unique_ptr<Effect> made (double rate, float speed, float depth, float rise, bool circuit)
    {
        auto v = makeEffect ("vibrato");
        v->setParam ("speed", speed);
        v->setParam ("depth", depth);
        v->setParam ("rise", rise);
        v->setParam ("circuit", circuit ? 1.0f : 0.0f);
        v->prepare (rate, 64);
        v->reset();
        return v;
    }

    /** One sample at a time, noting the chip's clock after each. */
    std::vector<double> clockOver (Effect& fx, size_t samples, size_t pressAt = (size_t) -1)
    {
        auto& v = static_cast<Vibrato&> (fx);
        std::vector<double> clock (samples);

        for (size_t i = 0; i < samples; ++i)
        {
            if (i == pressAt)
                v.switchedOn();
            float s = 0.0f;
            float* c = &s;
            v.process (&c, 1, 1);
            clock[i] = v.clockNowHz();
        }

        return clock;
    }
}

void vibratoCircuitChecks (const Check& check)
{
    // ---- off: the vibrato of every build before, to the last sample ----
    for (const double rate : { 96000.0, 48000.0 })
    {
        const auto x = strummed (2.0, rate);
        bool same = true;
        const float settings[][2] = { { 0.8f, 22.0f }, { 0.9f, 14.5f }, { 5.0f, 40.0f }, { 10.0f, 100.0f }, { 0.5f, 3.0f } };

        for (const auto& s : settings)
            same = same && run (*made (rate, s[0], s[1], 0.0f, false), x) == asBefore (x, s[0], s[1], rate);

        check (same, "vibrato: Circuit off is the vibrato of every build before, sample for sample, at Tom's saved settings and three more (" + num (rate / 1000.0, 0) + " kHz)");
    }

    {
        // On for a while and off again, with no reset: once the short dip is over it is the first vibrato exactly, as if never left.
        constexpr double rate = 96000.0;
        const auto x = strummed (2.0, rate);
        auto v = made (rate, 0.8f, 22.0f, 0.0f, false);
        std::vector<float> y (x);

        for (size_t at = 0; at < y.size(); at += 64)
        {
            if (at == 64 * 300)  v->setParam ("circuit", 1.0f);
            if (at == 64 * 900)  v->setParam ("circuit", 0.0f);
            float* c = y.data() + at;
            v->process (&c, 1, (int) std::min<size_t> (64, y.size() - at));
        }

        const auto before = asBefore (x, 0.8f, 22.0f, rate);
        double worst = 0.0, wet = 0.0;
        for (size_t i = 64 * 900 + (size_t) (0.1 * rate); i < y.size(); ++i) worst = std::max (worst, (double) std::abs (y[i] - before[i]));
        for (size_t i = 64 * 500; i < 64 * 800; ++i) wet = std::max (wet, (double) std::abs (y[i] - before[i]));
        check (worst == 0.0 && wet > 0.001, "vibrato: Circuit switched on and off again while playing leaves the first vibrato exactly where it would have been");

        double jump = 0.0;
        for (size_t i = 64 * 300; i < 64 * 300 + (size_t) (0.05 * rate); ++i) jump = std::max (jump, (double) std::abs (y[i] - y[i - 1]));
        for (size_t i = 64 * 900; i < 64 * 900 + (size_t) (0.05 * rate); ++i) jump = std::max (jump, (double) std::abs (y[i] - y[i - 1]));
        double usual = 0.0;
        for (size_t i = 1; i < 64 * 300; ++i) usual = std::max (usual, (double) std::abs (x[i] - x[i - 1]));
        check (jump < usual * 1.5, "vibrato: the Circuit switch thrown while playing makes no click (biggest step " + num (jump, 4) + ", the playing's own " + num (usual, 4) + ")");
    }

    // ---- on: the band, against the filters' true analog answer and the specification ----
    for (const double rate : { 96000.0, 48000.0 })
    {
        double worst = 0.0;
        std::string where;
        const double top = rate > 90000.0 ? 12000.0 : 5000.0;

        for (const double hz : { 40.0, 60.0, 100.0, 400.0, 1000.0, 3000.0, 5000.0, 8000.0, 12000.0 })
        {
            if (hz > top)
                continue;
            auto v = made (rate, 5.0f, 0.0f, 0.0f, true);
            const auto y = run (*v, sine (hz, 1.0, 0.1, rate));
            const double got = 20.0 * std::log10 (strength (y, (size_t) (0.5 * rate), hz, rate) / 0.1);
            const double off = std::abs (got - 20.0 * std::log10 (vibrato::filtersGain (hz)));
            if (off > worst) { worst = off; where = num (hz, 0) + " Hz"; }
        }

        check (worst < 0.3, "vibrato, Circuit: at Depth 0 a quiet tone follows the filters' true analog answer from 40 Hz to " + num (top / 1000.0, 0) + " kHz within 0.3 dB at "
                                + num (rate / 1000.0, 0) + " kHz (furthest " + num (worst, 2) + " dB at " + where + ")");
    }

    {
        constexpr double rate = 96000.0;
        const auto at = [&] (double hz)
        {
            auto v = made (rate, 5.0f, 0.0f, 0.0f, true);
            const auto y = run (*v, sine (hz, 1.0, 0.1, rate));
            return 20.0 * std::log10 (strength (y, (size_t) (0.5 * rate), hz, rate) / 0.1);
        };
        const double low = at (vibrato::bandLowHz), high = at (vibrato::bandHighHz), mid = at (1000.0);
        check (std::abs (low + 3.0) < 0.3 && std::abs (high + 3.0) < 0.3 && std::abs (mid) < 0.1,
               "vibrato, Circuit: the band is the specification's, 40 Hz to 17 kHz at -3 dB (" + num (low, 2) + " dB at 40 Hz, " + num (mid, 2) + " at 1 kHz, " + num (high, 2) + " at 17 kHz)");

        // The delay at rest: a click comes out 4 ms later, where the effect says (the filters round it by a few samples).
        auto v = made (rate, 5.0f, 0.0f, 0.0f, true);
        std::vector<float> click ((size_t) (0.05 * rate), 0.0f);
        click[100] = 0.5f;
        const auto y = run (*v, click);
        size_t peak = 0;
        for (size_t i = 0; i < y.size(); ++i) if (std::abs (y[i]) > std::abs (y[peak])) peak = i;
        const int lag = v->latencySamples();
        check (std::abs ((double) lag / rate - vibrato::restDelay) < 0.0001 && std::abs ((int) peak - 100 - lag) <= 6,
               "vibrato, Circuit: at rest the delay is the specification's 4 ms, and a click lands where it says (" + num (((double) peak - 100.0) / rate * 1000.0, 2) + " ms, says "
                   + num ((double) lag / rate * 1000.0, 2) + ")");
    }

    // ---- on: the LFO and the clock ----
    {
        constexpr double rate = 96000.0;
        bool rates = true, sineShaped = true;
        std::string said;

        for (const float hz : { 0.5f, (float) vibrato::pedalSlowestHz, 5.0f, (float) vibrato::pedalFastestHz })
        {
            auto v = made (rate, hz, 100.0f, 0.0f, true);
            const auto clock = clockOver (*v, (size_t) (6.5 * rate));
            int ups = 0;
            size_t first = 0, last = 0;
            double shape = 0.0;

            for (size_t i = 1; i < clock.size(); ++i)
            {
                if (clock[i - 1] < vibrato::restClockHz && clock[i] >= vibrato::restClockHz)
                {
                    if (ups == 0) first = i;
                    last = i;
                    ++ups;
                }
                const double want = std::sin (2.0 * pi * hz * (double) (i + 1) / rate);
                shape = std::max (shape, std::abs ((clock[i] / vibrato::restClockHz - 1.0) / vibrato::deepestSwing - want));
            }

            const double measured = ups > 1 ? (double) (ups - 1) * rate / (double) (last - first) : 0.0;
            rates = rates && std::abs (measured / hz - 1.0) < 0.01;
            sineShaped = sineShaped && shape < 1.0e-6;
            said += (said.empty() ? "" : ", ") + num (measured, 2);
        }

        check (rates, "vibrato, Circuit: the LFO runs at the Hz set, the pedal's 2 to 15 Hz and our slower 0.5 (" + said + " Hz)");
        check (sineShaped, "vibrato, Circuit: the LFO is a sine wave and the clock follows it in a straight line");

        auto v = made (rate, 5.0f, 100.0f, 0.0f, true);
        auto clock = clockOver (*v, (size_t) (1.0 * rate));
        double fast = 0.0, slow = 1.0e9;
        for (const double c : clock) { fast = std::max (fast, c); slow = std::min (slow, c); }
        const double shortest = vibrato::delayAt (fast) * 1000.0, longest = vibrato::delayAt (slow) * 1000.0;
        check (std::abs (shortest - 2.828) < 0.02 && std::abs (longest - 6.828) < 0.02 && std::abs (vibrato::delayAt (vibrato::restClockHz) - 0.004) < 1.0e-9,
               "vibrato, Circuit: the 1024 stages give 4 ms at the resting clock of 128 kHz, and full Depth sweeps the delay over 4 ms round it (" + num (shortest, 2) + " to " + num (longest, 2) + " ms)");

        v = made (rate, 5.0f, 25.0f, 0.0f, true);
        clock = clockOver (*v, (size_t) (1.0 * rate));
        fast = 0.0;
        for (const double c : clock) fast = std::max (fast, c);
        check (std::abs ((fast / vibrato::restClockHz - 1.0) / vibrato::deepestSwing - 0.25) < 0.001, "vibrato, Circuit: Depth is a straight-line knob (a quarter of the swing at 25)");
    }

    // ---- on: what comes out is what went into the chip 512 turns of the clock before ----
    for (const double rate : { 96000.0, 48000.0 })
    {
        constexpr double tone = 1000.0, lfoHz = 5.0;
        const size_t len = (size_t) (1.5 * rate);
        auto v = made (rate, (float) lfoHz, 100.0f, 0.0f, true);
        const auto y = run (*v, sine (tone, 1.5, 0.1, rate));

        // The clock alone, worked again here: how many turns it has made by the end of each sample, and from that the
        // moment each output's bucket was filled. `naive` is the delay the clock would give if it stood still at its
        // frequency of the moment (a delay line read at a moving point): the chip must NOT be that.
        std::vector<double> turned (len);
        double sum = 0.0;
        for (size_t n = 0; n < len; ++n)
        {
            sum += vibrato::clockHz (1.0, std::sin (2.0 * pi * lfoHz * (double) (n + 1) / rate)) / rate;
            turned[n] = sum;
        }

        const auto fit = [&] (bool naive)
        {
            double ss = 0, sc = 0, cc = 0, ys = 0, yc = 0, yy = 0;
            size_t m = 1;
            std::vector<double> ps, pc;
            const size_t from = (size_t) (0.5 * rate);

            for (size_t n = from; n < len; ++n)
            {
                double when;      // in samples: when the sound now coming out was taken
                if (naive)
                    when = (double) n - vibrato::delayAt (vibrato::clockHz (1.0, std::sin (2.0 * pi * lfoHz * (double) (n + 1) / rate))) * rate;
                else
                {
                    const double k = turned[n] - vibrato::clockTurns;
                    while (turned[m] < k) ++m;
                    while (m > 1 && turned[m - 1] >= k) --m;
                    when = (double) (m - 1) + (k - turned[m - 1]) / (turned[m] - turned[m - 1]);
                }
                const double ph = 2.0 * pi * tone * (when - 2.0) / rate;
                const double s = std::sin (ph), c = std::cos (ph);
                ss += s * s; sc += s * c; cc += c * c; ys += y[n] * s; yc += y[n] * c; yy += (double) y[n] * y[n];
                ps.push_back (s); pc.push_back (c);
            }

            // The filters' own gain and lag at the tone: fitted (two numbers), everything else is the clock.
            const double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
            double err = 0.0;
            for (size_t i = 0; i < ps.size(); ++i)
            {
                const double d = y[from + i] - (a * ps[i] + b * pc[i]);
                err += d * d;
            }
            return std::sqrt (err / yy);
        };

        const double chip = fit (false), moving = fit (true);
        check (chip < 0.03 && moving > 0.2,
               "vibrato, Circuit: at full Depth the sound coming out is the sound that went into the chip 512 turns of the clock before, worked again from the clock alone (off by "
                   + num (chip * 100.0, 2) + "% at " + num (rate / 1000.0, 0) + " kHz; a delay read at a moving point would be off by " + num (moving * 100.0, 0) + "%)");
    }

    // ---- on: Rise Time ----
    {
        constexpr double rate = 96000.0;
        bool curve = true;
        std::string said;

        for (const double rise : { vibrato::shortestRise, 1.0, vibrato::longestRise })
        {
            constexpr float hz = 15.0f;
            const size_t press = 9600;
            auto v = made (rate, hz, 100.0f, (float) rise, true);
            const auto clock = clockOver (*v, press + (size_t) (rise * 1.2 * rate), press);

            // How far the amplifier in the LFO's road has opened: the clock's swing against the LFO's own sine, at the peak nearest each moment.
            const auto openedAt = [&] (double seconds)
            {
                size_t i = press + (size_t) (seconds * rate), best = i;
                for (size_t k = i - (size_t) (rate / hz / 2.0); k < i + (size_t) (rate / hz / 2.0) && k < clock.size(); ++k)
                    if (std::abs (std::sin (2.0 * pi * hz * (double) (k + 1) / rate)) > std::abs (std::sin (2.0 * pi * hz * (double) (best + 1) / rate))) best = k;
                const double opened = (clock[best] / vibrato::restClockHz - 1.0) / (vibrato::deepestSwing * std::sin (2.0 * pi * hz * (double) (best + 1) / rate));
                return std::pair<double, double> { opened, vibrato::risenAfter ((double) (best - press + 1) / rate, rise) };
            };

            const auto third = openedAt (rise / 3.0), whole = openedAt (rise);
            const double beforePress = (clock[press - 1600] / vibrato::restClockHz - 1.0) / (vibrato::deepestSwing * std::sin (2.0 * pi * hz * (double) (press - 1600 + 1) / rate));
            curve = curve && std::abs (third.first - third.second) < 0.01 && std::abs (whole.first - whole.second) < 0.01
                          && std::abs (whole.first - 0.95) < 0.03 && std::abs (beforePress - 1.0) < 1.0e-6;
            said += (said.empty() ? "" : "; ") + num (rise, 2) + " s: " + num (third.first * 100.0, 0) + "% then " + num (whole.first * 100.0, 0) + "%";
        }

        check (curve, "vibrato, Circuit: Rise Time is the capacitor's curve from the pedal's 150 ms to its 5 s, 63% of the Depth a third of the way and 95% at the time set (" + said + ")");

        auto v = made (rate, 15.0f, 100.0f, 0.0f, true);
        const auto clock = clockOver (*v, 9600 + 4800, 9600);
        double off = 0.0;
        for (size_t i = 9600; i < clock.size(); ++i)
            off = std::max (off, std::abs ((clock[i] / vibrato::restClockHz - 1.0) / vibrato::deepestSwing - std::sin (2.0 * pi * 15.0 * (double) (i + 1) / rate)));
        check (off < 1.0e-6, "vibrato, Circuit: Rise Time 0 (ours) is at full Depth at once");
    }

    // ---- on: the processor ----
    {
        constexpr double rate = 96000.0;
        auto v = made (rate, 15.0f, 100.0f, 0.0f, true);
        const auto x = strummed (2.0, rate);
        double best = 1.0e9;

        for (int turn = 0; turn < 5; ++turn)
        {
            auto y = x;
            const auto t0 = std::chrono::steady_clock::now();
            for (size_t at = 0; at + 64 <= y.size(); at += 64)
            {
                float* c = y.data() + at;
                v->process (&c, 1, 64);
            }
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 2.0 * 100.0);
        }

        check (best < v->cpuBudgetPercent(), "vibrato, Circuit: at 96 kHz and 64 samples, with the clock at its fastest swing, it uses " + num (best, 2) + "% of a block (may use " + num (v->cpuBudgetPercent(), 0) + "%)");
    }
}

} // namespace gigrig::fx
