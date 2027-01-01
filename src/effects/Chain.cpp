#include "../RtWatch.h"
#include "Chain.h"
#include "split/SplitBlocks.h"
#include "Registry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

namespace gigrig::fx
{

//==============================================================================
float SlotModel::param (const std::string& id, float fallback) const
{
    for (const auto& [k, v] : params)
        if (k == id)
            return v;

    return fallback;
}

void SlotModel::setParam (const std::string& id, float value)
{
    for (auto& [k, v] : params)
        if (k == id) { v = value; return; }

    params.emplace_back (id, value);
}

std::string SlotModel::text (const std::string& key) const
{
    for (const auto& [k, v] : texts)
        if (k == key)
            return v;

    return {};
}

void SlotModel::setText (const std::string& key, const std::string& value)
{
    for (auto& [k, v] : texts)
        if (k == key) { v = value; return; }

    texts.emplace_back (key, value);
}

SlotModel SlotModel::fresh (const std::string& type)
{
    SlotModel slot { type, true, {}, {} };

    // A newly added FET limiter starts on its circuit at Tom's own electric setting (31 Dec 2026: "New circuit with
    // same input setting at ratio of 4 for a starting point but level match the input"): Input 4.4, Attack 2.55,
    // Release 5, Ratio 4, Mix 82.7, and the Output that makes it as loud switched on as switched off. That Output was
    // found as the drives' bypass levels were (LevelMatch.cpp: Zwicker loudness on his dry take at the rig's level; at
    // -3.75 dB the two are within a fiftieth of a dB). The effect's own starts are untouched: saved sounds read as before.
    if (type == "comp")
    {
        slot.setParam ("circuit", 1.0f);
        slot.setParam ("input", 4.4f);
        slot.setParam ("output", -3.75f);
        slot.setParam ("attack", 2.55f);
        slot.setParam ("release", 5.0f);
        slot.setParam ("ratio", 0.0f);
        slot.setParam ("mix", 82.7f);
    }

    // A newly added vibrato starts just audible: Speed 3 Hz, Depth 10, Tom's pick off the listening page (31 Dec 2026;
    // 2 Hz at Depth 10 was barely there, the deep ones far too much). What is heard is how far the pitch
    // bends, Speed and Depth together. The effect's own start (5 Hz, 40) is untouched, so saved sounds read as before.
    if (type == "vibrato")
    {
        slot.setParam ("circuit", 1.0f);
        slot.setParam ("speed", 3.0f);
        slot.setParam ("depth", 10.0f);
    }

    // The green overdrive's tone stage from its circuit is Tom's pick (30 Dec 2026): a newly added one says so, as the
    // starter presets do. The switch still starts off in the effect, so every file saved before it reads as before.
    if (type == "ts")
        slot.setParam ("circuit", 1.0f);

    // A drive, boost or fuzz newly added starts as loud as the guitar with it switched off (Tom, 31 Dec 2026: "swap
    // drives and have it sound good straight away"; the table and how its levels were found: LevelMatch.cpp). Only
    // here: a saved preset or song keeps the level it was saved with, and the effect's own start is untouched.
    if (const auto* d = driveLevelFor (type); d != nullptr && d->bypass != DriveLevel::asItIs)
        slot.setParam (d->id, d->bypass);

    return slot;
}

namespace
{
    // The settings an effect keeps itself (ParamInfo::kept: the amp's tone knobs, per capture). A chain's model mirrors
    // them so the screens show them, but they never go into a preset or song: they would only be passed over there.
    bool keptSetting (const std::string& type, const std::string& id)
    {
        static std::mutex lock;
        static std::map<std::string, std::set<std::string>> known;
        std::lock_guard<std::mutex> l (lock);
        auto found = known.find (type);

        if (found == known.end())
        {
            std::set<std::string> ids;
            if (auto fx = makeEffect (type))
                for (const auto& p : fx->params())
                    if (p.kept)
                        ids.insert (p.id);
            found = known.emplace (type, std::move (ids)).first;
        }

        return found->second.count (id) > 0;
    }
}

std::string ChainModel::toText() const
{
    std::ostringstream s;
    s << "# GigRig effect chain. One effect per 'slot=' line, its settings below it.\n";

    for (const auto& slot : slots)
    {
        s << "slot=" << slot.type << "\n";
        s << "on=" << (slot.on ? 1 : 0) << "\n";

        for (const auto& [k, v] : slot.params)
            if (! keptSetting (slot.type, k))
                s << k << "=" << v << "\n";

        for (const auto& [k, v] : slot.texts)
            s << "text." << k << "=" << v << "\n";
    }

    return s.str();
}

size_t ChainModel::stackPoint() const
{
    auto at = slots.size();
    for (size_t k = 0; k < slots.size(); ++k)
        if (slots[k].type == "amp")
        {
            at = k;
            break;
        }

    // A volume pedal sitting right in front of the amp stays there: on Tom's board the drives
    // push the pedal and the pedal pushes the amp, so stacked drives go in front of the pedal.
    while (at > 0 && at < slots.size() && slots[at - 1].type == "volume")
        --at;

    return at;
}

int ChainModel::addFrom (const ChainModel& other, int maxSlots)
{
    const auto at = stackPoint();

    int added = 0;
    for (const auto& s : other.slots)
    {
        if ((int) slots.size() >= maxSlots)
            break;
        slots.insert (slots.begin() + (std::ptrdiff_t) (at + (size_t) added), s);
        ++added;
    }
    return added;
}

ChainModel ChainModel::fromText (const std::string& text, std::vector<std::string>* skipped)
{
    ChainModel m;
    std::istringstream lines (text);
    std::string line;
    bool inUnknown = false;

    while (std::getline (lines, line))
    {
        while (! line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();

        if (line.empty() || line[0] == '#')
            continue;

        const auto eq = line.find ('=');

        if (eq == std::string::npos)
            continue;

        const auto key = line.substr (0, eq), value = line.substr (eq + 1);

        if (key == "slot")
        {
            inUnknown = findEffectType (value) == nullptr;

            if (inUnknown)
            {
                if (skipped != nullptr) skipped->push_back (value);
                continue;
            }

            if ((int) m.slots.size() < Chain::maxSlots)
                m.slots.push_back ({ value, true, {}, {} });
            else
                inUnknown = true;

            continue;
        }

        if (inUnknown || m.slots.empty())
            continue;

        auto& slot = m.slots.back();

        if (key == "on")
            slot.on = value != "0";
        else if (key.rfind ("text.", 0) == 0)
            slot.setText (key.substr (5), value);
        else
        {
            char* end = nullptr;
            const float v = std::strtof (value.c_str(), &end);

            if (end != value.c_str() && std::isfinite (v))
                slot.setParam (key, v);
        }
    }

    return m;
}

//==============================================================================
Chain::Chain() = default;

Chain::~Chain()
{
    freeAll();
}

void Chain::freeAll()
{
    std::vector<Built*> all { pending.exchange (nullptr), retired.exchange (nullptr), live, fading };
    std::sort (all.begin(), all.end());
    all.erase (std::unique (all.begin(), all.end()), all.end());

    for (auto* b : all)
        delete b;

    live = fading = latest = nullptr;
}

Chain::Built* Chain::build (const ChainModel& m) const
{
    auto* b = new Built();

    for (const auto& sm : m.slots)
    {
        auto fx = makeEffect (sm.type);

        if (fx == nullptr)
            continue;

        for (const auto& [k, v] : sm.params)
            if (const int i = fx->paramIndex (k); i < 0 || ! fx->params()[(size_t) i].kept)
                fx->setParam (k, v);

        for (const auto& [k, v] : sm.texts)
            fx->setText (k, v);

        fx->prepare (rate, maxBlock);

        auto slot = std::make_unique<Slot>();
        slot->fx = std::move (fx);
        slot->on.store (sm.on);
        slot->mix = sm.on ? 1.0f : 0.0f;
        b->slots.push_back (std::move (slot));
    }

    return b;
}

void Chain::prepare (double sampleRate, int maxBlockSize)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock = std::max (16, maxBlockSize);
    fadeLength = std::max (1, (int) std::lround (rate * 0.010));
    wet.assign ((size_t) maxBlock, 0.0f);
    old.assign ((size_t) maxBlock, 0.0f);
    sideOld.assign ((size_t) maxBlock, 0.0f);
    wetSide.assign ((size_t) maxBlock, 0.0f);
    splitBase.assign ((size_t) maxBlock, 0.0f);
    splitDi.assign ((size_t) maxBlock, 0.0f);
    probe->prepare (rate);

    freeAll();
    live = latest = build (current);
    fadePos = 0;
}

void Chain::submit (Built* b)
{
    latest = b;

    // A set the audio thread never took is simply replaced.
    if (auto* untaken = pending.exchange (b))
        delete untaken;
}

namespace
{
    // A kept setting belongs to the effect (the amp's tone knobs, per capture): the model only mirrors it, so the screens show it.
    void mirrorKept (SlotModel& sm, const Effect& fx)
    {
        for (int p = 0; p < (int) fx.params().size(); ++p)
            if (const auto& info = fx.params()[(size_t) p]; info.kept && sm.param (info.id, info.def) != fx.getParam (p))
                sm.setParam (info.id, fx.getParam (p));
    }
}

void Chain::mirrorKeptSettings (const Built& b)
{
    for (size_t k = 0; k < b.slots.size() && k < current.slots.size(); ++k)
        if (b.slots[k]->fx != nullptr && b.slots[k]->fx->typeId() == current.slots[k].type)
            mirrorKept (current.slots[k], *b.slots[k]->fx);
}

void Chain::setModel (const ChainModel& m)
{
    current = m;

    if ((int) current.slots.size() > maxSlots)
        current.slots.resize ((size_t) maxSlots);

    // Not prepared yet (no audio running): build at once so the screen can show the settings;
    // prepare() builds again at the real rate.
    // (Only `latest` is asked: it is this thread's own, and it is null exactly when nothing was ever built. `live` is
    // the sound thread's from the moment there is one, and is not looked at from here; 18 Dec 2026, the thread detector.)
    if (latest == nullptr)
    {
        live = latest = build (current);
        mirrorKeptSettings (*latest);
        return;
    }

    auto* b = build (current);
    mirrorKeptSettings (*b);
    submit (b);
}

bool Chain::setModelGently (const ChainModel& m)
{
    bool same = latest != nullptr && m.slots.size() == current.slots.size() && latest->slots.size() == m.slots.size();

    for (size_t k = 0; same && k < m.slots.size(); ++k)
        same = m.slots[k].type == current.slots[k].type;

    if (! same)
    {
        setModel (m);
        return false;
    }

    for (size_t k = 0; k < m.slots.size(); ++k)
    {
        const auto& want = m.slots[k];
        auto* fx = latest->slots[k]->fx.get();
        setSlotOn ((int) k, want.on);

        for (int p = 0; p < (int) fx->params().size(); ++p)
        {
            const auto& info = fx->params()[(size_t) p];
            if (info.kept)
                continue;
            const float v = want.param (info.id, info.def);

            if (v != fx->getParam (p))
                fx->setParam (p, v);
        }

        for (const auto& key : fx->textKeys())
            if (const auto v = want.text (key); v != fx->getText (key) && ! (v.empty() && want.texts.empty()))
                fx->setText (key, v);
    }

    current = m;
    mirrorKeptSettings (*latest);
    return true;
}

void Chain::setSlotOn (int slot, bool on)
{
    if (slot < 0 || slot >= (int) current.slots.size())
        return;

    current.slots[(size_t) slot].on = on;

    if (latest != nullptr && slot < (int) latest->slots.size())
        latest->slots[(size_t) slot]->on.store (on);
}

void Chain::setParam (int slot, int index, float value)
{
    auto* fx = effect (slot);

    if (fx == nullptr || index < 0 || index >= (int) fx->params().size())
        return;

    fx->setParam (index, value);
    current.slots[(size_t) slot].setParam (fx->params()[(size_t) index].id, fx->getParam (index));
    if (fx->params()[(size_t) index].kept)
        fx->keepSetting (index);
}

void Chain::setText (int slot, const std::string& key, const std::string& value)
{
    auto* fx = effect (slot);

    if (fx == nullptr)
        return;

    fx->setText (key, value);
    current.slots[(size_t) slot].setText (key, value);
    mirrorKept (current.slots[(size_t) slot], *fx);      // a new capture brings its own tone knobs
}

Effect* Chain::effect (int slot) const
{
    if (latest == nullptr || slot < 0 || slot >= (int) latest->slots.size())
        return nullptr;

    return latest->slots[(size_t) slot]->fx.get();
}

void Chain::collectGarbage()
{
    delete retired.exchange (nullptr);
}

int Chain::latencySamples() const
{
    // A split region (Split ... Amp side ... Join) delays the sound by its longer side, as Join lines them up.
    int total = 0, diSide = 0, ampSide = 0;
    Effect::Lane in = Effect::Lane::none;    // none, split (on the DI side) or ampSide

    if (latest != nullptr)
        for (const auto& s : latest->slots)
        {
            const auto lane = s->fx->lane();

            if (lane == Effect::Lane::split && in == Effect::Lane::none)          { in = lane; diSide = ampSide = 0; continue; }
            if (lane == Effect::Lane::ampSide && in == Effect::Lane::split)       { in = lane; continue; }

            if (lane == Effect::Lane::join && in != Effect::Lane::none)
            {
                int extraDi = 0, extraAmp = 0;
                const auto* j = static_cast<const SplitJoin*> (s->fx.get());
                SplitJoin::extras (diSide, ampSide, j->alignSamplesSet(), extraDi, extraAmp);
                const int both = std::max (std::min (diSide + extraDi, ampSide + j->maxLineUp()), std::min (ampSide + extraAmp, diSide + j->maxLineUp()));
                total += s->on.load() ? both : ampSide;                         // Join off: the amp side alone
                in = Effect::Lane::none;
                continue;
            }

            const int d = s->on.load() ? s->fx->latencySamples() : 0;
            (in == Effect::Lane::split ? diSide : in == Effect::Lane::ampSide ? ampSide : total) += d;
        }

    if (in == Effect::Lane::split)          total += diSide;        // no Join: the DI side is what goes on
    else if (in == Effect::Lane::ampSide)   total += ampSide;       // no Join: the amp side alone

    return total;
}

//==============================================================================
void Chain::runBuilt (Built& b, float* buffer, int n, int from, float* side) noexcept
{
    const float step = 1.0f / (float) fadeLength;
    const bool tapping = tapTo != nullptr && &b == live;
    const int probeAt = &b == live ? probe->slotNow() : -1;      // the Match button's slot (-1, nearly always: nothing listens)
    // Each effect of the row in use is timed as its own piece; an old row (fading or ringing out) as the chain's "rest".
    // An effect's lap is pressed as the next one starts (the loop below leaves an effect in three places) and after the last.
    BlockLaps* const laps = lapsTo;
    const bool lapEach = laps != nullptr && &b == live;
    const size_t first = (size_t) std::max (0, from);
    const auto lapFor = [this] (size_t slot) { return lapFirst + (int) std::min (slot, (size_t) BlockLaps::slotsTimed - 1); };

    // Split and Join (27 Dec 2026): in = where this slot stands, outside a split, on its DI side or on its amp side.
    // Each side's delay is added up as it runs, for Join to line the two up. Inside a split no side signal is kept.
    const size_t bytes = sizeof (float) * (size_t) n;
    Effect::Lane in = Effect::Lane::none;
    int diDelay = 0, ampDelay = 0;
    float* const sideOutside = side;

    for (size_t k = 0; k < first; ++k)          // starting part way (an old row ringing out): which side is that on?
    {
        const auto lane = b.slots[k]->fx->lane();
        if (lane == Effect::Lane::split && in == Effect::Lane::none)        { in = lane; std::memcpy (splitBase.data(), buffer, bytes); }
        else if (lane == Effect::Lane::ampSide && in == Effect::Lane::split) { in = lane; std::memset (splitDi.data(), 0, bytes); }
        else if (lane == Effect::Lane::join)                                 in = Effect::Lane::none;
    }
    if (in != Effect::Lane::none)
        side = nullptr;

    for (size_t k = first; k < b.slots.size(); ++k)
    {
        if (lapEach && k > first)
            laps->mark (lapFor (k - 1));

        if (tapping && (int) k == tapAt)
            std::memcpy (tapTo, buffer, sizeof (float) * (size_t) n);

        auto& s = *b.slots[k];
        s.fx->setTempo (tempo);
        const float target = s.on.load (std::memory_order_relaxed) ? 1.0f : 0.0f;

        switch (s.fx->lane())
        {
            case Effect::Lane::split:
                if (in == Effect::Lane::none)
                {
                    std::memcpy (splitBase.data(), buffer, bytes);
                    in = Effect::Lane::split;
                    diDelay = ampDelay = 0;
                    if (side != nullptr && sideHeard)       // a side signal made before a split ends at it (an amp is on one side)
                    {
                        std::memset (side, 0, bytes);
                        sideHeard = false;
                    }
                    side = nullptr;
                }
                continue;

            case Effect::Lane::ampSide:
                if (in == Effect::Lane::split)
                {
                    std::memcpy (splitDi.data(), buffer, bytes);
                    std::memcpy (buffer, splitBase.data(), bytes);
                    in = Effect::Lane::ampSide;
                }
                continue;

            case Effect::Lane::join:
                if (in == Effect::Lane::split)          // no Amp side: the effects since Split against the sound as it reached it
                {
                    std::memcpy (splitDi.data(), buffer, bytes);
                    std::memcpy (buffer, splitBase.data(), bytes);
                    ampDelay = 0;
                    in = Effect::Lane::ampSide;
                }
                s.fx->joinWith (in == Effect::Lane::ampSide ? splitDi.data() : nullptr, diDelay, ampDelay);
                in = Effect::Lane::none;
                side = sideOutside;
                break;                                  // then runs as any effect (off: the amp side alone, faded)

            case Effect::Lane::none:
                if (target == 1.0f)
                    (in == Effect::Lane::split ? diDelay : ampDelay) += s.fx->latencySamples();
                break;
        }

        // A side signal that reaches this effect from an earlier one (or from another chain: carrySide) is treated by
        // the effect's own rule (Effect::SideRule, 28 Dec 2026). The chain's own sound is worked on as it always was:
        // an effect that takes the side signal as a second channel gives the first the same samples either way.
        const auto rule = s.fx->sideRule();
        const bool carry = side != nullptr && (sideHeard || sideWarm > 0);
        const bool second = carry && (rule == Effect::SideRule::rides || rule == Effect::SideRule::follows);
        const bool ending = carry && rule == Effect::SideRule::ends;

        if (s.mix == 0.0f && target == 1.0f)
            s.fx->switchedOn();                         // the first block of its fade in (the vibrato's Rise Time starts here)

        // An effect that is off keeps running unheard, so switching it on never starts it from
        // cold (a cold start can thump) and the processor load is the same either way.
        if (s.mix == 1.0f && target == 1.0f)
        {
            const bool probing = probeAt == (int) k;
            if (probing)
                probe->hearIn (buffer, n);

            if (second)
                s.fx->processCarrying (buffer, side, n);
            else
                s.fx->process (&buffer, 1, n);

            if (ending)
            {
                std::memset (side, 0, bytes);
                sideHeard = false;
            }

            if (side != nullptr)
                if (const float* sd = s.fx->side())
                {
                    for (int i = 0; i < n; ++i)
                        side[i] += sd[i];
                    sideHeard = true;
                }

            if (probing)
                probe->hearOut (buffer, n);

            continue;
        }

        // Off, or fading in or out: run the effect on a copy and blend.
        std::memcpy (wet.data(), buffer, bytes);
        float* w = wet.data();

        if (second)
        {
            std::memcpy (wetSide.data(), side, bytes);
            s.fx->processCarrying (w, wetSide.data(), n);
        }
        else
            s.fx->process (&w, 1, n);

        if (s.mix == 0.0f && target == 0.0f)
            continue;

        const float* sd = side != nullptr ? s.fx->side() : nullptr;

        for (int i = 0; i < n; ++i)
        {
            s.mix = target > s.mix ? std::min (target, s.mix + step) : std::max (target, s.mix - step);
            buffer[i] += (w[i] - buffer[i]) * s.mix;
            if (second)
                side[i] += (wetSide[(size_t) i] - side[i]) * s.mix;     // the carried side signal fades across with the effect
            else if (ending)
                side[i] *= 1.0f - s.mix;                                // or fades out as an effect that ends it fades in
            if (sd != nullptr)
                side[i] += sd[i] * s.mix;       // the effect's own side signal fades with it
        }

        if (ending && s.mix == 1.0f)
            sideHeard = false;
        sideHeard = sideHeard || sd != nullptr;
    }

    if (laps != nullptr)
        laps->mark (lapEach ? (b.slots.size() > first ? lapFor (b.slots.size() - 1) : lapRest) : lapRest);
}

void Chain::retireFading() noexcept
{
    retired.store (fading);
    fading = nullptr;
    tailFrom = -1;
    ringing.store (false, std::memory_order_relaxed);
}

void Chain::process (float* buffer, int n) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (n <= 0 || n > maxBlock)
        return;

