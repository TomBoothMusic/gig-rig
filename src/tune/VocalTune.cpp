#include "VocalTune.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <numeric>
#include <sstream>

namespace gigrig::tune
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    // ---- the analysis's own sample rate and frames ----
    constexpr double analysisRateWanted = 16000.0;
    constexpr double frameSeconds = 0.005;
    constexpr double lowestHz = 65.0, highestHz = 1050.0;
    constexpr int integration = 512;                // YIN's window at the analysis rate (32 ms)
    constexpr int fftSize = 1024;

    // ---- the smooth path (pYIN) ----
    constexpr double binCents = 20.0;
    constexpr int maxJumpBins = 12;                 // 240 cents a frame at most, while voiced
    constexpr double stayVoicing = 0.99;
    constexpr double yinTrust = 0.5;

    // ---- notes ----
    constexpr double bridgeSeconds = 0.03;          // an unvoiced gap this short is inside a note
    constexpr double medianSeconds = 0.15;          // what the note finder looks at (longer than a vibrato's swing)
    constexpr double slideSemisPerSecond = 4.0;     // faster than this is a slide between notes
    constexpr double shortestNoteSeconds = 0.06;
    /** A note steadier than this and quieter than the voice's loud parts by instrumentUnderDb is an instrument in the
        mic (measured 28 Dec 2026 with Tom's acoustic mixed under his studio vocal: the guitar's notes shivered 0.25 to
        0.5 cents; most of his sung notes 1 to 3.4, but a quarter of them under 0.7, all of those near his full level). */
    constexpr double steadiestVoiceCents = 0.7;
    constexpr float instrumentUnderDb = 10.0f;

    double midiOf (double hz) noexcept { return 69.0 + 12.0 * std::log2 (hz / 440.0); }

    void fft (std::vector<std::complex<double>>& a, bool inverse)
    {
        const int n = (int) a.size();
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[(size_t) i], a[(size_t) j]);
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const double ang = 2.0 * pi / len * (inverse ? 1.0 : -1.0);
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (int i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (int k = 0; k < len / 2; ++k)
                {
                    const auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + len / 2)] * w;
                    a[(size_t) (i + k)] = u + v;
                    a[(size_t) (i + k + len / 2)] = u - v;
                    w *= wl;
                }
            }
        }
        if (inverse)
            for (auto& v : a) v /= (double) n;
    }

    /** Low-passed and thinned to about 16 kHz (a windowed-sinc filter), for the pitch tracker only. */
    std::vector<float> decimate (const float* x, std::size_t n, int factor)
    {
        if (factor <= 1)
            return std::vector<float> (x, x + n);

        const int half = 16 * factor;
        const double cut = 0.45 / factor;           // of the file's rate
        std::vector<double> h ((size_t) (2 * half + 1));
        double sum = 0.0;
        for (int k = -half; k <= half; ++k)
        {
            const double s = k == 0 ? 2.0 * cut : std::sin (2.0 * pi * cut * k) / (pi * k);
            const double w = 0.42 + 0.5 * std::cos (pi * k / half) + 0.08 * std::cos (2.0 * pi * k / half);
            h[(size_t) (k + half)] = s * w;
            sum += s * w;
        }
        for (auto& v : h) v /= sum;

        std::vector<float> out (n / (size_t) factor);
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const long long c = (long long) i * factor;
            double acc = 0.0;
            for (int k = -half; k <= half; ++k)
            {
                const long long j = c + k;
                if (j >= 0 && j < (long long) n) acc += h[(size_t) (k + half)] * x[j];
            }
            out[i] = (float) acc;
        }
        return out;
    }

    /** The beta(2, 18) spread of YIN thresholds (mean 0.1), pYIN's own choice, over 100 steps of 0.01. */
    const std::array<double, 100>& thresholdWeights()
    {
        static const std::array<double, 100> w = []
        {
            std::array<double, 100> t {};
            double sum = 0.0;
            for (int i = 0; i < 100; ++i)
            {
                const double b = (i + 0.5) / 100.0;
                t[(size_t) i] = b * std::pow (1.0 - b, 17.0);
                sum += t[(size_t) i];
            }
            for (auto& v : t) v /= sum;
            return t;
        }();
        return w;
    }

    struct Candidate { double hz; double prob; };

    /** One frame's likely pitches: YIN's dips weighed over the spread of thresholds (pYIN). */
    std::vector<Candidate> frameCandidates (const float* x, double ra, int tauMin, int tauMax, float& clarity,
                                            std::vector<std::complex<double>>& fa, std::vector<std::complex<double>>& fb,
                                            std::vector<double>& d, std::vector<double>& dn)
    {
        const int span = integration + tauMax;
        std::fill (fa.begin(), fa.end(), std::complex<double> (0.0, 0.0));
        std::fill (fb.begin(), fb.end(), std::complex<double> (0.0, 0.0));
        for (int j = 0; j < integration; ++j) fa[(size_t) j] = x[j];
        for (int j = 0; j < span; ++j) fb[(size_t) j] = x[j];
        fft (fa, false);
        fft (fb, false);
        for (int k = 0; k < fftSize; ++k) fa[(size_t) k] = std::conj (fa[(size_t) k]) * fb[(size_t) k];
        fft (fa, true);

        // energies of the window and of the window moved by tau
        double e0 = 0.0;
        for (int j = 0; j < integration; ++j) e0 += (double) x[j] * x[j];
        double et = e0;
        d[0] = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            et += (double) x[tau + integration - 1] * x[tau + integration - 1] - (double) x[tau - 1] * x[tau - 1];
            d[(size_t) tau] = std::max (0.0, e0 + et - 2.0 * fa[(size_t) tau].real());
        }
        dn[0] = 1.0;
        double run = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d[(size_t) tau];
            dn[(size_t) tau] = run > 0.0 ? d[(size_t) tau] * tau / run : 1.0;
        }

        // the dips, with each one's exact place
        struct Dip { int tau; double value; double exact; };
        std::vector<Dip> dips;
        for (int tau = std::max (2, tauMin); tau < tauMax; ++tau)
            if (dn[(size_t) tau] < dn[(size_t) tau - 1] && dn[(size_t) tau] <= dn[(size_t) tau + 1] && dn[(size_t) tau] < 1.0)
            {
                const double a = dn[(size_t) tau - 1], b = dn[(size_t) tau], c = dn[(size_t) tau + 1];
                const double den = a - 2.0 * b + c;
                const double off = den > 0.0 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
                dips.push_back ({ tau, b, tau + off });
            }

        std::vector<Candidate> out;
        clarity = 0.0f;
        if (dips.empty() || e0 <= 1e-12)
            return out;
        for (const auto& dp : dips) clarity = std::max (clarity, (float) (1.0 - dp.value));

        std::vector<double> prob (dips.size(), 0.0);
        const auto& w = thresholdWeights();
        std::size_t lowest = 0;
        for (std::size_t i = 1; i < dips.size(); ++i)
            if (dips[i].value < dips[lowest].value) lowest = i;

        for (int t = 0; t < 100; ++t)
        {
            const double thresh = (t + 1) * 0.01;
            bool found = false;
            for (std::size_t i = 0; i < dips.size(); ++i)
                if (dips[i].value < thresh)
                {
                    prob[i] += w[(size_t) t];
                    found = true;
                    break;
                }
            if (! found)
                prob[lowest] += w[(size_t) t] * 0.01;
        }

        for (std::size_t i = 0; i < dips.size(); ++i)
            if (prob[i] > 1e-6)
                out.push_back ({ ra / dips[i].exact, prob[i] });
        return out;
    }

    /** Zero-phase one-pole smoothing (forward then back), with the ends held at 'edge'. */
    void smoothBothWays (std::vector<double>& v, double frames, double edge)
    {
        if (v.empty() || frames <= 0.0)
            return;
        const double a = std::exp (-1.0 / frames);
        double y = edge;
        for (auto& s : v) { y = a * y + (1.0 - a) * s; s = y; }
        y = edge;
        for (auto it = v.rbegin(); it != v.rend(); ++it) { y = a * y + (1.0 - a) * *it; *it = y; }
    }

    double median (std::vector<double> v)
    {
        if (v.empty()) return 0.0;
        const auto mid = v.begin() + (long) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }

    /** A note sung within this of a semitone outside the key is taken as meant (a blue note, a passing note) and
        tuned to that semitone, never dragged to the key's note a semitone away. */
    constexpr double meantCents = 35.0;

    /** Further than this from its note's centre a frame is a scoop or a fall, never part of the held note. */
    constexpr double scoopSemis = 0.5;

    /** The target for a note centred at m (MIDI): the nearest note of the key, or the note's own semitone when it
        sits close to one outside the key. */
    double nearestTarget (double m, const std::array<bool, 12>& targets, double refCents)
    {
        const double ref = refCents / 100.0;
        const double own = std::round (m - ref);
        if (std::abs (own + ref - m) * 100.0 <= meantCents)
            return own + ref;
        const double base = std::floor (m - ref);
        double best = 0.0, bestDist = 1e9;
        for (int k = -2; k <= 3; ++k)
        {
            const double cand = base + k;
            const int pc = ((int) cand % 12 + 12) % 12;
            if (! targets[(size_t) pc]) continue;
            const double dist = std::abs (cand + ref - m);
            if (dist < bestDist) { bestDist = dist; best = cand + ref; }
        }
        return bestDist < 1e8 ? best : m;
    }

    /** A read between samples: a 16-point windowed sinc, so nothing of the top octave is lost (a simpler
        read dulled the air of every moved note by about 2 dB). */
    struct SincTable
    {
        static constexpr int taps = 16, phases = 512;
        std::vector<float> h;
        SincTable() : h ((size_t) (phases + 1) * taps)
        {
            for (int p = 0; p <= phases; ++p)
            {
                const double frac = (double) p / phases;
                double sum = 0.0;
                for (int k = 0; k < taps; ++k)
                {
                    const double d = (double) (k - taps / 2 + 1) - frac;
                    const double s = std::abs (d) < 1e-12 ? 1.0 : std::sin (pi * d) / (pi * d);
                    const double w = 0.5 * (1.0 + std::cos (pi * d / (taps / 2)));      // Hann over +-8
                    h[(size_t) (p * taps + k)] = (float) (s * w);
                    sum += s * w;
                }
                for (int k = 0; k < taps; ++k) h[(size_t) (p * taps + k)] = (float) (h[(size_t) (p * taps + k)] / sum);
            }
        }
    };

    inline double readAt (const float* x, std::size_t n, double pos) noexcept
    {
        static const SincTable table;
        const long long i = (long long) std::floor (pos);
        const double frac = pos - (double) i;
        const int ph = (int) std::lround (frac * SincTable::phases);
        const float* h = table.h.data() + (size_t) ph * SincTable::taps;
        double acc = 0.0;
        for (int k = 0; k < SincTable::taps; ++k)
        {
            const long long j = i + k - SincTable::taps / 2 + 1;
            if (j >= 0 && j < (long long) n) acc += h[k] * x[j];
        }
        return acc;
    }
    /** How much of a grain is heard at a distance u from its own pulse (0) to the next grain's (1). The two grains
        meeting there always add to exactly 1; they cross over only in the middle 'crossover' of the gap, which
        keeps the top end from thinning where two grains read the voice a few samples apart (measured on Tom's
        takes, 28 Dec 2026: crossing over the whole gap lost 1.5 dB above 8 kHz on moved notes, the middle 30%
        0.5 dB, with the voice as clean as sung by its harmonics-to-noise). */
    constexpr double crossover = 0.3;
    inline double grainWeight (double u) noexcept
    {
        const double c = crossover, lo = 0.5 - 0.5 * c;
        if (u <= lo) return 1.0;
        if (u >= 1.0 - lo) return 0.0;
        return 0.5 * (1.0 + std::cos (pi * (u - lo) / c));
    }
} // namespace

