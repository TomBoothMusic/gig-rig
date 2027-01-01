#include "LevelMatch.h"
#include "Chain.h"
#include "Registry.h"

#include <algorithm>
#include <cstdio>

namespace gigrig::fx
{

//==============================================================================
// The table. HOW THE BYPASS LEVELS WERE FOUND (31 Dec 2026): Tom's own electric take (20 s of strumming and picking),
// turned down to the level the rig really sees (it peaks about -26 dBFS: half of full scale is one volt to the drives, so
// about a tenth of a volt), through each drive at the settings a newly added one has, and the level setting moved until
// the drive is as loud as the dry take by a hearing model (time-varying Zwicker loudness, ISO 532-1, the mean over the
// take, played at about 74 dB SPL; the same measure the circuit wah's level was matched with). By plain level the matched
// overdrives sit between 0.9 dB under the dry guitar and 1.9 dB over it (one that takes lows away has to be a little
// hotter to sound as loud), and the fuzz 5 dB under it: it holds every note and fills the whole spectrum, so it sounds
// far louder than its level says. The boost at 0 dB is already within a quarter of a dB (its Bright adds a little).
// They are a starting point only: with other knobs, another guitar or another interface gain, Match sets it again.
//
// The knob laws are each effect's own output at 0 to 10 against 10, measured with a quiet 440 Hz tone (a check measures
// them again, so a change to an effect's level pot shows here).
const std::vector<DriveLevel>& driveLevels()
{
    static const std::vector<DriveLevel> table
    {
        // On the Add list: a newly added one starts at bypass loudness.
        { "ts",           "level",  -8.9f, {} },    // with Circuit on, as a newly added one is (SlotModel::fresh)
        { "bd",           "level",  -6.5f, {} },
        { "bluescircuit", "level",   1.45f, { -100.0f, -37.44f, -29.81f, -24.62f, -20.37f, -16.62f, -13.17f, -9.89f, -6.69f, -3.46f, 0.0f } },
        { "horseman",     "output",  1.1f,  { -100.0f, -20.03f, -14.07f, -10.60f, -8.13f, -6.20f, -4.61f, -3.25f, -2.06f, -0.98f, 0.0f } },
        { "facefuzz",     "volume",  3.15f,  { -100.0f, -43.23f, -35.09f, -29.32f, -24.44f, -20.00f, -15.81f, -11.75f, -7.79f, -3.88f, 0.0f } },
        { "boost",        "boost",   0.0f, {} },
        // Retired, off the Add list: Match works on one in a saved chain; where it starts is left alone.
        { "klon",         "output", DriveLevel::asItIs, {} },
        { "marshall",     "level",  DriveLevel::asItIs, {} },
        { "fuzz",         "volume", DriveLevel::asItIs, {} },
    };

    return table;
}

const DriveLevel* driveLevelFor (const std::string& type)
{
    for (const auto& d : driveLevels())
        if (type == d.type)
            return &d;

    return nullptr;
}

float levelDbAt (const DriveLevel& d, float value)
{
    if (d.law.empty())
        return value;

    const int last = (int) d.law.size() - 1;
    const float v = std::clamp (value, 0.0f, (float) last);
    const int k = std::min ((int) v, last - 1);
    const float f = v - (float) k;

    if (k == 0)     // between 0 (silent) and 1: a straight line in volts, as the bottom of a pot is
    {
        const float g = f * std::pow (10.0f, d.law[1] / 20.0f);
        return g > 1.0e-5f ? 20.0f * std::log10 (g) : -100.0f;
    }

    return d.law[(size_t) k] + f * (d.law[(size_t) k + 1] - d.law[(size_t) k]);
}

float levelMovedBy (const DriveLevel& d, float now, float changeDb, float lo, float hi)
{
    if (d.law.empty())
        return std::clamp (now + changeDb, lo, hi);

    // The law only rises, so the place is found by halving.
    const float want = levelDbAt (d, now) + changeDb;
    float a = lo, b = hi;

    if (want <= levelDbAt (d, a)) return a;
    if (want >= levelDbAt (d, b)) return b;

    for (int i = 0; i < 40; ++i)
    {
        const float mid = 0.5f * (a + b);
        (levelDbAt (d, mid) < want ? a : b) = mid;
    }

    return 0.5f * (a + b);
}

//==============================================================================
// The matcher.

std::string LevelMatcher::levelWords (float v) const
{
    char text[64];
    if (unit == "dB")   std::snprintf (text, sizeof (text), "%s %+.1f dB", label.c_str(), (double) v);
    else                std::snprintf (text, sizeof (text), "%s %.1f", label.c_str(), (double) v);
    return text;
}

std::string LevelMatcher::start (Chain& chain, int slot)
{
    const auto& model = chain.model();

    if (slot < 0 || slot >= (int) model.slots.size())
        return "There is no effect at that place in the chain.";

    const auto& s = model.slots[(size_t) slot];
    const auto* d = driveLevelFor (s.type);
    auto* fx = chain.effect (slot);

    if (d == nullptr || fx == nullptr || fx->paramIndex (d->id) < 0)
        return "Match is for the drives, boosts and fuzzes: this effect has no level for it to set.";

    if (! s.on)
        return "Switch the effect on first: Match listens to what leaves it.";

    cancel();

    on = &chain;
    at = slot;
    drive = d;
    type = s.type;
    param = fx->paramIndex (d->id);
    const auto& info = fx->params()[(size_t) param];
    label = info.label;
    unit = info.unit;
    lo = info.min;
    hi = info.max;
    was = is = fx->getParam (param);
    rounds = 0;
    waited = 0.0;
    fraction = 0.0;
    lastDiff = 0.0;
    sumWeight = sumTarget = 0.0;
    now = State::listening;
    words = "Match: play now...";
    chain.watchSlot (slot);
    return {};
}

void LevelMatcher::cancel()
{
    if (on != nullptr && busy())
        on->watchSlot (-1);

    if (busy())
    {
        now = State::idle;
        words.clear();
    }
}

void LevelMatcher::finish (State s, const std::string& what)
{
    if (on != nullptr)
        on->watchSlot (-1);

    now = s;
    words = what;
    fraction = 0.0;
    report = what;
}

bool LevelMatcher::tick (double seconds)
{
    if (! busy() || on == nullptr)
        return false;

    // The chain changed under it (another preset, the effect moved, removed or switched off): stop, nothing more moves.
    const auto& model = on->model();
    if (at >= (int) model.slots.size() || model.slots[(size_t) at].type != type || ! model.slots[(size_t) at].on)
    {
        finish (State::failed, "Match stopped: the chain changed.");
        return false;
    }

    // The level moved by something else (Tom's knob, or a song or preset of the same shape loaded over it): stop and leave it
    // there. Worked on from the old figure, the next move would undo his and be saved.
    if (const auto* fx = on->effect (at); fx == nullptr || std::abs (fx->getParam (param) - is) > 1.0e-4f)
    {
        finish (State::failed, "Match stopped: the level was moved, so Match left it there. Press Match again to match from it.");
        return false;
    }

    waited += std::max (0.0, seconds);

    if (now == State::settling)
    {
        if (waited >= settleSeconds)
        {
            now = State::listening;
            waited = 0.0;
            on->watchSlot (at);        // the sums start afresh at the new level
        }
        return false;
    }

    const double need = rounds == 0 ? firstSeconds : nextSeconds;
    const auto h = on->slotHeard();
    fraction = std::clamp (h.seconds / need, 0.0, 1.0);

    {
        char text[96];
        std::snprintf (text, sizeof (text), rounds == 0 ? "Match: keep playing... %.1f of %.0f s" : "Match: checking... %.1f of %.1f s", std::min (h.seconds, need), need);
        words = text;
    }

    if (h.seconds < need)
    {
        if (waited >= giveUpSeconds)
            finish (State::failed, rounds == 0 ? "Match: no playing heard, so nothing was changed. Play, then press Match."
                                               : "Match stopped: the playing stopped. " + levelWords (is) + " (was " + levelWords (was) + ").");
        return false;
    }

    if (h.in <= 0.0 || h.out <= 0.0)
    {
        finish (State::failed, "Match: nothing comes out of the effect, so nothing was changed.");
        return false;
    }

    lastDiff = h.db();
    ++rounds;

    char diff[64];
    std::snprintf (diff, sizeof (diff), "%.1f dB %s", std::abs (lastDiff), lastDiff > 0.0 ? "louder than bypass" : "quieter than bypass");

    if (rounds == 1 && std::abs (lastDiff) <= withinDb)
    {
        finish (State::done, "Match: already as loud as bypass. " + levelWords (is) + ".");
        return false;
    }

    // Where the level should sit, by this stretch of playing: where it is, less what was heard (in the knob's own dB).
    // No two stretches of playing drive a pedal alike, so each one's answer is a little different: the level goes to
    // the average of them all, weighted by how long each was, and the match is done when a new stretch no longer moves
    // that average by a quarter of a dB. A stretch that reads 2 dB or more out after a move says the earlier answers
    // no longer hold (a level that is not the last thing in the pedal): the average starts again from it.
    const double here = (double) levelDbAt (*drive, is);

    if (rounds > 1 && std::abs (lastDiff) >= 2.0)
        sumWeight = sumTarget = 0.0;

    sumWeight += h.seconds;
    sumTarget += h.seconds * (here - lastDiff);
    const double target = sumTarget / sumWeight;
    const float next = levelMovedBy (*drive, is, (float) (target - here), lo, hi);
    const bool atEnd = (next <= lo || next >= hi) && std::abs (next - is) < 1.0e-4f;

    if (rounds > 1 && ! atEnd && std::abs (target - here) <= 0.25)
    {
        finish (State::done, "Matched: " + levelWords (is) + " (was " + levelWords (was) + ").");
        return false;
    }

    if (atEnd || rounds >= maxRounds)
    {
        finish (State::done, atEnd ? "Match: the knob is at its end, " + std::string (diff) + ". " + levelWords (is) + " (was " + levelWords (was) + ")."
                                   : "Matched: " + levelWords (is) + " (was " + levelWords (was) + "); the last stretch read " + diff + ".");
        return false;
    }

    on->setParam (at, param, next);
    is = on->effect (at) != nullptr ? on->effect (at)->getParam (param) : next;     // as the effect holds it, so the test above is exact
    now = State::settling;
    waited = 0.0;
    fraction = 0.0;
    words = "Match: " + levelWords (next) + ", checking...";
    return true;
}

} // namespace gigrig::fx