    processInner (buffer, n);

    // A side signal that has just stopped: its effects are run on silence for half a second more (see sideWarm).
    if (sideTo != nullptr)
        sideWarm = sideHeard ? (int) (0.5 * rate) : std::max (0, sideWarm - n);
}

void Chain::processInner (float* buffer, int n) noexcept
{

    // Start a change-over only once the last one's old set has been collected.
    if (fading == nullptr && retired.load() == nullptr)
    {
        if (auto* next = pending.exchange (nullptr))
        {
            fading = live;
            live = next;
            fadePos = 0;
            tailFrom = -1;

            // Does the old set have a delay or reverb sounding? Then it rings out.
            if (fading != nullptr && tailsOn.load (std::memory_order_relaxed))
                for (size_t k = 0; k < fading->slots.size() && tailFrom < 0; ++k)
                {
                    if (fading->slots[k]->fx->lane() != Effect::Lane::none)
                        break;      // a split ahead of any tail: a plain cross-fade (a tail inside a split rings with its row)
                    if (fading->slots[k]->mix > 0.0f && fading->slots[k]->fx->hasTail())
                        tailFrom = (int) k;
                }

            tailPos = 0;
            tailQuiet = 0;
            tailGain = 1.0f;
            tailStep = 0.0f;
            ringing.store (tailFrom >= 0, std::memory_order_relaxed);
        }
    }

    // The tap, where the row in use has no slot at that place (or there is no row yet): the sound as it came in,
    // or as it leaves. runBuilt writes over it when it passes the place.
    if (tapTo != nullptr && (live == nullptr || tapAt <= 0 || tapAt >= (int) live->slots.size()))
        std::memcpy (tapTo, buffer, sizeof (float) * (size_t) n);

    sideHeard = sideTo != nullptr && sideIn;
    if (sideTo != nullptr && ! sideIn)
        std::memset (sideTo, 0, sizeof (float) * (size_t) n);

    if (live == nullptr)
        return;

    const struct TapAtEnd
    {
        Chain& c; float* buffer; int n;
        ~TapAtEnd() { if (c.tapTo != nullptr && c.live != nullptr && c.tapAt >= (int) c.live->slots.size()) std::memcpy (c.tapTo, buffer, sizeof (float) * (size_t) n); }
    } tapAtEnd { *this, buffer, n };

    if (fading == nullptr)
    {
        runBuilt (*live, buffer, n, 0, sideTo);
        return;
    }

    // An old set's side signal is collected apart and faded as the old set's own sound is.
    float* const sideWas = sideTo != nullptr ? sideOld.data() : nullptr;
    if (sideWas != nullptr)
        std::memset (sideWas, 0, sizeof (float) * (size_t) n);

    // A side signal carried in goes through the old set too while the two fade across; an old set that is ringing
    // out is fed silence, and so is its side.
    const bool sideCame = sideHeard;
    if (sideWas != nullptr && sideCame && tailFrom < 0)
        std::memcpy (sideWas, sideTo, sizeof (float) * (size_t) n);

    if (tailFrom < 0)
    {
        // Change-over: old set and new set side by side, fading from one to the other.
        std::memcpy (old.data(), buffer, sizeof (float) * (size_t) n);
        runBuilt (*fading, old.data(), n, 0, sideWas);
        const bool oldHeard = sideHeard;
        sideHeard = sideCame;                       // each set starts from what came in, whatever the other did with it
        runBuilt (*live, buffer, n, 0, sideTo);
        sideHeard = sideHeard || oldHeard;

        for (int i = 0; i < n; ++i)
        {
            const float t = std::min (1.0f, (float) fadePos++ / (float) fadeLength);
            buffer[i] = old[(size_t) i] + (buffer[i] - old[(size_t) i]) * t;
            if (sideWas != nullptr)
                sideTo[i] = sideWas[i] + (sideTo[i] - sideWas[i]) * t;
        }

        if (fadePos >= fadeLength)
            retireFading();

        return;
    }

    // Ringing out. For the first 10 ms the playing fades out of the old set just in front of
    // its first delay or reverb (so nothing is cut short inside it) while the new set fades in.
    // After that the old set hears silence and only what is still sounding inside it comes out.
    const bool crossing = fadePos < fadeLength;
    int pos = fadePos;

    if (crossing)
    {
        std::memcpy (old.data(), buffer, sizeof (float) * (size_t) n);

        for (size_t k = 0; k < (size_t) tailFrom; ++k)      // what sits in front of the tail, as it was
        {
            auto& s = *fading->slots[k];
            s.fx->setTempo (tempo);

            if (s.mix > 0.0f)
            {
                std::memcpy (wet.data(), old.data(), sizeof (float) * (size_t) n);
                float* w = wet.data();
                s.fx->process (&w, 1, n);

                for (int i = 0; i < n; ++i)
                    old[(size_t) i] += (w[i] - old[(size_t) i]) * s.mix;
            }
        }

        for (int i = 0; i < n; ++i)
            old[(size_t) i] *= 1.0f - std::min (1.0f, (float) pos++ / (float) fadeLength);
    }
    else
    {
        std::memset (old.data(), 0, sizeof (float) * (size_t) n);
    }

    sideHeard = false;
    runBuilt (*fading, old.data(), n, tailFrom, sideWas);
    const bool oldHeard = sideHeard;
    sideHeard = sideCame;
    runBuilt (*live, buffer, n, 0, sideTo);
    sideHeard = sideHeard || oldHeard;

    // Ends: by itself once it has been quiet for 0.3 s; faded over the last second of its
    // longest time; or faded in 10 ms because another change is waiting for its turn.
    if (tailStep == 0.0f)
    {
        if (pending.load (std::memory_order_relaxed) != nullptr)
            tailStep = 1.0f / (float) fadeLength;
        else if ((double) tailPos > (maxTailSeconds - 1.0) * rate)
            tailStep = (float) (1.0 / rate);
    }

    float loudest = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float t = std::min (1.0f, (float) fadePos++ / (float) fadeLength);
        tailGain = std::max (0.0f, tailGain - tailStep);
        const float o = old[(size_t) i] * tailGain;
        loudest = std::max (loudest, std::abs (o));
        buffer[i] = buffer[i] * t + o;
        if (sideWas != nullptr)
            sideTo[i] = sideTo[i] * t + sideWas[i] * tailGain;
    }

    fadePos = std::min (fadePos, fadeLength);
    tailPos += n;
    tailQuiet = loudest < 1.0e-4f ? tailQuiet + n : 0;

    if (! crossing && (tailGain <= 0.0f || (double) tailQuiet > 0.3 * rate))
        retireFading();
}

void Chain::reset() noexcept
{
    if (live != nullptr)
        for (auto& s : live->slots)
            s->fx->reset();
}

void Chain::resetEach (const char* typeId) noexcept
{
    if (live != nullptr)
        for (auto& s : live->slots)
            // By its letters, never by where the word lives: two files' copies of "@tails" are one place in memory only when the
            // linker folds them, which the memory detector's build does not (found there 18 Dec 2026: no tail was ever reset).
            if (std::strcmp (typeId, tails) == 0)
            {
                if (s->fx->hasTail())
                    s->fx->restartTail();
            }
            else if (s->fx->typeId() == typeId)    // short ids fit inside the string itself: no memory is taken
                s->fx->reset();
}

} // namespace gigrig::fx
