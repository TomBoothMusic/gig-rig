#include "RtWatch.h"
#include "Mixer.h"
#include "InputPatch.h"

#include <algorithm>

#include "effects/Registry.h"
#include "effects/room/RoomReverb.h"

namespace gigrig
{

namespace
{
    float gainOf (float db) noexcept        { return db <= mixOffDb + 0.01f ? 0.0f : juce::Decibels::decibelsToGain (db); }

    float peakOf (const float* x, int n) noexcept
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (x, n);
        return juce::jmax (-range.getStart(), range.getEnd());
    }

    void raise (std::atomic<float>& peak, float value) noexcept
    {
        if (value > peak.load (std::memory_order_relaxed))
            peak.store (value, std::memory_order_relaxed);
    }

    /** dst += src * (a gain gliding from 'start' by 'step' each sample). */
    void addGliding (float* dst, const float* src, float start, float step, int n) noexcept
    {
        if (start == 0.0f && step == 0.0f)
            return;

        if (step == 0.0f)
        {
            juce::FloatVectorOperations::addWithMultiply (dst, src, start, n);
            return;
        }

        for (int i = 0; i < n; ++i)
            dst[i] += src[i] * (start + step * (float) i);
    }

    fx::SlotModel slot (const char* type, bool on, std::vector<std::pair<std::string, float>> params = {})
    {
        return { type, on, std::move (params), {} };
    }

    bool says (const fx::SlotModel& slot, const char* id)
    {
        for (const auto& p : slot.params)
            if (p.first == id)
                return true;

        return false;
    }

    /** The same blocks in the same order as 'shape', taking each block's settings from 'from'
        where it has that block. So a hand-edited or older preset can never change what a
        channel or an output is made of. */
    fx::ChainModel conform (const fx::ChainModel& from, const fx::ChainModel& shape)
    {
        fx::ChainModel m = shape;
        // A shape may hold one type twice (the recording mix's two mastering compressors, 28 Dec 2026): the first of them takes
        // the file's first of that type, the second its second, so each keeps its own settings.
        std::vector<bool> taken (from.slots.size(), false);

        for (auto& want : m.slots)
        {
            bool found = false;
            for (size_t h = 0; h < from.slots.size(); ++h)
                if (const auto& have = from.slots[h]; ! taken[h] && have.type == want.type)
                {
                    want = have;
                    found = true;
                    taken[h] = true;

                    // The channel compressor's Auto switch (28 Dec 2026): on, it is the original VCA unit, with that
                    // unit's own detector and timing; off, the compressor every build before had. A set-up saved
                    // before the switch existed says nothing about it and is that earlier compressor, so it stays
                    // one: no saved mix changes its sound. A fresh strip (the shape) says Auto in so many words.
                    if (want.type == "mixcomp" && ! says (want, "auto"))
                        want.setParam ("auto", 0.0f);

                    break;
                }

            // The recording mix's limiter became the looking-ahead mastering limiter (28 Dec 2026): an older file's limiter
            // keeps its switch, Ceiling and Release, and pulls nothing up (Thresh 0).
            if (! found && want.type == "masterlimit")
                for (const auto& have : from.slots)
                    if (have.type == "limiter")
                    {
                        want.on = have.on;
                        want.setParam ("threshold", 0.0f);
                        want.setParam ("ceiling", have.param ("ceiling", -1.0f));
                        want.setParam ("release", std::clamp (have.param ("release", 120.0f), 1.0f, 1000.0f));
                        want.setParam ("auto", 0.0f);
                        break;
                    }

            // The outputs' `tape` block became the saturator's Tape type (Tom, 28 Dec 2026): an older file's tape
            // settings move into band 1, which then sounds exactly as the tape did (a check in satChecks).
            if (! found && want.type == "sat")
                for (const auto& have : from.slots)
                    if (have.type == "tape")
                    {
                        want.on = have.on;
                        want.setParam ("b1type", 0.0f);
                        want.setParam ("b1drive", have.param ("drive", 4.0f));
                        want.setParam ("b1flav", have.param ("speed", 1.0f));
                        want.setParam ("b1out", have.param ("level", 0.0f));
                        break;
                    }
        }

        return m;
    }

    fx::ChainModel conformFx (const fx::ChainModel& from)
    {
        fx::ChainModel m;

        for (const auto& s : from.slots)
        {
            // The first, simple plate, room and hall have left the mixer (28 Dec 2026): a slot saved with one opens with the
            // steel plate or the classic digital reverb.
            const auto here = s.type == "plate" ? steelPlateFromSimple (s) : s.type == "room" ? classicFromRoom (s) : s.type == "hall" ? classicFromHall (s) : s;

            if (std::find (mixerFxChoices().begin(), mixerFxChoices().end(), here.type) != mixerFxChoices().end())
            {
                m.slots.push_back (here);
                break;
            }
        }

        if (m.slots.empty())
            m.slots.push_back (slot ("steelplate", true, { { "reverb", 70.0f } }));

        return m;
    }

    /** The EQ on what goes into a mixer effect: always exactly one mixeq, switched on (flat until moved). */
    fx::ChainModel conformFxEq (const fx::ChainModel& from)
    {
        fx::ChainModel m;

        for (const auto& s : from.slots)
            if (s.type == "mixeq")
            {
                m.slots.push_back (s);
                break;
            }

        if (m.slots.empty())
            m.slots.push_back (slot ("mixeq", true));

        m.slots[0].on = true;
        return m;
    }

    const char* const outputKeys[numMixOutputs] { "main", "monitor 1", "monitor 2", "fill 1", "fill 2", "fill 3", "fill 4" };
    const char* const recordWords[] { "none", "raw", "effects", "looper", "processed" };
    const char* const tapWords[] { "pre", "eq", "all" };
    const char* const sendTapWords[] { "post", "pre" };       // a send's own choice, in act files: never rename, only add

    juce::String num (float v)              { return juce::String (v, 2); }

    // What the live picture looks at, as one number the audio thread reads: the index, and a bit
    // each for "before its processing" and "an output". (Was 8 and 16 until a ninth channel came.)
    constexpr int lookBeforeBit = 32, lookOutputBit = 64;
    static_assert (numMixChannels < lookBeforeBit && numMixOutputs < lookBeforeBit);
    static_assert (recSlotRaw + numMixChannels <= MixRecorder::maxTracks, "the recorder needs a slot for every channel's raw copy");
    static_assert (recSlotLayer + numLayerOuts <= MixRecorder::maxTracks, "the recorder needs a slot for every loop layer");

    //==============================================================================
    // The text files. A file is a list of sections; a section starts with a line in square
    // brackets. Plain sections hold "key=value" lines; "processing" and "effect" sections hold
    // a row of blocks in the same form as an effects preset (slot=..., then its settings).
    // THE WORDS HERE ARE SAVED ON TOM'S DISK: never rename a section or a key, only add.

    void writeChannel (juce::String& t, int c, const MixChannelSetup& s)
    {
        t << "[channel " << (c + 1) << "]\n";
        t << "name=" << s.name << "\n";
        t << "on=" << (s.on ? 1 : 0) << "\n";
        t << "socket=" << (s.socket + 1) << "\n";
        t << "trim=" << num (s.trimDb) << "\n";
        if (s.gainDb >= 0.0f)                  // the interface's preamp Gain (7 Dec 2026): written only once it has been set
            t << "gain=" << num (s.gainDb) << "\n";
        if (s.inst >= 0)                       // the interface's Line / Inst switch (11 Dec 2026): written only once it has been set
            t << "inst=" << s.inst << "\n";
        if (s.phantom >= 0)                    // 48 V (12 Dec 2026, Tom): written only once set; 1 is only ever switched on after the rig asked
            t << "phantom=" << s.phantom << "\n";
        if (s.air >= 0)                        // the Scarlett's Air (12 Dec 2026): 0 Off, 1 Presence, 2 Presence + Drive; only once set
            t << "air=" << s.air << "\n";
        if (s.safe >= 0)                       // the Scarlett's Safe (12 Dec 2026): only once set
            t << "safe=" << s.safe << "\n";
        if (s.preampLayout >= 0 && (s.gainDb >= 0.0f || s.inst >= 0 || s.phantom >= 0 || s.air >= 0 || s.safe >= 0))    // the input layout those were set under (12 Dec 2026)
            t << "preamplayout=" << inputs::word ((inputs::Layout) s.preampLayout) << "\n";
        t << "fader=" << num (s.faderDb) << "\n";
        t << "mute=" << (s.mute ? 1 : 0) << "\n";
        t << "pan=" << num (s.pan) << "\n";
        for (int m = 0; m < numMixMonitors; ++m)
            t << "monitor" << (m + 1) << "=" << num (s.monDb[(size_t) m]) << "\n";
        for (int m = 0; m < numMixFills; ++m)
            t << "fill" << (m + 1) << "=" << num (s.fillDb[(size_t) m]) << "\n";
        for (int f = 0; f < numMixFx; ++f)
            t << "fx" << (f + 1) << "=" << num (s.fxDb[(size_t) f]) << "\n";
        // A send's own Pre or Post (7 Dec 2026): written only when it has one, so an act without them is as it always was.
        for (int m = 0; m < numMixMonitors; ++m)
            if (s.monTap[(size_t) m] >= 0)
                t << "monitor" << (m + 1) << "tap=" << sendTapWords[juce::jlimit (0, 1, s.monTap[(size_t) m])] << "\n";
        for (int m = 0; m < numMixFills; ++m)
            if (s.fillTap[(size_t) m] >= 0)
                t << "fill" << (m + 1) << "tap=" << sendTapWords[juce::jlimit (0, 1, s.fillTap[(size_t) m])] << "\n";
        if (s.preTap != TapPoint::afterCompressors)
            t << "pretap=" << tapWords[(int) s.preTap] << "\n";
        t << "iem=" << s.iem << "\n";
        t << "iemset=1\n";   // marks a file written since the in-ear channels were mended (30 Nov 2026)
        t << "record=" << recordWords[(int) s.record] << "\n";
        t << "direct=" << (s.directReturn + 1) << "\n";
        // A right side that is not the next channel along (7 Dec 2026) has a line of its own, and link= stays 0, so a build
        // from before it reads two ordinary channels and never pairs this one with whatever sits beside it.
        t << "link=" << (s.link && s.linkTo < 0 ? 1 : 0) << "\n";
        if (s.link && s.linkTo >= 0)
            t << "stereowith=" << (s.linkTo + 1) << "\n";
        t << "reclevel=" << num (s.recDb) << "\n";
        t << "recpan=" << num (s.recPan) << "\n";
        if (s.order != standardStripOrder)     // written only when rearranged, so a file in the standard order reads as it always did
            t << "order=" << stripOrderText (s.order) << "\n";
        if (s.compKey >= 0)                    // the compressor's key, a channel number; written only when there is one
            t << "compkey=" << (s.compKey + 1) << "\n";
        if (s.colour >= 0 && s.colour < numChannelColours)     // the strip's own colour (23 Dec 2026): written only when picked
            t << "colour=" << channelColourWords[s.colour] << "\n";
        if (s.eqKind > eqCurve && s.eqKind < numEqKinds)       // which equaliser the EQ's place holds (28 Dec 2026): written only when not the curve EQ
            t << "eq=" << eqKindWords[s.eqKind] << "\n";
        t << "[channel " << (c + 1) << " processing]\n" << juce::String (s.strip.toText());
        if (s.iem > 0)
            t << "[channel " << (c + 1) << " in-ear reverb]\n" << juce::String (s.iemVerb.toText());
    }

    /** withLevel = false leaves out the "return" line: an act holds an effect's sound, the venue its level (Tom, 6 Dec 2026). */
    void writeFx (juce::String& t, int f, const MixFxSetup& s, bool withLevel = true)
    {
        t << "[fx " << (f + 1) << "]\n";
        t << "name=" << s.name << "\n";
        t << "on=" << (s.on ? 1 : 0) << "\n";
        if (s.removed && ! s.on)                                // a slot Tom removed (1 Jan 2027): written only when set
            t << "removed=1\n";
        for (int m = 0; m < numMixMonitors; ++m)                // its own level in a monitor's in-ears (1 Jan 2027): written only once set
            if (s.earDb[(size_t) m] < earsAsMonitor)
                t << "ears" << (m + 1) << "=" << num (s.earDb[(size_t) m]) << "\n";
        if (s.duckKey >= 0)                                     // Duck (1 Jan 2027): written only while there is a key
            t << "duckkey=" << (s.duckKey + 1) << "\nduck=" << num (s.duckDb) << "\nduckthresh=" << num (s.duckThreshDb) << "\nduckrelease=" << num (s.duckReleaseMs) << "\n";
        if (s.colour >= 0 && s.colour < numChannelColours)     // the slot's own colour (28 Dec 2026): written only when picked
            t << "colour=" << channelColourWords[s.colour] << "\n";
        t << "lowcut=" << num (s.lowCutHz) << "\n";
        t << "highcut=" << num (s.highCutHz) << "\n";
        if (withLevel)
            t << "return=" << num (s.returnDb) << "\n";
        for (int m = 0; m < numMixMonitors; ++m)
            t << "monitor" << (m + 1) << "=" << num (s.monDb[(size_t) m]) << "\n";
        for (int m = 0; m < numMixFills; ++m)
            t << "fill" << (m + 1) << "=" << num (s.fillDb[(size_t) m]) << "\n";
        // reclevel= is read by builds before 27 Dec 2026 as a level against the return (here as against a return at 0 dB, so the
        // act never depends on the venue); recfx= is its own level now and wins.
        t << "reclevel=" << num (s.recDb) << "\n";
        t << "recfx=" << num (s.recDb) << "\n";
        t << "[fx " << (f + 1) << " effect]\n" << juce::String (s.effect.toText());
        t << "[fx " << (f + 1) << " eq]\n" << juce::String (s.eq.toText());
    }

    void writeOutput (juce::String& t, int o, const MixOutputSetup& s, bool withSockets)
    {
        t << "[output " << outputKeys[o] << "]\n";
        t << "name=" << s.name << "\n";
        t << "level=" << num (s.levelDb) << "\n";
        t << "mute=" << (s.mute ? 1 : 0) << "\n";
        t << "mono=" << (s.mono ? 1 : 0) << "\n";
        if (o > 0)
        {
            t << "prefader=" << (s.preFader ? 1 : 0) << "\n";      // for builds before 7 Dec 2026
            t << "sends=" << (s.preFader ? "pre" : "post") << "\n";
        }
        if (isMonitorOutput (o))
        {
            t << "tap=" << tapWords[(int) s.tap] << "\n";
            t << "inears=" << (s.inEars ? 1 : 0) << "\n";
            t << "knob=" << (s.knobEars ? "ears" : "wedge") << "\n";      // the MON knob (11 Dec 2026); words on Tom's disk
        }
        if (isFillOutput (o) || isMonitorOutput (o))       // a monitor's own since 14 Dec 2026 (one wedge for a duo)
            t << "source=" << (s.follow ? "main" : "sends") << "\n";
        if (withSockets)
        {
            t << "return=" << (s.firstReturn + 1) << "\n";
            t << "pair=" << (s.pair ? 1 : 0) << "\n";
        }
        t << "[output " << outputKeys[o] << " processing]\n" << juce::String (s.chain.toText());
    }

    /** The rig's own four XLR sockets (Tom, 9 Dec 2026): which one the main mix, each monitor and each fill leaves on, kept
        with the VENUE. "usual" = never chosen, "none", or 1 to 4 (Out 1, Out 2, Out 3, Out 4). THE SECTION NAME, THE KEYS AND
        THESE WORDS ARE ON TOM'S DISK: never rename them. A venue always writes it (so loading one puts every socket back); the
        rig's own memory only once one has been chosen. */
    const char* const rigSocketSection = "output sockets";

    bool anyRigSocket (const MixerSetup& s)
    {
        for (int o = 0; o < firstEarsOutput; ++o)
            if (s.output[(size_t) o].rigSocket != rigSocketUsual)
                return true;

        return false;
    }

    void writeRigSockets (juce::String& t, const MixerSetup& s)
    {
        t << "[" << rigSocketSection << "]\n";
        for (int o = 0; o < firstEarsOutput; ++o)
        {
            const int r = s.output[(size_t) o].rigSocket;
            t << outputKeys[o] << "=" << (r == rigSocketUsual ? juce::String ("usual") : r < 0 ? juce::String ("none") : juce::String (r + 1)) << "\n";
        }
    }

    /** The FOH fader (Tom, 10 Dec 2026). THE SECTION NAME AND ITS KEY ARE ON TOM'S DISK: never rename them. A file
        without the section (anything saved before that day) leaves the fader where it is. */
    const char* const fohSection = "foh";

    void writeFoh (juce::String& t, const MixerSetup& s)
    {
        t << "[" << fohSection << "]\nlevel=" << num (s.fohDb) << "\n";
    }

    /** Festival direct outs (Tom, 18 Dec 2026; MixerSetup::directOut), kept with the VENUE: for each of the rig's eight output
        signals the channel whose sound alone leaves there, or none. THE SECTION NAME, THE KEYS AND THE WORD "none" ARE ON TOM'S
        DISK: never rename them. A venue always writes it; a venue without it (saved before that day) has no direct outs. */
    const char* const directSection = "direct outs";
    const char* const directKeys[numDirectSockets] = { "out 1", "out 2", "out 3", "out 4", "iem 1 l", "iem 1 r", "iem 2 l", "iem 2 r" };

    bool anyDirectOut (const MixerSetup& s)
    {
        for (const int c : s.directOut)
            if (c >= 0)
                return true;

        return false;
    }

    void writeDirectOuts (juce::String& t, const MixerSetup& s)
    {
        t << "[" << directSection << "]\n";
        for (int k = 0; k < numDirectSockets; ++k)
        {
            const int c = s.directOut[(size_t) k];
            t << directKeys[k] << "=" << (c >= 0 && c < numMixChannels ? juce::String (c + 1) : juce::String ("none")) << "\n";
        }
    }

    /** The Recording tab's own settings: which mixes are written, and the recording mix's level, EQ and limiter. */
    void writeRecord (juce::String& t, const MixRecordSetup& s)
    {
        t << "[recording]\n";
        t << "mainmix=" << (s.mainMix ? 1 : 0) << "\n";
        t << "mix=" << (s.mix ? 1 : 0) << "\n";
        t << "effects=" << (s.fxTracks ? 1 : 0) << "\n";
        t << "soundcheck=" << (s.checkCopy ? 1 : 0) << "\n";
        t << "level=" << num (s.levelDb) << "\n";
        if (isRecordOrder (s.order) && recordRunOrder (s) != std::vector<int> (recRunOrder.begin(), recRunOrder.end()))
        {
            juce::StringArray o;
            for (const int k : s.order)
                o.add (juce::String (k));
            t << "order=" << o.joinIntoString (" ") << "\n";       // the master chain's own order (only when not standard)
        }
        t << "[recording processing]\n" << juce::String (s.chain.toText());
    }

    struct Section
    {
        juce::String name;
        juce::StringPairArray values;
        juce::String body;
    };

    std::vector<Section> parseSections (const juce::String& text)
    {
        std::vector<Section> sections;

        for (const auto& raw : juce::StringArray::fromLines (text))
        {
            const auto line = raw.trim();

            if (line.startsWithChar ('[') && line.endsWithChar (']'))
            {
                sections.push_back ({ line.substring (1, line.length() - 1).trim().toLowerCase(), {}, {} });
                continue;
            }

            if (sections.empty() || line.isEmpty() || line.startsWithChar ('#'))
                continue;

            auto& s = sections.back();
            s.body << line << "\n";

            if (line.containsChar ('='))
                s.values.set (line.upToFirstOccurrenceOf ("=", false, false).trim(), line.fromFirstOccurrenceOf ("=", false, false).trim());
        }

        return sections;
    }

    /** A file saved before the in-ear channels existed (build 180 and before) has channels 8 and 9
        as ordinary channels that are off, and builds 184 to 192 saved them again that way, so the
        in-ear channels never appeared (Tom, 30 Nov 2026). Such a channel, still with its starting
        name, becomes the in-ear channel it was meant to be. And because, with no in-ear channel to
        be found, the only way to get one was to make the vocal itself one, an ordinary vocal in the
        same old file that was made the in-ear channel for that monitor goes back to being ordinary. */
    void mendOldInEarChannels (MixerSetup& s, const std::array<bool, numMixChannels>& oldChannel)
    {
        const MixerSetup fresh = defaultMixerSetup();

        for (const int c : { 7, 8 })
        {
            auto& ch = s.channel[(size_t) c];
            const auto& start = fresh.channel[(size_t) c];
            if (! oldChannel[(size_t) c] || ch.iem != 0 || ch.name != start.name)
                continue;

            ch.iem = start.iem;
            ch.on = start.on;
            ch.faderDb = start.faderDb;
            ch.monDb = start.monDb;
            ch.fillDb = start.fillDb;
            ch.fxDb = start.fxDb;
            ch.record = start.record;
            ch.link = false;
            ch.linkTo = -1;

            for (int d = 0; d < 7; ++d)
                if (auto& other = s.channel[(size_t) d]; oldChannel[(size_t) d] && other.iem == start.iem)
                    other.iem = 0;
        }
    }

    // Sections added 4 Dec 2026. ON TOM'S DISK: never rename them or their keys.
    const char* const venueDaySection = "venue";               // in a venue file: "saved=2026-12-04"; in a last-time copy: "left=2026-12-04"
    const char* const actMainSection = "main compressors";     // in an act file: the main output's compressor, bus compressor and tape, as a row of blocks

    /** The main output's compressor, bus compressor and tape as a row of blocks: the part of the main output an act holds. */
    juce::String mainCompressorsText (const fx::ChainModel& chain)
    {
        fx::ChainModel part;
        if (chain.slots.size() == (size_t) numOutBlocks)
            for (const int k : mainActBlocks)
                part.slots.push_back (chain.slots[(size_t) k]);
        return juce::String (part.toText());
    }

    juce::String dayStamp()
    {
        const auto t = juce::Time::getCurrentTime();
        return juce::String (t.getYear()) + "-" + juce::String (t.getMonth() + 1).paddedLeft ('0', 2) + "-" + juce::String (t.getDayOfMonth()).paddedLeft ('0', 2);
    }

