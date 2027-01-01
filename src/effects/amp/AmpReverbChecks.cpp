#include "AmpReverb.h"
#include "NamAmp.h"

#include "../EffectChecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <random>

// The amp's Reverb (30 Dec 2026): the send and the return held to the sums of the drawing's parts (the sound itself, with
// a wire in the springs' place, against the circuit's true answer), the tank held to its data sheet (when each spring's
// first sound lands, when its echoes come round, how long it rings), the springs' "drip" held to the chain of sections
// it is made of, and on the amp itself: at 1 it is the amp of every build before, sample for sample.

namespace gigrig::fx
{

using namespace test;

namespace
{
    using ampreverb::pi;
    double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

    std::unique_ptr<Effect> amp (double rate, float reverb, bool vibrato = false, float intensity = 5.0f)
    {
        auto fx = makeEffect ("amp");
        fx->setParam ("reverb", reverb);
        fx->setParam ("vibrato", vibrato ? 1.0f : 0.0f);
        fx->setParam ("intensity", intensity);
        fx->prepare (rate, 64);
        fx->reset();
        return fx;
    }

    /** The reverb alone (what it adds) for a sound, the knob at one place. */
    std::vector<float> wetOf (ampreverb::Reverb& r, const std::vector<float>& x, float knob)
    {
        std::vector<float> y = x;
        r.run (y.data(), (int) y.size(), knob);
        for (size_t i = 0; i < y.size(); ++i) y[i] -= x[i];
        return y;
    }

    /** The level of a sound in pieces of `ms`, as RMS. */
    std::vector<double> pieces (const std::vector<float>& y, double rate, double ms)
    {
        std::vector<double> e;
        const size_t w = (size_t) (ms * 0.001 * rate);
        for (size_t i = 0; i + w <= y.size(); i += w)
        {
            double s = 0.0;
            for (size_t k = 0; k < w; ++k) s += (double) y[i + k] * (double) y[i + k];
            e.push_back (std::sqrt (s / (double) w));
        }
        return e;
    }

