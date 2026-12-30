#include "SongBook.h"
#include "effects/Registry.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <map>

// A RANDOM SET LIST (17 Dec 2026, the second round of the gig-critical review; docs/handover.md, "1c").
//
// The song checks each write one song by hand. This one writes a folder of presets and songs at random (chains built
// from one, two or three stacked presets, the song's own changes on top, switch rows, drive lists, sends, mixer
// effects, channel names, the looper off, with and without Default sounds), then plays a set from it in any order:
// songs from the list, program changes, the same program again, knobs turned, "Keep these sounds", the folder read
// again. After every step it holds the song book to what Tom relies on:
//
//   - WHAT A SONG LOADS NEVER DEPENDS ON THE SONG BEFORE IT. The chains a song (or the default) names, its switch
//     rows, its drive and amp lists and what it asks of the mixer are exactly what a rig just switched on gets when
//     it loads that song first.
//   - "Keep these sounds" changes nothing that is heard at that moment, and the song then loads as it was kept.
//   - the sound is always a number.
//
// GIGRIG_SETLIST_ROUNDS=<n> runs more rounds, GIGRIG_SETLIST_ROUND=<n> one round with a line for every step.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr int block = 64, numChains = EffectsRack::numChains;
    constexpr double rate = 48000.0, twoPi = 6.283185307179586;

    struct Dice
    {
        juce::Random r;
        explicit Dice (int seed) : r (seed) {}
        int upTo (int n)                    { return n <= 1 ? 0 : r.nextInt (n); }
        bool chance (double p)              { return r.nextDouble() < p; }
        float between (float lo, float hi)
        {
            const double v = lo + r.nextDouble() * (double) (hi - lo);
            const double a = std::abs (v), grain = a >= 1000.0 ? 1.0 : a >= 100.0 ? 10.0 : 100.0;
            return juce::jlimit (lo, hi, (float) (std::round (v * grain) / grain));
        }
    };

    struct Facts { std::vector<fx::ParamInfo> params; bool usesFiles = false; };

    const Facts& factsOf (const std::string& type)
    {
        static std::map<std::string, Facts> known;
        auto it = known.find (type);
        if (it == known.end())
        {
            Facts f;
            if (auto e = fx::makeEffect (type))
            {
                f.params = e->params();
                f.usesFiles = ! e->textKeys().empty();
            }
            it = known.emplace (type, std::move (f)).first;
        }
        return it->second;
    }

    float someValue (Dice& d, const fx::ParamInfo& p)
    {
        return p.kind == fx::ParamInfo::Kind::continuous ? d.between (p.min, p.max) : (float) (int) (p.min + (float) d.upTo ((int) (p.max - p.min) + 1));
    }

    /** The effects a random preset may hold: every one on the Effects tab that needs no file of Tom's. */
    const std::vector<std::string>& effectsToUse()
    {
        static std::vector<std::string> list;
        if (list.empty())
            for (const auto& t : fx::effectTypes())
                if (! factsOf (t.id).usesFiles)
                    list.push_back (t.id);
        return list;
    }

    fx::ChainModel somePreset (Dice& d)
    {
        fx::ChainModel m;
        for (int n = 1 + d.upTo (3); n > 0; --n)
        {
            fx::SlotModel slot { effectsToUse()[(size_t) d.upTo ((int) effectsToUse().size())], d.chance (0.8), {}, {} };
            for (const auto& p : factsOf (slot.type).params)
                if (d.chance (0.5))
                    slot.setParam (p.id, someValue (d, p));
            m.slots.push_back (slot);
        }
        return m;
    }

    /** A chain as it sounds, whatever way its settings are written down: every setting's value, a missing one at its start. */
    juce::String soundOf (const fx::ChainModel& m)
    {
        juce::String t;
        for (const auto& slot : m.slots)
        {
            t << slot.type << (slot.on ? " on" : " off");
            for (const auto& p : factsOf (slot.type).params)
                if (! (slot.type == "volume" && p.id == "pedal"))       // where the pedal stands is the pedal's, never a song's
                    t << " " << p.id << "=" << juce::String (slot.param (p.id, p.def), 3);
            t << "\n";
        }
        return t;
    }

    juce::String firstDifference (const juce::String& a, const juce::String& b)
    {
        const auto x = juce::StringArray::fromLines (a), y = juce::StringArray::fromLines (b);
        for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
            if (x[i] != y[i])
                return "'" + x[i].substring (0, 160) + "' against '" + y[i].substring (0, 160) + "'";
        return "nothing";
    }

    struct Rig
    {
        std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
        std::unique_ptr<SongBook> book;
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        juce::int64 t = 0;
        bool numbers = true;

        Rig (const juce::File& songDir, const juce::File& presetDir)
        {
            engine->openSimulated (rate, block, 16, 16);
            ins.assign (16, std::vector<float> (block, 0.0f));
            outs.assign (16, std::vector<float> (block, 0.0f));
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());

            auto& rack = engine->effects();
            rack.setEnabled (true);
            for (int c = 0; c < numChains; ++c)
            {
                auto r = rack.routing (c);
                r.on = true;
                r.source = c;
                r.out = { 2 + c, false };
                rack.setRouting (c, r);
            }
            rack.moveExpressionPedal (60.0f);       // the pedal has a place, so no song's saved place counts
            engine->mixer().setOn (true);
            book = std::make_unique<SongBook> (*engine, songDir, presetDir);
            rack.onStepDrive = [this] (int c, int step) { book->stepDrive (c, step); };
        }

        void run (double seconds)
        {
            static const double hz[4] { 196.0, 261.6, 329.6, 440.0 };
            for (int b = (int) std::ceil (seconds * rate / block); b > 0; --b)
            {
                for (int s = 0; s < 4; ++s)
                    for (int i = 0; i < block; ++i)
                        ins[(size_t) s][(size_t) i] = (float) (0.1 * std::sin (twoPi * hz[s] * (double) (t + i) / rate));

                t += block;
                engine->processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);

                for (const auto& o : outs)
                    for (const auto v : o)
                        numbers = numbers && std::isfinite (v);

                if (b % 16 == 0)
                {
                    engine->effects().tick();
                    engine->mixer().tick();
                }
            }
        }

        /** What the loaded song has set, as text: only what a song (or the default) decides. */
        juce::String loaded (const std::array<bool, numChains>& named, bool switchesSaid) const
        {
            auto& rack = engine->effects();
            juce::String said;

            for (int c = 0; c < numChains; ++c)
            {
                if (named[(size_t) c])
                    said << "chain " << (c + 1) << " from " << rack.recipe (c).joinIntoString (" + ") << "\n" << soundOf (rack.chain (c).model())
                      << "chain " << (c + 1) << " as loaded\n" << soundOf (rack.baseline (c));

                said << "chain " << (c + 1) << " amps " << rack.ampCycle (c).joinIntoString (" / ") << "\n";
                said << "chain " << (c + 1) << " drives " << rack.driveCycle (c).joinIntoString (" / ") << "\n";
            }

            if (switchesSaid)
                for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
                {
                    const auto a = rack.pedalAssign (i);
                    said << "switch row " << i << ": " << a.sw << " chain " << (a.sw >= 0 ? a.chain : 0) << " does " << (a.sw >= 0 ? a.action : 0) << "\n";
                }

            for (const auto& s : engine->mixer().songSends())
                said << "send " << s.channel << " " << s.fx << " " << juce::String (s.db, 2) << "\n";
            for (const auto& s : engine->mixer().songFx())
                said << "mixer effect " << s.fx << "\n" << soundOf (s.effect);
            for (const auto& s : engine->mixer().songNames())
                said << "channel name " << s.channel << " " << s.name << "\n";

            said << "looper " << (book->looperIsOff() ? "off" : "on") << " layout " << juce::String (engine->looper().song().title()) << "\n";
            return said;
        }
    };
}