    /** "2026-12-04" as the screens say it, "4 Dec 2026". Anything else gives nothing. */
    juce::String dayWords (const juce::String& stamp)
    {
        static const char* const months[] { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
        const auto parts = juce::StringArray::fromTokens (stamp.trim(), "-", {});
        if (parts.size() != 3)
            return {};
        const int y = parts[0].getIntValue(), m = parts[1].getIntValue(), d = parts[2].getIntValue();
        if (y < 2000 || m < 1 || m > 12 || d < 1 || d > 31)
            return {};
        return juce::String (d) + " " + months[m - 1] + " " + juce::String (y);
    }

    enum Parts { channelParts = 1, fxParts = 2, mainPart = 4, monitorParts = 8, socketParts = 16, recordParts = 32, rigSocketPart = 64, directPart = 128 };

    /** Reads the sections a file has into 's' (what a file leaves out stays as it was). Returns the parts it found. */
    int readInto (MixerSetup& s, const juce::String& text, int wanted)
    {
        int found = 0;
        std::array<bool, numMixChannels> oldChannel {};   // a channel section with no iemset line (written before 30 Nov 2026)
        // A file with a channel's names and routing but none of its processing (Tom's "names and routing" acts, 14 Dec 2026:
        // "every sound stays as it was") leaves which EQ the place holds, the blocks' order and the compressor's key as they
        // were. Every act the rig saves has both sections, so for those a missing line still means the standard.
        std::array<bool, numMixChannels> sawProcessing {}, sawEq {}, sawOrder {}, sawKey {};
        std::array<int, numMixChannels> eqBefore {}, keyBefore {};
        std::array<StripOrder, numMixChannels> orderBefore {};
        for (int c = 0; c < numMixChannels; ++c)
        {
            eqBefore[(size_t) c] = s.channel[(size_t) c].eqKind;
            keyBefore[(size_t) c] = s.channel[(size_t) c].compKey;
            orderBefore[(size_t) c] = s.channel[(size_t) c].order;
        }

        for (const auto& sec : parseSections (text))
        {
            const auto words = juce::StringArray::fromTokens (sec.name, " ", {});
            const auto has = [&sec] (const char* key) { return sec.values.containsKey (key); };
            const auto f = [&sec] (const char* key) { return sec.values[key].getFloatValue(); };
            const auto b = [&sec] (const char* key) { return sec.values[key].getIntValue() != 0; };

            if (words[0] == "channel" && (wanted & channelParts) != 0)
            {
                const int c = words[1].getIntValue() - 1;
                if (c < 0 || c >= numMixChannels)
                    continue;

                auto& ch = s.channel[(size_t) c];
                found |= channelParts;

                if (words.size() > 2 && words[2] == "processing")
                {
                    sawProcessing[(size_t) c] = true;
                    ch.strip = conform (fx::ChainModel::fromText (sec.body.toStdString()), defaultStripModel());
                    continue;
                }

                if (words.size() > 2 && words[2] == "in-ear")
                {
                    ch.iemVerb = conformIemVerb (fx::ChainModel::fromText (sec.body.toStdString()));
                    continue;
                }

                if (has ("name"))    ch.name = sec.values["name"];

                // Tom, 30 Nov 2026: the label is IEM, as on a sound desk. Files saved before that say "(in-ears)".
                if (ch.name.endsWith (" (in-ears)"))
                    ch.name = ch.name.dropLastCharacters (10) + " (IEM)";

                if (has ("on"))      ch.on = b ("on");
                if (has ("socket"))  ch.socket = juce::jlimit (-1, numMixSockets - 1, sec.values["socket"].getIntValue() - 1);
                if (has ("trim"))    ch.trimDb = juce::jlimit (-24.0f, 24.0f, f ("trim"));
                // An act without the line holds no Gain: its channels leave their preamps alone (src/PreampControl.h).
                ch.gainDb = has ("gain") ? juce::jlimit (0.0f, 80.0f, f ("gain")) : gainNotSet;
                ch.inst = has ("inst") ? (sec.values["inst"].getIntValue() != 0 ? 1 : 0) : instNotSet;     // the same for Line / Inst (11 Dec 2026)
                ch.phantom = has ("phantom") ? (sec.values["phantom"].getIntValue() != 0 ? 1 : 0) : instNotSet;    // and 48 V (12 Dec 2026)
                ch.air = has ("air") ? juce::jlimit (0, 2, sec.values["air"].getIntValue()) : instNotSet;             // Air and Safe (12 Dec 2026)
                ch.safe = has ("safe") ? (sec.values["safe"].getIntValue() != 0 ? 1 : 0) : instNotSet;
                ch.preampLayout = -1;
                if (inputs::Layout l; has ("preamplayout") && inputs::fromWord (sec.values["preamplayout"].trim(), l))
                    ch.preampLayout = (int) l;
                if (has ("fader"))   ch.faderDb = juce::jlimit (mixOffDb, 10.0f, f ("fader"));
                if (has ("mute"))    ch.mute = b ("mute");
                if (has ("pan"))     ch.pan = juce::jlimit (-1.0f, 1.0f, f ("pan"));
                for (int m = 0; m < numMixMonitors; ++m)
                    if (const auto key = "monitor" + juce::String (m + 1); sec.values.containsKey (key))
                        ch.monDb[(size_t) m] = juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue());
                for (int m = 0; m < numMixFills; ++m)
                    if (const auto key = "fill" + juce::String (m + 1); sec.values.containsKey (key))
                        ch.fillDb[(size_t) m] = juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue());
                // A send's own Pre or Post: an act without the line has none (the send goes by its output's choice).
                ch.monTap = sendTapsAsOutput<numMixMonitors>();
                ch.fillTap = sendTapsAsOutput<numMixFills>();
                ch.preTap = TapPoint::afterCompressors;
                if (has ("pretap"))
                    for (int k = 0; k < 3; ++k)
                        if (sec.values["pretap"] == tapWords[k])
                            ch.preTap = (TapPoint) k;
                for (int m = 0; m < numMixMonitors; ++m)
                    if (const auto key = "monitor" + juce::String (m + 1) + "tap"; sec.values.containsKey (key))
                        for (int k = 0; k < 2; ++k)
                            if (sec.values[key] == sendTapWords[k])
                                ch.monTap[(size_t) m] = k;
                for (int m = 0; m < numMixFills; ++m)
                    if (const auto key = "fill" + juce::String (m + 1) + "tap"; sec.values.containsKey (key))
                        for (int k = 0; k < 2; ++k)
                            if (sec.values[key] == sendTapWords[k])
                                ch.fillTap[(size_t) m] = k;
                for (int k = 0; k < numMixFx; ++k)
                    if (const auto key = "fx" + juce::String (k + 1); sec.values.containsKey (key))
                        ch.fxDb[(size_t) k] = juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue());
                // A file from before the in-ear channels has no iem line: every channel in it is an ordinary one, as it was.
                ch.iem = juce::jlimit (0, numMixMonitors, sec.values["iem"].getIntValue());
                oldChannel[(size_t) c] = ! has ("iemset");
                if (has ("link"))    { ch.link = b ("link") && c + 1 < numMixChannels; ch.linkTo = -1; }
                if (has ("stereowith"))
                {
                    const int r = sec.values["stereowith"].getIntValue() - 1;
                    if (r >= 0 && r < numMixChannels && r != c) { ch.link = true; ch.linkTo = r; }
                }
                if (has ("direct"))  ch.directReturn = juce::jlimit (-1, 7, sec.values["direct"].getIntValue() - 1);
                if (has ("record"))
                    for (int r = 0; r < numRecordPoints; ++r)
                        if (sec.values["record"] == recordWords[r])
                            ch.record = (RecordPoint) r;
                if (has ("reclevel")) ch.recDb = juce::jlimit (mixOffDb, 12.0f, f ("reclevel"));
                if (has ("recpan"))   ch.recPan = juce::jlimit (-1.0f, 1.0f, f ("recpan"));
                // Rearranged blocks (3 Dec 2026). No order line is the standard order: a file from before keeps it.
                ch.order = has ("order") ? stripOrderFromText (sec.values["order"]) : standardStripOrder;
                // The compressor's key (4 Dec 2026). No line is no key; a channel cannot be its own key.
                ch.compKey = has ("compkey") ? sec.values["compkey"].getIntValue() - 1 : -1;
                if (ch.compKey < 0 || ch.compKey >= numMixChannels || ch.compKey == c)
                    ch.compKey = -1;
                // The strip's own colour (23 Dec 2026). No line, or a word this build does not know, is the colour of its sound.
                ch.colour = has ("colour") ? channelColourIndex (sec.values["colour"].trim()) : -1;
                // Which equaliser the EQ's place holds (28 Dec 2026). No line, or a word this build does not know, is the curve EQ.
                ch.eqKind = has ("eq") ? std::max (0, eqKindIndex (sec.values["eq"].trim())) : eqCurve;
                sawEq[(size_t) c] = sawEq[(size_t) c] || has ("eq");
                sawOrder[(size_t) c] = sawOrder[(size_t) c] || has ("order");
                sawKey[(size_t) c] = sawKey[(size_t) c] || has ("compkey");
            }
            else if (sec.name == rigSocketSection && (wanted & mainPart) != 0)
            {
                // The rig's four XLR sockets come with the venue (Tom, 9 Dec 2026), the monitors' too.
                found |= rigSocketPart;

                for (int o = 0; o < firstEarsOutput; ++o)
                    if (has (outputKeys[o]))
                    {
                        const auto word = sec.values[outputKeys[o]].trim();
                        const int n = word.getIntValue();
                        s.output[(size_t) o].rigSocket = word == "none" ? -1 : n >= 1 && n <= numRigSockets ? n - 1 : rigSocketUsual;
                    }
            }
            else if (sec.name == directSection && (wanted & mainPart) != 0)
            {
                // Festival direct outs come with the venue (Tom, 18 Dec 2026). Anything not a channel number is none; a channel
                // named twice keeps its first socket.
                found |= directPart;
                s.directOut = noDirectOuts();

                for (int k = 0; k < numDirectSockets; ++k)
                {
                    const int c = sec.values[directKeys[k]].trim().getIntValue() - 1;
                    if (c < 0 || c >= numMixChannels)
                        continue;

                    bool already = false;
                    for (int j = 0; j < k; ++j)
                        already = already || s.directOut[(size_t) j] == c;

                    if (! already)
                        s.directOut[(size_t) k] = c;
                }
            }
            else if (sec.name == fohSection && (wanted & mainPart) != 0)
            {
                if (has ("level"))
                    s.fohDb = juce::jlimit (mixOffDb, 10.0f, f ("level"));
            }
            else if (words[0] == "recording" && (wanted & recordParts) != 0)
            {
                found |= recordParts;

                if (words.size() > 1 && words[1] == "processing")
                {
                    s.rec.chain = conform (fx::ChainModel::fromText (sec.body.toStdString()), defaultRecordModel());
                    continue;
                }

                if (has ("mainmix")) s.rec.mainMix = b ("mainmix");
                if (has ("mix"))     s.rec.mix = b ("mix");
                if (has ("effects")) s.rec.fxTracks = b ("effects");
                if (has ("soundcheck")) s.rec.checkCopy = b ("soundcheck");
                if (has ("level"))   s.rec.levelDb = juce::jlimit (mixOffDb, 10.0f, f ("level"));
                if (has ("order"))
                {
                    std::vector<int> o;
                    for (const auto& w : juce::StringArray::fromTokens (sec.values["order"], " ", ""))
                        if (w.isNotEmpty()) o.push_back (w.getIntValue());
                    s.rec.order = isRecordOrder (o) ? o : std::vector<int>();
                }
            }
            else if (words[0] == "fx" && (wanted & fxParts) != 0)
            {
                const int k = words[1].getIntValue() - 1;
                if (k < 0 || k >= numMixFx)
                    continue;

                auto& fxs = s.fx[(size_t) k];
                found |= fxParts;

                if (words.size() > 2 && words[2] == "effect")
                {
                    fxs.effect = conformFx (fx::ChainModel::fromText (sec.body.toStdString()));
                    continue;
                }

                if (words.size() > 2 && words[2] == "eq")
                {
                    fxs.eq = conformFxEq (fx::ChainModel::fromText (sec.body.toStdString()));
                    continue;
                }

                if (has ("name"))    fxs.name = sec.values["name"];
                if (has ("on"))      fxs.on = b ("on");
                // A slot Tom removed (1 Jan 2027) is off and on no screen: an act that says nothing of it (every older one) has none.
                if (has ("on"))      fxs.removed = has ("removed") && b ("removed") && ! fxs.on;
                // Its own level in a monitor's in-ears (1 Jan 2027): an act that says nothing of it has the monitor's send there.
                if (has ("on"))
                    for (int m = 0; m < numMixMonitors; ++m)
                    {
                        const auto key = "ears" + juce::String (m + 1);
                        fxs.earDb[(size_t) m] = sec.values.containsKey (key) ? juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue()) : earsAsMonitor;
                    }
                // Duck (1 Jan 2027): an act that says nothing of it (every older one) has no key, so nothing ducks.
                if (has ("on"))
                {
                    fxs.duckKey = has ("duckkey") ? sec.values["duckkey"].getIntValue() - 1 : -1;
                    if (fxs.duckKey < 0 || fxs.duckKey >= numMixChannels)
                        fxs.duckKey = -1;
                    if (has ("duck"))        fxs.duckDb = juce::jlimit (0.0f, duckMaxDb, f ("duck"));
                    if (has ("duckthresh"))  fxs.duckThreshDb = juce::jlimit (-60.0f, 0.0f, f ("duckthresh"));
                    if (has ("duckrelease")) fxs.duckReleaseMs = juce::jlimit (50.0f, 2000.0f, f ("duckrelease"));
                }
                // The slot's own colour (28 Dec 2026), the act's: a section that names the slot but no colour (every older act) is no colour.
                if (has ("name"))    fxs.colour = has ("colour") ? channelColourIndex (sec.values["colour"].trim()) : -1;
                if (has ("lowcut"))  fxs.lowCutHz = juce::jlimit (20.0f, 1000.0f, f ("lowcut"));
                if (has ("highcut")) fxs.highCutHz = juce::jlimit (1000.0f, 20000.0f, f ("highcut"));
                if (has ("return"))  fxs.returnDb = juce::jlimit (mixOffDb, 10.0f, f ("return"));
                if (has ("recfx"))
                    fxs.recDb = juce::jlimit (mixOffDb, 12.0f, f ("recfx"));
                else if (has ("reclevel"))      // a file from before 27 Dec 2026: the level was against the return
                    fxs.recDb = f ("reclevel") <= mixOffDb + 0.01f || fxs.returnDb <= mixOffDb + 0.01f ? mixOffDb
                              : juce::jlimit (mixOffDb, 12.0f, f ("reclevel") + fxs.returnDb);
                for (int m = 0; m < numMixMonitors; ++m)
                    if (const auto key = "monitor" + juce::String (m + 1); sec.values.containsKey (key))
                        fxs.monDb[(size_t) m] = juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue());
                for (int m = 0; m < numMixFills; ++m)
                    if (const auto key = "fill" + juce::String (m + 1); sec.values.containsKey (key))
                        fxs.fillDb[(size_t) m] = juce::jlimit (mixOffDb, 10.0f, sec.values[key].getFloatValue());
            }
            else if (words[0] == "output")
            {
                const bool processing = words[words.size() - 1] == "processing";
                const auto key = juce::StringArray (words.begin() + 1, words.size() - 1 - (processing ? 1 : 0)).joinIntoString (" ");
                int o = -1;
                for (int k = 0; k < numMixOutputs; ++k)
                    if (key == outputKeys[k])
                        o = k;

                // The fills belong to the venue, with the main output: a delay speaker is part of the room.
                // The in-ears are monitors: they are kept with the monitor set-up, not with the venue.
                const int part = o == 0 || (isFillOutput (o) && ! isEarsOutput (o)) ? mainPart : monitorParts;
                if (o < 0 || (wanted & part) == 0)
                    continue;

                auto& out = s.output[(size_t) o];
                found |= part;

                if (processing)
                {
                    out.chain = conform (fx::ChainModel::fromText (sec.body.toStdString()), defaultOutputModel());
                    continue;
                }

                if (has ("name") && sec.values["name"].isNotEmpty()) out.name = sec.values["name"];
                if (has ("level"))    out.levelDb = juce::jlimit (mixOffDb, 10.0f, f ("level"));
                if (has ("mute"))     out.mute = b ("mute");
                if (has ("mono"))     out.mono = b ("mono");
                // Tom, 7 Dec 2026: every send is after the fader unless he chooses otherwise. A set-up saved before that day has
                // only a prefader line, which was the old starting choice and not his: it is left where the new start puts it.
                if (has ("sends"))    out.preFader = sec.values["sends"] == "pre";
                if (has ("tap"))
                    for (int k = 0; k < 3; ++k)
                        if (sec.values["tap"] == tapWords[k])
                            out.tap = (TapPoint) k;
                // A monitor saved before 29 Nov 2026 has no inears line: in stereo it was the in-ears, in mono a wedge.
                if (isMonitorOutput (o))
                    out.inEars = has ("inears") ? b ("inears") : (has ("mono") ? ! out.mono : out.inEars);
                // The MON knob (11 Dec 2026): a set-up saved before has no knob line and the knob turns the wedge, as it did.
                if (isMonitorOutput (o) && has ("knob"))
                    out.knobEars = sec.values["knob"] == "ears";
                if (has ("source"))   out.follow = sec.values["source"] != "sends";
                // A monitor saved before 14 Dec 2026 has no source line: it takes its own sends, as every monitor did.
                if (isMonitorOutput (o) && ! has ("source"))
                    out.follow = false;
                if (isEarsOutput (o))
                {
                    // For one day these were "Spare 1" and "Spare 2", mono aux mixes: as in-ears they are stereo and take a monitor's sends.
                    out.mono = false;
                    out.follow = false;
                    if (out.name.startsWith ("Spare "))
                        out.name = mixOutputName (o);
                }

                // The main's and the fills' sockets belong to the rig, not to a venue, so only the app's own memory sets them.
                if ((wanted & socketParts) != 0 || isMonitorOutput (o))
                {
                    if (has ("return")) out.firstReturn = juce::jlimit (-1, 7, sec.values["return"].getIntValue() - 1);
                    if (has ("pair"))   out.pair = b ("pair");
                }
                if (isEarsOutput (o))
                    out.pair = true;
            }
        }

        mendOldInEarChannels (s, oldChannel);

        for (int c = 0; c < numMixChannels; ++c)
            if (! sawProcessing[(size_t) c])
            {
                auto& ch = s.channel[(size_t) c];
                if (! sawEq[(size_t) c])    ch.eqKind = eqBefore[(size_t) c];
                if (! sawOrder[(size_t) c]) ch.order = orderBefore[(size_t) c];
                if (! sawKey[(size_t) c])   ch.compKey = keyBefore[(size_t) c];
            }

        if ((found & fxParts) != 0)
            for (auto& e : s.fx)
                foldWetCuts (e);

        return found;
    }

    juce::String cleanName (const juce::String& name)
    {
        return juce::File::createLegalFileName (name.trim()).trim();
    }

    juce::String dbText (float db)
    {
        return db <= mixOffDb + 0.01f ? juce::String ("off") : juce::String (db, 1) + " dB";
    }

    juce::String peakText (float gain)
    {
        return gain <= 1.0e-5f ? juce::String ("silent") : juce::String (juce::Decibels::gainToDecibels (gain), 1) + " dB";
    }

    /** A channel's blocks in their order, as the report says them: "gate > EQ > LA-2A > ...". */
    juce::String stripOrderWords (const StripOrder& order)
    {
        const char* const words[numStripBlocks] { "gate", "source enhancer", "saturator", "EQ", "compressor", "1176 style", "LA-2A style" };
        juce::StringArray said;
        for (const int k : order)
            said.add (words[k]);
        return said.joinIntoString (" > ");
    }
}

//==============================================================================
bool validStripOrder (const StripOrder& order) noexcept
{
    std::array<bool, numStripBlocks> seen {};
    for (const int k : order)
    {
        if (k < 0 || k >= numStripBlocks || seen[(size_t) k])
            return false;
        seen[(size_t) k] = true;
    }
    return true;
}

juce::String stripOrderText (const StripOrder& order)
{
    const auto shape = defaultStripModel();
    juce::StringArray ids;
    for (const int k : order)
        ids.add (k == stripWarmth ? std::string ("warmth") : shape.slots[(size_t) k].type);      // the place's file word, kept (it held `warmth` until 28 Dec 2026): an older build still reads the order
    return ids.joinIntoString (",");
}

StripOrder stripOrderFromText (const juce::String& text)
{
    const auto shape = defaultStripModel();
    std::vector<int> got;

    for (const auto& word : juce::StringArray::fromTokens (text, ", ", {}))
        for (int k = 0; k < numStripBlocks; ++k)
            if ((word.trim() == juce::String (shape.slots[(size_t) k].type) || (k == stripWarmth && word.trim() == "warmth"))     // the place's word until 28 Dec 2026
                && std::find (got.begin(), got.end(), k) == got.end())
                got.push_back (k);

    for (const int k : standardStripOrder)
        if (std::find (got.begin(), got.end(), k) == got.end())
            got.push_back (k);

    StripOrder order {};
    std::copy (got.begin(), got.end(), order.begin());
    return order;
}

/** The channel compressor as a new strip or output has it (28 Dec 2026): the original VCA unit, Auto on, with that
    unit's hard knee. It says both in so many words, so a file written from it reads back the same (conform). */
static fx::SlotModel freshCompressor()
{
    return slot ("mixcomp", false, { { "auto", 1.0f }, { "knee", 0.0f } });
}

fx::ChainModel defaultStripModel()
{
    fx::ChainModel m;
    // Gate, the saturator and EQ are the tone; then the clean compressor and two
    // analog-style ones (1176 style, LA-2A style). Only the EQ starts switched on.
    m.slots.push_back (slot ("gate", false));
    m.slots.push_back (slot ("enhancer", false));       // the gentle gate for a voice (Tom, 27 Nov 2026)
    // The saturator, off, at its starting settings (Tom, 28 Dec 2026: "put the new saturator in the place of warmth turned
    // down or off until I tweak the settings"). The place was `warmth` until then: an older act's warmth is not carried
    // over (Tom: nothing of the old effect is needed), so a channel that had it on opens with the saturator off.
    m.slots.push_back (slot ("sat", false));
    m.slots.push_back (slot ("mixeq", true));
    m.slots.push_back (freshCompressor());
    m.slots.push_back (slot ("comp", false));
    m.slots.push_back (slot ("la2a", false));
    // The two studio equalisers the EQ's place can hold in place of the curve EQ (28 Dec 2026, Mixer.h "stripEqConsole"):
    // after the seven blocks, never in the order, and only run when MixChannelSetup::eqKind names one.
    m.slots.push_back (slot ("consoleeq", false));
    m.slots.push_back (slot ("programeq", false));
    // The de-esser (30 Dec 2026, Mixer.h "stripDeEsser"): after them, never in the order, always run last in the strip.
    m.slots.push_back (slot ("deesser", false));
    return m;
}

fx::ChainModel defaultIemVerbModel()
{
    fx::ChainModel m;
    // A short, gentle plate: just enough to sing into (Tom, 30 Nov 2026). The dry voice always stays at full level.
    // The steel plate since 28 Dec 2026 (Tom: "the in-ear should definitely use the new plate"): the settings below are
    // what the first plate's starting settings (Reverb 2, Decay 3, 20 ms, low cut 180 Hz) come to in steelPlateFromSimple.
    m.slots.push_back (slot ("steelplate", false, { { "plate", 1.0f }, { "timeb", 1.0f }, { "predelay", 20.0f }, { "filter", 3.0f }, { "reverb", 50.0f } }));
    return m;
}

fx::ChainModel conformIemVerb (const fx::ChainModel& from)
{
    // An act saved while the in-ear reverb was the first, simple plate: its settings are carried over at the level they had.
    fx::ChainModel moved = from;
    for (auto& s : moved.slots)
        if (s.type == "plate")
            s = steelPlateFromSimple (s);

    return conform (moved, defaultIemVerbModel());
}

void setMonitorInEars (MixOutputSetup& out, bool inEars)
{
    out.inEars = inEars;
    out.mono = ! inEars;
    out.pair = inEars;
}

fx::ChainModel defaultOutputModel()
{
    fx::ChainModel m;
    m.slots.push_back (slot ("mixeq", true));
    m.slots.push_back (slot ("notches", false));        // left out of the screens since 7 Dec 2026 (Tom: the EQ does it); an older venue's cuts still work
    m.slots.push_back (freshCompressor());
    m.slots.push_back (slot ("buscomp", false));
    m.slots.push_back (slot ("sat", false));      // was "tape" until 28 Dec 2026: conform moves an older tape into it
    m.slots.push_back (slot ("limiter", true));
    m.slots.push_back (slot ("linedelay", true));
    m.slots.push_back (slot ("inflate", false));  // added 28 Dec 2026 (Tom: the inflator on the main bus); runs before the limiter
    return m;
}

void foldWetCuts (MixFxSetup& e)
{
    e.eq = conformFxEq (e.eq);
    auto& eq = e.eq.slots[0];

    if (e.lowCutHz > 20.5f)
        eq.setParam ("lowcut", juce::jmax (eq.param ("lowcut", 20.0f), juce::jmin (400.0f, e.lowCutHz)));

    if (e.highCutHz < 19950.0f)
        eq.setParam ("highcut", juce::jmin (eq.param ("highcut", 20000.0f), juce::jmax (2000.0f, e.highCutHz)));

    e.lowCutHz = 20.0f;
    e.highCutHz = 20000.0f;
}

int spatialRoleOf (const juce::String& word)
{
    static const char* const words[] { "front", "mid", "back", "room" };     // the page's words: never rename
    for (int r = 0; r < 4; ++r)
        if (word.trim().equalsIgnoreCase (words[r]))
            return r;
    return -1;
}

void startSpatialReverb (MixFxSetup& e, int f, int role)
{
    if (role < 0 || role > 3)
        return;

    // Tom, 28 Dec 2026: front about 95% early and narrower with the most pre-delay; back 80 to 85% early, wider, more Depth, less
    // pre-delay; room about 5% early, wide, next to no pre-delay; sometimes a middle one between front and back. Decays the same:
    // with the tail taken out of the front and back, it sorts itself out. One program for all, so they sound one room.
    struct Recipe { const char* name; float early, width, pre, depth, hpf, lpf; };
    static constexpr Recipe recipes[4]
    {
        { "Front", 95.0f,  3.0f, 35.0f, 10.0f, 250.0f, 9000.0f },
        { "Mid",   88.0f,  5.0f, 22.0f, 30.0f, 220.0f, 8000.0f },
        { "Back",  82.0f,  8.0f, 12.0f, 55.0f, 200.0f, 7000.0f },
        { "Room",   5.0f, 10.0f,  0.0f, 21.0f, 180.0f, 8000.0f },
    };
    const auto& r = recipes[role];

    e.effect.slots = { slot ("classicverb", true, { { "program", 0.0f }, { "bass", 2.4f }, { "mid", 2.0f }, { "decayopt", 0.0f },
                                                     { "split", 1.0f }, { "early", r.early }, { "width", r.width },
                                                     { "predelay", r.pre }, { "depth", r.depth } }) };
    e.eq = conformFxEq (e.eq);
    e.eq.slots[0].on = true;
    e.eq.slots[0].setParam ("lowcut", r.hpf);
    e.eq.slots[0].setParam ("highcut", r.lpf);

    if (e.name.trim().isEmpty() || e.name.trim() == "FX " + juce::String (f + 1))
        e.name = r.name;
}

fx::ChainModel outputRunModel (const fx::ChainModel& chain)
{
    if (chain.slots.size() != (size_t) numOutBlocks)
        return chain;

    fx::ChainModel run;
    for (const int k : outputRunOrder)
        run.slots.push_back (chain.slots[(size_t) k]);
    return run;
}

fx::ChainModel musicRunModel (const fx::ChainModel& chain)
{
    fx::ChainModel run;

    if (chain.slots.size() == (size_t) numOutBlocks)
        for (const int k : musicRunOrder)
            run.slots.push_back (chain.slots[(size_t) k]);

    return run;
}

bool isRecordOrder (const std::vector<int>& order)
{
    if (order.size() != (size_t) numRecBlocks)
        return false;
    std::array<bool, numRecBlocks> seen {};
    for (const int k : order)
    {
        if (k < 0 || k >= numRecBlocks || seen[(size_t) k])
            return false;
        seen[(size_t) k] = true;
    }
    return true;
}

std::vector<int> recordRunOrder (const MixRecordSetup& s)
{
    return isRecordOrder (s.order) ? s.order : std::vector<int> (recRunOrder.begin(), recRunOrder.end());
}

fx::ChainModel defaultRecordModel()
{
    // The recording mix's master chain (Tom, 28 Dec 2026; docs/recording.md, "The master chain"). Held in this order in files
    // (it only grows at its end); it runs in recRunOrder. The first three were there from the start: an EQ curve of its own,
    // the bus compressor, and a limiter so nothing in the file goes over full level (since that day the looking-ahead
    // mastering limiter; an older file's "limiter" moves into it, conform).
    //
    // A starting master in Tom's own way of working (28 Dec 2026: "EQ and compression and panning is like the main thing anyway";
    // the start should sound finished with only these on): the lows of the edges into the middle and a little air on them
    // (mid-side EQ), two clean compressors in series, each 1 to 2 dB on the loud parts, the first quick and the second slower
    // (his mix bus), and the limiter pulling the mix up into -1 dB. Tuned on a mix of Tom's own takes peaking at -6 dB (his aim
    // on Pk): it comes out at about -12 LUFS. Everything else is there to play with, off: the two studio equalisers for colour,
    // the bus compressor's glue, the optical compressor, one band of Tape, the Air lift, the inflator and the clipper.
    fx::ChainModel m;
    m.slots.push_back (slot ("mixeq", true));
    m.slots.push_back (slot ("buscomp", false, { { "threshold", -16.0f }, { "ratio", 0.0f }, { "attack", 5.0f }, { "release", 4.0f } }));
    m.slots.push_back (slot ("masterlimit", true, { { "threshold", -9.0f }, { "ceiling", -1.0f }, { "release", 100.0f }, { "auto", 1.0f } }));
    m.slots.push_back (slot ("mseq", true, { { "b2on", 1.0f }, { "b2type", 3.0f }, { "b2st", 4.0f }, { "b2f", 120.0f }, { "b2q", 0.71f },
                                             { "b5on", 1.0f }, { "b5type", 2.0f }, { "b5st", 4.0f }, { "b5f", 8000.0f }, { "b5g", 1.5f } }));
    m.slots.push_back (slot ("consoleeq", false));
    m.slots.push_back (slot ("programeq", false));
    m.slots.push_back (slot ("la2a", false, { { "reduction", 30.0f } }));
    m.slots.push_back (slot ("sat", false, { { "b1type", 0.0f }, { "b1drive", 2.0f }, { "b1mix", 50.0f } }));
    m.slots.push_back (slot ("inflate", false, { { "effect", 40.0f }, { "curve", 0.0f } }));
    // The first compressor: quick, on the peaks as much as the body (Peak Crest 3).
    m.slots.push_back (slot ("cleancomp", true, { { "threshold", -18.0f }, { "crest", 3.0f }, { "knee", 6.0f }, { "ratio", 2.0f },
                                                  { "attack", 1.0f }, { "relpeak", 40.0f }, { "relrms", 200.0f } }));
    // The second: slower, on the body (Peak Crest 8), at a gentler ratio.
    m.slots.push_back (slot ("cleancomp", true, { { "threshold", -24.0f }, { "crest", 8.0f }, { "knee", 9.0f }, { "ratio", 1.5f },
                                                  { "attack", 30.0f }, { "relpeak", 100.0f }, { "relrms", 600.0f } }));
    m.slots.push_back (slot ("air", false, { { "mid", 20.0f }, { "high", 20.0f } }));
    m.slots.push_back (slot ("clipper", false, { { "ceiling", -2.0f }, { "knee", 30.0f } }));
    return m;
}

const char* recordWord (RecordPoint p)
{
    return recordWords[juce::jlimit (0, numRecordPoints - 1, (int) p)];
}

juce::String recordPointName (RecordPoint p)
{
    // "raw", "after effects" and "after looper" are in the names of files Tom already has: leave them.
    static const char* const names[] { "nothing", "raw", "after effects", "after looper", "after channel processing" };
    return names[juce::jlimit (0, numRecordPoints - 1, (int) p)];
}

const std::vector<std::string>& mixerFxChoices()
{
    // Every reverb and delay on the effects list (Tom, 28 Dec 2026: "I should be able to choose from all of my reverbs and delays"):
    // an effect is on this list because its line in effects/Registry.cpp ends with "Reverb" or "Delay". The reverbs first.
    // Then the chorus, under Mod, for its Width (27 Dec 2026).
    // Last come those the page no longer offers but an older act or song may still hold in a slot ("Kept": the spring).
    // The first, simple plate is not among them: a slot saved with it opens with the steel plate (steelPlateFromSimple).
    static const std::vector<std::string> list = []
    {
        std::vector<std::string> ids;
        for (const char* group : { "Reverb", "Delay", "Mod", "Kept" })
            for (const auto& t : fx::effectTypes())
                if (t.mixerSlot == group)
                    ids.push_back (t.id);
        return ids;
    }();
    return list;
}

fx::SlotModel steelPlateFromSimple (const fx::SlotModel& simple)
{
    fx::SlotModel steel;
    steel.type = "steelplate";
    steel.on = simple.on;

    // The simple plate's own starting values stand in for what the file did not say.
    const float reverb = simple.param ("reverb", 3.0f), decay = simple.param ("decay", 5.0f), tone = simple.param ("tone", 6.0f);
    const float lowCut = simple.param ("lowcut", 180.0f), width = simple.param ("width", 0.0f);

    // Decay: the simple plate's knob ran from 0.4 s to 8 s (PlateReverb::decaySeconds).
    const float seconds = juce::jlimit (0.5f, 5.5f, 0.4f * std::pow (20.0f, juce::jlimit (0.0f, 10.0f, decay) * 0.1f));
    steel.setParam ("plate", 1.0f);
    steel.setParam ("timeb", seconds);
    steel.setParam ("predelay", juce::jlimit (0.0f, 250.0f, simple.param ("predelay", 30.0f)));

    // HPF: the nearest of the Input Filter's six low cuts by ear (in octaves), Off when it was as good as off.
    {
        static constexpr float places[] { 90.0f, 125.0f, 160.0f, 250.0f, 270.0f, 350.0f };
        int nearest = 0;
        if (lowCut >= 60.0f)
        {
            nearest = 1;
            for (int i = 1; i < 6; ++i)
                if (std::abs (std::log (lowCut / places[i])) < std::abs (std::log (lowCut / places[nearest - 1])))
                    nearest = i + 1;
        }
        steel.setParam ("filter", (float) nearest);
    }

    // Tone: 6 was where it started, and is the steel plate as it is. Off 6, the Equalizer's high shelf does the same job.
    if (std::abs (tone - 6.0f) >= 0.25f)
    {
        steel.setParam ("eq", 1.0f);
        steel.setParam ("hifreq", 4000.0f);
        steel.setParam ("higain", juce::jlimit (-12.0f, 12.0f, (tone - 6.0f) * 2.0f));
    }

    if (width > 0.0f)
        steel.setParam ("width", juce::jlimit (0.0f, 100.0f, width * 10.0f));

    // Reverb: the simple plate turned its reverb down as the decay grew, so that the knob meant the same at any decay; a
    // real plate rings louder the longer it rings. Measured on Tom's acoustic and electric takes, the simple plate at
    // Reverb 10 was 1.72 x (seconds to the power -0.63) times as loud as the steel plate at Mix 100, and Mix is the
    // level to the power 1.5.
    const float level = juce::jlimit (0.0f, 1.0f, reverb * 0.1f * 1.72f * std::pow (seconds, -0.63f));
    steel.setParam ("reverb", 100.0f * std::pow (level, 1.0f / 1.5f));

    return steel;
}

namespace
{
    /** How much louder (in dB) the classic digital reverb at Mix 10 rings than the simple one it stands in for at Reverb 10,
        measured on the made-up strum of the self-test's level check (two strums a second, mostly noise with a quiet chord in
        it, so that no one note rings a room's resonance; 4 s after 2 s of settling), with
        the classic reverb's Decay Opt and Vintage on, as it starts. The classic one's Mix is turned up by the difference. */
    float roomLouder (int size, float decay) noexcept
    {
        static constexpr float table[3][5]
        {
            {  0.64f, -0.75f, -1.76f, -2.54f, -3.95f },     // Small room, Decay 0, 2.5, 5, 7.5, 10
            {  2.93f,  1.23f, -0.76f, -2.73f, -4.14f },     // Room
            {  2.12f, -0.76f, -3.01f, -4.54f, -5.41f },     // Hall
        };
        const auto& row = table[juce::jlimit (0, 2, size)];
        const float at = juce::jlimit (0.0f, 4.0f, decay / 2.5f);
        const int i = juce::jmin (3, (int) at);
        return row[i] + (row[i + 1] - row[i]) * (at - (float) i);
    }

    float hallLouder (int space, float size, float seconds) noexcept
    {
        static constexpr float table[3][5][5]       // Space (Hall, Chamber, Church); Size 0, 2.5, 5, 7.5, 10; Decay 0.5, 1, 2, 4, 8 s
        {
            { {  -3.71f,  -4.37f,  -5.70f,  -6.53f,  -6.60f }, {  -3.72f,  -4.18f,  -5.38f,  -6.15f,  -6.21f }, {  -3.49f,  -3.82f,  -4.88f,  -5.55f,  -5.64f }, {  -3.70f,  -3.84f,  -4.87f,  -5.82f,  -6.27f }, {  -3.43f,  -3.38f,  -4.33f,  -5.19f,  -5.51f } },
            { {  -4.34f,  -5.15f,  -6.45f,  -7.12f,  -7.15f }, {  -4.01f,  -4.68f,  -5.92f,  -6.63f,  -6.68f }, {  -3.36f,  -3.97f,  -5.18f,  -5.82f,  -5.80f }, {  -3.03f,  -3.51f,  -4.72f,  -5.43f,  -5.47f }, {  -2.71f,  -3.08f,  -4.30f,  -5.20f,  -5.71f } },
            { {  -3.69f,  -4.08f,  -5.45f,  -6.71f,  -7.54f }, {  -3.65f,  -3.68f,  -4.74f,  -5.76f,  -6.35f }, {  -3.47f,  -3.27f,  -4.08f,  -4.83f,  -5.17f }, {  -2.87f,  -2.62f,  -3.39f,  -4.17f,  -4.56f }, {  -2.73f,  -2.38f,  -3.00f,  -3.66f,  -3.97f } },
        };
        const auto& sheet = table[juce::jlimit (0, 2, space)];
        const float x = juce::jlimit (0.0f, 4.0f, size / 2.5f);
        const float y = juce::jlimit (0.0f, 4.0f, std::log2 (juce::jmax (0.1f, seconds) / 0.5f));
        const int i = juce::jmin (3, (int) x), j = juce::jmin (3, (int) y);
        const float fx = x - (float) i, fy = y - (float) j;
        const float a = sheet[i][j] + (sheet[i][j + 1] - sheet[i][j]) * fy;
        const float b = sheet[i + 1][j] + (sheet[i + 1][j + 1] - sheet[i + 1][j]) * fy;
        return a + (b - a) * fx;
    }

    /** The simple reverbs' Tone knob as the classic one's Treble (Hz): the middle of the knob is the Treble it starts at. */
    float trebleFromTone (float tone, float middle) noexcept
    {
        return juce::jlimit (100.0f, 10900.0f, 6500.0f * std::pow (2.0f, (tone - middle) * 0.5f));
    }

    /** The classic reverb's Mix for a simple reverb's Reverb knob, with the reverb as loud as it was. */
    float mixFromReverb (float reverb, float louderDb) noexcept
    {
        return juce::jlimit (0.0f, 10.0f, reverb * juce::Decibels::decibelsToGain (-louderDb));
    }
}

