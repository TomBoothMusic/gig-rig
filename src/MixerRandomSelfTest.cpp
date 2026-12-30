#include "AudioEngine.h"
#include "effects/Registry.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <map>

// THE MIXER'S RANDOM HANDS (17 Dec 2026, the second round of the gig-critical review; docs/handover.md, "1c").
//
// The mixer's own checks each set up one case by hand. This one does what a long night of set-up does: it turns
// every setting of every channel, effect and output to something at random, saves and loads acts, venues and
// monitor set-ups in any order with sound running, and after every step holds the mixer to its promises:
//
//   - an act load brings back exactly what was saved and changes nothing of the room or the monitors;
//   - a venue load brings back the room, changes nothing of the mix or the monitors, and never makes the main
//     mix, a fill or the FOH fader louder;
//   - a monitors load changes nothing of the mix or the room;
//   - the app's own memory brings the whole mixer back after a restart, word for word;
//   - on the rig's own sockets no two mixes share a socket and the main mix always has one;
//   - the sound is always a number;
//   - and a rig started afresh from that memory SOUNDS like the rig that was worked on all night, so nothing a
//     load changed was left out of what the sound thread was told.
//
// GIGRIG_HANDS_ROUNDS=<n> runs more rounds, GIGRIG_HANDS_ROUND=<n> one round with a line for every step.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr int block = 64;
    constexpr double rate = 48000.0, twoPi = 6.283185307179586;

    struct Dice
    {
        juce::Random r;
        explicit Dice (int seed) : r (seed) {}
        int upTo (int n)                    { return n <= 1 ? 0 : r.nextInt (n); }
        bool chance (double p)              { return r.nextDouble() < p; }
        /** A value a text file keeps exactly: two decimals, one from 100 up, whole from 1000 up. */
        float between (float lo, float hi)
        {
            const double v = lo + r.nextDouble() * (double) (hi - lo);
            const double a = std::abs (v), grain = a >= 1000.0 ? 1.0 : a >= 100.0 ? 10.0 : 100.0;
            return juce::jlimit (lo, hi, (float) (std::round (v * grain) / grain));
        }
        float level()                       { return chance (0.2) ? mixOffDb : between (-30.0f, 6.0f); }
    };

    const std::vector<fx::ParamInfo>& settingsOf (const std::string& type)
    {
        static std::map<std::string, std::vector<fx::ParamInfo>> known;
        auto it = known.find (type);
        if (it == known.end())
        {
            std::vector<fx::ParamInfo> list;
            if (auto e = fx::makeEffect (type))
                list = e->params();
            it = known.emplace (type, std::move (list)).first;
        }
        return it->second;
    }

    void shake (Dice& d, fx::SlotModel& slot, bool maySwitch = true)
    {
        for (const auto& p : settingsOf (slot.type))
        {
            if (! d.chance (0.4))
                continue;

            if (p.kind == fx::ParamInfo::Kind::continuous)
                slot.setParam (p.id, d.between (p.min, p.max));
            else
                slot.setParam (p.id, (float) (int) (p.min + (float) d.upTo ((int) (p.max - p.min) + 1)));
        }

        if (maySwitch && d.chance (0.35))
            slot.on = ! slot.on;
    }

    void shake (Dice& d, fx::ChainModel& chain, bool maySwitch = true)
    {
        for (auto& slot : chain.slots)
            shake (d, slot, maySwitch);
    }

    const char* const someNames[] { "Vocal", "Acoustic", "Electric", "Duo vocal", "Keys", "Bass", "Stomp", "Sax", "Cajon", "Spare" };

    void shakeChannel (Dice& d, MixChannelSetup& ch, int c)
    {
        ch.name = juce::String (someNames[d.upTo (10)]) + " " + juce::String (d.upTo (90));
        if (c < firstSpareChannel)
            ch.on = d.chance (0.75);
        if (ch.on || c < firstSpareChannel)
            ch.socket = d.upTo (9) - 1;
        ch.trimDb = d.between (-12.0f, 12.0f);
        ch.gainDb = d.chance (0.3) ? d.between (0.0f, 60.0f) : gainNotSet;
        ch.inst = d.chance (0.3) ? d.upTo (2) : instNotSet;
        ch.phantom = d.chance (0.2) ? d.upTo (2) : instNotSet;
        ch.air = d.chance (0.2) ? d.upTo (3) : instNotSet;
        ch.safe = d.chance (0.2) ? d.upTo (2) : instNotSet;
        ch.preampLayout = d.chance (0.5) ? d.upTo (2) : -1;
        ch.mute = d.chance (0.15);
        ch.faderDb = d.level();
        if (! ch.link)
            ch.pan = d.between (-1.0f, 1.0f);
        for (auto& v : ch.monDb)    v = d.level();
        for (auto& v : ch.fillDb)   v = d.level();
        for (auto& v : ch.fxDb)     v = d.chance (0.5) ? mixOffDb : d.between (-30.0f, 0.0f);
        for (auto& v : ch.monTap)   v = d.upTo (3) - 1;
        for (auto& v : ch.fillTap)  v = d.upTo (3) - 1;
        ch.preTap = (TapPoint) d.upTo (3);
        ch.record = (RecordPoint) d.upTo (numRecordPoints);
        ch.directReturn = d.chance (0.1) ? d.upTo (8) : -1;
        ch.compKey = d.chance (0.15) ? d.upTo (numMixChannels) : -1;
        if (ch.compKey == c)
            ch.compKey = -1;
        ch.recDb = d.level();
        if (! ch.link)
            ch.recPan = d.between (-1.0f, 1.0f);

        ch.order = standardStripOrder;
        if (d.chance (0.3))
            for (int k = numStripBlocks - 1; k > 0; --k)
                std::swap (ch.order[(size_t) k], ch.order[(size_t) d.upTo (k + 1)]);

        shake (d, ch.strip);
        if (ch.iem > 0)
            shake (d, ch.iemVerb);
    }

    void shakeFx (Dice& d, MixFxSetup& f)
    {
        f.name = juce::String ("FX ") + juce::String (d.upTo (90));
        f.on = d.chance (0.8);
        if (d.chance (0.5))
        {
            f.effect.slots.clear();
            f.effect.slots.push_back ({ mixerFxChoices()[(size_t) d.upTo ((int) mixerFxChoices().size())], true, {}, {} });
        }
        shake (d, f.effect, false);
        shake (d, f.eq, false);
        f.returnDb = d.level();
        for (auto& v : f.monDb)     v = d.level();
        for (auto& v : f.fillDb)    v = d.level();
        f.recDb = d.level();
    }

    void shakeOutput (Dice& d, MixOutputSetup& out, int o)
    {
        out.name = mixOutputName (o) + (d.chance (0.3) ? " " + juce::String (d.upTo (90)) : juce::String());
        out.levelDb = d.between (-20.0f, 6.0f);
        out.mute = d.chance (0.1);
        shake (d, out.chain);

        if (isEarsOutput (o))
            return;                 // its sockets, stereo and sends are fixed

        out.mono = d.chance (0.5);
        if (o > 0)
            out.preFader = d.chance (0.5);
        out.firstReturn = d.upTo (8) - 1;
        out.pair = d.chance (0.5);

        if (isMonitorOutput (o))
        {
            out.tap = (TapPoint) d.upTo (3);
            setMonitorInEars (out, d.chance (0.3));
            out.knobEars = d.chance (0.3);
            out.follow = d.chance (0.2);
        }
        else if (o > 0)
            out.follow = d.chance (0.6);
    }

    //==============================================================================
    /** What belongs to the room, as text: all a venue may change but the three levels, which have a rule of their own. */
    juce::String roomOf (const Mixer& m)
    {
        const auto& s = m.setup();
        juce::String t;

        const auto block_ = [] (const fx::ChainModel& chain, int k)
        {
            fx::ChainModel one;
            if ((size_t) k < chain.slots.size())
                one.slots.push_back (chain.slots[(size_t) k]);
            return juce::String (one.toText());
        };

        const auto& main = s.output[0];
        t << "main " << main.name << " mute " << (int) main.mute << " mono " << (int) main.mono << "\n";
        for (const int k : { outEq, outNotches, outLimiter, outDelay })
            t << block_ (main.chain, k);

        for (int o = firstFillOutput; o < firstEarsOutput; ++o)
        {
            const auto& f = s.output[(size_t) o];
            t << "fill " << f.name << " mute " << (int) f.mute << " mono " << (int) f.mono << " pre " << (int) f.preFader << " follow " << (int) f.follow << "\n"
              << juce::String (f.chain.toText());
        }

        for (int f = 0; f < numMixFx; ++f)
            t << "fx level " << juce::String (s.fx[(size_t) f].returnDb, 2) << "\n";

        for (int o = 0; o < firstEarsOutput; ++o)
            t << "socket " << s.output[(size_t) o].rigSocket << "\n";

        return t;
    }

    struct RoomLevels
    {
        float main = 0.0f, foh = 0.0f;
        std::array<float, 2> fill {};
    };

    RoomLevels levelsOf (const Mixer& m)
    {
        const auto& s = m.setup();
        return { s.output[0].levelDb, s.fohDb, { s.output[(size_t) firstFillOutput].levelDb, s.output[(size_t) firstFillOutput + 1].levelDb } };
    }

    bool sameLevels (const RoomLevels& a, const RoomLevels& b)
    {
        return a.main == b.main && a.foh == b.foh && a.fill == b.fill;
    }

    /** The first line two texts differ in, for the failure's words. */
    juce::String firstDifference (const juce::String& a, const juce::String& b)
    {
        const auto x = juce::StringArray::fromLines (a), y = juce::StringArray::fromLines (b);
        juce::String section;

        for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
        {
            if (x[i].startsWith ("["))
                section = x[i];
            if (x[i] != y[i])
                return section + " '" + x[i] + "' against '" + y[i] + "'";
        }

        return "nothing";
    }

    struct Rig
    {
        std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        std::array<std::vector<float>, numReturns> heard;
        bool numbers = true;

        Rig()
        {
            engine->openSimulated (rate, block, 16, 16);
            ins.assign (16, std::vector<float> (block, 0.0f));
            outs.assign (16, std::vector<float> (block, 0.0f));
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());
        }

        Mixer& mixer()      { return engine->mixer(); }

        /** Every socket its own steady note, from the one clock both rigs of a comparison share. */
        void run (juce::int64& t, double seconds, bool keep = false)
        {
            static const double hz[8] { 196.0, 261.6, 329.6, 440.0, 523.3, 110.0, 293.7, 392.0 };
            const int blocks = (int) std::ceil (seconds * rate / block);

            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < 8; ++s)
                    for (int i = 0; i < block; ++i)
                        ins[(size_t) s][(size_t) i] = (float) (0.1 * std::sin (twoPi * hz[s] * (double) (t + i) / rate));

                t += block;
                engine->processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);

                for (int r = 0; r < numReturns; ++r)
                {
                    const auto& o = outs[(size_t) returnToOutput (r, 16)];
                    for (const auto v : o)
                        numbers = numbers && std::isfinite (v);
                    if (keep)
                        heard[(size_t) r].insert (heard[(size_t) r].end(), o.begin(), o.end());
                }

                if (b % 16 == 15)
                    mixer().tick();
            }
        }
    };

    double rmsDb (const std::vector<float>& x, size_t lastN)
    {
        const auto n = juce::jmin (x.size(), lastN);
        double sum = 0.0;
        for (size_t i = x.size() - n; i < x.size(); ++i)
            sum += (double) x[i] * (double) x[i];
        return 10.0 * std::log10 (juce::jmax (1.0e-12, n > 0 ? sum / (double) n : 0.0));
    }
}