    /** Seconds for a click's ring to fall 60 dB, from the stretch between 5 and 25 dB down of what is left to come. */
    double decayOf (const std::vector<float>& y, double rate)
    {
        const auto e = pieces (y, rate, 2.0);
        std::vector<double> left (e.size());
        double sum = 0.0;
        for (size_t i = e.size(); i-- > 0;) { sum += e[i] * e[i]; left[i] = sum; }
        const auto at = [&left] (double down) { for (size_t i = 0; i < left.size(); ++i) if (10.0 * std::log10 (left[i] / left[0]) < down) return (double) i * 0.002; return -1.0; };
        return (at (-25.0) - at (-5.0)) * 3.0;
    }
}

void ampReverbChecks (const Check& check)
{
    using namespace ampreverb;

    // ---- the send and the return, by hand from the drawing's parts ----
    {
        // The 500 pF into the driver's megohm (with the plate's own resistance in front): the published write-up of this
        // circuit gives 12 dB down at the guitar's lowest note, 82 Hz.
        const auto grids = [] (double hz) { const Complex jw (0.0, 2.0 * pi * hz); return std::abs (jw * sendFarads * driverGridOhms / (1.0 + jw * sendFarads * (driverGridOhms + plateSourceOhms))); };
        const double lowE = db (grids (82.0) / grids (1.0e6));
        // 0.447 volts peak at the grids gives the tank its 28 mA at 1 kHz (the published simulation).
        const double gridsAt1k = std::abs (send (1000.0)) / grids (1000.0);
        const double fullAmps = gridsAt1k * gridPeakForFull / std::sqrt (2.0);
        // The Reverb pot at 10, by hand: 100k beside (470k + 220k beside 3.3M) under the recovery valve's 38.46k.
        const double under = 1.0 / (1.0 / 100.0e3 + 1.0 / (470.0e3 + 1.0 / (1.0 / 220.0e3 + 1.0 / 3.3e6)));
        const double byHand = 100.0 * 100.0e3 / 162.5e3 * under / (under + 100.0e3 * 62.5e3 / 162.5e3) * (1.0 / (1.0 / 220.0e3 + 1.0 / 3.3e6)) / (470.0e3 + 1.0 / (1.0 / 220.0e3 + 1.0 / 3.3e6));
        // The dry sound at the same grid: 3.3M into 220k beside 470k.
        const double dryByHand = (220.0e3 * 470.0e3 / 690.0e3) / (3.3e6 + 220.0e3 * 470.0e3 / 690.0e3);
        check (lowE < -11.0 && lowE > -13.0 && std::abs (fullAmps - tankFullAmps) < 1.0e-6 && std::abs (returnGain (10.0) / byHand - 1.0) < 1.0e-9
               && returnGain (1.0) == 0.0 && std::abs (dryShare() / dryByHand - 1.0) < 1.0e-9 && std::abs (db (dryShare()) + 27.2) < 0.3,
               "amp reverb: the send loses " + num (-lowE) + " dB at the guitar's lowest note through its 500 pF (published: 12), 0.447 volts at the driver gives the tank its "
               + num (fullAmps * 1000.0) + " mA, the Reverb pot at 10 hands on " + num (returnGain (10.0), 2) + " times the tank's volts and nothing at 1, and the dry sound reaches the mixing valve "
               + num (-db (dryShare())) + " dB down (the drawing's resistors, by hand)");

        // Thin and smooth, never muddy: against the dry sound the reverb is far down in the bass and eases off above 1 kHz.
        const double bass = db (std::abs (wetOverDry (100.0, 3.0)) / std::abs (wetOverDry (700.0, 3.0)));
        const double top = db (std::abs (wetOverDry (4000.0, 3.0)) / std::abs (wetOverDry (700.0, 3.0)));
        const double evenKnob = db (std::abs (wetOverDry (700.0, 5.5)) / std::abs (wetOverDry (700.0, 10.0)));
        check (bass < -16.0 && bass > -22.0 && top < -7.0 && top > -14.0 && evenKnob > -6.5 && evenKnob < -4.0,
               "amp reverb: against the dry sound the reverb is " + num (-bass) + " dB down at 100 Hz and " + num (-top) + " dB down at 4 kHz (it cannot muddy), and the linear pot gives "
               + num (evenKnob) + " dB at half way: strong early, as the amp's");
    }

    // ---- the sound of the send and the return (a wire in the springs' place) against the circuit's true answer ----
    for (double rate : { 96000.0, 48000.0, 44100.0 })
    {
        double worst = 0.0, at = 0.0;
        for (float knob : { 2.0f, 5.0f, 10.0f })
            for (double hz : { 100.0, 200.0, 400.0, 700.0, 1000.0, 2000.0, 3000.0 })
            {
                Reverb r;
                r.prepare (rate);
                r.withoutSprings (true);
                const auto wet = wetOf (r, sine (hz, 0.6, 0.1, rate), knob);
                const double got = strength (wet, (size_t) (0.3 * rate), hz, rate) / 0.1;
                const double off = std::abs (db (got / (std::abs (wetOverDry (hz, knob)) * std::abs (r.wallAt (hz)))));
                if (off > worst) { worst = off; at = hz; }
            }
        check (worst < 0.3, "amp reverb: with a wire in the springs' place, what it adds follows the circuit's true answer from 100 Hz to 3 kHz at Reverb 2, 5 and 10 within "
                            + num (worst, 2) + " dB (worst at " + num (at, 0) + " Hz; " + num (rate / 1000.0) + " kHz)");
    }

    // ---- the tank against its data sheet: each spring's first sound, its echoes, and how long it rings ----
    for (double rate : { 96000.0, 48000.0 })
    {
        Reverb r;
        r.prepare (rate);
        std::vector<float> click ((size_t) (6.0 * rate), 0.0f);
        click[0] = 1.0f;
        const auto wet = wetOf (r, click, 10.0f);
        const auto e = pieces (wet, rate, 1.0);
        const double most = *std::max_element (e.begin(), e.end());
        // The first millisecond that holds a tenth of the loudest: the short spring's crossing; then where it jumps again.
        const auto firstOver = [&e, most] (size_t from) { for (size_t i = from; i < e.size(); ++i) if (e[i] > 0.1 * most) return (double) i; return -1.0; };
        const auto jumpNear = [&e] (double ms)      // the millisecond within 3 of `ms` where the level jumps most over the two before it
        {
            double best = 0.0, where = 0.0;
            for (size_t i = (size_t) ms - 3; i <= (size_t) ms + 3; ++i)
            {
                const double j = e[i] / std::max (0.5 * (e[i - 1] + e[i - 2]), 1.0e-12);
                if (j > best) { best = j; where = (double) i; }
            }
            return std::pair<double, double> (where, best);
        };
        const double first = firstOver (0);
        const auto second = jumpNear (41.0), third = jumpNear (99.0), fourth = jumpNear (123.0);
        const double rings = decayOf (wet, rate);
        bool finite = true;
        for (float v : wet) finite = finite && std::isfinite (v);
        check (finite && std::abs (first - 33.0) <= 1.5 && std::abs (second.first - 41.0) <= 1.5 && second.second > 3.0
               && std::abs (third.first - 99.0) <= 2.0 && third.second > 3.0 && std::abs (fourth.first - 123.0) <= 2.0 && fourth.second > 3.0
               && rings >= decayLeast && rings <= decayMost,
               "amp reverb: a click comes out of the short spring after " + num (first, 0) + " ms and the long one after " + num (second.first, 0) + " (data sheet: 33 and 41), comes round again at "
               + num (third.first, 0) + " and " + num (fourth.first, 0) + " ms (three crossings: 99 and 123), and rings " + num (rings, 2) + " s (data sheet: 2.75 to 4.0; "
               + num (rate / 1000.0, 0) + " kHz)");
    }

    // ---- the drip: a section holds a pitch back longest at the transition frequency, and a spring's first sound
    //      arrives later the higher its pitch, by as much as its chain of sections says ----
    {
        const double rate = 12000.0;
        Stretch st;
        st.set (rate, transitionHz);
        const double wc = 2.0 * pi * transitionHz / rate;
        const bool turnsOver = std::abs (st.turn (wc) - pi) < 1.0e-9;
        const bool longest = st.holds (wc) > st.holds (wc * 0.97) && st.holds (wc) > st.holds (wc * 1.03) && st.holds (wc) > 20.0 * st.holds (0.01);
        const bool lowNotes = std::abs (st.holds (0.001) - st.holdsLowNotes()) < 1.0e-3;

        const auto arrives = [&] (double hz)       // where the middle of a short burst of one pitch comes out of one spring, in ms
        {
            Spring sp;
            sp.prepare (rate, springSeconds[0], st, 0.0);
            const int burst = (int) (0.012 * rate);
            double sum = 0.0, weight = 0.0;
            for (int i = 0; i < (int) (0.064 * rate); ++i)      // up to just before its first echo comes round
            {
                const float in = i < burst ? (float) (0.5 * (1.0 - std::cos (2.0 * pi * i / burst)) * std::sin (2.0 * pi * hz * i / rate)) : 0.0f;
                const double out = sp.run (in, 0.0f);
                sum += out * out * (double) i;
                weight += out * out;
            }
            return (sum / weight - 0.5 * burst) / rate * 1000.0;
        };
        const auto shouldArrive = [&] (double hz)
        {
            Spring sp;
            sp.prepare (rate, springSeconds[0], st, 0.0);
            return ((double) sp.thereLag + sp.sections * st.holds (2.0 * pi * hz / rate)) / rate * 1000.0;
        };
        const double low = arrives (400.0), mid = arrives (2000.0), high = arrives (3200.0);
        const bool asTheChain = std::abs (low - shouldArrive (400.0)) < 0.4 && std::abs (mid - shouldArrive (2000.0)) < 0.4 && std::abs (high - shouldArrive (3200.0)) < 0.6;
        check (turnsOver && longest && lowNotes && asTheChain && std::abs (low - 33.0) < 0.5 && mid > low + 0.3 && high > mid + 2.0,
               "amp reverb: the drip: through the short spring a 400 Hz sound lands after " + num (low) + " ms, 2 kHz after " + num (mid) + " and 3.2 kHz after " + num (high)
               + ", each where its chain of " + std::to_string ((int) std::lround (springSeconds[0] * sectionsPerSecond)) + " sections says, and a section holds a sound longest at the transition frequency ("
               + num (st.holds (wc) / st.holds (0.01), 0) + " times as long as a low note)");
    }

    // ---- on the amp ----
    for (double rate : { 96000.0, 48000.0 })
    {
        const std::string at = rate > 50000.0 ? "96 kHz" : "48 kHz";
        // One second of two notes, then five of silence.
        std::vector<float> x = sine (250.0, 6.0, 0.05, rate);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = i < (size_t) rate ? x[i] + 0.02f * (float) std::sin (2.0 * pi * 750.0 * (double) i / rate) : 0.0f;

        auto plainAmp = makeEffect ("amp");
        plainAmp->prepare (rate, 64);
        plainAmp->reset();
        const auto plain = run (*plainAmp, x);

        // At 1: the amp as before, sample for sample; and it has no tail to ring out.
        auto one = amp (rate, 1.0f);
        const bool noTail = ! one->hasTail() && amp (rate, 1.5f)->hasTail() && one->sideRule() == Effect::SideRule::ends && amp (rate, 4.0f)->sideRule() == Effect::SideRule::ends;
        check (run (*one, x) == plain && noTail,
               "amp reverb: at 1 the amp is the amp of before, sample for sample, and has no tail; turned up it counts as an effect with a tail, and a stereo effect's side signal still ends at it (" + at + ")");

        // Turned up: the note rings on after it stops, more at 7 than at 3, and nothing is broken.
        const auto three = run (*amp (rate, 3.0f), x), seven = run (*amp (rate, 7.0f), x);
        const size_t after = (size_t) (1.3 * rate);
        const double note = rms (std::vector<float> (plain.begin() + (long) (0.5 * rate), plain.begin() + (long) rate));
        const auto tail = [&] (const std::vector<float>& y) { return rms (std::vector<float> (y.begin() + (long) after, y.begin() + (long) (after + 0.5 * rate))); };
        bool finite = true;
        for (float v : seven) finite = finite && std::isfinite (v);
        check (finite && tail (plain) < 1.0e-6 && tail (three) > note * 0.003 && tail (seven) > tail (three) * 2.0 && tail (seven) < note * 2.0,
               "amp reverb: turned up, a note rings on after it stops: half a second later " + num (db (tail (three) / note)) + " dB under the note at Reverb 3 and "
               + num (db (tail (seven) / note)) + " dB at 7 (" + at + ")");

        // The Vibrato comes after the reverb, as in the amp: with both on, the tail itself pulses.
        {
            const auto both = run (*amp (rate, 7.0f, true, 10.0f), x);
            const auto e = pieces (std::vector<float> (both.begin() + (long) (1.5 * rate), both.begin() + (long) (3.0 * rate)), rate, 4.0);
            const auto s = pieces (std::vector<float> (seven.begin() + (long) (1.5 * rate), seven.begin() + (long) (3.0 * rate)), rate, 4.0);
            double deepest = 1.0;
            for (size_t i = 0; i < e.size(); ++i) deepest = std::min (deepest, e[i] / std::max (s[i], 1.0e-12));
            check (deepest < 0.1, "amp reverb: the Vibrato works on the reverb's tail too (it comes after the reverb, as in the amp): the tail dips " + num (-db (deepest), 0) + " dB at each pulse (" + at + ")");
        }

        // Turned back to 1 while it rings: no click, and soon the amp is the amp of before to the sample; the springs
        // start empty when it is turned up again.
        {
            auto fx = amp (rate, 6.0f);
            std::vector<float> y = sine (250.0, 3.0, 0.05, rate);
            const auto steadyPlain = run (*plainAmp, y);
            const size_t offAt = (size_t) (1.5 * rate) / 64 * 64;
            for (size_t i = 0; i + 64 <= y.size(); i += 64)
            {
                if (i == offAt) fx->setParam ("reverb", 1.0f);
                float* c[1] { y.data() + i };
                fx->process (c, 1, 64);
            }
            float biggest = 0.0f, steady = 0.0f;
            for (size_t i = (size_t) rate; i < y.size() / 64 * 64; ++i)
            {
                const float step = std::abs (y[i] - y[i - 1]);
                auto& most = i > offAt - 64 && i < offAt + (size_t) (0.2 * rate) ? biggest : steady;
                most = std::max (most, step);
            }
            // plainAmp has by now run two sounds; a fresh one gives the steady note's samples to compare with.
            auto fresh = makeEffect ("amp");
            fresh->prepare (rate, 64);
            fresh->reset();
            const auto want = run (*fresh, sine (250.0, 3.0, 0.05, rate));
            bool same = true;
            for (size_t i = (size_t) (2.0 * rate); i < y.size() / 64 * 64; ++i)
                same = same && y[i] == want[i];
            check (same && biggest <= steady * 1.2f,
                   "amp reverb: turned back to 1 while it rings it goes without a click, and half a second later the amp is the amp of before, sample for sample (" + at + ")");
            (void) steadyPlain;
        }

        // Its tail alone can be started afresh (a chain coming back after it was held silent): then silence in is silence out.
        {
            auto fx = amp (rate, 8.0f);
            run (*fx, sine (250.0, 1.0, 0.05, rate));
            const auto ringing = run (*fx, std::vector<float> ((size_t) (0.5 * rate), 0.0f));
            fx->restartTail();
            const auto cleared = run (*fx, std::vector<float> ((size_t) (0.5 * rate), 0.0f));
            double left = 0.0;
            for (size_t i = (size_t) (0.25 * rate); i < cleared.size(); ++i) left = std::max (left, (double) std::abs (cleared[i]));
            check (rms (ringing, (size_t) (0.25 * rate)) > 1.0e-4 && left < 1.0e-6,
                   "amp reverb: its springs can be started afresh by themselves (a chain let go after it was held silent): what rang is gone (" + at + ")");
        }

        // Ringing out on silence (what a changed chain does with its old row, from the amp on, for seconds): the model
        // rests while the springs ring, and wakes where it was at the next note; the sound is the sound of a model that
        // never rested to a millionth. At 1 it never rests (review, 1 Jan 2027: two models at once on every song change).
        {
            std::vector<float> y = sine (250.0, 0.5, 0.05, rate);
            y.resize ((size_t) (2.5 * rate), 0.0f);
            const auto again = sine (330.0, 0.5, 0.05, rate);
            y.insert (y.end(), again.begin(), again.end());
            const size_t restBy = (size_t) (0.9 * rate), wakeAt = (size_t) (2.5 * rate);

            const auto play = [&] (float reverbKnob, bool mayRest, bool& rested, bool& awake, double& seconds)
            {
                auto fx = amp (rate, reverbKnob);
                auto* nam = dynamic_cast<NamAmp*> (fx.get());
                nam->letModelRest (mayRest);
                auto out = y;
                rested = false;
                awake = true;
                seconds = 0.0;
                for (size_t i = 0; i + 64 <= out.size(); i += 64)
                {
                    float* c[1] { out.data() + i };
                    const auto t0 = std::chrono::steady_clock::now();
                    fx->process (c, 1, 64);
                    if (i >= restBy && i + 64 <= wakeAt)
                    {
                        seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                        rested = rested || nam->modelResting();
                    }
                    if (i >= wakeAt)
                        awake = awake && ! nam->modelResting();
                }
                return out;
            };
            bool restedOne, awakeOne, restedUp, awakeUp, restedNever, awakeNever;
            double tOne, tUp, tNever;
            play (1.0f, true, restedOne, awakeOne, tOne);
            const auto up = play (6.0f, true, restedUp, awakeUp, tUp);
            const auto never = play (6.0f, false, restedNever, awakeNever, tNever);
            double apart = 0.0;
            for (size_t i = 0; i < up.size() / 64 * 64; ++i) apart = std::max (apart, (double) std::abs (up[i] - never[i]));
            check (! restedOne && restedUp && awakeUp && ! restedNever && apart < 1.0e-5 && tUp < 0.5 * tNever,
                   "amp reverb: turned up and fed only silence, the model rests while the springs ring (" + num (100.0 * tUp / std::max (tNever, 1.0e-9), 0)
                   + "% of the work of one that never rests) and wakes at the next note, the sound within " + num (apart * 1.0e6, 2)
                   + " millionths of it; at 1 it never rests (" + at + ")");
        }
    }

    // ---- what it costs: timed by itself on noise at 96 kHz ----
    {
        constexpr double rate = 96000.0, seconds = 4.0;
        Reverb r;
        r.prepare (rate);
        std::mt19937 random (5);
        std::uniform_real_distribution<float> u (-0.2f, 0.2f);
        std::vector<float> noise ((size_t) (rate * seconds));
        for (auto& v : noise) v = u (random);
        double best = 1.0e9;
        for (int go = 0; go < 5; ++go)
        {
            auto y = noise;
            const auto t0 = std::chrono::steady_clock::now();
            for (size_t i = 0; i + 64 <= y.size(); i += 64)
                r.run (y.data() + i, 64, 5.0f);
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
        }
        const double share = best / seconds * 100.0;
        check (share < 3.0, "amp reverb: the springs, the send and the return take " + num (share, 2) + "% of a block at 96 kHz (under 3%)");
    }
}

} // namespace gigrig::fx