fx::SlotModel classicFromRoom (const fx::SlotModel& room)
{
    fx::SlotModel c;
    c.type = "classicverb";
    c.on = room.on;

    const int size = juce::jlimit (0, 2, juce::roundToInt (room.param ("size", 1.0f)));
    const float decay = juce::jlimit (0.0f, 10.0f, room.param ("decay", 5.0f));
    const float seconds = (float) fx::RoomReverb::decaySeconds (size, decay);
    static constexpr float preMs[3] { 2.0f, 8.0f, 22.0f };      // the room's own pre-delay for each size

    c.setParam ("program", size == 2 ? 5.0f : 6.0f);           // Small room and Room: Room A. Hall: Sm Hall A
    c.setParam ("mid", juce::jlimit (0.6f, 70.0f, seconds));
    c.setParam ("bass", juce::jlimit (0.6f, 70.0f, seconds * 1.2f));
    c.setParam ("treble", trebleFromTone (room.param ("tone", 5.0f), 5.0f));
    c.setParam ("predelay", preMs[size]);
    c.setParam ("lowcut", juce::jlimit (20.0f, 500.0f, room.param ("lowcut", 120.0f)));
    c.setParam ("width", juce::jlimit (0.0f, 10.0f, room.param ("width", 0.0f)));
    c.setParam ("reverb", mixFromReverb (room.param ("reverb", 2.5f), roomLouder (size, decay)));
    return c;
}

fx::SlotModel classicFromHall (const fx::SlotModel& hall)
{
    fx::SlotModel c;
    c.type = "classicverb";
    c.on = hall.on;

    const int space = juce::jlimit (0, 2, juce::roundToInt (hall.param ("space", 0.0f)));
    const float size = juce::jlimit (0.0f, 10.0f, hall.param ("size", 5.0f));
    const float seconds = juce::jlimit (0.3f, 12.0f, hall.param ("decay", 2.4f));

    // Hall: Sm Hall B, or Lg Hall B from Size 6 up. Chamber: Chamber. Church: Lg Hall B.
    c.setParam ("program", space == 1 ? 3.0f : (space == 2 || size >= 6.0f) ? 2.0f : 0.0f);
    c.setParam ("mid", juce::jlimit (0.6f, 70.0f, seconds));
    c.setParam ("bass", juce::jlimit (0.6f, 70.0f, seconds * juce::jlimit (0.5f, 2.0f, hall.param ("lowx", 1.2f))));
    c.setParam ("treble", trebleFromTone (hall.param ("tone", 6.0f), 6.0f));
    c.setParam ("predelay", juce::jlimit (0.0f, 200.0f, hall.param ("predelay", 25.0f)));
    c.setParam ("diff", juce::jlimit (0.0f, 10.0f, hall.param ("diff", 6.0f)));
    c.setParam ("mod", juce::jlimit (0.0f, 10.0f, hall.param ("mod", 3.0f)));
    c.setParam ("lowcut", juce::jlimit (20.0f, 500.0f, hall.param ("lowcut", 150.0f)));
    c.setParam ("width", juce::jlimit (0.0f, 10.0f, hall.param ("width", 0.0f)));
    c.setParam ("reverb", mixFromReverb (hall.param ("reverb", 3.0f), hallLouder (space, size, seconds)));
    return c;
}

juce::String mixerFxGroup (const std::string& type)
{
    const auto* info = fx::findEffectType (type);
    return info != nullptr ? juce::String (info->mixerSlot) : juce::String();
}

juce::String mixOutputName (int output)
{
    if (isFillOutput (output))
        return isEarsOutput (output) ? "In-ears " + juce::String (output - firstEarsOutput + 1)
                                     : "Fill " + juce::String (output - firstFillOutput + 1);

    return output == 0 ? "Main" : "Monitor " + juce::String (output);
}

juce::String outputSocketName (int returnIndex)
{
    if (returnIndex < 0 || returnIndex >= 8)
        return {};

    if (returnIndex >= firstEarsReturn)
        return "IEM " + juce::String ((returnIndex - firstEarsReturn) / 2 + 1) + ((returnIndex - firstEarsReturn) % 2 == 0 ? " L" : " R");

    // Out 1 to Out 4 (Tom, 9 Dec 2026: any output on any of the four, so the engraving reads OUT 1 to OUT 4; they were Main L, Main R, Aux 1, Aux 2).
    return "Out " + juce::String (returnIndex + 1);
}

MixerSetup defaultMixerSetup()
{
    MixerSetup s;

    // The design doc's channel order, on the sockets Tom's CQ12T test wiring uses (the looper's
    // own defaults: vocal 6, acoustic 7, electric 8, bass 9), and the stomp box on socket 10 (Tom, 26 Nov 2026).
    static const struct { const char* name; int socket; bool on; float lowCut; } start[numMixChannels] {
        { "Vocal",           5, true,  90.0f },
        { "Acoustic",        6, true,  70.0f },
        { "Stomp",           9, true,  20.0f },
        { "Electric",        7, true,  70.0f },
        { "Bass",            8, true,  20.0f },
        { "Duo vocal",       0, false, 90.0f },
        { "Duo instrument",  1, false, 60.0f },
        { "Vocal (IEM)", 5, false, 90.0f },
        { "Duo vocal (IEM)", 0, false, 90.0f },
        // The spare channels (4 Dec 2026): for the sockets a duo partner or a band fills. Off, on no socket.
        // Named by Tom's count (4 Dec 2026): the eighth, ninth and tenth ordinary channels, the in-ear ones not counted.
        { "Channel 8",      -1, false, 60.0f },
        { "Channel 9",      -1, false, 60.0f },
        { "Channel 10",     -1, false, 60.0f } };

    for (int c = 0; c < numMixChannels; ++c)
    {
        auto& ch = s.channel[(size_t) c];
        ch.name = start[c].name;
        ch.socket = start[c].socket;
        ch.on = start[c].on;
        ch.strip = defaultStripModel();
        ch.strip.slots[stripEq].setParam ("lowcut", start[c].lowCut);
        ch.monDb = { 0.0f, 0.0f };
    }

    // The stomp has no effects chain: its EQ and compressor are here (Tom, 25 Nov 2026).
    s.channel[2].strip.slots[stripComp].on = true;
    s.channel[2].strip.slots[stripComp].setParam ("ratio", 4.0f);
    // The in-ear copies of the two vocals (Tom, 29 Nov 2026): each one's fader is its send into
    // that singer's in-ears alone, and each sounds only while its monitor is set to in-ears.
    for (const int c : { 7, 8 })
    {
        s.channel[(size_t) c].iem = c == 7 ? 1 : 2;
        s.channel[(size_t) c].faderDb = 0.0f;
        s.channel[(size_t) c].monDb = { mixOffDb, mixOffDb };
        s.channel[(size_t) c].record = RecordPoint::none;
    }
    // Both stay on: each sounds only while its monitor is set to in-ears and the voice it copies is on
    // (Tom, 30 Nov 2026), so the in-ears preset alone brings Tom's in, and a duo act brings the partner's.
    s.channel[7].on = s.channel[8].on = true;

    // Four plain effect slots (Tom, 28 Dec 2026): none belongs to a job. Each is named FX 1 to FX 4 until he names it, may be any
    // reverb or delay, and the EQ in front of it starts flat. (Until that day they were "Vocal plate", "Vocal delay",
    // "Instrument room" and "Spare (tape echo)", each with its own cuts: songs that name those still find the slot,
    // mixerEffectFromWords in SongBook.cpp.) What each holds to start with is only somewhere to start.
    s.fx[0] = { "FX 1", true, {}, 20.0f, 20000.0f, 0.0f, { mixOffDb, mixOffDb } };
    // Since 28 Dec 2026 a fresh rig's first effect is the steel plate (the plate rebuilt as a real one). An act or song that names the old plate still loads it.
    s.fx[0].effect.slots.push_back (slot ("steelplate", true, { { "reverb", 70.0f } }));
    s.fx[1] = { "FX 2", true, {}, 20.0f, 20000.0f, 0.0f, { mixOffDb, mixOffDb } };
    // Since 28 Dec 2026 a fresh rig's two delays are the studio units that took the plain delays' places in the slots' list
    // (the dynamic digital delay and the three-head tape echo). An act or song that names the old ones still loads them.
    s.fx[1].effect.slots.push_back (slot ("dyndelay", true, { { "follow", 1.0f }, { "time", 375.0f }, { "feedback", 30.0f }, { "mix", 100.0f } }));
    s.fx[2] = { "FX 3", true, {}, 20.0f, 20000.0f, 0.0f, { mixOffDb, mixOffDb } };
    // Since 28 Dec 2026 a fresh rig's third effect is the classic digital reverb on Room A (the simple room left the mixer).
    s.fx[2].effect.slots.push_back (slot ("classicverb", true, { { "program", 6.0f } }));
    s.fx[3] = { "FX 4", false, {}, 20.0f, 20000.0f, 0.0f, { mixOffDb, mixOffDb } };
    s.fx[3].effect.slots.push_back (slot ("tapeecho", true, { { "mix", 100.0f } }));
    // FX 5 to FX 8 (Tom, 28 Dec 2026): four spare slots, off and off every screen until he adds one. What each holds is
    // only somewhere to start: one of each kind of studio reverb and delay the first four do not start with.
    {
        // The first was the simple hall and the last the first, simple plate until each left the mixer (28 Dec 2026).
        static const char* const types[numMixFx - firstSpareFx] { "delayproc", "studiodelay", "classicverb", "spatialchorus" };
        for (int f = firstSpareFx; f < numMixFx; ++f)
        {
            s.fx[(size_t) f] = { "FX " + juce::String (f + 1), false, {}, 20.0f, 20000.0f, 0.0f, { mixOffDb, mixOffDb } };
            s.fx[(size_t) f].effect.slots.push_back (slot (types[f - firstSpareFx], true));
        }
        s.fx[4].effect.slots[0].setParam ("mix", 100.0f);          // FX 5: all repeats, as FX 2's delay
        s.fx[6].effect.slots[0].setParam ("program", 2.0f);        // FX 7: Lg Hall B, so it is not FX 3's Room A
    }

    // The cuts above were on the wet sound until 7 Dec 2026; now they are the HPF and LPF of each effect's own EQ.
    for (auto& e : s.fx)
    {
        e.eq.slots.push_back (slot ("mixeq", true));
        foldWetCuts (e);
    }

    // On the CQ12T: the main mix on the USB stereo channel (returns 5 and 6), the two
    // monitors on ST1 left and right (returns 3 and 4).
    for (int o = 0; o < numMixOutputs; ++o)
    {
        auto& out = s.output[(size_t) o];
        out.name = o == 0 ? juce::String ("Main") : o == 1 ? juce::String ("Tom") : o == 2 ? juce::String ("Duo partner") : mixOutputName (o);
        out.chain = defaultOutputModel();
        out.mono = ! isEarsOutput (o);          // in-ears are always stereo
        out.firstReturn = o == 0 ? 4 : isFillOutput (o) ? -1 : o + 1;      // the fills and the in-ears start on no socket here (the CQ), so they change nothing until one is chosen
        out.pair = o == 0 || isEarsOutput (o);
        out.preFader = false;                   // every send after the fader (Tom, 7 Dec 2026)
        out.follow = ! isEarsOutput (o) && ! isMonitorOutput (o);   // in-ears take their monitor's sends, never the main mix; a monitor its own sends until told
                                                                    // to follow the main mix (Tom, 14 Dec 2026: one wedge for a duo)
    }

    s.rec.chain = defaultRecordModel();
    return s;
}

//==============================================================================
Mixer::Mixer()
{
    root = presetRoot();
    now = defaultMixerSetup();
    pushRecord (true);

    for (int c = 0; c < numMixChannels; ++c)   pushChannel (c, true);
    for (int f = 0; f < numMixFx; ++f)         pushFx (f, true);
    for (int o = 0; o < numMixOutputs; ++o)    pushOutput (o, true);

    dirty = false;
}

Mixer::~Mixer()
{
    rec.stop();
}

void Mixer::pushChannel (int c, bool first)
{
    auto& a = chans[(size_t) c];
    auto& s = now.channel[(size_t) c];
    s.strip = conform (s.strip, defaultStripModel());
    s.iemVerb = conformIemVerb (s.iemVerb);

    a.socket.store (s.socket);
    a.record.store ((int) s.record);
    a.direct.store (directReturnNow (c));
    a.trim.store (juce::Decibels::decibelsToGain (s.trimDb));
    a.fader.store (gainOf (s.faderDb));
    a.pan.store (s.pan);
    a.recGain.store (gainOf (s.recDb));
    a.recPan.store (s.recPan);
    a.mute.store (s.mute);
    for (int m = 0; m < numMixMonitors; ++m)   a.mon[(size_t) m].store (gainOf (s.monDb[(size_t) m]));
    for (int m = 0; m < numMixFills; ++m)      a.fill[(size_t) m].store (gainOf (s.fillDb[(size_t) m]));
    for (int m = 0; m < numMixMonitors; ++m)   a.monTap[(size_t) m].v.store (juce::jlimit (sendAsOutput, sendPre, s.monTap[(size_t) m]));
    a.preTap.store ((int) s.preTap);
    for (int m = 0; m < numMixFills; ++m)      a.fillTap[(size_t) m].v.store (juce::jlimit (sendAsOutput, sendPre, s.fillTap[(size_t) m]));
    for (int f = 0; f < numMixFx; ++f)         a.fx[(size_t) f].store (gainOf (sendDb (c, f)));
    a.on.store (s.on);
    pushInEars();

    // The blocks in the order the sound meets them: up to and including the EQ in the first chain, the rest in
    // the second. In the standard order that is the tone blocks, then the compressors, as it always was.
    if (! validStripOrder (s.order))
        s.order = standardStripOrder;

    // The compressor with a key: it leaves its place in the strip (switched off there, which fades) and its
    // settings go to the channel's keyed compressor, which works after the looper (process).
    if (s.compKey < 0 || s.compKey >= numMixChannels || s.compKey == c)
        s.compKey = -1;
    if (s.eqKind < 0 || s.eqKind >= numEqKinds)
        s.eqKind = eqCurve;

    const auto& compSlot = s.strip.slots[(size_t) stripComp];
    const bool keyed = s.compKey >= 0 && compSlot.on;

    for (const auto& info : a.ducker.params())
        a.ducker.setParam (info.id, compSlot.param (info.id, info.def));

    a.key.store (keyed ? s.compKey : -1);

    fx::ChainModel tone, squeeze;
    bool pastEq = false;
    std::array<int, numStripBlocks> place {};
    for (const int k : s.order)
    {
        auto& into = pastEq ? squeeze : tone;
        place[(size_t) k] = (pastEq ? 100 : 0) + (int) into.slots.size();
        into.slots.push_back (s.strip.slots[(size_t) k]);
        if (k == stripEq && s.eqKind != eqCurve)
        {
            // Another equaliser in the EQ's place: its own settings, the place's own switch.
            into.slots.back() = s.strip.slots[(size_t) eqSlotFor (s.eqKind)];
            into.slots.back().on = s.strip.slots[(size_t) stripEq].on;
        }
        if (keyed && k == stripComp)
            into.slots.back().on = false;
        pastEq = pastEq || k == stripEq;
    }
    // The de-esser, after every block whatever their order (Mixer.h, "stripDeEsser"): the last of the second chain.
    squeeze.slots.push_back (s.strip.slots[(size_t) stripDeEsser]);

    if (first)
    {
        // Both pairs start built, the same; only pair 0 runs until the order is changed.
        for (int p = 0; p < 2; ++p)
        {
            a.strip[(size_t) p].setModel (tone);
            a.strip2[(size_t) p].setModel (squeeze);
        }
        a.runOrder = s.order;
        a.place = place;
    }
    else if (s.order == a.runOrder)
    {
        // Only settings: the pair playing (or the one taking over) moves to them as it always has.
        const int p = a.pair.load();
        a.strip[(size_t) p].setModelGently (tone);
        a.strip2[(size_t) p].setModelGently (squeeze);
    }
    else
    {
        // A new order: it is built on the pair not playing, and the audio thread warms it up beside the
        // one playing before fading across (stripChannels). If a change is already under way, the pair
        // coming in takes the newer order itself (it is still warming up, or nearly across).
        const int wanted = a.pair.load();
        const int p = a.livePair.load() != wanted ? wanted : 1 - wanted;
        a.strip[(size_t) p].setModelGently (tone);
        a.strip2[(size_t) p].setModelGently (squeeze);
        a.runOrder = s.order;
        a.place = place;
        a.pair.store (p);
    }

    if (first)  a.verb.setModel (s.iemVerb);
    else        a.verb.setModelGently (s.iemVerb);
}

void Mixer::pushFx (int f, bool first)
{
    auto& a = fxs[(size_t) f];
    auto& s = now.fx[(size_t) f];
    s.effect = conformFx (s.effect);
    s.eq = conformFxEq (s.eq);
    // A removed slot is only ever one that is off (1 Jan 2027): whatever switched it on (the page's + FX, the laptop's Mixer tab,
    // a whole set-up handed in) it is an ordinary slot again. The one place every way in passes.
    if (s.on)
        s.removed = false;

    if (first)  a.pre.setModel (s.eq);
    else        a.pre.setModelGently (s.eq);

    a.ret.store (gainOf (s.returnDb));
    a.recGain.store (gainOf (s.recDb));
    for (int m = 0; m < numMixMonitors; ++m)   a.mon[(size_t) m].store (gainOf (s.monDb[(size_t) m]));
    for (int m = 0; m < numMixFills; ++m)      a.fill[(size_t) m].store (gainOf (s.fillDb[(size_t) m]));
    a.filter.setParam ("lowcut", s.lowCutHz);
    a.filter.setParam ("highcut", s.highCutHz);
    a.on.store (s.on);

    if (s.duckKey < 0 || s.duckKey >= numMixChannels)
        s.duckKey = -1;
    s.duckDb = juce::jlimit (0.0f, duckMaxDb, s.duckDb);
    s.duckThreshDb = juce::jlimit (-60.0f, 0.0f, s.duckThreshDb);
    s.duckReleaseMs = juce::jlimit (50.0f, 2000.0f, s.duckReleaseMs);
    for (int m = 0; m < numMixMonitors; ++m)
        a.ear[(size_t) m].store (s.earDb[(size_t) m] < earsAsMonitor ? gainOf (s.earDb[(size_t) m]) : -1.0f);
    a.duckFloor.store (gainOf (-s.duckDb));
    a.duckThresh.store (gainOf (s.duckThreshDb));
    a.duckRelease.store (s.duckReleaseMs * 0.001f);
    a.duckKey.store (s.duckKey);

    if (songFxHas[(size_t) f])
        songFxModel[(size_t) f] = conformFx (songFxModel[(size_t) f]);

    // A chorus keeps part of the dry sound in a chain; as a mixer effect it is told to pass its input whole, so the send
    // carries only its voices (27 Dec 2026). The word is never saved: the chorus does not list it among its text keys.
    // Since 28 Dec 2026 every effect under Mod is told so (the studio rack chorus): a new one there must answer the same
    // word. The pedal chorus is told too: it was under Mod for a day, and an act saved with it in a slot must sound as it did.
    auto run = effectNow (f);
    for (auto& slot : run.slots)
        if (mixerFxGroup (slot.type) == "Mod" || slot.type == "chorus")
            slot.setText ("send", "1");

    if (first)  a.chain.setModel (run);
    else        a.chain.setModelGently (run);
}

void Mixer::pushOutput (int o, bool first)
{
    auto& a = outs[(size_t) o];
    auto& s = now.output[(size_t) o];
    s.chain = conform (s.chain, defaultOutputModel());

    a.level.store (gainOf (s.levelDb));
    a.mute.store (s.mute);
    a.mono.store (outputMono (o));
    a.preFader.store (s.preFader);
    a.tap.store ((int) s.tap);
    a.pair.store (outputPair (o));
    a.firstReturn.store (outputSocket (o));
    a.inEars.store (outputInEars (o));
    a.follow.store (((isFillOutput (o) && ! isEarsOutput (o)) || isMonitorOutput (o)) && s.follow);
    pushInEars();

    const auto set = (size_t) (o == 0 ? mainSet.load() : 0);

    const auto run = outputRunModel (s.chain);

    for (auto& side : a.chain[set])
    {
        if (first)  side.setModel (run);
        else        side.setModelGently (run);
    }

    if (first && o == 0)
        for (auto& side : a.chain[1 - set])
            side.setModel (run);

    // The break music follows the main output's EQ, notches, limiter and line delay (Tom, 10 Dec 2026).
    if (o == 0)
        for (auto& side : musicChain)
        {
            if (first)  side.setModel (musicRunModel (s.chain));
            else        side.setModelGently (musicRunModel (s.chain));
        }
}

bool Mixer::inEarLive (int c) const noexcept
{
    if (c < 0 || c >= numMixChannels)
        return false;

    const auto& ch = now.channel[(size_t) c];
    const int iem = ch.iem;
    // It sounds while its monitor is the in-ears, or (7 Dec 2026) while that monitor's own in-ears output is on a socket.
    if (iem < 1 || iem > numMixMonitors || ! (outputInEars (iem) || earsLive (iem - 1)))
        return false;

    // It copies the voice on its socket, so it comes on with that voice (Tom, 30 Nov 2026): the duo partner's
    // in-ear vocal sounds only in a duo act. With no ordinary channel on its socket it stands alone.
    bool twin = false;
    for (int d = 0; d < numMixChannels; ++d)
    {
        const auto& other = now.channel[(size_t) d];
        if (d == c || other.iem != 0 || ch.socket < 0 || other.socket != ch.socket)
            continue;
        if (other.on)
            return true;
        twin = true;
    }

    return ! twin;
}

bool Mixer::sendTakenByInEars (int c, int m, bool inTheEars) const noexcept
{
    if (! inTheEars && earsLive (m))
        return false;

    if (c < 0 || c >= numMixChannels || m < 0 || m >= numMixMonitors || now.channel[(size_t) c].iem != 0)
        return false;

    const int socket = now.channel[(size_t) c].socket;

    for (int d = 0; d < numMixChannels; ++d)
        if (d != c && now.channel[(size_t) d].iem == m + 1 && now.channel[(size_t) d].on && socket >= 0
            && now.channel[(size_t) d].socket == socket && inEarLive (d))
            return true;

    return false;
}

void Mixer::pushInEars() noexcept
{
    for (int c = 0; c < numMixChannels; ++c)
    {
        const int iem = now.channel[(size_t) c].iem;
        chans[(size_t) c].iemTo.store (iem <= 0 ? -1 : inEarLive (c) ? iem - 1 : -2);

        int taken = 0;
        for (int m = 0; m < numMixMonitors; ++m)
            if (sendTakenByInEars (c, m, true))
                taken |= 1 << m;

        chans[(size_t) c].monTaken.store (taken);
    }

    for (int m = 0; m < numMixMonitors; ++m)
        outs[(size_t) (m + 1)].twin.store (earsLive (m));

    // The sockets the mixer listens to: every channel that is on (an in-ear channel only while it sounds).
    int mask = 0;
    for (int d = 0; d < numMixChannels; ++d)
        if (const auto& ch = now.channel[(size_t) d]; ch.on && (ch.iem == 0 || inEarLive (d)) && ch.socket >= 0 && ch.socket < numMixSockets)
            mask |= 1 << ch.socket;
    socketMask.store (mask);
}

void Mixer::pushRecord (bool first)
{
    auto& s = now.rec;
    s.chain = conform (s.chain, defaultRecordModel());
    recOut.level.store (gainOf (s.levelDb));
    juce::ignoreUnused (first);
    recOut.chain.setModel (s.chain);       // its shape never changes: only settings glide and switches fade (MasterChain.h)
    recOut.chain.setOrder (recordRunOrder (s));   // a new order dips the recording mix out and back over 20 ms (MasterChain.h)
}

void Mixer::setRecord (const MixRecordSetup& s)
{
    now.rec = s;
    pushRecord();
    actDirty = true;
    markChanged();
}

void Mixer::followLinks()
{
    // A stereo channel is two channels inside the rig: the right side takes every setting from the left
    // except its name and socket; the left pans left and the right pans right. The right side is the
    // next channel along, or (7 Dec 2026) whichever channel the left one names.
    std::array<bool, numMixChannels> carries {};

    for (int c = 0; c < numMixChannels; ++c)
    {
        auto& left = now.channel[(size_t) c];

        if (left.link && left.linkTo == c + 1)
            left.linkTo = -1;                               // the next one along is the plain way to say it

        const int r = carries[(size_t) c] ? -1 : stereoRightOf (now, c);

        // A right side cannot start a pair of its own, nor can one channel be the right side of two,
        // and a left side that is already settled is never taken as somebody's right.
        if (r < 0 || carries[(size_t) r] || (r < c && now.channel[(size_t) r].link))
        {
            left.link = false;
            left.linkTo = -1;
            continue;
        }

        auto& right = now.channel[(size_t) r];
        const auto name = right.name;
        const int socket = right.socket;
        left.pan = -1.0f;
        left.recPan = -1.0f;
        if (left.compKey == r)
            left.compKey = -1;                              // its own right side is no key (18 Dec 2026: the copy below made the
                                                            // right side its own key, which a saved act then held and a load dropped)
        right = left;
        right.name = name;
        right.socket = socket;
        right.link = false;
        right.linkTo = -1;
        right.pan = 1.0f;
        right.recPan = 1.0f;
        carries[(size_t) r] = true;
    }
}

void Mixer::setChannel (int c, const MixChannelSetup& s)
{
    if (c < 0 || c >= numMixChannels)
        return;

    const int leftBefore = stereoLeftOf (now, c), rightBefore = stereoRightOf (now, c);
    const bool wasPaired = rightBefore >= 0 || leftBefore >= 0;

    if (leftBefore >= 0)
    {
        // A change made on the right side of a stereo pair is a change to the pair.
        auto& left = now.channel[(size_t) leftBefore];
        const auto name = left.name;
        const int socket = left.socket, to = left.linkTo;
        left = s;
        left.name = name;
        left.socket = socket;
        left.link = true;
        left.linkTo = to;
        now.channel[(size_t) c].name = s.name;
        now.channel[(size_t) c].socket = s.socket;
    }
    else
    {
        // Unlinking leaves both sides in the middle again, not hard left and right.
        if (rightBefore >= 0 && ! s.link)
            now.channel[(size_t) rightBefore].pan = now.channel[(size_t) rightBefore].recPan = 0.0f;

        now.channel[(size_t) c] = s;

        if (wasPaired && ! s.link)
            now.channel[(size_t) c].pan = now.channel[(size_t) c].recPan = 0.0f;
    }

    followLinks();

    // The other side of the pair, as it was and as it is now, has changed too.
    for (const int other : { leftBefore, rightBefore, stereoRightOf (now, c) })
        if (other >= 0 && other != c && other != c - 1 && other != c + 1)
            pushChannel (other);

    if (c > 0)                      pushChannel (c - 1);
    if (c + 1 < numMixChannels)     pushChannel (c + 1);
    pushChannel (c);

    actDirty = true;
    markChanged();
}

void Mixer::setSongNames (const std::vector<SongName>& names)
{
    for (auto& n : songName)
        n.clear();

    for (const auto& n : names)
        if (n.channel >= 0 && n.channel < numMixChannels)
            songName[(size_t) n.channel] = n.name.trim().substring (0, 40);

    markChanged();
}

std::vector<Mixer::SongName> Mixer::songNames() const
{
    std::vector<SongName> list;
    for (int c = 0; c < numMixChannels; ++c)
        if (hasSongName (c))
            list.push_back ({ c, songName[(size_t) c] });
    return list;
}

juce::String Mixer::channelName (int c) const
{
    if (c < 0 || c >= numMixChannels)
        return {};

    return hasSongName (c) ? songName[(size_t) c] : now.channel[(size_t) c].name;
}

float Mixer::sendDb (int c, int f) const noexcept
{
    // The right side of a stereo pair follows the left in this too.
    const int left = stereoLeftOf (now, c), from = left >= 0 ? left : c;
    return songHas[(size_t) from][(size_t) f] ? songDb[(size_t) from][(size_t) f] : now.channel[(size_t) c].fxDb[(size_t) f];
}

void Mixer::setSongSends (const std::vector<SongSend>& sends)
{
    for (auto& row : songHas)
        row.fill (false);

    for (const auto& s : sends)
        if (s.channel >= 0 && s.channel < numMixChannels && s.fx >= 0 && s.fx < numMixFx)
        {
            songHas[(size_t) s.channel][(size_t) s.fx] = true;
            songDb[(size_t) s.channel][(size_t) s.fx] = juce::jlimit (mixOffDb, 10.0f, s.db);
        }

    for (int c = 0; c < numMixChannels; ++c)
        for (int f = 0; f < numMixFx; ++f)
            chans[(size_t) c].fx[(size_t) f].store (gainOf (sendDb (c, f)));

    markChanged();
}

std::vector<Mixer::SongSend> Mixer::songSends() const
{
    std::vector<SongSend> sends;

    for (int c = 0; c < numMixChannels; ++c)
        for (int f = 0; f < numMixFx; ++f)
            if (songHas[(size_t) c][(size_t) f])
                sends.push_back ({ c, f, songDb[(size_t) c][(size_t) f] });

    return sends;
}

void Mixer::setSongSend (int c, int f, float db)
{
    auto sends = songSends();
    sends.erase (std::remove_if (sends.begin(), sends.end(), [c, f] (const SongSend& s) { return s.channel == c && s.fx == f; }), sends.end());
    sends.push_back ({ c, f, db });
    setSongSends (sends);
}

void Mixer::clearSongSend (int c, int f)
{
    auto sends = songSends();
    sends.erase (std::remove_if (sends.begin(), sends.end(), [c, f] (const SongSend& s) { return s.channel == c && s.fx == f; }), sends.end());
    setSongSends (sends);
}

void Mixer::setSongFx (const std::vector<SongFx>& list)
{
    std::array<bool, numMixFx> had = songFxHas;
    songFxHas.fill (false);

    for (const auto& s : list)
        if (s.fx >= 0 && s.fx < numMixFx)
        {
            songFxHas[(size_t) s.fx] = true;
            songFxModel[(size_t) s.fx] = conformFx (s.effect);
        }

    for (int f = 0; f < numMixFx; ++f)
        if (had[(size_t) f] || songFxHas[(size_t) f])
            pushFx (f);

    markChanged();
}

std::vector<Mixer::SongFx> Mixer::songFx() const
{
    std::vector<SongFx> list;

    for (int f = 0; f < numMixFx; ++f)
        if (songFxHas[(size_t) f])
            list.push_back ({ f, songFxModel[(size_t) f] });

    return list;
}

void Mixer::setSongFx (int f, const fx::ChainModel& m)
{
    if (f < 0 || f >= numMixFx)
        return;

    songFxHas[(size_t) f] = true;
    songFxModel[(size_t) f] = conformFx (m);
    pushFx (f);
    markChanged();
}

void Mixer::clearSongFx (int f)
{
    if (! hasSongFx (f))
        return;

    songFxHas[(size_t) f] = false;
    pushFx (f);
    markChanged();
}

void Mixer::setFx (int f, const MixFxSetup& s)
{
    if (f < 0 || f >= numMixFx)
        return;

    // An effect's level into the main mix is the venue's; everything else about it is the mix's own and travels with the act (Tom, 6 Dec 2026).
    {
        if (std::abs (now.fx[(size_t) f].returnDb - s.returnDb) > 1.0e-4f)
            venueDirty = true;

        juce::String was, is;
        writeFx (was, f, now.fx[(size_t) f], false);
        writeFx (is, f, s, false);
        if (was != is)
            actDirty = true;
    }

    now.fx[(size_t) f] = s;
    pushFx (f);
    markChanged();
}

