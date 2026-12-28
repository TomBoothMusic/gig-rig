// Runs the noise snare or the chord bass over one of Tom's recordings and prints, as short text, what it did
// and how late. Plain C++ and g++ only, so it builds on the rig computer too (build.sh). Not part of the app.
//
//   bench snare <raw.wav> [id=value ...] [ingain=dB]
//   bench chord <raw.wav> [id=value ...] [ingain=dB]
#include "wav.h"
#include "effects/noisesnare/NoiseSnare.h"
#include "effects/chordbass/ChordBass.h"
#include "effects/chordbass/LowestNote.h"
#include "effects/classicverb/ClassicReverb.h"
#include "effects/hall/HallReverb.h"
#include "effects/plate/PlateReverb.h"
#include "effects/steelplate/SteelPlate.h"
#include "effects/room/RoomReverb.h"
#include "effects/sat/Saturator.h"
#include "effects/dyndelay/DynDelay.h"
#include "effects/tapeecho/TapeEcho.h"
#include "effects/delayproc/DelayProcessor.h"
#include "effects/drumecho/DrumEcho.h"
#include "effects/tubedelay/TubeDelay.h"
#include "effects/deluxedelay/DeluxeDelay.h"
#include "effects/spatialchorus/SpatialChorus.h"
#include "effects/mixer/MixerBlocks.h"
#include "effects/buscomp/BusComp.h"
#include "effects/la2a/OptoComp.h"
#include "effects/consoleeq/ConsoleEq.h"
#include "effects/programeq/ProgramEq.h"
#include "effects/mseq/MidSideEq.h"
#include "effects/inflate/Inflator.h"
#include "effects/masterlimit/MasterLimiter.h"
#include "effects/cleancomp/CleanComp.h"
#include "effects/air/AirLift.h"
#include "effects/clipper/Clipper.h"
#include "Loudness.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

using namespace gigrig::fx;

namespace
{
    // Onsets: energy above 400 Hz over 2 ms jumping 9 dB over its quietest of the last 30 ms, 60 ms apart at least.
    std::vector<size_t> onsets (const std::vector<float>& x, double rate)
    {
        std::vector<double> env (x.size());
        double hp = 0, prev = 0, e = 0;
        const double a = std::exp (-2 * M_PI * 400 / rate), ea = std::exp (-1 / (0.002 * rate));
        for (size_t i = 0; i < x.size(); ++i) { hp = a * (hp + x[i] - prev); prev = x[i]; e = ea * e + (1 - ea) * hp * hp; env[i] = e; }
        std::vector<size_t> out;
        const size_t look = (size_t) (0.03 * rate), gap = (size_t) (0.06 * rate);
        size_t last = 0;
        for (size_t i = look; i < x.size(); i += 8)
        {
            double mn = 1e30;
            for (size_t j = i - look; j < i; j += 8) mn = std::min (mn, env[j]);
            if (env[i] > 8 * mn && env[i] > 1e-10 && (out.empty() || i - last > gap)) { out.push_back (i); last = i; }
        }
        return out;
    }

