#include "ScarlettPreamps.h"

// JUCE_ALSA is set by this header (1 on Linux unless the build turns it off). Without it the test below
// is always false and the real card's half quietly drops out of the app: build 424 shipped that way
// (12 Dec 2026). CI's Linux job checks the app really calls ALSA's control functions.
#include <juce_audio_devices/juce_audio_devices.h>

#include <cmath>
#include <map>

#if JUCE_LINUX && JUCE_ALSA
 #include <alsa/asoundlib.h>
#endif

namespace gigrig
{

namespace
{
    /** The 4th gen Scarletts fcp-server knows, by the model in their name. */
    juce::String modelIn (const juce::String& name)
    {
        for (const auto* m : { "16i16", "18i16", "18i20" })
            if (name.containsIgnoreCase (m))
                return m;
        return {};
    }

    /** The card's own name: what JUCE puts before the comma in an ALSA device's name. */
    juce::String cardPart (const juce::String& deviceName)
    {
        return deviceName.upToFirstOccurrenceOf (",", false, false).trim();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The real card, through ALSA's control interface (alsa-lib, already linked for the sound itself).

#if JUCE_LINUX && JUCE_ALSA

namespace
{
    class AlsaCardControls final : public CardControls
    {
    public:
        explicit AlsaCardControls (juce::String device) : wanted (cardPart (device)), model (modelIn (device)) {}
        ~AlsaCardControls() override    { shut(); }

        bool open() override
        {
            shut();

            int c = -1, chosen = -1;
            juce::String chosenName;

            while (snd_card_next (&c) == 0 && c >= 0)
            {
                char* n = nullptr;
                if (snd_card_get_name (c, &n) != 0 || n == nullptr)
                    continue;

                const juce::String cn (n);
                std::free (n);

                if (cn == wanted)                    // the very card the sound is on
                {
                    chosen = c;
                    chosenName = cn;
                    break;
                }

                if (chosen < 0 && cn.containsIgnoreCase ("Scarlett") && model.isNotEmpty() && cn.containsIgnoreCase (model))
                {
                    chosen = c;
                    chosenName = cn;
                }
            }

            if (chosen < 0)
                return false;

            if (snd_ctl_open (&ctl, ("hw:" + juce::String (chosen)).toRawUTF8(), SND_CTL_NONBLOCK) < 0)
            {
                ctl = nullptr;
                return false;
            }

            found = chosenName + " (card " + juce::String (chosen) + ")";

            snd_ctl_elem_list_t* list = nullptr;
            if (snd_ctl_elem_list_malloc (&list) < 0)
                return true;

            if (snd_ctl_elem_list (ctl, list) == 0)
            {
                const auto count = snd_ctl_elem_list_get_count (list);
                if (count > 0 && snd_ctl_elem_list_alloc_space (list, count) == 0)
                {
                    if (snd_ctl_elem_list (ctl, list) == 0)
                        for (unsigned int i = 0; i < snd_ctl_elem_list_get_used (list); ++i)
                            ids[juce::String (snd_ctl_elem_list_get_name (list, i))] = snd_ctl_elem_list_get_numid (list, i);

                    snd_ctl_elem_list_free_space (list);
                }
            }

            snd_ctl_elem_list_free (list);
            return true;
        }

        juce::String cardName() const override     { return found; }

        Info info (const juce::String& control) const override
        {
            Info out;
            const auto it = ids.find (control);
            if (ctl == nullptr || it == ids.end())
                return out;

            snd_ctl_elem_info_t* inf = nullptr;
            snd_ctl_elem_info_alloca (&inf);
            snd_ctl_elem_info_set_numid (inf, it->second);
            if (snd_ctl_elem_info (ctl, inf) < 0)
                return out;

            out.exists = true;

            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wswitch-enum")   // alsa-lib has more kinds than the helper uses
            switch (snd_ctl_elem_info_get_type (inf))
            {
                case SND_CTL_ELEM_TYPE_BOOLEAN:
                    out.kind = Info::Kind::boolean;
                    break;

                case SND_CTL_ELEM_TYPE_INTEGER:
                {
                    out.kind = Info::Kind::integer;
                    out.min = snd_ctl_elem_info_get_min (inf);
                    out.max = snd_ctl_elem_info_get_max (inf);

                    snd_ctl_elem_id_t* id = nullptr;
                    snd_ctl_elem_id_alloca (&id);
                    snd_ctl_elem_info_get_id (inf, id);
                    long lo = 0, hi = 0;
                    if (snd_ctl_get_dB_range (ctl, id, &lo, &hi) == 0 && hi > lo)
                    {
                        out.hasDb = true;
                        out.minDb = (float) lo / 100.0f;
                        out.maxDb = (float) hi / 100.0f;
                    }
                    break;
                }

                case SND_CTL_ELEM_TYPE_ENUMERATED:
                {
                    out.kind = Info::Kind::enumerated;
                    const auto n = snd_ctl_elem_info_get_items (inf);
                    for (unsigned int i = 0; i < n; ++i)
                    {
                        snd_ctl_elem_info_set_item (inf, i);
                        if (snd_ctl_elem_info (ctl, inf) == 0)
                            out.items.add (snd_ctl_elem_info_get_item_name (inf));
                    }
                    break;
                }

                default:
                    break;
            }
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE

            kinds[control] = out.kind;
            return out;
        }

        bool read (const juce::String& control, long& value) override
        {
            const auto it = ids.find (control);
            if (ctl == nullptr || it == ids.end())
                return false;

            snd_ctl_elem_value_t* v = nullptr;
            snd_ctl_elem_value_alloca (&v);
            snd_ctl_elem_value_set_numid (v, it->second);
            if (snd_ctl_elem_read (ctl, v) < 0)
                return false;

            switch (kindOf (control))
            {
                case Info::Kind::boolean:    value = snd_ctl_elem_value_get_boolean (v, 0); return true;
                case Info::Kind::integer:    value = snd_ctl_elem_value_get_integer (v, 0); return true;
                case Info::Kind::enumerated: value = (long) snd_ctl_elem_value_get_enumerated (v, 0); return true;
                case Info::Kind::other:      return false;
            }
            return false;
        }

        bool write (const juce::String& control, long value) override
        {
            const auto it = ids.find (control);
            if (ctl == nullptr || it == ids.end())
                return false;

            snd_ctl_elem_value_t* v = nullptr;
            snd_ctl_elem_value_alloca (&v);
            snd_ctl_elem_value_set_numid (v, it->second);

            switch (kindOf (control))
            {
                case Info::Kind::boolean:    snd_ctl_elem_value_set_boolean (v, 0, value != 0); break;
                case Info::Kind::integer:    snd_ctl_elem_value_set_integer (v, 0, value); break;
                case Info::Kind::enumerated: snd_ctl_elem_value_set_enumerated (v, 0, (unsigned int) value); break;
                case Info::Kind::other:      return false;
            }

            return snd_ctl_elem_write (ctl, v) >= 0;
        }

    private:
        juce::String wanted, model, found;
        snd_ctl_t* ctl = nullptr;
        std::map<juce::String, unsigned int> ids;
        mutable std::map<juce::String, Info::Kind> kinds;

        Info::Kind kindOf (const juce::String& control) const
        {
            if (const auto k = kinds.find (control); k != kinds.end())
                return k->second;
            return info (control).kind;
        }

        void shut()
        {
            if (ctl != nullptr)
                snd_ctl_close (ctl);
            ctl = nullptr;
            ids.clear();
            kinds.clear();
            found.clear();
        }
    };
}

std::unique_ptr<CardControls> makeAlsaCardControls (const juce::String& deviceName)
{
    return std::make_unique<AlsaCardControls> (deviceName);
}

#else

std::unique_ptr<CardControls> makeAlsaCardControls (const juce::String&)
{
    return nullptr;     // Windows, or a build without ALSA: the rig cannot reach the unit's controls
}

#endif

// ---------------------------------------------------------------------------------------------------------------------

std::unique_ptr<PreampBackend> makeScarlettPreamps (const juce::String& deviceName)
{
    if (! deviceName.containsIgnoreCase ("Scarlett") || modelIn (deviceName).isEmpty())
        return nullptr;

    auto card = makeAlsaCardControls (deviceName);
    if (card == nullptr)
        return nullptr;

    return std::make_unique<ScarlettPreamps> (cardPart (deviceName), std::move (card));
}

ScarlettPreamps::ScarlettPreamps (juce::String unit, std::unique_ptr<CardControls> c)
    : unitName (unit.isNotEmpty() ? unit : juce::String ("Scarlett")), card (std::move (c))
{
}

float ScarlettPreamps::dbOf (const Sock& k, long step) const noexcept
{
    if (k.max <= k.min)
        return (float) step;
    return k.can.minDb + (float) (step - k.min) * (k.can.maxDb - k.can.minDb) / (float) (k.max - k.min);
}

long ScarlettPreamps::stepOf (const Sock& k, float db) const noexcept
{
    if (k.max <= k.min || k.can.maxDb <= k.can.minDb)
        return juce::jlimit (k.min, k.max, (long) std::lround (db));
    const auto f = (db - k.can.minDb) / (k.can.maxDb - k.can.minDb);
    return juce::jlimit (k.min, k.max, k.min + (long) std::lround (f * (float) (k.max - k.min)));
}

void ScarlettPreamps::look()
{
    looked = true;
    lastLook = juce::Time::getMillisecondCounter();
    ++lookCount;

    cardFound = card != nullptr && card->open();
    ready = false;

    for (int s = 0; s < numMixSockets; ++s)
    {
        auto& k = socks[(size_t) s];
        const auto keepGain = k.gainWritten;
        const auto keepInst = k.instWritten;
        const auto keepPhantom = k.phantomWritten;
        const auto keepAir = k.airWritten, keepSafe = k.safeWritten;
        k = Sock {};
        k.airWritten = keepAir;
        k.safeWritten = keepSafe;
        k.gainWritten = keepGain;       // what the rig wrote is still what it wrote, across a helper that restarted
        k.instWritten = keepInst;
        k.phantomWritten = keepPhantom;

        if (! cardFound)
            continue;

        if (const auto g = card->info (gainControl (s)); g.exists && g.kind == CardControls::Info::Kind::integer && g.max > g.min)
        {
            k.can.gain = true;
            k.min = g.min;
            k.max = g.max;
            k.can.minDb = g.hasDb ? g.minDb : (float) g.min;
            k.can.maxDb = g.hasDb ? g.maxDb : (float) g.max;
            ready = true;
        }

        if (const auto p = card->info (phantomControl (s)); p.exists && p.kind == CardControls::Info::Kind::boolean)
            k.can.phantom = true;

        if (const auto l = card->info (instControl (s)); l.exists && l.kind == CardControls::Info::Kind::enumerated)
        {
            for (int i = 0; i < l.items.size(); ++i)
            {
                if (l.items[i].equalsIgnoreCase ("Inst"))  k.instItem = i;
                if (l.items[i].equalsIgnoreCase ("Line"))  k.lineItem = i;
            }

            k.can.inst = k.instItem >= 0 && k.lineItem >= 0;
        }

        // Air (12 Dec 2026): the modes the rig offers are the first of Off, Presence, Presence + Drive the unit names, in that order.
        if (const auto a = card->info (airControl (s)); a.exists && a.kind == CardControls::Info::Kind::enumerated)
        {
            const char* words[] = { "Off", "Presence", "Presence + Drive" };
            for (int m = 0; m < 3; ++m)
                k.airItem[(size_t) m] = a.items.indexOf (words[m], true);
            k.can.air = k.airItem[0] < 0 || k.airItem[1] < 0 ? 0 : k.airItem[2] < 0 ? 2 : 3;
        }

        if (const auto f = card->info (safeControl (s)); f.exists && f.kind == CardControls::Info::Kind::boolean)
            k.can.safe = true;

        // Auto Gain (12 Dec 2026): a switch to start it and, if the unit has one, a word for how it ended.
        if (const auto a = card->info (autoControl (s)); a.exists && a.kind == CardControls::Info::Kind::boolean)
        {
            k.can.autoGain = true;
            if (const auto w = card->info (autoStatusControl (s)); w.exists && w.kind == CardControls::Info::Kind::enumerated)
                k.autoWords = w.items;
        }

        ready = ready || k.can.phantom || k.can.inst || k.can.air > 0 || k.can.safe || k.can.autoGain;
    }

    if (cardFound && ready)
        routeOutputs();
}

void ScarlettPreamps::routeOutputs()
{
    lastRouteCheck = juce::Time::getMillisecondCounter();

    if (! unitName.containsIgnoreCase ("18i16"))
    {
        routeText = "left as the unit has it (the rig sets it only on an 18i16)";
        return;
    }

    juce::StringArray was, problems;
    int changed = 0;

    for (int o = 0; o < numPinnedOutputs; ++o)
    {
        const auto name = outputRoute (o);
        const auto info = card->info (name);

        if (! info.exists || info.kind != CardControls::Info::Kind::enumerated)
        {
            problems.add ("no control \"" + name + "\"");
            continue;
        }

        const auto want = "PCM " + juce::String (o + 1);
        const int item = info.items.indexOf (want, true);
        long now = -1;

        if (item < 0)
        {
            problems.add ("output " + juce::String (o + 1) + " cannot play " + want);
            continue;
        }

        if (! card->read (name, now))
        {
            problems.add ("output " + juce::String (o + 1) + " could not be read");
            continue;
        }

        if (now == item)
            continue;

        was.add ("out " + juce::String (o + 1) + " was " + (now >= 0 && now < info.items.size() ? info.items[(int) now] : juce::String (now)));

        if (card->write (name, item))
        {
            ++changed;
            ++routesWritten;
        }
        else
        {
            problems.add ("output " + juce::String (o + 1) + " did not take " + want);
        }
    }

    // THE PHONE FEED (14 Dec 2026): the coaxial S/PDIF output plays PCM 9 and 10. Same rule as above: read, written only
    // where it differs, and put back if changed on the unit. A problem here is reported on its own and never makes the eight
    // outputs above read as wrong: the phone feed is an extra.
    juce::StringArray phoneProblems;
    for (int side = 0; side < 2; ++side)
    {
        const auto name = spdifRoute (side);
        const auto info = card->info (name);

        if (! info.exists || info.kind != CardControls::Info::Kind::enumerated)
        {
            phoneProblems.add ("no control \"" + name + "\" (the phone feed's S/PDIF output)");
            continue;
        }

        const auto want = "PCM " + juce::String (phoneFirstPcm + side);
        const int item = info.items.indexOf (want, true);
        long now = -1;

        if (item < 0)
        {
            phoneProblems.add ("S/PDIF " + juce::String (side + 1) + " cannot play " + want);
            continue;
        }
        if (! card->read (name, now))
        {
            phoneProblems.add ("S/PDIF " + juce::String (side + 1) + " could not be read");
            continue;
        }
        if (now == item)
            continue;

        was.add ("S/PDIF " + juce::String (side + 1) + " was " + (now >= 0 && now < info.items.size() ? info.items[(int) now] : juce::String (now)));

        if (card->write (name, item))
        {
            ++changed;
            ++routesWritten;
        }
        else
        {
            phoneProblems.add ("S/PDIF " + juce::String (side + 1) + " did not take " + want);
        }
    }

    // FIRMWARE 3.0 (the W1, 12 Dec 2026): monitor groups. An output in the Main (or Alt) group plays the GROUP's source for it,
    // whatever its "Analogue N Playback Enum" says: after the update OUT 1 and 2 played Mix A and Mix B (the unit's own mixer)
    // with their Analogue routing still reading PCM 1 and 2. So each group's source for output N is pinned to PCM N as well,
    // where the unit has the control (older firmware has none, and nothing changes there).
    for (const auto* group : { "Main", "Alt" })
        for (int o = 0; o < numPinnedOutputs; ++o)
        {
            const auto name = juce::String (group) + " Group Output " + juce::String (o + 1) + " Source Playback Enum";
            const auto info = card->info (name);
            if (! info.exists || info.kind != CardControls::Info::Kind::enumerated)
                continue;

            const auto want = "PCM " + juce::String (o + 1);
            const int item = info.items.indexOf (want, true);
            long now = -1;

            if (item < 0)
            {
                problems.add (juce::String (group) + " group output " + juce::String (o + 1) + " cannot play " + want);
                continue;
            }
            if (! card->read (name, now))
            {
                problems.add (juce::String (group) + " group output " + juce::String (o + 1) + " could not be read");
                continue;
            }
            if (now == item)
                continue;

            was.add (juce::String (group).toLowerCase() + " group out " + juce::String (o + 1) + " was "
                     + (now >= 0 && now < info.items.size() ? info.items[(int) now] : juce::String (now)));

            if (card->write (name, item))
            {
                ++changed;
                ++routesWritten;
            }
            else
            {
                problems.add (juce::String (group) + " group output " + juce::String (o + 1) + " did not take " + want);
            }
        }

    // The unit's big monitor knob turns analogue outputs 1 and 2 (OUT 1 and OUT 2) down by itself, and firmware 3.0's Master
    // (-127 to 0 dB; the update left it at -127) does too: read only, for the report and a warning when far down.
    quietDb = 0;
    if (const auto k = card->info ("Analogue 1 Playback Volume"); k.exists && k.kind == CardControls::Info::Kind::integer)
    {
        long v = 0;
        if (card->read ("Analogue 1 Playback Volume", v))
        {
            knobText = juce::String (v) + (v < 0 ? " dB: OUT 1 and OUT 2 are that much quieter than OUT 3 and 4. Turn the unit's monitor knob fully up for the rig's own levels"
                                                 : " dB (fully up)");
            quietDb = juce::jmin (quietDb, v);
        }
    }

    if (const auto m = card->info ("Master Playback Volume"); m.exists && m.kind == CardControls::Info::Kind::integer)
    {
        long v = 0;
        if (card->read ("Master Playback Volume", v))
        {
            knobText << "; Master " << juce::String (v) << (v < 0 ? " dB (down)" : " dB (fully up)");
            quietDb = juce::jmin (quietDb, v);
        }
    }

    if (! routed && changed > 0 && problems.isEmpty())
        firstSetText = was.joinIntoString (", ");      // what the unit had when the rig first set it, kept for the report (W1, 12 Dec 2026)

    if (routed && changed > 0)
    {
        // It was right, so the difference was made on the unit (or in Focusrite's own program) since: put back, and say so.
        ++putBacks;
        putBackAt = juce::Time::getMillisecondCounter();
        putBackText = was.joinIntoString (", ");
    }

    routed = routed || problems.isEmpty();

    const auto right = juce::String ("outputs 1 to 8 play the rig's returns 1 to 8 (OUT 1 to 4, In-ears 1 and 2), the unit's own mixer out of the road");
    routeText = problems.isEmpty() && changed == 0 ? "right (" + right + ")"
              : problems.isEmpty() ? "set: " + right + "; " + was.joinIntoString (", ")
              : "NOT RIGHT: " + problems.joinIntoString ("; ") + (changed > 0 ? "; set the rest (" + was.joinIntoString (", ") + ")" : juce::String());
    if (changed == 0 && firstSetText.isNotEmpty())
        routeText << "; set by the rig at the start, the unit had: " << firstSetText;
    if (putBacks > 0)
        routeText << "; changed on the unit and put back " << putBacks << " time(s), last: " << putBackText;
    routeText << (phoneProblems.isEmpty() ? "; S/PDIF out plays PCM 9 and 10 (the phone feed)"
                                          : "; PHONE FEED NOT ROUTED: " + phoneProblems.joinIntoString ("; "));
}

juce::String ScarlettPreamps::warning() const
{
    if (putBacks == 0 || (juce::uint32) (juce::Time::getMillisecondCounter() - putBackAt) >= warnFor)
    {
        if (quietDb <= quietWarnDb)
            return "OUT 1 and OUT 2 are turned down " + juce::String (-quietDb) + " dB on the " + unitName + " (its monitor knob or Master). "
                   "Turn the monitor knob fully up: the rig sets its own levels.";
        return {};
    }

    return "The " + unitName + "'s output routing was changed on the unit (" + putBackText + "). The rig put it back, so the "
           "outputs play the rig's mix again. If you pressed Direct monitor or loaded a preset in Focusrite's program, that was it.";
}

void ScarlettPreamps::readAll()
{
    bool anyFailed = false;

    for (auto& k : socks)
    {
        k.now.gainMoved = k.now.instMoved = k.now.phantomMoved = k.now.airMoved = k.now.safeMoved = false;

        if (! (k.can.gain || k.can.phantom || k.can.inst || k.can.air > 0 || k.can.safe || k.can.autoGain))
        {
            k.now.known = false;
            continue;
        }

        bool ok = true;
        long v = 0;

        if (k.can.gain)
        {
            if (card->read (gainControl ((int) (&k - socks.data())), v))
            {
                k.now.gainDb = dbOf (k, v);
                if (k.gainWritten >= 0 && v != k.gainWritten)
                {
                    k.now.gainMoved = true;     // the unit's own knob (or its Auto Gain): once
                    k.gainWritten = v;
                }
            }
            else ok = false;
        }

        if (k.can.phantom)
        {
            if (card->read (phantomControl ((int) (&k - socks.data())), v))
            {
                k.now.phantom = v != 0;
                if (k.phantomWritten >= 0 && (v != 0 ? 1 : 0) != k.phantomWritten)
                {
                    k.now.phantomMoved = true;  // the 48V button on the unit itself: once
                    k.phantomWritten = v != 0 ? 1 : 0;
                }
            }
            else ok = false;
        }

        if (k.can.inst)
        {
            if (card->read (instControl ((int) (&k - socks.data())), v))
            {
                const int i = v == k.instItem ? 1 : 0;
                k.now.inst = i != 0;
                if (k.instWritten >= 0 && i != k.instWritten)
                {
                    k.now.instMoved = true;
                    k.instWritten = i;
                }
            }
            else ok = false;
        }

        if (k.can.air > 0)
        {
            if (card->read (airControl ((int) (&k - socks.data())), v))
            {
                int mode = 0;
                for (int m = 0; m < k.can.air; ++m)
                    if (v == k.airItem[(size_t) m])
                        mode = m;
                k.now.air = mode;
                if (k.airWritten >= 0 && mode != k.airWritten)
                {
                    k.now.airMoved = true;      // the AIR button on the unit itself: once
                    k.airWritten = mode;
                }
            }
            else ok = false;
        }

        if (k.can.safe)
        {
            if (card->read (safeControl ((int) (&k - socks.data())), v))
            {
                k.now.safe = v != 0;
                if (k.safeWritten >= 0 && (v != 0 ? 1 : 0) != k.safeWritten)
                {
                    k.now.safeMoved = true;     // the SAFE button on the unit itself: once
                    k.safeWritten = v != 0 ? 1 : 0;
                }
            }
            else ok = false;
        }

        if (k.can.autoGain)
        {
            const int s = (int) (&k - socks.data());
            if (card->read (autoControl (s), v))
                k.now.autoRunning = v != 0;
            else ok = false;

            // A word the unit has not got is left empty; a status that cannot be read is not a failure of the socket.
            if (long w = -1; ! k.autoWords.isEmpty() && card->read (autoStatusControl (s), w))
                k.now.autoResult = w >= 0 && w < k.autoWords.size() ? k.autoWords[(int) w] : juce::String();
        }

        k.now.known = ok;
        anyFailed = anyFailed || ! ok;
    }

    if (anyFailed)
    {
        // The helper restarted (its controls came back under new numbers) or the unit went: look again next poll.
        ++readFailures;
        ready = false;
        looked = false;
    }
}

void ScarlettPreamps::poll()
{
    if (card == nullptr)
        return;

    if (! ready && (! looked || (int) (juce::Time::getMillisecondCounter() - lastLook) >= lookAgainMs))
        look();

    if (ready)
        readAll();

    if (ready && cardFound && (int) (juce::Time::getMillisecondCounter() - lastRouteCheck) >= routeCheckMs)
        routeOutputs();
}

PreampBackend::Socket ScarlettPreamps::socket (int s) const
{
    if (! ready || s < 0 || s >= numMixSockets)
        return {};
    return socks[(size_t) s].can;
}

PreampBackend::Reading ScarlettPreamps::read (int s) const
{
    if (! ready || s < 0 || s >= numMixSockets)
        return {};
    return socks[(size_t) s].now;
}

bool ScarlettPreamps::setGain (int s, float db)
{
    if (! ready || s < 0 || s >= numMixSockets || ! socks[(size_t) s].can.gain)
        return false;

    auto& k = socks[(size_t) s];
    const auto step = stepOf (k, db);
    if (! card->write (gainControl (s), step))
        return false;

    k.gainWritten = step;
    k.now.gainDb = dbOf (k, step);
    return true;
}

bool ScarlettPreamps::setPhantom (int s, bool on)
{
    if (! ready || s < 0 || s >= numMixSockets || ! socks[(size_t) s].can.phantom)
        return false;

    if (! card->write (phantomControl (s), on ? 1 : 0))
        return false;

    socks[(size_t) s].now.phantom = on;
    socks[(size_t) s].phantomWritten = on ? 1 : 0;
    return true;
}

bool ScarlettPreamps::setInst (int s, bool on)
{
    if (! ready || s < 0 || s >= numMixSockets || ! socks[(size_t) s].can.inst)
        return false;

    auto& k = socks[(size_t) s];
    if (! card->write (instControl (s), on ? k.instItem : k.lineItem))
        return false;

    k.instWritten = on ? 1 : 0;
    k.now.inst = on;
    return true;
}

bool ScarlettPreamps::setAir (int s, int mode)
{
    if (! ready || s < 0 || s >= numMixSockets || socks[(size_t) s].can.air == 0)
        return false;

    auto& k = socks[(size_t) s];
    mode = juce::jlimit (0, k.can.air - 1, mode);
    if (! card->write (airControl (s), k.airItem[(size_t) mode]))
        return false;

    k.airWritten = mode;
    k.now.air = mode;
    return true;
}

bool ScarlettPreamps::setSafe (int s, bool on)
{
    if (! ready || s < 0 || s >= numMixSockets || ! socks[(size_t) s].can.safe)
        return false;

    if (! card->write (safeControl (s), on ? 1 : 0))
        return false;

    socks[(size_t) s].safeWritten = on ? 1 : 0;
    socks[(size_t) s].now.safe = on;
    return true;
}

bool ScarlettPreamps::setAutoGain (int s, bool run)
{
    if (! ready || s < 0 || s >= numMixSockets || ! socks[(size_t) s].can.autoGain)
        return false;

    if (! card->write (autoControl (s), run ? 1 : 0))
        return false;

    socks[(size_t) s].now.autoRunning = run;
    return true;
}

juce::String ScarlettPreamps::status() const
{
    if (ready)
        return {};
    if (! looked)
        return "Looking for the " + unitName + "'s controls.";
    if (! cardFound)
        return "The " + unitName + "'s controls could not be opened. Is it switched on and plugged in?";

    return "The " + unitName + "'s Gain, 48 V and Inst need Focusrite's helper program fcp-server, which is not running. "
           "Install it once with linux/scarlett-controls.sh (docs/linux-setup.md, \"The Scarlett's controls\"); until then use the knobs on the unit.";
}

juce::String ScarlettPreamps::detail() const
{
    juce::String t;
    t << "  Card: " << (cardFound ? card->cardName() : juce::String ("not found")) << "; looked " << lookCount << " time(s)";
    if (readFailures > 0)
        t << "; " << readFailures << " read(s) failed and it looked again";

    int g = 0, p = 0, i = 0, a = 0, f = 0, u = 0;
    for (const auto& k : socks)
    {
        g += k.can.gain ? 1 : 0;
        p += k.can.phantom ? 1 : 0;
        i += k.can.inst ? 1 : 0;
        a += k.can.air > 0 ? 1 : 0;
        f += k.can.safe ? 1 : 0;
        u += k.can.autoGain ? 1 : 0;
    }
    t << ". Controls found: Gain on " << g << ", 48 V on " << p << ", Inst on " << i << " input(s); Air on " << a << ", Safe on " << f << ", Auto Gain on " << u << ".\n";
    if (routeText.isNotEmpty())
        t << "  Headphone sockets: " << routeText << ".\n";
    if (knobText.isNotEmpty())
        t << "  Unit's monitor knob: " << knobText << ".\n";
    return t;
}

} // namespace gigrig