int Mixer::rigSocketOf (int o) const noexcept
{
    const auto& out = now.output[(size_t) o];
    const bool chosen = out.rigSocket >= 0 && out.rigSocket < numRigSockets;

    // The main mix: one socket (mono there) once chosen, else Out 1 and Out 2. Or none at all (Tom, 18 Dec 2026: "I would
    // never ever need a main output if I was doing direct outs"), so a festival's directs can have all four XLR sockets.
    if (o == 0)
        return out.rigSocket == -1 ? -1 : chosen ? out.rigSocket : 0;

    if (isEarsOutput (o))
        return earsReturn (o);

    // Chosen for the rig (Tom, 9 Dec 2026): any of the four XLR sockets, or none.
    if (out.rigSocket != rigSocketUsual)
        return chosen ? out.rigSocket : -1;

    // Never chosen, as before that day. A monitor is a wedge on Out 3 or Out 4: where it was put if that is one of the two (or
    // nowhere), else its usual one (a set-up made on the CQ may sit on returns that are other sockets here). A fill only where it was put.
    // (A monitor saved as in-ears was laid out for other wiring altogether, a pair of returns each: its usual socket.)
    if (isMonitorOutput (o) && out.inEars)
        return usualMonitorReturn (o);

    if (out.firstReturn < 0 || isAuxReturn (out.firstReturn))
        return out.firstReturn;

    return isMonitorOutput (o) ? usualMonitorReturn (o) : -1;
}

bool Mixer::rigPairOf (int o) const noexcept
{
    const auto& out = now.output[(size_t) o];

    if (o == 0)
        return out.rigSocket != -1 && ! (out.rigSocket >= 0 && out.rigSocket < numRigSockets);

    if (isEarsOutput (o))
        return true;

    if (out.rigSocket != rigSocketUsual)        // a socket chosen for the rig is one socket (Tom, 9 Dec 2026: the fills stay mono)
        return false;

    // never chosen, as before: a fill may use both Aux sockets (the main mix in stereo); a wedge is one socket
    return ! isMonitorOutput (o) && out.pair && rigSocketOf (o) == firstAuxReturn;
}

int Mixer::settledRigSocket (int o) const noexcept
{
    // One socket, one mix, whatever was loaded (17 Dec 2026, found by the mixer's random hands): setRigSocket and takeSocket
    // keep that rule when a socket is chosen on a screen, but a venue or a monitor set-up puts back only its own half of where
    // things leave, and a set-up from before 9 Dec 2026 (or one made on the test interface) can then land two mixes on one
    // socket. So where two would share, one keeps it and the other is on none until it is given a socket: the main mix first,
    // then what was chosen for the rig, then what an older build put on a socket by hand, then a wedge on its usual socket.
    // Nothing saved is changed by this, and a set-up with no two on one socket is exactly where it always was.
    if (o == 0)
        return rigSocketOf (o);

    // An in-ears output leaves its pair while a festival direct out is on either side of it (Tom, 18 Dec 2026: the IEM 2 jack
    // as two direct outs through a split lead), and comes back by itself when that direct is taken off.
    if (isEarsOutput (o))
    {
        const int r = rigSocketOf (o);
        return directHeardOn (r) >= 0 || directHeardOn (r + 1) >= 0 ? -1 : r;
    }

    const auto rank = [this] (int p)
    {
        const auto& out = now.output[(size_t) p];
        return p == 0 ? 0 : out.rigSocket != rigSocketUsual ? 1 : isAuxReturn (out.firstReturn) && ! (isMonitorOutput (p) && out.inEars) ? 2 : 3;
    };

    std::array<bool, numRigSockets + 1> taken {};

    for (int r = 0; r <= 3; ++r)
    {
        // After the main mix, the festival direct outs (Tom, 18 Dec 2026): a monitor or fill never shares a socket with one.
        if (r == 1)
            for (int k = 0; k < numRigSockets; ++k)
                if (directHeardOn (k) >= 0)
                    taken[(size_t) k] = true;

        for (int p = 0; p < firstEarsOutput; ++p)
        {
            if (rank (p) != r)
                continue;

            const int first = rigSocketOf (p);
            if (first < 0 || first >= numRigSockets)
            {
                if (p == o)
                    return first < 0 ? -1 : first;
                continue;
            }

            const int last = juce::jmin (numRigSockets - 1, first + (rigPairOf (p) ? 1 : 0));
            bool free_ = true;
            for (int k = first; k <= last; ++k)
                free_ = free_ && ! taken[(size_t) k];

            if (p == o)
                return free_ ? first : -1;

            if (free_)
                for (int k = first; k <= last; ++k)
                    taken[(size_t) k] = true;
        }
    }

    return -1;
}

int Mixer::outputSocket (int o) const noexcept
{
    o = juce::jlimit (0, numMixOutputs - 1, o);
    return mainLock ? settledRigSocket (o) : now.output[(size_t) o].firstReturn;
}

bool Mixer::outputPair (int o) const noexcept
{
    o = juce::jlimit (0, numMixOutputs - 1, o);

    if (isEarsOutput (o))
        return true;

    return mainLock ? rigPairOf (o) : now.output[(size_t) o].pair;
}

bool Mixer::outputMono (int o) const noexcept
{
    o = juce::jlimit (0, numMixOutputs - 1, o);

    if (isEarsOutput (o))
        return false;

    // On the rig's own sockets anything on one socket is one signal: a wedge, a fill, and the main mix once it is on one socket.
    return (mainLock && (isMonitorOutput (o) || ! rigPairOf (o))) || now.output[(size_t) o].mono;
}

void Mixer::pushRouting()
{
    // Only where each output leaves changes; every chain is left playing as it is.
    for (int o = 0; o < numMixOutputs; ++o)
    {
        auto& a = outs[(size_t) o];
        a.mono.store (outputMono (o));
        a.pair.store (outputPair (o));
        a.firstReturn.store (outputSocket (o));
        a.inEars.store (outputInEars (o));
    }

    for (int c = 0; c < numMixChannels; ++c)       // the direct outs leave where the rig's sockets now let them
        chans[(size_t) c].direct.store (directReturnNow (c));

    pushInEars();
}

void Mixer::setMainLocked (bool shouldBeLocked)
{
    if (mainLock == shouldBeLocked)
        return;

    mainLock = shouldBeLocked;
    pushRouting();
}

void Mixer::pushOffRigSockets (int o)
{
    const int a0 = rigSocketOf (o), a1 = a0 + (rigPairOf (o) ? 1 : 0);
    if (a0 < 0)
        return;

    for (int p = 1; p < firstEarsOutput; ++p)       // never the main mix (only Tom's own choice takes it off its socket), never the in-ears
    {
        if (p == o)
            continue;

        const int b0 = rigSocketOf (p), b1 = b0 + (rigPairOf (p) ? 1 : 0);
        if (b0 >= 0 && a0 <= b1 && b0 <= a1)
        {
            now.output[(size_t) p].rigSocket = -1;      // what is saved for the test interface (firstReturn, pair) is left alone
            venueDirty = true;
        }
    }
}

void Mixer::takeSocket (int o)
{
    if (! mainLock || o <= 0 || o >= numMixOutputs || isEarsOutput (o))
        return;

    pushOffRigSockets (o);
    pushRouting();
    markChanged();
}

bool Mixer::mainHoldsRigSocket (int socket) const noexcept
{
    const int first = rigSocketOf (0);
    return first >= 0 && socket >= first && socket <= first + (rigPairOf (0) ? 1 : 0);
}

int Mixer::directSocketOf (int c) const noexcept
{
    for (int k = 0; k < numDirectSockets; ++k)
        if (now.directOut[(size_t) k] == c)
            return k;

    return -1;
}

int Mixer::directHeardOn (int s) const noexcept
{
    if (! mainLock || s < 0 || s >= numDirectSockets)
        return -1;

    const int c = now.directOut[(size_t) s];
    if (c < 0 || c >= numMixChannels || directSocketOf (c) != s)
        return -1;

    if (s < numRigSockets && mainHoldsRigSocket (s))        // the main mix keeps a socket it is on
        return -1;

    return c;
}

int Mixer::directReturnNow (int c) const noexcept
{
    if (c < 0 || c >= numMixChannels)
        return -1;

    // On the rig's own sockets only the festival direct outs (18 Dec 2026): a per-channel direct out set on the test interface
    // names one of the CQ's returns, which here would land on top of an output. Off the rig, that one as always.
    if (mainLock)
    {
        const int s = directSocketOf (c);
        return s >= 0 && directHeardOn (s) == c ? s : -1;
    }

    return now.channel[(size_t) c].directReturn;
}

juce::String Mixer::setDirectOut (int c, int socket)
{
    if (c < 0 || c >= numMixChannels)
        return "There is no channel with that number.";

    if (socket < -1 || socket >= numDirectSockets)
        return "There is no output socket with that number.";

    if (socket >= 0 && now.channel[(size_t) c].iem > 0)
        return "An IEM channel copies a voice for the in-ears. Give the voice's own channel the direct out.";

    if (socket >= 0 && socket < numRigSockets && mainHoldsRigSocket (socket))
        return outputSocketName (socket) + " has the main mix on it. Set the main mix's To to None (direct outs only), or to one other socket, to free it.";

    for (auto& k : now.directOut)       // one socket per channel
        if (k == c)
            k = -1;

    if (socket >= 0)
    {
        now.directOut[(size_t) socket] = c;     // another channel's direct there comes off

        // One socket, one signal: a monitor or a fill on that XLR socket goes to none (the in-ears leave by themselves).
        if (socket < numRigSockets)
            for (int p = 1; p < firstEarsOutput; ++p)
            {
                const int b0 = rigSocketOf (p), b1 = b0 + (rigPairOf (p) ? 1 : 0);
                if (b0 >= 0 && socket >= b0 && socket <= b1)
                    now.output[(size_t) p].rigSocket = -1;
            }
    }

    venueDirty = true;
    pushRouting();
    markChanged();
    return {};
}

juce::String Mixer::setMainNoSocket()
{
    // Tom, 18 Dec 2026: with direct outs to a festival's desk there is no main mix to send, and its socket is wanted for a
    // direct. The mix itself still runs (a fill or a wedge that follows it, the recordings), it only leaves on no socket.
    now.output[0].rigSocket = -1;
    venueDirty = true;
    pushRouting();
    markChanged();
    return {};
}

juce::String Mixer::setRigSocket (int o, int socket)
{
    if (o < 0 || o >= numMixOutputs)
        return "There is no output with that number.";

    if (isEarsOutput (o))
        return mixOutputName (o) + " always goes out on its own in-ear socket.";

    auto& out = now.output[(size_t) o];

    if (o == 0)
        out.rigSocket = socket >= 0 && socket < numRigSockets ? socket : rigSocketUsual;
    else
    {
        if (socket >= numRigSockets)
            return "There is no output socket with that number.";

        if (socket >= 0 && mainHoldsRigSocket (socket))
            return outputSocketName (socket) + " has the main mix on it. Set the main mix to Mono, or move it, to free that socket.";

        out.rigSocket = socket < 0 ? -1 : socket;
    }

    // The latest choice wins (Tom, 18 Dec 2026): a festival direct out on a socket this output is now put on comes off it.
    if (const int a0 = rigSocketOf (o); a0 >= 0)
        for (int k = a0; k <= juce::jmin (numRigSockets - 1, a0 + (rigPairOf (o) ? 1 : 0)); ++k)
            now.directOut[(size_t) k] = -1;

    pushOffRigSockets (o);
    venueDirty = true;
    pushRouting();
    markChanged();
    return {};
}

void Mixer::setOutput (int o, const MixOutputSetup& s)
{
    if (o < 0 || o >= numMixOutputs)
        return;

    // Which sockets the main mix leaves on belongs to the rig, not to the venue.
    const auto& old = now.output[(size_t) o];
    auto before = old, after = s;
    before.firstReturn = after.firstReturn = 0;
    before.pair = after.pair = true;
    // The main output's compressors and tape are the mix's own and travel with the act, not the venue (Tom, 4 Dec 2026).
    if (o == 0 && before.chain.slots.size() == (size_t) numOutBlocks && after.chain.slots.size() == (size_t) numOutBlocks)
    {
        if (mainCompressorsText (before.chain) != mainCompressorsText (after.chain))
            actDirty = true;

        for (const int k : mainActBlocks)
            before.chain.slots[(size_t) k] = after.chain.slots[(size_t) k];
    }
    const bool sameSound = before.levelDb == after.levelDb && before.mute == after.mute && before.mono == after.mono
                           && before.preFader == after.preFader && before.name == after.name && before.chain.toText() == after.chain.toText()
                           && before.follow == after.follow;
    if (old.rigSocket != s.rigSocket && ! isEarsOutput (o))
        venueDirty = true;          // the rig's sockets are the venue's, a monitor's too

    now.output[(size_t) o] = s;
    pushOutput (o);

    if (o == 0 || (isFillOutput (o) && ! isEarsOutput (o)))     venueDirty = venueDirty || ! sameSound;
    else                                                        monitorsDirty = true;

    markChanged();
}

void Mixer::setAll (const MixerSetup& s)
{
    now = s;
    followLinks();
    for (int c = 0; c < numMixChannels; ++c)   pushChannel (c);
    for (int f = 0; f < numMixFx; ++f)         pushFx (f);
    for (int o = 0; o < numMixOutputs; ++o)    pushOutput (o);
    pushRecord();
    foh.store (gainOf (now.fohDb));
    markChanged();
}

void Mixer::setFoh (float db)
{
    db = juce::jlimit (mixOffDb, 10.0f, db);

    if (db == now.fohDb)
        return;

    now.fohDb = db;
    foh.store (gainOf (db));
    venueDirty = true;          // the FOH fader is the room's
    markChanged();
}

//==============================================================================
juce::File Mixer::presetRoot()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Mixer");
}

juce::File Mixer::presetFolder (Preset kind, const juce::File& rootFolder)
{
    static const char* const names[] { "Acts", "Venues", "Monitors", "Outputs" };
    return rootFolder.getChildFile (names[(int) kind]);
}

juce::File Mixer::strayRecordingFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test stray recordings");
}

juce::File Mixer::recordingFolder()
{
    if (recordingFolderOverride != juce::File())
        return recordingFolderOverride;

    // The self-test (memory off) must never record into Tom's own folder, even when a check forgets to say where
    // (18 Dec 2026: build 555's self-test left an empty recording on the W1 at every update). The whole self-test
    // fails if anything lands here.
    if (! memoryOnDisk.load())
        return strayRecordingFolder();

    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Recordings");
}

juce::StringArray Mixer::presetNames (Preset kind) const
{
    juce::StringArray names;

    for (const auto& f : presetFolder (kind, root).findChildFiles (juce::File::findFiles, false, "*.txt"))
        names.add (f.getFileNameWithoutExtension());

    names.sortNatural();
    return names;
}

juce::StringArray Mixer::venueList() const   { return presetNames (Preset::venue); }

juce::String Mixer::actText() const
{
    juce::String t ("# GigRig mixer: an ACT. The mix for one line-up, everything before the main fader: every channel (what is plugged in\n"
                    "# where, names, levels, EQ, compressors, sends), the main output's compressors and tape, and the sound of the mixer's\n"
                    "# reverbs and delays (which each one is, its settings, EQ and cuts). Loading it leaves the venue (the main EQ, notches,\n"
                    "# limiter, delay, the level of each reverb and delay) and the monitors alone.\n");
    for (int c = 0; c < numMixChannels; ++c)
        writeChannel (t, c, now.channel[(size_t) c]);
    t << "[" << actMainSection << "]\n" << mainCompressorsText (now.output[0].chain);     // 4 Dec 2026
    writeRecord (t, now.rec);       // the recording mix is a balance of these channels, so it travels with them
    // The sound of each reverb and delay is part of the mix (Tom, 6 Dec 2026). Its level (the "return" line) is the
    // venue's and is not written here: loading an act leaves the level alone.
    for (int f = 0; f < numMixFx; ++f)
        writeFx (t, f, now.fx[(size_t) f], false);
    t << faderbanks::toText (banks, faderLimits());     // Tom's own fader banks (5 Dec 2026): a solo night's and a duo night's differ
    return t;
}

juce::String Mixer::venueText() const
{
    juce::String t ("# GigRig mixer: a VENUE (or PA). What the room changes: the main output's EQ, notches, limiter, delay and level,\n"
                    "# the fills, and the LEVEL of each of the mixer's reverbs and delays (the 'return' line). Loading it leaves the main\n"
                    "# output's compressors and tape and the sound of each reverb and delay (they are written here only for older builds;\n"
                    "# they travel with the act), every channel and the monitors alone.\n");
    writeOutput (t, 0, now.output[0], false);
    for (int f = 0; f < numMixFx; ++f)
        writeFx (t, f, now.fx[(size_t) f]);
    for (int o = firstFillOutput; o < firstEarsOutput; ++o)
        writeOutput (t, o, now.output[(size_t) o], false);     // the delay fills: part of the room
    writeRigSockets (t, now);       // which of the rig's four XLR sockets each output leaves on (Tom, 9 Dec 2026)
    writeFoh (t, now);              // the FOH fader (Tom, 10 Dec 2026)
    writeDirectOuts (t, now);       // festival direct outs (Tom, 18 Dec 2026)
    return t;
}

juce::String Mixer::monitorsText() const
{
    juce::String t ("# GigRig mixer: MONITORS. How the two monitor mixes go out: sockets, mono or stereo, level and processing;\n"
                    "# and the level and processing of the two in-ears outputs (written as 'fill 3' and 'fill 4').\n");
    for (int o = 1; o < firstFillOutput; ++o)
        writeOutput (t, o, now.output[(size_t) o], true);
    for (int o = firstEarsOutput; o < numMixOutputs; ++o)
        writeOutput (t, o, now.output[(size_t) o], false);     // their sockets belong to the rig
    return t;
}

juce::String Mixer::outputText (int output) const
{
    juce::String t ("# GigRig mixer: ONE OUTPUT's processing (EQ, notches, compressor, limiter, delay). It can be loaded into any output.\n");
    t << "[processing]\n" << juce::String (now.output[(size_t) juce::jlimit (0, numMixOutputs - 1, output)].chain.toText());
    return t;
}

namespace
{
    juce::String writePreset (const juce::File& folder, const juce::String& name, const juce::String& text)
    {
        const auto clean = cleanName (name);

        if (clean.isEmpty())
            return "Give it a name first.";

        if (! folder.createDirectory())
            return "Could not make the folder " + folder.getFullPathName();

        return folder.getChildFile (clean + ".txt").replaceWithText (text) ? juce::String() : "Could not write " + clean + ".txt";
    }

    juce::String readPreset (const juce::File& folder, const juce::String& name, juce::String& text)
    {
        const auto file = folder.getChildFile (cleanName (name) + ".txt");

        if (! file.existsAsFile())
            return "There is no preset called '" + name + "'.";

        text = file.loadFileAsString();
        return {};
    }
}

juce::String Mixer::saveAct (const juce::String& name)
{
    if (const auto error = writePreset (presetFolder (Preset::act, root), name, actText()); error.isNotEmpty())
        return error;

    act = cleanName (name);
    actDirty = false;
    markChanged();
    return {};
}

juce::String Mixer::loadAct (const juce::String& name)
{
    juce::String text;
    if (const auto error = readPreset (presetFolder (Preset::act, root), name, text); error.isNotEmpty())
        return error;

    auto next = now;
    // An act is every channel. One saved before channels 10 to 12 existed says nothing of them, so they
    // go back to how they start (off) and are not left as the act before had them.
    {
        const auto fresh = defaultMixerSetup();
        for (int c = firstSpareChannel; c < numMixChannels; ++c)
            next.channel[(size_t) c] = fresh.channel[(size_t) c];
        // The same for effect slots 5 to 8 (28 Dec 2026) and every channel's send to them: an act that says nothing of
        // them has them off and nothing sent, whatever the act before did. Their level into the main mix is the venue's.
        for (int f = firstSpareFx; f < numMixFx; ++f)
        {
            next.fx[(size_t) f] = fresh.fx[(size_t) f];
            for (auto& ch : next.channel)
                ch.fxDb[(size_t) f] = mixOffDb;
        }
    }
    if ((readInto (next, text, channelParts | recordParts | fxParts) & channelParts) == 0)
        return "'" + name + "' holds no channels.";

    now.channel = next.channel;
    now.rec = next.rec;             // an act saved before the Recording tab has none, and leaves it as it is
    for (int c = 0; c < numMixChannels; ++c)
        pushChannel (c);
    pushRecord();

    // The sound of each reverb and delay comes with the act (Tom, 6 Dec 2026): which one it is, its settings, EQ, cuts,
    // on or off and where else it is sent. Its level into the main mix is the venue's and stays as it is.
    // An act saved before that day has none and leaves them as they are.
    for (int f = 0; f < numMixFx; ++f)
    {
        auto fxs = next.fx[(size_t) f];
        fxs.returnDb = now.fx[(size_t) f].returnDb;
        now.fx[(size_t) f] = fxs;
        pushFx (f);
    }

    // The main output's compressors and tape come with the act (more or fewer players hit them harder or softer).
    // An act saved before 4 Dec 2026 has none and leaves them as they are. Nothing else of the main output moves.
    for (const auto& sec : parseSections (text))
        if (sec.name == actMainSection)
        {
            const auto part = fx::ChainModel::fromText (sec.body.toStdString());
            auto& chain = now.output[0].chain;
            chain = conform (chain, defaultOutputModel());

            for (const int k : mainActBlocks)
                for (const auto& slot : part.slots)
                    if (slot.type == chain.slots[(size_t) k].type)
                        chain.slots[(size_t) k] = slot;
            // An act saved before the main output had an inflator (28 Dec 2026) was mixed without one.
            if (std::none_of (part.slots.begin(), part.slots.end(), [] (const fx::SlotModel& b) { return b.type == "inflate"; }))
                chain.slots[(size_t) outInflate].on = false;

            pushOutput (0);
        }

    // Tom's own fader banks come with the act. One saved before them has none, and then there are none:
    // the banks of the act before would name faders this line-up may not use.
    banks = faderbanks::fromText (text, faderLimits());

    act = cleanName (name);
    actDirty = false;
    markChanged();
    return {};
}

void Mixer::setFaderBanks (const std::vector<faderbanks::Bank>& wanted_)
{
    const auto next = faderbanks::tidy (wanted_, faderLimits());
    if (next == banks)
        return;

    banks = next;
    actDirty = true;
    markChanged();
}

juce::String Mixer::saveVenue (const juce::String& name)
{
    if (const auto error = writePreset (presetFolder (Preset::venue, root), name, venueText() + "[" + venueDaySection + "]\nsaved=" + dayStamp() + "\n"); error.isNotEmpty())
        return error;

    venue = cleanName (name);
    venueDirty = false;
    venueLastTimeFolder (root).getChildFile (venue + ".txt").deleteFile();     // the saved one is now the newest
    markChanged();
    return {};
}

juce::String Mixer::removePreset (Preset kind, const juce::String& name)
{
    const auto clean = cleanName (name);
    const auto folder = presetFolder (kind, root);
    const auto file = folder.getChildFile (clean + ".txt");

    if (clean.isEmpty() || ! file.existsAsFile())
        return "There is no preset called '" + name.substring (0, 40) + "'.";

    const auto bin = folder.getChildFile (deletedFolderName);

    if (! bin.createDirectory())
        return "Could not make the folder " + bin.getFileName() + ", so nothing was deleted.";

    const auto t = juce::Time::getCurrentTime();
    const auto stamp = dayStamp() + " " + juce::String (t.getHours()).paddedLeft ('0', 2) + juce::String (t.getMinutes()).paddedLeft ('0', 2);
    const auto place = [&bin] (const juce::String& base)
    {
        auto to = bin.getChildFile (base + ").txt");
        for (int n = 2; to.exists(); ++n)
            to = bin.getChildFile (base + ", " + juce::String (n) + ").txt");
        return to;
    };

    if (! file.moveFileTo (place (clean + " (deleted " + stamp)))
        return "Could not move '" + clean + "', so nothing was deleted.";

    if (kind == Preset::venue)
    {
        if (const auto last = venueLastTimeFolder (root).getChildFile (clean + ".txt"); last.existsAsFile())
            last.moveFileTo (place (clean + " (last time, deleted " + stamp));

        if (venue == clean) venueDirty = true;
    }
    else if (kind == Preset::act && act == clean)           actDirty = true;
    else if (kind == Preset::monitors && monitors == clean) monitorsDirty = true;

    return {};
}

juce::String Mixer::saveMonitors (const juce::String& name)
{
    if (const auto error = writePreset (presetFolder (Preset::monitors, root), name, monitorsText()); error.isNotEmpty())
        return error;

    monitors = cleanName (name);
    monitorsDirty = false;
    markChanged();
    return {};
}

juce::String Mixer::loadMonitors (const juce::String& name)
{
    juce::String text;
    if (const auto error = readPreset (presetFolder (Preset::monitors, root), name, text); error.isNotEmpty())
        return error;

    auto next = now;
    if ((readInto (next, text, monitorParts) & monitorParts) == 0)
        return "'" + name + "' holds no monitor outputs.";

    // A monitor set-up made on the CQ (or the built-in in-ears one) may sit on returns that are other sockets on the rig, and
    // may be in-ears. It loads as it was saved; on the rig's own sockets outputSocket puts each monitor on its Aux socket as a wedge.
    // The in-ears outputs come with it (their EQ, limiter and level), on the sockets they already have.
    for (int o = 1; o < numMixOutputs; ++o)
    {
        if (isFillOutput (o) && ! isEarsOutput (o))
            continue;

        if (isEarsOutput (o))
        {
            next.output[(size_t) o].firstReturn = now.output[(size_t) o].firstReturn;
            next.output[(size_t) o].pair = true;
        }

        now.output[(size_t) o] = next.output[(size_t) o];
        pushOutput (o);
    }

    monitors = cleanName (name);
    monitorsDirty = false;
    markChanged();
    return {};
}

juce::String Mixer::saveOutput (int output, const juce::String& name)
{
    return writePreset (presetFolder (Preset::output, root), name, outputText (output));
}

juce::String Mixer::loadOutput (int output, const juce::String& name)
{
    if (output < 0 || output >= numMixOutputs)
        return "No such output.";

    juce::String text;
    if (const auto error = readPreset (presetFolder (Preset::output, root), name, text); error.isNotEmpty())
        return error;

    for (const auto& sec : parseSections (text))
        if (sec.name == "processing" || sec.name.endsWith (" processing"))
        {
            auto s = now.output[(size_t) output];
            s.chain = conform (fx::ChainModel::fromText (sec.body.toStdString()), defaultOutputModel());
            setOutput (output, s);
            return {};
        }

    return "'" + name + "' holds no output processing.";
}

juce::File Mixer::venueLastTimeFolder (const juce::File& rootFolder)
{
    return presetFolder (Preset::venue, rootFolder).getChildFile ("Last time");
}

bool Mixer::hasVenueLastTime (const juce::String& name) const
{
    return cleanName (name).isNotEmpty() && venueLastTimeFolder (root).getChildFile (cleanName (name) + ".txt").existsAsFile();
}

void Mixer::keepVenueLastTime()
{
    if (venue.isEmpty() || ! venueDirty)
        return;

    // Only for a venue that has a saved file: a name with nothing behind it could never be picked again.
    if (! presetFolder (Preset::venue, root).getChildFile (venue + ".txt").existsAsFile())
        return;

    const auto folder = venueLastTimeFolder (root);
    const auto file = folder.getChildFile (venue + ".txt");
    const auto body = venueText();

    // (Compared without line ends: a file on Windows comes back with its own.)
    const auto plain = [] (const juce::String& t) { return t.removeCharacters ("\r\n"); };

    if (file.existsAsFile() && plain (file.loadFileAsString()).startsWith (plain (body)))
        return;                     // nothing moved since it was last kept

    if (folder.createDirectory())
        file.replaceWithText (body + "[" + venueDaySection + "]\nleft=" + dayStamp() + "\n");
}

std::vector<Mixer::VenueInfo> Mixer::venueInfos() const
{
    std::vector<VenueInfo> list;
    const auto day = [] (const juce::File& file, const char* key)
    {
        for (const auto& sec : parseSections (file.loadFileAsString()))
            if (sec.name == venueDaySection)
                return dayWords (sec.values[key]);
        return juce::String();
    };

    for (const auto& name : venueList())
    {
        const auto last = venueLastTimeFolder (root).getChildFile (name + ".txt");
        list.push_back ({ name, day (presetFolder (Preset::venue, root).getChildFile (name + ".txt"), "saved"),
                          last.existsAsFile() ? day (last, "left") : juce::String(), last.existsAsFile() });
    }

    return list;
}

juce::String Mixer::loadVenue (const juce::String& name)
{
    juce::String text;
    if (const auto error = readPreset (presetFolder (Preset::venue, root), name, text); error.isNotEmpty())
        return error;

    return loadVenueText (text, name, false);
}

juce::String Mixer::loadVenueLastTime (const juce::String& name)
{
    juce::String text;
    if (const auto error = readPreset (venueLastTimeFolder (root), name, text); error.isNotEmpty())
        return "There is no last-time copy of '" + name + "'.";

    return loadVenueText (text, name, true);
}

juce::String Mixer::loadVenueText (const juce::String& text, const juce::String& name, bool lastTime)
{
    auto next = now;
    const int found = readInto (next, text, mainPart | fxParts);
    if ((found & directPart) == 0)
        next.directOut = noDirectOuts();        // festival direct outs are the venue's: one saved without them has none
    if ((found & mainPart) == 0)
        return "'" + name + "' holds no main output.";

    keepVenueLastTime();            // tonight's unsaved changes to the venue being left are kept as its "last time"

    auto note = applyVenue (next, cleanName (name), (found & rigSocketPart) != 0);

    if (lastTime)
    {
        venueDirty = true;          // it is how the night ended, not what was saved
        note = note.replace ("Venue '" + cleanName (name) + "' loaded.", "Venue '" + cleanName (name) + "' loaded as it was left last time (not saved yet).");
        lastVenueNote = note;
    }

    return note;
}

