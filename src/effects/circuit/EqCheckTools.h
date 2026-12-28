#pragma once

#include "../EffectChecks.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Tools shared by the two studio equalisers' own checks (programeq, consoleeq). 28 Dec 2026.

namespace gigrig::fx::eqcheck
{

using Settings = std::vector<std::pair<std::string, float>>;

inline std::unique_ptr<Effect> made (const std::string& id, const Settings& s, double rate)
{
    auto fx = makeEffect (id);
    for (const auto& [name, v] : s) fx->setParam (name, v);
    fx->prepare (rate, 64);
    fx->reset();
    return fx;
}

inline double db (double v)        { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

/** The gain of an effect at one frequency, in dB, heard with a quiet steady note (half a second to settle, half a
    second measured: use frequencies that are whole numbers of hertz and even, so the note fits the window). */
inline double gainDb (const std::string& id, const Settings& s, double hz, double rate, double level = 0.01)
{
    auto fx = made (id, s, rate);
    const auto y = test::run (*fx, test::sine (hz, 1.0, level, rate));
    return db (test::strength (y, y.size() / 2, hz, rate) / level);
}

/** Distortion of a steady note, in percent: harmonics 2 to 7 against the note itself. second / third: their own shares. */
struct Distortion { double total = 0.0, second = 0.0, third = 0.0, levelDb = 0.0; };

inline Distortion distortion (const std::string& id, const Settings& s, double hz, double level, double rate)
{
    auto fx = made (id, s, rate);
    const auto y = test::run (*fx, test::sine (hz, 1.0, level, rate));
    const size_t from = y.size() / 2;
    const double first = test::strength (y, from, hz, rate);
    Distortion d;
    double sum = 0.0;
    for (int h = 2; h <= 7; ++h)
    {
        const double a = test::strength (y, from, hz * h, rate) / std::max (first, 1.0e-12);
        sum += a * a;
        if (h == 2) d.second = 100.0 * a;
        if (h == 3) d.third = 100.0 * a;
    }
    d.total = 100.0 * std::sqrt (sum);
    d.levelDb = db (first / level);
    return d;
}

inline float biggestStep (const std::vector<float>& y, size_t from, size_t to)
{
    float top = 0.0f;
    for (size_t i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
        top = std::max (top, std::abs (y[i] - y[i - 1]));
    return top;
}

} // namespace gigrig::fx::eqcheck
