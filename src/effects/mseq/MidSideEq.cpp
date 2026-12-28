#include "MidSideEq.h"

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace gigrig::fx
{

MidSideEq::MidSideEq()
{
    // Where each band starts: a low cut out of the way, a low shelf and a high shelf on the sides (the two Tom reaches for
    // first: lows to the middle, air to the edges), two bells for tone, a high cut out of the way. All of them off.
    static const int shapes[numBands] { loCut, loShelf, bell, bell, hiShelf, hiCut };
    static const int places[numBands] { stereo, side, stereo, stereo, side, stereo };
    static const float freqs[numBands] { 30.0f, 150.0f, 300.0f, 3000.0f, 8000.0f, 20000.0f };

    for (int b = 0; b < numBands; ++b)
    {
        const std::string k = "b" + std::to_string (b + 1), n = "B" + std::to_string (b + 1) + " ";
        auto& band = bands[(size_t) b];
        band.on    = addToggle (k + "on", n + "On", false);
        band.shape = addChoice (k + "type", n + "Type", { "Bell", "Lo Shelf", "Hi Shelf", "Lo Cut", "Hi Cut" }, shapes[b]);
        band.place = addChoice (k + "st", n + "St", { "Stereo", "Left", "Right", "Mid", "Side" }, places[b]);
        band.f     = addParam (k + "f", n + "Freq", "Hz", 20.0f, 20000.0f, freqs[b]);
        band.g     = addParam (k + "g", n + "Gain", "dB", -18.0f, 18.0f, 0.0f);
        band.q     = addParam (k + "q", n + "Q", "", 0.2f, 10.0f, 0.71f);
    }

    pWidth = addParam ("width", "Width", "%", 0.0f, 200.0f, 100.0f);
    pOut   = addParam ("out", "Out", "dB", -12.0f, 12.0f, 0.0f);
}

void MidSideEq::onPrepare (double, int)
{
    onReset();
}

void MidSideEq::onReset() noexcept
{
    for (auto& b : bands)
        b.filter.clear();
    ready = false;
}

void MidSideEq::update() noexcept
{
    const double rate = sampleRate();
    const double top = rate * 0.45;

    for (auto& b : bands)
    {
        const bool on = value (b.on) >= 0.5f;
        const int shape = (int) std::lround (value (b.shape));
        const int place = (int) std::lround (value (b.place));
        const double hz = std::min ((double) value (b.f), top), q = value (b.q), db = value (b.g);

        switch (shape)
        {
            case loShelf: b.filter.lowShelf (rate, hz, db); break;
            case hiShelf: b.filter.highShelf (rate, hz, db); break;
            case loCut:   b.filter.highPass (rate, hz, q); break;
            case hiCut:   b.filter.lowPass (rate, hz, q); break;
            default:      b.filter.bell (rate, hz, q, db); break;
        }

        // A band that has just been switched on, or moved to another place, starts from rest, so the memory it kept of one
        // signal is never heard on another.
        const bool works = on && ! b.filter.passes();
        if (works && (! b.works || place != b.placeNow))
            b.filter.clear();
        b.works = works;
        b.placeNow = place;
    }

    width = value (pWidth) * 0.01;
    out = dbToGain (value (pOut));
    ready = true;
}

void MidSideEq::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (anyChanged() || ! ready)
        update();

    if (numCh < 2)
    {
        float* x = ch[0];
        for (auto& b : bands)
            if (b.works && b.placeNow != side)
                for (int i = 0; i < n; ++i)
                    x[i] = b.filter.run (x[i], 0);

        if (out != 1.0)
            for (int i = 0; i < n; ++i)
                x[i] = (float) (x[i] * out);
        return;
    }

    float* l = ch[0];
    float* r = ch[1];

    for (auto& b : bands)
    {
        if (! b.works)
            continue;

        switch (b.placeNow)
        {
            case left:
                for (int i = 0; i < n; ++i) l[i] = b.filter.run (l[i], 0);
                break;
            case right:
                for (int i = 0; i < n; ++i) r[i] = b.filter.run (r[i], 1);
                break;
            case mid:
            case side:
                for (int i = 0; i < n; ++i)
                {
                    float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]);
                    if (b.placeNow == mid) m = b.filter.run (m, 0);
                    else                   s = b.filter.run (s, 0);
                    l[i] = m + s;
                    r[i] = m - s;
                }
                break;
            default:
                for (int i = 0; i < n; ++i) { l[i] = b.filter.run (l[i], 0); r[i] = b.filter.run (r[i], 1); }
                break;
        }
    }

    if (width != 1.0 || out != 1.0)
        for (int i = 0; i < n; ++i)
        {
            const double m = 0.5 * ((double) l[i] + r[i]), s = 0.5 * ((double) l[i] - r[i]) * width;
            l[i] = (float) ((m + s) * out);
            r[i] = (float) ((m - s) * out);
        }
}