juce::String Mixer::applyVenue (const MixerSetup& from, const juce::String& name, bool withRigSockets)
{
    const auto old = now.output[0];
    auto main = from.output[0];
    main.firstReturn = old.firstReturn;         // the test interface's sockets belong to the rig
    main.pair = old.pair;
    // The rig's own four XLR sockets come with the venue (Tom, 9 Dec 2026). A venue saved before that day names none and leaves them.
    main.rigSocket = withRigSockets ? from.output[0].rigSocket : old.rigSocket;
    main.chain = conform (main.chain, defaultOutputModel());

    // Tom's rule (4 Dec 2026): the room changes the EQ, the notches, the limiter and the speaker delay.
    // The main output's compressors and tape are part of the mix (they travel with the act), so they stay exactly as they are.
    if (const auto mine = conform (old.chain, defaultOutputModel()); mine.slots.size() == main.chain.slots.size())
        for (const int k : mainActBlocks)
            main.chain.slots[(size_t) k] = mine.slots[(size_t) k];

    // Never louder in a jump: a venue saved louder than the main is now keeps the level as it
    // is, and says by how much it differs so it can be raised by hand.
    juce::String note = "Venue '" + name + "' loaded.";
    const float savedDb = main.levelDb;

    if (savedDb > old.levelDb + 0.05f)
    {
        main.levelDb = old.levelDb;
        note << " It was saved " << juce::String (savedDb - old.levelDb, 1) << " dB louder than the main is now: the level has been left at "
             << dbText (old.levelDb) << ", raise it by hand.";
    }
    else if (savedDb < old.levelDb - 0.05f)
        note << " The main level fades down to its " << dbText (savedDb) << ".";

    // The new chain is built on the set that is not in use, and the audio thread fades across.
    const int idle = 1 - mainSet.load();
    for (auto& side : outs[0].chain[(size_t) idle])
        side.setModel (outputRunModel (main.chain));

    for (auto& side : musicChain)       // the break music's copy of the room's blocks moves to the new venue's settings
        side.setModelGently (musicRunModel (main.chain));

    now.output[0] = main;
    outs[0].level.store (gainOf (main.levelDb));
    outs[0].mute.store (main.mute);
    outs[0].mono.store (main.mono);
    slowLevel.store (true);
    mainSet.store (idle);

    // Of the reverbs and delays a venue brings back the LEVEL of each and nothing else (Tom, 6 Dec 2026: "I'll adjust the
    // reverb sound as part of the mix"). Which reverb, its settings, EQ and cuts are the act's and stay exactly as they are.
    for (int f = 0; f < numMixFx; ++f)
    {
        now.fx[(size_t) f].returnDb = from.fx[(size_t) f].returnDb;
        pushFx (f);
    }

    // The fills come with the venue, on the rig's own sockets, and never louder in a jump either.
    for (int o = firstFillOutput; o < firstEarsOutput; ++o)       // (the in-ears are with the monitors)
    {
        auto fill = from.output[(size_t) o];
        const auto& was = now.output[(size_t) o];
        fill.firstReturn = was.firstReturn;
        fill.pair = was.pair;
        fill.rigSocket = withRigSockets ? from.output[(size_t) o].rigSocket : was.rigSocket;
        fill.levelDb = juce::jmin (fill.levelDb, was.levelDb);
        now.output[(size_t) o] = fill;
        pushOutput (o);
    }

    // The monitors' sockets on the rig are the venue's too (which wedge is on which XLR tonight); nothing else of a monitor is.
    if (withRigSockets)
        for (int o = 1; o < firstFillOutput; ++o)
            now.output[(size_t) o].rigSocket = from.output[(size_t) o].rigSocket;

    // Festival direct outs are the venue's (Tom, 18 Dec 2026); 'from' holds none for a venue saved without them.
    now.directOut = from.directOut;

    pushRouting();

    // The FOH fader is the room's too, and never louder in a jump. A venue saved before it existed holds none,
    // and 'from' then still carries the fader as it stands.
    if (from.fohDb > now.fohDb + 0.05f)
        note << " Its FOH fader was saved " << juce::String (from.fohDb - now.fohDb, 1) << " dB higher than it is now: left at " << dbText (now.fohDb) << ", raise it by hand.";

    now.fohDb = juce::jmin (from.fohDb, now.fohDb);
    foh.store (gainOf (now.fohDb));

    venue = name;
    venueDirty = false;
    lastVenueNote = note;
    markChanged();
    return note;
}

//==============================================================================
juce::String Mixer::turnVenue (int steps, double nowMs)
{
    const auto list = venueList();

    if (list.isEmpty())
        return "No venue presets are saved yet.";

    if (browseIndex < 0 || nowMs - browseAtMs > browseTimeoutMs)
        browseIndex = juce::jmax (0, list.indexOf (venue));     // browsing starts from the venue in use

    browseIndex = juce::jlimit (0, list.size() - 1, browseIndex + steps);
    browseAtMs = nowMs;
    armedFor.clear();
    return venueScreen (nowMs);
}

juce::String Mixer::pushVenue (double nowMs)
{
    const auto list = venueList();
    const bool browsing = browseIndex >= 0 && browseIndex < list.size() && nowMs - browseAtMs <= browseTimeoutMs;

    if (! browsing)
    {
        browseIndex = -1;
        return "Turn to choose a venue first. " + venueScreen (nowMs);
    }

    const auto name = list[browseIndex];

    if (venueDirty && ! (armedFor == name && nowMs - armedAtMs <= browseTimeoutMs))
    {
        armedFor = name;
        armedAtMs = browseAtMs = nowMs;
        return "Tonight's changes to '" + (venue.isEmpty() ? juce::String ("the venue settings") : venue) + "' are not saved. Push again to load '" + name + "' over them."
               + (venue.isNotEmpty() && presetFolder (Preset::venue, root).getChildFile (venue + ".txt").existsAsFile() ? " (They are kept as its last time.)" : "");
    }

    browseIndex = -1;
    armedFor.clear();
    return loadVenue (name);
}

juce::String Mixer::venueScreen (double nowMs) const
{
    const auto inUse = (venue.isEmpty() ? juce::String ("none loaded") : "'" + venue + "'") + (venueDirty ? " (changed, not saved)" : "");
    const auto list = venueList();

    if (browseIndex >= 0 && browseIndex < list.size() && nowMs - browseAtMs <= browseTimeoutMs)
        return "Browsing: '" + list[browseIndex] + "'. Push to load it. In use: " + inUse + ".";

    return "Venue in use: " + inUse + ".";
}

//==============================================================================
std::vector<Mixer::RecordTrack> Mixer::recordTracks (int stems) const
{
    std::vector<RecordTrack> tracks;
    const bool mixing = wanted.load();
    stems = mixing ? stems : stemsOff;

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = now.channel[(size_t) c];

        // Stems: every channel heard in the mix (never an in-ear channel: monitors only), after its processing. A stereo channel's two sides are two stems.
        if (stems == stemsChannels || stems == stemsLayers)
        {
            // With layer stems the channel's own file is its live sound alone: its loops are files of their own.
            if (ch.on && ch.socket >= 0 && ch.iem == 0)
                tracks.push_back ({ c, ch.name + (stems == stemsLayers ? " live (stem)" : " (stem)"), 1, -1 });
            continue;
        }

        if (! ch.on || ch.record == RecordPoint::none || ch.socket < 0)
            continue;

        // With the mixer off there is no looper point to tap: the channel's socket after its effects is the nearest thing.
        const bool fallsBack = ! mixing && (ch.record == RecordPoint::afterLooper || ch.record == RecordPoint::afterProcessing);
        tracks.push_back ({ c, ch.name + " (" + recordPointName (fallsBack ? RecordPoint::afterEffects : ch.record) + ")", 1, ch.record == RecordPoint::raw ? ch.socket : -1 });
    }

    if (mixing)
    {
        if (now.rec.fxTracks || stems == stemsChannels || stems == stemsLayers)
            for (int f = 0; f < numMixFx; ++f)
                if (now.fx[(size_t) f].on)
                {
                    // "Effect 1 Vox plate"; a slot still called FX 1 is plain "Effect 1"
                    const auto name = now.fx[(size_t) f].name.trim();
                    const bool plain = name.isEmpty() || name.equalsIgnoreCase ("FX " + juce::String (f + 1));
                    tracks.push_back ({ recSlotFx + f, "Effect " + juce::String (f + 1) + (plain ? juce::String() : " " + name), 1 });
                }

        if (now.rec.mainMix)    tracks.push_back ({ recSlotMain, "Main mix", 2 });
        if (now.rec.mix)        tracks.push_back ({ recSlotMix, "Recording mix", 2 });
        // The same mix from just before its mastering chain, so it can be mastered again later (MasterPlayer).
        if (now.rec.mix)        tracks.push_back ({ recSlotPreMaster, MasterPlayer::preMasterTrack, 2 });

        // A file for every loop layer the looper may build (src/LayerStems.h). Which loop each one carries is only
        // known as the loops are built, so they are named when the recording stops (finishLayerFiles).
        if (stems == stemsLayers || stems == stemsRaw)
            for (int i = 0; i < numLayerOuts; ++i)
                tracks.push_back ({ recSlotLayer + i, "Loop stem " + juce::String (i + 1).paddedLeft ('0', 2), 1 });
    }

    // The soundcheck copy: every socket a channel uses, raw, once (a socket already recorded raw needs no second file).
    // Raw stems: always, whatever the act says, because the raw sockets are the live half of them.
    if (now.rec.checkCopy || stems == stemsRaw)
    {
        unsigned covered = 0;

        for (const auto& t : tracks)
            if (t.socket >= 0 && t.socket < 32)
                covered |= 1u << t.socket;

        for (int c = 0; c < numMixChannels; ++c)
        {
            const auto& ch = now.channel[(size_t) c];

            // An in-ear channel that is not sounding is as good as off (its voice is off, or the monitor is a wedge).
            if (! ch.on || (ch.iem != 0 && ! inEarLive (c)) || ch.socket < 0 || ch.socket >= 32 || (covered & (1u << ch.socket)) != 0)
                continue;

            covered |= 1u << ch.socket;
            tracks.push_back ({ recSlotRaw + c, ch.name + " (raw for soundcheck)", 1, ch.socket });
        }
    }

    return tracks;
}

Mixer::RecordRoom Mixer::recordRoom (const juce::File& parentFolder) const
{
    RecordRoom r;
    auto folder = parentFolder;

    while (! folder.isDirectory() && folder.getParentDirectory() != folder)
        folder = folder.getParentDirectory();

    r.freeGb = (double) folder.getBytesFreeOnVolume() / 1.0e9;
    const double fileRate = rate >= 88000.0 ? rate * 0.5 : rate;

    for (const auto& t : recordTracks())
        r.gbPerHour += (double) t.channels * fileRate * 3.0 * 3600.0 / 1.0e9;      // 24-bit: three bytes a sample

    r.hours = r.gbPerHour > 0.0 ? juce::jmax (0.0, r.freeGb - recordStopGb) / r.gbPerHour : 0.0;
    return r;
}

juce::String Mixer::startRecording (const juce::File& parentFolder, int stems)
{
    if (player != nullptr && player->isOpen())
        return "The master player has a recording open: close it first (it stands in for the recording mix).";

    std::vector<MixRecorder::Track> tracks;
    const auto list = recordTracks (stems);
    stems = wanted.load() ? stems : stemsOff;
    stemTaps.store (stems == stemsChannels || stems == stemsLayers);

    // A layer stems pass left open by any road ends before a new recording, so the looper never keeps layers apart
    // (or plays loops without their stereo part, after a raw pass) at a gig (bug check, 30 Dec 2026).
    if (! layerFiles.isEmpty() || layerCore.isOn())
        finishLayerFiles();

    layerTaps.store (stems == stemsLayers || stems == stemsRaw);
    rawLayerTaps.store (stems == stemsRaw);
    layerFiles.clear();

    for (const auto& t : list)
        tracks.push_back ({ t.slot, t.name, t.channels });

    if (tracks.empty())
        return "Nothing is set to be recorded. On the Recording tab, give at least one channel a record point.";

    if (const auto room = recordRoom (parentFolder); room.freeGb < recordStopGb + 0.5)
        return "The recordings drive has only " + juce::String (room.freeGb, 1) + " GB left. Clear some old recordings first.";

    const auto stamp = juce::Time::getCurrentTime();
    const auto folder = parentFolder.getChildFile (stamp.formatted ("%Y-%m-%d %H-%M-%S"));
    const auto error = rec.start (folder, tracks, rate, capacity);
    if (error.isEmpty())
        recOut.loudness.reset();        // the Integrated figure is the recording's own

    if (error.isEmpty())
    {
        recNote.clear();
        recParent = parentFolder;
        recTicks = 0;

        // A note in the folder, so the files explain themselves a year from now.
        juce::String about;
        about << "Recorded by GigRig on " << stamp.formatted ("%d %b %Y at %H:%M") << ".\n"
              << "Every file starts at the same moment and is " << juce::String (rec.fileRate() / 1000.0, 1) << " kHz, 24-bit.\n"
              << "The mixer was " << (wanted.load() ? "on" : "OFF, so channels are recorded at their sockets and there are no mixes") << ".\n\n";

        for (const auto& name : rec.fileNames())
            about << name << "\n";

        // The lines a virtual soundcheck reads: which input socket each raw file came from. Never reword them.
        const auto names = rec.fileNames();
        bool any = false;

        for (size_t i = 0; i < list.size() && (int) i < names.size(); ++i)
            if (list[i].socket >= 0)
            {
                about << (any ? "" : "\nFor a virtual soundcheck (these lines are read by the app):\n") << "soundcheck: " << names[(int) i] << " = socket " << (list[i].socket + 1) << "\n";
                any = true;
            }

        about << "\nWhat the words in the names mean:\n"
                 "  raw: the plain input socket, before any effect.\n"
                 "  raw for soundcheck: the same, kept so this recording can be played back through the rig as a virtual soundcheck.\n"
                 "  after effects: after the guitar or vocal effects chain, before the looper.\n"
                 "  after looper: the live sound and its loops together, before the channel's own gate, EQ and compressors (loops carry the processing they were recorded with).\n"
                 "  after channel processing: the live sound and its loops together, after the channel's gate, EQ and compressors, before its fader.\n"
                 "  Effect: one of the mixer's reverbs or delays alone (only its wet sound), at the level it has in the main mix.\n"
                 "  Main mix: what the PA was sent.\n"
                 "  Recording mix: the separate balance set on the Recording tab.\n"
                 "  stem: a channel after its own gate, EQ and compressors, with its loops, before its fader (a recording made with Stems).\n"
                 "  live (stem): the same without its loops (a recording made with a stem for every loop).\n"
                 "  loop T1 layer 1 (stem): one layer of a loop alone, as the looper played it back to that channel, before the channel's fader. T1 is the looper's track; layer 1 is the first recording, layer 2 the first overdub, and so on.\n"
                 "  raw loop T1 layer 1 (stem): one layer of a loop as it came in at the socket, with no effect and no channel processing (a recording made with raw stems). It lines up with the raw files.\n"
                 "  Recording mix before mastering: the same balance before its EQ, compressors and limiter, so it can be mastered again on the rig.\n"
                 "  Master (written later, by the player): the recording mix mastered again from that file.\n";
        folder.getChildFile ("About this recording.txt").replaceWithText (about);

        // Layer stems: the looper is lent memory to keep every layer apart from now on, and the files' names are
        // remembered by layer output for the naming at the end.
        if (stems == stemsLayers || stems == stemsRaw)
        {
            for (size_t i = 0; i < list.size() && (int) i < names.size(); ++i)
                if (list[i].slot >= recSlotLayer && list[i].slot < recSlotLayer + numLayerOuts)
                    layerFiles.set (list[i].slot - recSlotLayer, names[(int) i]);

            layerFolder = folder;
            layerCore.begin (rate, 16.0 * 60.0, stems == stemsRaw);
        }
    }
    else
    {
        stemTaps.store (false);
        layerTaps.store (false);
        rawLayerTaps.store (false);
    }

    return error;
}

void Mixer::stopRecording()
{
    rec.stop();
    finishLayerFiles();
}

void Mixer::finishLayerFiles()
{
    if (layerFiles.isEmpty())
    {
        if (layerCore.isOn())
        {
            layerTaps.store (false);
            rawLayerTaps.store (false);
            layerCore.end();
        }

        layerCore.tidy();
        return;
    }

    // Each "Loop stem NN" gets the name of the loop layer it carries; one that no loop played into is deleted.
    juce::StringArray kept, gone;
    const auto about = layerFolder.getChildFile ("About this recording.txt");
    auto lines = juce::StringArray::fromLines (about.loadFileAsString());

    for (int i = 0; i < layerFiles.size(); ++i)
    {
        const auto file = layerFolder.getChildFile (layerFiles[i]);
        const auto who = layerCore.who (i);
        const int line = lines.indexOf (layerFiles[i]);

        if (layerFiles[i].isEmpty() || ! file.existsAsFile())
            continue;

        if (! who.used())
        {
            file.deleteFile();
            if (line >= 0)
                lines.remove (line);
            continue;
        }

        // The channel the loop came back on: the first ordinary channel on the lane's socket.
        juce::String channel = rawLayerTaps.load() ? "Raw loop" : "Loop";

        for (int c = 0; c < numMixChannels; ++c)
            if (const auto& ch = now.channel[(size_t) c]; ch.on && ch.iem == 0 && ch.socket == who.socket && who.socket >= 0)
            {
                channel = ch.name + (rawLayerTaps.load() ? " raw loop" : " loop");
                break;
            }

        const auto base = juce::File::createLegalFileName (channel + " T" + juce::String (who.track + 1) + " layer " + juce::String (who.layer + 1)
                                                           + (who.layer == maxLoopLayers - 1 ? " and later" : "") + " (stem)");
        auto to = layerFolder.getChildFile (base + ".wav");

        for (int n = 2; to.existsAsFile() && n < 100; ++n)
            to = layerFolder.getChildFile (base + " " + juce::String (n) + ".wav");

        if (file.moveFileTo (to))
        {
            if (line >= 0)
                lines.set (line, to.getFileName());
            kept.add (to.getFileName());
        }
    }

    if (layerCore.mergedLayers() > 0 || layerCore.lostLayers() > 0)
        lines.add ("Loop layers: " + juce::String (layerCore.mergedLayers()) + " could not be kept apart (they are in the layer before them) and "
                   + juce::String (layerCore.lostLayers()) + " found no file left.");

    about.replaceWithText (lines.joinIntoString ("\n"));
    layerNote = juce::String (kept.size()) + " loop layer files"
              + (layerCore.mergedLayers() > 0 ? ", " + juce::String (layerCore.mergedLayers()) + " layers joined to the one before (no memory left)" : juce::String())
              + (layerCore.lostLayers() > 0 ? ", " + juce::String (layerCore.lostLayers()) + " layers with no file left" : juce::String());
    layerFiles.clear();
    layerTaps.store (false);
    rawLayerTaps.store (false);
    layerCore.end();
}

juce::String Mixer::recordingReportText() const
{
    juce::String t;
    t << "RECORDING\n";
    t << rec.statusText() << "\n";

    if (recNote.isNotEmpty())
        t << "RECORDING WARNING: " << recNote << "\n";

    if (layerNote.isNotEmpty() || layerCore.isOn())
        t << "Loop layer stems: " << (layerCore.isOn() ? juce::String ("being written now") : "the last recording made with them holds " + layerNote) << ".\n";

    juce::StringArray names;
    for (const auto& track : recordTracks())
        names.add (track.name + (track.channels == 2 ? " [stereo]" : ""));

    t << "Pressing Record now would write " << names.size() << " files: " << (names.isEmpty() ? juce::String ("none") : names.joinIntoString ("; ")) << ".\n";

    if (! wanted.load())
        t << "The mixer is off, so only the channels' sockets can be recorded (plain, or after their effects): no loops, no main mix and no recording mix.\n";

    const auto room = recordRoom (recordingFolder());
    t << "Recordings drive: " << juce::String (room.freeGb, 1) << " GB free; these files take " << juce::String (room.gbPerHour, 2) << " GB an hour, so about "
      << juce::String (room.hours, 1) << " hours fit. A recording stops by itself with " << juce::String (recordStopGb, 0) << " GB left.\n";

    t << "Recording mix: " << (now.rec.mix ? "written" : "not written") << ", level " << dbText (now.rec.levelDb)
      << ", EQ " << (now.rec.chain.slots[recEq].on ? "on" : "off") << ", bus compressor " << (now.rec.chain.slots[recBus].on ? "on" : "off")
      << ", limiter " << (now.rec.chain.slots[recLimiter].on ? "on at " + juce::String (now.rec.chain.slots[recLimiter].param ("ceiling", -1.0f), 1) + " dB" : juce::String ("off"))
      << ". Main mix file: " << (now.rec.mainMix ? "written" : "not written") << ". Reverbs and delays as files of their own: " << (now.rec.fxTracks ? "yes" : "no")
      << ". Raw copy for a virtual soundcheck: " << (now.rec.checkCopy ? "yes" : "no")
      << ". Heard on the main speakers (Hear): " << (recordingHeard() ? "YES, the main output plays the recording mix" : "no") << ".\n";

    // The master chain (28 Dec 2026), in the order it works, with how far each dynamic block is working now, and the loudness.
    {
        static const char* const names[numRecBlocks] { "EQ", "Bus comp", "Limiter", "M/S EQ", "Console EQ", "Program EQ", "Opto comp", "SAT", "Inflator", "Comp 1", "Comp 2", "Air", "Clipper" };
        t << "Master chain (recording mix, in working order):";
        for (const int k : recordRunOrder (now.rec))
        {
            const auto& sl = now.rec.chain.slots[(size_t) k];
            t << " " << names[k] << " " << (sl.on ? "on" : "off");
            if (const auto* e = recOut.chain.effect (k); sl.on && e != nullptr && e->hasMeter() && rec.wants (recSlotMix))
                t << " (" << juce::String (e->meterValue(), 1) << " dB)";
            t << (k == recordRunOrder (now.rec).back() ? "" : ",");
        }
        if (now.rec.chain.slots[recLimiter].on)
            t << ". Limiter Thresh " << dbText (now.rec.chain.slots[recLimiter].param ("threshold", 0.0f)) << ", Ceiling "
              << dbText (now.rec.chain.slots[recLimiter].param ("ceiling", -1.0f)) << " (1.5 ms later than the other files)";
        const auto loud = recordLoudness();
        t << ".\nLoudness of the recording mix: " << (loud.seconds > 0.0
              ? "Integrated " + (loud.integrated > -99.0f ? juce::String (loud.integrated, 1) + " LUFS" : juce::String ("--"))
                + ", Short-term " + (loud.shortTerm > -99.0f ? juce::String (loud.shortTerm, 1) : juce::String ("--"))
                + ", over " + juce::String (loud.seconds, 0) + " s"
              : juce::String ("nothing measured yet (it is measured while the recording mix is recorded, sent to the phone or heard)")) << ".\n";
    }

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = now.channel[(size_t) c];
        if (ch.on)
            t << "  " << ch.name << ": records " << recordPointName (ch.record) << "; in the recording mix "
              << (ch.recDb <= mixOffDb + 0.01f ? juce::String ("not at all") : (ch.recDb > 0.0f ? "+" : "") + juce::String (ch.recDb, 1) + " dB against the main mix")
              << ", pan " << (std::abs (ch.recPan) < 0.01f ? juce::String ("centre") : juce::String (ch.recPan, 2)) << "\n";
    }

    for (int f = 0; f < numMixFx; ++f)
        if (now.fx[(size_t) f].on)
            t << "  " << now.fx[(size_t) f].name << ": in the recording mix " << (now.fx[(size_t) f].recDb <= mixOffDb + 0.01f ? juce::String ("not at all") : juce::String (now.fx[(size_t) f].recDb, 1) + " dB, its own level (Pre: the room's level does not change it)") << "\n";

    t << phoneReportLine() << "\n";
    return t;
}

//==============================================================================
float Mixer::channelBlockDb (int c, int k) const
{
    // One compressor of a channel, wherever the channel's order has put it (3 Dec 2026). How far down, in dB (0 or more).
    const auto& a = chans[(size_t) c];

    if (k == stripComp && a.key.load() >= 0)
        return now.channel[(size_t) c].strip.slots[(size_t) k].on ? std::abs (a.ducker.meterValue()) : 0.0f;     // keyed: it works after the looper, on a compressor of its own

    const int p = a.pair.load();
    const int at = a.place[(size_t) k];
    const auto& chain = at >= 100 ? a.strip2[(size_t) p] : a.strip[(size_t) p];

    if (const auto* e = chain.effect (at % 100); e != nullptr && now.channel[(size_t) c].strip.slots[(size_t) k].on)
        return std::abs (e->meterValue());

    return 0.0f;
}

bool Mixer::channelBlockLamp (int c, int k) const
{
    if (c < 0 || c >= numMixChannels || k < 0 || k >= numStripBlocks)
        return false;

    const auto& a = chans[(size_t) c];
    const int p = a.pair.load();
    const int at = a.place[(size_t) k];
    const auto& chain = at >= 100 ? a.strip2[(size_t) p] : a.strip[(size_t) p];

    if (const auto* e = chain.effect (at % 100); e != nullptr && now.channel[(size_t) c].strip.slots[(size_t) k].on)
        return e->hasLamp() && e->lampLit();

    return false;
}

float Mixer::channelDeEssDb (int c) const
{
    if (c < 0 || c >= numMixChannels || ! now.channel[(size_t) c].strip.slots[(size_t) stripDeEsser].on)
        return 0.0f;

    // Always the last block of the second chain of the pair playing.
    const auto& chain = chans[(size_t) c].strip2[(size_t) chans[(size_t) c].pair.load()];
    const int last = (int) chain.model().slots.size() - 1;
    if (const auto* e = last >= 0 ? chain.effect (last) : nullptr; e != nullptr && e->typeId() == "deesser")
        return std::abs (e->meterValue());

    return 0.0f;
}

float Mixer::channelCompDb (int c) const
{
    // The compressor, the 1176-style insert and the levelling amplifier together.
    float down = 0.0f;

    for (int k : { stripComp, stripInsert, stripOpto })
        down += channelBlockDb (c, k);

    return down;
}

float Mixer::outputBlockDb (int o, int k) const
{
    if (const auto* e = outs[(size_t) o].chain[(size_t) (o == 0 ? mainSet.load() : 0)][0].effect (outputRunPlace (k)); e != nullptr && now.output[(size_t) o].chain.slots[(size_t) k].on)
        return std::abs (e->meterValue());

    return 0.0f;
}

bool Mixer::fxMeterDb (int f, float& db) const
{
    if (f < 0 || f >= numMixFx)
        return false;

    const auto* e = fxs[(size_t) f].chain.effect (0);
    if (e == nullptr || ! e->hasMeter())
        return false;

    db = now.fx[(size_t) f].on ? e->meterValue() : -100.0f;
    return true;
}

bool Mixer::eqDynamicDb (int at, int index, std::array<float, 6>& db) const
{
    const fx::SlotModel* model = nullptr;
    const fx::Effect* e = nullptr;

    if (at == 0 && index >= 0 && index < numMixChannels)
    {
        const auto& a = chans[(size_t) index];
        const int place = a.place[(size_t) stripEq];
        const auto& chain = place >= 100 ? a.strip2[(size_t) a.pair.load()] : a.strip[(size_t) a.pair.load()];
        model = &now.channel[(size_t) index].strip.slots[(size_t) stripEq];
        e = chain.effect (place % 100);
    }
    else if (at == 1 && index >= 0 && index < numMixOutputs)
    {
        model = &now.output[(size_t) index].chain.slots[(size_t) outEq];
        e = outs[(size_t) index].chain[(size_t) (index == 0 ? mainSet.load() : 0)][0].effect (outputRunPlace (outEq));
    }
    else if (at == 2 && index >= 0 && index < numMixFx && ! now.fx[(size_t) index].eq.slots.empty())
    {
        model = &now.fx[(size_t) index].eq.slots[0];
        e = fxs[(size_t) index].pre.effect (0);
    }

    const auto* eq = dynamic_cast<const fx::MixEq*> (e);

    if (model == nullptr || eq == nullptr || ! model->on)
        return false;

    bool any = false;
    for (int b = 0; b < fx::MixEq::numBells; ++b)
        any = any || model->param ("b" + std::to_string (b + 1) + "rng", 0.0f) != 0.0f;

    if (! any)
        return false;

    for (int b = 0; b < fx::MixEq::numBells; ++b)
        db[(size_t) b] = eq->dynamicDb (b);

    return true;
}

float Mixer::outputCompDb (int o) const
{
    // The compressor and the bus compressor together.
    return outputBlockDb (o, outComp) + outputBlockDb (o, outBus);
}

float Mixer::outputLimiterDb (int o) const
{
    if (! now.output[(size_t) o].chain.slots[outLimiter].on)
        return 0.0f;

    const auto* e = outs[(size_t) o].chain[(size_t) (o == 0 ? mainSet.load() : 0)][0].effect (outputRunPlace (outLimiter));
    float down = e != nullptr ? -std::abs (e->meterValue()) : 0.0f;

    // The break music has its own copy of the main output's limiter (10 Dec 2026): while music plays the meter shows
    // whichever of the two is turning down further, so Tom sees the music being limited too.
    if (o == 0 && musicRan.load())
        for (size_t k = 0; k < musicRunOrder.size(); ++k)
            if (musicRunOrder[k] == outLimiter)
                if (const auto* m = musicChain[0].effect ((int) k))
                    down = std::min (down, -std::abs (m->meterValue()));

    return down;
}

void Mixer::lookAt (Look what, int index, bool beforeEq, juce::uint32 nowMs)
{
    const int most = what == Look::channel ? numMixChannels : what == Look::output ? numMixOutputs : 0;

    if (index < 0 || index >= most)
        what = Look::nothing;

    if (what != Look::nothing && (what != look || index != lookIndex || beforeEq != lookBefore))
        ++lookCount;

    look = what;
    lookIndex = what == Look::nothing ? 0 : index;
    lookBefore = what != Look::nothing && beforeEq;
    lookAskedAt = nowMs;
    lookCode.store (what == Look::nothing ? -1 : (lookIndex | (lookBefore ? lookBeforeBit : 0) | (what == Look::output ? lookOutputBit : 0)));
}

void Mixer::stopLookingIfUnasked (juce::uint32 nowMs)
{
    if (look != Look::nothing && nowMs - lookAskedAt > (juce::uint32) lookTimeoutMs)
        lookAt (Look::nothing, 0, false, nowMs);
}

const std::vector<float>& Mixer::picture()
{
    if (look == Look::nothing)
    {
        pictureDb.clear();
        pictures.fast.clear();
        return pictureDb;
    }

    const auto nowMs = juce::Time::getMillisecondCounter();

    // About twenty-two times a second at most: the screens ask about sixteen times a second and smooth what is between.
    if (! pictureDb.empty() && nowMs - pictureAt < 45u)
        return pictureDb;

    pictureAt = nowMs;
    const auto written = lookTap.written();

    // No new sound since the last look (the mixer is off, or the channel is): after a moment the picture is empty, not stuck.
    pictureIdle = written == pictureWritten ? pictureIdle + 1 : 0;
    pictureWritten = written;

    if (pictureIdle >= 3)
    {
        pictureDb.assign ((size_t) spectrumBandCount, -100.0f);
        pictures.fast = pictureDb;
        return pictureDb;
    }

    pictureSamples.resize ((size_t) spectrumWindow (rate));
    lookTap.latest (pictureSamples.data(), (int) pictureSamples.size());
    spectrumPictures (pictureSamples.data(), rate, pictures);
    pictureDb = pictures.slow;
    return pictureDb;
}

void Mixer::tick()
{
    stopLookingIfUnasked (juce::Time::getMillisecondCounter());

    for (auto& c : chans)
    {
        for (int p = 0; p < 2; ++p) { c.strip[(size_t) p].collectGarbage(); c.strip2[(size_t) p].collectGarbage(); }
        c.verb.collectGarbage();
    }
    for (auto& f : fxs)     f.chain.collectGarbage();
    recOut.loudness.poll();
    if (recWatched.load (std::memory_order_relaxed) && juce::Time::getMillisecondCounter() - recWatchedAt > 3000)
        recWatched.store (false, std::memory_order_relaxed);

    // A recording never fills the drive: every few seconds the room left is looked at, away from the sound.
    if (rec.isRecording() && ++recTicks >= 50)
    {
        recTicks = 0;

        if (const auto room = recordRoom (recParent); room.freeGb < recordStopGb)
        {
            stopRecording();        // never rec.stop() alone: a layer stems pass must end with it (bug check, 30 Dec 2026)
            recNote = "The recording stopped by itself after " + juce::String (rec.seconds() / 60.0, 1) + " minutes: the drive had less than " + juce::String (recordStopGb, 0) + " GB left.";
        }
    }

    for (auto& o : outs)
        for (auto& set : o.chain)
            for (auto& side : set)
                side.collectGarbage();

    for (auto& side : musicChain)
        side.collectGarbage();

    if (dirty)
    {
        dirty = false;
        ticksSinceChange = 1;
    }
    else if (ticksSinceChange > 0 && ++ticksSinceChange > 15)
    {
        ticksSinceChange = 0;
        saveState();
    }
}