void runSongRandomSelfTest (const Check& check)
{
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test set list");
    temp.deleteRecursively();

    const auto env = [] (const char* name, int fallback)
    {
        const auto v = juce::SystemStats::getEnvironmentVariable (name, {});
        return v.isNotEmpty() ? v.getIntValue() : fallback;
    };
    const int rounds = env ("GIGRIG_SETLIST_ROUNDS", 6), onlyRound = env ("GIGRIG_SETLIST_ROUND", -1);

    juce::StringArray orderFaults, keepFaults, fileFaults;
    bool numbers = true;
    int steps = 0;

    const auto fault = [] (juce::StringArray& list, int round, int step, const juce::String& what)
    {
        if (list.size() < 3)
            list.add ("round " + juce::String (round) + " step " + juce::String (step) + ": " + what);
        else if (list.size() == 3)
            list.add ("and more");
    };

    for (int round = 0; round < rounds; ++round)
    {
        if (onlyRound >= 0 && round != onlyRound)
            continue;

        const bool talk = onlyRound >= 0;
        Dice d (7000 + round);
        const auto root = temp.getChildFile ("round " + juce::String (round));
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        // The presets.
        juce::StringArray presetNames;
        std::map<juce::String, fx::ChainModel> presets;
        for (int i = 0; i < 10; ++i)
        {
            const auto name = "Preset " + juce::String::charToString ((juce::juce_wchar) ('A' + i));
            presetNames.add (name);
            presets[name] = somePreset (d);
            presetDir.getChildFile (name + ".txt").replaceWithText (juce::String (presets[name].toText()));
        }

        const auto stacked = [&presets] (const juce::StringArray& names)
        {
            fx::ChainModel built;
            for (int i = 0; i < names.size(); ++i)
            {
                if (i == 0)     built = presets[names[i]];
                else            built.addFrom (presets[names[i]], fx::Chain::maxSlots);
            }
            return built;
        };

        const auto mixerNow = defaultMixerSetup();

        // One song's sounds (or the default's) at random.
        const auto someSounds = [&] (bool isDefault)
        {
            SongSounds s;
            std::array<fx::ChainModel, numChains> models;

            for (int c = 0; c < numChains; ++c)
            {
                if (! d.chance (isDefault ? 0.6 : 0.5))
                    continue;

                juce::StringArray names;
                for (int n = 1 + d.upTo (3); n > 0; --n)
                    names.add (presetNames[d.upTo (presetNames.size())]);

                const auto words = "chain " + juce::String (c + 1);
                s.chains.push_back ({ words, names });
                models[(size_t) c] = stacked (names);

                // The song's own changes on top.
                for (int n = d.upTo (4); n > 0 && ! models[(size_t) c].slots.empty(); --n)
                {
                    const int k = d.upTo ((int) models[(size_t) c].slots.size());
                    const auto& slot = models[(size_t) c].slots[(size_t) k];
                    const auto& params = factsOf (slot.type).params;

                    if (params.empty() || d.chance (0.3))
                        s.settings.push_back ({ words, slotWords (models[(size_t) c], k), "on", d.chance (0.5) ? "1" : "0" });
                    else if (const auto& p = params[(size_t) d.upTo ((int) params.size())]; ! (slot.type == "volume" && p.id == "pedal"))
                        s.settings.push_back ({ words, slotWords (models[(size_t) c], k), juce::String (p.id), juce::String (someValue (d, p), 2) });
                }

                if (d.chance (0.3))
                {
                    juce::StringArray list;
                    for (int n = 1 + d.upTo (3); n > 0; --n)
                        list.add (presetNames[d.upTo (presetNames.size())]);
                    s.drives.push_back ({ words, list });
                }

                if (d.chance (0.2))
                    s.amps.push_back ({ words, { "Amp one", "Amp two" } });
            }

            if (d.chance (isDefault ? 0.7 : 0.5))
            {
                s.hasSwitches = true;
                std::array<bool, 17> used {};
                for (int n = d.upTo (6); n > 0; --n)
                {
                    const int sw = d.upTo (17), c = d.upTo (numChains);
                    static const int actions[] { 0, 1, 2, 5, 7, 9, 10, 11, 12, EffectsRack::actionNextDrive, EffectsRack::actionPreviousDrive, EffectsRack::actionPedalToe, EffectsRack::actionAmpVibrato };
                    const int action = actions[d.upTo ((int) std::size (actions))];
                    const auto words = switchActionWords (action, models[(size_t) c]);
                    if (used[(size_t) sw] || words.isEmpty() || (EffectsRack::isSlotAction (action) && models[(size_t) c].slots.empty()))
                        continue;
                    used[(size_t) sw] = true;
                    s.switches.push_back ({ sw, action == 2 || action == 4 || action == EffectsRack::actionPedalToe ? juce::String() : "chain " + juce::String (c + 1), words });
                }
            }

            for (int n = d.upTo (3); n > 0; --n)
                s.sends.push_back ({ "channel " + juce::String (1 + d.upTo (7)), "fx " + juce::String (1 + d.upTo (numMixFx)), d.chance (0.2) ? mixOffDb : d.between (-30.0f, 0.0f) });

            if (d.chance (0.3))
            {
                SongSounds::MixerEffect e;
                e.effect = "fx " + juce::String (1 + d.upTo (numMixFx));
                e.type = juce::String (mixerFxChoices()[(size_t) d.upTo ((int) mixerFxChoices().size())]);
                for (const auto& p : factsOf (e.type.toStdString()).params)
                    if (d.chance (0.4))
                        e.values.push_back ({ juce::String (p.id), someValue (d, p) });
                s.mixerEffects.push_back (e);
            }

            if (! isDefault)
            {
                if (d.chance (0.2))
                    s.channelNames.push_back ({ d.upTo (7), "Guest " + juce::String (d.upTo (9)) });
                s.looperOff = d.chance (0.15);
            }

            return s;
        };

        const bool withDefault = round % 3 != 2;
        SongSounds defaultSounds;
        if (withDefault)
        {
            defaultSounds = someSounds (true);
            songDir.getChildFile (juce::String (SongBook::defaultFileName) + ".txt").replaceWithText (defaultSounds.toText (SongBook::defaultFileName));
        }

        juce::StringArray songNames;
        for (int i = 0; i < 8; ++i)
        {
            const auto name = "Random song " + juce::String (i + 1);
            auto s = someSounds (false);
            s.program = 100 + i;
            songNames.add (name);
            songDir.getChildFile (name + ".txt").replaceWithText (s.toText (name));
        }

        Rig rig (songDir, presetDir);
        auto& book = *rig.book;

        // What the song at hand (or the default behind it) decides.
        const auto decided = [&] (std::array<bool, numChains>& named, bool& switchesSaid)
        {
            const auto& own = book.currentEntry().sounds;
            named = {};
            for (const SongSounds* src : { &own, book.hasDefault() ? (const SongSounds*) &defaultSounds : nullptr })
                if (src != nullptr)
                    for (const auto& line : src->chains)
                        if (const int c = chainFromWords (line.chain, {}); c >= 0)
                            named[(size_t) c] = true;
            switchesSaid = own.hasSwitches || (book.hasDefault() && defaultSounds.hasSwitches);
        };

        const auto againstAFreshRig = [&] (int step, const juce::String& did)
        {
            std::array<bool, numChains> named {};
            bool switchesSaid = false;
            decided (named, switchesSaid);

            Rig fresh (songDir, presetDir);
            fresh.book->load (fresh.book->entryNamed (book.currentEntry().name), "the check");
            const auto here = rig.loaded (named, switchesSaid), there = fresh.loaded (named, switchesSaid);

            if (talk)
                std::cerr << "   " << juce::StringArray::fromLines (here).size() << " lines decided by the song; problems: " << book.lastProblems().joinIntoString (" | ").substring (0, 300) << std::endl;

            if (here != there)
                fault (orderFaults, round, step, "after '" + did + "', \"" + book.currentEntry().name + "\" holds " + firstDifference (here, there) + " on a rig that loads it first");
        };

        if (book.entryNamed (songNames[0]) < 0)
            fault (fileFaults, round, 0, "a song written to the folder is not in the list");

        const int numSteps = 30;

        for (int step = 0; step < numSteps; ++step, ++steps)
        {
            const int what = d.upTo (10);
            juce::String did;
            bool wasLoad = false;

            if (what < 4)
            {
                // A song from the list: mostly one of the random ones, now and then one of the built-in layouts.
                const int index = d.chance (0.8) ? book.entryNamed (songNames[d.upTo (songNames.size())]) : d.upTo (book.numEntries());
                book.load (index, "the check");
                did = "load " + book.currentEntry().name;
                wasLoad = true;
            }
            else if (what == 4)
            {
                const int program = d.chance (0.8) ? 100 + d.upTo (8) : 1 + d.upTo (99);
                book.programChange (program, "the check");
                did = "program " + juce::String (program);
                wasLoad = true;
            }
            else if (what == 5)
            {
                if (const int program = book.currentEntry().program; program > 0)
                {
                    book.programChange (program, "the check");
                    did = "the same program again";
                    wasLoad = true;
                }
            }
            else if (what < 8)
            {
                // Knobs turned and effects switched by hand.
                auto& rack = rig.engine->effects();
                const int c = d.upTo (numChains);
                auto m = rack.chain (c).model();
                if (! m.slots.empty())
                {
                    auto& slot = m.slots[(size_t) d.upTo ((int) m.slots.size())];
                    const auto& params = factsOf (slot.type).params;
                    if (params.empty() || d.chance (0.3))
                        slot.on = ! slot.on;
                    else if (const auto& p = params[(size_t) d.upTo ((int) params.size())]; ! (slot.type == "volume" && p.id == "pedal"))
                        slot.setParam (p.id, someValue (d, p));
                    if (d.chance (0.15) && m.slots.size() > 1)
                        m.slots.erase (m.slots.begin());            // an effect taken out: the chain no longer matches its presets
                    rack.chain (c).setModelGently (m);
                    did = "knobs on chain " + juce::String (c + 1);
                }
            }
            else if (what == 8)
            {
                if (book.currentEntry().hasFile)
                {
                    auto& rack = rig.engine->effects();
                    std::array<juce::String, numChains> before;
                    for (int c = 0; c < numChains; ++c)
                        before[(size_t) c] = soundOf (rack.chain (c).model());

                    book.keepForCurrent();

                    for (int c = 0; c < numChains; ++c)
                        if (const auto after = soundOf (rack.chain (c).model()); after != before[(size_t) c])
                            fault (keepFaults, round, step, "Keep changed chain " + juce::String (c + 1) + " of \"" + book.currentEntry().name + "\": "
                                                              + firstDifference (before[(size_t) c], after));
                    did = "keep the sounds";

                    // And the song then loads as it was kept, on any rig. (The default's own lines may have gone from the file.)
                    if (withDefault)
                        defaultSounds = SongSounds::fromText (songDir.getChildFile (juce::String (SongBook::defaultFileName) + ".txt").loadFileAsString());
                    wasLoad = true;
                }
            }
            else
            {
                book.rescan();
                did = "read the folder again";
            }

            if (talk)
                std::cerr << "step " << step << ": " << did << std::endl;

            if (wasLoad)
                againstAFreshRig (step, did);

            rig.run (0.05);
        }

        numbers = numbers && rig.numbers;
    }

    temp.deleteRecursively();

    const auto said = [] (const juce::StringArray& list) { return list.isEmpty() ? juce::String() : " (" + list.joinIntoString ("; ") + ")"; };

    check (fileFaults.isEmpty() && orderFaults.isEmpty(), "random set list, " + juce::String (steps) + " random steps: what a song loads never depends on the song before it (its chains, switch rows, drive and amp lists and what it asks of the mixer are what a rig just switched on gets)"
                                    + said (fileFaults) + said (orderFaults));
    check (keepFaults.isEmpty(), "random set list: 'Keep these sounds' changes no setting of any chain at that moment" + said (keepFaults));
    check (numbers, "random set list: every sample is a number through every song change");
}

} // namespace gigrig