//==============================================================================
void midSideEqChecks (const std::function<void (bool, const std::string&)>& check)
{
    constexpr double rate = 48000.0;
    constexpr int len = 48000;

    // A low sine only on the left and a high one in the middle: what each band does to the picture.
    auto run = [&] (MidSideEq& eq, std::vector<float>& l, std::vector<float>& r)
    {
        for (int at = 0; at < len; at += 64)
        {
            float* chans[2] { l.data() + at, r.data() + at };
            eq.process (chans, 2, std::min (64, len - at));
        }
    };
    auto rms = [] (const std::vector<float>& x, int from) { double s = 0; for (size_t i = (size_t) from; i < x.size(); ++i) s += (double) x[i] * x[i]; return std::sqrt (s / (double) (x.size() - (size_t) from)); };

    std::vector<float> l0 (len), r0 (len);
    for (int i = 0; i < len; ++i)
    {
        const double t = i / rate;
        const float lowLeft = (float) (0.3 * std::sin (2 * std::numbers::pi * 60 * t)), highMid = (float) (0.2 * std::sin (2 * std::numbers::pi * 5000 * t));
        l0[(size_t) i] = lowLeft + highMid;
        r0[(size_t) i] = highMid;
    }

    {
        MidSideEq eq; eq.prepare (rate, 64);
        auto l = l0, r = r0; run (eq, l, r);
        bool same = true;
        for (int i = 0; i < len; ++i) same = same && l[(size_t) i] == l0[(size_t) i] && r[(size_t) i] == r0[(size_t) i];
        check (same, "mid-side EQ: every band off, Width 100, Out 0: every sample as it came");
    }

    {
        // Lows to the middle: a low cut on the side at 150 Hz. The low sine on the left alone becomes half on each side.
        MidSideEq eq; eq.prepare (rate, 64);
        eq.setParam ("b1on", 1.0f); eq.setParam ("b1type", (float) MidSideEq::loCut); eq.setParam ("b1st", (float) MidSideEq::side);
        eq.setParam ("b1f", 150.0f); eq.setParam ("b1q", 0.71f);
        eq.prepare (rate, 64);
        std::vector<float> l (len), r (len);
        for (int i = 0; i < len; ++i) { l[(size_t) i] = (float) (0.3 * std::sin (2 * std::numbers::pi * 60 * i / rate)); r[(size_t) i] = 0.0f; }
        run (eq, l, r);
        std::vector<float> m (len / 2), d (len / 2);
        for (int i = 0; i < len / 2; ++i) { m[(size_t) i] = 0.5f * (l[(size_t) (i + len / 2)] + r[(size_t) (i + len / 2)]); d[(size_t) i] = 0.5f * (l[(size_t) (i + len / 2)] - r[(size_t) (i + len / 2)]); }
        const double mid = rms (m, 0), edge = rms (d, 0);
        check (edge < 0.2 * mid && std::abs (mid - 0.15 / std::sqrt (2.0)) < 0.002, "mid-side EQ: a low cut on the side moves a low note panned hard left into the middle (its side "
               + std::to_string (20 * std::log10 (edge / mid)) + " dB under its middle, the middle untouched)");
    }

    {
        // A Mid band never touches what is only on the sides: L - R is untouched, L + R moves.
        MidSideEq eq; eq.prepare (rate, 64);
        eq.setParam ("b3on", 1.0f); eq.setParam ("b3st", (float) MidSideEq::mid); eq.setParam ("b3f", 5000.0f); eq.setParam ("b3g", 6.0f);
        eq.prepare (rate, 64);
        auto l = l0, r = r0; run (eq, l, r);
        double sideErr = 0, sideRef = 0;
        for (int i = len / 2; i < len; ++i)
        {
            sideErr = std::max (sideErr, std::abs ((double) (l[(size_t) i] - r[(size_t) i]) - (double) (l0[(size_t) i] - r0[(size_t) i])));
            sideRef = std::max (sideRef, std::abs ((double) (l0[(size_t) i] - r0[(size_t) i])));
        }
        std::vector<float> m (len / 2); for (int i = 0; i < len / 2; ++i) m[(size_t) i] = 0.5f * (l[(size_t) (i + len / 2)] + r[(size_t) (i + len / 2)]);
        check (sideErr < 1.0e-5 * sideRef + 1.0e-7, "mid-side EQ: a Mid band leaves the sides' difference untouched");
        check (rms (m, 0) > 1.8 * 0.2 / std::sqrt (2.0), "mid-side EQ: a Mid bell of +6 dB at 5 kHz lifts the centre's 5 kHz by about 6 dB");
    }

    {
        // Width 0 is mono; on one channel only the Side's bands do nothing.
        MidSideEq eq; eq.prepare (rate, 64);
        eq.setParam ("width", 0.0f); eq.prepare (rate, 64);
        auto l = l0, r = r0; run (eq, l, r);
        double most = 0; for (int i = 0; i < len; ++i) most = std::max (most, std::abs ((double) l[(size_t) i] - r[(size_t) i]));
        check (most < 1.0e-6, "mid-side EQ: Width 0 is the two sides alike (mono)");

        MidSideEq one; one.prepare (rate, 64);
        one.setParam ("b5on", 1.0f); one.setParam ("b5g", 12.0f); one.prepare (rate, 64);
        auto x = l0;
        for (int at = 0; at < len; at += 64) { float* c[1] { x.data() + at }; one.process (c, 1, 64); }
        bool same = true; for (int i = 0; i < len; ++i) same = same && x[(size_t) i] == l0[(size_t) i];
        check (same, "mid-side EQ: on one channel a Side band has nothing to work on and changes no sample");
    }
}

} // namespace gigrig::fx