void Mixer::setPhone (bool on, float db)
{
    db = juce::jlimit (phoneMinDb, phoneMaxDb, db);
    if (on == phoneOn() && db == phoneLevelDb)
        return;

    phoneLevelDb = db;
    phoneGain.store (gainOf (db), std::memory_order_relaxed);
    phoneWanted.store (on, std::memory_order_relaxed);
    dirty = true;
}

juce::String Mixer::phoneReportLine() const
{
    juce::String t ("Phone feed: ");
    t << (phoneOn() ? "on" : "off") << ", level " << juce::String (phoneLevelDb, 1) << " dB, ";
    if (phoneOutput() < 0)
        t << "nowhere to go on this interface (only the Scarlett 18i16's S/PDIF output carries it)";
    else
        t << "on the interface's outputs " << (phoneOutput() + 1) << " and " << (phoneOutput() + 2) << " (the Scarlett's S/PDIF output, the USB OUT socket)"
          << (phoneOn() && ! wanted.load() ? "; the mixer is off, so it is silent" : "");
    return t;
}

juce::File Mixer::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("mixer.txt");
}

juce::String Mixer::stateText() const
{
    juce::String t ("# GigRig mixer: the app's own memory of the Mixer tab, so it comes back as it was left. Safe to delete (it starts afresh).\n");
    t << "[mixer]\n";
    t << "on=" << (wanted.load() ? 1 : 0) << "\n";
    t << "act=" << act << "\n";
    t << "venue=" << venue << "\n";
    t << "monitors=" << monitors << "\n";
    t << "actchanged=" << (actDirty ? 1 : 0) << "\n";
    t << "venuechanged=" << (venueDirty ? 1 : 0) << "\n";
    t << "monitorschanged=" << (monitorsDirty ? 1 : 0) << "\n";
    t << "fillsplaced=" << (fillsPlaced ? 1 : 0) << "\n";
    t << "phone=" << (phoneOn() ? 1 : 0) << "\n";
    t << "phonedb=" << num (phoneLevelDb) << "\n";

    for (int c = 0; c < numMixChannels; ++c)   writeChannel (t, c, now.channel[(size_t) c]);
    for (int f = 0; f < numMixFx; ++f)         writeFx (t, f, now.fx[(size_t) f]);
    for (int o = 0; o < numMixOutputs; ++o)    writeOutput (t, o, now.output[(size_t) o], true);
    writeRecord (t, now.rec);
    t << faderbanks::toText (banks, faderLimits());
    if (anyRigSocket (now))
        writeRigSockets (t, now);
    if (now.fohDb != 0.0f)
        writeFoh (t, now);
    if (anyDirectOut (now))
        writeDirectOuts (t, now);

    t << "[song sends]\n";
    for (const auto& s : songSends())
        t << "channel " << (s.channel + 1) << " fx " << (s.fx + 1) << "=" << num (s.db) << "\n";

    for (const auto& s : songFx())
        t << "[song fx " << (s.fx + 1) << "]\n" << juce::String (s.effect.toText());

    return t;
}

void Mixer::loadStateText (const juce::String& text)
{
    auto next = now;
    // The rig's memory holds the direct outs only while one is set: without them there are none.
    if ((readInto (next, text, channelParts | fxParts | mainPart | monitorParts | socketParts | recordParts) & directPart) == 0)
        next.directOut = noDirectOuts();
    setAll (next);

    std::vector<SongSend> sends;

    for (const auto& sec : parseSections (text))
        if (sec.name == "song sends")
            for (const auto& key : sec.values.getAllKeys())
            {
                const auto words = juce::StringArray::fromTokens (key, " ", {});
                if (words.size() == 4 && words[0] == "channel" && words[2] == "fx")
                    sends.push_back ({ words[1].getIntValue() - 1, words[3].getIntValue() - 1, sec.values[key].getFloatValue() });
            }

    setSongSends (sends);

    std::vector<SongFx> songEffects;

    for (const auto& sec : parseSections (text))
        if (sec.name.startsWith ("song fx "))
            songEffects.push_back ({ sec.name.fromLastOccurrenceOf (" ", false, false).getIntValue() - 1, fx::ChainModel::fromText (sec.body.toStdString()) });

    setSongFx (songEffects);
    banks = faderbanks::fromText (text, faderLimits());

    for (const auto& sec : parseSections (text))
        if (sec.name == "mixer")
        {
            wanted.store (sec.values["on"].getIntValue() != 0);
            act = sec.values["act"];
            venue = sec.values["venue"];
            monitors = sec.values["monitors"];
            actDirty = sec.values["actchanged"].getIntValue() != 0;
            venueDirty = sec.values["venuechanged"].getIntValue() != 0;
            monitorsDirty = sec.values["monitorschanged"].getIntValue() != 0;
            fillsPlaced = sec.values["fillsplaced"].getIntValue() != 0;
            // the phone feed (14 Dec 2026): a file from before it has neither key, and the feed starts as it does on a fresh rig
            setPhone (sec.values.containsKey ("phone") ? sec.values["phone"].getIntValue() != 0 : true,
                      sec.values.containsKey ("phonedb") ? sec.values["phonedb"].getFloatValue() : phoneStartDb);
        }

    dirty = false;
}

void Mixer::saveState()
{
    if (! memoryOnDisk.load())
        return;

    auto f = stateFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (stateText());
    keepVenueLastTime();
}

int Mixer::writeStarterPresets()
{
    // Each is written only if no file of that name is there, so Tom's own changes to one are never overwritten.
    int wrote = 0;
    const auto keep = now;
    const auto keepAct = act, keepVenue = venue, keepMonitors = monitors;
    const bool keepA = actDirty, keepV = venueDirty, keepM = monitorsDirty;
    const auto keepBanks = banks;
    banks.clear();                  // a starter act holds no fader banks: they are Tom's own to make
    // Missing, and never deleted by Tom (removePreset): a starter he has deleted stays deleted.
    const auto missing = [this] (Preset kind, const char* name)
    {
        const auto folder = presetFolder (kind, root);
        return ! folder.getChildFile (juce::String (name) + ".txt").existsAsFile()
            && folder.getChildFile (deletedFolderName).findChildFiles (juce::File::findFiles, false, juce::String (name) + " (deleted *.txt").isEmpty();
    };
    const auto write = [&] (Preset kind, const char* name, const juce::String& text)
    {
        if (missing (kind, name) && writePreset (presetFolder (kind, root), name, text).isEmpty())
            ++wrote;
    };

    now = defaultMixerSetup();
    write (Preset::act, "Solo", actText());
    write (Preset::venue, "Starting point (flat)", venueText());
    write (Preset::monitors, "Two wedges (mono)", monitorsText());
    write (Preset::output, "Flat", outputText (0));

    // A duo partner who sings and plays one instrument: the two duo channels on, into both monitors,
    // and the partner's in-ear vocal (heard only when the monitors are in-ears).
    now.channel[5].on = now.channel[6].on = now.channel[8].on = true;
    write (Preset::act, "Duo (partner sings and plays)", actText());

    // In-ears: each monitor in stereo on its own pair of sockets.
    now = defaultMixerSetup();
    now.output[1].mono = now.output[2].mono = false;
    now.output[1].firstReturn = 0;  now.output[1].pair = true;
    now.output[2].firstReturn = 2;  now.output[2].pair = true;
    now.output[1].inEars = now.output[2].inEars = true;
    now.output[1].knobEars = now.output[2].knobEars = true;        // the MON knobs turn the in-ears (11 Dec 2026)
    write (Preset::monitors, "Two in-ears (stereo)", monitorsText());

    // A small powered PA whose own limiter acts early and sounds bad: this one catches the peaks first.
    now = defaultMixerSetup();
    now.output[0].chain.slots[outEq].setParam ("lowcut", 50.0f);
    now.output[0].chain.slots[outLimiter].setParam ("ceiling", -6.0f);
    now.output[0].levelDb = -6.0f;
    write (Preset::venue, "Own PA (limiter catches peaks first)", venueText());

    now = keep;
    banks = keepBanks;
    act = keepAct; venue = keepVenue; monitors = keepMonitors;
    actDirty = keepA; venueDirty = keepV; monitorsDirty = keepM;
    return wrote;
}

//==============================================================================
juce::StringArray Mixer::warnings (const std::function<juce::String (int)>& socketNote) const
{
    juce::StringArray w;

    if (guard.load())
        w.add ("The mixer silenced itself: its main mix was far too loud for a quarter of a second, which is a howl, not music. Find the loop (an output that comes back into an input, or a microphone near a speaker), then press Reset.");

    // Festival direct outs (18 Dec 2026): one the sound crew would get nothing from.
    if (mainLock)
        for (int k = 0; k < numDirectSockets; ++k)
            if (const int c = now.directOut[(size_t) k]; c >= 0 && c < numMixChannels && directSocketOf (c) == k)
            {
                const auto& ch = now.channel[(size_t) c];
                if (directHeardOn (k) != c)
                    w.add ("The direct out of channel " + juce::String (c + 1) + " (" + ch.name + ") is set to " + outputSocketName (k)
                           + ", which the main mix is on, so it sends nothing. Put the main mix on one socket or move the direct out.");
                else if (! ch.on)
                    w.add ("The direct out on " + outputSocketName (k) + " is channel " + juce::String (c + 1) + " (" + ch.name + "), which is off, so it sends nothing.");
            }

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = now.channel[(size_t) c];

        if (! ch.on)
            continue;

        if (ch.socket < 0)
            w.add ("Channel " + juce::String (c + 1) + " (" + ch.name + ") is on but has no socket.");
        else if (socketNote != nullptr)
            if (const auto note = socketNote (ch.socket); note.isNotEmpty())
                w.add ("Channel " + juce::String (c + 1) + " (" + ch.name + "): " + note);

        if (ch.compKey >= 0 && ch.compKey < numMixChannels && ch.strip.slots[stripComp].on && ! now.channel[(size_t) ch.compKey].on)
            w.add ("Channel " + juce::String (c + 1) + " (" + ch.name + "): its compressor's key is channel " + juce::String (ch.compKey + 1) + " ("
                   + now.channel[(size_t) ch.compKey].name + "), which is off, so the compressor hears nothing and never turns down.");

        for (int d = c + 1; d < numMixChannels; ++d)
        {
            const auto& other = now.channel[(size_t) d];
            if (other.on && other.socket == ch.socket && ch.socket >= 0 && ! ch.mute && ! other.mute
                && ch.faderDb > mixOffDb && other.faderDb > mixOffDb && ch.iem == 0 && other.iem == 0)
                w.add ("Channels " + juce::String (c + 1) + " and " + juce::String (d + 1) + " both listen to socket " + juce::String (ch.socket + 1)
                       + " and both feed the main mix, so that sound is in it twice.");
        }
    }

    for (int o = 0; o < numMixOutputs; ++o)
    {
        const auto& out = now.output[(size_t) o];

        if (outputSocket (o) < 0)
        {
            if (o == 0)
                w.add (mainLock ? "The main mix is on no output socket (direct outs only), so no speaker gets the mix or the break music. Main mix, Level, To puts it back."
                                : "The main mix is not connected to any return, so nothing will be heard.");
            continue;
        }

        // A loop through the CQ (Tom, 8 Dec 2026: In-ears on returns 1 and 2, the bass listening to socket 9, the CQ's channel 9 set
        // to USB: a honk, and the guard silenced the mixer). The CQ's channel n plays return n - 8 when its source is USB, and sends
        // what it plays back on socket n. Returns 1 and 2 were proved that day; the rest follow the CQ's own numbering.
        if (! mainLock)
        {
            const int first = outputSocket (o), last = first + (outputPair (o) ? 1 : 0);
            for (int r = first; r <= last; ++r)
                for (int c = 0; c < numMixChannels; ++c)
                {
                    const auto& ch = now.channel[(size_t) c];
                    if (ch.on && ! ch.mute && ch.socket == r + 8)
                        w.add (mixOutputName (o) + " is on return " + juce::String (r + 1) + ", and channel " + juce::String (c + 1) + " (" + ch.name
                               + ") listens to socket " + juce::String (ch.socket + 1) + ". On the CQ that is one and the same channel: if its source is "
                               "set to USB, the sound goes round in a loop and howls. Move the output to another return, or leave that CQ channel on its own socket.");
                }
        }

        for (int p = o + 1; p < numMixOutputs; ++p)
        {
            if (outputSocket (p) < 0)
                continue;

            const int a0 = outputSocket (o), a1 = a0 + (outputPair (o) ? 1 : 0);
            const int b0 = outputSocket (p), b1 = b0 + (outputPair (p) ? 1 : 0);
            if (a0 <= b1 && b0 <= a1)
                w.add (mainLock ? mixOutputName (o) + " and " + mixOutputName (p) + " share an output socket, so they will be mixed together there."
                                : mixOutputName (o) + " and " + mixOutputName (p) + " share a return, so they will be mixed together there.");
        }
    }

    return w;
}

namespace
{
    /** " (SC HPF 120 Hz)" for a compressor that is on with its side-chain high-pass up, for the report. */
    juce::String scHpfWords (const fx::SlotModel& slot)
    {
        const float hz = slot.param ("listencut", fx::ListenCut::offHz);
        return slot.on && ! fx::ListenCut::isOff (hz) ? " (SC HPF " + juce::String (hz, 0) + " Hz)" : juce::String();
    }
}

juce::String Mixer::reportText() const
{
    juce::String t;
    t << "MIXER\n";
    t << "Mixer: " << (wanted.load() ? "ON (the app mixes; chains and loops go through it)" : "off (chains and loops go straight to their returns, as before)") << "\n";
    t << "Act: " << (act.isEmpty() ? juce::String ("none loaded") : "'" + act + "'") << (actDirty ? " (changed, not saved)" : "")
      << ".  Venue: " << (venue.isEmpty() ? juce::String ("none loaded") : "'" + venue + "'") << (venueDirty ? " (changed, not saved)" : "")
      << ".  Monitors: " << (monitors.isEmpty() ? juce::String ("none loaded") : "'" + monitors + "'") << (monitorsDirty ? " (changed, not saved)" : "") << ".\n";

    if (lastVenueNote.isNotEmpty())
        t << "Last venue load: " << lastVenueNote << "\n";

    t << "FOH fader: " << dbText (now.fohDb) << (fohMute.load() ? ", MUTED (the main mix and the fills are silent, break music and Bluetooth too; monitors and in-ears stay live)" : ", not muted")
      << " (over the main mix and both fills; a fill that follows the main mix takes it between the main output's compressors and its EQ)\n";
    {
        // Festival direct outs (18 Dec 2026): which channel leaves alone on which socket.
        juce::StringArray d;
        for (int k = 0; k < numDirectSockets; ++k)
            if (const int c = now.directOut[(size_t) k]; c >= 0 && c < numMixChannels && directSocketOf (c) == k)
                d.add (outputSocketName (k) + " = ch " + juce::String (c + 1) + " " + now.channel[(size_t) c].name
                       + (! mainLock ? " (rig only)" : directHeardOn (k) == c ? juce::String() : juce::String (" (SILENT: the main mix is there)")));
        t << "Direct outs: " << (d.isEmpty() ? juce::String ("none") : d.joinIntoString (", ") + " (each after its effects and Trim, with its loops, before the mixer)") << "\n";
    }
    t << "Mute inputs: " << (inputsOff.load() ? "ON (every channel's live sound is silent; loops, break music and Bluetooth carry on)" : "off") << "\n";
    if (const auto h = hushedSockets.load(); h != 0)
    {
        juce::StringArray on;
        for (int s = 0; s < numMixSockets; ++s)
            if ((h >> s & 1u) != 0)
                on.add (inputs::label (s));
        t << "48V mute: " << on.joinIntoString (", ") << " (silent for a few seconds while 48 V switches)\n";
    }

    // Tom's own fader banks (5 Dec 2026): which faders the page draws together. They change no sound.
    if (banks.empty())
        t << "Fader banks: none made.\n";
    else
    {
        juce::StringArray lines;
        for (const auto& b : banks)
        {
            juce::StringArray words;
            for (const auto& f : b.faders)
                words.add (f.kind == faderbanks::Fader::Kind::channel ? channelName (f.index)
                         : f.kind == faderbanks::Fader::Kind::fx ? "FX " + juce::String (f.index + 1)
                         : f.kind == faderbanks::Fader::Kind::output ? now.output[(size_t) f.index].name
                         : juce::String ("Bluetooth"));
            lines.add ("'" + b.name + "' (" + words.joinIntoString (", ") + ")");
        }
        t << "Fader banks: " << lines.joinIntoString ("; ") << ".\n";
    }

    {
        juce::StringArray left;
        for (const auto& v : venueInfos())
            if (v.hasLastTime)
                left.add ("'" + v.name + "'" + (v.lastTime.isNotEmpty() ? " (" + v.lastTime + ")" : juce::String()));

        t << "Recall: an act brings back every channel (names, levels, EQ, compressors, every send) and the main output's compressors and tape. "
             "A venue brings back the main EQ, notches, limiter, speaker delay and level (never louder), the fills and the reverbs and delays, and leaves the act's part alone. "
             "Last-time copies: " << (left.isEmpty() ? juce::String ("none") : left.joinIntoString (", ")) << ".\n";

        juce::StringArray named;
        for (int c = 0; c < numMixChannels; ++c)
            if (hasSongName (c))
                named.add (juce::String (c + 1) + " '" + now.channel[(size_t) c].name + "' shows as '" + songName[(size_t) c] + "'");
        if (! named.isEmpty())
            t << "Channel names from the song that is loaded: " << named.joinIntoString (", ") << ".\n";
    }

    t << "EQ curve's live picture (phone and tablet screen): asked for " << lookCount << " time" << (lookCount == 1 ? "" : "s") << " since the app started";
    if (look != Look::nothing)
        t << "; now looking at " << (look == Look::channel ? "channel " + juce::String (lookIndex + 1) : mixOutputName (lookIndex))
          << (lookBefore ? ", before its EQ" : ", after its EQ");
    t << ".\n";

    for (int c = 0; c < numMixChannels; ++c)
    {
        const auto& ch = now.channel[(size_t) c];
        t << "Channel " << (c + 1) << " " << ch.name << ": ";

        if (! ch.on)
        {
            t << "off\n";
            continue;
        }

        if (ch.iem > 0)
            t << "IN-EAR channel for monitor " << ch.iem << " (" << now.output[(size_t) ch.iem].name << "), "
              << (inEarLive (c) ? juce::String ("sounding: that monitor is set to in-ears")
                                : ! (outputInEars (ch.iem) || earsLive (ch.iem - 1)) ? juce::String ("silent: that monitor is set to a wedge")
                                                                       : juce::String ("silent: the voice on its socket is off")) << "; its fader is its send there, "
              << "own reverb " << (! ch.iemVerb.slots.empty() && ch.iemVerb.slots[0].on
                                    ? "on (" + juce::String (ch.iemVerb.slots[0].param ("reverb", 50.0f), 1) + ", decay " + juce::String (ch.iemVerb.slots[0].param ("timeb", 1.0f), 1) + " s)"
                                    : juce::String ("off")) << ", ";
        t << inputs::reportName (ch.socket) << ", trim " << juce::String (ch.trimDb, 1) << " dB"
          << (ch.gainDb >= 0.0f ? ", preamp gain " + juce::String (ch.gainDb, 1) + " dB" : juce::String())
          << (ch.inst >= 0 ? (ch.inst != 0 ? ", Inst" : ", Line") : "") << (ch.phantom >= 0 ? (ch.phantom != 0 ? ", 48V" : ", 48V off") : "")
          << (ch.air >= 0 ? juce::String (ch.air == 1 ? ", Air Presence" : ch.air == 2 ? ", Air Presence + Drive" : ", Air Off") : juce::String()) << (ch.safe >= 0 ? (ch.safe != 0 ? ", Safe" : ", Safe off") : "") << ", fader "
          << (ch.mute ? juce::String ("MUTED") : dbText (ch.faderDb)) << ", pan " << (std::abs (ch.pan) < 0.01f ? juce::String ("centre") : juce::String (ch.pan, 2));
        if (ch.iem == 0)
        {
            for (int m = 0; m < numMixMonitors; ++m)
                t << ", monitor " << (m + 1) << " " << (sendTakenByInEars (c, m) ? juce::String ("taken by its in-ear channel")
                                                        : dbText (ch.monDb[(size_t) m]) + (ch.monTap[(size_t) m] >= 0 ? " (" + juce::String (sendTapWords[juce::jlimit (0, 1, ch.monTap[(size_t) m])]) + (ch.monTap[(size_t) m] == sendPre ? juce::String (", taken ") + (ch.preTap == TapPoint::beforeProcessing ? "before its processing" : ch.preTap == TapPoint::afterEq ? "after its EQ" : "after its compressors") : juce::String()) + ")" : juce::String()));
            for (int m = 0; m < firstSpareFill; ++m)
                if (! now.output[(size_t) (firstFillOutput + m)].follow)
                    t << ", fill " << (m + 1) << " " << dbText (ch.fillDb[(size_t) m]);
        }
        for (int f = 0; f < numMixFx; ++f)
            if (sendDb (c, f) > mixOffDb || hasSongSend (c, f))
                t << ", to " << now.fx[(size_t) f].name << " " << dbText (sendDb (c, f)) << (hasSongSend (c, f) ? " (this song's own; the act says " + dbText (ch.fxDb[(size_t) f]) + ")" : juce::String());
        t << ", gate " << (ch.strip.slots[stripGate].on ? "on" : "off") << ", source enhancer " << (ch.strip.slots[stripEnhancer].on ? "on" : "off")
          << ", EQ " << (ch.strip.slots[stripEq].on ? "on" : "off") << (ch.eqKind == eqConsole ? " [the console EQ in its place]" : ch.eqKind == eqProgram ? " [the program EQ in its place]" : "") << " (low cut " << juce::String (ch.strip.slots[stripEq].param ("lowcut", 20.0f), 0) << " Hz)"
          << ", saturator " << (ch.strip.slots[stripWarmth].on ? "on" : "off")
          << ", compressor " << (ch.strip.slots[stripComp].on ? "on" : "off") << scHpfWords (ch.strip.slots[stripComp])
          << (ch.compKey >= 0 ? ", KEY from channel " + juce::String (ch.compKey + 1) + " " + now.channel[(size_t) ch.compKey].name
                                  + (ch.strip.slots[stripComp].on ? " (it ducks this channel, live and looped, after the looper)" : " (not working: the compressor is off)")
                              : juce::String())
          << ", 1176 style " << (ch.strip.slots[stripInsert].on ? "on" : "off") << scHpfWords (ch.strip.slots[stripInsert])
          << ", LA-2A style " << (ch.strip.slots[stripOpto].on ? "on" : "off") << scHpfWords (ch.strip.slots[stripOpto]) << (stereoRightOf (now, c) >= 0 ? ", STEREO, its right side on channel " + juce::String (stereoRightOf (now, c) + 1) + " (socket " + (now.channel[(size_t) stereoRightOf (now, c)].socket >= 0 ? juce::String (now.channel[(size_t) stereoRightOf (now, c)].socket + 1) : juce::String ("none")) + ")" : juce::String());
        if ((int) ch.strip.slots.size() > stripDeEsser)
        {
            // The de-esser (30 Dec 2026): its settings, and how far down it is right now.
            const auto& d = ch.strip.slots[(size_t) stripDeEsser];
            t << ", de-esser " << (d.on ? "on (Frequency " + juce::String (d.param ("frequency", 2500.0f), 0) + " Hz, Range " + juce::String (d.param ("range", 5.0f), 1) + " dB, "
                                         + (d.param ("mode", 0.0f) >= 0.5f ? "HF Only" : "Normal") + ", " + juce::String (channelDeEssDb (c), 1) + " dB down now)" : juce::String ("off"));
        }
        if (ch.order != standardStripOrder)
            t << ", REARRANGED: " << stripOrderWords (ch.order);
        t
          << ", records " << recordPointName (ch.record);
        if (mainLock && directSocketOf (c) >= 0)
            t << ", DIRECT OUT on " << outputSocketName (directSocketOf (c)) << (directHeardOn (directSocketOf (c)) == c ? juce::String() : juce::String (" (silent: the main mix is on that socket)"));
        else if (ch.directReturn >= 0)
            t << ", direct out on return " << (ch.directReturn + 1) << (mainLock ? " (test interface only, not heard here)" : "");
        if (ch.colour >= 0 && ch.colour < numChannelColours)
            t << ", strip colour " << channelColourWords[ch.colour];
        t << "\n";
    }

    for (int f = 0; f < numMixFx; ++f)
    {
        const auto& s = now.fx[(size_t) f];
        const auto& effect = effectNow (f);
        const auto* type = fx::findEffectType (effect.slots.empty() ? std::string() : effect.slots[0].type);
        juce::String settings;
        if (! effect.slots.empty())
            for (const auto& p : effect.slots[0].params)
                settings << " " << juce::String (p.first) << "=" << juce::String (p.second, 2);
        t << "Mixer effect " << (f + 1) << " " << s.name << ": " << (s.on ? "on" : "off") << ", " << (type != nullptr ? juce::String (type->name) : juce::String ("?"))
          << (hasSongFx (f) ? " (this song's own; the act's comes back with the next song)" : "") << (settings.isNotEmpty() ? " [" + settings.trim() + "]" : juce::String())
          << (s.colour >= 0 && s.colour < numChannelColours ? ", colour " + juce::String (channelColourWords[s.colour]) : juce::String())
          << ", wet low cut " << juce::String (s.lowCutHz, 0) << " Hz, wet high cut " << juce::String (s.highCutHz, 0) << " Hz, return " << dbText (s.returnDb);
        for (int m = 0; m < numMixMonitors; ++m)
            if (s.earDb[(size_t) m] < earsAsMonitor)
                t << ", to in-ears " << (m + 1) << " " << dbText (s.earDb[(size_t) m]);
        if (s.duckKey >= 0)
            t << ", ducked " << juce::String (s.duckDb, 1) << " dB by channel " << (s.duckKey + 1) << " " << now.channel[(size_t) s.duckKey].name
              << " (thresh " << juce::String (s.duckThreshDb, 0) << " dB, release " << juce::String (s.duckReleaseMs, 0) << " ms)";
        for (int m = 0; m < numMixMonitors; ++m)
            if (s.monDb[(size_t) m] > mixOffDb)
                t << ", to monitor " << (m + 1) << " " << dbText (s.monDb[(size_t) m]);
        for (int m = 0; m < firstSpareFill; ++m)
            if (s.fillDb[(size_t) m] > mixOffDb && ! now.output[(size_t) (firstFillOutput + m)].follow)
                t << ", to fill " << (m + 1) << " " << dbText (s.fillDb[(size_t) m]);
        t << "\n";
    }

    for (int o = 0; o < numMixOutputs; ++o)
    {
        const auto& s = now.output[(size_t) o];
        t << mixOutputName (o) << " output" << (o > 0 ? " (" + s.name + ")" : juce::String()) << ": ";
        if (const int first = outputSocket (o); first < 0)
            t << "not connected";
        else
        {
            t << "return " << (first + 1) << (outputPair (o) ? " and " + juce::String (first + 2) : juce::String());
            if (mainLock)       // the sockets by their engraved names (the main mix is locked to the first two on this interface)
                t << " (" << outputSocketName (first) << (outputPair (o) && first + 1 < 8 ? " and " + outputSocketName (first + 1) : juce::String()) << (isEarsOutput (o) ? ", locked" : "") << ")";
        }
        t << ", " << (outputMono (o) ? "mono" : "stereo") << ", level " << (s.mute ? juce::String ("MUTED") : dbText (s.levelDb));
        if (isMonitorOutput (o))
            t << ", " << (outputInEars (o) ? "IN-EARS" : earsLive (o - 1) ? "wedge (its in-ears are " + mixOutputName (firstEarsOutput + o - 1) + ")" : juce::String ("wedge"));
        if (isEarsOutput (o))
            t << ", " << (outputSocket (o) < 0 ? juce::String ("not in use")
                                               : "ALWAYS LIVE: Monitor " + juce::String (o - firstEarsOutput + 1) + "'s sends with its in-ear channel");
        else if (isFillOutput (o))
            t << ", " << (s.follow ? juce::String ("follows the main mix") : juce::String ("its own sends, taken ") + (s.preFader ? "before" : "after") + " the faders");
        if (isMonitorOutput (o) && s.follow)
            t << ", FOLLOWS THE MAIN MIX (its own sends are not used)";
        else if (isMonitorOutput (o))
            t << ", sends taken " << (s.preFader ? "before" : "after") << " the faders";
        if (isMonitorOutput (o))
            t << " and " << (s.tap == TapPoint::beforeProcessing ? "before each channel's processing" : s.tap == TapPoint::afterEq ? "after each channel's EQ (before its compressors)" : "after each channel's compressors");
        t << ", EQ " << (s.chain.slots[outEq].on ? "on" : "off") << ", notches " << (s.chain.slots[outNotches].on ? "on" : "off")
          << ", compressor " << (s.chain.slots[outComp].on ? "on" : "off") << scHpfWords (s.chain.slots[outComp])
          << ", bus compressor " << (s.chain.slots[outBus].on ? "on" : "off") << scHpfWords (s.chain.slots[outBus])
          << ", tape " << (s.chain.slots[outTape].on ? "on" : "off")
          << ", inflator " << (s.chain.slots[outInflate].on ? "on" : "off")
          << ", limiter " << (s.chain.slots[outLimiter].on ? "on at " + juce::String (s.chain.slots[outLimiter].param ("ceiling", -1.0f), 1) + " dB" : juce::String ("off"))
          << ", delay " << juce::String (s.chain.slots[outDelay].on ? s.chain.slots[outDelay].param ("ms", 0.0f) : 0.0f, 1) << " ms"
          << " (" << juce::String (speakerDistanceM (s.chain.slots[outDelay].on ? s.chain.slots[outDelay].param ("ms", 0.0f) : 0.0f, isFillOutput (o)), 1) << " m"
          << (isFillOutput (o) ? " + " + juce::String (fillLeadMs, 0) + " ms lead" : juce::String()) << ")\n";
    }

    const auto l = load();
    t << "The mixer's share of the processor: " << juce::String (l.average * 100.0, 1) << "% of each block on average, " << juce::String (l.busiest * 100.0, 1) << "% at its busiest in the last 10 seconds.\n";
    t << recordingReportText();

    for (const auto& w : warnings())
        t << "MIXER WARNING: " << w << "\n";

    return t;
}