    // Strength (dB) of 400 Hz to 5 kHz over 5 ms starting at sample i.
    struct Band { std::vector<float> y; };
    Band strings (const std::vector<float>& x, double rate)
    {
        Biquad lo, hi; lo.highPass (rate, 400.0); hi.lowPass (rate, 5000.0);
        Band b; b.y.resize (x.size());
        for (size_t i = 0; i < x.size(); ++i) b.y[i] = hi.run (lo.run (x[i], 0), 0);
        return b;
    }
    double dbAt (const std::vector<float>& y, size_t i, size_t len)
    {
        double s = 0; size_t n = 0;
        for (size_t k = i; k < std::min (y.size(), i + len); ++k, ++n) s += (double) y[k] * y[k];
        return 10 * std::log10 (std::max (1e-14, s / std::max<size_t> (n, 1)));
    }
    const char* noteName (double hz)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        static char buf[16];
        if (hz <= 0) return "-";
        const int m = (int) std::lround (69 + 12 * std::log2 (hz / 440.0));
        snprintf (buf, sizeof buf, "%s%d", names[((m % 12) + 12) % 12], m / 12 - 1);
        return buf;
    }
    // How noise-like the strings' part is over 'len' samples from i: spectral flatness (1 = white noise, near 0 =
    // a few clear tones) of the bins from 400 Hz to 5 kHz.
    double flatness (const std::vector<float>& x, size_t i, size_t len, double rate)
    {
        const int lo = (int) std::ceil (400.0 * len / rate), hi = (int) (5000.0 * len / rate);
        double logSum = 0, sum = 0; int n = 0;
        for (int b = lo; b <= hi; ++b)
        {
            double re = 0, im = 0;
            for (size_t k = 0; k < len && i + k < x.size(); ++k)
            {
                const double w = 0.5 - 0.5 * std::cos (2 * M_PI * k / len), ph = 2 * M_PI * b * k / len;
                re += w * x[i + k] * std::cos (ph); im -= w * x[i + k] * std::sin (ph);
            }
            const double p = re * re + im * im + 1e-20;
            logSum += std::log (p); sum += p; ++n;
        }
        return std::exp (logSum / n) / (sum / n);
    }
    // How periodic the sound is over 'len' from i: the best normalised autocorrelation for periods of 2 to 14 ms.
    double periodic (const std::vector<float>& x, size_t i, size_t len, double rate)
    {
        double best = 0;
        for (size_t lag = (size_t) (0.002 * rate); lag <= (size_t) (0.014 * rate); ++lag)
        {
            double c = 0, a = 0, b = 0;
            for (size_t k = 0; k < len && i + k + lag < x.size(); ++k) { c += x[i + k] * x[i + k + lag]; a += x[i + k] * x[i + k]; b += x[i + k + lag] * x[i + k + lag]; }
            if (a > 0 && b > 0) best = std::max (best, c / std::sqrt (a * b));
        }
        return best;
    }
    double median (std::vector<double> v) { if (v.empty()) return -1; std::sort (v.begin(), v.end()); return v[v.size() / 2]; }
}

namespace
{
    /** bench render <in.wav> <out.wav> <classicverb|hall|plate|steelplate|room|sat|dyndelay|tapeecho|delayproc|drumecho|tubedelay|deluxedelay|spatialchorus> [id=value ...] [ingain=dB] [outgain=dB]:
        a take through one reverb as the rig plays it (mono reverb, plus its Width side signal), written as a stereo
        float file, left = mono + side, right = mono - side. For listening pages; changes nothing in the app. */
    int render (int argc, char** argv)
    {
        if (argc < 5) { printf ("bench render <in.wav> <out.wav> <classicverb|hall|plate|room|sat> [id=value ...]\n"); return 1; }
        std::vector<float> x; double rate = 48000;
        if (! readWav (argv[2], x, rate)) { printf ("cannot read %s\n", argv[2]); return 1; }
        const std::string type = argv[4];
        std::unique_ptr<Effect> fx;
        if (type == "classicverb") fx = std::make_unique<ClassicReverb>();
        else if (type == "hall") fx = std::make_unique<HallReverb>();
        else if (type == "plate") fx = std::make_unique<PlateReverb>();
        else if (type == "steelplate") fx = std::make_unique<SteelPlate>();
        else if (type == "room") fx = std::make_unique<RoomReverb>();
        else if (type == "sat") fx = std::make_unique<Saturator>();
        else if (type == "dyndelay") fx = std::make_unique<DynDelay>();
        else if (type == "tapeecho") fx = std::make_unique<TapeEcho>();
        else if (type == "delayproc") fx = std::make_unique<DelayProcessor>();
        else if (type == "drumecho") fx = std::make_unique<DrumEcho>();
        else if (type == "tubedelay") fx = std::make_unique<TubeDelay>();
        else if (type == "deluxedelay") fx = std::make_unique<DeluxeDelay>();
        else if (type == "spatialchorus") fx = std::make_unique<SpatialChorus>();
        else { printf ("no such reverb %s\n", type.c_str()); return 1; }
        float ingain = 1.0f, outgain = 1.0f;
        for (int i = 5; i < argc; ++i)
        {
            const std::string a = argv[i]; const auto e = a.find ('=');
            if (e == std::string::npos) continue;
            const std::string k = a.substr (0, e); const float v = std::stof (a.substr (e + 1));
            if (k == "ingain") ingain = std::pow (10.0f, v / 20.0f);
            else if (k == "outgain") outgain = std::pow (10.0f, v / 20.0f);
            else if (! fx->setParam (k, v)) printf ("(no setting %s)\n", a.c_str());
        }
        for (auto& v : x) v *= ingain;
        x.resize (x.size() + (size_t) (6.0 * rate), 0.0f);          // room for the tail
        fx->prepare (rate, 64);
        { std::vector<float> quiet (64, 0.0f); float* q[1] = { quiet.data() }; for (int i = 0; i < (int) (rate / 64); ++i) { std::fill (quiet.begin(), quiet.end(), 0.0f); fx->process (q, 1, 64); } fx->reset(); }
        std::vector<std::vector<float>> out (2, std::vector<float> (x.size(), 0.0f));
        float top = 0.0f;
        for (size_t i = 0; i + 64 <= x.size(); i += 64)
        {
            float buf[64]; std::copy (&x[i], &x[i] + 64, buf); float* chs[1] = { buf };
            fx->process (chs, 1, 64);
            const float* side = fx->side();
            for (int k = 0; k < 64; ++k)
            {
                const float s = side != nullptr ? side[k] : 0.0f;
                out[0][i + k] = outgain * (buf[k] + s);
                out[1][i + k] = outgain * (buf[k] - s);
                top = std::max ({ top, std::abs (out[0][i + k]), std::abs (out[1][i + k]) });
            }
        }
        writeWav (argv[3], out, rate);
        printf ("%s -> %s through %s: %.1f s, peak %.1f dB\n", argv[2], argv[3], type.c_str(), x.size() / rate, 20.0 * std::log10 (std::max (top, 1.0e-9f)));
        return 0;
    }
}

