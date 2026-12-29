#include "AudioEngine.h"
#include "AmpModels.h"
#include "BassSwitch.h"
#include "EffectsRack.h"
#include "InputPatch.h"
#include "Mixer.h"
#include "InputPatch.h"
#include "Mixer.h"
#include "LooperLayout.h"
#include "SongBook.h"
#include "effects/amp/NamAmp.h"
#include "effects/volume/VolumePedal.h"

#include <cmath>
#include <functional>

// Checks for the three things of 18 Dec 2026 (Tom's answers to the unbuilt ideas): the BASS switch on SW 7 in every
// song (BassSwitch.h, EffectsRack), the looper's safety check that refuses a switch job that could leave the looper
// stuck (LooperLayout.h, dangers) and the next song picked while loops play (SongBook::choose). The looper's own part
// of the next song, every loop stopping on the same sample at the end of the longest, is in LooperSelfTest.cpp.
// Part "bass" of the self-test.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr double rate = 48000.0;
    constexpr int block = 64;
    constexpr double twoPi = 6.283185307179586;

    /** A rig with Tom's four chains: Acoustic on socket 7, Electric and Bass both on socket 8, Vocal on socket 6, each on
        its own return, each with a volume pedal at full (the blend), the bass with the Bass9 copy. */
    struct BassRig
    {
        AudioEngine engine;
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        juce::int64 t = 0;
        float electricLevel = 0.1f;                     // the electric's socket: 0 = the guitar stops
        std::array<std::vector<float>, 4> heard;        // each chain's return, from the start
        std::array<std::vector<float>, 2> feeds;        // sockets 7 and 8 as the looper and mixer get them

        static constexpr int returnOf (int chain) noexcept    { return 2 + chain; }

        explicit BassRig (bool bassSwitchOn)
            : ins (16, std::vector<float> ((size_t) block, 0.0f)), outs (16, std::vector<float> ((size_t) block, 0.0f))
        {
            engine.openSimulated (rate, block, 16, 16);
            auto& rack = engine.effects();
            rack.setEnabled (true);

            const char* names[] = { "Acoustic", "Electric", "Bass", "Vocal" };
            const int sources[] = { 6, 7, 7, 5 };

            for (int c = 0; c < 4; ++c)
            {
                auto r = rack.routing (c);
                r.name = names[c];
                r.source = sources[c];
                r.on = c != 2;              // the bass chain is off: the BASS switch brings it in
                r.out = { returnOf (c), false };
                r.looperHears = -2;
                rack.setRouting (c, r);
                rack.chain (c).setModel (fx::ChainModel::fromText (c == 2 ? "slot=volume\nslot=bass9\n" : "slot=volume\n"));
            }

            auto s = rack.bassSetup();
            s.on = bassSwitchOn;
            rack.setBassSetup (s);

            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());
        }

        EffectsRack& rack()     { return engine.effects(); }

        void play (double seconds)
        {
            for (int b = 0; b < (int) (seconds * rate / block); ++b)
            {
                for (int i = 0; i < block; ++i, ++t)
                {
                    const double s = (double) t / rate;
                    ins[6][(size_t) i] = (float) (0.1 * std::sin (twoPi * 196.0 * s));     // acoustic
                    ins[7][(size_t) i] = (float) (electricLevel * std::sin (twoPi * 110.0 * s));     // electric (and the bass's input)
                    ins[5][(size_t) i] = (float) (0.1 * std::sin (twoPi * 440.0 * s));     // vocal
                }

                for (auto& v : outs)
                    std::fill (v.begin(), v.end(), 0.0f);

                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);

                for (int c = 0; c < 4; ++c)
                {
                    const auto& o = outs[(size_t) returnToOutput (returnOf (c), 16)];
                    heard[(size_t) c].insert (heard[(size_t) c].end(), o.begin(), o.end());
                }

                // What the looper and the mixer get from the acoustic's and the electric's sockets.
                const auto* fed = engine.effects().looperInputs (inPtrs.data(), 16);
                for (int k = 0; k < 2; ++k)
                    feeds[(size_t) k].insert (feeds[(size_t) k].end(), fed[6 + k], fed[6 + k] + block);
            }
        }

        /** The loudest sample a chain's return carried over the last 'seconds'. */
        float peak (int chain, double seconds) const
        {
            const auto& h = heard[(size_t) chain];
            const auto n = juce::jmin (h.size(), (size_t) (seconds * rate));
            float p = 0.0f;
            for (auto i = h.size() - n; i < h.size(); ++i)
                p = juce::jmax (p, std::abs (h[i]));
            return p;
        }

        float feedPeak (int k, double seconds) const
        {
            const auto& h = feeds[(size_t) k];
            const auto n = juce::jmin (h.size(), (size_t) (seconds * rate));
            float p = 0.0f;
            for (auto i = h.size() - n; i < h.size(); ++i)
                p = juce::jmax (p, std::abs (h[i]));
            return p;
        }

        void setChainOn (int c, bool on)
        {
            auto r = rack().routing (c);
            r.on = on;
            rack().setRouting (c, r);
        }

        /** The biggest step from one sample to the next on a chain's return over the last 'seconds' (a click shows as a big one). */
        float biggestStep (int chain, double seconds) const
        {
            const auto& h = heard[(size_t) chain];
            const auto n = juce::jmin (h.size() - 1, (size_t) (seconds * rate));
            float p = 0.0f;
            for (auto i = h.size() - n; i < h.size(); ++i)
                p = juce::jmax (p, std::abs (h[i] - h[i - 1]));
            return p;
        }

        void press (int sw)
        {
            rack().takePedalNow (sw, true, 0.0);
            rack().takePedalNow (sw, false, 0.0);
        }
    };

    SongSetup emptySong (const char* name)
    {
        SongSetup s;
        juce::String (name).copyToUTF8 (s.name, sizeof (s.name) - 1);
        return s;
    }

    bool hasKey (const std::vector<layout::Danger>& list, const juce::String& key)
    {
        return std::any_of (list.begin(), list.end(), [&] (const layout::Danger& d) { return d.key == key; });
    }
}