//==============================================================================
void Mixer::prepare (double sampleRate, int maxBlock)
{
    rec.stop();
    finishLayerFiles();
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    capacity = juce::jmax (16, maxBlock);
    layerCore.prepare (capacity);

    laneData.assign ((size_t) numMixSockets * (size_t) capacity, 0.0f);
    laneSideData.assign ((size_t) numMixSockets * (size_t) capacity, 0.0f);
    stray.assign ((size_t) capacity, 0.0f);
    chanPre.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    chanSidePre.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    chanSideMid.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    chanSidePost.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    altSide.assign ((size_t) capacity, 0.0f);
    altSideMid.assign ((size_t) capacity, 0.0f);
    tuneSide.assign ((size_t) capacity, 0.0f);
    chanMid.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    chanPost.assign ((size_t) numMixChannels * (size_t) capacity, 0.0f);
    altMid.assign ((size_t) capacity, 0.0f);
    altPost.assign ((size_t) capacity, 0.0f);
    tuneFeed.assign ((size_t) capacity, 0.0f);
    duckGain.assign ((size_t) capacity, 1.0f);
    duckKey.assign ((size_t) capacity, 0.0f);
    for (auto& c : chans)
    {
        c.ducker.prepare (rate, capacity);
        c.duckG = {};
        c.ducking = false;
    }
    tuneDirect.assign ((size_t) capacity, 0.0f);
    stripped.fill (false);
    silence.assign ((size_t) capacity, 0.0f);
    directData.assign ((size_t) 8 * (size_t) capacity, 0.0f);
    directUsed.fill (false);
    recScratch.assign ((size_t) capacity, 0.0f);
    recMixWas = false;

    now.rec.chain = conform (now.rec.chain, defaultRecordModel());
    recOut.chain.prepare (rate, capacity, now.rec.chain, recordRunOrder (now.rec));
    recOut.loudness.prepare (rate);
    for (int side = 0; side < 2; ++side)
        recOut.bus[(size_t) side].assign ((size_t) capacity, 0.0f);

    recOut.levelG = {};
    phoneG = {};
    phoneMade = false;
    for (auto& b : phoneBuf)
        b.assign ((size_t) capacity, 0.0f);
    studioG = {};
    studioMade = false;
    for (auto& b : studioBuf)
        b.assign ((size_t) capacity, 0.0f);
    studioFade.assign ((size_t) capacity, 0.0f);

    for (auto& c : chans)
    {
        for (int p = 0; p < 2; ++p) { c.strip[(size_t) p].prepare (rate, capacity); c.strip2[(size_t) p].prepare (rate, capacity); }
        // Stopped audio finishes any change of order at once: the pair set up is the one that plays.
        c.livePair.store (c.pair.load());
        c.changeTo = -1;
        c.changePos = 0;
        c.verb.prepare (rate, capacity);
        c.wasOn = false;
        c.trimG = c.mainL = c.mainR = c.directG = c.recL = c.recR = {};
        c.monL = {}; c.monR = {}; c.fillL = {}; c.fillR = {}; c.fxG = {};
    }

    for (auto& f : fxs)
    {
        f.chain.prepare (rate, capacity);
        f.pre.prepare (rate, capacity);
        f.filter.prepare (rate, capacity);
        f.in.assign ((size_t) capacity, 0.0f);
        f.wet.assign ((size_t) capacity, 0.0f);
        f.side.assign ((size_t) capacity, 0.0f);
        f.chain.setSide (f.side.data());
        f.retG = {}; f.recG = {}; f.monG = {}; f.fillG = {};
        f.live = false;
    }

    for (int side = 0; side < 2; ++side)
    {
        musicChain[(size_t) side].prepare (rate, capacity);
        musicBuf[(size_t) side].assign ((size_t) capacity, 0.0f);
    }

    musicRan = false;

    for (auto& o : outs)
    {
        for (auto& set : o.chain)
            for (auto& side : set)
                side.prepare (rate, capacity);

        for (int side = 0; side < 2; ++side)
        {
            o.bus[(size_t) side].assign ((size_t) capacity, 0.0f);
            o.buf[(size_t) side].assign ((size_t) capacity, 0.0f);
            o.other[(size_t) side].assign ((size_t) capacity, 0.0f);
        }

        o.levelG = {};
    }

    fastStep = (float) (1.0 / juce::jmax (1.0, 0.010 * rate));              // a fader thrown end to end glides for 10 ms
    slowStep = (float) (1.0 / juce::jmax (1.0, venueFadeSeconds * rate));
    masterStep = (float) (1.0 / juce::jmax (1.0, 0.020 * rate));
    master = 0.0f;
    fohG.now = foh.load();
    gate.assign ((size_t) capacity, 1.0f);
    for (auto* taps : { &fohTap, &fohTapOther })
        for (auto& side : *taps)
            side.assign ((size_t) capacity, 0.0f);
    mainMix = (float) mainSet.load();
    guardWindowPeak = 0.0f;
    guardWindowLeft = (int) (0.010 * rate);
    guardHotWindows = 0;
}

void Mixer::setTempo (double bpm) noexcept
{
    for (auto& f : fxs)
        f.chain.setTempo (bpm);
}

bool Mixer::startBlock (int n) noexcept
{
    if (n <= 0 || n > capacity || (! wanted.load (std::memory_order_relaxed) && master <= 0.0f))
        return false;

    const int mask = socketMask.load (std::memory_order_relaxed);

    for (int s = 0; s < numMixSockets; ++s)
    {
        if ((mask & (1 << s)) != 0)
        {
            busPtrs[(size_t) s] = laneData.data() + (size_t) s * (size_t) capacity;
            juce::FloatVectorOperations::clear (busPtrs[(size_t) s], n);
        }
        else
            busPtrs[(size_t) s] = nullptr;

        sideBusPtrs[(size_t) s] = busPtrs[(size_t) s] != nullptr ? laneSideData.data() + (size_t) s * (size_t) capacity : nullptr;     // cleared by the looper when it plays into one
    }

    loopSidesPlayed = 0;

    juce::FloatVectorOperations::clear (stray.data(), n);
    return true;
}

const float* const* Mixer::stripChannels (const float* const* feed, int numIns, int n) noexcept
{
    stripped.fill (false);
    chanWide.fill (0);
    loopSideFeed.fill (nullptr);

    if (n <= 0 || n > capacity || numIns > (int) loopFeed.size())
        return feed;

    for (int s = 0; s < numIns; ++s)
        loopFeed[(size_t) s] = feed[s];

    const bool inputsOffNow = inputsOff.load (std::memory_order_relaxed);
    const juce::uint32 hushNow = hushedSockets.load (std::memory_order_relaxed);

    for (int c = 0; c < numMixChannels; ++c)
    {
        const BlockLaps::Scope lap { laps, BlockLaps::mixRest, BlockLaps::strip + c };     // where the block's time went (effects/BlockLaps.h)
        auto& ch = chans[(size_t) c];
        // An in-ear channel whose monitor is not set to in-ears is as good as off.
        const bool on = ch.on.load (std::memory_order_relaxed) && ch.iemTo.load (std::memory_order_relaxed) != -2;

        // A channel switched off fades out before it stops being worked on.
        if (! on && ! ch.wasOn)
            continue;

        const int socket = ch.socket.load (std::memory_order_relaxed);
        const bool plugged = socket >= 0 && socket < numIns && socket < numMixSockets;
        const float* live = plugged && feed[socket] != nullptr ? feed[socket] : silence.data();
        float* pre = chanPre.data() + (size_t) c * (size_t) capacity;
        float* mid = chanMid.data() + (size_t) c * (size_t) capacity;
        float* post = chanPost.data() + (size_t) c * (size_t) capacity;

        float start, step;
        // The tuner: a guitar's live sound fades out here, before anything hears it (20 ms, no click).
        // Mute inputs (a set break) silences every channel's live sound in the same place and the same way.
        // The 48V mute silences the channels on a socket whose 48 V is switching, the same way (PreampControl).
        const bool tuning = inputsOffNow || (plugged && (hushNow >> socket & 1u) != 0) || (tuningGuitars && (tunerChannels.load (std::memory_order_relaxed) & (1u << c)) != 0);
        ch.trimG.advance (tuning ? 0.0f : ch.trim.load (std::memory_order_relaxed), tuning || ch.tunedOut ? fastStep * 0.5f : fastStep * 4.0f, n, start, step);
        ch.tunedOut = tuning || (ch.tunedOut && ch.trimG.now < ch.trim.load (std::memory_order_relaxed));
        for (int i = 0; i < n; ++i)
            pre[i] = live[i] * (start + step * (float) i);

        // Stereo from a chain (setChainSides): the side signal of this channel's chain, carried beside its sound from here.
        // An in-ear channel is one signal into one monitor and takes none.
        const float* sideIn = plugged && socket < numChainSides && ch.iemTo.load (std::memory_order_relaxed) == -1 ? chainSides[socket] : nullptr;
        float* sidePre = chanSidePre.data() + (size_t) c * (size_t) capacity;
        float* sideMid = chanSideMid.data() + (size_t) c * (size_t) capacity;
        float* sidePost = chanSidePost.data() + (size_t) c * (size_t) capacity;
        const bool widePre = sideIn != nullptr;
        if (widePre)
            for (int i = 0; i < n; ++i)
                sidePre[i] = sideIn[i] * (start + step * (float) i);

        // The EQ curve's live picture: a copy of this channel for the screen, read only (Spectrum.h).
        const int looking = lookCode.load (std::memory_order_relaxed);
        if (looking == (c | lookBeforeBit))
            lookTap.write (pre, nullptr, n);

        // A new order for the blocks (Rearrange) starts warming up on the other pair.
        const int playing = ch.livePair.load (std::memory_order_relaxed);
        if (const int wanted = ch.pair.load (std::memory_order_acquire); ch.changeTo < 0 && wanted != playing)
        {
            ch.changeTo = wanted;
            ch.changePos = 0;
            ch.strip[(size_t) wanted].reset();      // from fresh, not from where it stopped last time
            ch.strip2[(size_t) wanted].reset();
        }

        juce::FloatVectorOperations::copy (post, pre, n);
        if (widePre)
            juce::FloatVectorOperations::copy (sidePost, sidePre, n);
        ch.strip[(size_t) playing].carrySide (sidePost, widePre);       // no side: the strip runs exactly as it always did
        ch.strip[(size_t) playing].process (post, n);
        juce::FloatVectorOperations::copy (mid, post, n);
        const bool wideMid = ch.strip[(size_t) playing].sideSounding();
        if (wideMid)
            juce::FloatVectorOperations::copy (sideMid, sidePost, n);
        ch.strip2[(size_t) playing].carrySide (sidePost, wideMid);
        ch.strip2[(size_t) playing].process (post, n);
        bool widePost = ch.strip2[(size_t) playing].sideSounding();
        bool wideMidNow = wideMid;

        if (ch.changeTo >= 0)
        {
            // The new order runs on the same sound beside the old one, unheard while it warms up, then the
            // sound fades across to it. Both are whole, steady sounds, so the fade has nothing to click on.
            const int to = ch.changeTo;
            const int warm = (int) (reorderWarmSeconds * rate), fade = juce::jmax (1, (int) (reorderFadeSeconds * rate));
            juce::FloatVectorOperations::copy (altPost.data(), pre, n);
            if (widePre)
                juce::FloatVectorOperations::copy (altSide.data(), sidePre, n);
            ch.strip[(size_t) to].carrySide (altSide.data(), widePre);
            ch.strip[(size_t) to].process (altPost.data(), n);
            juce::FloatVectorOperations::copy (altMid.data(), altPost.data(), n);
            const bool altWideMid = ch.strip[(size_t) to].sideSounding();
            juce::FloatVectorOperations::copy (altSideMid.data(), altSide.data(), n);
            ch.strip2[(size_t) to].carrySide (altSide.data(), altWideMid);
            ch.strip2[(size_t) to].process (altPost.data(), n);
            const bool altWidePost = ch.strip2[(size_t) to].sideSounding();

            if (ch.changePos + n > warm)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float t = juce::jlimit (0.0f, 1.0f, (float) (ch.changePos + i - warm) / (float) fade);
                    mid[i] += (altMid[(size_t) i] - mid[i]) * t;
                    post[i] += (altPost[(size_t) i] - post[i]) * t;
                }

                // The side signal fades across with the sound (a side that either order has none of counts as silence).
                if (wideMidNow || altWideMid || widePost || altWidePost)
                {
                    if (! wideMidNow)   juce::FloatVectorOperations::clear (sideMid, n);
                    if (! widePost)     juce::FloatVectorOperations::clear (sidePost, n);
                    if (! altWideMid)   juce::FloatVectorOperations::clear (altSideMid.data(), n);
                    if (! altWidePost)  juce::FloatVectorOperations::clear (altSide.data(), n);

                    for (int i = 0; i < n; ++i)
                    {
                        const float t = juce::jlimit (0.0f, 1.0f, (float) (ch.changePos + i - warm) / (float) fade);
                        sideMid[i] += (altSideMid[(size_t) i] - sideMid[i]) * t;
                        sidePost[i] += (altSide[(size_t) i] - sidePost[i]) * t;
                    }

                    wideMidNow = wideMidNow || altWideMid;
                    widePost = widePost || altWidePost;
                }
            }

            ch.changePos += n;
            if (ch.changePos >= warm + fade)
            {
                ch.livePair.store (to, std::memory_order_release);
                ch.changeTo = -1;
            }
        }

        if (looking == c)
            lookTap.write (mid, nullptr, n);
        // An in-ear channel's own reverb, after all its processing: only its in-ears ever hear this channel. The steel
        // plate is left and right (its Width): that part rides beside the channel as a side signal, so the in-ears hear
        // the plate wide and the voice itself, and anything that is one signal, as they were.
        if (ch.iemTo.load (std::memory_order_relaxed) >= 0)
        {
            ch.verb.carrySide (sidePost, widePost);
            ch.verb.process (post, n);
            widePost = ch.verb.sideSounding();
        }
        stripped[(size_t) c] = true;
        chanWide[(size_t) c] = (widePre ? 1 : 0) | (wideMidNow ? 2 : 0) | (widePost ? 4 : 0);

        // The looper hears the first channel that is on and listens to this socket.
        if (on && plugged && loopFeed[(size_t) socket] == feed[socket])
        {
            loopFeed[(size_t) socket] = post;
            loopSideFeed[(size_t) socket] = widePost ? sidePost : nullptr;      // and its stereo part, for loops in stereo (loopSides)
        }
    }

    return loopFeed.data();
}