namespace
{
    /** bench master <in.wav> <out.wav> [block.id=value ...] [off=block,block] [on=block] [only=block,block] [ingain=dB] [match=LUFS]:
        a stereo mix (a recording mix's file, or any two-channel WAV) through the recording mix's master chain, both sides at
        once, in the rig's working order (recRunOrder in src/Mixer.h), starting from the rig's own starting settings
        (defaultRecordModel in src/Mixer.cpp: keep the two in step). Blocks: eq ms comp1 comp2 console program bus opto sat air inflate clip limit.
        Prints the loudness (LUFS, as the rig's meter) and peak before and after. match= turns the result to that loudness, for a
        fair A/B by ear. Changes nothing in the app. */
    int master (int argc, char** argv)
    {
        if (argc < 4) { printf ("bench master <in.wav> <out.wav> [block.id=value ...]\n"); return 1; }
        std::vector<float> l, r; double rate = 48000;
        if (! readWav (argv[2], l, rate, 0)) { printf ("cannot read %s\n", argv[2]); return 1; }
        if (! readWav (argv[2], r, rate, 1)) r = l;

        struct Block { std::string name; std::unique_ptr<Effect> fx; bool on; };
        std::vector<Block> chain;
        auto add = [&] (const char* name, std::unique_ptr<Effect> fx, bool on, std::vector<std::pair<const char*, float>> set)
        {
            for (auto& [k, v] : set) fx->setParam (k, v);
            chain.push_back ({ name, std::move (fx), on });
        };
        // The rig's working order and starting settings (src/Mixer.h recRunOrder, src/Mixer.cpp defaultRecordModel).
        add ("eq", std::make_unique<MixEq>(), true, {});
        add ("ms", std::make_unique<MidSideEq>(), true, { { "b2on", 1 }, { "b2type", 3 }, { "b2st", 4 }, { "b2f", 120 }, { "b2q", 0.71f },
                                                          { "b5on", 1 }, { "b5type", 2 }, { "b5st", 4 }, { "b5f", 8000 }, { "b5g", 1.5f } });
        add ("comp1", std::make_unique<CleanComp>(), true, { { "threshold", -18 }, { "crest", 3 }, { "knee", 6 }, { "ratio", 2 },
                                                            { "attack", 1 }, { "relpeak", 40 }, { "relrms", 200 } });
        add ("comp2", std::make_unique<CleanComp>(), true, { { "threshold", -24 }, { "crest", 8 }, { "knee", 9 }, { "ratio", 1.5f },
                                                            { "attack", 30 }, { "relpeak", 100 }, { "relrms", 600 } });
        add ("console", std::make_unique<ConsoleEq>(), false, {});
        add ("program", std::make_unique<ProgramEq>(), false, {});
        add ("bus", std::make_unique<BusComp>(), false, { { "threshold", -16 }, { "ratio", 0 }, { "attack", 5 }, { "release", 4 } });
        add ("opto", std::make_unique<OptoComp>(), false, { { "reduction", 30 } });
        add ("sat", std::make_unique<Saturator>(), false, { { "b1type", 0 }, { "b1drive", 2 }, { "b1mix", 50 } });
        add ("air", std::make_unique<AirLift>(), false, { { "mid", 20 }, { "high", 20 } });
        add ("inflate", std::make_unique<Inflator>(), false, { { "effect", 40 }, { "curve", 0 } });
        add ("clip", std::make_unique<Clipper>(), false, { { "ceiling", -2 }, { "knee", 30 } });
        add ("limit", std::make_unique<MasterLimiter>(), true, { { "threshold", -9 }, { "ceiling", -1 }, { "release", 100 }, { "auto", 1 } });

        float ingain = 1.0f; double match = 0.0;
        auto names = [] (const std::string& list) { std::vector<std::string> out; size_t a = 0; while (a <= list.size()) { const auto b = list.find (',', a); out.push_back (list.substr (a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; } return out; };
        for (int i = 4; i < argc; ++i)
        {
            const std::string a = argv[i]; const auto e = a.find ('=');
            if (e == std::string::npos) continue;
            const std::string k = a.substr (0, e), v = a.substr (e + 1);
            if (k == "ingain") { ingain = std::pow (10.0f, std::stof (v) / 20.0f); continue; }
            if (k == "match") { match = std::stod (v); continue; }
            if (k == "off" || k == "on" || k == "only")
            {
                const auto list = names (v);
                for (auto& b : chain)
                {
                    const bool named = std::find (list.begin(), list.end(), b.name) != list.end();
                    if (k == "only") b.on = named; else if (named) b.on = k == "on";
                }
                continue;
            }
            const auto dot = k.find ('.');
            bool done = false;
            for (auto& b : chain)
                if (dot != std::string::npos && b.name == k.substr (0, dot))
                    done = b.fx->setParam (k.substr (dot + 1), std::stof (v));
            if (! done) printf ("(no setting %s)\n", a.c_str());
        }

        for (auto& b : chain) b.fx->prepare (rate, 64);
        for (size_t i = 0; i < l.size(); ++i) { l[i] *= ingain; r[i] *= ingain; }

        gigrig::LoudnessMeter before, after;
        before.prepare (rate); after.prepare (rate);
        before.add (l.data(), r.data(), (int) l.size()); before.poll();
        float topIn = 0.0f; for (size_t i = 0; i < l.size(); ++i) topIn = std::max ({ topIn, std::abs (l[i]), std::abs (r[i]) });

        std::vector<std::vector<float>> out (2);
        out[0] = l; out[1] = r;
        std::vector<float> lowest (chain.size(), 0.0f);
        for (size_t at = 0; at < l.size(); at += 64)
        {
            const int n = (int) std::min<size_t> (64, l.size() - at);
            float* chs[2] = { out[0].data() + at, out[1].data() + at };
            for (size_t k = 0; k < chain.size(); ++k)
                if (chain[k].on)
                {
                    chain[k].fx->process (chs, 2, n);
                    if (chain[k].fx->hasMeter()) lowest[k] = std::min (lowest[k], chain[k].fx->meterValue());
                }
        }
        after.add (out[0].data(), out[1].data(), (int) l.size()); after.poll();
        double lufs = after.reading().integrated;
        if (match != 0.0)
        {
            const float g = (float) std::pow (10.0, (match - lufs) / 20.0);
            for (auto& c : out) for (auto& v : c) v *= g;
            gigrig::LoudnessMeter m2; m2.prepare (rate); m2.add (out[0].data(), out[1].data(), (int) l.size()); m2.poll(); lufs = m2.reading().integrated;
        }
        float top = 0.0f; for (auto& c : out) for (auto v : c) top = std::max (top, std::abs (v));
        writeWav (argv[3], out, rate);
        printf ("%s -> %s: %.1f s. Before: %.1f LUFS, peak %.1f dB. After: %.1f LUFS, peak %.1f dB. Blocks on:", argv[2], argv[3], l.size() / rate,
                before.reading().integrated, 20.0 * std::log10 (std::max (topIn, 1.0e-9f)), lufs, 20.0 * std::log10 (std::max (top, 1.0e-9f)));
        for (size_t k = 0; k < chain.size(); ++k)
            if (chain[k].on) printf (" %s%s", chain[k].name.c_str(), chain[k].fx->hasMeter() ? (" (" + std::to_string ((int) std::lround (lowest[k])) + " dB most)").c_str() : "");
        printf ("\n");
        return 0;
    }
}

int main (int argc, char** argv)
{
    if (argc >= 2 && std::string (argv[1]) == "render") return render (argc, argv);
    if (argc >= 2 && std::string (argv[1]) == "master") return master (argc, argv);
    if (argc < 3) { printf ("bench snare|chord <wav> [id=value ...], or bench render <in.wav> <out.wav> <reverb> [id=value ...]\n"); return 1; }
    const std::string what = argv[1];
    std::vector<float> x; double rate = 48000;
    if (! readWav (argv[2], x, rate)) { printf ("cannot read %s\n", argv[2]); return 1; }

    std::unique_ptr<Effect> fx;
    if (what == "snare" || what == "features") fx = std::make_unique<NoiseSnare>(); else fx = std::make_unique<ChordBass>();
    float ingain = 1.0f;
    std::string settings;
    std::vector<std::pair<double, double>> strumSpans;     // strums=a-b,c-d: stretches with no muted hits in them
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i]; const auto e = a.find ('=');
        if (e == std::string::npos) continue;
        const std::string k = a.substr (0, e), v = a.substr (e + 1);
        if (k == "window") noisesnare::MutedHits::benchWindowSeconds = std::stod (v) / 1000.0;
        else if (k == "rest") noisesnare::MutedHits::benchRestSeconds = std::stod (v) / 1000.0;
        else if (k == "strums")
            for (size_t p = 0; p < v.size();)
            {
                const auto c = v.find (',', p); const std::string span = v.substr (p, c == std::string::npos ? std::string::npos : c - p);
                const auto d = span.find ('-'); strumSpans.push_back ({ std::stod (span.substr (0, d)), std::stod (span.substr (d + 1)) });
                if (c == std::string::npos) break; p = c + 1;
            }
    }
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i]; const auto e = a.find ('=');
        if (e == std::string::npos) continue;
        if (a.substr (0, e) == "window" || a.substr (0, e) == "rest" || a.substr (0, e) == "strums") { settings += a + " "; continue; }
        if (a.substr (0, e) == "ingain") ingain = std::pow (10.0f, std::stof (a.substr (e + 1)) / 20.0f);
        else if (! fx->setParam (a.substr (0, e), std::stof (a.substr (e + 1)))) printf ("(no setting %s)\n", a.c_str());
        settings += a + " ";
    }
    for (auto& v : x) v *= ingain;

    fx->prepare (rate, 64);
    // Let every setting glide to where it was asked for before the take starts.
    { std::vector<float> quiet (64, 0.0f); float* q[1] = { quiet.data() }; for (int i = 0; i < (int) (rate / 64); ++i) { std::fill (quiet.begin(), quiet.end(), 0.0f); fx->process (q, 1, 64); } fx->reset(); }

    std::vector<float> y (x.size(), 0.0f);
    const bool snare = what == "snare" || what == "features", features = what == "features";
    // For the chord bass, the finder's note is followed through a LowestNote of its own with the same settings.
    chordbass::LowestNote ln; std::vector<float> lnOut (64);
    if (! snare)
    {
        chordbass::FindSettings f;
        auto v = [&] (const char* id) { return fx->getParam (fx->paramIndex (id)); };
        f.lowHz = v ("low"); f.highHz = v ("high"); f.floorDb = v ("floor"); f.holdDb = v ("hold");
        f.pure = 0.01 * v ("pure"); f.clean = 0.01 * v ("clean"); f.stay = v ("stay") > 0.5f; f.quietDb = v ("gateDb");
        if (fx->paramIndex ("tilt") >= 0) f.tiltDb = v ("tilt");
        ln.prepare (rate); ln.set (f);
    }
    struct Change { size_t at; double hz; };
    std::vector<Change> changes; double held = 0;
    for (size_t i = 0; i + 64 <= x.size(); i += 64)
    {
        float buf[64]; std::copy (&x[i], &x[i] + 64, buf); float* chs[1] = { buf };
        fx->process (chs, 1, 64);
        for (int k = 0; k < 64; ++k) y[i + k] = snare ? buf[k] - x[i + k] : buf[k];
        if (! snare)
        {
            ln.process (&x[i], lnOut.data(), 64);
            const double hz = ln.noteHz();
            if (std::abs (hz - held) > 0.03 * std::max (hz, held)) { changes.push_back ({ i, hz }); held = hz; }
        }
    }

    const auto on = onsets (x, rate);
    const auto band = strings (x, rate);
    printf ("%s on %s: %.1f s at %.0f Hz, settings: %s\n", what.c_str(), argv[2], x.size() / rate, rate, settings.c_str());

    if (snare)
    {
        // Every onset: how hard, how far its strings' sound has died 15 / 30 / 45 ms on, and whether (and how late) a burst came.
        printf (features ? "  time    peak  die15 die30 die45  flat0 flat5 flat10  per0 per10  hi/lo   burst\n" : "  time    peak  die15 die30 die45   burst\n");
        std::vector<double> waits; int fired = 0, stray = 0;
        size_t next = 0;
        for (size_t n = 0; n < on.size(); ++n)
        {
            const size_t o = on[n], end = n + 1 < on.size() ? std::min (on[n + 1], o + (size_t) (0.12 * rate)) : o + (size_t) (0.12 * rate);
            double peak = 0; for (size_t k = o; k < std::min (x.size(), o + (size_t) (0.02 * rate)); ++k) peak = std::max (peak, (double) std::abs (x[k]));
            const size_t w = (size_t) (0.005 * rate);
            const double d0 = dbAt (band.y, o, w), d15 = dbAt (band.y, o + (size_t) (0.015 * rate), w) - d0,
                         d30 = dbAt (band.y, o + (size_t) (0.030 * rate), w) - d0, d45 = dbAt (band.y, o + (size_t) (0.045 * rate), w) - d0;
            double wait = -1000;
            for (size_t k = o > (size_t) (0.005 * rate) ? o - (size_t) (0.005 * rate) : 0; k < std::min (end, y.size()); ++k)
                if (y[k] != 0.0f && (k == 0 || y[k - 1] == 0.0f)) { wait = 1000.0 * ((double) k - (double) o) / rate; break; }
            if (wait > -100) { ++fired; waits.push_back (wait); }
            if (features)
            {
                const size_t fl = (size_t) (0.010 * rate);
                const double f0 = flatness (band.y, o, fl, rate), f5 = flatness (band.y, o + fl / 2, fl, rate), f10 = flatness (band.y, o + fl, fl, rate);
                const double p0 = periodic (x, o, (size_t) (0.010 * rate), rate), p10 = periodic (x, o + (size_t) (0.010 * rate), (size_t) (0.010 * rate), rate);
                // brightness: 2 to 5 kHz against 400 Hz to 2 kHz over the first 10 ms
                Biquad a, b2, c; a.highPass (rate, 2000.0); b2.highPass (rate, 400.0); c.lowPass (rate, 2000.0);
                double eh = 0, el = 0; for (size_t k = o > 200 ? o - 200 : 0; k < std::min (x.size(), o + fl); ++k) { const float h = a.run (x[k], 0), l = c.run (b2.run (x[k], 0), 0); if (k >= o) { eh += h * h; el += l * l; } }
                printf ("%7.3f %6.1f %5.1f %5.1f %5.1f  %5.3f %5.3f %5.3f  %4.2f %4.2f %6.1f   %s\n", o / rate, 20 * std::log10 (std::max (peak, 1e-9)), d15, d30, d45,
                        f0, f5, f10, p0, p10, 10 * std::log10 ((eh + 1e-20) / (el + 1e-20)), wait > -6 ? (std::to_string ((int) std::lround (wait)) + " ms").c_str() : "-");
            }
            else
            printf ("%7.3f %6.1f %5.1f %5.1f %5.1f   %s\n", o / rate, 20 * std::log10 (std::max (peak, 1e-9)), d15, d30, d45,
                    wait > -6 ? (std::to_string ((int) std::lround (wait)) + " ms").c_str() : "-");
            (void) next;
        }
        // Bursts that started away from any onset.
        for (size_t k = 1; k < y.size(); ++k)
            if (y[k] != 0.0f && y[k - 1] == 0.0f)
            {
                bool near = false;
                for (size_t o : on) if (k + (size_t) (0.005 * rate) >= o && k < o + (size_t) (0.12 * rate)) { near = true; break; }
                if (! near) { ++stray; printf ("  burst with no onset at %.3f\n", k / rate); }
            }
        if (! strumSpans.empty())
        {
            int inStrums = 0, elsewhere = 0;
            size_t lastSound = 0; const size_t quietGap = (size_t) (0.02 * rate);
            for (size_t k = 1; k < y.size(); ++k)
                if (y[k] != 0.0f && (k - lastSound > quietGap || lastSound == 0) && (lastSound = k, true))
                {
                    bool in = false; for (auto& sp : strumSpans) in = in || (k / rate >= sp.first && k / rate < sp.second);
                    (in ? inStrums : elsewhere)++;
                }
                else if (y[k] != 0.0f) lastSound = k;
            printf ("bursts in the strum stretches %d, elsewhere %d\n", inStrums, elsewhere);
        }
        printf ("onsets %zu, bursts on them %d, stray bursts %d, wait median %.1f ms, min %.1f, max %.1f; effect says: %s\n",
                on.size(), fired, stray, median (waits), waits.empty() ? -1 : *std::min_element (waits.begin(), waits.end()),
                waits.empty() ? -1 : *std::max_element (waits.begin(), waits.end()), fx->status().c_str());
    }
    else
    {
        // Every change of the bass note, the onset before it and the wait; then how soon the bass itself sounded.
        std::vector<double> waits;
        for (const auto& c : changes)
        {
            double o = -1; for (size_t s : on) if (s <= c.at && c.at - s < (size_t) (0.4 * rate)) o = s / rate;
            const double wait = o >= 0 ? 1000.0 * (c.at / rate - o) : -1;
            if (c.hz > 0 && wait >= 0) waits.push_back (wait);
            // the bass's level 30 ms after the change against 150 ms after
            printf ("%8.3f  %-4s %6.1f Hz  onset %7.3f  wait %4.0f ms\n", c.at / rate, noteName (c.hz), c.hz, o, wait);
        }
        int taken = 0; for (auto& c : changes) taken += c.hz > 0;
        // Quick corrections: a note taken and, within a quarter of a second, swapped for a lower one (the fifth or
        // third first, then the root): what Tom hears as jumping.
        int quick = 0;
        for (size_t k = 0; k + 1 < changes.size(); ++k)
        {
            size_t j = k + 1; if (changes[j].hz <= 0 && j + 1 < changes.size()) ++j;
            if (changes[k].hz > 0 && changes[j].hz > 0 && changes[j].hz < 0.97 * changes[k].hz && changes[j].at - changes[k].at < (size_t) (0.25 * rate)) ++quick;
        }
        printf ("quick corrections (a note, then a lower one within 0.25 s): %d\n", quick);
        printf ("notes taken %d, let go %zu, wait median %.1f ms; onsets %zu\n", taken, changes.size() - taken, median (waits), on.size());
    }
}