//==============================================================================
// RANDOM STOMPS (the same day): the effects' own switch rows under feet that do anything. Switches go down and come up in
// any order and overlap, songs load while a foot is still down (so the rows change under it), and whenever every foot is
// up again nothing may be left held: no delay still catching, no harmony still singing, and the pedal a held switch
// stood in for back at the heel. Plus the plain case that started it: a chain switched off and on by its switch.
// GIGRIG_STOMPS_ROUNDS=<n>, GIGRIG_STOMPS_ROUND=<n>.

namespace gigrig
{

void runStompsSelfTest (const Check& check)
{
    // ---- a whole chain switched off and on by its switch (the BASS switch's job) ----
    for (const bool mixerOn : { false, true })
    {
        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        auto r = rack.routing (0);
        r.on = true;
        r.source = 0;
        r.out = { 2, false };
        rack.setRouting (0, r);
        fx::ChainModel m;
        m.slots.push_back ({ "digitaldelay", true, { { "follow", 0.0f }, { "time", 300.0f }, { "feedback", 50.0f }, { "mix", 50.0f }, { "mod", 0.0f } }, {} });
        rack.chain (0).setModel (m);
        int ret = returnToOutput (2, 16);

        if (mixerOn)
        {
            auto s = defaultMixerSetup();
            for (auto& ch : s.channel)  ch.on = false;
            for (auto& f : s.fx)        f.on = false;
            s.channel[0].on = true;
            s.channel[0].socket = 0;
            s.output[0].firstReturn = 0;
            engine.mixer().setAll (s);
            engine.mixer().setOn (true);
            ret = returnToOutput (0, 16);
        }

        rack.setPedalAssign (0, { 3, 0, 1 });       // switch 4: chain 1 on/off

        std::vector<std::vector<float>> ins (16, std::vector<float> (block, 0.0f)), outs (16, std::vector<float> (block, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        juce::int64 t = 0;
        bool playing = true;
        struct Heard { float step = 0.0f, peak = 0.0f; };

        const auto run = [&] (double seconds)
        {
            Heard h;
            float last = outs[(size_t) ret][(size_t) block - 1];
            for (int b = (int) (seconds * rate / block); b > 0; --b)
            {
                for (int i = 0; i < block; ++i)
                    ins[0][(size_t) i] = playing ? (float) (0.3 * std::sin (twoPi * 220.0 * (double) (t + i) / rate)) : 0.0f;
                t += block;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);
                for (const auto v : outs[(size_t) ret])
                {
                    h.step = juce::jmax (h.step, std::abs (v - last));
                    h.peak = juce::jmax (h.peak, std::abs (v));
                    last = v;
                }
                rack.tick();
                engine.mixer().tick();
            }
            return h;
        };
        const auto stomp = [&rack] { rack.takePedalNow (3, true, 0.0); rack.takePedalNow (3, false, 0.0); };

        const auto steady = run (1.0);
        stomp();
        const auto offPlaying = run (0.5);
        playing = false;
        run (1.0);
        const auto offQuiet = run (0.2);
        stomp();
        const auto onQuiet = run (0.5);           // the delay's old repeats must not come back
        playing = true;
        run (0.5);
        stomp();
        playing = false;
        run (0.5);
        playing = true;
        run (0.3);
        stomp();
        const auto onPlaying = run (0.3);
        const float most = steady.step * 1.3f;
        const auto where = juce::String (mixerOn ? "with the mixer on" : "with the mixer off");

        check (steady.peak > 0.2f && offPlaying.step <= most && onPlaying.step <= most,
               "chain on/off switch, " + where + ": switching a sounding chain off or on makes no click (biggest jump " + juce::String (offPlaying.step, 4) + " off, "
               + juce::String (onPlaying.step, 4) + " on, against " + juce::String (steady.step, 4) + " in the note itself)");
        check (onQuiet.peak <= offQuiet.peak + 1.0e-4f && offQuiet.peak <= 1.0e-4f,
               "chain on/off switch, " + where + ": a chain switched off is silent, and switched back on in silence it stays silent: its delay does not play what it held when it was switched off (peak "
               + juce::String (onQuiet.peak, 5) + ")");
    }

    // ---- random feet on the effects' switches, songs changing under them ----
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test stomps");
    temp.deleteRecursively();

    const auto env = [] (const char* name, int fallback)
    {
        const auto v = juce::SystemStats::getEnvironmentVariable (name, {});
        return v.isNotEmpty() ? v.getIntValue() : fallback;
    };
    const int rounds = env ("GIGRIG_STOMPS_ROUNDS", 8), onlyRound = env ("GIGRIG_STOMPS_ROUND", -1);

    juce::StringArray stuck;
    bool numbers = true;
    int steps = 0;

    for (int round = 0; round < rounds; ++round)
    {
        if (onlyRound >= 0 && round != onlyRound)
            continue;

        const bool talk = onlyRound >= 0;
        Dice d (9000 + round);
        const auto root = temp.getChildFile ("round " + juce::String (round));
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        // Presets with something to hold in them: every effect with a throw, a hold or a pedal to rock, and a few at random.
        juce::StringArray presetNames;
        std::map<juce::String, fx::ChainModel> presets;
        const auto addPreset = [&] (const fx::ChainModel& m)
        {
            const auto name = "Preset " + juce::String (presetNames.size() + 1);
            presetNames.add (name);
            presets[name] = m;
            presetDir.getChildFile (name + ".txt").replaceWithText (juce::String (m.toText()));
        };

        for (const auto& info : fx::effectTypes())
            for (const auto& p : factsOf (info.id).params)
                if (const auto& type = info.id; p.id == "throw" || (p.id == "hold" && type == "harmony") || (p.id == "pedal" && (type == "wah" || type == "circuitwah" || type == "whammy")))
                {
                    fx::ChainModel m;
                    m.slots.push_back ({ "boost", true, {}, {} });
                    m.slots.push_back ({ type, d.chance (0.7), {}, {} });
                    addPreset (m);
                    break;
                }

        for (int i = 0; i < 4; ++i)
        {
            auto m = somePreset (d);
            for (auto& slot : m.slots)      // what a switch holds starts at rest
                if (slot.type != "chordbass")
                    std::erase_if (slot.params, [] (const auto& x) { return x.first == "throw" || x.first == "hold"; });
            addPreset (m);
        }

        const auto someSong = [&] (bool withSwitches)
        {
            SongSounds s;
            std::array<fx::ChainModel, numChains> models;

            for (int c = 0; c < numChains; ++c)
                if (d.chance (0.7))
                {
                    juce::StringArray names;
                    for (int n = 1 + d.upTo (2); n > 0; --n)
                        names.add (presetNames[d.upTo (presetNames.size())]);
                    s.chains.push_back ({ "chain " + juce::String (c + 1), names });
                    for (int i = 0; i < names.size(); ++i)
                    {
                        if (i == 0)     models[(size_t) c] = presets[names[i]];
                        else            models[(size_t) c].addFrom (presets[names[i]], fx::Chain::maxSlots);
                    }
                }

            if (withSwitches)
            {
                s.hasSwitches = true;
                for (int n = 3 + d.upTo (8); n > 0; --n)
                {
                    static const int actions[] { 3, 5, 6, 8, EffectsRack::actionPedalToe, 3, 5, 6, 8, EffectsRack::actionPedalToe, 0, 1, 9, 10, 11 };
                    const int sw = d.upTo (8), c = d.upTo (numChains), action = actions[d.upTo ((int) std::size (actions))];
                    if (const auto words = switchActionWords (action, models[(size_t) c]); words.isNotEmpty())
                        s.switches.push_back ({ sw, action == EffectsRack::actionPedalToe ? juce::String() : "chain " + juce::String (c + 1), words });
                }
            }

            return s;
        };

        if (round % 2 == 0)
            songDir.getChildFile (juce::String (SongBook::defaultFileName) + ".txt").replaceWithText (someSong (true).toText (SongBook::defaultFileName));

        juce::StringArray songNames;
        for (int i = 0; i < 6; ++i)
        {
            songNames.add ("Stomp song " + juce::String (i + 1));
            songDir.getChildFile (songNames[i] + ".txt").replaceWithText (someSong (d.chance (0.7)).toText (songNames[i]));
        }

        Rig rig (songDir, presetDir);
        auto& rack = rig.engine->effects();
        rig.book->load (rig.book->entryNamed (songNames[0]), "the check");
        std::array<bool, 8> down {};
        bool toeWasHeld = false;
        juce::String story;

        const auto anythingHeld = [&]
        {
            juce::String what;
            for (int c = 0; c < numChains; ++c)
                for (int k = 0; k < (int) rack.chain (c).model().slots.size(); ++k)
                    if (auto* e = rack.chain (c).effect (k))
                        for (const char* id : { "throw", "hold" })
                            if (const int p = e->paramIndex (id); p >= 0 && e->getParam (p) > 1.5f && (juce::String (id) == "throw" || e->typeId() == "harmony"))
                                what << "chain " << (c + 1) << "'s " << e->typeId() << " is still " << (juce::String (id) == "throw" ? "catching" : "singing") << "; ";
            if (toeWasHeld && rack.expressionNow() > 0.5f)
                what << "the pedal a switch stood in for is still at the toe; ";
            return what;
        };

        for (int step = 0; step < 80; ++step, ++steps)
        {
            const int what = d.upTo (20);
            juce::String did;

            if (what < 9)
            {
                const int sw = d.upTo (8);
                if (! down[(size_t) sw])
                {
                    for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
                        if (const auto a = rack.pedalAssign (i); a.sw == sw && a.action == EffectsRack::actionPedalToe)
                            toeWasHeld = true;
                    rack.takePedalNow (sw, true, (double) step * 100.0);
                    down[(size_t) sw] = true;
                    did = "switch " + juce::String (sw + 1) + " down";
                }
            }
            else if (what < 15)
            {
                const int sw = d.upTo (8);
                if (down[(size_t) sw])
                {
                    rack.takePedalNow (sw, false, 0.0);
                    down[(size_t) sw] = false;
                    did = "switch " + juce::String (sw + 1) + " up";
                }
            }
            else if (what < 18)
            {
                rig.book->load (rig.book->entryNamed (songNames[d.upTo (songNames.size())]), "the check");
                did = "load " + rig.book->currentEntry().name;
            }
            else if (what == 18)
            {
                for (int sw = 0; sw < 8; ++sw)
                    if (down[(size_t) sw])
                        rack.takePedal (sw, true, true);        // the looper's "held for two seconds" news
                did = "held news";
            }

            if (did.isNotEmpty())
                story = (story + " > " + did).getLastCharacters (260);
            if (talk && did.isNotEmpty())
                std::cerr << "step " << step << ": " << did << std::endl;

            rig.run (0.03);

            if (step % 10 == 9)
            {
                // Every foot up.
                for (int sw = 0; sw < 8; ++sw)
                    if (down[(size_t) sw])
                    {
                        rack.takePedalNow (sw, false, 0.0);
                        down[(size_t) sw] = false;
                    }

                if (const auto held = anythingHeld(); held.isNotEmpty() && stuck.size() < 3)
                    stuck.add ("round " + juce::String (round) + " step " + juce::String (step) + ": " + held + "after ..." + story);

                // Start the next stretch at rest, whatever this one left.
                rig.book->load (rig.book->currentIndex(), "the check");
                for (int c = 0; c < numChains; ++c)
                {
                    rack.holdThrow (c, false);
                    for (int k = 0; k < (int) rack.chain (c).model().slots.size(); ++k)
                        if (auto* e = rack.chain (c).effect (k))
                            if (const int p = e->paramIndex ("hold"); p >= 0 && e->typeId() == "harmony")
                                rack.chain (c).setParam (k, p, 1.0f);
                }
                rack.moveExpressionPedal (0.0f);
                toeWasHeld = false;
                story.clear();
            }
        }

        numbers = numbers && rig.numbers;
    }

    temp.deleteRecursively();

    check (stuck.isEmpty(), "random stomps, " + juce::String (steps) + " random steps: with every foot up again nothing is left held, even when a song loaded while a switch was down"
                              + (stuck.isEmpty() ? juce::String() : " (" + stuck.joinIntoString (" | ") + ")"));
    check (numbers, "random stomps: every sample is a number");
}

} // namespace gigrig