void runMixerRandomSelfTest (const Check& check)
{
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test mixer hands");
    temp.deleteRecursively();

    const auto env = [] (const char* name, int fallback)
    {
        const auto v = juce::SystemStats::getEnvironmentVariable (name, {});
        return v.isNotEmpty() ? v.getIntValue() : fallback;
    };
    const int rounds = env ("GIGRIG_HANDS_ROUNDS", 6), onlyRound = env ("GIGRIG_HANDS_ROUND", -1);

    juce::StringArray actFaults, venueFaults, monitorFaults, memoryFaults, socketFaults, soundFaults;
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
        const bool locked = round % 2 == 1;         // odd rounds: the rig's own sockets (any interface but the CQ)
        Dice d (5000 + round);
        Rig rig;
        auto& m = rig.mixer();
        const auto root = temp.getChildFile ("round " + juce::String (round));
        m.setPresetRoot (root);
        m.setMainLocked (locked);
        juce::int64 t = 0;

        // A whole mixer turned to something at random.
        {
            auto s = defaultMixerSetup();
            for (int c = 0; c < numMixChannels; ++c)   shakeChannel (d, s.channel[(size_t) c], c);
            for (auto& f : s.fx)                       shakeFx (d, f);
            for (int o = 0; o < numMixOutputs; ++o)    shakeOutput (d, s.output[(size_t) o], o);
            shake (d, s.rec.chain);
            m.setAll (s);
            m.setOn (true);
            for (int o = 1; locked && o < firstEarsOutput; ++o)
                m.takeSocket (o);       // as the page does when an output is put on a socket
        }

        std::map<juce::String, juce::String> actSaved, monitorsSaved;
        struct VenueSaved { juce::String room; RoomLevels levels; };
        std::map<juce::String, VenueSaved> venueSaved;

        const auto hands = [&]
        {
            // A few settings moved the way the screens move them.
            for (int n = 1 + d.upTo (4); n > 0; --n)
            {
                switch (d.upTo (9))
                {
                    case 0: case 1: case 2:
                    {
                        const int c = d.upTo (numMixChannels);
                        if (stereoLeftOf (m.setup(), c) >= 0)
                            break;
                        auto ch = m.setup().channel[(size_t) c];
                        shakeChannel (d, ch, c);
                        m.setChannel (c, ch);
                        break;
                    }
                    case 3:
                    {
                        const int f = d.upTo (numMixFx);
                        auto e = m.setup().fx[(size_t) f];
                        shakeFx (d, e);
                        m.setFx (f, e);
                        break;
                    }
                    case 4: case 5:
                    {
                        const int o = d.upTo (numMixOutputs);
                        auto out = m.setup().output[(size_t) o];
                        shakeOutput (d, out, o);
                        m.setOutput (o, out);
                        if (locked && ! isEarsOutput (o) && o > 0)
                            m.takeSocket (o);
                        break;
                    }
                    case 6:
                        m.setFoh (d.between (-20.0f, 6.0f));
                        break;
                    case 7:
                        if (locked)
                            m.setRigSocket (d.upTo (firstEarsOutput), d.upTo (numRigSockets + 1) - 1);
                        else
                            m.setSongSend (d.upTo (numMixChannels), d.upTo (numMixFx), d.level());
                        break;
                    default:
                    {
                        // Stereo on or off, the page's way: the right side is a spare channel that is not in use.
                        const int c = d.upTo (firstSpareChannel);
                        const auto& now = m.setup();
                        auto ch = now.channel[(size_t) c];
                        if (ch.iem != 0 || stereoLeftOf (now, c) >= 0)
                            break;

                        if (ch.link)
                        {
                            const int carrier = stereoRightOf (now, c);
                            ch.link = false;
                            ch.linkTo = -1;
                            m.setChannel (c, ch);
                            if (carrier >= firstSpareChannel)
                            {
                                auto right = m.setup().channel[(size_t) carrier];
                                right.on = false;
                                right.socket = -1;
                                m.setChannel (carrier, right);
                            }
                            break;
                        }

                        for (int r = numMixChannels - 1; r >= firstSpareChannel; --r)
                            if (const auto& free_ = now.channel[(size_t) r]; ! free_.on && free_.iem == 0 && ! free_.link && stereoLeftOf (now, r) < 0)
                            {
                                auto right = free_;
                                right.socket = ch.socket >= 0 && ch.socket + 1 < numMixSockets ? ch.socket + 1 : -1;
                                m.setChannel (r, right);
                                ch.link = true;
                                ch.linkTo = r;
                                m.setChannel (c, ch);
                                break;
                            }
                        break;
                    }
                }
            }
        };

        const int numSteps = 36;

        for (int step = 0; step < numSteps; ++step, ++steps)
        {
            const int what = d.upTo (10);
            const auto name = juce::String::charToString ((juce::juce_wchar) ('A' + d.upTo (3)));
            juce::String did;

            if (what < 3)
            {
                hands();
                did = "hands";
            }
            else if (what == 3)
            {
                m.saveAct (name);
                actSaved[name] = m.actText();
                if (m.actChanged())
                    fault (actFaults, round, step, "an act just saved is marked as changed");
                did = "save act " + name;
            }
            else if (what == 4)
            {
                if (actSaved.count (name) != 0)
                {
                    const auto room = roomOf (m), monitors = m.monitorsText();
                    const auto levels = levelsOf (m);
                    const auto error = m.loadAct (name);
                    if (error.isNotEmpty())
                        fault (actFaults, round, step, error);
                    if (m.actText() != actSaved[name])
                        fault (actFaults, round, step, "the act came back changed: " + firstDifference (actSaved[name], m.actText()));
                    if (roomOf (m) != room || ! sameLevels (levelsOf (m), levels))
                        fault (actFaults, round, step, "an act load changed the room: " + firstDifference (room, roomOf (m)));
                    if (m.monitorsText() != monitors)
                        fault (actFaults, round, step, "an act load changed the monitors: " + firstDifference (monitors, m.monitorsText()));
                    did = "load act " + name;
                }
            }
            else if (what == 5)
            {
                m.saveVenue (name);
                venueSaved[name] = { roomOf (m), levelsOf (m) };
                did = "save venue " + name;
            }
            else if (what == 6 || what == 7)
            {
                const bool last = what == 7 && m.hasVenueLastTime (name);
                if (venueSaved.count (name) != 0)
                {
                    const auto act = m.actText(), monitors = m.monitorsText();
                    const auto before = levelsOf (m);
                    const auto note = last ? m.loadVenueLastTime (name) : m.loadVenue (name);
                    const auto after = levelsOf (m);
                    const auto& saved = venueSaved[name];

                    if (! note.contains ("loaded"))
                        fault (venueFaults, round, step, note);
                    if (! last && roomOf (m) != saved.room)
                        fault (venueFaults, round, step, "the venue came back changed: " + firstDifference (saved.room, roomOf (m)));
                    if (m.actText() != act)
                        fault (venueFaults, round, step, "a venue load changed the mix: " + firstDifference (act, m.actText()));
                    if (m.monitorsText() != monitors)
                        fault (venueFaults, round, step, "a venue load changed the monitors: " + firstDifference (monitors, m.monitorsText()));
                    if (after.main > before.main + 0.051f || after.foh > before.foh || after.fill[0] > before.fill[0] || after.fill[1] > before.fill[1])
                        fault (venueFaults, round, step, "a venue load made a level louder");
                    if (! last && (after.main > juce::jmax (saved.levels.main, before.main) || (saved.levels.main <= before.main && after.main != saved.levels.main)
                                     || after.foh != juce::jmin (saved.levels.foh, before.foh)))
                        fault (venueFaults, round, step, "a venue load left a level that is neither the saved one nor the one before");
                    did = juce::String (last ? "load venue as left " : "load venue ") + name;
                }
            }
            else if (what == 8)
            {
                m.saveMonitors (name);
                monitorsSaved[name] = m.monitorsText();
                did = "save monitors " + name;
            }
            else if (monitorsSaved.count (name) != 0)
            {
                const auto act = m.actText(), room = roomOf (m);
                const auto levels = levelsOf (m);
                const auto error = m.loadMonitors (name);
                if (error.isNotEmpty())
                    fault (monitorFaults, round, step, error);
                if (m.monitorsText() != monitorsSaved[name])
                    fault (monitorFaults, round, step, "the monitors came back changed: " + firstDifference (monitorsSaved[name], m.monitorsText()));
                if (m.actText() != act)
                    fault (monitorFaults, round, step, "a monitors load changed the mix: " + firstDifference (act, m.actText()));
                if (roomOf (m) != room || ! sameLevels (levelsOf (m), levels))
                    fault (monitorFaults, round, step, "a monitors load changed the room: " + firstDifference (room, roomOf (m)));
                did = "load monitors " + name;
            }

            if (talk)
                std::cerr << "step " << step << ": " << did << std::endl;

            // After every step: the memory brings it all back, and the sockets are in order.
            {
                const auto memory = m.stateText();
                Mixer twin;
                twin.setPresetRoot (root);
                twin.setMainLocked (locked);
                twin.loadStateText (memory);
                if (twin.stateText() != memory)
                    fault (memoryFaults, round, step, "after '" + did + "' a restart would bring back " + firstDifference (memory, twin.stateText()));
            }

            if (locked)
            {
                std::array<int, 8> users {};
                for (int o = 0; o < numMixOutputs; ++o)
                    if (const int first = m.outputSocket (o); first >= 0)
                        for (int r = first; r <= first + (m.outputPair (o) ? 1 : 0) && r < 8; ++r)
                            ++users[(size_t) r];

                bool shared = false;
                for (const int n : users)
                    shared = shared || n > 1;
                if (shared)
                {
                    juce::String where;
                    for (int o = 0; o < numMixOutputs; ++o)
                        where << mixOutputName (o) << " " << m.outputSocket (o) << (m.outputPair (o) ? "+ " : " ");
                    fault (socketFaults, round, step, "after '" + did + "' two mixes leave on one socket: " + where);
                }
                if (m.outputSocket (0) < 0)
                    fault (socketFaults, round, step, "after '" + did + "' the main mix is on no socket");
            }

            for (auto& h : rig.heard)
                h.clear();
            rig.run (t, 0.12, true);

            if (talk)
                for (int r = 0; r < numReturns; ++r)
                {
                    const auto& h = rig.heard[(size_t) r];
                    float worst = 0.0f, worstStep = 0.0f, worstPeak = 0.0f;
                    for (size_t i = 100; i + 100 < h.size(); ++i)
                    {
                        const float step_ = std::abs (h[i] - h[i - 1]);
                        if (step_ < 0.003f)
                            continue;
                        float around = 0.0f;
                        for (size_t k = i - 96; k < i + 96; ++k)
                            around = juce::jmax (around, std::abs (h[k]));
                        if (step_ / around > worst) { worst = step_ / around; worstStep = step_; worstPeak = around; }
                    }
                    if (worst > 0.4f)
                        std::cerr << "   EDGE after '" << did << "' on return " << (r + 1) << ": a step of " << worstStep << " where the sound peaks at " << worstPeak << std::endl;
                }
        }

        numbers = numbers && rig.numbers;

        // The rig that was worked on against one started afresh from its memory: the same sound.
        {
            Rig fresh;
            fresh.mixer().setPresetRoot (root);
            fresh.mixer().setMainLocked (locked);
            fresh.mixer().loadStateText (m.stateText());

            juce::int64 tFresh = t;
            // With the reverbs and delays playing, the two can only be held loosely: a delay's slow wobble is not at the same
            // point of its swing on both. Then with them switched off on both rigs, closely.
            const auto compare = [&] (double seconds, double most, const char* how)
            {
                for (auto& h : rig.heard)   h.clear();
                for (auto& h : fresh.heard) h.clear();
                rig.run (t, seconds, true);
                fresh.run (tFresh, seconds, true);
                numbers = numbers && rig.numbers && fresh.numbers;

                if (m.guardTripped() || fresh.mixer().guardTripped())
                    return;

                for (int r = 0; r < numReturns; ++r)
                {
                    const double a = rmsDb (rig.heard[(size_t) r], (size_t) rate), b = rmsDb (fresh.heard[(size_t) r], (size_t) rate);
                    if (talk)
                        std::cerr << how << ", return " << (r + 1) << ": " << a << " dB worked on, " << b << " dB afresh" << std::endl;
                    if (std::abs (a - b) > most && juce::jmax (a, b) > -80.0)
                        fault (soundFaults, round, numSteps, juce::String (how) + ", return " + juce::String (r + 1) + " carries " + juce::String (a, 1)
                                                               + " dB on the rig that was worked on and " + juce::String (b, 1) + " dB on one started afresh from its memory");
                }
            };

            if (talk)
                for (const auto& f : m.setup().fx)
                {
                    std::cerr << "   slot: " << (f.on ? "on " : "off ");
                    for (const auto& sl : f.effect.slots)
                    {
                        std::cerr << sl.type << (sl.on ? "" : " (off)");
                        for (const auto& v : sl.params) std::cerr << " " << v.first << "=" << v.second;
                    }
                    std::cerr << std::endl;
                }
            // An effect that is meant to sing by itself (a tape echo with its Intensity up) needs a few seconds of sound to get
            // going on a rig started afresh: both rigs play that long first, so the two are compared once the singing has settled.
            bool sings = false;
            for (const auto& f : m.setup().fx)
                for (const auto& sl : f.effect.slots)
                    if (const auto e = fx::makeEffect (sl.type))
                        sings = sings || e->singsByItself();
            if (sings)
            {
                rig.run (t, 10.0, true);
                fresh.run (tFresh, 10.0, true);
            }

            // What the rig that was worked on still carries from the steps before is not in its memory and cannot be on the one
            // started afresh: the tail of a delay with its feedback high, which takes many seconds to die, and an echo left
            // singing that nothing reaches now, so the fresh rig's never starts. (Eight slots, 28 Dec 2026, made both likely in
            // six rounds; four had only met them by luck.) Both rigs play on until such tails are gone, and a slot that sings
            // on the one rig and is silent on the other, with nothing sent to start it, is not a difference of the memory.
            rig.run (t, 20.0, true);
            fresh.run (tFresh, 20.0, true);
            bool strandedSong = false;
            for (int f = 0; f < numMixFx; ++f)
            {
                const float worked = m.takeFxPeak (f), afresh = fresh.mixer().takeFxPeak (f);
                bool singer = false;
                for (const auto& sl : m.setup().fx[(size_t) f].effect.slots)
                    if (const auto e = fx::makeEffect (sl.type))
                        singer = singer || e->singsByItself();
                strandedSong = strandedSong || (singer && worked > 1.0e-3f && afresh < 1.0e-5f);
            }
            if (talk && strandedSong)
                std::cerr << "   an echo left singing on the rig that was worked on, with nothing sent to start the fresh rig's: not compared while playing" << std::endl;

            // A delay with its feedback near the top of its range (Fdbk 94 of 95, found 30 Dec 2026 when the de-esser's slot moved
            // the dice) is still dying after those 20 seconds: only the rig that was worked on carries it, so it is the louder one
            // and comes down to the fresh rig's level as it plays on. While that is so, both play on, up to 20 seconds more; a
            // fresh rig LOUDER than the one worked on, or a difference that does not die away, still fails below.
            const auto tailLeft = [&]
            {
                for (auto& h : rig.heard)   h.clear();
                for (auto& h : fresh.heard) h.clear();
                rig.run (t, 1.0, true);
                fresh.run (tFresh, 1.0, true);
                for (int r = 0; r < numReturns; ++r)
                {
                    const double a = rmsDb (rig.heard[(size_t) r], (size_t) rate), b = rmsDb (fresh.heard[(size_t) r], (size_t) rate);
                    if (a - b > 6.0 && a > -80.0)
                        return true;
                }
                return false;
            };
            // An echo meant to sing by itself, fed and with its regeneration just under the singing point (the drum echo at Swell
            // 7.3, found the same day), holds itself up at a level its past decides, as the real machine does: a fresh rig's starts
            // lower and stays lower. Its level is no difference of the memory, so it is switched off on both rigs for the
            // comparison while playing; every other reverb and delay is still compared, and with them all off, closely, below.
            {
                bool any = false;
                for (int f = 0; f < numMixFx; ++f)
                {
                    bool singer = false;
                    for (const auto& sl : m.setup().fx[(size_t) f].effect.slots)
                        if (const auto e = fx::makeEffect (sl.type))
                            singer = singer || (sl.on && e->singsByItself());
                    if (! singer || ! m.setup().fx[(size_t) f].on)
                        continue;
                    any = true;
                    for (auto* mixer : { &m, &fresh.mixer() })
                    {
                        auto e = mixer->setup().fx[(size_t) f];
                        e.on = false;
                        mixer->setFx (f, e);
                    }
                }
                if (any)
                {
                    if (talk)
                        std::cerr << "   echoes that sing by themselves switched off on both rigs for the comparison while playing" << std::endl;
                    rig.run (t, 3.0, true);
                    fresh.run (tFresh, 3.0, true);
                }
            }

            for (int more = 0; more < 4 && ! strandedSong && tailLeft(); ++more)
            {
                if (talk)
                    std::cerr << "   a tail still dying on the rig that was worked on: both play on 5 s" << std::endl;
                rig.run (t, 5.0, true);
                fresh.run (tFresh, 5.0, true);
            }

            if (! strandedSong)
                compare (4.0, 6.0, "reverbs and delays playing");

            for (auto* mixer : { &m, &fresh.mixer() })
                for (int f = 0; f < numMixFx; ++f)
                {
                    auto e = mixer->setup().fx[(size_t) f];
                    e.on = false;
                    mixer->setFx (f, e);
                }

            compare (3.0, 0.5, "reverbs and delays off");
        }
    }

    temp.deleteRecursively();

    const auto said = [] (const juce::StringArray& list) { return list.isEmpty() ? juce::String() : " (" + list.joinIntoString ("; ") + ")"; };
    const auto many = juce::String (steps) + " random steps";

    check (actFaults.isEmpty(), "mixer's random hands, " + many + ": an act load brings back exactly what was saved and changes nothing of the room or the monitors" + said (actFaults));
    check (venueFaults.isEmpty(), "mixer's random hands: a venue load brings back the room, changes nothing of the mix or the monitors and makes no level louder" + said (venueFaults));
    check (monitorFaults.isEmpty(), "mixer's random hands: a monitors load brings back the monitors and changes nothing of the mix or the room" + said (monitorFaults));
    check (memoryFaults.isEmpty(), "mixer's random hands: after every step the app's memory brings the whole mixer back, word for word" + said (memoryFaults));
    check (socketFaults.isEmpty(), "mixer's random hands: on the rig's own sockets no two mixes share a socket and the main mix always has one" + said (socketFaults));
    check (numbers, "mixer's random hands: every sample on every return is a number");
    check (soundFaults.isEmpty(), "mixer's random hands: a rig started afresh from the memory sounds like the rig that was worked on" + said (soundFaults));
}

} // namespace gigrig