//==============================================================================
int Analysis::frameAt (double sample) const noexcept
{
    if (frameHop <= 0 || midi.empty()) return 0;
    return std::clamp ((int) std::floor (sample / frameHop), 0, (int) midi.size() - 1);
}

const std::vector<std::string>& keyNames()
{
    static const std::vector<std::string> n { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return n;
}

const std::vector<std::string>& scaleNames()
{
    static const std::vector<std::string> n { "Major", "Minor", "Chromatic" };
    return n;
}

std::array<bool, 12> scaleNotes (int key, int scale) noexcept
{
    static constexpr std::array<int, 7> major { 0, 2, 4, 5, 7, 9, 11 }, minor { 0, 2, 3, 5, 7, 8, 10 };
    std::array<bool, 12> t {};
    if (scale == 2) { t.fill (true); return t; }
    for (int step : (scale == 1 ? minor : major))
        t[(size_t) ((key + step) % 12 + 12) % 12] = true;
    return t;
}

//==============================================================================
std::string Settings::toText() const
{
    std::ostringstream o;
    o << "key = " << keyNames()[(size_t) std::clamp (key, 0, 11)] << "\n"
      << "scale = " << (scale == 1 ? "minor" : scale == 2 ? "chromatic" : "major") << "\n"
      << "ref = " << refCents << "\n"
      << "amount = " << amount << "\n"
      << "speed = " << speed << "\n"
      << "tol = " << tolCents << "\n"
      << "reach = " << reachCents << "\n";
    if (gateDb > 0.0) o << "gate = auto\n"; else o << "gate = " << gateDb << "\n";
    for (int i = 0; i < 3; ++i)
        o << "stage " << (i + 1) << " = " << (stages[(size_t) i].on ? "on" : "off") << " "
          << stages[(size_t) i].speedMs << " " << stages[(size_t) i].amount << "\n";
    return o.str();
}

Settings Settings::fromText (const std::string& text)
{
    Settings s;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');
        if (eq == std::string::npos) continue;
        auto trim = [] (std::string t)
        {
            while (! t.empty() && (t.back() == ' ' || t.back() == '\r' || t.back() == '\t')) t.pop_back();
            while (! t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase (t.begin());
            return t;
        };
        const auto k = trim (line.substr (0, eq)), v = trim (line.substr (eq + 1));
        auto num = [&] (double fallback) { try { return std::stod (v); } catch (...) { return fallback; } };

        if (k == "key")
        {
            for (int i = 0; i < 12; ++i) if (keyNames()[(size_t) i] == v) s.key = i;
        }
        else if (k == "scale") s.scale = v == "minor" ? 1 : v == "chromatic" ? 2 : 0;
        else if (k == "ref")    s.refCents = std::clamp (num (0.0), -50.0, 50.0);
        else if (k == "amount") s.amount = std::clamp (num (100.0), 0.0, 100.0);
        else if (k == "speed")  s.speed = std::clamp (num (100.0), 25.0, 400.0);
        else if (k == "tol")    s.tolCents = std::clamp (num (0.0), 0.0, 50.0);
        else if (k == "reach")  s.reachCents = std::clamp (num (60.0), 20.0, 100.0);
        else if (k == "gate")   s.gateDb = v == "auto" ? Settings::autoGate : std::clamp (num (-60.0), -120.0, 0.0);
        else if (k.rfind ("stage ", 0) == 0)
        {
            const int i = std::atoi (k.c_str() + 6) - 1;
            if (i < 0 || i > 2) continue;
            std::istringstream w (v);
            std::string onWord;
            double ms = s.stages[(size_t) i].speedMs, am = s.stages[(size_t) i].amount;
            w >> onWord >> ms >> am;
            s.stages[(size_t) i].on = onWord != "off";
            s.stages[(size_t) i].speedMs = std::clamp (ms, 5.0, 2000.0);
            s.stages[(size_t) i].amount = std::clamp (am, 0.0, 100.0);
        }
    }
    return s;
}

//==============================================================================
Analysis analyse (const float* x, std::size_t n, double rate, const std::function<bool (float)>& progress)
{
    Analysis a;
    if (x == nullptr || n == 0 || rate < 8000.0)
        return a;

    const int factor = std::max (1, (int) std::lround (rate / analysisRateWanted));
    const double ra = rate / factor;
    const auto low = decimate (x, n, factor);
    const int hopLow = std::max (1, (int) std::lround (frameSeconds * ra));
    a.rate = rate;
    a.length = n;
    a.frameHop = hopLow * factor;

    const int tauMin = std::max (2, (int) std::floor (ra / highestHz));
    const int tauMax = std::min (fftSize - integration - 2, (int) std::ceil (ra / lowestHz));
    const int numFrames = (int) (n / (size_t) a.frameHop) + 1;

    // ---- every frame's candidates and level ----
    std::vector<std::vector<Candidate>> cands ((size_t) numFrames);
    a.levelDb.assign ((size_t) numFrames, -120.0f);
    a.clarity.assign ((size_t) numFrames, 0.0f);
    {
        std::vector<float> padded ((size_t) (integration / 2) + low.size() + (size_t) (integration + tauMax + 2), 0.0f);
        std::copy (low.begin(), low.end(), padded.begin() + integration / 2);
        std::vector<std::complex<double>> fa ((size_t) fftSize), fb ((size_t) fftSize);
        std::vector<double> d ((size_t) tauMax + 2), dn ((size_t) tauMax + 2);

        for (int f = 0; f < numFrames; ++f)
        {
            const std::size_t at = (size_t) f * (size_t) hopLow;      // frame centre in 'low' = at; window starts at at - integration/2
            if (at + (size_t) (integration + tauMax + 1) > padded.size()) break;
            const float* p = padded.data() + at;
            double e = 0.0;
            for (int j = 0; j < integration; ++j) e += (double) p[j] * p[j];
            a.levelDb[(size_t) f] = (float) (10.0 * std::log10 (e / integration + 1e-14));
            cands[(size_t) f] = frameCandidates (p, ra, tauMin, tauMax, a.clarity[(size_t) f], fa, fb, d, dn);

            if (progress && (f & 511) == 0 && ! progress (0.6f * (float) f / (float) numFrames))
                return {};
        }
    }

    // ---- how loud the voice is, where the bed of the file sits, and the Gate that keeps the bed untouched ----
    {
        std::vector<float> lv (a.levelDb);
        std::sort (lv.begin(), lv.end());
        const auto pct = [&] (double p) { return lv.empty() ? -120.0f : lv[(size_t) (p * (double) (lv.size() - 1))]; };
        a.loudDb = pct (0.97);
        a.gateDb = std::clamp (pct (0.20) + 12.0f, a.loudDb - 45.0f, a.loudDb - 18.0f);
        for (int f = 0; f < numFrames; ++f)
            if (a.levelDb[(size_t) f] < a.loudDb - 45.0f)
                cands[(size_t) f].clear();     // far under the voice: no note (a breath, the room)
    }

    // ---- one smooth path through it all (Viterbi over pitch bins, voiced and not) ----
    const double lowMidi = midiOf (lowestHz);
    const int bins = (int) std::ceil ((midiOf (highestHz) - lowMidi) * 100.0 / binCents) + 1;
    const int states = 2 * bins;                // [0, bins) voiced, [bins, 2 bins) not
    auto binOf = [&] (double hz) { return std::clamp ((int) std::lround ((midiOf (hz) - lowMidi) * 100.0 / binCents), 0, bins - 1); };

    std::vector<double> jumpCost ((size_t) maxJumpBins + 1);
    {
        double sum = 0.0;
        for (int j = -maxJumpBins; j <= maxJumpBins; ++j) sum += (double) (maxJumpBins + 1 - std::abs (j));
        for (int j = 0; j <= maxJumpBins; ++j) jumpCost[(size_t) j] = std::log ((maxJumpBins + 1 - j) / sum);
    }
    const double logStay = std::log (stayVoicing), logSwitch = std::log (1.0 - stayVoicing);

    std::vector<double> score ((size_t) states, -std::log ((double) states)), next ((size_t) states);
    std::vector<std::int32_t> back ((size_t) numFrames * (size_t) states);
    std::vector<double> obs ((size_t) states);
    const double unvoicedFloor = 1e-9;

    for (int f = 0; f < numFrames; ++f)
    {
        double voicedSum = 0.0;
        std::fill (obs.begin(), obs.begin() + bins, 0.0);
        for (const auto& c : cands[(size_t) f])
            if (c.hz >= lowestHz * 0.97 && c.hz <= highestHz * 1.03)
            {
                obs[(size_t) binOf (c.hz)] += c.prob * yinTrust;
                voicedSum += c.prob * yinTrust;
            }
        const double unv = std::max (unvoicedFloor, (1.0 - voicedSum) / bins);
        for (int b = 0; b < bins; ++b)
        {
            obs[(size_t) b] = std::log (std::max (obs[(size_t) b], unvoicedFloor * 1e-3));
            obs[(size_t) (bins + b)] = std::log (unv);
        }

        std::int32_t* bk = back.data() + (size_t) f * (size_t) states;
        if (f == 0)
        {
            for (int s = 0; s < states; ++s) { next[(size_t) s] = score[(size_t) s] + obs[(size_t) s]; bk[s] = s; }
        }
        else
        {
            for (int b = 0; b < bins; ++b)
            {
                double bestV = -std::numeric_limits<double>::infinity(), bestU = bestV;
                std::int32_t argV = 0, argU = 0;
                for (int j = -maxJumpBins; j <= maxJumpBins; ++j)
                {
                    const int from = b + j;
                    if (from < 0 || from >= bins) continue;
                    const double jc = jumpCost[(size_t) std::abs (j)];
                    // into voiced bin b: from voiced (stay) or not voiced (switch), each with the jump
                    const double fv = score[(size_t) from] + jc + logStay, fu = score[(size_t) (bins + from)] + jc + logSwitch;
                    if (fv > bestV) { bestV = fv; argV = from; }
                    if (fu > bestV) { bestV = fu; argV = bins + from; }
                    const double gv = score[(size_t) from] + jc + logSwitch, gu = score[(size_t) (bins + from)] + jc + logStay;
                    if (gv > bestU) { bestU = gv; argU = from; }
                    if (gu > bestU) { bestU = gu; argU = bins + from; }
                }
                next[(size_t) b] = bestV + obs[(size_t) b];
                next[(size_t) (bins + b)] = bestU + obs[(size_t) (bins + b)];
                bk[b] = argV;
                bk[bins + b] = argU;
            }
        }
        const double top = *std::max_element (next.begin(), next.end());
        for (int s = 0; s < states; ++s) score[(size_t) s] = next[(size_t) s] - top;

        if (progress && (f & 511) == 0 && ! progress (0.6f + 0.3f * (float) f / (float) numFrames))
            return {};
    }

    std::vector<int> path ((size_t) numFrames);
    {
        int s = (int) (std::max_element (score.begin(), score.end()) - score.begin());
        for (int f = numFrames - 1; f >= 0; --f)
        {
            path[(size_t) f] = s;
            s = back[(size_t) f * (size_t) states + (size_t) s];
        }
    }

    a.midi.assign ((size_t) numFrames, 0.0f);
    a.voiced.assign ((size_t) numFrames, 0);
    for (int f = 0; f < numFrames; ++f)
    {
        const int s = path[(size_t) f];
        if (s >= bins) continue;
        const double binMidi = lowMidi + s * binCents / 100.0;
        double best = binMidi, bestDist = 1.5 * binCents / 100.0;
        for (const auto& c : cands[(size_t) f])
        {
            const double m = midiOf (c.hz), dist = std::abs (m - binMidi);
            if (dist < bestDist) { bestDist = dist; best = m; }
        }
        a.midi[(size_t) f] = (float) best;
        a.voiced[(size_t) f] = 1;
    }

    // a voiced moment shorter than 30 ms is no note
    for (int f = 0; f < numFrames;)
    {
        if (! a.voiced[(size_t) f]) { ++f; continue; }
        int e = f;
        while (e < numFrames && a.voiced[(size_t) e]) ++e;
        if ((e - f) * frameSeconds < 0.03)
            for (int k = f; k < e; ++k) { a.voiced[(size_t) k] = 0; a.midi[(size_t) k] = 0.0f; }
        f = e;
    }

    // ---- the notes: steady stretches between slides (looked at through a 150 ms median, which sees through vibrato) ----
    {
        const int bridge = (int) std::lround (bridgeSeconds / frameSeconds);
        const int halfMed = (int) std::lround (medianSeconds / frameSeconds / 2.0);
        const int shortest = (int) std::lround (shortestNoteSeconds / frameSeconds);
        const double slidePerFrame = slideSemisPerSecond * frameSeconds;

        for (int f = 0; f < numFrames;)
        {
            if (! a.voiced[(size_t) f]) { ++f; continue; }
            int e = f;
            for (;;)
            {
                while (e < numFrames && a.voiced[(size_t) e]) ++e;
                int g = e;
                while (g < numFrames && ! a.voiced[(size_t) g] && g - e <= bridge) ++g;
                if (g < numFrames && a.voiced[(size_t) g] && g - e <= bridge) { e = g; continue; }
                break;
            }
            // run [f, e): voiced with short gaps
            std::vector<double> med ((size_t) (e - f));
            for (int t = f; t < e; ++t)
            {
                std::vector<double> win;
                for (int k = std::max (f, t - halfMed); k < std::min (e, t + halfMed + 1); ++k)
                    if (a.voiced[(size_t) k]) win.push_back (a.midi[(size_t) k]);
                med[(size_t) (t - f)] = win.empty() ? 0.0 : median (win);
            }
            // a slide is the median moving faster than a slide over 60 ms; over a shorter span a vibrato's swing, even seen
            // through the median, reads as one (the made-up voice's 18 c vibrato cut every note in three)
            const int span = 6;
            std::vector<std::uint8_t> steady ((size_t) (e - f), 1);
            for (int t = f + span; t < e - span; ++t)
                if (std::abs (med[(size_t) (t - f + span)] - med[(size_t) (t - f - span)]) > 2.0 * span * slidePerFrame)
                    steady[(size_t) (t - f)] = 0;

            // steady stretches, and two of them with a moment between at one pitch are one note
            std::vector<std::pair<int, int>> parts;
            for (int t = f; t < e;)
            {
                if (! steady[(size_t) (t - f)]) { ++t; continue; }
                int u = t;
                while (u < e && steady[(size_t) (u - f)]) ++u;
                if (! parts.empty() && t - parts.back().second <= 4
                    && std::abs (med[(size_t) (t - f)] - med[(size_t) (parts.back().second - 1 - f)]) < 0.35)
                    parts.back().second = u;
                else
                    parts.push_back ({ t, u });
                t = u;
            }

            for (const auto& [t, u] : parts)
            {
                if (u - t >= shortest)
                {
                    std::vector<double> m, lv, wob;
                    for (int k = t; k < u; ++k)
                        if (a.voiced[(size_t) k])
                        {
                            m.push_back (a.midi[(size_t) k]);
                            lv.push_back (a.levelDb[(size_t) k]);
                        }
                    // the shiver: each frame against the average of the five around it
                    for (int k = t + 2; k < u - 2; ++k)
                    {
                        double sum = 0.0;
                        bool all = true;
                        for (int j = k - 2; j <= k + 2; ++j) { all = all && a.voiced[(size_t) j]; sum += a.midi[(size_t) j]; }
                        if (all) wob.push_back (std::abs (a.midi[(size_t) k] - sum / 5.0) * 100.0);
                    }
                    if (! m.empty())
                    {
                        Note nt { t, u, (float) median (m), (float) median (lv), wob.empty() ? 99.0f : (float) median (wob), true };
                        a.notes.push_back (nt);
                    }
                }
            }
            f = e;
        }
    }

    // a steady note well under the voice's loud parts is an instrument in the mic: a voice can hold a note as steady
    // (Tom's own did, 28 Dec 2026), but not that quietly while the guitar under it rings
    for (auto& nt : a.notes)
        nt.voice = ! (nt.wobble < steadiestVoiceCents && nt.levelDb < a.loudDb - instrumentUnderDb);

    // ---- the voice's pulses (pitch marks), through each voiced stretch, and plain 2.5 ms steps elsewhere ----
    {
        std::vector<float> lp (x, x + n);
        // gentle low-pass (two poles at 1 kHz, run both ways so nothing moves in time) to find each pulse's peak
        {
            const double w = std::exp (-2.0 * pi * 1000.0 / rate);
            for (int pass = 0; pass < 2; ++pass)
            {
                double y1 = 0.0, y2 = 0.0;
                for (std::size_t i = 0; i < n; ++i) { y1 = w * y1 + (1 - w) * lp[i]; y2 = w * y2 + (1 - w) * y1; lp[i] = (float) y2; }
                y1 = y2 = 0.0;
                for (std::size_t i = n; i-- > 0;) { y1 = w * y1 + (1 - w) * lp[i]; y2 = w * y2 + (1 - w) * y1; lp[i] = (float) y2; }
            }
        }

        auto periodAt = [&] (double pos) -> double
        {
            // the pitch line, joined straight across between frame centres (only called inside voiced stretches)
            const double fpos = pos / a.frameHop - 0.5;
            int f0 = std::clamp ((int) std::floor (fpos), 0, numFrames - 1), f1 = std::min (f0 + 1, numFrames - 1);
            double m0 = a.midi[(size_t) f0], m1 = a.midi[(size_t) f1];
            if (m0 <= 0) m0 = m1;
            if (m1 <= 0) m1 = m0;
            if (m0 <= 0) return rate / 200.0;
            const double t = std::clamp (fpos - f0, 0.0, 1.0);
            const double m = m0 + (m1 - m0) * t;
            return rate / (440.0 * std::pow (2.0, (m - 69.0) / 12.0));
        };

        const double unvStep = 0.0025 * rate;
        double pos = 0.0;
        int f = 0;
        while (f < numFrames)
        {
            // unvoiced until frame f's stretch begins
            int g = f;
            while (g < numFrames && ! a.voiced[(size_t) g]) ++g;
            const double voicedStart = g < numFrames ? (double) g * a.frameHop : (double) n;
            while (pos < voicedStart && pos < (double) n)
            {
                a.marks.push_back (std::round (pos));
                a.markVoiced.push_back (0);
                pos += unvStep;
            }
            if (g >= numFrames) break;
            int e = g;
            while (e < numFrames && a.voiced[(size_t) e]) ++e;
            const double voicedEnd = std::min ((double) n, (double) e * a.frameHop);

            // first pulse: the highest peak in the first period
            double P = periodAt (voicedStart + 1.0);
            std::size_t best = (size_t) voicedStart;
            for (std::size_t i = (size_t) voicedStart; i < (size_t) std::min ((double) n, voicedStart + P); ++i)
                if (lp[i] > lp[best]) best = i;
            double m = (double) best;
            // marks already laid at or past this pulse are taken back
            while (! a.marks.empty() && a.marks.back() >= m - 0.3 * P) { a.marks.pop_back(); a.markVoiced.pop_back(); }
            while (m < voicedEnd)
            {
                a.marks.push_back (m);
                a.markVoiced.push_back (1);
                P = periodAt (m);
                const double guess = m + P;
                const long long lo = (long long) std::floor (guess - 0.2 * P), hi = (long long) std::ceil (guess + 0.2 * P);
                long long arg = (long long) std::lround (guess);
                float top = -1e30f;
                for (long long i = std::max (lo, (long long) m + 1); i <= hi && i < (long long) n; ++i)
                    if (lp[(size_t) i] > top) { top = lp[(size_t) i]; arg = i; }
                // a peak far off the guess is not trusted: the guess holds the rhythm
                m = std::abs ((double) arg - guess) <= 0.2 * P ? (double) arg : std::round (guess);
            }
            pos = m;
            f = e;
        }
        if (a.marks.empty() || a.marks.front() > 0.0) { a.marks.insert (a.marks.begin(), 0.0); a.markVoiced.insert (a.markVoiced.begin(), 0); }
        if (a.marks.back() < (double) n) { a.marks.push_back ((double) n); a.markVoiced.push_back (0); }
    }

    if (progress) progress (1.0f);
    return a;
}

//==============================================================================
double gateFor (const Analysis& a, const Settings& s) noexcept
{
    return s.gateDb > 0.0 ? (double) a.gateDb : s.gateDb;
}

std::vector<float> shiftCurve (const Analysis& a, const Settings& s)
{
    const int numFrames = (int) a.midi.size();
    std::vector<float> shift ((size_t) numFrames, 0.0f);
    if (numFrames == 0 || a.notes.empty() || s.amount <= 0.0)
        return shift;

    const auto targets = scaleNotes (s.key, s.scale);
    std::vector<double> p (a.midi.begin(), a.midi.end());          // the pitch line as it goes through the stages
    const double framesPerMs = 1.0 / (frameSeconds * 1000.0);
    const int bridge = (int) std::lround (bridgeSeconds / frameSeconds);
    const double gate = gateFor (a, s);

    for (const auto& st : s.stages)
    {
        if (! st.on || st.amount <= 0.0) continue;
        const double amount = std::clamp (st.amount * s.amount / 10000.0, 0.0, 1.0);
        const double tau = st.speedMs / std::max (0.25, s.speed / 100.0) * framesPerMs * 0.5;   // each way

        std::vector<double> corr ((size_t) numFrames, 0.0);
        std::vector<std::uint8_t> set ((size_t) numFrames, 0);
        for (const auto& note : a.notes)
        {
            std::vector<double> m;
            for (int f = note.start; f < note.end; ++f) if (a.voiced[(size_t) f]) m.push_back (p[(size_t) f]);
            if (m.empty()) continue;
            if (! note.voice || note.levelDb < gate)
            {
                for (int f = note.start; f < note.end; ++f) set[(size_t) f] = 1;     // held still: nothing moves here
                continue;
            }
            const double centre = median (m);
            const double target = nearestTarget (centre, targets, s.refCents);
            const double off = (target - centre) * 100.0;
            double take = amount;
            if (s.tolCents > 0.0)
                take *= std::clamp ((std::abs (off) - s.tolCents) / 10.0, 0.0, 1.0);
            if (s.reachCents < 100.0)
                take *= std::clamp ((s.reachCents - std::abs (target - note.centre) * 100.0) / 20.0, 0.0, 1.0);   // judged on the note as sung, or each stage would bring it nearer for the next

            std::vector<double> err;
            for (int f = note.start; f < note.end; ++f)
                // a frame far from the note's centre is a scoop or fall into or out of it: it moves with the note and keeps
                // its shape (flattened, Tom's own scoop at 18.7 s of the October jam was bent 90 cents)
                err.push_back (a.voiced[(size_t) f] && std::abs (p[(size_t) f] - centre) < scoopSemis ? target - p[(size_t) f] : target - centre);
            smoothBothWays (err, tau, target - centre);
            for (int f = note.start; f < note.end; ++f)
            {
                corr[(size_t) f] = take * err[(size_t) (f - note.start)];
                set[(size_t) f] = 1;
            }
        }

        // between notes in one sung run (slides, short gaps): joined straight from one note's end to the next one's start
        int lastSet = -1;
        for (int f = 0; f < numFrames; ++f)
        {
            if (! set[(size_t) f]) continue;
            if (lastSet >= 0 && f - lastSet > 1)
            {
                bool joined = true;
                int gap = 0;
                for (int k = lastSet + 1; k < f; ++k)
                {
                    gap = a.voiced[(size_t) k] ? 0 : gap + 1;
                    if (gap > bridge) { joined = false; break; }
                }
                if (joined)
                    for (int k = lastSet + 1; k < f; ++k)
                    {
                        const double t = (double) (k - lastSet) / (double) (f - lastSet);
                        corr[(size_t) k] = corr[(size_t) lastSet] * (1.0 - t) + corr[(size_t) f] * t;
                    }
            }
            lastSet = f;
        }

        // nothing under the Gate moves
        for (int f = 0; f < numFrames; ++f)
            if (a.levelDb[(size_t) f] < gate) { corr[(size_t) f] = 0.0; set[(size_t) f] = 0; }

        // no steps anywhere: a 10 ms smoothing over the whole line
        {
            std::vector<double> c (corr);
            smoothBothWays (c, 0.010 / frameSeconds * 0.5, 0.0);
            for (int f = 0; f < numFrames; ++f)
                if (a.voiced[(size_t) f] || set[(size_t) f]) corr[(size_t) f] = c[(size_t) f];
        }

        for (int f = 0; f < numFrames; ++f)
            if (a.voiced[(size_t) f])
                p[(size_t) f] += corr[(size_t) f];
    }

    for (int f = 0; f < numFrames; ++f)
        if (a.voiced[(size_t) f])
        {
            const double c = (p[(size_t) f] - a.midi[(size_t) f]) * 100.0;
            shift[(size_t) f] = std::abs (c) < 0.01 ? 0.0f : (float) c;
        }
    return shift;
}

std::vector<float> tunedLine (const Analysis& a, const std::vector<float>& shift)
{
    std::vector<float> out (a.midi.size(), 0.0f);
    for (std::size_t f = 0; f < out.size() && f < shift.size(); ++f)
        if (a.voiced[f]) out[f] = a.midi[f] + shift[f] / 100.0f;
    return out;
}

KeyGuess findKey (const Analysis& a)
{
    KeyGuess g;
    if (a.notes.empty()) return g;

    // the band's tuning: where the note centres sit against A 440, by their circular average (long notes count most)
    double cs = 0.0, sn = 0.0, total = 0.0;
    for (const auto& n : a.notes)
    {
        if (! n.voice || n.levelDb < a.gateDb) continue;
        const double w = n.end - n.start;
        cs += w * std::cos (2.0 * pi * n.centre);
        sn += w * std::sin (2.0 * pi * n.centre);
        total += w;
    }
    const double ref = std::atan2 (sn, cs) / (2.0 * pi) * 100.0;
    g.refCents = std::round (std::clamp (ref, -50.0, 50.0));

    // how long each pitch class is held, against the standard key profiles (Krumhansl and Kessler)
    std::array<double, 12> held {};
    for (const auto& n : a.notes)
    {
        if (! n.voice || n.levelDb < a.gateDb) continue;
        const int pc = ((int) std::lround (n.centre - g.refCents / 100.0) % 12 + 12) % 12;
        held[(size_t) pc] += n.end - n.start;
    }
    static constexpr std::array<double, 12> maj { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 },
                                            mnr { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    auto corr = [] (const std::array<double, 12>& prof, int k, const std::array<double, 12>& h)
    {
        double mp = 0, mh = 0;
        for (int i = 0; i < 12; ++i) { mp += prof[(size_t) i]; mh += h[(size_t) i]; }
        mp /= 12; mh /= 12;
        double num = 0, dp = 0, dh = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = prof[(size_t) ((i - k + 12) % 12)] - mp, y = h[(size_t) i] - mh;
            num += x * y; dp += x * x; dh += y * y;
        }
        return dp > 0 && dh > 0 ? num / std::sqrt (dp * dh) : 0.0;
    };
    double best = -2, second = -2;
    for (int k = 0; k < 12; ++k)
        for (int sc = 0; sc < 2; ++sc)
        {
            const double c = corr (sc == 0 ? maj : mnr, k, held);
            if (c > best) { second = best; best = c; g.key = k; g.scale = sc; }
            else if (c > second) second = c;
        }
    g.confidence = std::clamp ((best - second) * 4.0 + 0.5 * std::max (0.0, best), 0.0, 1.0);
    return g;
}

//==============================================================================
std::vector<std::pair<std::size_t, std::size_t>> phrases (const Analysis& a, const std::vector<float>& shift)
{
    std::vector<std::pair<std::size_t, std::size_t>> out;
    const int numFrames = (int) a.midi.size();
    const int join = (int) std::lround (0.06 / frameSeconds);     // voiced stretches this close are one phrase
    const double margin = 0.01 * a.rate;
    const int stillJoin = (int) std::lround (0.1 / frameSeconds);    // a moment this still inside a moved run is part of it
    const int stillPad = (int) std::lround (0.03 / frameSeconds);    // still frames kept round a moved run: grains back on the marks

    for (int f = 0; f < numFrames;)
    {
        if (! a.voiced[(size_t) f]) { ++f; continue; }
        int e = f;
        for (;;)
        {
            while (e < numFrames && a.voiced[(size_t) e]) ++e;
            int g = e;
            while (g < numFrames && ! a.voiced[(size_t) g] && g - e <= join) ++g;
            if (g < numFrames && a.voiced[(size_t) g] && g - e <= join) { e = g; continue; }
            break;
        }
        // inside the stretch, only where the line moves (and a little round it): a guitar ringing on under the voice keeps
        // a stretch voiced from one sung note to the next, and between them it must stay the raw take to the last sample
        const auto moved = [&] (int k) { return (size_t) k < shift.size() && shift[(size_t) k] != 0.0f; };
        for (int k = f; k < e;)
        {
            if (! moved (k)) { ++k; continue; }
            int r = k;
            for (;;)
            {
                while (r < e && moved (r)) ++r;
                int g = r;
                while (g < e && ! moved (g) && g - r <= stillJoin) ++g;
                if (g < e && moved (g)) { r = g; continue; }
                break;
            }
            const int f0 = k - stillPad, f1 = r + stillPad;
            const double from = f0 <= f ? std::max (0.0, (double) f * a.frameHop - margin) : (double) f0 * a.frameHop;
            const double to = f1 >= e ? std::min ((double) a.length, (double) e * a.frameHop + margin) : (double) f1 * a.frameHop;
            out.emplace_back ((size_t) from, (size_t) to);
            k = r;
        }
        f = e;
    }
    return out;
}

void render (const std::vector<const float*>& in, const std::vector<float*>& out, const Analysis& a,
             const std::vector<float>& shift, std::size_t from, std::size_t to)
{
    if (in.empty() || in.size() != out.size() || a.empty() || a.marks.size() < 2)
        return;
    const std::size_t n = a.length;
    const auto& marks = a.marks;
    const int numFrames = (int) a.midi.size();

    auto ratioAt = [&] (double pos) -> double
    {
        const double fpos = pos / a.frameHop - 0.5;
        const int f0 = std::clamp ((int) std::floor (fpos), 0, numFrames - 1), f1 = std::min (f0 + 1, numFrames - 1);
        const double t = std::clamp (fpos - f0, 0.0, 1.0);
        const double c = shift[(size_t) f0] * (1.0 - t) + shift[(size_t) f1] * t;
        return std::pow (2.0, c / 1200.0);
    };
    auto nearestMark = [&] (double t) -> std::size_t
    {
        auto it = std::lower_bound (marks.begin(), marks.end(), t);
        if (it == marks.end()) return marks.size() - 1;
        if (it == marks.begin()) return 0;
        const auto i = (size_t) (it - marks.begin());
        return (t - marks[i - 1] <= marks[i] - t) ? i - 1 : i;
    };

    std::vector<double> acc, wsum;
    for (const auto& ph : phrases (a, shift))
    {
        if (ph.second <= from || ph.first >= to) continue;

        // the phrase starts and ends on marks
        std::size_t i0 = nearestMark ((double) ph.first), i1 = nearestMark ((double) ph.second);
        if (i1 <= i0 + 2) continue;
        const double start = marks[i0], end = marks[i1];

        // where the grains are laid: from the first mark, each the local period (over the ratio) after the last;
        // unvoiced grains are laid on their own marks, which brings the grains back in step after every note
        std::vector<double> syn;
        std::vector<std::size_t> src;
        double t = start;
        while (t < end)
        {
            const std::size_t i = nearestMark (t);
            syn.push_back (t);
            src.push_back (i);
            const double ratio = ratioAt (t);
            if (a.markVoiced[i] && i + 1 < marks.size() && a.markVoiced[i + 1] && ratio != 1.0)
                t += (marks[i + 1] - marks[i]) / ratio;
            else
                t = marks[std::min (marks.size() - 1, (std::size_t) (std::upper_bound (marks.begin(), marks.end(), t + 0.5) - marks.begin()))];
            if (syn.size() > 4 * marks.size()) break;      // never: a guard against a mark list that does not move on
        }
        syn.push_back (end);
        src.push_back (i1);

        const std::size_t base = (size_t) std::floor (start);
        const std::size_t span = (size_t) std::ceil (end) - base + 1;
        for (std::size_t ch = 0; ch < in.size(); ++ch)
        {
            acc.assign (span, 0.0);
            wsum.assign (span, 0.0);
            const float* x = in[ch];
            for (std::size_t j = 0; j < syn.size(); ++j)
            {
                const std::size_t i = src[j];
                const double aPrev = i > 0 ? marks[i] - marks[i - 1] : 1e9, aNext = i + 1 < marks.size() ? marks[i + 1] - marks[i] : 1e9;
                const double sPrev = j > 0 ? syn[j] - syn[j - 1] : aPrev, sNext = j + 1 < syn.size() ? syn[j + 1] - syn[j] : aNext;
                const double L = std::max (1.0, std::min (aPrev, sPrev)), R = std::max (1.0, std::min (aNext, sNext));
                const double centre = syn[j], offset = marks[i] - centre;
                const long long k0 = (long long) std::ceil (centre - L), k1 = (long long) std::floor (centre + R);
                for (long long k = std::max<long long> (k0, (long long) base); k <= k1 && k < (long long) (base + span); ++k)
                {
                    const double d = (double) k - centre;
                    const double w = grainWeight (d < 0 ? -d / L : d / R);
                    if (w <= 0.0) continue;
                    const double pos = (double) k + offset;
                    const double v = (pos == std::floor (pos)) ? ((pos >= 0 && pos < (double) n) ? (double) x[(size_t) pos] : 0.0) : readAt (x, n, pos);
                    acc[(size_t) k - base] += w * v;
                    wsum[(size_t) k - base] += w;
                }
            }

            float* y = out[ch];
            for (std::size_t k = 0; k < span && base + k < n; ++k)
            {
                const std::size_t s = base + k;
                if (s < from || s >= to) continue;
                y[s] = wsum[k] > 1e-6 ? (float) (acc[k] / wsum[k]) : x[s];
            }
        }
    }
}

} // namespace gigrig::tune