void Mixer::process (const float* const* raw, const float* const* feed, int numIns, int n) noexcept
{
    const rtwatch::Scope soundThreadWatch;

    if (n <= 0 || n > capacity)
        return;

    const auto started = juce::Time::getHighResolutionTicks();

    for (auto& o : outs)
        for (auto& b : o.bus)
            juce::FloatVectorOperations::clear (b.data(), n);

    for (auto& f : fxs)
        juce::FloatVectorOperations::clear (f.in.data(), n);

    // The recording mix is only worked on while it is being recorded, so it costs nothing otherwise.
    // Its gains start from silence each time, which fades the first few milliseconds in.
    // Since 14 Dec 2026 also while the phone feed is live: it is the recording mix, sent to a phone.
    const bool phoneNow = phoneLive();
    const bool hearing = hearRec.load (std::memory_order_relaxed) || hearG.now != 0.0f;     // the recording mix on the main speakers (27 Dec 2026)
    const bool studioNow = studioOn.load (std::memory_order_relaxed) || studioG.now != 0.0f;       // Studio: the recording mix on OUT 1 and 2 (28 Dec 2026)
    studioMade = false;
    const bool playerOpen = player != nullptr && player->isOpen();                          // the master player stands in for the mix (28 Dec 2026)
    const bool recMixing = rec.wants (recSlotMix) || phoneNow || hearing || playerOpen || studioNow || recWatched.load (std::memory_order_relaxed);
    phoneMade = false;

    if (recMixing)
    {
        juce::FloatVectorOperations::clear (recOut.bus[0].data(), n);
        juce::FloatVectorOperations::clear (recOut.bus[1].data(), n);
    }

    if (recMixing != recMixWas)
    {
        for (auto& c : chans)   c.recL = c.recR = {};
        for (auto& f : fxs)     f.recG = {};
        recOut.levelG = {};
        if (recMixing)
            recOut.chain.snap();        // its switches as they are now, no fade from a moment long gone (MasterChain.h)
        recMixWas = recMixing;
    }

    const bool tripped = guard.load (std::memory_order_relaxed);
    const float masterNow = wanted.load (std::memory_order_relaxed) && ! tripped ? 1.0f : 0.0f;
    directUsed.fill (false);

    // ---- the channels ----
    for (int c = 0; c < numMixChannels; ++c)
    {
        const BlockLaps::Scope lap { laps, BlockLaps::mixRest, BlockLaps::mixChannel + c };     // where the block's time went (effects/BlockLaps.h)
        auto& ch = chans[(size_t) c];
        const int iemTo = ch.iemTo.load (std::memory_order_relaxed);
        const bool on = ch.on.load (std::memory_order_relaxed) && iemTo != -2;
        const bool inEar = iemTo >= 0;      // its fader is its send to that one monitor, and it goes nowhere else
        const int taken = ch.monTaken.load (std::memory_order_relaxed);

        // A channel switched off fades out before it stops being worked on. (Its file, if it has
        // one, still gets this block, as silence, so every file of a recording stays the same length.)
        // The soundcheck copy: this channel's socket, raw, whatever else happens to the channel.
        if (rec.wants (recSlotRaw + c))
        {
            const int s = ch.socket.load (std::memory_order_relaxed);
            rec.write (recSlotRaw + c, on && s >= 0 && s < numIns && raw[s] != nullptr ? raw[s] : silence.data(), nullptr, n);
        }

        if ((! on && ! ch.wasOn) || ! stripped[(size_t) c])
        {
            if (rec.wants (c))
                rec.write (c, silence.data(), nullptr, n);
            continue;
        }

        const int socket = ch.socket.load (std::memory_order_relaxed);
        const bool plugged = socket >= 0 && socket < numIns && socket < numMixSockets;
        const float* live = plugged && feed[socket] != nullptr ? feed[socket] : silence.data();
        const float* loops = plugged && busPtrs[(size_t) socket] != nullptr ? busPtrs[(size_t) socket] : silence.data();

        // The channel's own sound: live, after its own processing (done in stripChannels, before the
        // looper heard it), and every loop recorded from it. A loop was recorded after the channel's
        // processing, so it rejoins after it: at every point a monitor or the sound crew can tap.

        float* tapPre = chanPre.data() + (size_t) c * (size_t) capacity;
        float* tapMid = chanMid.data() + (size_t) c * (size_t) capacity;
        float* work = chanPost.data() + (size_t) c * (size_t) capacity;
        juce::FloatVectorOperations::add (tapPre, loops, n);
        juce::FloatVectorOperations::add (tapMid, loops, n);

        // Stereo from a chain (setChainSides): this channel's side signal at the same three places, where it has one.
        // It is live sound only: a loop is one signal. Everything below that uses it is skipped when there is none.
        const int wide = stripped[(size_t) c] ? chanWide[(size_t) c] : 0;
        float* const storePre = chanSidePre.data() + (size_t) c * (size_t) capacity;
        float* const storeMid = chanSideMid.data() + (size_t) c * (size_t) capacity;
        float* const storePost = chanSidePost.data() + (size_t) c * (size_t) capacity;
        const float* sidePre = (wide & 1) != 0 ? storePre : nullptr;
        const float* sideMid = (wide & 2) != 0 ? storeMid : nullptr;
        float* sidePost = (wide & 4) != 0 ? storePost : nullptr;
        const float* sideMain = sidePost;       // what the main mix and the recording mix get of it

        // Loops in stereo (step two, 28 Dec 2026): the stereo part of the loops recorded from this channel's socket, as the
        // looper played it in this block (Looper::setSides), rejoins where the loops do. Null when no such loop plays.
        const float* const loopSide = iemTo == -1 && plugged && socket < 32 && (loopSidesPlayed >> socket & 1u) != 0 ? sideBusPtrs[(size_t) socket] : nullptr;
        if (loopSide != nullptr)
        {
            if (sidePre != nullptr) juce::FloatVectorOperations::add (storePre, loopSide, n);  else juce::FloatVectorOperations::copy (storePre, loopSide, n);
            if (sideMid != nullptr) juce::FloatVectorOperations::add (storeMid, loopSide, n);  else juce::FloatVectorOperations::copy (storeMid, loopSide, n);
            sidePre = storePre;
            sideMid = storeMid;
        }
        const auto addWide = [n] (Out& to, const float* side, float leftStart, float leftStep, float rightStart, float rightStep) noexcept
        {
            if (side != nullptr && ! to.mono.load (std::memory_order_relaxed))
            {
                addGliding (to.bus[0].data(), side, leftStart, leftStep, n);
                addGliding (to.bus[1].data(), side, -rightStart, -rightStep, n);
            }
        };

        // The tuner, with the monitors kept: the main mix, the reverbs and the sound crew's direct
        // out get this channel's loops without its live sound (20 ms down and back, no click); the
        // monitors get both as always. (Tom, 28 Nov 2026: with an outside sound crew on direct
        // outs the guitars must still go silent while he tunes.)
        const float* forMain = work;
        const float* forDirect = tapPre;
        const bool tuningMain = tuningGuitarsMain && (tunerChannels.load (std::memory_order_relaxed) & (1u << c)) != 0;

        if (tuningMain || ch.tuneMain < 1.0f)
        {
            const float target = tuningMain ? 0.0f : 1.0f, pace = fastStep * 0.5f;
            float g = ch.tuneMain;

            for (int i = 0; i < n; ++i)
            {
                g = target > g ? juce::jmin (target, g + pace) : juce::jmax (target, g - pace);
                tuneFeed[(size_t) i] = work[i] * g + loops[i];
                tuneDirect[(size_t) i] = (tapPre[i] - loops[i]) * g + loops[i];     // tapPre already holds the loops
                if (sidePost != nullptr || loopSide != nullptr)                     // the live side goes with the live sound, a loop's stays
                    tuneSide[(size_t) i] = (sidePost != nullptr ? sidePost[i] * g : 0.0f) + (loopSide != nullptr ? loopSide[i] : 0.0f);
            }

            ch.tuneMain = g;
            forMain = tuneFeed.data();
            forDirect = tuneDirect.data();
            if (sidePost != nullptr || loopSide != nullptr)
                sideMain = tuneSide.data();
        }

        // Layer stems (src/LayerStems.h): the channel's own file is its live sound alone, here, before its loops rejoin.
        const bool liveStem = layerTaps.load (std::memory_order_relaxed) && ! rawLayerTaps.load (std::memory_order_relaxed) && rec.wants (c);
        if (liveStem)
            rec.write (c, work, nullptr, n);

        juce::FloatVectorOperations::add (work, loops, n);
        if (loopSide != nullptr)
        {
            if (sidePost != nullptr) juce::FloatVectorOperations::add (storePost, loopSide, n);  else juce::FloatVectorOperations::copy (storePost, loopSide, n);
            sidePost = storePost;
            if (sideMain != tuneSide.data())
                sideMain = sidePost;
        }
        float start, step;

        // The compressor with a key (Tom, 4 Dec 2026: the stomp ducking the bass). It listens to another
        // channel, live and looped, after that channel's own processing and before its fader, and turns this
        // one down, live and looped alike. What it hears is not this channel, so its gain can be worked out
        // by itself (the compressor is run on a row of ones) and then laid over whatever leaves here after the
        // compressors. It fades in and out, and without a key none of this runs and no sample is touched.
        {
            const int k = ch.key.load (std::memory_order_relaxed);
            const bool keyed = on && k >= 0 && k < numMixChannels && k != c;

            if (keyed || ch.duckG.now != 0.0f)
            {
                const float* heard = silence.data();

                if (keyed && stripped[(size_t) k])
                {
                    const float* theirs = chanPost.data() + (size_t) k * (size_t) capacity;

                    if (k < c)
                        heard = theirs;     // already worked on in this block: its loops are in it
                    else
                    {
                        const int ks = chans[(size_t) k].socket.load (std::memory_order_relaxed);
                        const float* theirLoops = ks >= 0 && ks < numIns && ks < numMixSockets && busPtrs[(size_t) ks] != nullptr ? busPtrs[(size_t) ks] : silence.data();
                        for (int i = 0; i < n; ++i)
                            duckKey[(size_t) i] = theirs[i] + theirLoops[i];
                        heard = duckKey.data();
                    }
                }

                if (! ch.ducking)
                    ch.ducker.reset();

                std::fill_n (duckGain.data(), n, 1.0f);
                float* gains = duckGain.data();
                ch.ducker.setKey (heard);
                ch.ducker.process (&gains, 1, n);
                ch.ducker.setKey (nullptr);

                ch.duckG.advance (keyed ? 1.0f : 0.0f, fastStep, n, start, step);
                for (int i = 0; i < n; ++i)
                {
                    const float g = 1.0f + (gains[i] - 1.0f) * (start + step * (float) i);
                    work[i] *= g;
                    gains[i] = g;
                }

                if (forMain != work)
                    juce::FloatVectorOperations::multiply (tuneFeed.data(), gains, n);
                if (sidePost != nullptr)
                {
                    juce::FloatVectorOperations::multiply (sidePost, gains, n);     // ducked with the sound it belongs to
                    if (sideMain != sidePost)
                        juce::FloatVectorOperations::multiply (tuneSide.data(), gains, n);
                }

                ch.ducking = keyed || ch.duckG.now != 0.0f;
            }
        }

        if (rec.wants (c) && ! liveStem)
        {
            const auto point = stemTaps.load (std::memory_order_relaxed) ? RecordPoint::afterProcessing : (RecordPoint) ch.record.load (std::memory_order_relaxed);
            const float* tap = point == RecordPoint::raw ? (plugged && raw[socket] != nullptr ? raw[socket] : silence.data())
                             : point == RecordPoint::afterEffects ? live
                             : point == RecordPoint::afterProcessing ? work : tapPre;
            rec.write (c, tap, nullptr, n);
        }

        // The sound crew's direct out: this source alone, live and looped, after its effects and
        // before the channel's EQ, so front of house processes it once, their way.
        float start2, step2;
        const int direct = ch.direct.load (std::memory_order_relaxed);
        ch.directG.advance (on && direct >= 0 && direct < 8 ? masterNow : 0.0f, fastStep, n, start2, step2);

        if (direct >= 0 && direct < 8 && (start2 != 0.0f || step2 != 0.0f))
        {
            auto* to = directData.data() + (size_t) direct * (size_t) capacity;
            if (! directUsed[(size_t) direct])
            {
                juce::FloatVectorOperations::clear (to, n);
                directUsed[(size_t) direct] = true;
            }
            addGliding (to, forDirect, start2, step2, n);
        }

        // A monitor can take its sends before the processing, after the tone blocks (gate,
        // warmth, EQ) or after the compressors, so a wedge need not hear the squeeze.
        raise (ch.peak, peakOf (work, n));

        const float fader = on && ! ch.mute.load (std::memory_order_relaxed) ? ch.fader.load (std::memory_order_relaxed) : 0.0f;
        const float toMain = inEar ? 0.0f : fader;     // an in-ear channel is never in the main mix, a reverb or the recording mix
        const float pan = ch.pan.load (std::memory_order_relaxed);
        const float left = juce::jmin (1.0f, 1.0f - pan), right = juce::jmin (1.0f, 1.0f + pan);    // centre is full level on both sides
        bool sounding = false;

        ch.mainL.advance (toMain * left, fastStep, n, start, step);
        addGliding (outs[0].bus[0].data(), forMain, start, step, n);
        sounding = sounding || ch.mainL.now != 0.0f;
        float startR, stepR;
        ch.mainR.advance (toMain * right, fastStep, n, startR, stepR);
        addGliding (outs[0].bus[1].data(), forMain, startR, stepR, n);
        sounding = sounding || ch.mainR.now != 0.0f;
        addWide (outs[0], sideMain, start, step, startR, stepR);       // only a main mix that is left and right

        // The recording mix: the same channel as the main mix hears it (so it follows the fader and
        // the mute), a little louder or quieter, and panned its own way.
        if (recMixing)
        {
            const float recPan = ch.recPan.load (std::memory_order_relaxed);
            const float recLevel = toMain * ch.recGain.load (std::memory_order_relaxed);
            ch.recL.advance (recLevel * juce::jmin (1.0f, 1.0f - recPan), fastStep, n, start, step);
            addGliding (recOut.bus[0].data(), forMain, start, step, n);
            if (sideMain != nullptr)
                addGliding (recOut.bus[0].data(), sideMain, start, step, n);        // the recording mix is always left and right
            ch.recR.advance (recLevel * juce::jmin (1.0f, 1.0f + recPan), fastStep, n, start, step);
            addGliding (recOut.bus[1].data(), forMain, start, step, n);
            if (sideMain != nullptr)
                addGliding (recOut.bus[1].data(), sideMain, -start, -step, n);
        }

        for (int m = 0; m < numMixMonitors; ++m)
        {
            auto& out = outs[(size_t) (m + 1)];
            // An in-ear channel: its fader into its own monitor, after all its processing, whatever the
            // monitor's tap point or pre/post choice. An ordinary channel whose send an in-ear channel has
            // taken sends nothing there, so the voice is not in the in-ears twice.
            // The send's own Pre or Post if it has one (7 Dec 2026), else the monitor's.
            const int ownTap = ch.monTap[(size_t) m].v.load (std::memory_order_relaxed);
            const bool pre = ownTap < 0 ? out.preFader.load (std::memory_order_relaxed) : ownTap != sendPost;
            // With that monitor's in-ears output live (7 Dec 2026) the monitor is the wedge: it keeps every ordinary send and
            // never hears the in-ear channel, and the in-ears output (below) gets what the monitor used to get as in-ears.
            const bool twin = out.twin.load (std::memory_order_relaxed);
            const float usual = ch.mon[(size_t) m].load (std::memory_order_relaxed) * (pre ? 1.0f : fader);
            const float asEars = ! on ? 0.0f
                               : inEar ? (m == iemTo ? fader : 0.0f)
                               : (taken & (1 << m)) != 0 ? 0.0f
                               : usual;
            const float send = ! twin ? asEars : ! on || inEar ? 0.0f : usual;
            const int tap = inEar ? 2 : ownTap < 0 ? out.tap.load (std::memory_order_relaxed) : pre ? ch.preTap.load (std::memory_order_relaxed) : 2;
            const float* from = tap == 0 ? tapPre : tap == 1 ? tapMid : work;
            const float* sideFrom = tap == 0 ? sidePre : tap == 1 ? sideMid : sidePost;
            ch.monL[(size_t) m].advance (send * left, fastStep, n, start, step);
            addGliding (out.bus[0].data(), from, start, step, n);
            ch.monR[(size_t) m].advance (send * right, fastStep, n, startR, stepR);
            addGliding (out.bus[1].data(), from, startR, stepR, n);
            addWide (out, sideFrom, start, step, startR, stepR);       // only a monitor that is left and right
            sounding = sounding || ch.monL[(size_t) m].now != 0.0f || ch.monR[(size_t) m].now != 0.0f;

            if (twin || ch.earL[(size_t) m].now != 0.0f || ch.earR[(size_t) m].now != 0.0f)
            {
                auto& ears = outs[(size_t) (firstEarsOutput + m)];
                ch.earL[(size_t) m].advance (twin ? asEars * left : 0.0f, fastStep, n, start, step);
                addGliding (ears.bus[0].data(), from, start, step, n);
                ch.earR[(size_t) m].advance (twin ? asEars * right : 0.0f, fastStep, n, startR, stepR);
                addGliding (ears.bus[1].data(), from, startR, stepR, n);
                addWide (ears, sideFrom, start, step, startR, stepR);
                sounding = sounding || ch.earL[(size_t) m].now != 0.0f || ch.earR[(size_t) m].now != 0.0f;
            }
        }

        // A fill on its own sends (an aux, a sub): the channel as the main mix hears it, before or after its fader.
        for (int m = 0; m < firstSpareFill; ++m)
        {
            auto& out = outs[(size_t) (firstFillOutput + m)];
            const bool own = ! out.follow.load (std::memory_order_relaxed);
            const int ownTap = ch.fillTap[(size_t) m].v.load (std::memory_order_relaxed);
            const bool preFill = ownTap < 0 ? out.preFader.load (std::memory_order_relaxed) : ownTap != sendPost;
            const float send = ! on || inEar || ! own ? 0.0f
                             : ch.fill[(size_t) m].load (std::memory_order_relaxed) * (preFill ? 1.0f : fader);
            ch.fillL[(size_t) m].advance (send * left, fastStep, n, start, step);
            addGliding (out.bus[0].data(), forMain, start, step, n);
            ch.fillR[(size_t) m].advance (send * right, fastStep, n, start, step);
            addGliding (out.bus[1].data(), forMain, start, step, n);
            sounding = sounding || ch.fillL[(size_t) m].now != 0.0f || ch.fillR[(size_t) m].now != 0.0f;
        }

        for (int f = 0; f < numMixFx; ++f)
        {
            ch.fxG[(size_t) f].advance (toMain * ch.fx[(size_t) f].load (std::memory_order_relaxed), fastStep, n, start, step);
            addGliding (fxs[(size_t) f].in.data(), forMain, start, step, n);
            sounding = sounding || ch.fxG[(size_t) f].now != 0.0f;
        }

        ch.wasOn = on || sounding || ch.directG.now != 0.0f;
    }

    // Loops recorded from a socket that no channel listens to still have to be heard somewhere.
    if (const float p = peakOf (stray.data(), n); p > 0.0f)
    {
        raise (strayPeak, p);
        juce::FloatVectorOperations::add (outs[0].bus[0].data(), stray.data(), n);
        juce::FloatVectorOperations::add (outs[0].bus[1].data(), stray.data(), n);

        if (recMixing)
        {
            juce::FloatVectorOperations::add (recOut.bus[0].data(), stray.data(), n);
            juce::FloatVectorOperations::add (recOut.bus[1].data(), stray.data(), n);
        }
    }

    // ---- the mixer's reverbs and delays: after the looper, so never in a loop ----
    for (int k = 0; k < numMixFx; ++k)
    {
        const BlockLaps::Scope lap { laps, BlockLaps::mixRest, BlockLaps::mixFx + k };     // where the block's time went (effects/BlockLaps.h)
        auto& f = fxs[(size_t) k];
        const bool on = f.on.load (std::memory_order_relaxed);

        if (! on && ! f.live)
        {
            if (rec.wants (recSlotFx + k))
                rec.write (recSlotFx + k, silence.data(), nullptr, n);
            continue;
        }

        f.pre.process (f.in.data(), n);      // the EQ on what goes into the effect
        juce::FloatVectorOperations::copy (f.wet.data(), f.in.data(), n);
        f.chain.process (f.wet.data(), n);
        juce::FloatVectorOperations::subtract (f.wet.data(), f.in.data(), n);      // every effect passes its input straight through: take it away, the wet sound is left
        float* wet = f.wet.data();

        // A stereo effect (the hall reverb or the studio delay with Width up; 18 Dec 2026) also hands over a side signal:
        // left is the wet sound plus it, right the wet sound minus it. It is added, after everything the mono effect
        // always did, only to what is heard in stereo: the main mix, the recording mix, the in-ears outputs and a stereo
        // monitor. Anything that is one signal never gets it, so it plays exactly what it played before. No side
        // signal (every other effect, and Width at 0) = not one sample more is worked on.
        float* const side = f.chain.sideSounding() ? f.side.data() : nullptr;

        if (side != nullptr)
        {
            float* both[2] { wet, side };
            f.filter.process (both, 2, n);
        }
        else
            f.filter.process (&wet, 1, n);

        const auto addSide = [side, n] (Out& to, float start, float step) noexcept
        {
            if (side != nullptr && ! to.mono.load (std::memory_order_relaxed))
            {
                addGliding (to.bus[0].data(), side, start, step, n);
                addGliding (to.bus[1].data(), side, -start, -step, n);
            }
        };

        // Duck (Tom, 1 Jan 2027): a key channel turns the whole wet sound down while it sounds and lets it back up in the
        // gaps. The key is that channel after its own processing and before its fader, its loops with it (every channel has
        // been worked on by now). How loud the key is is read once a block; the gain then moves sample by sample, 10 ms down
        // and the release up, so nothing clicks. With no key, and once the gain is back at 1, none of this runs and not one
        // sample is touched.
        {
            const int key = f.duckKey.load (std::memory_order_relaxed);
            const bool keyed = key >= 0 && key < numMixChannels;

            if (keyed || f.duckNow != 1.0f)
            {
                const float heardNow = keyed && stripped[(size_t) key] ? peakOf (chanPost.data() + (size_t) key * (size_t) capacity, n) : 0.0f;
                const float blockS = (float) n / (float) rate;
                f.duckHeard = heardNow > f.duckHeard ? heardNow : f.duckHeard * std::exp (-blockS / 0.05f);

                const float thresh = f.duckThresh.load (std::memory_order_relaxed);
                const float overDb = f.duckHeard > 1.0e-6f ? 20.0f * std::log10 (f.duckHeard / thresh) : -100.0f;
                const float amount = keyed ? juce::jlimit (0.0f, 1.0f, overDb / duckKneeDb) : 0.0f;
                const float target = 1.0f + (f.duckFloor.load (std::memory_order_relaxed) - 1.0f) * amount;
                const float down = 1.0f - std::exp (-1.0f / ((float) rate * 0.010f));
                const float up = 1.0f - std::exp (-1.0f / ((float) rate * juce::jmax (0.05f, f.duckRelease.load (std::memory_order_relaxed))));
                float g = f.duckNow;

                for (int i = 0; i < n; ++i)
                {
                    g += (target - g) * (target < g ? down : up);
                    wet[i] *= g;
                    if (side != nullptr)
                        side[i] *= g;
                }

                f.duckNow = ! keyed && g > 0.9999f ? 1.0f : g;
                f.duckShown.store (f.duckNow, std::memory_order_relaxed);
            }
        }

        raise (f.peak, peakOf (wet, n));

        float start, step;
        f.retG.advance (on ? f.ret.load (std::memory_order_relaxed) : 0.0f, fastStep, n, start, step);
        addGliding (outs[0].bus[0].data(), wet, start, step, n);
        addGliding (outs[0].bus[1].data(), wet, start, step, n);
        addSide (outs[0], start, step);
        bool sounding = f.retG.now != 0.0f;

        // Recorded as a file of its own: the wet sound alone, at the level it has in the main mix (one signal: the two sides together).
        if (rec.wants (recSlotFx + k))
        {
            for (int i = 0; i < n; ++i)
                recScratch[(size_t) i] = wet[i] * (start + step * (float) i);

            rec.write (recSlotFx + k, recScratch.data(), nullptr, n);
        }

        if (recMixing)
        {
            f.recG.advance (on ? f.recGain.load (std::memory_order_relaxed) : 0.0f, fastStep, n, start, step);       // its own level (27 Dec 2026)
            addGliding (recOut.bus[0].data(), wet, start, step, n);
            addGliding (recOut.bus[1].data(), wet, start, step, n);

            if (side != nullptr)
            {
                addGliding (recOut.bus[0].data(), side, start, step, n);
                addGliding (recOut.bus[1].data(), side, -start, -step, n);
            }
        }

        for (int m = 0; m < numMixMonitors; ++m)
        {
            f.monG[(size_t) m].advance (on ? f.mon[(size_t) m].load (std::memory_order_relaxed) : 0.0f, fastStep, n, start, step);
            addGliding (outs[(size_t) (m + 1)].bus[0].data(), wet, start, step, n);
            addGliding (outs[(size_t) (m + 1)].bus[1].data(), wet, start, step, n);
            addSide (outs[(size_t) (m + 1)], start, step);
            sounding = sounding || f.monG[(size_t) m].now != 0.0f;

            // The same send into that monitor's in-ears output while it is live.
            if (const bool twin = outs[(size_t) (m + 1)].twin.load (std::memory_order_relaxed); twin || f.earG[(size_t) m].now != 0.0f)
            {
                // Its own level there once Tom has set one (1 Jan 2027); until then the monitor's send, as it always was.
                const float own = f.ear[(size_t) m].load (std::memory_order_relaxed);
                f.earG[(size_t) m].advance (on && twin ? (own >= 0.0f ? own : f.mon[(size_t) m].load (std::memory_order_relaxed)) : 0.0f, fastStep, n, start, step);
                addGliding (outs[(size_t) (firstEarsOutput + m)].bus[0].data(), wet, start, step, n);
                addGliding (outs[(size_t) (firstEarsOutput + m)].bus[1].data(), wet, start, step, n);
                addSide (outs[(size_t) (firstEarsOutput + m)], start, step);
                sounding = sounding || f.earG[(size_t) m].now != 0.0f;
            }
        }

        for (int m = 0; m < firstSpareFill; ++m)
        {
            auto& out = outs[(size_t) (firstFillOutput + m)];
            const bool own = ! out.follow.load (std::memory_order_relaxed);
            f.fillG[(size_t) m].advance (on && own ? f.fill[(size_t) m].load (std::memory_order_relaxed) : 0.0f, fastStep, n, start, step);
            addGliding (out.bus[0].data(), wet, start, step, n);
            addGliding (out.bus[1].data(), wet, start, step, n);
            sounding = sounding || f.fillG[(size_t) m].now != 0.0f;
        }

        f.live = on || sounding;
    }

    // ---- the feedback guard: the main mix far over full level for a quarter of a second ----
    guardWindowPeak = juce::jmax (guardWindowPeak, peakOf (outs[0].bus[0].data(), n), peakOf (outs[0].bus[1].data(), n));
    guardWindowLeft -= n;

    if (guardWindowLeft <= 0)
    {
        guardHotWindows = guardWindowPeak >= 4.0f ? guardHotWindows + 1 : 0;
        guardWindowPeak = 0.0f;
        guardWindowLeft = (int) (0.010 * rate);

        if (guardHotWindows >= 25)
        {
            guard.store (true);
            guardHotWindows = 0;
        }
    }

    // ---- the outputs: compressor, bus compressor, EQ, tape, limiter, delay, level (outputRunOrder) ----
    const float masterTarget = masterNow;
    const float masterStart = master;
    master = masterTarget > master ? juce::jmin (masterTarget, master + masterStep * (float) n) : juce::jmax (masterTarget, master - masterStep * (float) n);
    const float masterInc = (master - masterStart) / (float) n;
    float mainStart = 0.0f, mainStep = 0.0f;

    // A monitor or fill that is muted (and has faded out) or on no return is not worked on: it sends
    // silence and costs nothing (Tom, 30 Nov 2026: crackles with two stereo in-ear monitors, one muted).
    // Its blocks are cleared when it comes back, so a speaker delay never replays what it held.
    const auto restsNow = [n] (Out& out) noexcept
    {
        const bool rest = out.firstReturn.load (std::memory_order_relaxed) < 0
                          || (out.mute.load (std::memory_order_relaxed) && out.levelG.now == 0.0f);

        if (rest)
        {
            out.idle = true;
            for (auto& side : out.buf)
                std::fill_n (side.begin(), n, 0.0f);
        }
        else if (out.idle)
        {
            out.idle = false;
            for (auto& set : out.chain)
                for (auto& side : set)
                    side.reset();
        }

        return rest;
    };

    // A fill that follows the main mix takes it between the main output's compressors and its EQ (Tom, 10 Dec 2026):
    // the act's part of the main chain is in it, the room's part (EQ, limiter, speaker delay, level) is each speaker's own.
    // A monitor that follows the main mix (Tom, 14 Dec 2026: one wedge for a duo) takes it at the same place.
    bool anyFollower = false;
    for (int o = 1; o < firstEarsOutput; ++o)
        anyFollower = anyFollower || (outs[(size_t) o].follow.load (std::memory_order_relaxed) && outs[(size_t) o].firstReturn.load (std::memory_order_relaxed) >= 0);

    const int tapPlace = outputRunPlace (outEq);

    for (int o = 0; o < numMixOutputs; ++o)
    {
        const BlockLaps::Scope lap { laps, BlockLaps::mixRest, BlockLaps::mixOutput + o };     // where the block's time went (effects/BlockLaps.h)
        auto& out = outs[(size_t) o];

        // A fill that follows the main mix is worked on last (below).
        if (isFillOutput (o) && out.follow.load (std::memory_order_relaxed))
            continue;

        if (o != 0 && restsNow (out))
            continue;

        const bool mono = out.mono.load (std::memory_order_relaxed);
        float* left = out.bus[0].data();
        float* right = out.bus[1].data();

        // A monitor that follows the main mix (Tom, 14 Dec 2026: one wedge for a duo, "the same balance as front of house, with
        // its own EQ"): the main mix as it stands between the main output's compressors and its EQ, worked out just above (the
        // main output is always worked on first). Its own sends are not used. Never the tuner's whole-mix silence, the break
        // music, the main output's EQ, limiter, delay or level, or the FOH fader: those are the room's, and a monitor is the stage's.
        if (isMonitorOutput (o) && out.follow.load (std::memory_order_relaxed))
        {
            const bool mainMono = outs[0].mono.load (std::memory_order_relaxed);
            juce::FloatVectorOperations::copy (left, fohTap[0].data(), n);
            juce::FloatVectorOperations::copy (right, fohTap[mainMono ? 0 : 1].data(), n);
        }

        if (mono)
            for (int i = 0; i < n; ++i)
                left[i] = 0.5f * (left[i] + right[i]);

        const int sides = mono ? 1 : 2;
        float* const bus[2] { left, right };
        const int looking = lookCode.load (std::memory_order_relaxed);

        if (looking == (o | lookOutputBit | lookBeforeBit))
            lookTap.write (left, mono ? nullptr : right, n);

        if (o == 0)
        {
            // A venue load builds its chain on the set not in use; fade across over a second.
            const float target = (float) mainSet.load (std::memory_order_relaxed);

            for (int set = 0; set < 2; ++set)
                for (int s = 0; s < 2; ++s)
                    out.chain[(size_t) set][(size_t) s].setTap (tapPlace, anyFollower ? (set == 0 ? fohTap : fohTapOther)[(size_t) s].data() : nullptr);

            if (mainMix == target)
            {
                for (int s = 0; s < sides; ++s)
                    out.chain[(size_t) target][(size_t) s].process (bus[s], n);

                if (anyFollower && target != 0.0f)
                    for (int s = 0; s < sides; ++s)
                        juce::FloatVectorOperations::copy (fohTap[(size_t) s].data(), fohTapOther[(size_t) s].data(), n);
            }
            else
            {
                const float from = mainMix;
                mainMix = target > mainMix ? juce::jmin (target, mainMix + slowStep * (float) n) : juce::jmax (target, mainMix - slowStep * (float) n);
                const float inc = (mainMix - from) / (float) n;

                for (int s = 0; s < sides; ++s)
                {
                    float* other = out.other[(size_t) s].data();
                    juce::FloatVectorOperations::copy (other, bus[s], n);
                    out.chain[0][(size_t) s].process (bus[s], n);
                    out.chain[1][(size_t) s].process (other, n);

                    for (int i = 0; i < n; ++i)
                        bus[s][i] += (other[i] - bus[s][i]) * (from + inc * (float) i);

                    if (anyFollower)
                        for (int i = 0; i < n; ++i)
                            fohTap[(size_t) s][(size_t) i] += (fohTapOther[(size_t) s][(size_t) i] - fohTap[(size_t) s][(size_t) i]) * (from + inc * (float) i);
                }
            }
        }
        else
        {
            for (int s = 0; s < sides; ++s)
                out.chain[0][(size_t) s].process (bus[s], n);
        }

        const bool slow = o == 0 && slowLevel.load (std::memory_order_relaxed);
        const float levelTarget = out.mute.load (std::memory_order_relaxed) ? 0.0f : out.level.load (std::memory_order_relaxed);
        float start, step;
        out.levelG.advance (levelTarget, slow ? slowStep : fastStep, n, start, step);

        if (slow && out.levelG.now == levelTarget)
            slowLevel.store (false, std::memory_order_relaxed);

        if (o == 0)
        {
            mainStart = start;
            mainStep = step;
        }

        for (int s = 0; s < 2; ++s)
        {
            const float* from = bus[mono ? 0 : s];
            float* to = out.buf[(size_t) s].data();

            for (int i = 0; i < n; ++i)
                to[i] = from[i] * (start + step * (float) i) * (masterStart + masterInc * (float) i);

            raise (out.peak[(size_t) s], peakOf (to, n));
        }

        if (looking == (o | lookOutputBit))
            lookTap.write (out.buf[0].data(), out.buf[1].data(), n);
    }

    if (rec.wants (recSlotMain))
        rec.write (recSlotMain, outs[0].buf[0].data(), outs[0].buf[1].data(), n);

    // Layer stems (src/LayerStems.h): what the looper played into each layer output in this block, or silence, so
    // every file stays as long as the others.
    if (layerTaps.load (std::memory_order_relaxed))
        for (int i = 0; i < numLayerOuts; ++i)
            if (rec.wants (recSlotLayer + i))
            {
                const auto* played = layerCore.played (i);
                rec.write (recSlotLayer + i, played != nullptr ? played : silence.data(), nullptr, n);
            }

    // ---- the recording mix: its own EQ, bus compressor and limiter, its own level, always stereo ----
    if (recMixing)
    {
        float start, step;
        recOut.levelG.advance (recOut.level.load (std::memory_order_relaxed), fastStep, n, start, step);

        // Just before the mastering chain: kept as a file of its own, and, while the master player has a recording open,
        // replaced by that recording (the live mix is then in no part of the recording mix).
        if (rec.wants (recSlotPreMaster))
            rec.write (recSlotPreMaster, recOut.bus[0].data(), recOut.bus[1].data(), n);

        if (playerOpen)
            player->replace (recOut.bus[0].data(), recOut.bus[1].data(), n);

        recOut.chain.process (recOut.bus[0].data(), recOut.bus[1].data(), n);     // both sides at once, linked (MasterChain.h)

        for (int s = 0; s < 2; ++s)
        {
            float* bus = recOut.bus[(size_t) s].data();

            for (int i = 0; i < n; ++i)
                bus[i] *= (start + step * (float) i) * (masterStart + masterInc * (float) i);

            raise (recOut.peak[(size_t) s], peakOf (bus, n));
        }

        recOut.loudness.add (recOut.bus[0].data(), recOut.bus[1].data(), n);        // only reads the sound

        // The VU (only reads the sound): the size of each side averaged so a step reaches 99 % in about 300 ms, as a VU's
        // needle does, times 1.11 so a steady sine reads its RMS level. The page's needle swings on its own springs.
        for (int s = 0; s < 2; ++s)
        {
            const float* bus = recOut.bus[(size_t) s].data();
            float v = recOut.vuNow[(size_t) s], sum = 0.0f;
            for (int i = 0; i < n; ++i)
                sum += std::abs (bus[i]);
            const float c = 1.0f - std::exp (-(float) n / (0.065f * (float) rate));
            v += (sum / (float) std::max (1, n) * 1.1107f - v) * c;
            recOut.vuNow[(size_t) s] = v;
            recOut.vu[(size_t) s].store (v > 1.0e-6f ? 20.0f * std::log10 (v) : -120.0f, std::memory_order_relaxed);
        }

        if (rec.wants (recSlotMix))
            rec.write (recSlotMix, recOut.bus[0].data(), recOut.bus[1].data(), n);

        if (playerOpen)
            player->take (recOut.bus[0].data(), recOut.bus[1].data(), n);

        // The phone feed: the finished recording mix at the phone's own level (the recording itself is untouched).
        if (phoneNow)
        {
            float pStart, pStep;
            phoneG.advance (phoneGain.load (std::memory_order_relaxed), fastStep, n, pStart, pStep);

            for (int s = 0; s < 2; ++s)
            {
                const float* from = recOut.bus[(size_t) s].data();
                float* to = phoneBuf[(size_t) s].data();
                for (int i = 0; i < n; ++i)
                    to[i] = from[i] * (pStart + pStep * (float) i);
                raise (phonePeak[(size_t) s], peakOf (to, n));
            }

            phoneMade = true;
        }
        else
        {
            phoneG = {};        // the next time it comes on, it fades in from silence
        }

        // Studio: the finished recording mix for returns 1 and 2, at the Studio level, crossed over in 20 ms.
        if (studioNow)
        {
            float sStart, sStep;
            studioG.advance (studioOn.load (std::memory_order_relaxed) ? 1.0f : 0.0f, (float) (1.0 / (0.02 * rate)), n, sStart, sStep);
            const float level = studioGain.load (std::memory_order_relaxed);

            for (int i = 0; i < n; ++i)
            {
                const float w = sStart + sStep * (float) i;
                studioFade[(size_t) i] = w;
                studioBuf[0][(size_t) i] = recOut.bus[0][(size_t) i] * w * level;
                studioBuf[1][(size_t) i] = recOut.bus[1][(size_t) i] * w * level;
            }

            studioMade = true;
        }

        // Hear: the main output plays the finished recording mix in place of the main mix, at the main's level (Mixer.h).
        if (hearing)
        {
            float hStart, hStep;
            hearG.advance (hearRec.load (std::memory_order_relaxed) ? 1.0f : 0.0f, (float) (1.0 / (0.02 * rate)), n, hStart, hStep);
            auto& out = outs[0];
            const bool mono = out.mono.load (std::memory_order_relaxed);
            const float* recL = recOut.bus[0].data();
            const float* recR = recOut.bus[1].data();

            for (int i = 0; i < n; ++i)
            {
                const float g = hStart + hStep * (float) i, level = mainStart + mainStep * (float) i;     // the master fade is in the recording mix already
                const float l = mono ? 0.5f * (recL[i] + recR[i]) : recL[i], r = mono ? l : recR[i];
                out.buf[0][(size_t) i] += (l * level - out.buf[0][(size_t) i]) * g;
                out.buf[1][(size_t) i] += (r * level - out.buf[1][(size_t) i]) * g;
            }

            for (int s = 0; s < 2; ++s)
                out.peak[(size_t) s].store (peakOf (out.buf[(size_t) s].data(), n), std::memory_order_relaxed);
        }
    }
    else
    {
        hearG = {};
        studioG = {};
    }

    // ---- the tuner: the live mix to the audience goes silent (after the recording, before the
    // break music, which plays on). The front of house is the main mix and both fills, never a monitor or the in-ears. ----
    const bool gating = tuningNow || tuneGain < 1.0f;
    const auto isFollower = [this] (int m) noexcept { return outs[(size_t) (firstFillOutput + m)].follow.load (std::memory_order_relaxed); };

    if (gating)
    {
        const float target = tuningNow ? 0.0f : 1.0f;
        const float step = (float) (1.0 / (0.02 * rate));       // 20 ms from one to the other
        auto& out = outs[0];
        float g = tuneGain;

        // A fill on its own sends is part of the front of house too, so it goes silent with the main.
        // (A fill that follows the main mix takes the same silence where it takes the mix, below.)
        std::array<Out*, 1 + numMixFills> front { &out };
        int fronts = 1;
        for (int m = 0; m < firstSpareFill; ++m)       // (never the in-ears: they stay live)
            if (! isFollower (m))
                front[(size_t) fronts++] = &outs[(size_t) (firstFillOutput + m)];

        for (int i = 0; i < n; ++i)
        {
            g = target > g ? juce::jmin (target, g + step) : juce::jmax (target, g - step);
            const float both = g;
            gate[(size_t) i] = both;

            for (int k = 0; k < fronts; ++k)
            {
                front[(size_t) k]->buf[0][(size_t) i] *= both;
                front[(size_t) k]->buf[1][(size_t) i] *= both;
            }
        }

        tuneGain = g;

        for (int k = 0; k < fronts; ++k)
            for (int s = 0; s < 2; ++s)
                front[(size_t) k]->peak[(size_t) s].store (peakOf (front[(size_t) k]->buf[(size_t) s].data(), n), std::memory_order_relaxed);
    }

    // ---- the break music: the main output (and, below, each fill that follows the main mix), and only after the main mix was recorded.
    // Since 10 Dec 2026 (Tom: "the venue EQ would also be correcting the break music") it first goes through its own copy of the
    // main output's EQ, notches, limiter and line delay, set as the main's are, so the room's correction is on it as on the live
    // mix. Never the main's compressors or tape, and still joined after the main mix's own chain, so the tuner's silence, the
    // recording and the feedback guard are as they were. ----
    if (breakL != nullptr && breakR != nullptr)
    {
        auto& out = outs[0];
        const bool mono = out.mono.load (std::memory_order_relaxed);
        float* const music[2] { musicBuf[0].data(), musicBuf[1].data() };

        if (! musicRan)         // after a gap the filters and the delay line start empty: no old sound comes out
            for (auto& side : musicChain)
                side.reset();

        musicRan = true;

        if (mono)
            for (int i = 0; i < n; ++i)
                music[0][i] = 0.5f * (breakL[i] + breakR[i]);
        else
        {
            juce::FloatVectorOperations::copy (music[0], breakL, n);
            juce::FloatVectorOperations::copy (music[1], breakR, n);
        }

        for (int s = 0; s < (mono ? 1 : 2); ++s)
            musicChain[(size_t) s].process (music[s], n);

        for (int s = 0; s < 2; ++s)
        {
            float* to = out.buf[(size_t) s].data();
            const float* from = music[mono ? 0 : s];

            for (int i = 0; i < n; ++i)
                to[i] += from[i] * (mainStart + mainStep * (float) i) * (masterStart + masterInc * (float) i);

            raise (out.peak[(size_t) s], peakOf (to, n));
        }
    }
    else
        musicRan = false;

    // ---- the FOH fader: the main mix and the fills on their own sends here, the following fills below ----
    float fohStart, fohStep;
    // Its mute is the fader at nothing (Tom, 10 Dec 2026: the room goes fully quiet, break music and Bluetooth too).
    fohG.advance (fohMute.load (std::memory_order_relaxed) ? 0.0f : foh.load (std::memory_order_relaxed), fastStep * 0.5f, n, fohStart, fohStep);
    const bool fohMoves = fohStart != 1.0f || fohStep != 0.0f;      // at 0 dB and at rest it touches no sample

    if (fohMoves)
        for (int o = 0; o < firstEarsOutput; o = o == 0 ? firstFillOutput : o + 1)
        {
            auto& out = outs[(size_t) o];

            if (o != 0 && (out.follow.load (std::memory_order_relaxed) || out.idle))
                continue;

            for (int s = 0; s < 2; ++s)
            {
                float* to = out.buf[(size_t) s].data();

                for (int i = 0; i < n; ++i)
                    to[i] *= fohStart + fohStep * (float) i;

                out.peak[(size_t) s].store (peakOf (to, n), std::memory_order_relaxed);
            }
        }

    // ---- the fills that follow the main mix: the mix as it stands between the main output's compressors and its
    // EQ (the tuner's silence in it), with the break music, then the fill's own EQ, limiter,
    // delay and level, then the FOH fader. Nothing of the main output's EQ, limiter, delay, level or mute is in it. ----
    for (int o = firstFillOutput; o < numMixOutputs; ++o)
    {
        const BlockLaps::Scope lap { laps, BlockLaps::mixRest, BlockLaps::mixOutput + o };     // where the block's time went (effects/BlockLaps.h)
        auto& out = outs[(size_t) o];

        if (! out.follow.load (std::memory_order_relaxed) || restsNow (out))
            continue;

        const bool mono = out.mono.load (std::memory_order_relaxed);
        const bool mainMono = outs[0].mono.load (std::memory_order_relaxed);
        const float* tapL = fohTap[0].data();
        const float* tapR = fohTap[mainMono ? 0 : 1].data();
        float* left = out.bus[0].data();
        float* right = out.bus[1].data();
        const bool music = breakL != nullptr && breakR != nullptr;

        for (int i = 0; i < n; ++i)
        {
            const float live = gating ? gate[(size_t) i] : 1.0f;
            float l = tapL[i] * live, r = tapR[i] * live;

            if (music)
            {
                l += breakL[i];
                r += breakR[i];
            }

            const float m = masterStart + masterInc * (float) i;

            if (mono)
                left[i] = 0.5f * (l + r) * m;
            else
            {
                left[i] = l * m;
                right[i] = r * m;
            }
        }

        const int sides = mono ? 1 : 2;
        float* const bus[2] { left, right };
        const int looking = lookCode.load (std::memory_order_relaxed);

        if (looking == (o | lookOutputBit | lookBeforeBit))
            lookTap.write (left, mono ? nullptr : right, n);

        for (int s = 0; s < sides; ++s)
            out.chain[0][(size_t) s].process (bus[s], n);

        float start, step;
        out.levelG.advance (out.mute.load (std::memory_order_relaxed) ? 0.0f : out.level.load (std::memory_order_relaxed), fastStep, n, start, step);

        for (int s = 0; s < 2; ++s)
        {
            const float* from = bus[mono ? 0 : s];
            float* to = out.buf[(size_t) s].data();

            for (int i = 0; i < n; ++i)
                to[i] = from[i] * (start + step * (float) i) * (fohStart + fohStep * (float) i);

            raise (out.peak[(size_t) s], peakOf (to, n));
        }

        if (looking == (o | lookOutputBit))
            lookTap.write (out.buf[0].data(), out.buf[1].data(), n);
    }

    breakL = breakR = nullptr;

    rec.endBlock (n);

    // ---- how much of the block that took ----
    const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - started) / ((double) n / rate);
    loadAverage.store ((float) (loadAverage.load (std::memory_order_relaxed) * 0.999 + used * 0.001), std::memory_order_relaxed);
    loadPeakHold = juce::jmax (loadPeakHold, (float) used);
    loadHoldLeft -= n;

    if (loadHoldLeft <= 0)
    {
        loadBusiest.store (loadPeakHold, std::memory_order_relaxed);
        loadPeakHold = 0.0f;
        loadHoldLeft = (int) (10.0 * rate);
    }
}

void Mixer::recordWithoutMixing (const float* const* raw, const float* const* feed, int numIns, int n) noexcept
{
    if (! rec.isRecording() || n <= 0 || n > capacity)
        return;

    for (int c = 0; c < numMixChannels; ++c)
    {
        if (! rec.wants (c))
            continue;

        auto& ch = chans[(size_t) c];
        const int socket = ch.socket.load (std::memory_order_relaxed);
        const bool plugged = ch.on.load (std::memory_order_relaxed) && socket >= 0 && socket < numIns;
        const auto* from = (RecordPoint) ch.record.load (std::memory_order_relaxed) == RecordPoint::raw ? raw : feed;
        rec.write (c, plugged && from[socket] != nullptr ? from[socket] : silence.data(), nullptr, n);
    }

    for (int c = 0; c < numMixChannels; ++c)
        if (rec.wants (recSlotRaw + c))
        {
            auto& ch = chans[(size_t) c];
            const int socket = ch.socket.load (std::memory_order_relaxed);
            rec.write (recSlotRaw + c, ch.on.load (std::memory_order_relaxed) && socket >= 0 && socket < numIns && raw[socket] != nullptr ? raw[socket] : silence.data(), nullptr, n);
        }

    for (int slot = numMixChannels; slot < recSlotRaw; ++slot)
        if (rec.wants (slot))
            rec.write (slot, silence.data(), silence.data(), n);

    rec.endBlock (n);
}

} // namespace gigrig
