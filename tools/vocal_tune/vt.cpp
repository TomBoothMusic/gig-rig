// Runs the vocal tuning (src/tune/VocalTune.*) over a raw vocal file, as the rig's Tune page would, and prints
// what it found and did. Plain C++ and g++ only (build.sh), so it builds on the rig computer too. Not part of the app.
//
//   vt <raw.wav> <tuned.wav> [key=B] [scale=major|minor|chromatic] [ref=<cents>|auto] [amount=%] [speed=%] [tol=cents]
//      [s1=<ms>,<amount>] [s2=...] [s3=...] [s1=off] [lines=<file.csv>] [from=<s>] [to=<s>]
// With no key the key found is used. lines= writes frame time, pitch, tuned pitch, voiced, level. With VT_NOTES=1 in front it
// also lists every note found: its time, centre, level, shiver, voice or steady instrument, and how far it was moved.
#include "wav.h"
#include "tune/VocalTune.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace gigrig::tune;

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "vt <raw.wav> <tuned.wav> [settings]\n"); return 1; }
    std::vector<float> x; double rate = 0;
    if (! readWav (argv[1], x, rate)) { std::fprintf (stderr, "cannot read %s\n", argv[1]); return 1; }

    double from = 0, to = (double) x.size() / rate;
    std::string lines; bool keyGiven = false, refGiven = false;
    Settings s;
    for (int i = 3; i < argc; ++i)
    {
        std::string a = argv[i]; auto eq = a.find ('='); if (eq == std::string::npos) continue;
        std::string k = a.substr (0, eq), v = a.substr (eq + 1);
        if (k == "key") { for (int n = 0; n < 12; ++n) if (keyNames()[n] == v) s.key = n; keyGiven = true; }
        else if (k == "scale") s.scale = v == "minor" ? 1 : v == "chromatic" ? 2 : 0;
        else if (k == "ref") { if (v != "auto") { s.refCents = std::atof (v.c_str()); refGiven = true; } }
        else if (k == "amount") s.amount = std::atof (v.c_str());
        else if (k == "speed") s.speed = std::atof (v.c_str());
        else if (k == "tol") s.tolCents = std::atof (v.c_str());
        else if (k == "reach") s.reachCents = std::atof (v.c_str());
        else if (k == "lines") lines = v;
        else if (k == "from") from = std::atof (v.c_str());
        else if (k == "to") to = std::atof (v.c_str());
        else if (k.size() == 2 && k[0] == 's' && k[1] >= '1' && k[1] <= '3')
        {
            auto& st = s.stages[(size_t) (k[1] - '1')];
            if (v == "off") st.on = false;
            else { st.on = true; st.speedMs = std::atof (v.c_str()); auto c = v.find (','); if (c != std::string::npos) st.amount = std::atof (v.c_str() + c + 1); }
        }
    }

    const size_t a0 = (size_t) std::max (0.0, from * rate), a1 = std::min (x.size(), (size_t) (to * rate));
    std::vector<float> clip (x.begin() + (long) a0, x.begin() + (long) a1);

    auto t0 = std::chrono::steady_clock::now();
    const auto an = analyse (clip.data(), clip.size(), rate);
    auto t1 = std::chrono::steady_clock::now();
    const auto kg = findKey (an);
    if (! keyGiven) { s.key = kg.key; s.scale = kg.scale; }
    if (! refGiven) s.refCents = kg.refCents;
    const auto shift = shiftCurve (an, s);
    std::vector<float> y (clip);
    render ({ clip.data() }, { y.data() }, an, shift, 0, clip.size());
    auto t2 = std::chrono::steady_clock::now();
    writeWav (argv[2], { y }, rate);

    int voiced = 0; double sumAbs = 0, maxAbs = 0; int moved = 0;
    for (size_t f = 0; f < an.midi.size(); ++f) if (an.voiced[f]) { ++voiced; sumAbs += std::abs (shift[f]); maxAbs = std::max (maxAbs, (double) std::abs (shift[f])); if (std::abs (shift[f]) > 1) ++moved; }
    double diff = 0; size_t same = 0;
    for (size_t i = 0; i < y.size(); ++i) { diff = std::max (diff, (double) std::abs (y[i] - clip[i])); same += y[i] == clip[i]; }
    std::printf ("%.1f s at %.0f Hz: analysis %.2f s, tuning %.2f s\n", clip.size() / rate, rate,
                 std::chrono::duration<double> (t1 - t0).count(), std::chrono::duration<double> (t2 - t1).count());
    std::printf ("key found %s %s, tuning %+.0f cents, confidence %.2f; used %s %s %+.0f\n", keyNames()[kg.key].c_str(), scaleNames()[kg.scale].c_str(),
                 kg.refCents, kg.confidence, keyNames()[s.key].c_str(), scaleNames()[s.scale].c_str(), s.refCents);
    std::printf ("voiced %.0f%% of frames, %zu notes, %zu marks; shift mean %.1f c, most %.1f c, %d%% of voiced frames moved over 1 c; %.1f%% of samples untouched\n",
                 100.0 * voiced / an.midi.size(), an.notes.size(), an.marks.size(), voiced ? sumAbs / voiced : 0.0, maxAbs, voiced ? 100 * moved / voiced : 0, 100.0 * same / y.size());

    // how far note centres sit from their targets, before and after
    const auto targets = scaleNotes (s.key, s.scale);
    const auto tuned = tunedLine (an, shift);
    double before = 0, after = 0; int cnt = 0;
    for (const auto& nt : an.notes)
    {
        std::vector<double> m0, m1;
        for (int f = nt.start; f < nt.end; ++f) if (an.voiced[f]) { m0.push_back (an.midi[f]); m1.push_back (tuned[f]); }
        if (m0.empty()) continue;
        std::sort (m0.begin(), m0.end()); std::sort (m1.begin(), m1.end());
        const double c0 = m0[m0.size() / 2], c1 = m1[m1.size() / 2];
        auto dist = [&] (double m) { double best = 99; for (int k = -2; k <= 2; ++k) { double c = std::round (m - s.refCents / 100) + k; if (targets[((int) c % 12 + 12) % 12]) best = std::min (best, std::abs (c + s.refCents / 100 - m)); } return best * 100; };
        before += dist (c0); after += dist (c1); ++cnt;
    }
    if (cnt) std::printf ("note centres from the key's notes: before %.1f c, after %.1f c (average of %d notes)\n", before / cnt, after / cnt, cnt);

    if (std::getenv ("VT_NOTES"))
        for (const auto& nt : an.notes)
        {
            double sh = 0; for (int f = nt.start; f < nt.end; ++f) sh = std::max (sh, (double) std::abs (shift[f]));
            std::printf ("note %.2f-%.2f s  %.2f  level %.0f  wobble %.2f  %s  moved %.1f c\n", an.frameTime (nt.start) / rate, an.frameTime (nt.end) / rate,
                         nt.centre, nt.levelDb, nt.wobble, nt.voice ? "voice" : "steady", sh);
        }
    if (! lines.empty())
    {
        FILE* f = std::fopen (lines.c_str(), "w");
        for (size_t i = 0; i < an.midi.size(); ++i)
            std::fprintf (f, "%.4f,%.3f,%.3f,%d,%.1f,%.3f\n", an.frameTime ((int) i) / rate, an.midi[i], tuned[i], (int) an.voiced[i], an.levelDb[i], an.clarity[i]);
        std::fclose (f);
    }
    return 0;
}