void runBassSwitchSelfTest (const Check& check)
{
    // =========================================================================
    // Which chain is the bass, which are guitars, which one the pedal brings back
    // =========================================================================
    {
        std::array<bass::ChainFacts, bass::numChains> f;
        f[0] = { "Acoustic", 6, false, false };
        f[1] = { "Electric", 7, false, false };
        f[2] = { "Bass", 7, true, false };
        f[3] = { "Vocal", 5, false, false };
        const auto r = bass::rolesFor ({}, f);
        check (r.bass == 2 && r.guitar[0] && r.guitar[1] && ! r.guitar[2] && ! r.guitar[3] && r.blend == 1,
               "bass switch: Tom's chains are found by themselves: Bass is the bass, Acoustic and Electric are the guitars, the vocal is left alone, the pedal brings back the Electric");

        bass::Setup picked;
        picked.bassChain = 0;
        picked.blendChain = 0;
        const auto odd = bass::rolesFor (picked, f);
        check (odd.bass == 0 && ! odd.guitar[0], "bass switch: a chain picked as the bass is never also muted as a guitar");

        bass::Setup none;
        none.blendChain = -1;
        check (bass::rolesFor (none, f).blend == -1, "bass switch: the pedal can be set to bring back nothing");

        std::array<bass::ChainFacts, bass::numChains> noBass;
        noBass[0] = { "Acoustic", 6, false, false };
        noBass[1] = { "Electric", 7, false, false };
        noBass[2] = { "Keys", 2, false, false };
        noBass[3] = { "Vocal", 5, false, false };
        check (bass::rolesFor ({}, noBass).bass == -1, "bass switch: with no bass chain the switch finds none (and does nothing)");

        std::array<bass::ChainFacts, bass::numChains> renamed = f;
        renamed[2].name = "Chain 3";
        check (bass::rolesFor ({}, renamed).bass == 2, "bass switch: a chain with the Bass9 copy in it is the bass whatever it is called");

        check (bass::blendLevelFor (100.0f) == 1.0f && bass::blendLevelFor (0.0f) == 0.0f && std::abs (bass::blendLevelFor (50.0f) - 0.1768f) < 0.001f,
               "bass switch: the pedal's taper is the volume pedal's (toe full, heel nothing, half way about -15 dB)");

        check (bass::chainFromWord (bass::chainWord (bass::automatic), true) == bass::automatic && bass::chainFromWord (bass::chainWord (-1), true) == -1
                 && bass::chainFromWord (bass::chainWord (2), true) == 2 && bass::chainFromWord ("nonsense", true) == bass::automatic,
               "bass switch: the words saved for the chains read back, and a word not understood means 'found by itself'");
    }

    // =========================================================================
    // Not pressed, the switch changes nothing at all
    // =========================================================================
    {
        auto withOwner = std::make_unique<BassRig> (true), withoutOwner = std::make_unique<BassRig> (false);
        auto& with = *withOwner;
        auto& without = *withoutOwner;
        with.play (0.5);
        without.play (0.5);

        bool same = true;
        for (int c = 0; c < 4; ++c)
            same = same && with.heard[(size_t) c] == without.heard[(size_t) c];

        check (same && with.peak (0, 0.2) > 0.05f && with.peak (2, 0.5) == 0.0f,
               "bass switch: while it is not pressed the rig sounds exactly as one without it, sample for sample (and the bass chain is silent)");
    }

    // =========================================================================
    // A press: the guitars go, the bass comes in, the vocal is untouched; no click either way
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true), plainOwner = std::make_unique<BassRig> (false);
        auto& rig = *rigOwner;
        auto& plain = *plainOwner;
        rig.play (0.5);
        plain.play (0.5);

        rig.press (bass::bassSwitch);
        rig.play (0.5);
        plain.play (0.5);

        check (rig.rack().bassPlaying() && rig.peak (0, 0.3) == 0.0f && rig.peak (1, 0.3) == 0.0f && rig.peak (2, 0.3) > 0.01f,
               "bass switch: a press on SW 7 mutes the acoustic and the electric and brings the bass in ("
                 + juce::String (rig.peak (2, 0.3), 3) + ")");
        check (rig.heard[3] == plain.heard[3], "bass switch: the vocal chain is untouched, sample for sample");
        check (rig.biggestStep (0, 0.5) < 0.02f && rig.biggestStep (1, 0.5) < 0.02f,
               "bass switch: the guitars glide out with no click (biggest step " + juce::String (juce::jmax (rig.biggestStep (0, 0.5), rig.biggestStep (1, 0.5)), 4) + ")");

        // The expression pedal brings the electric back in, on the volume pedal's taper; the acoustic stays out.
        rig.rack().moveExpressionPedal (100.0f);
        rig.play (0.3);
        const float full = rig.peak (1, 0.2);
        rig.rack().moveExpressionPedal (50.0f);
        rig.play (0.3);
        const float half = rig.peak (1, 0.2);
        check (std::abs (full - 0.1f) < 0.003f && std::abs (half / full - 0.1768f) < 0.01f && rig.peak (0, 0.5) == 0.0f && rig.peak (2, 0.2) > 0.01f,
               "bass switch: the pedal brings the electric back over the bass (toe full, half way about -15 dB), the acoustic stays out ("
                 + juce::String (full, 3) + ", " + juce::String (half, 4) + ")");

        const auto pedalOf = [&] (int chain) { return rig.rack().chain (chain).model().slots[0].param ("pedal", 100.0f); };
        check (pedalOf (0) == 100.0f && std::abs (pedalOf (1) - 50.0f) < 0.01f,
               "bass switch: while it plays the pedal moves the electric's own volume pedal and leaves the muted acoustic's alone ("
                 + juce::String (pedalOf (0)) + ", " + juce::String (pedalOf (1)) + ")");

        rig.press (bass::bassSwitch);
        rig.play (0.5);
        check (! rig.rack().bassPlaying() && rig.peak (0, 0.3) > 0.01f && rig.peak (2, 0.3) == 0.0f,
               "bass switch: a second press puts the guitars back and the bass out (" + juce::String (rig.peak (0, 0.3), 4) + ", " + juce::String (rig.peak (2, 0.3), 5) + ")");
        check (rig.biggestStep (0, 0.5) < 0.02f && rig.biggestStep (2, 0.8) < 0.05f,
               "bass switch: and in and out of it there is no click on the guitars or the bass");
        check (std::abs (pedalOf (0) - 50.0f) < 0.01f && std::abs (rig.peak (1, 0.3) - 0.1f * 0.1768f) < 0.004f,
               "bass switch: after it the pedal is the blend again, where it was left");
    }

    // =========================================================================
    // A loop block that was played through the bass chain (Tom, 29 Dec 2026; LoopBlocks.h): lent to the chain, BASS not pressed
    // =========================================================================
    {
        auto lentOwner = std::make_unique<BassRig> (true), plainOwner = std::make_unique<BassRig> (true);
        auto& lent = *lentOwner;
        auto& plain = *plainOwner;
        lent.play (0.2);
        plain.play (0.2);

        std::vector<float> loop ((size_t) block, 0.0f);
        double phase = 0.0;
        const auto both = [&] (int blocks, bool lend, float& guitarOff, float& bassPeak)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (auto& v : loop)
                {
                    v = (float) (0.1 * std::sin (phase));
                    phase += twoPi * 82.4 / rate;
                }

                lent.rack().lendBass (lend ? loop.data() : nullptr);
                lent.rack().process (lent.inPtrs.data(), 16, block);
                plain.rack().process (plain.inPtrs.data(), 16, block);
                const auto* a = lent.rack().looperInputs (lent.inPtrs.data(), 16);
                const auto* p = plain.rack().looperInputs (plain.inPtrs.data(), 16);

                for (int i = 0; i < block; ++i)
                    guitarOff = juce::jmax (guitarOff, std::abs (a[6][i] - p[6][i]));

                bassPeak = juce::jmax (bassPeak, lent.rack().takeOutputPeak (2));
            }
        };

        float guitarOff = 0.0f, bassPeak = 0.0f, after = 0.0f, ignored = 0.0f;
        both (400, true, guitarOff, bassPeak);
        both (400, false, guitarOff, ignored);
        both (100, false, guitarOff, after);
        check (lent.rack().bassChainNow() == 2 && ! lent.rack().bassPlaying() && guitarOff == 0.0f && bassPeak > 0.01f && after < 1.0e-4f,
               "bass switch: a recorded loop lent to the bass chain is played by it with BASS not pressed, the acoustic untouched sample for sample, and the chain is silent again when it ends ("
                 + juce::String (bassPeak, 3) + ", then " + juce::String (after, 5) + ")");
    }

    // =========================================================================
    // Pressed with the pedal at the heel or half way: no blip of the electric at the press (W1, build 555)
    // =========================================================================
    for (const float at : { 0.0f, 50.0f })
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.rack().moveExpressionPedal (100.0f);
        rig.play (0.1);
        rig.rack().moveExpressionPedal (at);
        rig.play (0.3);
        const float before = rig.peak (1, 0.1);
        rig.press (bass::bassSwitch);
        rig.play (0.05);
        const float after = rig.peak (1, 0.05);
        check (after <= before * 1.02f + 1.0e-6f,
               "bass switch: pressed with the pedal at " + juce::String ((int) at) + ", the electric never comes up at the press (" + juce::String (before, 6)
               + " before, " + juce::String (after, 6) + " at the press)");
    }

    // =========================================================================
    // Pressed with the pedal half way: the electric is half way over the bass at once (Tom, 18 Dec 2026)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.rack().moveExpressionPedal (50.0f);
        rig.play (0.3);
        rig.press (bass::bassSwitch);
        rig.play (0.3);
        check (std::abs (rig.peak (1, 0.2) - 0.1f * 0.1768f) < 0.003f && rig.peak (0, 0.2) == 0.0f && rig.peak (2, 0.2) > 0.01f,
               "bass switch: pressed with the pedal half way, the electric starts half way over the bass (" + juce::String (rig.peak (1, 0.2), 4) + ")");
    }

    // =========================================================================
    // Let go at the heel: no reverb that filled unheard while the bass played (W1, build 550)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.rack().chain (1).setModel (fx::ChainModel::fromText ("slot=volume\nslot=plate\n"));
        rig.rack().moveExpressionPedal (100.0f);
        rig.play (0.5);
        rig.press (bass::bassSwitch);
        rig.play (0.5);
        const bool toeHeard = rig.peak (1, 0.2) > 0.02f;
        rig.rack().moveExpressionPedal (0.0f);          // heel: the bass alone; the electric's reverb rings out, as after any volume pedal
        rig.play (3.0);
        const bool heelQuiet = rig.peak (1, 0.5) < 1.0e-4f;
        const float before = rig.peak (1, 0.05);
        rig.press (bass::bassSwitch);                   // back to the guitars with the pedal at the heel: the electric stays silent
        rig.play (0.05);
        const float pop = rig.peak (1, 0.05);
        rig.play (0.5);
        check (toeHeard && heelQuiet && pop <= before * 1.01f + 1.0e-7f && rig.peak (1, 0.5) <= before * 1.01f + 1.0e-7f,
               "bass switch: let go with the pedal at the heel, the electric stays silent: nothing filled unheard comes back (peak "
               + juce::String (pop, 7) + ", " + juce::String (before, 7) + " before)");
    }

    // =========================================================================
    // Let go anywhere on the pedal: the electric carries straight on at its level, never swelling up for a moment (W1, build 567:
    // let go at the heel, a pop of -32 dB gone by 50 ms; the volume pedals came down over their own 30 ms while the level rose in 10)
    // =========================================================================
    for (const float at : { 0.8f, 10.0f, 50.0f, 90.0f })      // 0.8: a real pedal's heel, 1 of 127
    {
        for (const bool blendCurve : { false, true })
        {
            auto rigOwner = std::make_unique<BassRig> (true);
            auto& rig = *rigOwner;
            rig.rack().chain (1).setModel (fx::ChainModel::fromText (blendCurve ? "slot=volume\ncurve=1\nheel=-30\n" : "slot=volume\n"));
            rig.rack().moveExpressionPedal (100.0f);
            rig.play (0.3);
            rig.press (bass::bassSwitch);
            rig.play (0.3);
            rig.rack().moveExpressionPedal (at);
            rig.play (0.5);
            const float under = rig.peak (1, 0.1);
            rig.press (bass::bassSwitch);
            rig.play (0.06);
            const float letGo = rig.peak (1, 0.06);
            rig.play (0.3);
            const float after = rig.peak (1, 0.2);
            const float want = 0.1f * (float) fx::VolumePedal::gainFor (at, blendCurve ? -30.0 : -80.0, blendCurve);
            check (letGo <= juce::jmax (under, after) * 1.02f + 1.0e-7f && std::abs (under - want) <= want * 0.02f + 1.0e-7f && std::abs (after - want) <= want * 0.02f + 1.0e-7f,
                   "bass switch: let go with the pedal at " + juce::String (at, 1) + (blendCurve ? " (Blend travel, Min -30 dB)" : "")
                   + ", the electric carries on at its level, never louder for a moment (" + juce::String (under, 6) + " under the bass, "
                   + juce::String (letGo, 6) + " at the let-go, " + juce::String (after, 6) + " after)");
        }
    }

    // A real pedal's heel reads a hair above nothing: the electric's reverb that filled while the bass played still never comes back.
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.rack().chain (1).setModel (fx::ChainModel::fromText ("slot=volume\nslot=plate\n"));
        rig.rack().moveExpressionPedal (100.0f);
        rig.play (0.5);
        rig.press (bass::bassSwitch);
        rig.play (0.5);
        rig.rack().moveExpressionPedal (0.8f);
        rig.play (3.0);
        const float before = rig.peak (1, 0.05);
        rig.press (bass::bassSwitch);
        rig.play (0.05);
        const float pop = rig.peak (1, 0.05);
        check (pop <= before * 1.01f + 1.0e-6f, "bass switch: let go with a real pedal's heel (1 of 127), nothing filled unheard comes back (peak "
               + juce::String (pop, 7) + ", " + juce::String (before, 7) + " before)");
    }

    // =========================================================================
    // Tom's Bass chain hands its sound to the looper and the mixer on socket 9, which on the Scarlett is its Loopback (a copy of
    // OUT 1 and 2, heard as silence). The Loopback is silenced where the sockets come in, before the chains, so the Bass mixer
    // channel and the main mix hear the bass, live, and no warning says the channel hears nothing (W1, 18 Dec 2026).
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        auto r = rig.rack().routing (2);
        r.looperHears = 8;
        rig.rack().setRouting (2, r);
        rig.rack().chain (2).setModel (fx::ChainModel::fromText ("slot=bass9\n"));
        auto& mx = rig.engine.mixer();
        for (int c = 0; c < numMixChannels; ++c)
        {
            auto ch = mx.setup().channel[(size_t) c];
            ch.on = c == 4;
            ch.socket = c == 4 ? 8 : ch.socket;
            mx.setChannel (c, ch);
        }
        mx.setOn (true);
        inputs::setLiveLoopback (8);
        rig.press (bass::bassSwitch);
        rig.play (0.5);
        mx.takeChannelPeak (4);
        mx.takeOutputPeak (0, 0);
        rig.play (0.2);
        const float channel = mx.takeChannelPeak (4), main = mx.takeOutputPeak (0, 0);
        const bool warned = ! rig.engine.loopbackWarnings().isEmpty() || rig.engine.bassChannelWarning().isNotEmpty();
        auto off = mx.setup().channel[4];
        off.on = false;
        mx.setChannel (4, off);
        const auto offWarning = rig.engine.bassChannelWarning();
        inputs::setLiveLoopback (-1);
        check (offWarning.startsWith ("BASS switch:") && offWarning.contains ("socket") && offWarning.contains ("only in loops"),
               "bass switch: with the mixer channel where the bass plays switched off, the rig says the bass is heard only in loops (" + offWarning + ")");
        check (rig.rack().bassPlaying() && channel > 0.03f && main > 0.03f && ! warned,
               "bass switch: on a Scarlett the Bass chain on socket 9 (its Loopback) is heard live on the Bass channel and in the main mix ("
               + juce::String (channel, 3) + ", " + juce::String (main, 3) + "), and no warning says that channel hears nothing");
    }

    // The amp checks below play Tom's Dream '65 Break Up capture, as the app copies it on start.
    const auto modelsBefore = fx::NamAmp::modelFolder();
    const juce::TemporaryFile modelsDir;
    ampmodels::setUp (modelsDir.getFile());

    // =========================================================================
    // Tom's electric: the volume pedal in front of the amp model (W1, build 567: let go at the heel, the amp model played out the
    // last of the guitar it had been fed at full under the switch, -32 dB over 50 ms)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.rack().chain (1).setModel (fx::ChainModel::fromText ("slot=volume\nslot=amp\ntext.model=" + ampmodels::defaultName().toStdString() + "\n"));
        rig.rack().moveExpressionPedal (100.0f);
        rig.play (0.5);
        const bool ampPlays = rig.peak (1, 0.2) > 0.01f && rig.rack().chain (1).effect ((int) rig.rack().chain (1).model().slots.size() - 1)->status().find ("Break Up") != std::string::npos;
        if (! ampPlays) check (false, "amp status: " + juce::String (rig.rack().chain (1).effect ((int) rig.rack().chain (1).model().slots.size() - 1)->status()));
        rig.press (bass::bassSwitch);
        rig.play (0.5);
        rig.rack().moveExpressionPedal (0.0f);
        rig.play (1.0);
        const float before = rig.peak (1, 0.05);
        rig.press (bass::bassSwitch);
        rig.play (0.1);
        const float pop = rig.peak (1, 0.1);
        check (ampPlays && pop <= before * 1.01f + 1.0e-6f,
               "bass switch: let go at the heel with an amp model after the volume pedal, the amp plays out nothing it was fed unheard (peak "
               + juce::String (pop, 7) + ", " + juce::String (before, 7) + " before)");
    }

    // A chain with an amp model switched off while the guitar plays, then on after the guitar has stopped: nothing of the old guitar.
    {
        auto rigOwner = std::make_unique<BassRig> (false);
        auto& rig = *rigOwner;
        rig.rack().chain (1).setModel (fx::ChainModel::fromText ("slot=amp\ntext.model=" + ampmodels::defaultName().toStdString() + "\n"));
        rig.play (0.5);
        const bool ampPlays = rig.peak (1, 0.2) > 0.01f && rig.rack().chain (1).effect ((int) rig.rack().chain (1).model().slots.size() - 1)->status().find ("Break Up") != std::string::npos;
        if (! ampPlays) check (false, "amp status: " + juce::String (rig.rack().chain (1).effect ((int) rig.rack().chain (1).model().slots.size() - 1)->status()));
        rig.setChainOn (1, false);
        rig.play (0.05);
        rig.electricLevel = 0.0f;
        rig.play (0.5);
        rig.setChainOn (1, true);
        rig.play (0.1);
        const float back = rig.peak (1, 0.1);
        check (ampPlays && back < 1.0e-4f,
               "chain off and on: an amp model switched off mid-note and on again after the guitar stopped plays nothing of the old note (peak "
               + juce::String (back, 7) + ")");
    }

    if (! modelsBefore.empty())
        fx::NamAmp::setModelFolder (modelsBefore);
    modelsDir.getFile().deleteRecursively();

    // =========================================================================
    // A chain switched off is silent: no bare socket to the looper or the mixer (Tom, 18 Dec 2026)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        rig.play (0.3);
        const bool fedBefore = rig.feedPeak (0, 0.2) > 0.05f && rig.feedPeak (1, 0.2) > 0.05f;

        rig.setChainOn (0, false);
        rig.play (0.3);
        check (fedBefore && rig.peak (0, 0.2) == 0.0f && rig.feedPeak (0, 0.2) == 0.0f && rig.biggestStep (0, 0.3) < 0.02f,
               "chain off: the acoustic switched off is silent on its return AND to the looper and the mixer, gliding out with no click");

        rig.setChainOn (1, false);                     // the electric off too, and the bass chain on its socket is off
        rig.play (0.3);
        check (rig.feedPeak (1, 0.2) == 0.0f, "chain off: with every chain on a socket off, that socket is silent to the looper and the mixer");

        rig.press (bass::bassSwitch);
        rig.play (0.3);
        check (rig.feedPeak (1, 0.2) > 0.005f, "chain off: the bass chain playing on the same socket is what the looper and the mixer get");
        rig.press (bass::bassSwitch);

        rig.setChainOn (0, true);
        rig.setChainOn (1, true);
        rig.play (0.3);
        check (rig.peak (0, 0.2) > 0.05f && rig.feedPeak (0, 0.2) > 0.05f && rig.feedPeak (1, 0.2) > 0.05f && rig.biggestStep (0, 0.3) < 0.02f,
               "chain off: switched on again, it glides back in with no click");
    }

    // =========================================================================
    // The bass chain switched on by hand is heard, and changes nothing for the guitars (Tom, 19 Dec 2026)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        {
            // Tom's layout: the bass chain hands its sound to the looper and the mixer on a socket of its own (socket 9), so it
            // never takes the electric's place there.
            auto r = rig.rack().routing (2);
            r.looperHears = 8;
            rig.rack().setRouting (2, r);
        }
        rig.play (0.5);
        const float acoustic = rig.peak (0, 0.2), electric = rig.peak (1, 0.2), vocal = rig.peak (3, 0.2);
        const float feedA = rig.feedPeak (0, 0.2), feedE = rig.feedPeak (1, 0.2);
        const bool silentBefore = rig.peak (2, 0.2) == 0.0f;

        rig.setChainOn (2, true);
        rig.play (0.5);
        const auto same = [] (float a, float b) { return std::abs (a - b) < 1.0e-5f; };
        check (silentBefore && rig.peak (2, 0.2) > 0.005f && ! rig.rack().bassPlaying(),
               "bass switch: the bass chain switched on by hand is heard without a press of BASS");
        check (same (rig.peak (0, 0.2), acoustic) && same (rig.peak (1, 0.2), electric) && same (rig.peak (3, 0.2), vocal)
                 && same (rig.feedPeak (0, 0.2), feedA) && same (rig.feedPeak (1, 0.2), feedE),
               "bass switch: the bass chain switched on by hand changes nothing for the guitars, the vocal, the looper or the mixer");
        check (rig.rack().reportText().contains ("switched on by hand"), "bass switch: the report says when the bass chain is switched on by hand");

        rig.press (bass::bassSwitch);
        rig.play (0.3);
        const bool playing = rig.rack().bassPlaying() && rig.peak (2, 0.2) > 0.005f && rig.peak (0, 0.2) == 0.0f;
        rig.press (bass::bassSwitch);
        rig.play (0.3);
        check (playing && rig.peak (2, 0.2) > 0.005f && same (rig.peak (0, 0.2), acoustic),
               "bass switch: with the bass chain on by hand BASS still mutes the guitars, and let go the guitars come back and the bass stays");

        rig.setChainOn (2, false);
        rig.play (0.3);
        check (rig.peak (2, 0.2) == 0.0f && rig.biggestStep (2, 0.3) < 0.02f && ! rig.rack().reportText().contains ("switched on by hand"),
               "bass switch: the bass chain switched off again goes silent with no click");
    }

    // =========================================================================
    // A song's own CTL3 rows rest while the switch is on, and work again when it is off
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rig = *rigOwner;
        auto& rack = rig.rack();
        rack.setPedalAssign (0, { bass::bassSwitch, 0, 1 });       // the old way: CTL3 = chain 1 on/off
        rig.press (bass::bassSwitch);
        check (rack.bassPlaying() && rack.routing (0).on && rack.pedalUse (bass::bassSwitch).startsWith ("BASS") && rack.pedalText().contains ("resting"),
               "bass switch: a song's own row on CTL3 rests while SW 7 is the BASS switch, and the report says so");
        rig.press (bass::bassSwitch);

        auto s = rack.bassSetup();
        s.on = false;
        rack.setBassSetup (s);
        rig.press (bass::bassSwitch);
        check (! rack.bassPlaying() && ! rack.routing (0).on, "bass switch: switched off, CTL3 does the song's own job again");
        rig.press (bass::bassSwitch);
        rack.setPedalAssign (0, {});
    }

    // =========================================================================
    // Saved and read back; Tom's old way (bass chain on, guitars off) put back once
    // =========================================================================
    {
        auto rigOwner = std::make_unique<BassRig> (true);
        auto& rack = rigOwner->rack();
        bass::Setup s;
        s.on = true;
        s.bassChain = 2;
        s.blendChain = 0;
        rack.setBassSetup (s);
        const auto text = rack.stateText();

        auto otherOwner = std::make_unique<BassRig> (false);
        otherOwner->rack().loadStateText (text);
        const auto back = otherOwner->rack().bassSetup();
        check (text.contains ("bass.switch=1") && back.on && back.bassChain == 2 && back.blendChain == 0 && ! otherOwner->rack().bassPlaying(),
               "bass switch: its set-up is kept in the effects' memory file and comes back (never playing at a start)");

        // A memory file from before the switch, left with the old CTL3 job pressed: bass on, acoustic and electric off.
        juce::StringArray lines;
        lines.addLines (text);
        juce::StringArray old;
        for (const auto& l : lines)
            if (! l.startsWith ("bass."))
                old.add (l);
        auto oldOwner = std::make_unique<BassRig> (true);
        auto& oldRack = oldOwner->rack();
        oldRack.loadStateText (old.joinIntoString ("\n"));
        for (int c = 0; c < 4; ++c)
        {
            auto r = oldRack.routing (c);
            r.on = c == 2 || c == 3;
            oldRack.setRouting (c, r);
        }
        oldRack.loadStateText (oldRack.stateText().replace ("bass.switch=1", "x.y=1").replace ("bass.chain=", "x.c=").replace ("bass.blend=", "x.b="));
        check (oldRack.bassSetup().on && oldRack.routing (0).on && oldRack.routing (1).on && ! oldRack.routing (2).on,
               "bass switch: the first start with it puts Tom's old CTL3 job back (guitars on, bass chain off), so SW 7 starts from guitars");
        check (rack.reportText().contains ("BASS SWITCH"), "bass switch: the report has its part");
    }

    // =========================================================================
    // The looper's safety check
    // =========================================================================
    {
        bool builtInClean = true;
        juce::String flagged;
        for (int i = 0; i < numBuiltInSongs(); ++i)
            if (const auto d = layout::dangers (builtInSong (i)); ! d.empty())
            {
                builtInClean = false;
                flagged << builtInSong (i).title() << ": " << d[0].words << " ";
            }
        check (builtInClean, "safety check: none of the built-in songs (Tom's RC-600 memories) has a way to get stuck " + flagged);

        auto s = emptySong ("Stuck");
        check (layout::dangers (s).empty(), "safety check: an empty layout is safe");

        s.bank[0][0] = 1;                                      // T1 REC/PLAY1: record and play, nothing stops it
        check (hasKey (layout::dangers (s), "stop 1"), "safety check: a track that can be recorded but never stopped is found");

        s.bank[0][1] = 8;                                      // T1 STOP1
        check (layout::dangers (s).empty(), "safety check: a Stop switch for that track makes it safe");
        check (hasKey (layout::dangers (s, 1u << 1), "stop 1"), "safety check: and the stop switch given to the effects takes the way out away again");

        s.bank[0][1] = 186;                                    // ALL START/STOP
        check (layout::dangers (s).empty(), "safety check: All start/stop is a way out for every track");

        s.bank[0][8] = 193;                                    // bank toggle in bank 1 only
        check (hasKey (layout::dangers (s), "bank"), "safety check: Bank 2 with no way back to Bank 1 is found");
        s.bank[1][8] = 193;
        check (! hasKey (layout::dangers (s), "bank"), "safety check: a bank switch in Bank 2 too makes it safe");

        // FX switches by the looper's bank (27 Dec 2026) met the safety check (28 Dec 2026): the bank switch itself, given an
        // effect job in Bank 2 only, goes to Bank 2 and never comes back. One list of taken switches for both banks hid it.
        {
            const std::vector<EffectsRack::PedalAssign> inBank2Only { { 8, 0, 1, EffectsRack::bankOwn } };
            const layout::Taken taken { EffectsRack::switchesTakenBy (inBank2Only, 0), EffectsRack::switchesTakenBy (inBank2Only, 1) };
            const auto fresh = layout::newDangers (s, {}, s, taken);
            check (taken.bank1 == 0 && taken.bank2 == (1u << 8) && hasKey (layout::dangers (s, taken), "bank")
                     && fresh.size() == 1 && fresh[0].key == "bank" && layout::refusal (fresh).startsWith ("Not allowed:"),
                   "safety check: the bank switch given an effect job in Bank 2 only leaves no way back to Bank 1, and is refused");

            const std::vector<EffectsRack::PedalAssign> freeInBank2 { { 8, 0, 1 }, { 8, 0, EffectsRack::actionFree, EffectsRack::bankOwn } };
            const layout::Taken other { EffectsRack::switchesTakenBy (freeInBank2, 0), EffectsRack::switchesTakenBy (freeInBank2, 1) };
            check (other.bank1 == (1u << 8) && other.bank2 == 0 && ! hasKey (layout::dangers (s, other), "bank")
                     && ! hasKey (layout::dangers (s, 1u << 8), "bank"),
                   "safety check: a bank switch the effects hold in Bank 1 never reaches Bank 2, so there is nothing to come back from");

            const std::vector<EffectsRack::PedalAssign> elsewhere { { 3, 0, 1, EffectsRack::bankOwn } };
            check (layout::newDangers (s, {}, s, { EffectsRack::switchesTakenBy (elsewhere, 0), EffectsRack::switchesTakenBy (elsewhere, 1) }).empty(),
                   "safety check: an effect job in Bank 2 on a switch that is no way out is allowed");
        }

        auto looped = emptySong ("Circle");
        looped.bank[0][0] = 186;
        looped.assign[0].source = LoopAssign::Source::trackPlayStop;
        looped.assign[0].sourceTrack = 0;
        looped.assign[0].action = LoopAction::playStop;
        looped.assign[0].targetTrack = 1;
        check (layout::dangers (looped).empty(), "safety check: one combo from track 1 to track 2 is fine");
        looped.assign[1] = looped.assign[0];
        looped.assign[1].sourceTrack = 1;
        looped.assign[1].targetTrack = 0;
        const auto circle = layout::dangers (looped);
        check (hasKey (circle, "links"), "safety check: two combos that set each other off round a circle are found");

        const auto fresh = layout::newDangers (s, 0, looped, 0);
        check (fresh.size() == 1 && fresh[0].key == "links" && layout::refusal (fresh).startsWith ("Not allowed:"),
               "safety check: only a new danger is refused, and the pop-up's words start 'Not allowed:'");
        check (layout::newDangers (looped, 0, looped, 0).empty(), "safety check: a song that already has a danger can still be changed in other ways (nothing new)");
    }

    // =========================================================================
    // The next song while loops play
    // =========================================================================
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test next song");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();
        songDir.getChildFile ("First.txt").replaceWithText ("program = 1\n");
        songDir.getChildFile ("Second.txt").replaceWithText ("program = 2\n");
        songDir.getChildFile ("Third.txt").replaceWithText ("program = 3\n");

        AudioEngine engine;
        engine.openSimulated (rate, block, 16, 16);
        engine.effects().setEnabled (true);
        SongBook book (engine, songDir, presetDir);

        std::vector<std::vector<float>> ins (16, std::vector<float> ((size_t) block, 0.0f)), outs (16, std::vector<float> ((size_t) block, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        juce::int64 t = 0;
        const auto run = [&] (double seconds)
        {
            for (int b = 0; b < (int) (seconds * rate / block); ++b)
            {
                for (auto& v : ins)
                    for (int i = 0; i < block; ++i)
                        v[(size_t) i] = (float) (0.1 * std::sin (twoPi * 220.0 * (double) (t + i) / rate));
                t += block;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);
            }
        };
        const auto tap = [&] (int sw)
        {
            PedalEvent e;
            e.kind = PedalEvent::Kind::down;
            e.sw = sw;
            engine.looper().pedal (e);
            run (0.01);
            e.kind = PedalEvent::Kind::up;
            engine.looper().pedal (e);
            run (0.01);
        };

        const auto where = [&]
        {
            juce::String w;
            w << "at " << book.currentIndex() << ", waiting " << book.waitingIndex() << ", tracks";
            for (const auto& tr : engine.looper().snapshot().track)
                w << " " << (int) tr.state;
            return w;
        };
        const int first = book.entryNamed ("First"), second = book.entryNamed ("Second"), third = book.entryNamed ("Third");
        book.choose (first, "test");
        check (book.currentIndex() == first && book.waitingIndex() < 0, "next song: with no loops going a song loads at once, as before");

        tap (0);
        run (2.0);
        tap (0);
        run (0.5);
        check (book.loopsGoing(), "next song: a loop is playing");

        book.choose (second, "test");
        check (book.currentIndex() == first && book.waitingIndex() == second && book.statusLine().isNotEmpty() && book.reportText().contains ("Next song while loops play"),
               "next song: picked while a loop plays, the song waits and the loop plays on");

        book.choose (first, "test");
        check (book.waitingIndex() < 0 && book.currentIndex() == first, "next song: picking the song that is loaded takes the wait back");

        book.choose (second, "test");
        run (0.5);
        book.tickWaiting();
        check (book.currentIndex() == first && book.waitingIndex() == second, "next song: half way round the loop it is still waiting");

        run (2.5);
        book.tickWaiting();
        run (0.05);
        check (book.currentIndex() == second && book.waitingIndex() < 0 && ! engine.looper().holdsAnything(),
               "next song: at the end of the longest loop everything has stopped and the new song is loaded fresh (" + where() + ")");

        tap (0);
        run (2.0);
        tap (0);
        run (0.3);
        book.choose (third, "test");
        book.loadWaitingNow();
        run (0.05);
        check (book.currentIndex() == third && book.waitingIndex() < 0, "next song: Now loads the waiting song at once");

        book.programChange (1, "test");
        check (book.currentIndex() == first, "next song: a program change with no loops going loads at once (" + where() + ", first " + juce::String (first) + ")");
        root.deleteRecursively();
    }
}

} // namespace gigrig
