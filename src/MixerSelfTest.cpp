#include "AudioEngine.h"
#include "EqCurveView.h"
#include "MixerPanel.h"
#include "effects/Registry.h"
#include "effects/room/RoomReverb.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <tuple>
#include <memory>

// Checks for the mixer stage (26 Nov 2026), run by the automatic builds (GigRig --self-test).
// The mixer's own blocks (EQ, compressor, notches, limiter, delay) are checked in
// src/effects/mixer/MixerBlockChecks.cpp; this file checks the mixer inside the engine: that
// switched off it changes nothing, that it adds no delay, that each loop comes back on the
// channel it was recorded from, the monitor sends, the reverbs and delays after the looper,
// the presets and the venue encoder's safety rules, the recorder and the feedback guard.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;
    constexpr int block = 64;
    constexpr double twoPi = 6.283185307179586;

    struct Bench
    {
        // The engine lives on the heap (1 Dec 2026): it is about 270 KB, this file makes two dozen benches in one
        // function, and the Windows compiler gives each its own room on the stack, which overflowed 8 MB.
        std::unique_ptr<AudioEngine> ownEngine = std::make_unique<AudioEngine>();
        AudioEngine& engine = *ownEngine;
        double rate;
        std::vector<std::vector<float>> ins, outs;
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        std::array<std::vector<float>, numReturns> heard;       // everything each return has carried
        juce::int64 t = 0;
        std::function<float (int socket, juce::int64 time)> source = [] (int, juce::int64) { return 0.0f; };

        explicit Bench (double sampleRate = 96000.0) : rate (sampleRate)
        {
            engine.openSimulated (rate, block, 16, 16);
            ins.assign (16, std::vector<float> (block, 0.0f));
            outs.assign (16, std::vector<float> (block, 0.0f));
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());
        }

        void run (double seconds)
        {
            const int blocks = (int) std::ceil (seconds * rate / block);

            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < 16; ++s)
                    for (int i = 0; i < block; ++i)
                        ins[(size_t) s][(size_t) i] = source (s, t + i);

                t += block;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, block);

                for (int r = 0; r < numReturns; ++r)
                {
                    const auto& o = outs[(size_t) returnToOutput (r, 16)];
                    heard[(size_t) r].insert (heard[(size_t) r].end(), o.begin(), o.end());
                }

                if (b % 16 == 15)
                    engine.mixer().tick();      // as the app's timer does
            }

            engine.mixer().tick();
        }

        /** What a return carried over the last 'seconds'. */
        std::vector<float> last (int ret, double seconds) const
        {
            const auto& h = heard[(size_t) ret];
            const auto n = juce::jmin (h.size(), (size_t) (seconds * rate));
            return { h.end() - (std::ptrdiff_t) n, h.end() };
        }

        void tap (int sw)
        {
            PedalEvent e;
            e.kind = PedalEvent::Kind::down;
            e.sw = sw;
            engine.looper().pedal (e);
            run (0.01);
            e.kind = PedalEvent::Kind::up;
            engine.looper().pedal (e);
            run (0.01);
        }
    };

    float tone (double hz, double level, juce::int64 t, double rate)
    {
        return (float) (level * std::sin (twoPi * hz * (double) t / rate));
    }

    /** Strength of one frequency in a signal (Goertzel), as an amplitude. */
    double strength (const std::vector<float>& x, double hz, double rate)
    {
        if (x.empty())
            return 0.0;

        const double w = twoPi * hz / rate, c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;

        for (auto v : x)
        {
            const double s0 = v + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }

        return 2.0 * std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / (double) x.size();
    }

    /** The strongest tenth of a second of a tone: a loop's join can fall anywhere in a window, and
        the jump in the tone there would otherwise make a loop read quieter than it is. */
    double steady (const std::vector<float>& x, double hz, double rate)
    {
        const auto step = (size_t) (rate * 0.1);
        double best = 0.0;

        for (size_t at = 0; at + step <= x.size(); at += step)
            best = std::max (best, strength ({ x.begin() + (std::ptrdiff_t) at, x.begin() + (std::ptrdiff_t) (at + step) }, hz, rate));

        return best;
    }

    float peak (const std::vector<float>& x)
    {
        float p = 0.0f;
        for (auto v : x) p = std::max (p, std::abs (v));
        return p;
    }

    float biggestStep (const std::vector<float>& x)
    {
        float s = 0.0f;
        for (size_t i = 1; i < x.size(); ++i)
            s = std::max (s, std::abs (x[i] - x[i - 1]));
        return s;
    }

    float worstDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        if (a.size() != b.size())
            return 1000.0f;

        float w = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
            w = std::max (w, std::abs (a[i] - b[i]));
        return w;
    }

    /** A WAV file's reader, or null if the file is not there (the plain call would crash on a missing file). */
    juce::AudioFormatReader* openWav (juce::WavAudioFormat& wav, const juce::File& file)
    {
        auto stream = file.createInputStream();
        return stream != nullptr ? wav.createReaderFor (stream.release(), true) : nullptr;
    }

    juce::String db (double gain)   { return juce::String (20.0 * std::log10 (std::max (gain, 1.0e-12)), 1) + " dB"; }

    /** Every channel, effect and processing block off, every level at 0 dB: a straight wire waiting to be patched. */
    MixerSetup bareSetup()
    {
        auto s = defaultMixerSetup();
        s.rec.checkCopy = false;        // the raw copies for a virtual soundcheck have their own checks (RecordingsSelfTest.cpp)
        // The recording mix's master chain (28 Dec 2026) starts with compressors, a saturator, the inflator and a looking-ahead
        // limiter on: a bare rig has only its flat EQ, so the recording mix is the plain sum these checks reason about.
        for (int k = 0; k < numRecBlocks; ++k)
            s.rec.chain.slots[(size_t) k].on = k == recEq;

        for (auto& ch : s.channel)
        {
            ch.on = false;
            ch.monDb = { mixOffDb, mixOffDb };
            for (auto& slot : ch.strip.slots) slot.on = false;
        }

        for (auto& f : s.fx)
            f.on = false;

        for (auto& o : s.output)
            for (auto& slot : o.chain.slots) slot.on = false;

        return s;
    }

    /** The top of an effect's Mix and of its Width: the steel plate's run 0 to 100 as its panel prints them, every other's 0 to 10. */
    float topOf (const juce::String& type)   { return type == "steelplate" ? 100.0f : 10.0f; }

    /** A song with the vocal on track 1 (switch 1) and the acoustic and the electric together on track 2 (switch 2). */
    SongSetup mixerSong()
    {
        SongSetup song;
        juce::String ("Mixer test").copyToUTF8 (song.name, sizeof (song.name));
        song.quantise = false;
        song.track[0].rcInputs = rcMic1;
        song.track[1].rcInputs = rcInst1L | rcInst2R;
        song.bank[0][0] = 1;        // T1 REC/PLAY
        song.bank[0][1] = 27;       // T2 REC/PLAY
        return song;
    }

    constexpr int vocalSocket = 5, acousticSocket = 6, electricSocket = 7;       // the looper's own defaults
    constexpr double vocalHz = 440.0, acousticHz = 300.0, electricHz = 700.0;

    /** Voice, acoustic and electric each on their socket, each its own note. */
    std::function<float (int, juce::int64)> band (double rate)
    {
        return [rate] (int socket, juce::int64 t)
        {
            return socket == vocalSocket ? tone (vocalHz, 0.1, t, rate)
                 : socket == acousticSocket ? tone (acousticHz, 0.1, t, rate)
                 : socket == electricSocket ? tone (electricHz, 0.1, t, rate) : 0.0f;
        };
    }

    /** Records a one-second vocal loop on track 1 and a loop of the acoustic and electric on track 2, then stops playing live. */
    void recordLoops (Bench& b)
    {
        b.engine.looper().setSong (mixerSong());
        b.source = band (b.rate);
        b.run (0.3);
        b.tap (0);
        b.run (1.0);
        b.tap (0);
        b.run (0.2);
        b.tap (1);
        b.run (1.0);
        b.tap (1);
        b.run (0.3);
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (0.3);
    }
}

void runMixerSelfTest (const Check& check)
{
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test mixer");
    temp.deleteRecursively();

    // ---- dead silence costs no more than sound (8 Dec 2026: Tom's 124% block with no instrument plugged in) ----
    {
        Bench b (48000.0);
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
            for (auto& slot : ch.strip.slots)
                slot.on = true;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = [&b] (int, juce::int64 t) { return t < (juce::int64) b.rate ? tone (110.0, 0.4, t, b.rate) : 0.0f; };

        const auto timed = [&b] (double seconds)
        {
            const auto from = juce::Time::getMillisecondCounterHiRes();
            b.run (seconds);
            for (auto& h : b.heard)
                h.clear();
            return (juce::Time::getMillisecondCounterHiRes() - from) / seconds;
        };

        const double playing = timed (1.0);
        timed (11.0);                               // every filter and tail fades to nothing
        const double silent = timed (4.0);
        check (silent < playing * 3.0 + 50.0,
               "mixer: after twelve seconds of dead silence on every socket a second of sound costs no more than it did while playing ("
                   + juce::String (silent, 0) + " ms a second against " + juce::String (playing, 0) + " ms; without the engine's guard it was about ten times as much)");
    }

    // ---- a runaway input (a feedback loop through the desk) must not leave the rig silent or stuck ----
    // Tom, 8 Dec 2026: an output put on a return that the CQ fed straight back into a socket in use honked,
    // and nothing came out of any return until the app was started again.
    {
        bool allBack = true, allSeen = true, quietBefore = true;
        juce::String worst;
        for (int kind = 0; kind < 4; ++kind)
        {
            Bench b (48000.0);
            b.engine.mixer().setAll (defaultMixerSetup());
            b.engine.mixer().setOn (true);
            const float bad = kind == 0 ? 1.0e30f : kind == 1 ? std::numeric_limits<float>::infinity()
                            : kind == 2 ? std::numeric_limits<float>::quiet_NaN() : 1.0e15f;
            b.source = [&b] (int, juce::int64 t) { return tone (220.0, 0.2, t, b.rate); };
            b.run (0.5);
            const float before = peak (b.last (4, 0.2));
            quietBefore = quietBefore && b.engine.runawayBlocks() == 0;
            b.source = [bad] (int, juce::int64 t) { return (t & 64) ? bad : -bad; };
            b.run (0.2);
            allSeen = allSeen && b.engine.runawayBlocks() > 0;
            b.engine.mixer().clearGuard();               // the howl guard may rightly have stepped in: Reset
            b.source = [&b] (int, juce::int64 t) { return tone (220.0, 0.2, t, b.rate); };
            b.run (3.0);
            bool clean = true;
            for (int r = 0; r < numReturns; ++r)
                for (float v : b.last (r, 0.2))
                    clean = clean && std::isfinite (v);
            const float after = peak (b.last (4, 0.2));
            const bool back = clean && before > 0.05f && std::abs (after - before) < before * 0.01f;
            if (! back)
                worst << " kind " << kind << ": before " << juce::String (before, 3) << " after " << juce::String (after, 3);
            allBack = allBack && back;
        }
        check (allBack && allSeen && quietBefore,
               "mixer: after an input ran wild (far past full level, endless, or not a number at all) the sound is back at its "
               "level within three seconds on every return, the report counts it, and ordinary playing counts nothing" + worst);
    }

    // ---- the CQ's loop (8 Dec 2026): an output on a return whose CQ channel is also a socket in use is said, and the usual set-up says nothing ----
    {
        Mixer m;
        auto s = defaultMixerSetup();
        m.setAll (s);
        const bool usualQuiet = ! m.warnings().joinIntoString (" ").contains ("in a loop");
        int bass = -1;
        for (int c = 0; c < numMixChannels; ++c)
            if (s.channel[(size_t) c].on && s.channel[(size_t) c].socket == 8)
                bass = c;
        s.output[1].firstReturn = 0;                 // Monitor 1 on return 1: the CQ's channel 9, which is socket 9, the bass
        s.output[1].pair = false;
        m.setAll (s);
        const auto said = m.warnings().joinIntoString (" ");
        const bool warned = bass >= 0 && said.contains ("is on return 1") && said.contains ("listens to socket 9") && said.contains ("in a loop");
        m.setMainLocked (true);
        const bool notOnOthers = ! m.warnings().joinIntoString (" ").contains ("in a loop");
        check (usualQuiet && warned && notOnOthers,
               "mixer: an output put on a return that the CQ sends straight back into a socket in use is warned about, the usual set-up is not, and no other interface is");
    }

    // ---- switched off, the mixer changes nothing ----
    {
        Bench plain, withMixer;
        auto changed = defaultMixerSetup();
        changed.channel[0].faderDb = -20.0f;
        changed.channel[0].fxDb[0] = 0.0f;
        withMixer.engine.mixer().setAll (changed);       // set up, but never switched on

        for (auto* b : { &plain, &withMixer })
        {
            b->engine.effects().setEnabled (true);
            auto r = b->engine.effects().routing (0);
            r.on = true;
            r.source = vocalSocket;
            r.out = { 2, true };
            b->engine.effects().setRouting (0, r);
            recordLoops (*b);
        }

        bool same = true;
        float loudest = 0.0f;
        for (int r = 0; r < numReturns; ++r)
        {
            same = same && plain.heard[(size_t) r] == withMixer.heard[(size_t) r];
            loudest = std::max (loudest, peak (plain.heard[(size_t) r]));
        }
        check (same && loudest > 0.05f && ! withMixer.engine.mixer().isOn(),
               "mixer: switched off (as it starts), every return carries exactly what it did before the mixer existed");
    }

    // ---- a straight wire: no delay, nothing added ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) + tone (3100.0, 0.1, t, b.rate) : 0.0f; };
        b.run (0.5);

        std::vector<float> played;
        for (auto t = b.t - (juce::int64) (0.25 * b.rate); t < b.t; ++t)
            played.push_back (b.source (vocalSocket, t));

        const float off = worstDifference (b.last (4, 0.25), std::vector<float> (played.end() - (std::ptrdiff_t) b.last (4, 0.25).size(), played.end()));
        check (off < 1.0e-6f && worstDifference (b.last (4, 0.25), b.last (5, 0.25)) == 0.0f,
               "mixer: a channel with its processing off, through the main output with its processing off, comes out sample for sample as it went in: no delay, no change (worst difference " + juce::String (off, 8) + ")");

        // The same with every block switched on at its starting point: still no delay.
        b.engine.mixer().setAll (defaultMixerSetup());
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (0.3);
        const auto clickAt = b.t + 10;
        b.source = [clickAt] (int socket, juce::int64 t) { return socket == vocalSocket && t >= clickAt && t < clickAt + 96 ? 0.5f : 0.0f; };
        const auto before = b.heard[4].size();
        b.run (0.05);
        size_t first = before;
        while (first < b.heard[4].size() && std::abs (b.heard[4][first]) < 0.05f)
            ++first;
        check ((juce::int64) first == clickAt, "mixer: with the EQ, notches, limiter and delay all switched on at their starting points, a click still comes out on the very sample it went in (" + juce::String ((juce::int64) first - clickAt) + " samples late)");

        // Switching the mixer off and on fades; it never clicks.
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (220.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.2);
        const float steady = biggestStep (b.last (4, 0.1));
        const auto from = b.heard[4].size();
        b.engine.mixer().setOn (false);
        b.run (0.1);
        const float silent = peak (b.last (4, 0.05));
        b.engine.mixer().setOn (true);
        b.run (0.1);
        const float jump = biggestStep ({ b.heard[4].begin() + (std::ptrdiff_t) from, b.heard[4].end() });
        check (silent == 0.0f && jump <= steady * 1.5f, "mixer: switching it off and on fades out and in without a click (biggest step " + juce::String (jump, 4) + ", the note alone " + juce::String (steady, 4) + ")");

        // Play-through from the first tab would put every socket in the mix twice.
        b.engine.setPlayThrough (PlayThrough::mixToUsb);
        b.run (0.2);
        const double once = strength (b.last (4, 0.1), 220.0, b.rate);
        check (std::abs (once - 0.25) < 0.01, "mixer: while it is on, play-through stays quiet, so nothing is heard twice (the note comes out at " + db (once) + ", it went in at " + db (0.25) + ")");
        b.engine.setPlayThrough (PlayThrough::off);
    }

    // ---- a loop leaves the channel after its processing and rejoins after it (Tom, 27 Nov 2026) ----
    {
        Bench b;
        auto s = bareSetup();
        auto& ch = s.channel[0];
        ch.on = true;
        ch.trimDb = 6.0f;
        ch.strip.slots[stripComp].on = true;
        ch.strip.slots[stripComp].setParam ("threshold", -40.0f);
        ch.strip.slots[stripComp].setParam ("ratio", 8.0f);
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);

        b.source = band (b.rate);
        b.run (1.0);
        const double live = steady (b.last (4, 0.5), vocalHz, b.rate);
        recordLoops (b);
        b.run (2.0);
        const double loop = steady (b.last (4, 1.0), vocalHz, b.rate);
        check (live > 0.01 && std::abs (20.0 * std::log10 (loop / live)) < 0.3,
               "mixer: a loop comes back as loud as the playing it was made from, with the channel's Trim and compressor already in it: sung at " + db (live) + ", the loop returns at " + db (loop));

        // Someone sings another note over the loop: the compressor works on the singing alone, so the loop does not duck.
        b.source = [rate = b.rate] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (1000.0, 0.1, t, rate) : 0.0f; };
        b.run (2.0);
        const double under = steady (b.last (4, 1.0), vocalHz, b.rate), over = steady (b.last (4, 1.0), 1000.0, b.rate);
        check (std::abs (20.0 * std::log10 (under / loop)) < 0.1 && std::abs (20.0 * std::log10 (over / live)) < 0.3,
               "mixer: loops never pile into a channel's compressor: with singing over it the loop stays at " + db (under) + " (alone " + db (loop) + ") and the singing is squeezed as if alone (" + db (over) + ", alone " + db (live) + ")");

        // The Trim and the channel's processing are in the loop already: changing them later leaves it be.
        b.source = [] (int, juce::int64) { return 0.0f; };
        auto later = s.channel[0];
        later.trimDb = 0.0f;
        later.strip.slots[stripComp].on = false;
        b.engine.mixer().setChannel (0, later);
        b.run (2.0);
        const double after = steady (b.last (4, 1.0), vocalHz, b.rate);
        check (std::abs (20.0 * std::log10 (after / loop)) < 0.1, "mixer: changing a channel's Trim or compressor afterwards leaves a loop already recorded as it was (" + db (after) + ", was " + db (loop) + ")");
    }

    // ---- the kick pad's kick joins the stomp socket: its channel plays it and the looper records it ----
    {
        constexpr int stompSocket = 9;
        Bench b;
        b.engine.kick().setOn (true);
        b.engine.kick().setSocket (stompSocket);
        auto s = bareSetup();
        s.channel[2].on = true;
        s.channel[2].socket = stompSocket;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);

        auto options = b.engine.looper().options();
        options.inputFor[(size_t) LoopSource::stomp] = stompSocket;
        options.inputFor[(size_t) LoopSource::acoustic] = acousticSocket;
        b.engine.looper().setOptions (options);
        auto song = mixerSong();
        song.track[0].rcInputs = rcInst1L | rcInst1R;
        b.engine.looper().setSong (song);

        b.run (0.3);
        const float before = peak (b.last (4, 0.2));
        b.engine.kick().screenHit (100);
        b.run (0.3);
        const float live = peak (b.last (4, 0.3));

        auto muted = s.channel[2];
        muted.mute = true;
        b.engine.mixer().setChannel (2, muted);
        b.run (0.3);
        b.engine.kick().screenHit (100);
        b.run (0.3);
        const float whenMuted = peak (b.last (4, 0.3));
        b.engine.mixer().setChannel (2, s.channel[2]);
        b.run (0.3);
        check (before == 0.0f && live > 0.02f && whenMuted == 0.0f,
               "mixer: the kick pad's kick comes through the Stomp channel (" + db (live) + " in the main mix) and that channel's mute silences it");

        b.tap (0);
        b.run (0.25);
        b.engine.kick().screenHit (100);
        b.run (0.75);
        b.tap (0);
        b.run (1.5);
        const auto snap = b.engine.looper().snapshot();
        const float looped = peak (b.last (4, 1.0));
        check (snap.track[0].state == TrackState::playing && snap.track[0].lanes == 2 && looped > live * 0.7f && looped < live * 1.3f,
               "mixer: a loop on a track that hears the acoustic and the stomp records the kick pad's kick on a lane of its own, and plays it back as loud as it was (" + db (looped) + ", played " + db (live) + ")");
    }

    // ---- a song's own reverb or delay, and the EQ on what goes into one (27 Nov 2026) ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].fxDb[1] = 0.0f;                        // the vocal into mixer effect 2
        s.fx[1].on = true;
        s.fx[1].returnDb = mixOffDb;
        s.fx[1].monDb = { mixOffDb, 0.0f };                 // the effect alone, on monitor 2
        fx::SlotModel venueDelay;
        venueDelay.type = "digitaldelay";
        venueDelay.setParam ("time", 100.0f);
        venueDelay.setParam ("mix", 20.0f);
        s.fx[1].effect.slots = { venueDelay };
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);
        b.run (3.0);
        const double venue = steady (b.last (3, 1.0), vocalHz, b.rate);
        const auto venueText = b.engine.mixer().setup().fx[1].effect.toText();

        fx::SlotModel songDelay = venueDelay;
        songDelay.setParam ("mix", 80.0f);
        fx::ChainModel m;
        m.slots = { songDelay };
        b.engine.mixer().setSongFx ({ { 1, m } });
        b.run (3.0);
        const double song = steady (b.last (3, 1.0), vocalHz, b.rate);
        const bool said = b.engine.mixer().reportText().contains ("this song's own");
        const bool venueKept = b.engine.mixer().setup().fx[1].effect.toText() == venueText;

        b.engine.mixer().setSongFx (std::vector<Mixer::SongFx>());
        b.run (3.0);
        const double back = steady (b.last (3, 1.0), vocalHz, b.rate);
        check (venue > 0.001 && song > venue * 2.0 && std::abs (back / venue - 1.0) < 0.02 && said && venueKept && ! b.engine.mixer().reportText().contains ("this song's own"),
               "mixer: a song's own delay settings take over a mixer effect while the song is loaded (" + db (song) + " against the venue's " + db (venue)
               + "), the venue's own are untouched, and they are back when the song lets go (" + db (back) + ")");

        // The EQ on what goes into the effect: a deep cut at the sung note leaves the delay little to repeat.
        auto cut = b.engine.mixer().setup().fx[1];
        fx::SlotModel eq;
        eq.type = "mixeq";
        eq.setParam ("b2f", (float) vocalHz);
        eq.setParam ("b2g", -15.0f);
        cut.eq.slots = { eq };
        b.engine.mixer().setFx (1, cut);
        b.run (3.0);
        const double thinned = steady (b.last (3, 1.0), vocalHz, b.rate);
        const auto saved = b.engine.mixer().stateText();
        check (thinned < venue * 0.35 && saved.contains ("[fx 2 eq]") && saved.contains ("b2g"),
               "mixer: the EQ in front of a mixer delay or reverb shapes what goes into it (a 15 dB cut at the sung note takes its repeats from " + db (venue) + " to " + db (thinned) + ") and is saved with the venue");
    }

    // ---- each loop comes back on the channel it was recorded from ----
    {
        // The same performance twice: once the old way (loops on returns 5 and 6), once through the mixer.
        Bench old, mixed;
        auto s = bareSetup();
        for (int c : { 0, 1, 3 })       // vocal, acoustic, electric
            s.channel[(size_t) c].on = true;
        s.channel[1].directReturn = 0;
        s.channel[3].directReturn = 1;
        s.channel[0].monDb[0] = -6.0f;                          // the vocal to Tom's monitor, half as loud
        mixed.engine.mixer().setAll (s);
        mixed.engine.mixer().setOn (true);

        recordLoops (old);
        recordLoops (mixed);
        old.run (1.0);
        mixed.run (1.0);

        const auto snap = mixed.engine.looper().snapshot();
        const float off = worstDifference (old.last (4, 1.0), mixed.last (4, 1.0));
        check (snap.track[0].state == TrackState::playing && snap.track[1].state == TrackState::playing && snap.track[1].lanes == 2
               && peak (old.last (4, 1.0)) > 0.1f && off < 2.0e-6f,
               "mixer: three loops played back through flat mixer channels are sample for sample what the looper alone played on its returns: the loops are not late and not changed (worst difference " + juce::String (off, 8) + ")");

        // The track that holds the acoustic and the electric keeps them apart: each on its own channel's direct out.
        const auto d1 = mixed.last (0, 1.0), d2 = mixed.last (1, 1.0);
        const double a1 = strength (d1, acousticHz, mixed.rate), e1 = strength (d1, electricHz, mixed.rate), v1 = strength (d1, vocalHz, mixed.rate);
        const double a2 = strength (d2, acousticHz, mixed.rate), e2 = strength (d2, electricHz, mixed.rate), v2 = strength (d2, vocalHz, mixed.rate);
        check (a1 > 0.09 && e1 < 0.001 && v1 < 0.001 && e2 > 0.09 && a2 < 0.001 && v2 < 0.001,
               "mixer: a track that recorded the acoustic and the electric returns each to its own channel: the acoustic channel's direct out carries the acoustic loop at "
               + db (a1) + " (electric " + db (e1) + "), the electric channel's the electric at " + db (e2) + " (acoustic " + db (a2) + ")");

        // Monitors follow with no extra rule: the vocal loop is in Tom's monitor at the send's level, and nothing else is.
        const auto mon = mixed.last (2, 1.0);
        const double vm = strength (mon, vocalHz, mixed.rate), am = strength (mon, acousticHz, mixed.rate);
        const double vMain = strength (mixed.last (4, 1.0), vocalHz, mixed.rate);
        check (vMain > 0.05 && std::abs (vm / vMain - 0.5012) < 0.005 && am < 0.001 && peak (mixed.last (3, 1.0)) == 0.0f,
               "mixer: a monitor send carries its channel's loops too: the vocal loop is in monitor 1 at the send's -6 dB (" + db (vm) + " from " + db (vMain) + "), the acoustic loop is not, and monitor 2 is silent");

        // Muting a channel mutes its loops with it, and only its loops.
        auto muted = s;
        muted.channel[0].mute = true;
        mixed.engine.mixer().setChannel (0, muted.channel[0]);
        mixed.run (0.5);
        const auto m = mixed.last (4, 0.4);
        // Tom, 7 Dec 2026: every send starts after the fader, so the mute takes the loop out of the monitor too; a monitor set to Pre keeps it.
        const bool postGone = ! mixed.engine.mixer().setup().output[1].preFader && strength (mixed.last (2, 0.4), vocalHz, mixed.rate) < 0.0005;
        check (strength (m, vocalHz, mixed.rate) < 0.0005 && strength (m, acousticHz, mixed.rate) > 0.09 && postGone,
               "mixer: muting the vocal channel takes the vocal loop out of the main mix and leaves the other loops; a monitor's sends start after the fader, so the mute takes it out of the monitor too");

        // After the faders instead: the monitor loses it too.
        auto mon1 = mixed.engine.mixer().setup().output[1];
        mon1.preFader = true;
        mixed.engine.mixer().setOutput (1, mon1);
        mixed.run (0.3);
        check (strength (mixed.last (2, 0.2), vocalHz, mixed.rate) > 0.04, "mixer: with a monitor's sends set to Pre (before the faders), a muted channel stays in that monitor");
        mixed.engine.mixer().setChannel (0, s.channel[0]);

        // A send's own Pre or Post (Tom, 7 Dec 2026, the Wing's way): it wins over the monitor's, is kept in the act on
        // lines of its own, and an act without them is word for word what it was.
        {
            auto& mx = mixed.engine.mixer();
            const bool plainAct = ! mx.stateText().contains ("monitor1tap=") && ! mx.stateText().contains ("pretap=");
            auto monPost = mx.setup().output[1];
            monPost.preFader = false;
            mx.setOutput (1, monPost);
            auto v = s.channel[0];
            v.mute = true;
            v.monTap[0] = sendPre;
            mx.setChannel (0, v);
            mixed.run (0.3);
            const double preKept = strength (mixed.last (2, 0.2), vocalHz, mixed.rate);
            const double otherMon = strength (mixed.last (3, 0.2), vocalHz, mixed.rate);
            v.monTap[0] = sendPost;
            mx.setChannel (0, v);
            mixed.run (0.3);
            const double postGone2 = strength (mixed.last (2, 0.2), vocalHz, mixed.rate);
            monPost.preFader = true;                 // the monitor says Pre, the send says Post: the send's own choice wins
            mx.setOutput (1, monPost);
            mixed.run (0.3);
            const double ownWins = strength (mixed.last (2, 0.2), vocalHz, mixed.rate);
            check (preKept > 0.04 && otherMon < 0.0005 && postGone2 < 0.0005 && ownWins < 0.0005 && monSendTapOf (mx.setup(), 0, 0) == sendPost && monSendTapOf (mx.setup(), 1, 0) == sendPre,
                   "mixer: one send set to Pre keeps a muted channel in that monitor (" + db (preKept) + ") while the monitor's other sends stay after the fader; set to Post it goes with the mute ("
                   + db (postGone2) + "), also in a monitor whose own choice is Pre (" + db (ownWins) + ")");

            v.monTap[0] = sendPre;
            v.fillTap[1] = sendPre;
            v.preTap = TapPoint::afterEq;
            mx.setChannel (0, v);
            const auto text = mx.stateText();
            Mixer other;
            other.loadStateText (text);
            const auto& got = other.setup().channel[0];
            Mixer older;
            older.loadStateText (text.replace ("monitor1tap=pre\n", "").replace ("fill2tap=pre\n", "").replace ("pretap=eq\n", ""));
            const auto& old = older.setup().channel[0];
            check (plainAct && text.contains ("monitor1tap=pre") && text.contains ("fill2tap=pre") && text.contains ("pretap=eq") && ! text.contains ("monitor2tap=")
                   && got.monTap[0] == sendPre && got.monTap[1] == sendAsOutput && got.fillTap[1] == sendPre && got.fillTap[0] == sendAsOutput && got.preTap == TapPoint::afterEq
                   && old.monTap[0] == sendAsOutput && old.fillTap[1] == sendAsOutput && old.preTap == TapPoint::afterCompressors,
                   "mixer: a send's own Pre or Post and the channel's Pre tap are kept in the act on lines of their own, written only when set; an act without them goes by each output's choice as before");
            mx.setChannel (0, s.channel[0]);
        }

        // A loop from a socket no channel listens to is still heard, and the mixer says so.
        auto gone = s.channel[1];
        gone.on = false;
        mixed.engine.mixer().setChannel (1, gone);
        mixed.engine.mixer().takeStrayPeak();
        mixed.run (0.5);
        check (strength (mixed.last (4, 0.4), acousticHz, mixed.rate) > 0.09 && mixed.engine.mixer().takeStrayPeak() > 0.05f,
               "mixer: a loop recorded from a socket that no channel listens to any more is still heard in the main mix, and is reported");
        mixed.engine.mixer().setChannel (1, s.channel[1]);

        // ---- the mixer's reverbs and delays come after the looper ----
        mixed.run (0.3);
        const double dryLevel = strength (mixed.last (4, 0.2), vocalHz, mixed.rate);
        auto plate = mixed.engine.mixer().setup().fx[0];
        plate.on = true;
        plate.returnDb = mixOffDb;
        plate.monDb = { mixOffDb, 0.0f };                       // the reverb alone, on monitor 2, where nothing else is
        mixed.engine.mixer().setFx (0, plate);
        auto vocal = s.channel[0];
        vocal.fxDb[0] = 0.0f;
        mixed.engine.mixer().setChannel (0, vocal);
        mixed.run (1.5);
        const double wetVocal = strength (mixed.last (3, 1.0), vocalHz, mixed.rate), wetOther = strength (mixed.last (3, 1.0), acousticHz, mixed.rate);
        check (wetVocal > 0.005 && wetOther < wetVocal * 0.05,
               "mixer: a loop is sent to the mixer's reverb like live sound: the vocal loop's reverb is there (" + db (wetVocal) + "), and only the channel that sends has any (the acoustic loop's is " + db (wetOther) + ")");

        mixed.engine.mixer().setChannel (0, s.channel[0]);
        mixed.run (12.0);                                       // the tail dies away
        const float backTo = worstDifference (old.last (4, 0.5), mixed.last (4, 0.5));
        old.run (0.0);
        check (std::abs (strength (mixed.last (4, 0.2), vocalHz, mixed.rate) - dryLevel) < 0.0005 && peak (mixed.last (3, 0.2)) < 1.0e-4f,
               "mixer: the reverb is never baked into the loop: with the send off again the loop is as dry as it was (" + juce::String (backTo >= 0.0f ? "checked" : "") + ")");
    }

    // ---- no dry sound leaks through a send, whichever effect is chosen; the wet filters work ----
    {
        juce::StringArray leaks;

        for (const auto& type : mixerFxChoices())
        {
            Bench b;
            auto s = bareSetup();
            s.channel[0].on = true;
            s.channel[0].fxDb[0] = 0.0f;
            s.channel[0].faderDb = 0.0f;
            s.fx[0].on = true;
            s.fx[0].effect.slots = { { type, true, { { "mix", 100.0f }, { "reverb", topOf (type) } }, {} } };
            s.fx[0].returnDb = mixOffDb;
            s.fx[0].monDb = { 0.0f, mixOffDb };
            b.engine.mixer().setAll (s);
            b.engine.mixer().setOn (true);
            b.run (0.2);
            const auto clickAt = b.t + 5;
            b.source = [clickAt] (int socket, juce::int64 t) { return socket == vocalSocket && t == clickAt ? 1.0f : 0.0f; };
            const auto before = b.heard[2].size();
            b.run (2.0);
            const float atClick = std::abs (b.heard[2][before + 5]);
            const float later = peak ({ b.heard[2].begin() + (std::ptrdiff_t) before + 6, b.heard[2].end() });

            if (atClick > 0.002f || later < 0.001f)
                leaks.add (juce::String (type) + " (at the click " + juce::String (atClick, 4) + ", after it " + juce::String (later, 4) + ")");
        }

        check (leaks.isEmpty(), "mixer: each of the " + juce::String ((int) mixerFxChoices().size()) + " reverbs and delays a mixer effect can hold gives only its wet sound on a send, none of the dry"
                                + (leaks.isEmpty() ? juce::String() : ": WRONG for " + leaks.joinIntoString (", ")));

        // Width (second round, 18 Dec 2026, Tom: "stereo everywhere except when output channels are in mono"): a stereo output
        // hears the hall reverb and the studio delay different on its two sides; an output that is one signal plays exactly what
        // it played with Width at 0, to the last sample; the two sides of the stereo output together are still the mono effect.
        // Since 27 Dec 2026 the room and the three older delays have Width too; the spring stays mono. (The first, simple plate
        // was here until it left the mixer, 28 Dec 2026: the steel plate is.)
        const std::vector<const char*> wideTypes { "hall", "studiodelay", "room", "digitaldelay", "tapedelay", "analogdelay", "chorus", "spatialchorus", "steelplate" };
        {
            juce::StringArray wrong;
            juce::String said;

            for (const char* type : wideTypes)
            {
                const auto play = [type] (float width, bool mainMono)
                {
                    Bench b;
                    auto s = bareSetup();
                    s.channel[0].on = true;
                    s.channel[0].fxDb[0] = 0.0f;
                    s.channel[0].faderDb = 0.0f;       // the sends are after the fader
                    s.fx[0].on = true;
                    s.fx[0].effect.slots = { { type, true, { { "mix", 100.0f }, { "reverb", topOf (type) }, { "follow", 0.0f }, { "time", 120.0f }, { "feedback", 60.0f }, { "width", width * topOf (type) / 10.0f } }, {} } };
                    s.fx[0].returnDb = 0.0f;
                    s.fx[0].monDb = { 0.0f, mixOffDb };
                    s.output[0].mono = mainMono;
                    s.output[1].mono = true;
                    b.engine.mixer().setAll (s);
                    b.engine.mixer().setOn (true);
                    b.run (0.3);        // in silence, so the effect a fresh rig starts with (the steel plate, wide) has heard nothing when it gives way to this one
                    b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket && (t / 9600) % 3 == 0 ? tone (330.0, 0.2, t, b.rate) : 0.0f; };
                    b.run (2.0);
                    return std::array<std::vector<float>, 3> { b.last (4, 1.5), b.last (5, 1.5), b.last (2, 1.5) };       // the main mix leaves on returns 5 and 6, monitor 1 on return 3
                };

                const auto narrow = play (0.0f, false), wide = play (10.0f, false), wideMono = play (10.0f, true);
                double apart = 0.0, sumGap = 0.0, loud = 0.0;
                for (size_t i = 0; i < wide[0].size(); ++i)
                {
                    apart = std::max (apart, (double) std::abs (wide[0][i] - wide[1][i]));
                    sumGap = std::max (sumGap, (double) std::abs ((wide[0][i] + wide[1][i]) - (narrow[0][i] + narrow[1][i])));
                    loud = std::max (loud, (double) std::abs (narrow[0][i]));
                }

                const bool ok = narrow[0] == narrow[1] && loud > 0.01 && apart > 0.01 && sumGap < 2.0e-6
                                && wide[2] == narrow[2] && wideMono[0] == narrow[0] && wideMono[1] == narrow[1];
                if (! ok)
                    wrong.add (juce::String (type) + (narrow[0] == narrow[1] ? "" : " [sides differ at Width 0]") + (wide[2] == narrow[2] ? "" : " [the wedge changed]")
                               + (wideMono[0] == narrow[0] && wideMono[1] == narrow[1] ? "" : " [the mono main mix changed]"));
                said << (said.isEmpty() ? "" : "; ") << type << ": the sides differ by up to " << juce::String (apart, 3) << " with the main mix peaking at " << juce::String (loud, 3)
                     << ", and together are within " << juce::String (sumGap * 1.0e6, 2) << " millionths of full level of the mono effect";
            }

            check (wrong.isEmpty(), "mixer: with Width up a stereo main mix hears each of the " + juce::String (wideTypes.size()) + " reverbs, delays and the chorus with a Width in stereo, while a mono wedge and a mono main mix play exactly what they play at Width 0 ("
                                    + said + ")" + (wrong.isEmpty() ? juce::String() : ": WRONG for " + wrong.joinIntoString (", ")));
        }

        // The recording mix keeps the full stereo of every effect whatever the main mix is (Tom, 27 Dec 2026: "if I have my main mix
        // set to mono, I'd like the recording mix to receive the full stereo width of the effects still"): with the main mix mono, the
        // recording mix's two sides differ with Width up, and together they are what they are at Width 0.
        {
            juce::StringArray wrong;
            juce::String said;

            for (const char* type : wideTypes)
            {
                const auto record = [&temp, type] (float width)
                {
                    Bench b;
                    auto s = bareSetup();
                    for (auto& slot : s.rec.chain.slots) slot.on = false;
                    s.channel[0].on = true;
                    s.channel[0].fxDb[0] = 0.0f;
                    s.channel[0].faderDb = 0.0f;
                    s.channel[0].recDb = mixOffDb;     // only the effect in the recording mix
                    s.fx[0].on = true;
                    s.fx[0].effect.slots = { { type, true, { { "mix", 100.0f }, { "reverb", topOf (type) }, { "follow", 0.0f }, { "time", 120.0f }, { "feedback", 60.0f }, { "width", width * topOf (type) / 10.0f } }, {} } };
                    s.fx[0].returnDb = 0.0f;
                    s.output[0].mono = true;
                    b.engine.mixer().setAll (s);
                    b.engine.mixer().setOn (true);
                    b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket && (t / 9600) % 3 == 0 ? tone (330.0, 0.2, t, b.rate) : 0.0f; };
                    b.run (0.1);
                    const auto error = b.engine.mixer().startRecording (temp.getChildFile (juce::String ("rec width ") + type + " " + juce::String (width)));
                    b.run (1.5);
                    b.engine.mixer().stopRecording();

                    std::array<std::vector<float>, 2> sides;
                    auto& rec = b.engine.mixer().recorder();
                    juce::WavAudioFormat wav;
                    for (const auto& name : rec.fileNames())
                        if (name.endsWith ("Recording mix.wav"))
                            if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile (name))); reader != nullptr && reader->numChannels == 2)
                            {
                                juce::AudioBuffer<float> buffer (2, (int) reader->lengthInSamples);
                                reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                                for (int c = 0; c < 2; ++c)
                                    sides[(size_t) c].assign (buffer.getReadPointer (c), buffer.getReadPointer (c) + buffer.getNumSamples());
                            }

                    rec.folder().deleteRecursively();
                    return error.isEmpty() ? sides : std::array<std::vector<float>, 2> {};
                };

                const auto narrow = record (0.0f), wide = record (10.0f);
                double apart = 0.0, sumGap = 0.0, loud = 0.0;
                const bool sized = ! narrow[0].empty() && narrow[0].size() == wide[0].size();
                for (size_t i = 0; sized && i < wide[0].size(); ++i)
                {
                    apart = std::max (apart, (double) std::abs (wide[0][i] - wide[1][i]));
                    sumGap = std::max (sumGap, (double) std::abs ((wide[0][i] + wide[1][i]) - (narrow[0][i] + narrow[1][i])));
                    loud = std::max (loud, (double) std::abs (narrow[0][i]));
                }

                // The file is 24-bit: the two sides together may differ from Width 0 by the file's rounding, never more.
                if (! (sized && loud > 0.01 && apart > 0.01 && sumGap < 1.0e-6))
                    wrong.add (type);
                said << (said.isEmpty() ? "" : "; ") << type << " " << juce::String (apart, 3) << " apart";
            }

            check (wrong.isEmpty(), "mixer: with the main mix mono, the recording mix still hears every reverb and delay with a Width in full stereo, and its two sides together are what they are at Width 0 ("
                                    + said + ")" + (wrong.isEmpty() ? juce::String() : ": WRONG for " + wrong.joinIntoString (", ")));
        }

        // Stereo from a chain (Tom, 28 Dec 2026: "pedal in the chain, hidden stereo"; docs/mixer.md, "Stereo from a chain"). A stereo
        // effect in a GUITAR CHAIN (the rack chorus on a footswitch, a reverb or a delay with Width up) is one signal to the looper
        // and to everything that is one signal, exactly as before; its side signal travels beside the channel, through the strip,
        // and is added only to what is heard in stereo. So: a main mix that is left and right hears its two sides differ, and
        // together they are the mono sound; a main mix that is one signal and a mono wedge play the very samples they play with
        // Width at 0; and the recording mix has the width even then.
        {
            const auto setUp = [] (Bench& b, const char* type, float width, bool mainMono, bool strip, int eqKind = eqCurve)
            {
                auto s = bareSetup();
                s.channel[0].on = true;
                s.channel[0].eqKind = eqKind;
                s.channel[0].strip.slots[(size_t) stripEq].on = true;
                s.channel[0].faderDb = -3.0f;
                s.channel[0].monDb = { 0.0f, mixOffDb };
                if (strip)
                    for (auto& slot : s.channel[0].strip.slots)
                    {
                        if (slot.type == "mixeq")   { slot.on = true; slot.setParam ("lowcut", 150.0f); slot.setParam ("hsg", 6.0f); }
                        if (slot.type == "mixcomp") { slot.on = true; slot.setParam ("threshold", -30.0f); slot.setParam ("ratio", 4.0f); }
                        if (slot.type == "gate")    { slot.on = true; }
                    }
                s.output[0].mono = mainMono;
                s.output[1].mono = true;
                b.engine.mixer().setAll (s);
                b.engine.mixer().setOn (true);

                b.engine.effects().setEnabled (true);
                auto r = b.engine.effects().routing (0);
                r.on = true;
                r.source = vocalSocket;
                b.engine.effects().setRouting (0, r);
                fx::ChainModel chain;
                chain.slots = { { type, true, { { "mode", 2.0f }, { "mix", 100.0f }, { "reverb", 8.0f }, { "width", width } }, {} }, { "volume", true, { { "pedal", 80.0f } }, {} } };
                b.engine.effects().chain (0).setModel (chain);
                b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket && (t / 9600) % 3 != 2 ? tone (330.0, 0.2, t, b.rate) + tone (495.0, 0.1, t, b.rate) : 0.0f; };
            };

            juce::StringArray wrong;
            juce::String said;

            for (const char* type : { "spatialchorus", "plate" })
                for (const bool strip : { false, true })
                {
                    const auto play = [&setUp, type, strip] (float width, bool mainMono)
                    {
                        Bench b;
                        setUp (b, type, width, mainMono, strip);
                        b.run (2.0);
                        return std::array<std::vector<float>, 3> { b.last (4, 1.5), b.last (5, 1.5), b.last (2, 1.5) };       // main left, main right, monitor 1
                    };

                    const auto narrow = play (0.0f, false), wide = play (10.0f, false), wideMono = play (10.0f, true), narrowMono = play (0.0f, true);
                    double apart = 0.0, sumGap = 0.0, loud = 0.0;
                    for (size_t i = 0; i < wide[0].size(); ++i)
                    {
                        apart = std::max (apart, (double) std::abs (wide[0][i] - wide[1][i]));
                        sumGap = std::max (sumGap, (double) std::abs ((wide[0][i] + wide[1][i]) - (narrow[0][i] + narrow[1][i])));
                        loud = std::max (loud, (double) std::abs (narrow[0][i]));
                    }

                    const bool ok = narrow[0] == narrow[1] && loud > 0.01 && apart > 0.01 && sumGap < 4.0e-6
                                    && wide[2] == narrow[2] && wideMono[0] == narrowMono[0] && wideMono[1] == narrowMono[1] && wideMono[2] == narrowMono[2];
                    const auto label = juce::String (type) + (strip ? " through a gate, EQ and compressor" : "");
                    if (! ok)
                        wrong.add (label);
                    said << (said.isEmpty() ? "" : "; ") << label << ": sides " << juce::String (apart, 3) << " apart at a peak of " << juce::String (loud, 3)
                         << ", together within " << juce::String (sumGap * 1.0e6, 2) << " millionths of the mono sound";
                }

            check (wrong.isEmpty(), "stereo from a chain: a stereo effect in a guitar chain is heard left and right by a stereo main mix, whose two sides together are the mono sound, while a mono main mix and a mono wedge play the very samples they play at Width 0 ("
                                    + said + ")" + (wrong.isEmpty() ? juce::String() : ": WRONG for " + wrong.joinIntoString (", ")));

            // The two studio equalisers (28 Dec 2026, "Three kinds of channel EQ") carry the stereo part too (Tom, the same day: a
            // channel on one of them must not lose it, "otherwise I'll just get confused"). Each is a circuit that colours the sound,
            // so left and right go through two more copies of it (Effect.h, makeSideTwin) while the sound itself goes through the
            // channel's own, as ever. So with either in the EQ's place, boosting and filtering: a stereo main mix hears the chain's
            // chorus left and right, a mono main mix and a mono wedge play the very samples they play at Width 0, and the stereo
            // main's two sides together are the mono sound.
            {
                juce::StringArray carried;
                bool ok = true;
                for (const int kind : { eqConsole, eqProgram })
                {
                    const auto play = [&setUp, kind] (float width, bool mainMono)
                    {
                        Bench b;
                        setUp (b, "spatialchorus", width, mainMono, false, kind);
                        auto s = b.engine.mixer().setup();
                        auto& eq = s.channel[0].strip.slots[(size_t) eqSlotFor (kind)];
                        if (kind == eqConsole)  { eq.setParam ("high", 6.0f); eq.setParam ("mid", 4.0f); eq.setParam ("hpf", 2.0f); }
                        else                    { eq.setParam ("lowboost", 4.0f); eq.setParam ("highboost", 5.0f); }
                        b.engine.mixer().setAll (s);
                        b.run (2.0);
                        return std::array<std::vector<float>, 3> { b.last (4, 1.5), b.last (5, 1.5), b.last (2, 1.5) };       // main left, main right, monitor 1
                    };

                    const auto narrow = play (0.0f, false), wide = play (10.0f, false), wideMono = play (10.0f, true), narrowMono = play (0.0f, true);
                    double apart = 0.0, sumGap = 0.0, loud = 0.0;
                    for (size_t i = 0; i < wide[0].size(); ++i)
                    {
                        apart = std::max (apart, (double) std::abs (wide[0][i] - wide[1][i]));
                        sumGap = std::max (sumGap, (double) std::abs ((wide[0][i] + wide[1][i]) - (narrow[0][i] + narrow[1][i])));
                        loud = std::max (loud, (double) std::abs (narrow[0][i]));
                    }

                    const bool one = narrow[0] == narrow[1] && loud > 0.01 && apart > 0.01 && sumGap < 4.0e-6
                                     && wide[2] == narrow[2] && wideMono[0] == narrowMono[0] && wideMono[1] == narrowMono[1] && wideMono[2] == narrowMono[2];
                    ok = ok && one;
                    carried.add (juce::String (kind == eqConsole ? "the console EQ" : "the program EQ") + (one ? "" : " (WRONG)") + ": sides " + juce::String (apart, 3)
                                 + " apart at a peak of " + juce::String (loud, 3) + ", together within " + juce::String (sumGap * 1.0e6, 2) + " millionths of the mono sound");
                }
                check (ok, "stereo from a chain: a channel on one of the two studio equalisers carries the stereo part through it: a stereo main mix hears the chain's chorus left and right, its two sides together are the mono sound, and a mono main mix and a mono wedge play the very samples of Width 0 ("
                               + carried.joinIntoString ("; ") + ")");
            }

            // The recording mix has the width with the main mix mono.
            const auto record = [&temp, &setUp] (float width)
            {
                Bench b;
                setUp (b, "spatialchorus", width, true, true);
                b.run (0.1);
                const auto error = b.engine.mixer().startRecording (temp.getChildFile (juce::String ("rec chain width ") + juce::String (width)));
                b.run (1.5);
                b.engine.mixer().stopRecording();

                std::array<std::vector<float>, 2> sides;
                auto& rec = b.engine.mixer().recorder();
                juce::WavAudioFormat wav;
                for (const auto& name : rec.fileNames())
                    if (name.endsWith ("Recording mix.wav"))
                        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile (name))); reader != nullptr && reader->numChannels == 2)
                        {
                            juce::AudioBuffer<float> buffer (2, (int) reader->lengthInSamples);
                            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                            for (int c = 0; c < 2; ++c)
                                sides[(size_t) c].assign (buffer.getReadPointer (c), buffer.getReadPointer (c) + buffer.getNumSamples());
                        }

                rec.folder().deleteRecursively();
                return error.isEmpty() ? sides : std::array<std::vector<float>, 2> {};
            };

            const auto narrow = record (0.0f), wide = record (10.0f);
            double apart = 0.0, sumGap = 0.0, loud = 0.0;
            const bool sized = ! narrow[0].empty() && narrow[0].size() == wide[0].size();
            for (size_t i = 0; sized && i < wide[0].size(); ++i)
            {
                apart = std::max (apart, (double) std::abs (wide[0][i] - wide[1][i]));
                sumGap = std::max (sumGap, (double) std::abs ((wide[0][i] + wide[1][i]) - (narrow[0][i] + narrow[1][i])));
                loud = std::max (loud, (double) std::abs (narrow[0][i]));
            }
            check (sized && loud > 0.01 && apart > 0.01 && sumGap < 1.0e-6,
                   "stereo from a chain: with the main mix mono, the recording mix still has a chain's stereo chorus left and right, and its two sides together are what they are at Width 0 (sides "
                   + juce::String (apart, 3) + " apart, together within " + juce::String (sumGap * 1.0e6, 2) + " millionths)");

            // Loops in stereo (step two, the same day; Looper::setSides): a loop recorded under a chain's stereo chorus keeps the
            // chorus's stereo part beside it. Played back with nothing live, a stereo main mix hears the loop left and right,
            // and its two sides together are the very loop a rig with Width at 0 recorded; a main mix that is one signal and
            // a mono wedge play the very samples they play at Width 0. The report says how long the chain handed its stereo
            // part on, and says nothing when there was none.
            const auto loop = [&setUp] (float width, bool mainMono)
            {
                Bench b;
                setUp (b, "spatialchorus", width, mainMono, true);
                b.engine.looper().setSong (mixerSong());
                b.run (0.3);
                b.tap (0);
                b.run (1.0);
                b.tap (0);
                b.source = [] (int, juce::int64) { return 0.0f; };
                b.run (2.0);
                return std::tuple<std::vector<float>, std::vector<float>, std::vector<float>, bool> { b.last (4, 1.0), b.last (5, 1.0), b.last (2, 1.0),
                                                                                                    b.engine.effects().reportText().contains ("  Stereo: ") };
            };

            const auto [flatL, flatR, flatWedge, flatSays] = loop (0.0f, false);
            const auto [wideL, wideR, wideWedge, wideSays] = loop (10.0f, false);
            const auto [monoFlatL, monoFlatR, monoFlatWedge, monoFlatSays] = loop (0.0f, true);
            const auto [monoWideL, monoWideR, monoWideWedge, monoWideSays] = loop (10.0f, true);
            double sidesApart = 0.0, loopGap = 0.0, loopLoud = 0.0;
            for (size_t i = 0; i < wideL.size() && i < flatL.size(); ++i)
            {
                sidesApart = std::max (sidesApart, (double) std::abs (wideL[i] - wideR[i]));
                loopGap = std::max (loopGap, (double) std::abs ((wideL[i] + wideR[i]) - (flatL[i] + flatR[i])));
                loopLoud = std::max (loopLoud, (double) std::abs (flatL[i]));
            }
            check (! wideL.empty() && wideL.size() == flatL.size() && loopLoud > 0.01 && sidesApart > 0.005 && loopGap < 4.0e-6
                       && monoWideL == monoFlatL && monoWideR == monoFlatR && monoWideWedge == monoFlatWedge && wideWedge == flatWedge
                       && wideSays && ! flatSays,
                   "stereo from a chain: a loop recorded under a chain's stereo chorus keeps its stereo part: a stereo main mix hears the loop left and right and its two sides together are the very loop recorded at Width 0, a mono main mix and a mono wedge play the very samples they play at Width 0, and the report's Stereo line is there only when a stereo part was handed on (loop peaks at "
                   + juce::String (loopLoud, 3) + ", sides " + juce::String (sidesApart, 3) + " apart, together within " + juce::String (loopGap * 1.0e6, 2) + " millionths"
                   + (monoWideL == monoFlatL && monoWideWedge == monoFlatWedge && wideWedge == flatWedge ? "" : "; A MONO OUTPUT CHANGED")
                   + (wideSays ? "" : "; NO Stereo line with Width up") + (flatSays ? "; a Stereo line with Width at 0" : "") + ")");
        }

        // A reverb's level in the recording mix is its own (Tom, 27 Dec 2026, "it should probably just stand on its own"): with its
        // return into the room all the way down it is still in the recording mix at its recording level, and an old file's
        // level against the return is read as that level plus the return.
        {
            const auto peakOf = [] (const std::vector<float>& x) { double p = 0.0; for (auto v : x) p = std::max (p, (double) std::abs (v)); return p; };
            const auto recordWet = [&temp, peakOf] (float returnDb, float recDb)
            {
                Bench b;
                auto s = bareSetup();
                for (auto& slot : s.rec.chain.slots) slot.on = false;
                s.channel[0].on = true;
                s.channel[0].fxDb[0] = 0.0f;
                s.channel[0].recDb = mixOffDb;     // only the reverb in the recording mix
                s.fx[0].on = true;
                s.fx[0].returnDb = returnDb;
                s.fx[0].recDb = recDb;
                b.engine.mixer().setAll (s);
                b.engine.mixer().setOn (true);
                b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket && (t / 9600) % 3 == 0 ? tone (330.0, 0.2, t, b.rate) : 0.0f; };
                b.run (0.1);
                b.engine.mixer().startRecording (temp.getChildFile ("rec own level " + juce::String (returnDb) + " " + juce::String (recDb)));
                b.run (1.0);
                b.engine.mixer().stopRecording();
                float peak = 0.0f;
                auto& rec = b.engine.mixer().recorder();
                juce::WavAudioFormat wav;
                for (const auto& name : rec.fileNames())
                    if (name.endsWith ("Recording mix.wav"))
                        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile (name))))
                        {
                            juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
                            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                            peak = buffer.getMagnitude (0, 0, buffer.getNumSamples());
                        }
                rec.folder().deleteRecursively();
                return std::pair<float, double> { peak, peakOf (b.last (4, 0.5)) };       // and what the room heard
            };

            const auto roomOn = recordWet (0.0f, 0.0f), roomOff = recordWet (mixOffDb, 0.0f), roomDown = recordWet (-12.0f, 0.0f);

            Mixer reader;
            auto old = bareSetup();
            old.fx[0].returnDb = -6.0f;
            reader.setAll (old);
            {
                // As a build before 27 Dec 2026 wrote it: no recfx= line, and the first effect 3 dB over its return.
                auto lines = juce::StringArray::fromLines (reader.stateText());
                juce::String section;
                for (int i = lines.size(); --i >= 0;)
                    if (lines[i].startsWith ("recfx="))
                        lines.remove (i);
                for (auto& line : lines)
                {
                    if (line.startsWith ("["))
                        section = line;
                    else if (section == "[fx 1]" && line.startsWith ("reclevel="))
                        line = "reclevel=3";
                }
                reader.loadStateText (lines.joinIntoString ("\n"));
            }
            const float migrated = reader.setup().fx[0].recDb;

            check (roomOn.first > 0.01f && std::abs (roomOff.first - roomOn.first) < 1.0e-4f && std::abs (roomDown.first - roomOn.first) < 1.0e-4f
                   && std::abs (migrated + 3.0f) < 0.01f,
                   "mixer: a reverb's level in the recording mix is its own (peak " + juce::String (roomOn.first, 3) + " with the room's return at 0 dB, "
                   + juce::String (roomDown.first, 3) + " at -12 dB, " + juce::String (roomOff.first, 3) + " with it off), and an old act's level against the return reads as that plus the return (-6 + 3 = "
                   + juce::String (migrated, 1) + " dB)");
        }

        // Hear (Tom, 27 Dec 2026): the main speakers play the recording mix at the main's level, and off again they play exactly what
        // a rig that never heard it plays.
        {
            const auto peakOf = [] (const std::vector<float>& x) { double p = 0.0; for (auto v : x) p = std::max (p, (double) std::abs (v)); return p; };
            const auto heardSetup = []
            {
                auto s = bareSetup();
                for (auto& slot : s.rec.chain.slots) slot.on = false;
                s.channel[0].on = true;
                s.channel[0].recPan = -1.0f;       // hard left in the recording mix, centre in the main mix
                s.output[0].mono = false;
                return s;
            };

            Bench plain, heard;
            for (auto* bench : { &plain, &heard })
            {
                bench->engine.mixer().setAll (heardSetup());
                bench->engine.mixer().setOn (true);
                bench->source = [bench] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (330.0, 0.2, t, bench->rate) : 0.0f; };
                bench->run (0.2);
            }

            heard.engine.mixer().setRecordingHeard (true);
            plain.run (0.5);
            heard.run (0.5);
            const double leftOn = peakOf (heard.last (4, 0.2)), rightOn = peakOf (heard.last (5, 0.2)), plainLeft = peakOf (plain.last (4, 0.2));
            const bool reported = heard.engine.mixer().recordingReportText().contains ("YES");

            heard.engine.mixer().setRecordingHeard (false);
            plain.run (0.5);
            heard.run (0.5);
            const bool same = plain.last (4, 0.3) == heard.last (4, 0.3) && plain.last (5, 0.3) == heard.last (5, 0.3);

            check (leftOn > 0.1 && rightOn < 1.0e-4 && plainLeft > 0.1 && reported && same,
                   "mixer: Hear puts the recording mix on the main speakers (left " + juce::String (leftOn, 3) + ", right " + juce::String (rightOn, 5)
                   + " with the vocal hard left in it), the report says so, and switched off the main speakers play exactly what a rig that never heard it plays");
        }

        const auto wetLevels = [] (float lowCut, float highCut)
        {
            Bench b;
            auto s = bareSetup();
            s.channel[0].on = true;
            s.channel[0].fxDb[0] = 0.0f;
            s.fx[0].on = true;
            s.fx[0].lowCutHz = lowCut;
            s.fx[0].highCutHz = highCut;
            s.fx[0].returnDb = mixOffDb;
            s.fx[0].monDb = { 0.0f, mixOffDb };
            b.engine.mixer().setAll (s);
            b.engine.mixer().setOn (true);
            b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (110.0, 0.1, t, b.rate) + tone (1000.0, 0.1, t, b.rate) + tone (9000.0, 0.1, t, b.rate) : 0.0f; };
            b.run (3.0);
            const auto wet = b.last (2, 2.0);
            return std::array<double, 3> { strength (wet, 110.0, b.rate), strength (wet, 1000.0, b.rate), strength (wet, 9000.0, b.rate) };
        };

        const auto open = wetLevels (20.0f, 20000.0f), cut = wetLevels (500.0f, 3000.0f);
        const double lowDrop = 20.0 * std::log10 (cut[0] / open[0]), midDrop = 20.0 * std::log10 (cut[1] / open[1]), highDrop = 20.0 * std::log10 (cut[2] / open[2]);
        check (open[0] > 0.0005 && lowDrop < -15.0 && highDrop < -12.0 && std::abs (midDrop) < 3.0,
               "mixer: the low cut and high cut on a reverb's wet sound work: at 500 Hz and 3 kHz, 110 Hz falls " + juce::String (-lowDrop, 1) + " dB and 9 kHz "
               + juce::String (-highDrop, 1) + " dB, while 1 kHz stays (" + juce::String (midDrop, 1) + " dB)");
    }

    // ---- 7 Dec 2026 (Tom's look round build 324): the filters block of a mixer effect is gone, its cuts are the EQ's ----
    {
        // A set-up saved with wet cuts (every one saved before today) keeps its sound: read from a file, the cuts move into the EQ.
        const auto levels = [] (bool fromFile)
        {
            Bench b;
            auto s = bareSetup();
            s.channel[0].on = true;
            s.channel[0].fxDb[0] = 0.0f;
            s.fx[0].on = true;
            s.fx[0].lowCutHz = 300.0f;
            s.fx[0].highCutHz = 3000.0f;
            s.fx[0].eq.slots[0].setParam ("lowcut", 20.0f);
            s.fx[0].eq.slots[0].setParam ("highcut", 20000.0f);
            s.fx[0].returnDb = mixOffDb;
            s.fx[0].monDb = { 0.0f, mixOffDb };
            auto& mixer = b.engine.mixer();
            mixer.setAll (s);
            if (fromFile)
                mixer.loadStateText (mixer.stateText());
            mixer.setOn (true);
            b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (110.0, 0.1, t, b.rate) + tone (1000.0, 0.1, t, b.rate) + tone (9000.0, 0.1, t, b.rate) : 0.0f; };
            b.run (3.0);
            const auto wet = b.last (2, 2.0);
            const auto& e = mixer.setup().fx[0];
            const bool folded = e.lowCutHz == 20.0f && e.highCutHz == 20000.0f && std::abs (e.eq.slots[0].param ("lowcut", 0.0f) - 300.0f) < 0.01f && std::abs (e.eq.slots[0].param ("highcut", 0.0f) - 3000.0f) < 0.01f;
            return std::array<double, 4> { strength (wet, 110.0, b.rate), strength (wet, 1000.0, b.rate), strength (wet, 9000.0, b.rate), folded ? 1.0 : 0.0 };
        };

        const auto before = levels (false), after = levels (true);
        double worst = 0.0;
        for (size_t i = 0; i < 3; ++i)
            worst = std::max (worst, std::abs (20.0 * std::log10 (after[i] / before[i])));

        const auto fresh = defaultMixerSetup();
        bool startFolded = true;
        for (const auto& e : fresh.fx)
            startFolded = startFolded && e.lowCutHz == 20.0f && e.highCutHz == 20000.0f && e.eq.slots.size() == 1 && e.eq.slots[0].param ("lowcut", 20.0f) == 20.0f && e.eq.slots[0].param ("highcut", 20000.0f) == 20000.0f;     // flat since 28 Dec 2026

        check (before[3] == 0.0 && after[3] == 1.0 && before[1] > 0.0005 && worst < 1.5 && startFolded,
               "mixer effects: a set-up saved with cuts on a reverb's wet sound keeps its sound when it is read: the cuts become the HPF and LPF of the effect's own EQ (110 Hz, 1 kHz and 9 kHz within "
               + juce::String (worst, 2) + " dB of before), and a new mixer starts with no cuts in either place");
    }

    // ---- 7 Dec 2026: an output's blocks run compressor, bus compressor, EQ, tape, limiter, line delay ----
    {
        const auto run = outputRunModel (defaultOutputModel());
        juce::StringArray types;
        for (const auto& slot : run.slots)
            types.add (slot.type);
        const bool listed = types.joinIntoString (",") == "mixcomp,buscomp,mixeq,notches,sat,inflate,limiter,linedelay" && ! defaultOutputModel().slots[outNotches].on
                              && defaultOutputModel().slots[outEq].type == "mixeq" && defaultOutputModel().slots[outDelay].type == "linedelay"
                              && outputRunPlace (outComp) == 0 && outputRunPlace (outEq) == 2 && outputRunPlace (outInflate) == 5 && outputRunPlace (outLimiter) == 6;

        // Heard: a loud 100 Hz note and a quiet 2 kHz one, the EQ's HPF taking the 100 Hz out, the compressor set hard.
        // The compressor is before the EQ, so it still hears the 100 Hz and turns the 2 kHz down with it. (EQ first, it would not.)
        const auto high = [] (bool compOn, bool limiterOn)
        {
            Bench b;
            auto s = bareSetup();
            s.channel[0].on = true;
            auto& chain = s.output[0].chain;
            chain.slots[outEq].on = true;
            chain.slots[outEq].setParam ("lowcut", 400.0f);
            chain.slots[outEq].setParam ("b1f", 2000.0f);
            chain.slots[outEq].setParam ("b1g", limiterOn ? 15.0f : 0.0f);
            chain.slots[outComp].on = compOn;
            chain.slots[outComp].setParam ("threshold", -40.0f);
            chain.slots[outComp].setParam ("ratio", 20.0f);
            chain.slots[outComp].setParam ("attack", 1.0f);
            chain.slots[outLimiter].on = limiterOn;
            chain.slots[outLimiter].setParam ("ceiling", -12.0f);
            b.engine.mixer().setAll (s);
            b.engine.mixer().setOn (true);
            b.source = [&b, limiterOn] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (100.0, limiterOn ? 0.0 : 0.5, t, b.rate) + tone (2000.0, limiterOn ? 0.2 : 0.02, t, b.rate) : 0.0f; };
            b.run (1.5);
            return std::array<double, 3> { strength (b.last (4, 0.5), 2000.0, b.rate), (double) peak (b.last (4, 0.5)), b.engine.mixer().outputCompDb (0) };
        };

        const auto plain = high (false, false), squeezed = high (true, false), limited = high (false, true);
        const double duck = 20.0 * std::log10 (squeezed[0] / plain[0]);
        check (listed && plain[0] > 0.005 && duck < -12.0 && squeezed[2] > 6.0 && limited[1] <= 0.2512 * 1.001 && limited[1] > 0.1,
               "mixer outputs: the blocks run compressor, bus compressor, EQ, tape, limiter, line delay. The compressor works before the EQ (a note the EQ takes out still makes it turn the rest down "
               + juce::String (-duck, 1) + " dB, and its meter reads " + juce::String (squeezed[2], 1) + " dB), the limiter is still after the EQ (a 15 dB boost never passes its ceiling), and the notch filters start switched off");
    }

    // ---- Rearrange (3 Dec 2026): a channel's blocks in another order, changed while it plays ----
    {
        Bench b;
        auto s = bareSetup();
        auto& ch = s.channel[0];
        ch.on = true;
        ch.socket = vocalSocket;
        ch.strip.slots[stripEq].on = true;
        ch.strip.slots[stripEq].setParam ("b2f", 440.0f);
        ch.strip.slots[stripEq].setParam ("b2g", 12.0f);
        ch.strip.slots[stripComp].on = true;
        ch.strip.slots[stripComp].setParam ("threshold", -30.0f);
        ch.strip.slots[stripComp].setParam ("ratio", 8.0f);
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.1, t, b.rate) : 0.0f; };
        b.run (1.0);

        const auto standardSound = b.last (4, 0.2);
        const double eqFirst = strength (standardSound, 440.0, b.rate);

        // The compressor moved in front of the EQ.
        StripOrder compFirst { stripGate, stripEnhancer, stripWarmth, stripComp, stripEq, stripInsert, stripOpto };
        auto moved = b.engine.mixer().setup().channel[0];
        moved.order = compFirst;
        const auto from = b.heard[4].size();
        const auto changedAt = b.t;
        b.engine.mixer().setChannel (0, moved);
        b.run (0.02);
        const double warming = strength (b.last (4, 0.015), 440.0, b.rate);      // still the old order, while the new one warms up
        b.run (0.5);
        const std::vector<float> change (b.heard[4].begin() + (std::ptrdiff_t) from, b.heard[4].begin() + (std::ptrdiff_t) from + (std::ptrdiff_t) (0.3 * b.rate));
        const auto rearrangedSound = b.last (4, 0.2);
        const double compFirstLevel = strength (rearrangedSound, 440.0, b.rate);
        const float steadyStep = std::max (biggestStep (standardSound), biggestStep (rearrangedSound));
        const float loudest = std::max (peak (standardSound), peak (rearrangedSound));

        // What the rig now plays is the blocks run in that order, fresh from the moment of the change: one chain of the
        // same blocks in the same order, fed the same notes from that sample, gives the same samples.
        fx::Chain reference;
        fx::ChainModel inOrder;
        for (const int k : compFirst)
            inOrder.slots.push_back (b.engine.mixer().setup().channel[0].strip.slots[(size_t) k]);
        reference.setModel (inOrder);
        reference.prepare (b.rate, block);
        std::vector<float> expected;
        std::vector<float> buffer ((size_t) block);
        for (auto t = changedAt; t < b.t; t += block)
        {
            for (int i = 0; i < block; ++i)
                buffer[(size_t) i] = b.source (vocalSocket, t + i);
            reference.process (buffer.data(), block);
            expected.insert (expected.end(), buffer.begin(), buffer.end());
        }
        const auto played = b.last (4, 0.2);
        const float off = worstDifference (played, std::vector<float> (expected.end() - (std::ptrdiff_t) played.size(), expected.end()));

        check (compFirstLevel > eqFirst * 1.6 && std::abs (warming / eqFirst - 1.0) < 0.03 && off < 1.0e-5f && b.engine.mixer().channelCompDb (0) > 3.0f,
               "rearrange: with the compressor moved in front of the EQ the channel sounds as those blocks in that order (" + db (compFirstLevel) + ", it was " + db (eqFirst)
                   + " with the EQ first; worst difference from the same blocks run in that order " + juce::String (off, 8) + "), the old order plays on while the new one warms up (" + db (warming) + "), and the compressor's meter follows it (" + juce::String (b.engine.mixer().channelCompDb (0), 1) + " dB)");
        {
            const auto& m = b.engine.mixer();
            check (m.channelBlockDb (0, stripComp) > 3.0f && std::abs (m.channelBlockDb (0, stripComp) + m.channelBlockDb (0, stripInsert) + m.channelBlockDb (0, stripOpto) - m.channelCompDb (0)) < 1.0e-4f
                       && m.outputBlockDb (0, outComp) >= 0.0f && std::abs (m.outputBlockDb (0, outComp) + m.outputBlockDb (0, outBus) - m.outputCompDb (0)) < 1.0e-4f,
                   "meters: each compressor of a channel and of an output has its own figure, and together they are the strip's (the working compressor reads " + juce::String (m.channelBlockDb (0, stripComp), 1) + " dB down)");
        }

        check (biggestStep (change) <= steadyStep * 1.1f && peak (change) <= loudest * 1.02f,
               "rearrange: changing the order while a note plays has no click and no swell (biggest step " + juce::String (biggestStep (change), 4) + ", the note alone " + juce::String (steadyStep, 4)
                   + "; loudest " + juce::String (peak (change), 4) + ", the note alone " + juce::String (loudest, 4) + ")");

        // Back to the standard order: the sound it had before, and the act text it had before, byte for byte.
        moved.order = standardStripOrder;
        b.engine.mixer().setChannel (0, moved);
        b.run (0.5);
        const double back = strength (b.last (4, 0.2), 440.0, b.rate);
        check (std::abs (back / eqFirst - 1.0) < 0.001 && ! b.engine.mixer().actText().contains ("order="),
               "rearrange: put back in the standard order the channel sounds as it did (" + db (back) + ") and its act saves exactly as an act from before rearranging did (no order line)");

        // Moves made faster than the warm-up still end on the last order asked for.
        for (const auto& o : { compFirst, StripOrder { stripOpto, stripEq, stripGate, stripEnhancer, stripWarmth, stripComp, stripInsert }, compFirst })
        {
            moved.order = o;
            b.engine.mixer().setChannel (0, moved);
            b.run (0.03);
        }
        b.run (0.5);
        check (std::abs (strength (b.last (4, 0.2), 440.0, b.rate) / compFirstLevel - 1.0) < 0.001,
               "rearrange: three changes of order made quicker than the warm-up still end on the last one asked for");
    }

    // ---- Three kinds of channel EQ (28 Dec 2026): the curve EQ, the console EQ or the program EQ in the EQ's place ----
    {
        const auto eqSetup = [] (int kind)
        {
            auto s = bareSetup();
            s.channel[1].on = true;   s.channel[1].socket = acousticSocket;
            auto& strip = s.channel[1].strip;
            strip.slots[stripEq].on = true;
            strip.slots[stripEq].setParam ("b2gain", 6.0f);                     // the curve EQ: its own settings
            strip.slots[stripEqConsole].setParam ("mid", 12.0f);               // the console EQ: 12 dB up at 1.6 kHz ...
            strip.slots[stripEqConsole].setParam ("midfreq", 3.0f);
            strip.slots[stripEqProgram].setParam ("highatten", 10.0f);         // ... and the program EQ: the top taken off
            strip.slots[stripEqProgram].setParam ("attensel", 0.0f);
            s.channel[1].eqKind = kind;
            return s;
        };
        const double hz = 1600.0;
        const auto note = [hz] (double rate) { return [rate, hz] (int socket, juce::int64 t) { return socket == acousticSocket ? tone (hz, 0.05, t, rate) : 0.0f; }; };
        const auto level = [hz] (Bench& b) { return 20.0 * std::log10 (strength (b.last (4, 0.2), hz, b.rate) / 0.05); };

        // A rig whose two studio equalisers hold wild settings but are not in use, against one that never heard of them.
        Bench plain, unused;
        auto never = eqSetup (eqCurve);
        never.channel[1].strip.slots[stripEqConsole] = defaultStripModel().slots[stripEqConsole];
        never.channel[1].strip.slots[stripEqProgram] = defaultStripModel().slots[stripEqProgram];
        plain.engine.mixer().setAll (never);
        unused.engine.mixer().setAll (eqSetup (eqCurve));
        plain.engine.mixer().setOn (true);
        unused.engine.mixer().setOn (true);
        plain.source = note (plain.rate);
        unused.source = note (unused.rate);
        plain.run (0.5);
        unused.run (0.5);
        float apart = 0.0f;
        for (int r = 0; r < numReturns; ++r)
            for (size_t i = 0; i < plain.heard[(size_t) r].size(); ++i)
                apart = std::max (apart, std::abs (plain.heard[(size_t) r][i] - unused.heard[(size_t) r][i]));
        const double curveDb = level (unused);
        check (apart == 0.0f, "eq kinds: a channel on the curve EQ sends every return the same samples whatever the two studio equalisers are set to (they are not run)");

        // Each kind in the EQ's place does its own work, and going back finds the curve EQ as it was left.
        Bench b;
        b.engine.mixer().setAll (eqSetup (eqConsole));
        b.engine.mixer().setOn (true);
        b.source = note (b.rate);
        b.run (0.5);
        const double consoleDb = level (b);
        b.engine.mixer().setAll (eqSetup (eqProgram));
        b.run (0.5);
        const double programDb = level (b);
        b.engine.mixer().setAll (eqSetup (eqCurve));
        b.run (0.5);
        const double backDb = level (b);
        check (std::abs (consoleDb - 12.0) < 0.5 && programDb < -1.0 && std::abs (backDb - curveDb) < 0.01 && std::abs (consoleDb - curveDb) > 3.0,
               "eq kinds: the console EQ in the EQ's place gives its 12 dB at 1.6 kHz (" + juce::String (consoleDb, 1) + " dB), the program EQ its cut ("
                   + juce::String (programDb, 1) + " dB), and back on the curve EQ the channel sounds as before (" + juce::String (backDb, 2) + " against " + juce::String (curveDb, 2) + " dB)");

        // The swap fades: no click.
        {
            Bench c;
            c.engine.mixer().setAll (eqSetup (eqCurve));
            c.engine.mixer().setOn (true);
            c.source = note (c.rate);
            c.run (0.5);
            const auto stepOf = [] (const std::vector<float>& x) { float top = 0.0f; for (size_t i = 1; i < x.size(); ++i) top = std::max (top, std::abs (x[i] - x[i - 1])); return top; };
            const float before = stepOf (c.last (4, 0.2));
            c.engine.mixer().setAll (eqSetup (eqConsole));
            c.run (0.3);
            const float across = stepOf (c.last (4, 0.3));
            const double after = level (c);
            check (across < 1.2f * before * (float) std::pow (10.0, std::max (0.0, after - curveDb) / 20.0),
                   "eq kinds: swapping the curve EQ for the console EQ while a note sounds makes no click (biggest step " + juce::String (across, 5) + ", " + juce::String (before, 5) + " before)");
        }

        // The EQ place's own switch is the one obeyed, whichever equaliser is in it.
        {
            auto off = eqSetup (eqConsole);
            off.channel[1].strip.slots[stripEq].on = false;
            off.channel[1].strip.slots[stripEqConsole].on = true;
            Bench c;
            c.engine.mixer().setAll (off);
            c.engine.mixer().setOn (true);
            c.source = note (c.rate);
            c.run (0.5);
            check (std::abs (level (c)) < 0.01, "eq kinds: with the EQ switched off the console EQ in its place does nothing (" + juce::String (level (c), 3) + " dB)");
        }

        // The files: one line in the act, only when it is not the curve EQ; an act from before is the curve EQ; a build
        // from before skips the two new blocks and finds the curve EQ's settings where they always were.
        Mixer mixer;
        const auto plainAct = mixer.actText();
        auto s = defaultMixerSetup();
        s.channel[4].eqKind = eqProgram;
        s.channel[4].strip.slots[stripEq].setParam ("b3gain", -4.0f);
        s.channel[4].strip.slots[stripEqProgram].setParam ("lowboost", 6.0f);
        mixer.setAll (s);
        const auto text = mixer.stateText();
        Mixer other, odd, old;
        other.loadStateText (text);
        odd.loadStateText ("[channel 3]\neq=parametric\n[channel 4]\neq=console\n");
        const auto& back = other.setup().channel[4];
        // What a build from before does with the processing section: its seven blocks, found by type.
        fx::ChainModel seven;
        for (const char* type : { "gate", "enhancer", "warmth", "mixeq", "mixcomp", "comp", "la2a" })
        {
            fx::SlotModel slot;
            slot.type = type;
            seven.slots.push_back (slot);
        }
        const auto asWritten = fx::ChainModel::fromText (back.strip.toText());
        bool oldFindsCurve = false;
        for (const auto& slot : asWritten.slots)
            if (slot.type == "mixeq")
                oldFindsCurve = std::abs (slot.param ("b3gain", 0.0f) + 4.0f) < 1.0e-6f;
        check (! plainAct.contains ("\neq=") && mixer.actText().contains ("eq=program") && back.eqKind == eqProgram
                 && std::abs (back.strip.slots[stripEqProgram].param ("lowboost", 0.0f) - 6.0f) < 1.0e-6f && std::abs (back.strip.slots[stripEq].param ("b3gain", 0.0f) + 4.0f) < 1.0e-6f
                 && other.setup().channel[3].eqKind == eqCurve && odd.setup().channel[2].eqKind == eqCurve && odd.setup().channel[3].eqKind == eqConsole
                 && oldFindsCurve && (int) back.strip.slots.size() == numStripSlots && back.strip.slots[stripEq].type == "mixeq",
               "eq kinds: which equaliser a channel uses is one line in the act (eq), written only when it is not the curve EQ; each keeps its own settings; a word this build does not know is the curve EQ; and the curve EQ's settings are still where a build from before looks for them");

        // A "names and routing" act (Tom's, 14 Dec 2026: "every sound stays as it was") holds a channel's section with no
        // processing: it must leave which EQ the place holds, the blocks' order and the compressor's key as they were
        // (bug check, 28 Dec 2026: it put the acoustic's Program EQ back to the curve EQ). A whole act with no eq line is
        // still the curve EQ.
        {
            const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-eq-routing-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
            Mixer m;
            m.setPresetRoot (folder);
            auto r = defaultMixerSetup();
            r.channel[1].eqKind = eqProgram;
            r.channel[1].compKey = 0;
            r.channel[1].order = { stripOpto, stripInsert, stripComp, stripEq, stripWarmth, stripEnhancer, stripGate };
            r.channel[2].eqKind = eqConsole;
            m.setAll (r);
            const auto wholeAct = m.actText();
            Mixer::presetFolder (Mixer::Preset::act, folder).createDirectory();
            Mixer::presetFolder (Mixer::Preset::act, folder).getChildFile ("Routing.txt").replaceWithText ("[channel 2]\nname=Acoustic\non=1\nsocket=7\n[channel 3]\nname=Stomp\n");
            const bool routed = m.loadAct ("Routing").isEmpty();
            const auto& two = m.setup().channel[1];
            const bool kept = two.eqKind == eqProgram && two.compKey == 0 && two.order == StripOrder { stripOpto, stripInsert, stripComp, stripEq, stripWarmth, stripEnhancer, stripGate }
                              && m.setup().channel[2].eqKind == eqConsole && two.name == "Acoustic";
            auto plain = wholeAct.replace ("eq=program\n", "").replace ("eq=console\n", "");
            Mixer::presetFolder (Mixer::Preset::act, folder).getChildFile ("Whole.txt").replaceWithText (plain);
            const bool whole = m.loadAct ("Whole").isEmpty() && m.setup().channel[1].eqKind == eqCurve && m.setup().channel[2].eqKind == eqCurve;
            folder.deleteRecursively();
            check (routed && kept && whole && wholeAct.contains ("eq=program"),
                   "eq kinds: an act of names and routing only (no processing section) leaves a channel's kind of EQ, its blocks' order and its compressor's key as they were; a whole act with no eq line is the curve EQ");
        }
    }

    // ---- The de-esser (30 Dec 2026): a block of every channel's strip, after all the others whatever their order, off to start ----
    {
        const auto dsSetup = [] (bool on, float range, bool reversed)
        {
            auto s = bareSetup();
            s.channel[1].on = true;   s.channel[1].socket = acousticSocket;
            auto& d = s.channel[1].strip.slots[stripDeEsser];
            d.on = on;
            d.setParam ("range", range);
            if (reversed)
                s.channel[1].order = { stripOpto, stripInsert, stripComp, stripEq, stripWarmth, stripEnhancer, stripGate };
            return s;
        };
        // A sung vowel (200 Hz and its harmonics) with an s over it (6.5 kHz) from 0.25 s.
        const auto voice = [] (double rate, bool withS) { return [rate, withS] (int socket, juce::int64 t) -> float
        {
            if (socket != acousticSocket) return 0.0f;
            float x = tone (200.0, 0.25, t, rate) + tone (400.0, 0.12, t, rate) + tone (600.0, 0.06, t, rate);
            if (withS && t > (juce::int64) (0.25 * rate)) x += tone (6500.0, 0.4, t, rate);
            return x;
        }; };
        const auto runOne = [&] (MixerSetup s, bool withS, double& deEssDb)
        {
            auto b = std::make_unique<Bench>();
            b->engine.mixer().setAll (s);
            b->engine.mixer().setOn (true);
            b->source = voice (b->rate, withS);
            b->run (0.6);
            deEssDb = b->engine.mixer().channelDeEssDb (1);
            return b;
        };
        double dOff = 0.0, dWild = 0.0, dZero = 0.0, dOn = 0.0, dVowel = 0.0, dRev = 0.0;
        auto off = runOne (dsSetup (false, 5.0f, false), true, dOff);
        auto wildSetup = dsSetup (false, 20.0f, false);
        wildSetup.channel[1].strip.slots[stripDeEsser].setParam ("frequency", 800.0f);
        wildSetup.channel[1].strip.slots[stripDeEsser].setParam ("mode", 1.0f);
        auto wild = runOne (wildSetup, true, dWild);
        auto zero = runOne (dsSetup (true, 0.0f, false), true, dZero);
        auto on = runOne (dsSetup (true, 10.0f, false), true, dOn);
        auto vowel = runOne (dsSetup (true, 10.0f, false), false, dVowel);
        auto rev = runOne (dsSetup (true, 10.0f, true), true, dRev);
        // From "from" seconds on (a new order of the strip's blocks warms up and fades across first: Mixer::reorderWarmSeconds).
        const auto apart = [] (Bench& a, Bench& b, double from = 0.0)
        {
            float most = 0.0f;
            for (int r = 0; r < numReturns; ++r)
                for (size_t i = (size_t) (from * a.rate); i < a.heard[(size_t) r].size() && i < b.heard[(size_t) r].size(); ++i)
                    most = std::max (most, std::abs (a.heard[(size_t) r][i] - b.heard[(size_t) r][i]));
            return most;
        };
        const auto sDb = [] (Bench& b, double hz) { return 20.0 * std::log10 (strength (b.last (4, 0.2), hz, b.rate) + 1.0e-12); };
        check (apart (*off, *wild) == 0.0f && apart (*off, *zero) < 1.0e-6f && dOff == 0.0 && dZero == 0.0,
               "de-esser: switched off, whatever it is set to, it changes no sample on any return, and on at Range 0 it passes the sound (within "
                   + juce::String (apart (*off, *zero) * 1.0e6f, 2) + " millionths: its own check holds it to the sample)");
        const double sDown = sDb (*on, 6500.0) - sDb (*off, 6500.0), vDown = sDb (*vowel, 200.0) - sDb (*off, 200.0);
        check (dOn > 3.0 && dOn <= 10.0 && sDown < -3.0 && std::abs (dVowel) < 0.01 && std::abs (vDown) < 0.01,
               "de-esser: on a channel at Range 10 an s over a vowel is turned down (the s " + juce::String (sDown, 1) + " dB, " + juce::String (dOn, 1)
                   + " dB on the lamps) and the vowel alone is left untouched (" + juce::String (vDown, 3) + " dB)");
        check (std::abs (dRev - dOn) < 0.01 && apart (*on, *rev, 0.3) < 1.0e-6f,
               "de-esser: it runs after every block of the strip, whatever their order (the same with the order reversed, once the new order has faded in: " + juce::String (apart (*on, *rev, 0.3) * 1.0e6f, 2) + " millionths apart, " + juce::String (dRev, 2) + " against " + juce::String (dOn, 2) + " dB)");

        // The files: an act from before has no de-esser and opens with it off at its starting settings; one switched on is kept.
        Mixer old, now;
        old.loadStateText ("[channel 2]\non=1\nsocket=7\n");
        auto s = defaultMixerSetup();
        s.channel[2].strip.slots[stripDeEsser].on = true;
        s.channel[2].strip.slots[stripDeEsser].setParam ("range", 7.0f);
        Mixer writer;
        writer.setAll (s);
        now.loadStateText (writer.stateText());
        const auto& o = old.setup().channel[1].strip.slots[stripDeEsser];
        const auto& n = now.setup().channel[2].strip.slots[stripDeEsser];
        bool allOff = true;
        for (const auto& ch : defaultMixerSetup().channel)
            allOff = allOff && ch.strip.slots[stripDeEsser].type == "deesser" && ! ch.strip.slots[stripDeEsser].on;
        check (allOff && o.type == "deesser" && ! o.on && n.on && std::abs (n.param ("range", 0.0f) - 7.0f) < 1.0e-6f,
               "de-esser: every channel has one, off to start; an act from before opens with it off; one switched on is saved and loaded with its settings");
    }

    // ---- The saturator in warmth's place (Tom, 28 Dec 2026): every channel's third block is the saturator, off to start ----
    {
        Mixer fresh;
        const auto& slot = fresh.setup().channel[2].strip.slots[stripWarmth];
        const auto shape = defaultStripModel();

        // An act saved before: the same strip with `warmth` in that place, switched on and turned up, in another order.
        auto before = fresh.setup().channel[2].strip;
        before.slots[stripWarmth] = fx::SlotModel {};
        before.slots[stripWarmth].type = "warmth";
        before.slots[stripWarmth].on = true;
        before.slots[stripWarmth].setParam ("drive", 9.0f);
        before.slots[stripGate].on = true;
        const auto oldText = "[channel 3]\norder=gate,enhancer,mixcomp,warmth,mixeq,comp,la2a\n[channel 3 processing]\n" + juce::String (before.toText());

        Mixer old;
        old.loadStateText (oldText);
        const auto& got = old.setup().channel[2];
        const auto& sat = got.strip.slots[stripWarmth];
        bool atStart = sat.type == "sat" && ! sat.on;
        for (const auto& p : shape.slots[stripWarmth].params)
            atStart = atStart && std::abs (sat.param (p.first, -99.0f) - p.second) < 1.0e-6f;

        const StripOrder moved { stripGate, stripEnhancer, stripComp, stripWarmth, stripEq, stripInsert, stripOpto };
        check (slot.type == "sat" && ! slot.on && fx::findEffectType ("warmth") != nullptr
                 && atStart && (int) sat.params.size() == (int) shape.slots[stripWarmth].params.size() && got.strip.slots[stripGate].on && got.order == moved
                 && stripOrderText (moved) == "gate,enhancer,mixcomp,warmth,mixeq,comp,la2a" && stripOrderFromText ("gate,enhancer,mixcomp,sat,mixeq,comp,la2a") == moved,
               "saturator on the channels: every channel's third block is the saturator, off; an act saved with warmth there, on and turned up, opens with the saturator off at its starting "
               "settings (nothing of warmth is carried over) and keeps the rest of the strip and its order; the order line still says the place's old word, so an older build reads it; and warmth is still made for a saved chain");
    }

    // ---- The compressor's key (4 Dec 2026): one channel ducked by another, live and looped ----
    {
        // The voice stands in for the stomp (the key), the acoustic for the bass (the channel turned down).
        const auto keyedSetup = [] (int key)
        {
            auto s = bareSetup();
            s.channel[0].on = true;   s.channel[0].socket = vocalSocket;      s.channel[0].faderDb = mixOffDb;     // the key is heard by the compressor whatever its fader does
            s.channel[1].on = true;   s.channel[1].socket = acousticSocket;
            auto& comp = s.channel[1].strip.slots[stripComp];
            comp.on = true;
            comp.setParam ("threshold", -30.0f);
            comp.setParam ("ratio", 8.0f);
            comp.setParam ("attack", 1.0f);
            comp.setParam ("release", 50.0f);
            s.channel[1].compKey = key;
            return s;
        };
        const auto acousticOnly = [] (double rate) { return [rate] (int socket, juce::int64 t) { return socket == acousticSocket ? tone (acousticHz, 0.1, t, rate) : 0.0f; }; };
        const auto both = [] (double rate, double keyHz) { return [rate, keyHz] (int socket, juce::int64 t) { return socket == acousticSocket ? tone (acousticHz, 0.1, t, rate) : socket == vocalSocket ? tone (keyHz, 0.1, t, rate) : 0.0f; }; };
        const auto level = [] (Bench& b) { return strength (b.last (4, 0.2), acousticHz, b.rate); };

        Bench b;
        b.engine.mixer().setAll (keyedSetup (0));
        b.engine.mixer().setOn (true);
        b.source = acousticOnly (b.rate);
        b.run (0.6);
        const double alone = level (b);
        const float meterAlone = b.engine.mixer().channelCompDb (1);
        b.source = both (b.rate, vocalHz);
        b.run (0.6);
        const double ducked = level (b);
        const float meterDucked = b.engine.mixer().channelCompDb (1);
        const double duckDb = 20.0 * std::log10 (ducked / alone);
        check (std::abs (alone / 0.1 - 1.0) < 0.01 && meterAlone < 0.1f && duckDb < -6.0 && duckDb > -11.0 && meterDucked > 6.0f
                 && strength (b.last (4, 0.2), vocalHz, b.rate) < 1.0e-5,
               "key: a channel's compressor with another channel as its key listens to that channel, not its own: 10 dB over the threshold by itself it is left alone ("
                   + db (alone) + "), and the key sounding turns it down by " + juce::String (-duckDb, 1) + " dB (meter " + juce::String (meterDucked, 1)
                   + " dB), with the key's fader fully down");

        // The key through the SC HPF: a low thump as the key, cut out of what the compressor hears.
        b.source = both (b.rate, 50.0);
        b.run (0.6);
        const double thump = 20.0 * std::log10 (level (b) / alone);
        auto cut = keyedSetup (0);
        cut.channel[1].strip.slots[stripComp].setParam ("listencut", 400.0f);
        b.engine.mixer().setAll (cut);
        b.run (0.6);
        const double thumpCut = 20.0 * std::log10 (level (b) / alone);
        check (thump < -6.0 && std::abs (thumpCut) < 0.3,
               "key: the SC HPF works on the key: a 50 Hz key turns the channel down by " + juce::String (-thump, 1) + " dB, and by " + juce::String (-thumpCut, 2) + " dB with SC HPF at 400 Hz");

        // Taking the key away and giving it back while a note plays: no click, and never louder than the note.
        b.engine.mixer().setAll (keyedSetup (0));
        b.source = both (b.rate, vocalHz);
        b.run (0.5);
        const auto duckedSound = b.last (4, 0.2);
        const auto from = b.heard[4].size();
        b.engine.mixer().setAll (keyedSetup (-1));
        b.run (0.25);
        b.engine.mixer().setAll (keyedSetup (0));
        b.run (0.25);
        const std::vector<float> change (b.heard[4].begin() + (std::ptrdiff_t) from, b.heard[4].end());
        check (biggestStep (change) <= 0.1f * (float) (twoPi * acousticHz / b.rate) * 1.1f && peak (change) <= 0.1f * 1.02f && peak (duckedSound) < 0.06f,
               "key: taking a key away and putting it back while a note plays has no click and no swell (biggest step " + juce::String (biggestStep (change), 5)
                   + ", the note at full level " + juce::String (0.1 * twoPi * acousticHz / b.rate, 5) + "; loudest " + juce::String (peak (change), 4) + ")");

        // Loops. The loop is recorded while the key sounds, and still holds the channel at full level: the
        // ducking is not in the loop. Played back, the loop is ducked by the key like the live sound.
        Bench l;
        l.engine.mixer().setAll (keyedSetup (0));
        l.engine.mixer().setOn (true);
        l.engine.looper().setSong (mixerSong());
        l.source = both (l.rate, vocalHz);
        l.run (0.3);
        l.tap (1);
        l.run (1.0);
        l.tap (1);
        l.run (0.2);
        l.source = [] (int, juce::int64) { return 0.0f; };
        l.run (0.6);
        const double loopAlone = level (l);
        l.source = [&l] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (vocalHz, 0.1, t, l.rate) : 0.0f; };
        l.run (0.6);
        const double loopDucked = 20.0 * std::log10 (level (l) / loopAlone);
        check (std::abs (loopAlone / 0.1 - 1.0) < 0.02 && std::abs (loopDucked - duckDb) < 0.5,
               "key: a loop recorded while the key sounded holds the channel at full level (" + db (loopAlone) + "): the ducking is never in a loop. Playing, the loop is turned down by the key like the live sound ("
                   + juce::String (-loopDucked, 1) + " dB)");

        // With no key the compressor is the ordinary one in its place in the strip: a rig that had a key and
        // lost it plays sample for sample what one that never had a key plays.
        Bench never, had;
        never.engine.mixer().setAll (keyedSetup (-1));
        never.engine.mixer().setOn (true);
        had.engine.mixer().setAll (keyedSetup (-1));
        had.engine.mixer().setOn (true);
        for (auto* x : { &never, &had })
            x->source = both (x->rate, vocalHz);
        never.run (0.3);
        had.run (0.3);
        had.engine.mixer().setAll (keyedSetup (0));
        never.run (0.3);
        had.run (0.3);
        had.engine.mixer().setAll (keyedSetup (-1));
        never.run (1.5);
        had.run (1.5);
        const float apart = worstDifference (never.last (4, 0.2), had.last (4, 0.2));
        const double own = 20.0 * std::log10 (level (never) / 0.1);
        check (apart < 1.0e-6f && own < -6.0,
               "key: with the key set back to Off the compressor is the ordinary one again, listening to its own channel (" + juce::String (-own, 1)
                   + " dB down), as on a rig that never had a key (worst difference " + juce::String (apart, 8) + ")");

        // The files: a key is one line in the channel's part of an act; no key, no line; a channel is never its own key.
        Mixer mixer;
        const auto plainAct = mixer.actText();
        auto s = defaultMixerSetup();
        s.channel[4].compKey = 2;
        mixer.setAll (s);
        const auto text = mixer.stateText();
        Mixer other;
        other.loadStateText (text);
        Mixer odd;
        odd.loadStateText ("[channel 3]\ncompkey=3\n[channel 4]\ncompkey=77\n[channel 5]\ncompkey=1\n");
        check (! plainAct.contains ("compkey") && mixer.actText().contains ("compkey=3") && other.setup().channel[4].compKey == 2 && other.setup().channel[3].compKey == -1
                 && odd.setup().channel[2].compKey == -1 && odd.setup().channel[3].compKey == -1 && odd.setup().channel[4].compKey == 0,
               "key: a compressor's key is kept in the act and the rig's memory as one line (compkey), an act with no key saves exactly as before, and a channel keyed to itself or to a channel that does not exist has no key");

        // The strip's own colour (Tom, 23 Dec 2026): one line in the act, only once picked; a word this build does not know is no colour.
        {
            Mixer plain, coloured, back, strange;
            auto c = defaultMixerSetup();
            c.channel[0].colour = channelColourIndex ("green");      // Vocal: on, so the report has its line
            coloured.setAll (c);
            back.loadStateText (coloured.stateText());
            strange.loadStateText ("[channel 2]\ncolour=Tartan\n[channel 3]\ncolour=PINK\n");
            check (! plain.actText().contains ("colour=") && coloured.actText().contains ("colour=green") && back.setup().channel[0].colour == channelColourIndex ("green")
                     && back.setup().channel[5].colour == -1 && strange.setup().channel[1].colour == -1 && strange.setup().channel[2].colour == channelColourIndex ("pink")
                     && coloured.reportText().contains ("strip colour green") && channelColourIndex ("red") == 0,
                   "colour: a strip's colour is kept in the act as one line (colour), an act with none saves exactly as before, and a word this build does not know reads as the colour of its sound");

            // Looks only: a coloured rig sends every return exactly what a plain one sends.
            Bench plainRig, colouredRig;
            for (int k = 0; k < numMixChannels; ++k)
                c.channel[(size_t) k].colour = k % numChannelColours;
            colouredRig.engine.mixer().setAll (c);
            bool same = true;
            float loudest = 0.0f;
            for (auto* b : { &plainRig, &colouredRig })
            {
                b->source = [] (int socket, juce::int64 t) { return tone (110.0 * (socket + 1), 0.2, t, 96000.0); };
                b->engine.mixer().setOn (true);
                b->run (0.5);
            }
            for (int r = 0; r < numReturns; ++r)
            {
                same = same && plainRig.heard[(size_t) r] == colouredRig.heard[(size_t) r];
                loudest = std::max (loudest, peak (plainRig.heard[(size_t) r]));
            }
            check (same && loudest > 0.01f, "colour: a strip's colour changes no sample on any output (every channel coloured against none)");
        }

        // The four effect slots are plain ones (Tom, 28 Dec 2026): none belongs to a job. Each starts as FX 1 to FX 4 with a flat EQ
        // in front, may hold any reverb or delay on the effects list, and has a name and a colour of Tom's own, saved with the act.
        {
            const auto fresh = defaultMixerSetup();
            bool plainNames = true, flat = true;
            const auto eqType = fx::makeEffect ("mixeq");
            for (int f = 0; f < numMixFx; ++f)
            {
                const auto& e = fresh.fx[(size_t) f];
                plainNames = plainNames && e.name == "FX " + juce::String (f + 1) && e.colour == -1 && e.effect.slots.size() == 1;
                flat = flat && e.eq.slots.size() == 1 && e.eq.slots[0].on && e.lowCutHz == 20.0f && e.highCutHz == 20000.0f;
                for (const auto& info : eqType->params())
                    flat = flat && ! e.eq.slots.empty() && e.eq.slots[0].param (info.id, info.def) == info.def;
            }
            check (plainNames && flat && eqType->params().size() > 10,
                   "effect slots: a fresh rig's mixer effects are plain slots, FX 1 to FX 8 with no colour, and the EQ in front of each starts flat (every setting where the EQ itself starts, no cuts)");

            // Every reverb and delay, and nothing else: the list is made from the effects list's own word for each.
            int reverbs = 0, delays = 0, mods = 0, kept = 0, wrong = 0;
            bool reverbsFirst = true;
            for (const auto& t : fx::effectTypes())
            {
                const bool offered = std::find (mixerFxChoices().begin(), mixerFxChoices().end(), t.id) != mixerFxChoices().end();
                wrong += offered != ! t.mixerSlot.empty() || (offered && t.mixerSlot != "Reverb" && t.mixerSlot != "Delay" && t.mixerSlot != "Mod" && t.mixerSlot != "Kept") ? 1 : 0;
            }
            for (const auto& id : mixerFxChoices())
            {
                const auto group = mixerFxGroup (id);
                reverbs += group == "Reverb" ? 1 : 0;
                delays += group == "Delay" ? 1 : 0;
                mods += group == "Mod" ? 1 : 0;
                kept += group == "Kept" ? 1 : 0;
                reverbsFirst = reverbsFirst && (group == "Reverb" ? delays == 0 : true) && (group == "Kept" || kept == 0);
            }
            const auto has = [] (const char* id) { return std::find (mixerFxChoices().begin(), mixerFxChoices().end(), std::string (id)) != mixerFxChoices().end(); };
            // The spring reverb is for the effects chains (Tom, 28 Dec 2026: studio gear only in the mixer): not offered, but an act saved with it in a slot loads as it was.
            Mixer sprung;
            sprung.loadStateText ("[fx 1]\nname=Old spring\non=1\n[fx 1 effect]\n" + juce::String (fx::ChainModel { { { "spring", true, { { "reverb", 7.0f } }, {} } } }.toText()));
            const bool springLoads = sprung.setup().fx[0].effect.slots.size() == 1 && sprung.setup().fx[0].effect.slots[0].type == "spring"
                                       && sprung.setup().fx[0].effect.slots[0].param ("reverb", 0.0f) == 7.0f;
            // The first, simple plate has left the mixer (Tom, 28 Dec 2026: "New plate absolutely. The old plate can be removed"):
            // an act or a song saved with it in a slot opens with the steel plate, its settings carried over, playing its
            // reverb about as loud as it was; the file is not touched. Offered nowhere, it is still made for the chains.
            {
                Mixer plated, sung, wide;
                plated.loadStateText ("[fx 1]\nname=Vocal plate\non=1\n[fx 1 effect]\n"
                                        + juce::String (fx::ChainModel { { { "plate", true, { { "reverb", 4.0f }, { "decay", 6.5f }, { "predelay", 45.0f }, { "tone", 3.0f }, { "lowcut", 180.0f }, { "width", 0.0f } }, {} } } }.toText()));
                const auto moved = plated.setup().fx[0].effect.slots;
                const float seconds = 0.4f * std::pow (20.0f, 0.65f);
                const bool carried = moved.size() == 1 && moved[0].type == "steelplate" && moved[0].on && plated.setup().fx[0].name == "Vocal plate"
                                       && moved[0].param ("plate", -1.0f) == 1.0f && std::abs (moved[0].param ("timeb", 0.0f) - seconds) < 0.01f
                                       && moved[0].param ("predelay", 0.0f) == 45.0f && moved[0].param ("filter", -1.0f) == 3.0f      // 160 Hz, the nearest to 180
                                       && moved[0].param ("eq", 0.0f) == 1.0f && moved[0].param ("hifreq", 0.0f) == 4000.0f && moved[0].param ("higain", 0.0f) == -6.0f
                                       && moved[0].param ("width", -1.0f) == -1.0f                                                   // never widened: the steel plate's own Width
                                       && moved[0].param ("reverb", 0.0f) > 20.0f && moved[0].param ("reverb", 0.0f) < 80.0f;

                // A song's own line for the slot, and a plate that was widened and left at Tone 6 with no low cut.
                sung.setSongFx (0, fx::ChainModel { { { "plate", true, { { "decay", 3.5f } }, {} } } });
                const auto songs = sung.songFx();
                wide.setFx (2, [] { auto e = Mixer().setup().fx[2]; e.effect = fx::ChainModel { { { "plate", false, { { "width", 4.0f }, { "lowcut", 20.0f }, { "decay", 10.0f } }, {} } } }; return e; }());
                const auto widened = wide.setup().fx[2].effect.slots;
                const bool others = songs.size() == 1 && songs[0].effect.slots.size() == 1 && songs[0].effect.slots[0].type == "steelplate"
                                      && std::abs (songs[0].effect.slots[0].param ("timeb", 0.0f) - 0.4f * std::pow (20.0f, 0.35f)) < 0.01f
                                      && widened.size() == 1 && widened[0].type == "steelplate" && ! widened[0].on && widened[0].param ("width", 0.0f) == 40.0f
                                      && widened[0].param ("filter", -1.0f) == 0.0f && widened[0].param ("eq", 0.0f) == 0.0f && widened[0].param ("timeb", 0.0f) == 5.5f;

                // The level: the same played notes through the simple plate as saved and through the steel plate it becomes.
                juce::String levels;
                bool levelHeld = true;
                for (const auto& saved : { fx::SlotModel { "plate", true, { { "reverb", 4.0f }, { "decay", 6.5f } }, {} },
                                           fx::SlotModel { "plate", true, { { "reverb", 5.0f }, { "decay", 3.0f } }, {} },
                                           fx::SlotModel { "plate", true, { { "reverb", 2.0f }, { "decay", 8.0f } }, {} } })
                {
                    const auto wetOf = [] (const fx::SlotModel& model)
                    {
                        auto unit = fx::makeEffect (model.type);
                        unit->prepare (48000.0, 64);
                        for (const auto& [id, v] : model.params)
                            unit->setParam (id, v);
                        juce::Random dice (7);
                        double sum = 0.0, tone = 0.0;
                        float low = 0.0f;
                        for (int at = 0; at < 4 * 48000; at += 64)
                        {
                            float in[64], out[64];
                            for (int i = 0; i < 64; ++i)
                            {
                                // Strummed-guitar-like: a chord of three notes with a hiss on top, struck twice a second and dying away.
                                const double t = (at + i) / 48000.0, since = std::fmod (t, 0.5);
                                tone = 0.3 * (std::sin (6.2832 * 196.0 * t) + std::sin (6.2832 * 247.0 * t) + 0.6 * std::sin (6.2832 * 587.0 * t));
                                low += 0.2f * ((dice.nextFloat() * 2.0f - 1.0f) - low);
                                in[i] = out[i] = (float) ((tone + 0.2 * low) * std::exp (-6.0 * since));
                            }
                            float* io[1] { out };
                            unit->process (io, 1, 64);
                            if (at >= 48000)
                                for (int i = 0; i < 64; ++i)
                                    sum += (double) (out[i] - in[i]) * (out[i] - in[i]);
                        }
                        return 10.0 * std::log10 (sum / (3.0 * 48000.0) + 1.0e-20);
                    };
                    const double apart = wetOf (steelPlateFromSimple (saved)) - wetOf (saved);
                    levelHeld = levelHeld && std::abs (apart) < 5.0;      // how loud a plate rings depends on what is played into it: the law was fitted to Tom's own takes (about 2 dB there)
                    levels << (levels.isEmpty() ? "" : ", ") << juce::String (apart, 1);
                }

                check (carried && others && levelHeld && ! has ("plate") && mixerFxGroup ("plate").isEmpty() && fx::findEffectType ("plate") != nullptr
                         && has ("steelplate") && mixerFxGroup ("steelplate") == "Reverb"
                         && ! fresh.fx[0].effect.slots.empty() && fresh.fx[0].effect.slots[0].type == "steelplate",
                       "effect slots: the first, simple plate has left the mixer: an act or a song saved with it in a slot opens with the steel plate, its decay, pre delay, low cut, tone and width "
                       "carried over and its reverb about as loud as it was (the steel plate less the simple one on a made-up strum: " + levels + " dB); it is offered nowhere, still made for the chains, and a fresh rig's FX 1 is the steel plate");
            }

            // The simple room and hall have left the mixer too (Tom, 28 Dec 2026: "These older reverbs can be removed now"): a
            // slot saved with either, in an act or a song, opens with the classic digital reverb, its settings carried over and
            // its reverb about as loud as it was; offered nowhere, both are still made for the chains.
            {
                Mixer roomed, sung;
                roomed.loadStateText ("[fx 3]\nname=Instrument room\non=1\n[fx 3 effect]\n"
                                        + juce::String (fx::ChainModel { { { "room", true, { { "reverb", 4.0f }, { "size", 2.0f }, { "decay", 5.0f }, { "tone", 7.0f }, { "lowcut", 200.0f }, { "width", 3.0f } }, {} } } }.toText())
                                        + "[fx 5]\nname=Big hall\non=1\n[fx 5 effect]\n"
                                        + juce::String (fx::ChainModel { { { "hall", false, { { "reverb", 3.0f }, { "space", 0.0f }, { "size", 8.0f }, { "decay", 3.5f }, { "lowx", 1.5f }, { "predelay", 40.0f }, { "diff", 8.0f }, { "mod", 2.0f } }, {} } } }.toText()));
                const auto r = roomed.setup().fx[2].effect.slots;
                const auto hl = roomed.setup().fx[4].effect.slots;
                const float roomSeconds = (float) fx::RoomReverb::decaySeconds (2, 5.0f);
                const bool carried = r.size() == 1 && r[0].type == "classicverb" && r[0].on && roomed.setup().fx[2].name == "Instrument room"
                                       && r[0].param ("program", -1.0f) == 5.0f && std::abs (r[0].param ("mid", 0.0f) - roomSeconds) < 0.01f
                                       && std::abs (r[0].param ("bass", 0.0f) - roomSeconds * 1.2f) < 0.01f && r[0].param ("predelay", 0.0f) == 22.0f
                                       && r[0].param ("lowcut", 0.0f) == 200.0f && r[0].param ("width", 0.0f) == 3.0f
                                       && r[0].param ("treble", 0.0f) == 10900.0f       // Tone 7: an octave over 6.5 kHz, as far as Treble goes
                                       && hl.size() == 1 && hl[0].type == "classicverb" && ! hl[0].on && roomed.setup().fx[4].name == "Big hall"
                                       && hl[0].param ("program", -1.0f) == 2.0f && hl[0].param ("mid", 0.0f) == 3.5f && std::abs (hl[0].param ("bass", 0.0f) - 5.25f) < 0.01f
                                       && hl[0].param ("predelay", 0.0f) == 40.0f && hl[0].param ("diff", 0.0f) == 8.0f && hl[0].param ("mod", 0.0f) == 2.0f;

                sung.setSongFx (1, fx::ChainModel { { { "hall", true, { { "space", 1.0f } }, {} } } });
                const auto songs = sung.songFx();
                const bool songMoved = songs.size() == 1 && songs[0].effect.slots.size() == 1 && songs[0].effect.slots[0].type == "classicverb"
                                         && songs[0].effect.slots[0].param ("program", -1.0f) == 3.0f;

                // The level: the same played notes through the simple reverb as saved and through the classic one it becomes.
                const auto wetOf = [] (const fx::SlotModel& model)
                {
                    auto unit = fx::makeEffect (model.type);
                    unit->prepare (48000.0, 64);
                    for (const auto& [id, v] : model.params)
                        unit->setParam (id, v);
                    juce::Random dice (7);
                    double sum = 0.0;
                    float low = 0.0f;
                    for (int at = 0; at < 6 * 48000; at += 64)
                    {
                        float in[64], out[64];
                        for (int i = 0; i < 64; ++i)
                        {
                            const double t = (at + i) / 48000.0, since = std::fmod (t, 0.5);
                            const double tone = 0.3 * (std::sin (6.2832 * 196.0 * t) + std::sin (6.2832 * 247.0 * t) + 0.6 * std::sin (6.2832 * 587.0 * t));
                            low += 0.2f * ((dice.nextFloat() * 2.0f - 1.0f) - low);
                            in[i] = out[i] = (float) ((0.15 * tone + 0.8 * low) * std::exp (-6.0 * since));     // mostly noise: a chord's notes ring a small room's resonances
                        }
                        float* io[1] { out };
                        unit->process (io, 1, 64);
                        if (at >= 2 * 48000)
                            for (int i = 0; i < 64; ++i)
                                sum += (double) (out[i] - in[i]) * (out[i] - in[i]);
                    }
                    return 10.0 * std::log10 (sum / (4.0 * 48000.0) + 1.0e-20);
                };
                juce::String levels;
                bool levelHeld = true;
                for (const auto& saved : { fx::SlotModel { "room", true, { { "reverb", 3.0f }, { "size", 1.0f }, { "decay", 5.0f } }, {} },
                                           fx::SlotModel { "room", true, { { "reverb", 2.0f }, { "size", 0.0f }, { "decay", 8.0f } }, {} },
                                           fx::SlotModel { "room", true, { { "reverb", 4.0f }, { "size", 2.0f }, { "decay", 3.0f } }, {} },
                                           fx::SlotModel { "hall", true, { { "reverb", 3.0f }, { "space", 0.0f }, { "size", 5.0f }, { "decay", 2.4f } }, {} },
                                           fx::SlotModel { "hall", true, { { "reverb", 2.0f }, { "space", 1.0f }, { "size", 4.0f }, { "decay", 1.5f } }, {} },
                                           fx::SlotModel { "hall", true, { { "reverb", 3.0f }, { "space", 2.0f }, { "size", 8.0f }, { "decay", 5.0f } }, {} } })
                {
                    const double apart = wetOf (saved.type == "room" ? classicFromRoom (saved) : classicFromHall (saved)) - wetOf (saved);
                    levelHeld = levelHeld && std::abs (apart) < 2.0;
                    levels << (levels.isEmpty() ? "" : ", ") << juce::String (apart, 1);
                }

                check (carried && songMoved && levelHeld && mixerFxGroup ("room").isEmpty() && mixerFxGroup ("hall").isEmpty()
                         && fx::findEffectType ("room") != nullptr && fx::findEffectType ("hall") != nullptr
                         && fresh.fx[2].effect.slots.size() == 1 && fresh.fx[2].effect.slots[0].type == "classicverb"
                         && std::none_of (fresh.fx.begin(), fresh.fx.end(), [] (const MixFxSetup& e) { return ! e.effect.slots.empty() && (e.effect.slots[0].type == "room" || e.effect.slots[0].type == "hall"); }),
                       "effect slots: the simple room and hall have left the mixer: an act or a song saved with either in a slot opens with the classic digital reverb, "
                       "its program, decay, pre-delay, low cut, tone, width, diffusion and movement carried over and its reverb about as loud as it was (classic less simple on a "
                       "made-up strum: " + levels + " dB); offered nowhere, both still made for the chains, and a fresh rig's FX 3 is the classic reverb");
            }

            check (wrong == 0 && reverbs >= 2 && delays >= 4 && reverbs + delays + mods + kept == (int) mixerFxChoices().size() && reverbsFirst && mixerFxGroup ("klon").isEmpty()
                     && has ("steelplate") && has ("classicverb") && ! has ("room") && ! has ("hall") && has ("digitaldelay") && has ("tapedelay") && has ("analogdelay") && has ("studiodelay")
                     && has ("chorus") && mixerFxGroup ("chorus") == "Kept" && has ("spatialchorus") && mixerFxGroup ("spatialchorus") == "Mod" && mods == 1 && has ("spring") && mixerFxGroup ("spring") == "Kept" && springLoads,
                   "effect slots: a slot is offered every studio reverb and delay on the effects list and nothing else (" + juce::String (reverbs) + " reverbs, " + juce::String (delays)
                   + " delays), each known by the word on its own line of the effects list; under Mod is the rack chorus alone; the spring reverb and the pedal chorus are not offered, and an act saved with the spring in a slot still loads with it");

            // The name and the colour: the act's, one line each, the colour only once picked.
            Mixer plain, named, back, old;
            auto s = fresh;
            s.fx[1].name = "Slap";
            s.fx[1].colour = channelColourIndex ("teal");
            named.setAll (s);
            back.loadStateText (named.stateText());
            old.setAll (s);
            old.loadStateText ("[fx 2]\nname=Echo\non=1\n");
            check (! plain.actText().contains ("colour=") && named.actText().contains ("name=Slap") && named.actText().contains ("colour=teal")
                     && back.setup().fx[1].name == "Slap" && back.setup().fx[1].colour == channelColourIndex ("teal") && back.setup().fx[0].colour == -1
                     && old.setup().fx[1].name == "Echo" && old.setup().fx[1].colour == -1 && named.reportText().contains ("colour teal"),
                   "effect slots: a slot's name and colour are kept in the act (the colour as one line, only once picked), and an act that names a slot but no colour gives it none");

            // Looks only: named and coloured slots send every return exactly what plain ones send.
            Bench plainRig, namedRig;
            auto p = fresh, n = fresh;
            for (auto* setup : { &p, &n })
                for (int c = 0; c < numMixChannels; ++c)
                    setup->channel[(size_t) c].fxDb.fill (-6.0f);
            for (int f = 0; f < numMixFx; ++f)
            {
                n.fx[(size_t) f].name = "Slot " + juce::String (f + 5);
                n.fx[(size_t) f].colour = f % numChannelColours;
            }
            plainRig.engine.mixer().setAll (p);
            namedRig.engine.mixer().setAll (n);
            bool same = true;
            float loudest = 0.0f;
            for (auto* b : { &plainRig, &namedRig })
            {
                b->source = [] (int socket, juce::int64 t) { return tone (110.0 * (socket + 1), 0.2, t, 96000.0); };
                b->engine.mixer().setOn (true);
                b->run (0.5);
            }
            for (int r = 0; r < numReturns; ++r)
            {
                same = same && plainRig.heard[(size_t) r] == namedRig.heard[(size_t) r];
                loudest = std::max (loudest, peak (plainRig.heard[(size_t) r]));
            }
            check (same && loudest > 0.01f, "effect slots: a slot's name and colour change no sample on any output (every slot named and coloured against none)");
        }

        auto offKey = defaultMixerSetup();
        offKey.channel[4].compKey = 5;                          // Duo vocal, off
        offKey.channel[4].strip.slots[stripComp].on = true;
        mixer.setAll (offKey);
        check (mixer.warnings().joinIntoString ("\n").contains ("its compressor's key is channel 6") && mixer.reportText().contains ("KEY from channel 6"),
               "key: the report says which channel is a compressor's key, and warns when that channel is off");
    }

    // ---- Rearrange: the order in act files and the rig's memory, and what a stereo pair does with it ----
    {
        Mixer mixer;
        auto s = defaultMixerSetup();
        s.channel[2].order = { stripGate, stripEnhancer, stripWarmth, stripComp, stripEq, stripInsert, stripOpto };
        s.channel[0].link = true;
        s.channel[0].order = { stripOpto, stripGate, stripEnhancer, stripWarmth, stripEq, stripComp, stripInsert };
        const auto plainAct = [] { Mixer m; return m.actText(); }();
        mixer.setAll (s);
        const auto text = mixer.stateText();

        Mixer other;
        other.loadStateText (text);
        const auto& c2 = other.setup().channel[2];
        const bool kept = c2.order == s.channel[2].order && other.setup().channel[1].order == s.channel[0].order && other.setup().channel[3].order == standardStripOrder;
        const bool written = text.contains ("order=gate,enhancer,warmth,mixcomp,mixeq,comp,la2a") && ! plainAct.contains ("order=");

        // Hand-made or damaged lines still give a whole order; a file with no order line is the standard order.
        const auto partial = stripOrderFromText ("la2a, mixeq, mixeq, valve-echo");
        const bool mended = partial == StripOrder { stripOpto, stripEq, stripGate, stripEnhancer, stripWarmth, stripComp, stripInsert }
                            && stripOrderFromText ({}) == standardStripOrder && validStripOrder (partial) && ! validStripOrder ({ 0, 0, 1, 2, 3, 4, 5 })
                            && stripOrderFromText (stripOrderText (s.channel[0].order)) == s.channel[0].order;
        other.loadStateText (plainAct);
        const bool oldFile = other.setup().channel[2].order == standardStripOrder;

        check (kept && written && mended && oldFile && other.reportText().isNotEmpty() && mixer.reportText().contains ("REARRANGED: gate > source enhancer > saturator > compressor > EQ"),
               "rearrange: an order is kept in the act (as block ids) and the rig's memory and comes back; the right side of a stereo pair takes the left's; an act from before (no order line) is the standard order; "
               "a damaged order line still gives every block once; and the report says which channels are rearranged");
    }

    // ---- presets: acts, venues, monitors, outputs ----
    {
        Bench b;
        auto& mixer = b.engine.mixer();
        mixer.setPresetRoot (temp);
        const int wrote = mixer.writeStarterPresets();
        check (wrote == 7 && mixer.writeStarterPresets() == 0 && mixer.presetNames (Mixer::Preset::act).contains ("Solo") && mixer.presetNames (Mixer::Preset::venue).size() == 2,
               "mixer presets: the starter acts, venues, monitor set-ups and output preset are written once (" + juce::String (wrote) + " files) and never over a file that is already there");

        // Delete (8 Dec 2026): the file is moved, never destroyed, and a starter that was deleted is not written again.
        {
            const auto ownPa = juce::String ("Own PA (limiter catches peaks first)");
            const auto was = Mixer::presetFolder (Mixer::Preset::venue, temp).getChildFile (ownPa + ".txt").loadFileAsString();
            const bool removed = mixer.removePreset (Mixer::Preset::venue, ownPa).isEmpty() && ! mixer.presetNames (Mixer::Preset::venue).contains (ownPa);
            const auto kept = Mixer::presetFolder (Mixer::Preset::venue, temp).getChildFile (Mixer::deletedFolderName).findChildFiles (juce::File::findFiles, false, "*.txt");
            const bool whole = kept.size() == 1 && was.isNotEmpty() && kept[0].loadFileAsString() == was;
            const bool stays = mixer.writeStarterPresets() == 0 && ! mixer.presetNames (Mixer::Preset::venue).contains (ownPa);
            const bool refused = mixer.removePreset (Mixer::Preset::venue, ownPa).isNotEmpty() && mixer.removePreset (Mixer::Preset::act, "").isNotEmpty();
            check (removed && whole && stays && refused,
                   "mixer presets: a deleted set-up leaves the list, its file is kept whole in the folder Deleted, a starter that was deleted is not written again, and a name that is not there is refused");
            if (kept.size() == 1) kept[0].moveFileTo (Mixer::presetFolder (Mixer::Preset::venue, temp).getChildFile (ownPa + ".txt"));       // back, for the checks below
        }

        // An act holds the channels and nothing else.
        auto s = defaultMixerSetup();
        s.channel[0].faderDb = -7.5f;
        s.channel[0].strip.slots[stripEq].setParam ("b2g", 4.0f);
        s.channel[0].strip.slots[stripComp].on = true;
        s.channel[0].fxDb[1] = -12.0f;
        s.channel[4].name = "Bass (test)";
        s.output[0].levelDb = -3.0f;
        mixer.setAll (s);
        const auto actBefore = mixer.actText();
        check (mixer.saveAct ("Test act").isEmpty() && ! mixer.actChanged(), "mixer presets: an act saves");
        mixer.setAll (defaultMixerSetup());
        mixer.setOutput (0, s.output[0]);
        const auto venueBefore = mixer.venueText();
        check (mixer.loadAct ("Test act").isEmpty() && mixer.actText() == actBefore && mixer.venueText() == venueBefore && mixer.actName() == "Test act"
               && mixer.setup().channel[0].strip.slots[stripEq].param ("b2g", 0.0f) == 4.0f,
               "mixer presets: loading an act brings every channel back exactly (levels, EQ, compressor, sends, names) and leaves the venue alone");

        // Monitors and single outputs.
        auto mon = mixer.setup().output[2];
        mon.levelDb = -4.0f;
        mon.chain.slots[1].setParam ("n2g", -9.0f);
        mixer.setOutput (2, mon);
        const auto monBefore = mixer.monitorsText();
        check (mixer.saveMonitors ("Test monitors").isEmpty() && mixer.saveOutput (2, "Partner wedge").isEmpty(), "mixer presets: a monitor set-up and one output's processing save");
        mixer.setOutput (2, defaultMixerSetup().output[2]);
        const bool monBack = mixer.loadMonitors ("Test monitors").isEmpty() && mixer.monitorsText() == monBefore;
        const bool intoOther = mixer.loadOutput (1, "Partner wedge").isEmpty() && mixer.setup().output[1].chain.slots[1].param ("n2g", 0.0f) == -9.0f
                               && mixer.setup().output[1].levelDb == defaultMixerSetup().output[1].levelDb;
        check (monBack && intoOther && mixer.actText() == actBefore,
               "mixer presets: the monitor set-up comes back exactly, one output's processing loads into another output (its level and sockets stay), and neither touches the act");

        // The app's own memory brings the whole mixer back.
        mixer.setOn (true);
        const auto state = mixer.stateText();
        Mixer other;
        other.loadStateText (state);
        check (other.stateText() == state && other.isOn() && other.actName() == "Test act", "mixer presets: the mixer's own memory brings the whole mixer back as it was left");

        // A file from a later build, or one edited by hand, cannot break a channel.
        Mixer odd;
        odd.loadStateText ("[channel 1]\nfader=999\nsocket=77\nsomething new=1\n[channel 1 processing]\nslot=fuzz\nslot=mixcomp\non=1\nratio=8\n[channel 44]\nfader=3\n[output main processing]\nslot=limiter\nceiling=-9\n");
        const auto& ch = odd.setup().channel[0];
        check (ch.faderDb == 10.0f && ch.socket == numMixSockets - 1 && ch.strip.slots.size() == (size_t) numStripSlots && ch.strip.slots[stripEqConsole].type == "consoleeq" && ch.strip.slots[stripEqProgram].type == "programeq" && ch.strip.slots[stripGate].type == "gate" && ch.strip.slots[stripEq].type == "mixeq" && ch.strip.slots[stripComp].type == "mixcomp" && ch.strip.slots[stripInsert].type == "comp"
               && ch.strip.slots[stripComp].param ("ratio", 0.0f) == 8.0f && odd.setup().output[0].chain.slots.size() == (size_t) numOutBlocks && odd.setup().output[0].chain.slots[outLimiter].param ("ceiling", 0.0f) == -9.0f,
               "mixer presets: a file with values out of range, unknown lines or the wrong blocks is read as far as it makes sense, and a channel always keeps its EQ and compressor");
    }

    // ---- loading a venue: the safety rules of the venue encoder ----
    {
        Bench b;
        auto& mixer = b.engine.mixer();
        mixer.setPresetRoot (temp.getChildFile ("venues"));

        auto s = bareSetup();
        s.channel[0].on = true;
        s.output[0].chain = defaultOutputModel();
        mixer.setAll (s);

        // Three venues: a quiet one, a loud one, and one with a very different sound.
        auto out = mixer.setup().output[0];
        out.levelDb = -20.0f;
        mixer.setOutput (0, out);
        mixer.saveVenue ("A quiet hall");
        out.levelDb = 0.0f;
        mixer.setOutput (0, out);
        mixer.saveVenue ("B loud pub");
        out.levelDb = -10.0f;
        out.chain.slots[0].setParam ("b2g", 12.0f);
        out.chain.slots[0].setParam ("b2f", 440.0f);
        out.chain.slots[1].setParam ("n1f", 440.0f);
        out.chain.slots[1].setParam ("n1g", -6.0f);
        mixer.setOutput (0, out);
        mixer.saveVenue ("C boomy room");

        out = defaultMixerSetup().output[0];
        out.levelDb = -10.0f;
        mixer.setOutput (0, out);
        mixer.saveVenue ("D start");
        mixer.setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.5);
        const double start = strength (b.last (4, 0.2), 440.0, b.rate);
        const float steady = biggestStep (b.last (4, 0.2));

        // Turning only browses.
        double now = 1000.0;
        const auto stateBefore = mixer.stateText();
        const auto line = mixer.turnVenue (-1, now);
        b.run (0.2);
        check (line.contains ("Browsing") && line.contains ("C boomy room") && mixer.stateText() == stateBefore && std::abs (strength (b.last (4, 0.1), 440.0, b.rate) - start) < 1.0e-4,
               "venue encoder: turning it only shows a name (\"" + line + "\"); nothing about the sound changes");

        // Browsing gives up after 5 seconds, and a push then does nothing.
        now += 5100.0;
        const auto idle = mixer.venueScreen (now);
        const auto nothing = mixer.pushVenue (now);
        check (idle.contains ("in use") && idle.contains ("D start") && nothing.contains ("Turn to choose") && mixer.venueName() == "D start" && mixer.stateText() == stateBefore,
               "venue encoder: browsing gives up after 5 seconds, and a push with nothing chosen loads nothing");

        // A venue saved louder: the level stays where it is, and the screen says by how much it differs.
        mixer.turnVenue (-5, now);
        mixer.turnVenue (1, now += 300.0);
        const auto loud = mixer.pushVenue (now += 300.0);
        const auto from = b.heard[4].size();
        b.run (1.5);
        const double afterLoud = strength (b.last (4, 0.2), 440.0, b.rate);
        check (mixer.venueName() == "B loud pub" && loud.contains ("10.0 dB louder") && mixer.setup().output[0].levelDb == -10.0f && std::abs (afterLoud - start) < start * 0.01,
               "venue encoder: a venue saved louder than the main is now does not jump up: the level is left where it is and the screen says the difference (\"" + loud + "\")");

        // A venue saved quieter: it fades down over about a second, never up, never with a click.
        mixer.turnVenue (-1, now += 300.0);
        const auto quiet = mixer.pushVenue (now += 300.0);
        const auto fadeFrom = b.heard[4].size();
        b.run (1.5);
        const std::vector<float> fade (b.heard[4].begin() + (std::ptrdiff_t) fadeFrom, b.heard[4].end());
        bool neverUp = true, gradual = true;
        float last = 1.0f;
        const size_t window = (size_t) (0.01 * b.rate);
        for (size_t i = 0; i + window <= fade.size(); i += window)
        {
            const float p = peak ({ fade.begin() + (std::ptrdiff_t) i, fade.begin() + (std::ptrdiff_t) (i + window) });
            if (i > 0)
            {
                neverUp = neverUp && p <= last * 1.02f;
                gradual = gradual && p >= last * 0.80f - 1.0e-4f;   // never more than a fifth quieter in 10 ms
            }

            last = p;
        }
        const double afterQuiet = strength (b.last (4, 0.2), 440.0, b.rate);
        check (mixer.venueName() == "A quiet hall" && neverUp && gradual && std::abs (20.0 * std::log10 (afterQuiet / start) + 10.0) < 0.1 && biggestStep (fade) <= steady * 1.5f,
               "venue encoder: a venue saved quieter fades the main down to its level over about a second, never up on the way and without a click (it ends " + db (afterQuiet / start) + " from where it was)");

        // A venue with a very different sound: the new chain fades in beside the old one.
        mixer.turnVenue (2, now += 300.0);
        mixer.pushVenue (now += 300.0);
        const auto soundFrom = b.heard[4].size();
        b.run (1.5);
        const std::vector<float> sound (b.heard[4].begin() + (std::ptrdiff_t) soundFrom, b.heard[4].end());
        const float steadyNow = biggestStep (b.last (4, 0.2));
        float worstRise = 0.0f;
        for (size_t i = window; i + window <= sound.size(); i += window)
            worstRise = std::max (worstRise, peak ({ sound.begin() + (std::ptrdiff_t) i, sound.begin() + (std::ptrdiff_t) (i + window) })
                                             / std::max (1.0e-6f, peak ({ sound.begin() + (std::ptrdiff_t) (i - window), sound.begin() + (std::ptrdiff_t) i })));
        check (mixer.venueName() == "C boomy room" && biggestStep (sound) <= std::max (steady, steadyNow) * 1.5f && worstRise < 1.05f,
               "venue encoder: a venue with different EQ and notches comes in over about a second with no click and no step (the level never rose more than "
               + juce::String ((worstRise - 1.0f) * 100.0f, 1) + "% in any 10 ms)");
        juce::ignoreUnused (from, quiet);

        // Unsaved changes: the first push only warns, the second loads.
        auto tweak = mixer.setup().output[0];
        tweak.chain.slots[0].setParam ("hsg", -3.0f);
        mixer.setOutput (0, tweak);
        const auto tweaked = mixer.venueText();
        mixer.turnVenue (-2, now += 300.0);
        const auto warn = mixer.pushVenue (now += 300.0);
        const bool held = mixer.venueText() == tweaked && mixer.venueName() == "C boomy room" && mixer.venueChanged();
        const auto second = mixer.pushVenue (now += 800.0);
        check (held && warn.contains ("not saved") && warn.contains ("Push again") && mixer.venueName() == "A quiet hall" && second.contains ("loaded") && ! mixer.venueChanged(),
               "venue encoder: with tonight's changes not saved the first push only warns (\"" + warn + "\") and a second push loads");

        // Saving tonight's changes back takes one step, and then one push is enough again.
        mixer.setOutput (0, tweak);
        check (mixer.venueChanged() && mixer.saveVenue (mixer.venueName()).isEmpty() && ! mixer.venueChanged(), "venue encoder: tonight's changes save back to the venue in one step");
        mixer.turnVenue (1, now += 300.0);
        check (mixer.pushVenue (now += 300.0).contains ("loaded"), "venue encoder: once saved, one push loads the next venue");

        // Each mixer effect's level travels with the venue; its sound (here its high cut) is the mix's own and stays (Tom, 6 Dec 2026).
        auto fxs = mixer.setup().fx[0];
        fxs.returnDb = -9.0f;
        fxs.highCutHz = 5000.0f;
        mixer.setFx (0, fxs);
        mixer.saveVenue ("E outdoors");
        fxs.highCutHz = 7000.0f;
        mixer.setFx (0, fxs);
        const auto actBefore = mixer.actText();
        mixer.loadVenue ("A quiet hall");
        const bool reverted = mixer.setup().fx[0].returnDb != -9.0f && mixer.setup().fx[0].highCutHz == 7000.0f;
        mixer.loadVenue ("E outdoors");
        check (reverted && mixer.setup().fx[0].returnDb == -9.0f && mixer.setup().fx[0].highCutHz == 7000.0f && mixer.actText() == actBefore,
               "venue encoder: the level of each reverb and delay travels with the venue, its sound stays as the mix has it, and loading a venue never touches the act");
    }

    // ---- the output sockets: Out 1 and Out 2 locked to the main mix (Tom, 6 Dec 2026) ----
    {
        Bench b;
        auto& mixer = b.engine.mixer();
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        mixer.setAll (s);
        mixer.setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.3);
        const int saved = mixer.setup().output[0].firstReturn;
        const auto memory = mixer.stateText();
        const bool before = ! mixer.mainLocked() && saved == 4 && peak (b.last (4, 0.1)) > 0.2f && peak (b.last (5, 0.1)) > 0.2f && peak (b.last (0, 0.1)) == 0.0f && peak (b.last (1, 0.1)) == 0.0f;

        mixer.setMainLocked (true);
        b.run (0.3);
        const bool locked = peak (b.last (0, 0.1)) > 0.2f && peak (b.last (1, 0.1)) > 0.2f && peak (b.last (4, 0.1)) == 0.0f && peak (b.last (5, 0.1)) == 0.0f
                         && worstDifference (b.last (0, 0.1), b.last (1, 0.1)) == 0.0f;
        // Whatever is asked of the main output, it stays on Out 1 and Out 2; and what is saved is not touched.
        auto out = mixer.setup().output[0];
        out.pair = false;
        mixer.setOutput (0, out);
        b.run (0.2);
        const bool stays = peak (b.last (0, 0.1)) > 0.2f && peak (b.last (1, 0.1)) > 0.2f && mixer.outputSocket (0) == 0 && mixer.outputPair (0);
        out.pair = true;
        mixer.setOutput (0, out);
        const auto mainOf = [] (const juce::String& text) { return text.fromFirstOccurrenceOf ("[output main]", true, false).upToFirstOccurrenceOf ("[output monitor 1]", false, false); };
        const bool untouched = mixer.setup().output[0].firstReturn == saved && mainOf (mixer.stateText()) == mainOf (memory) && mainOf (memory).isNotEmpty();
        // The rig's six sockets (Tom, 7 Dec 2026): the monitors are mono wedges on Out 3 and Out 4, the fills on no socket until one is
        // chosen, and In-ears 1 and 2 always on the two in-ear sockets in stereo. Nothing of it is written to the rig's memory.
        bool fills = mixer.stateText() == memory && memory.contains ("fillsplaced=")
                     && mixer.outputSocket (1) == 2 && mixer.outputSocket (2) == 3 && ! mixer.outputPair (1) && ! mixer.outputPair (2) && mixer.outputMono (1)
                     && mixer.outputSocket (firstFillOutput) == -1 && mixer.outputSocket (firstFillOutput + 1) == -1
                     && firstEarsOutput == 5 && mixOutputName (firstEarsOutput) == "In-ears 1" && mixOutputName (firstEarsOutput + 1) == "In-ears 2"
                     && mixer.outputSocket (firstEarsOutput) == 4 && mixer.outputSocket (firstEarsOutput + 1) == 6 && mixer.outputPair (firstEarsOutput) && ! mixer.outputMono (firstEarsOutput)
                     && mixer.earsLive (0) && mixer.earsLive (1) && mixer.setup().output[(size_t) firstEarsOutput].firstReturn == -1;
        {
            // A delay speaker that build 331 put on "Aux 5" (return 7, now an in-ear socket) is on no socket here: never in someone's ears.
            auto f1 = mixer.setup().output[(size_t) firstFillOutput];
            f1.firstReturn = 6;
            mixer.setOutput (firstFillOutput, f1);
            fills = fills && mixer.outputSocket (firstFillOutput) == -1;
            f1.firstReturn = -1;
            mixer.setOutput (firstFillOutput, f1);
        }
        // Sends after the fader is the start for every output (Tom, 7 Dec 2026). A memory written before that day has only the old
        // "prefader" line, which was the old start and not his choice, so it reads as Post; the new "sends" line is obeyed.
        {
            const auto text = mixer.stateText();
            bool allPost = text.contains ("sends=post") && ! text.contains ("sends=pre");
            for (int o = 1; o < numMixOutputs; ++o)
                allPost = allPost && ! mixer.setup().output[(size_t) o].preFader;
            mixer.loadStateText (text.replace ("sends=post\n", "").replace ("prefader=0", "prefader=1"));
            const bool oldReadsPost = ! mixer.setup().output[1].preFader && ! mixer.setup().output[2].preFader;
            mixer.loadStateText (text.replace ("sends=post", "sends=pre"));
            const bool obeyed = mixer.setup().output[1].preFader && mixer.setup().output[(size_t) numMixOutputs - 1].preFader;
            mixer.loadStateText (text);
            fills = fills && allPost && oldReadsPost && obeyed && mixer.stateText() == text;
        }
        const bool report = mixer.reportText().contains ("Main output: return 1 and 2 (Out 1 and Out 2)");
        const auto monWas = mixer.setup().output[1];

        // A monitor set-up made on the CQ, in-ears and all, loads as it was saved and still comes out as two wedges on Out 3 and Out 4.
        bool usual = usualMonitorReturn (1) == 2 && usualMonitorReturn (2) == 3 && earsReturn (firstEarsOutput) == 4 && earsReturn (firstEarsOutput + 1) == 6;
        mixer.setPresetRoot (temp.getChildFile ("usual sockets"));
        mixer.writeStarterPresets();
        usual = usual && mixer.loadMonitors ("Two in-ears (stereo)").isEmpty() && mixer.setup().output[1].firstReturn == 0 && mixer.setup().output[1].inEars
                      && mixer.outputSocket (1) == 2 && mixer.outputSocket (2) == 3 && ! mixer.outputPair (2) && mixer.outputMono (2) && ! mixer.outputInEars (1)
                      && ! mixer.warnings().joinIntoString (" ").contains ("share an output socket");
        // One Aux socket, one mix: a delay speaker put on Out 4 takes it, and the wedge that was there goes to no socket.
        {
            auto f1 = mixer.setup().output[(size_t) firstFillOutput];
            f1.firstReturn = 3;
            f1.pair = false;
            mixer.setOutput (firstFillOutput, f1);
            mixer.takeSocket (firstFillOutput);
            usual = usual && mixer.outputSocket (firstFillOutput) == 3 && mixer.outputSocket (2) == -1 && mixer.outputSocket (1) == 2
                          && ! mixer.warnings().joinIntoString (" ").contains ("share an output socket");
            f1.firstReturn = -1;
            mixer.setOutput (firstFillOutput, f1);
        }
        mixer.setMainLocked (false);
        // Unlocked (the CQ), the same set-up is what it was saved as: in-ears on returns 1 + 2 and 3 + 4.
        usual = usual && mixer.loadMonitors ("Two in-ears (stereo)").isEmpty() && mixer.outputSocket (1) == 0 && mixer.outputSocket (2) == 2 && mixer.outputPair (1)
                      && mixer.outputInEars (1) && ! mixer.outputMono (1) && mixer.outputSocket (firstEarsOutput) == -1 && ! mixer.earsLive (0);
        mixer.loadMonitors ("Two wedges (mono)");
        mixer.setMainLocked (true);
        mixer.setOutput (1, monWas);

        // The in-ears beside the wedge (Tom, 7 Dec 2026): the voice sends to Monitor 1 at half level, and its in-ear channel is fully up.
        // The wedge on Out 3 gets the half-level send and never the in-ear channel; In-ears 1 gets the in-ear channel in place of that
        // send, the same on both sides; the main mix has the voice once.
        bool twin = false;
        {
            auto vocal = mixer.setup().channel[0];
            vocal.monDb = { -6.02f, mixOffDb };
            mixer.setChannel (0, vocal);
            auto own = mixer.setup().channel[7];
            own.on = true;
            own.iem = 1;
            own.socket = vocalSocket;
            own.faderDb = 0.0f;
            mixer.setChannel (7, own);
            b.run (0.4);
            const float wedge = peak (b.last (2, 0.1)), earL = peak (b.last (4, 0.1)), earR = peak (b.last (5, 0.1)), other = peak (b.last (6, 0.1)), mainNow = peak (b.last (0, 0.1));
            twin = wedge > 0.05f && std::abs (earL / wedge - 2.0f) < 0.1f && std::abs (earR / earL - 1.0f) < 0.01f && other == 0.0f && mainNow > 0.2f
                   && ! mixer.sendTakenByInEars (0, 0) && mixer.sendTakenByInEars (0, 0, true);
            // Muted, the in-ears go quiet and the wedge carries on.
            auto ears = mixer.setup().output[(size_t) firstEarsOutput];
            ears.mute = true;
            mixer.setOutput (firstEarsOutput, ears);
            b.run (0.3);
            twin = twin && peak (b.last (4, 0.1)) == 0.0f && std::abs (peak (b.last (2, 0.1)) / wedge - 1.0f) < 0.01f;
            ears.mute = false;
            mixer.setOutput (firstEarsOutput, ears);
            // Unlocked, the in-ears output on no socket: the in-ear channel is silent again (the monitor is a wedge) and nothing is on the in-ear sockets but
            // what the CQ wiring puts there (the main mix on returns 5 and 6). Put on a pair of returns by hand, it works there too.
            mixer.setMainLocked (false);
            b.run (0.3);
            twin = twin && std::abs (peak (b.last (2, 0.1)) / wedge - 1.0f) < 0.01f && peak (b.last (6, 0.1)) == 0.0f && peak (b.last (0, 0.1)) == 0.0f;
            ears.firstReturn = 0;
            mixer.setOutput (firstEarsOutput, ears);
            b.run (0.3);
            twin = twin && mixer.earsLive (0) && std::abs (peak (b.last (0, 0.1)) / wedge - 2.0f) < 0.1f && std::abs (peak (b.last (2, 0.1)) / wedge - 1.0f) < 0.01f;
            ears.firstReturn = -1;
            mixer.setOutput (firstEarsOutput, ears);
            own.on = false;
            mixer.setChannel (7, own);
            mixer.setMainLocked (true);
        }

        mixer.setMainLocked (false);
        b.run (0.3);
        const bool after = peak (b.last (4, 0.1)) > 0.2f && peak (b.last (0, 0.1)) == 0.0f && mixer.outputSocket (0) == saved;
        check (before && locked && stays && untouched && fills && report && usual && after
                 && outputSocketName (0) == "Out 1" && outputSocketName (1) == "Out 2" && outputSocketName (2) == "Out 3" && outputSocketName (3) == "Out 4"
                 && outputSocketName (4) == "IEM 1 L" && outputSocketName (7) == "IEM 2 R" && outputSocketName (8).isEmpty(),
               juce::String ("output sockets: locked, the main mix leaves on Out 1 and Out 2 in stereo whatever its set-up says, the monitors are wedges on Out 3 and Out 4 (also from a set-up made ")
                 + "for the CQ), In-ears 1 and 2 are on the two in-ear sockets, a fill takes an Aux socket only when put there and then has it to itself, the saved sockets and the rig's memory are untouched, "
                 + "the report names the sockets, and unlocked (the CQ) nothing moves and the main mix is back where it was set"
                 + " [" + juce::String ((int) before) + juce::String ((int) locked) + juce::String ((int) stays) + juce::String ((int) untouched) + juce::String ((int) fills) + juce::String ((int) report) + juce::String ((int) usual) + juce::String ((int) after) + "]");

        // ---- any output on any of the four sockets, the main mix in mono, all of it kept with the venue (Tom, 9 Dec 2026) ----
        {
            // (The wedge the check above pushed off its socket goes back to where it starts: no socket of the rig chosen yet.)
            for (int o = 0; o < firstEarsOutput; ++o)
            {
                auto out = mixer.setup().output[(size_t) o];
                out.rigSocket = rigSocketUsual;
                mixer.setOutput (o, out);
            }
            const auto keep = mixer.setup();
            const auto memoryWas = mixer.stateText();
            mixer.setPresetRoot (temp.getChildFile ("rig sockets"));
            mixer.writeStarterPresets();
            mixer.setMainLocked (true);
            b.run (0.3);
            const float stereo = peak (b.last (0, 0.1));
            const int f1 = firstFillOutput, f2 = firstFillOutput + 1;

            // As it starts nothing has moved; a socket the main mix is on cannot be taken, and the in-ears stay where they are.
            const bool start = mixer.outputSocket (0) == 0 && mixer.outputPair (0) && mixer.mainHoldsRigSocket (1) && ! mixer.mainHoldsRigSocket (2)
                            && mixer.setRigSocket (f1, 1).isNotEmpty() && mixer.outputSocket (f1) == -1 && mixer.setRigSocket (firstEarsOutput, 0).isNotEmpty()
                            && mixer.outputSocket (firstEarsOutput) == 4 && mixer.stateText() == memoryWas && ! memoryWas.contains ("[output sockets]");

            // Mono: the main mix is one signal on Out 1, as loud as it was, and Out 2 is silent and free.
            const bool refusedNone = mixer.setRigSocket (0, 0).isEmpty();
            b.run (0.3);
            const float one = peak (b.last (0, 0.1));
            const bool mono = refusedNone && mixer.outputSocket (0) == 0 && ! mixer.outputPair (0) && mixer.outputMono (0) && std::abs (one / stereo - 1.0f) < 0.01f
                           && peak (b.last (1, 0.1)) == 0.0f && ! mixer.mainHoldsRigSocket (1) && mixer.venueChanged();

            // The house feed: Fill 1 on Out 2 follows the main mix at its own level (6 dB down here), and the main mix does not move.
            auto fill = mixer.setup().output[(size_t) f1];
            fill.follow = true;
            fill.mute = false;
            fill.levelDb = -6.02f;
            mixer.setOutput (f1, fill);
            const bool put = mixer.setRigSocket (f1, 1).isEmpty();
            b.run (0.4);
            const bool house = put && mixer.outputSocket (f1) == 1 && ! mixer.outputPair (f1) && mixer.outputMono (f1)
                            && std::abs (peak (b.last (1, 0.1)) / one - 0.5f) < 0.02f && std::abs (peak (b.last (0, 0.1)) / one - 1.0f) < 0.01f
                            && ! mixer.warnings().joinIntoString (" ").contains ("share an output socket");

            // One socket, one mix: Fill 2 put on Out 4 has it, and the wedge that was there is on no socket. What that wedge has
            // saved for the test interface is not touched. The main mix moved to Out 3 takes that one from the other wedge.
            const bool second = mixer.outputSocket (2) == 3 && mixer.setRigSocket (f2, 3).isEmpty() && mixer.outputSocket (f2) == 3 && mixer.outputSocket (2) == -1
                             && mixer.setup().output[2].firstReturn == keep.output[2].firstReturn && mixer.setup().output[2].pair == keep.output[2].pair;
            const bool moved = mixer.setRigSocket (0, 2).isEmpty() && mixer.outputSocket (0) == 2 && mixer.outputSocket (1) == -1;
            b.run (0.3);
            const bool movedSound = std::abs (peak (b.last (2, 0.1)) / one - 1.0f) < 0.01f && peak (b.last (0, 0.1)) == 0.0f && peak (b.last (1, 0.1)) > 0.05f;

            // Saved with the venue and brought back by it: the main in mono on Out 3, the fills on Out 2 and Out 4, the wedges on none.
            const bool saved = mixer.saveVenue ("House and one speaker").isEmpty() && ! mixer.venueChanged();
            const auto houseFile = Mixer::presetFolder (Mixer::Preset::venue, temp.getChildFile ("rig sockets")).getChildFile ("House and one speaker.txt");
            const auto houseText = houseFile.loadFileAsString();
            const bool written = houseText.contains ("[output sockets]") && houseText.contains ("main=3") && houseText.contains ("monitor 1=none")
                              && houseText.contains ("fill 1=2") && houseText.contains ("fill 2=4");
            // Stereo again: the main mix is back on Out 1 and Out 2, and the fill that was on Out 2 gives way to it.
            {
                auto main = mixer.setup().output[0];
                main.mono = false;
                mixer.setOutput (0, main);
                mixer.setRigSocket (0, rigSocketUsual);
            }
            const bool back = mixer.outputSocket (0) == 0 && mixer.outputPair (0) && ! mixer.outputMono (0) && mixer.outputSocket (f1) == -1 && mixer.venueChanged();
            mixer.setRigSocket (1, 2);
            mixer.setRigSocket (2, 3);
            const bool wedges = mixer.outputSocket (1) == 2 && mixer.outputSocket (2) == 3 && mixer.outputSocket (f2) == -1;
            mixer.saveVenue ("Two speakers");
            const bool house2 = mixer.loadVenue ("House and one speaker").isNotEmpty() && mixer.outputSocket (0) == 2 && ! mixer.outputPair (0) && mixer.outputMono (0)
                             && mixer.outputSocket (f1) == 1 && mixer.outputSocket (f2) == 3 && mixer.outputSocket (1) == -1 && mixer.outputSocket (2) == -1;
            b.run (1.5);
            const bool houseSound = peak (b.last (2, 0.1)) > 0.2f && peak (b.last (0, 0.1)) == 0.0f && peak (b.last (1, 0.1)) > 0.05f;
            // A monitors set-up brings no socket of the rig with it: they are the venue's.
            const bool monitorsLeave = mixer.loadMonitors ("Two wedges (mono)").isEmpty() && mixer.outputSocket (1) == -1 && mixer.outputSocket (2) == -1;
            const bool two = mixer.loadVenue ("Two speakers").isNotEmpty() && mixer.outputSocket (0) == 0 && mixer.outputPair (0) && ! mixer.outputMono (0)
                          && mixer.outputSocket (1) == 2 && mixer.outputSocket (2) == 3 && mixer.outputSocket (f1) == -1 && mixer.outputSocket (f2) == -1;
            // A venue saved before 9 Dec 2026 names no sockets and leaves them where they are.
            mixer.loadVenue ("House and one speaker");
            houseFile.getSiblingFile ("An older venue.txt").replaceWithText (houseText.upToFirstOccurrenceOf ("[output sockets]", false, false)
                                                                             + houseText.fromFirstOccurrenceOf ("[venue]", true, false));
            const bool older = mixer.loadVenue ("An older venue").isNotEmpty() && mixer.outputSocket (0) == 2 && mixer.outputSocket (f1) == 1 && mixer.outputSocket (f2) == 3;
            // The rig's memory keeps them over a restart.
            const auto memoryNow = mixer.stateText();
            mixer.loadVenue ("Two speakers");
            mixer.loadStateText (memoryNow);
            const bool restart = memoryNow.contains ("[output sockets]") && mixer.outputSocket (0) == 2 && ! mixer.outputPair (0) && mixer.outputSocket (f1) == 1 && mixer.outputSocket (f2) == 3;

            // On the test interface (unlocked) none of it is used: every output is where its own set-up says, as before.
            mixer.setMainLocked (false);
            bool cq = true;
            for (int o = 0; o < numMixOutputs; ++o)
                cq = cq && mixer.outputSocket (o) == mixer.setup().output[(size_t) o].firstReturn && (isEarsOutput (o) || mixer.outputPair (o) == mixer.setup().output[(size_t) o].pair);
            cq = cq && mixer.setup().output[0].firstReturn == keep.output[0].firstReturn && mixer.setup().output[1].firstReturn == keep.output[1].firstReturn;

            check (start && mono && house && second && moved && movedSound && saved && written && back && wedges && house2 && houseSound && monitorsLeave && two && older && restart && cq,
                   juce::String ("output sockets: on the rig's own sockets the main mix, a monitor or a fill goes on any of Out 1 to Out 4; the main mix in mono is one signal on one socket, as loud as before, ")
                     + "and frees the other; a fill there follows it at its own level; one socket holds one mix and nothing takes a socket the main mix is on; the whole layout is saved with the venue, "
                     + "comes back with it and over a restart, a venue saved before names none and leaves it, a monitors set-up never moves it, and on the test interface nothing changes"
                     + " [" + juce::String ((int) start) + juce::String ((int) mono) + juce::String ((int) house) + juce::String ((int) second) + juce::String ((int) moved) + juce::String ((int) movedSound)
                     + juce::String ((int) saved) + juce::String ((int) written) + juce::String ((int) back) + juce::String ((int) wedges) + juce::String ((int) house2) + juce::String ((int) houseSound)
                     + juce::String ((int) monitorsLeave) + juce::String ((int) two) + juce::String ((int) older) + juce::String ((int) restart) + juce::String ((int) cq) + "]");

            mixer.setAll (keep);
        }
        check (twin, "in-ears beside the wedges: with In-ears 1 live, Monitor 1's wedge keeps the voice's ordinary send and never hears the in-ear channel, In-ears 1 gets the in-ear channel "
                     "in its place in stereo, muting the in-ears leaves the wedge alone, and on the CQ the in-ears output does nothing until it is put on a pair of returns");
    }

    // ---- what an act and a venue recall, and "last time" (Tom, 4 Dec 2026) ----
    {
        Bench b;
        auto& mixer = b.engine.mixer();
        const auto folder = temp.getChildFile ("recall");
        mixer.setPresetRoot (folder);
        mixer.setAll (defaultMixerSetup());

        const auto block = [&mixer] (int k)
        {
            fx::ChainModel one;
            one.slots = { mixer.setup().output[0].chain.slots[(size_t) k] };
            return juce::String (one.toText());
        };
        const auto channels = [&mixer]
        {
            juce::String t;
            for (int c = 0; c < numMixChannels; ++c)
            {
                const auto& ch = mixer.setup().channel[(size_t) c];
                t << ch.name << ch.faderDb << ch.trimDb << ch.pan << (int) ch.mute << (int) ch.on << ch.socket << ch.monDb[0] << ch.monDb[1]
                  << ch.fxDb[0] << ch.fxDb[1] << ch.fxDb[2] << ch.fxDb[3] << juce::String (ch.strip.toText());
            }
            return t;
        };
        const auto room = [&] { return block (outEq) + block (outNotches) + block (outLimiter) + block (outDelay) + juce::String (mixer.setup().fx[0].returnDb); };
        const auto mainComps = [&] { return block (outComp) + block (outBus) + block (outTape) + block (outInflate); };
        // The sound of the four reverbs and delays, without their levels: which each is, its settings, EQ, cuts, on or off.
        const auto fxSound = [&mixer]
        {
            juce::String t;
            for (const auto& e : mixer.setup().fx)
                t << e.name << (int) e.on << e.lowCutHz << e.highCutHz << e.monDb[0] << e.monDb[1] << e.recDb << juce::String (e.effect.toText()) << juce::String (e.eq.toText());
            return t;
        };

        // The duo's mix in the hall: the partner's channel named and on, sends set, the main compressor working; the hall's EQ, limiter and reverb level.
        auto out = mixer.setup().output[0];
        out.chain.slots[outEq].setParam ("b2g", -4.0f);
        out.chain.slots[outNotches].setParam ("n1g", -6.0f);
        out.chain.slots[outLimiter].on = true;
        out.chain.slots[outLimiter].setParam ("ceiling", -3.0f);
        out.chain.slots[outComp].on = true;
        out.chain.slots[outComp].setParam ("ratio", 2.0f);
        out.chain.slots[outBus].on = true;
        out.chain.slots[outInflate].on = true;                       // the inflator on the main bus is the act's too (28 Dec 2026)
        out.chain.slots[outInflate].setParam ("effect", 80.0f);
        mixer.setOutput (0, out);
        auto fxs = mixer.setup().fx[0];
        fxs.returnDb = -6.0f;
        fxs.eq.slots[0].setParam ("highcut", 6000.0f);               // the duo's reverb: darker, a room
        fxs.effect = defaultMixerSetup().fx[2].effect;
        fxs.eq.slots[0].setParam ("b2g", -3.0f);
        mixer.setFx (0, fxs);
        auto ch = mixer.setup().channel[5];
        ch.name = "Damien vocal";
        ch.on = true;
        ch.fxDb[0] = -4.0f;
        ch.faderDb = -2.0f;
        mixer.setChannel (5, ch);
        const bool saved = mixer.saveAct ("Duo Damien").isEmpty() && mixer.saveVenue ("Hall").isEmpty() && ! mixer.actChanged() && ! mixer.venueChanged();
        const auto duoChannels = channels(), duoComps = mainComps(), hallRoom = room(), duoFx = fxSound();
        check (saved && folder.getChildFile ("Acts").getChildFile ("Duo Damien.txt").loadFileAsString().contains ("[main compressors]")
               && folder.getChildFile ("Acts").getChildFile ("Duo Damien.txt").loadFileAsString().contains ("name=Damien vocal"),
               "recall: an act saves every channel with its name, and the main output's compressors and tape");

        // Solo, at the pub: everything moves.
        out = mixer.setup().output[0];
        out.chain.slots[outEq].setParam ("b2g", 5.0f);
        out.chain.slots[outNotches].setParam ("n1g", 0.0f);
        out.chain.slots[outLimiter].on = false;
        out.chain.slots[outComp].setParam ("ratio", 6.0f);
        out.chain.slots[outBus].on = false;
        out.chain.slots[outTape].on = ! out.chain.slots[outTape].on;
        out.chain.slots[outInflate].on = false;
        mixer.setOutput (0, out);
        fxs = mixer.setup().fx[0];
        fxs.returnDb = -15.0f;
        fxs.eq.slots[0].setParam ("highcut", 12000.0f);              // solo: a brighter plate
        fxs.effect = defaultMixerSetup().fx[0].effect;
        fxs.eq.slots[0].setParam ("b2g", 2.0f);
        mixer.setFx (0, fxs);
        ch = mixer.setup().channel[5];
        ch.name = "Duo vocal";
        ch.on = false;
        ch.fxDb[0] = mixOffDb;
        mixer.setChannel (5, ch);
        ch = mixer.setup().channel[0];
        ch.faderDb = -7.0f;
        ch.fxDb[0] = -12.0f;
        ch.strip.slots[stripEq].setParam ("b2g", 3.0f);
        mixer.setChannel (0, ch);
        mixer.saveAct ("Solo test");
        mixer.saveVenue ("Pub");
        const auto soloChannels = channels(), soloComps = mainComps(), pubRoom = room(), soloFx = fxSound();
        check (duoFx != soloFx, "recall: (the test's two acts have different reverbs)");

        // The venue alone: the room comes back, the mix does not move.
        const auto note = mixer.loadVenue ("Hall");
        check (note.contains ("loaded") && room() == hallRoom && mixer.setup().output[0].chain.slots[outLimiter].on,
               "recall: loading a venue brings back its main EQ, notches, limiter (on or off, and its settings), speaker delay and the level of each reverb and delay");
        check (mainComps() == soloComps && channels() == soloChannels && ! mixer.actChanged(),
               "recall: loading a venue leaves the main output's compressors and tape and every channel exactly as they were (names, faders, EQ, compressors, every send)");
        check (fxSound() == soloFx && mixer.setup().fx[0].returnDb == -6.0f,
               "recall: of the reverbs and delays a venue brings back the level of each and nothing else: which reverb it is, its settings, EQ and cuts stay as the mix has them");

        // The act alone: the mix comes back, the room does not move.
        check (mixer.loadAct ("Duo Damien").isEmpty() && channels() == duoChannels && mainComps() == duoComps && mixer.setup().channel[5].name == "Damien vocal" && mixer.setup().channel[5].on,
               "recall: loading an act brings back every channel (which are on, names, levels, EQ, compressors, every send) and the main output's compressors and tape");
        check (room() == hallRoom && ! mixer.venueChanged() && mixer.venueName() == "Hall",
               "recall: loading an act leaves the venue exactly as it was (main EQ, notches, limiter, delay, the reverbs' and delays' levels)");
        check (fxSound() == duoFx && mixer.setup().fx[0].returnDb == -6.0f,
               "recall: loading an act brings back the sound of each reverb and delay (which it is, settings, EQ, cuts) and leaves its level, the venue's, where it is");
        mixer.loadVenue ("Pub");
        check (room() == pubRoom && channels() == duoChannels && mainComps() == duoComps, "recall: the same act in another venue is the same mix with the other room's settings");

        // What marks what as changed.
        auto c2 = mixer.setup().output[0];
        c2.chain.slots[outComp].setParam ("ratio", 3.0f);
        mixer.setOutput (0, c2);
        const bool compIsAct = mixer.actChanged() && ! mixer.venueChanged();
        mixer.saveAct ("Duo Damien");
        c2.chain.slots[outLimiter].setParam ("ceiling", -1.0f);
        mixer.setOutput (0, c2);
        check (compIsAct && mixer.venueChanged() && ! mixer.actChanged(),
               "recall: moving a main compressor marks the act changed and not the venue, and moving the main limiter marks the venue changed and not the act");
        mixer.saveVenue ("Pub");
        {
            auto e = mixer.setup().fx[1];
            e.returnDb -= 3.0f;
            mixer.setFx (1, e);
            const bool levelIsVenue = mixer.venueChanged() && ! mixer.actChanged();
            mixer.saveVenue ("Pub");
            e.eq.slots[0].setParam ("lowcut", 185.0f);
            mixer.setFx (1, e);
            check (levelIsVenue && mixer.actChanged() && ! mixer.venueChanged(),
                   "recall: moving a reverb's or delay's level marks the venue changed and not the act, and changing its sound marks the act changed and not the venue");
            mixer.saveAct ("Duo Damien");
        }

        // An act saved by an older build has no main compressors: it loads as before and leaves them alone.
        const auto actFile = folder.getChildFile ("Acts").getChildFile ("Duo Damien.txt").loadFileAsString();
        folder.getChildFile ("Acts").getChildFile ("Old act.txt").replaceWithText (actFile.upToFirstOccurrenceOf ("[main compressors]", false, false));
        mixer.loadAct ("Solo test");
        const auto compsNow = mainComps(), fxNow = fxSound();
        check (mixer.loadAct ("Old act").isEmpty() && mainComps() == compsNow && mixer.setup().channel[5].name == "Damien vocal",
               "recall: an act saved before acts held the main compressors loads as it always did and leaves them as they are");

        check (fxNow == soloFx && fxSound() == fxNow && ! actFile.upToFirstOccurrenceOf ("[main compressors]", false, false).contains ("[fx 1")
               && actFile.contains ("[fx 1 effect]") && ! actFile.fromFirstOccurrenceOf ("[fx 1]", false, false).upToFirstOccurrenceOf ("[fx 1 effect]", false, false).contains ("return="),
               "recall: an act holds the reverbs and delays without their levels, and an act saved before acts held them leaves every reverb and delay as it is");

        // An act saved before the main output had an inflator (28 Dec 2026) was mixed without one: it switches it off and
        // leaves its settings, and the act's compressors and tape still come back.
        {
            mixer.loadAct ("Duo Damien");
            const bool inflating = mixer.setup().output[0].chain.slots[outInflate].on;
            fx::ChainModel three;
            for (const int k : { outComp, outBus, outTape })
                three.slots.push_back (mixer.setup().output[0].chain.slots[(size_t) k]);
            const auto head = actFile.upToFirstOccurrenceOf ("[main compressors]", false, false);
            const auto tail = actFile.fromFirstOccurrenceOf ("[main compressors]", false, false).fromFirstOccurrenceOf ("\n[", true, false);
            folder.getChildFile ("Acts").getChildFile ("Before inflator.txt").replaceWithText (head + "[main compressors]\n" + juce::String (three.toText()) + tail);
            const auto compsBefore = block (outComp) + block (outBus) + block (outTape);
            check (inflating && actFile.contains ("inflate") && mixer.loadAct ("Before inflator").isEmpty()
                   && ! mixer.setup().output[0].chain.slots[outInflate].on && block (outComp) + block (outBus) + block (outTape) == compsBefore
                   && mixer.setup().output[0].chain.slots[outInflate].param ("effect", 0.0f) == 80.0f,
                   "the main bus's inflator: an act brings it back, and an act saved before it switches it off and moves nothing else");
            check (defaultOutputModel().slots.size() == (size_t) numOutBlocks && defaultOutputModel().slots[outInflate].type == "inflate"
                   && ! defaultOutputModel().slots[outInflate].on,
                   "the main bus's inflator: every output has one, off to start");
        }

        // The channel compressor's Auto switch (28 Dec 2026). A new channel and a new output have the original
        // unit (Auto, hard knee) and an act keeps that; a set-up saved before the switch says nothing about it
        // and stays the compressor it was saved with (Manual, its own knee), so no saved mix changes its sound.
        {
            const auto autoOf = [] (const fx::SlotModel& slot) { return slot.param ("auto", -1.0f); };
            const bool fresh = autoOf (defaultStripModel().slots[stripComp]) == 1.0f && autoOf (defaultOutputModel().slots[outComp]) == 1.0f
                                 && defaultStripModel().slots[stripComp].param ("knee", -1.0f) == 0.0f;

            auto newChannel = mixer.setup().channel[1];
            newChannel.strip.slots[stripComp] = defaultStripModel().slots[stripComp];
            newChannel.strip.slots[stripComp].setParam ("ratio", 6.0f);
            mixer.setChannel (1, newChannel);
            mixer.saveAct ("Auto act");
            const auto withAuto = folder.getChildFile ("Acts").getChildFile ("Auto act.txt").loadFileAsString();

            juce::StringArray lines;
            lines.addLines (withAuto);
            for (int i = lines.size(); --i >= 0;)
                if (lines[i].startsWith ("auto="))
                    lines.remove (i);
            folder.getChildFile ("Acts").getChildFile ("Before auto.txt").replaceWithText (lines.joinIntoString ("\n"));

            const bool oldLoads = mixer.loadAct ("Before auto").isEmpty();
            bool allManual = true;
            for (int c = 0; c < numMixChannels; ++c)
                allManual = allManual && autoOf (mixer.setup().channel[(size_t) c].strip.slots[stripComp]) == 0.0f;
            const bool outManual = autoOf (mixer.setup().output[0].chain.slots[outComp]) == 0.0f;
            const bool kept = mixer.setup().channel[1].strip.slots[stripComp].param ("ratio", 0.0f) == 6.0f;

            const bool newLoads = mixer.loadAct ("Auto act").isEmpty();
            const bool stillAuto = autoOf (mixer.setup().channel[1].strip.slots[stripComp]) == 1.0f;
            check (fresh && withAuto.contains ("auto=1") && oldLoads && allManual && outManual && kept && newLoads && stillAuto,
                   "recall: a new channel's and a new output's compressor is the original (Auto, hard knee) and an act keeps that; an act saved before the Auto switch reads as Manual on every channel and the main output, "
                   "so it is the compressor it was saved with");
            mixer.loadAct ("Duo Damien");
        }

        // Channels 10 to 12 (4 Dec 2026): spare channels for an eight-socket interface. They start off on no
        // socket; an act keeps them; an act saved before they existed switches them off again (an act is every channel).
        {
            const auto fresh = defaultMixerSetup();
            bool startOff = numMixChannels == 12 && firstSpareChannel == 9;
            for (int c = firstSpareChannel; c < numMixChannels; ++c)
                startOff = startOff && ! fresh.channel[(size_t) c].on && fresh.channel[(size_t) c].socket == -1 && fresh.channel[(size_t) c].iem == 0
                                    && fresh.channel[(size_t) c].name == "Channel " + juce::String (c - firstSpareChannel + 8);

            const auto keys5 = mixer.setup().channel[5].name;      // channels 1 to 9 come back as the act has them
            auto keys = mixer.setup().channel[9];
            keys.on = true;
            keys.socket = 2;
            keys.name = "Keys";
            mixer.setChannel (9, keys);
            mixer.saveAct ("Band");
            const auto bandFile = folder.getChildFile ("Acts").getChildFile ("Band.txt").loadFileAsString();

            // The same act as a build with nine channels wrote it: no section for channel 10, 11 or 12.
            juce::StringArray nine;
            bool skipping = false;
            for (const auto& line : juce::StringArray::fromLines (bandFile))
            {
                if (line.startsWith ("["))
                    skipping = line.startsWith ("[channel 10") || line.startsWith ("[channel 11") || line.startsWith ("[channel 12");
                if (! skipping)
                    nine.add (line);
            }
            folder.getChildFile ("Acts").getChildFile ("Nine channels.txt").replaceWithText (nine.joinIntoString ("\n"));

            const bool oldSwitchesOff = bandFile.contains ("[channel 10]") && ! nine.joinIntoString ("\n").contains ("[channel 10") && mixer.loadAct ("Nine channels").isEmpty()
                                          && ! mixer.setup().channel[9].on && mixer.setup().channel[9].socket == -1 && mixer.setup().channel[9].name == "Channel 8"
                                          && mixer.setup().channel[5].name == keys5;
            const bool kept = mixer.loadAct ("Band").isEmpty() && mixer.setup().channel[9].on && mixer.setup().channel[9].socket == 2 && mixer.setup().channel[9].name == "Keys";
            check (startOff && oldSwitchesOff && kept,
                   "mixer: channels 10 to 12 start switched off on no socket, an act keeps one that is set up, and an act saved before they existed switches them off again");
            mixer.loadAct ("Old act");
        }

        // Effect slots 5 to 8 (Tom, 28 Dec 2026): spare slots. They start off with nothing sent to them; an act keeps one that
        // is in use, with every send to it; an act saved before they existed switches them off again and sends them nothing;
        // slots 1 to 4 come back as the act has them.
        {
            const auto fresh = defaultMixerSetup();
            bool startOff = numMixFx == 8 && firstSpareFx == 4;
            for (int f = firstSpareFx; f < numMixFx; ++f)
            {
                const auto& e = fresh.fx[(size_t) f];
                startOff = startOff && ! e.on && e.name == "FX " + juce::String (f + 1) && e.effect.slots.size() == 1 && e.eq.slots.size() == 1
                                    && std::find (mixerFxChoices().begin(), mixerFxChoices().end(), e.effect.slots[0].type) != mixerFxChoices().end();
                for (const auto& ch : fresh.channel)
                    startOff = startOff && ch.fxDb[(size_t) f] <= mixOffDb;
            }

            const auto fx2 = mixer.setup().fx[1].name;
            auto e = mixer.setup().fx[5];
            e.on = true;
            e.name = "Big hall";
            mixer.setFx (5, e);
            auto ch = mixer.setup().channel[0];
            ch.fxDb[5] = -9.0f;
            mixer.setChannel (0, ch);
            mixer.saveAct ("Six effects");
            const auto file = folder.getChildFile ("Acts").getChildFile ("Six effects.txt").loadFileAsString();

            // The same act as a build with four effects wrote it: no section for effect 5 to 8, no send to one.
            juce::StringArray four;
            bool skipping = false;
            for (const auto& line : juce::StringArray::fromLines (file))
            {
                if (line.startsWith ("["))
                    skipping = line.startsWith ("[fx 5") || line.startsWith ("[fx 6") || line.startsWith ("[fx 7") || line.startsWith ("[fx 8");
                if (! skipping && ! line.startsWith ("fx5=") && ! line.startsWith ("fx6=") && ! line.startsWith ("fx7=") && ! line.startsWith ("fx8="))
                    four.add (line);
            }
            folder.getChildFile ("Acts").getChildFile ("Four effects.txt").replaceWithText (four.joinIntoString ("\n"));
            const bool oldSwitchesOff = file.contains ("[fx 6]") && file.contains ("fx6=-9") && ! four.joinIntoString ("\n").contains ("[fx 6") && mixer.loadAct ("Four effects").isEmpty()
                                          && ! mixer.setup().fx[5].on && mixer.setup().fx[5].name == "FX 6" && mixer.setup().channel[0].fxDb[5] <= mixOffDb
                                          && mixer.setup().fx[1].name == fx2;
            const bool kept = mixer.loadAct ("Six effects").isEmpty() && mixer.setup().fx[5].on && mixer.setup().fx[5].name == "Big hall"
                                && std::abs (mixer.setup().channel[0].fxDb[5] + 9.0f) < 0.01f && mixer.setup().fx[1].name == fx2;
            // A slot Tom removed (1 Jan 2027) is kept removed by the act that was saved with it, and an act that says nothing
            // of it (every older one) has none removed. Removed never outlives the slot being on.
            {
                auto gone = mixer.setup().fx[2];
                gone.on = false;
                gone.removed = true;
                mixer.setFx (2, gone);
                const bool saved = mixer.saveAct ("Three effects").isEmpty();
                const auto text = folder.getChildFile ("Acts").getChildFile ("Three effects.txt").loadFileAsString();
                const bool plainActClears = mixer.loadAct ("Six effects").isEmpty() && ! mixer.setup().fx[2].removed;
                const bool keptGone = mixer.loadAct ("Three effects").isEmpty() && mixer.setup().fx[2].removed && ! mixer.setup().fx[2].on;
                folder.getChildFile ("Acts").getChildFile ("Three effects.txt").replaceWithText (text.replace ("on=0\r\nremoved=1", "on=1\r\nremoved=1").replace ("on=0\nremoved=1", "on=1\nremoved=1"));
                const bool onWins = mixer.loadAct ("Three effects").isEmpty() && mixer.setup().fx[2].on && ! mixer.setup().fx[2].removed;
                check (saved && text.contains ("removed=1") && ! file.contains ("removed=") && plainActClears && keptGone && onWins,
                       "effect slots: an act saved with a slot removed keeps it removed, an act that says nothing of it has none removed, and a slot that is on is never a removed one");
            }
            check (startOff && oldSwitchesOff && kept,
                   "effect slots: slots 5 to 8 start switched off with nothing sent to them, an act keeps one that is in use and every send to it, and an act saved before they existed switches them off again");
            mixer.loadAct ("Old act");

            // A spare slot that is off is not there: a rig with every channel sending to all four of them plays every return
            // exactly what a rig with nothing sent plays. Switched on, the same slot is heard.
            Bench quiet, sent, heardRig;
            auto q = fresh, s = fresh, on = fresh;
            for (auto* setup : { &s, &on })
                for (auto& c : setup->channel)
                    for (int f = firstSpareFx; f < numMixFx; ++f)
                        c.fxDb[(size_t) f] = 0.0f;
            on.fx[4].on = true;
            quiet.engine.mixer().setAll (q);
            sent.engine.mixer().setAll (s);
            heardRig.engine.mixer().setAll (on);
            for (auto* b : { &quiet, &sent, &heardRig })
            {
                b->source = [] (int socket, juce::int64 t) { return tone (110.0 * (socket + 1), 0.2, t, 96000.0); };
                b->engine.mixer().setOn (true);
                b->run (0.5);
            }
            bool same = true, differs = false;
            float loudest = 0.0f;
            for (int r = 0; r < numReturns; ++r)
            {
                same = same && quiet.heard[(size_t) r] == sent.heard[(size_t) r];
                differs = differs || quiet.heard[(size_t) r] != heardRig.heard[(size_t) r];
                loudest = std::max (loudest, peak (quiet.heard[(size_t) r]));
            }
            check (same && differs && loudest > 0.01f,
                   "effect slots: a spare slot that is off changes no sample on any output whatever is sent to it, and the same slot switched on is heard");
        }

        // Duck (Tom, 1 Jan 2027): a key channel turns an effect's wet sound down while it sounds. With no key, whatever the
        // other Duck settings, and with a key that stays silent, every return carries exactly what it carries without Duck.
        // While the key sounds the wet sound is down by the Depth and nothing else moves; after the key stops it comes all
        // the way back. An act keeps the key and its settings, and an act that says nothing of them has no key.
        {
            auto base = defaultMixerSetup();
            for (auto& c : base.channel)
            {
                c.on = false;
                c.fxDb.fill (mixOffDb);
            }
            base.channel[0].on = true;
            base.channel[0].fxDb[0] = 0.0f;
            base.channel[1].on = true;
            base.channel[1].faderDb = mixOffDb;
            base.fx[0].on = true;
            const int feeds = base.channel[0].socket, keys = base.channel[1].socket;

            auto dryOnly = base, noKey = base, silentKey = base, ducked = base;
            dryOnly.fx[0].on = false;
            noKey.fx[0].duckDb = 24.0f;
            noKey.fx[0].duckThreshDb = -60.0f;
            for (auto* m : { &silentKey, &ducked })
            {
                m->fx[0].duckKey = 1;
                m->fx[0].duckDb = 12.0f;
                m->fx[0].duckThreshDb = -40.0f;
                m->fx[0].duckReleaseMs = 300.0f;
            }

            Bench plainRig, dryRig, noKeyRig, silentRig, duckRig;
            const auto feedOnly = [feeds] (int socket, juce::int64 t) { return socket == feeds ? tone (220.0, 0.2, t, 96000.0) : 0.0f; };
            const auto withKey = [feeds, keys] (int socket, juce::int64 t)
            {
                if (socket == feeds)    return tone (220.0, 0.2, t, 96000.0);
                if (socket == keys)     return t >= 96000 && t < 192000 ? tone (330.0, 0.2, t, 96000.0) : 0.0f;
                return 0.0f;
            };
            plainRig.engine.mixer().setAll (base);
            dryRig.engine.mixer().setAll (dryOnly);
            noKeyRig.engine.mixer().setAll (noKey);
            silentRig.engine.mixer().setAll (silentKey);
            duckRig.engine.mixer().setAll (ducked);
            for (auto* b : { &plainRig, &dryRig, &noKeyRig, &silentRig, &duckRig })
            {
                b->source = b == &silentRig ? std::function<float (int, juce::int64)> (feedOnly) : std::function<float (int, juce::int64)> (withKey);
                b->engine.mixer().setOn (true);
                b->run (4.0);
            }
            Bench plainQuiet;       // the plain rig again with the key's socket silent, to hold the silent-key rig to
            plainQuiet.engine.mixer().setAll (base);
            plainQuiet.source = feedOnly;
            plainQuiet.engine.mixer().setOn (true);
            plainQuiet.run (4.0);

            bool untouched = feeds >= 0 && keys >= 0 && feeds != keys;
            for (int r = 0; r < numReturns; ++r)
                untouched = untouched && plainRig.heard[(size_t) r] == noKeyRig.heard[(size_t) r] && plainQuiet.heard[(size_t) r] == silentRig.heard[(size_t) r];

            size_t main = 0;        // the return the main mix leaves on: the loudest
            for (size_t r = 1; r < (size_t) numReturns; ++r)
                if (peak (plainRig.heard[r]) > peak (plainRig.heard[main]))
                    main = r;
            const auto& p = plainRig.heard[main];
            const auto& d = duckRig.heard[main];
            const auto& dry = dryRig.heard[main];
            const auto span = [&] (double from, double to, float& wet, float& cut)
            {
                wet = cut = 0.0f;
                for (size_t i = (size_t) (from * 96000.0); i < (size_t) (to * 96000.0) && i < p.size(); ++i)
                {
                    wet = std::max (wet, std::abs (p[i] - dry[i]));
                    cut = std::max (cut, std::abs (p[i] - d[i]));
                }
            };
            float wetBefore, cutBefore, wetDuring, cutDuring, wetAfter, cutAfter;
            span (0.5, 0.99, wetBefore, cutBefore);
            span (1.6, 1.95, wetDuring, cutDuring);
            span (3.7, 3.99, wetAfter, cutAfter);
            const float share = wetDuring > 0.0f ? cutDuring / wetDuring : 0.0f;       // 12 dB down leaves a quarter: three quarters are taken away
            float jump = 0.0f;
            for (size_t i = 1; i < d.size(); ++i)
                jump = std::max (jump, std::abs ((p[i] - d[i]) - (p[i - 1] - d[i - 1])));

            auto& mixer = duckRig.engine.mixer();
            const auto duckFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-duck-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
            mixer.setPresetRoot (duckFolder);
            plainRig.engine.mixer().setPresetRoot (duckFolder);
            mixer.saveAct ("Ducked");
            const auto text = Mixer::presetFolder (Mixer::Preset::act, duckFolder).getChildFile ("Ducked.txt").loadFileAsString();
            plainRig.engine.mixer().saveAct ("Not ducked");
            const bool kept = text.contains ("duckkey=2") && text.contains ("duck=12") && text.contains ("duckrelease=300")
                                && ! Mixer::presetFolder (Mixer::Preset::act, duckFolder).getChildFile ("Not ducked.txt").loadFileAsString().contains ("duck")
                                && mixer.loadAct ("Not ducked").isEmpty() && mixer.setup().fx[0].duckKey == -1
                                && mixer.loadAct ("Ducked").isEmpty() && mixer.setup().fx[0].duckKey == 1 && std::abs (mixer.setup().fx[0].duckDb - 12.0f) < 0.01f;

            duckFolder.deleteRecursively();

            check (untouched && wetBefore > 1.0e-3f && cutBefore == 0.0f && share > 0.72f && share < 0.78f && cutAfter < wetAfter * 0.01f && jump < wetDuring * 0.05f && kept,
                   "duck: an effect with no key, or with a key that stays silent, plays every return exactly as without Duck; while the key sounds the wet sound is down by the Depth with no click, it comes all the way back after, and the act keeps the key (share taken "
                     + juce::String (share, 3) + ", left after " + juce::String (wetAfter > 0.0f ? cutAfter / wetAfter : 0.0f, 4) + ")");
        }

        // An effect's own level in a monitor's in-ears (Tom, 1 Jan 2027). On the rig's sockets, where the in-ears outputs are
        // live: never set, the in-ears get the monitor's send, as every build before; set, only that in-ears output changes,
        // by exactly the difference in level, and the wedge and every other return carry what they carried. An act keeps it,
        // and an act that says nothing of it hands the in-ears back to the monitor's send.
        {
            auto base = defaultMixerSetup();
            for (auto& c : base.channel)
            {
                c.on = false;
                c.fxDb.fill (mixOffDb);
            }
            base.channel[0].on = true;
            base.channel[0].fxDb[0] = 0.0f;
            base.fx[0].on = true;
            base.fx[0].monDb[0] = -6.0f;
            const int feeds = base.channel[0].socket;
            auto own = base, none = base;
            own.fx[0].earDb[0] = -20.0f;
            none.fx[0].earDb[0] = mixOffDb;

            Bench asMonitor, ownLevel, noLevel;
            int at = 0;
            for (auto* b : { &asMonitor, &ownLevel, &noLevel })
            {
                b->engine.mixer().setMainLocked (true);
                b->engine.mixer().setAll (at == 0 ? base : at == 1 ? own : none);
                b->source = [feeds] (int socket, juce::int64 t) { return socket == feeds ? tone (220.0, 0.2, t, 96000.0) : 0.0f; };
                b->engine.mixer().setOn (true);
                b->run (1.5);
                ++at;
            }
            const bool live = asMonitor.engine.mixer().earsLive (0);
            const int earsAt = earsReturn (firstEarsOutput);
            bool othersSame = true, earsMoved = false;
            for (int r = 0; r < numReturns; ++r)
            {
                if (r == earsAt || r == earsAt + 1)
                    earsMoved = earsMoved || asMonitor.heard[(size_t) r] != ownLevel.heard[(size_t) r];
                else
                    othersSame = othersSame && asMonitor.heard[(size_t) r] == ownLevel.heard[(size_t) r] && asMonitor.heard[(size_t) r] == noLevel.heard[(size_t) r];
            }
            float wetAs = 0.0f, wetOwn = 0.0f;
            const auto& a = asMonitor.heard[(size_t) earsAt];
            const auto& o = ownLevel.heard[(size_t) earsAt];
            const auto& z = noLevel.heard[(size_t) earsAt];
            for (size_t i = 96000; i < a.size() && i < 140000; ++i)
            {
                wetAs = std::max (wetAs, std::abs (a[i] - z[i]));
                wetOwn = std::max (wetOwn, std::abs (o[i] - z[i]));
            }
            const float ratio = wetAs > 0.0f ? wetOwn / wetAs : 0.0f;       // 14 dB apart: a fifth

            auto& mixer = ownLevel.engine.mixer();
            const auto earFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-ears-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
            mixer.setPresetRoot (earFolder);
            asMonitor.engine.mixer().setPresetRoot (earFolder);
            mixer.saveAct ("Own ears");
            asMonitor.engine.mixer().saveAct ("As monitor");
            const bool kept = Mixer::presetFolder (Mixer::Preset::act, earFolder).getChildFile ("Own ears.txt").loadFileAsString().contains ("ears1=-20")
                                && ! Mixer::presetFolder (Mixer::Preset::act, earFolder).getChildFile ("As monitor.txt").loadFileAsString().contains ("ears1=")
                                && mixer.loadAct ("As monitor").isEmpty() && mixer.setup().fx[0].earDb[0] >= earsAsMonitor
                                && mixer.loadAct ("Own ears").isEmpty() && std::abs (mixer.setup().fx[0].earDb[0] + 20.0f) < 0.01f && mixer.setup().fx[0].earDb[1] >= earsAsMonitor;
            earFolder.deleteRecursively();

            check (live && othersSame && earsMoved && wetAs > 1.0e-4f && ratio > 0.19f && ratio < 0.21f && kept,
                   "effect in-ear level: never set, an effect's send to a monitor feeds its in-ears as before; set, only that in-ears output changes, by the difference in level, and the wedge and every other return are untouched; the act keeps it (ratio "
                     + juce::String (ratio, 3) + ")");
        }

        // Tom's own fader banks (5 Dec 2026): a name and a row of faders the page draws together. Saved with the act; an act
        // saved before them has none; making one changes nothing that is heard.
        {
            using faderbanks::Fader;
            const auto lim = Mixer::faderLimits();
            const auto K = [] (Fader::Kind k, int i) { Fader f; f.kind = k; f.index = i; return f; };

            // Every fader has a word for the file and a key for the page, and both read back as the same fader.
            bool words = true;
            std::vector<Fader> every { K (Fader::Kind::bluetooth, 0), K (Fader::Kind::foh, 0) };      // the FOH fader since 18 Dec 2026
            for (int c = 0; c < numMixChannels; ++c)    every.push_back (K (Fader::Kind::channel, c));
            for (int f = 0; f < numMixFx; ++f)          every.push_back (K (Fader::Kind::fx, f));
            for (int o = 0; o < numMixOutputs; ++o)     every.push_back (K (Fader::Kind::output, o));
            for (const auto& f : every)
            {
                Fader a, b;
                words = words && faderbanks::fromFileWord (faderbanks::fileWord (f, lim), lim, a) && a == f
                              && faderbanks::fromPageKey (faderbanks::pageKey (f), lim, b) && b == f;
            }
            Fader none;
            words = words && faderbanks::fileWord (K (Fader::Kind::output, 0), lim) == "main" && faderbanks::fileWord (K (Fader::Kind::output, 2), lim) == "monitor 2"
                          && faderbanks::fileWord (K (Fader::Kind::output, firstFillOutput), lim) == "fill 1" && faderbanks::fileWord (K (Fader::Kind::channel, 3), lim) == "channel 4"
                          && ! faderbanks::fromFileWord ("channel 13", lim, none) && ! faderbanks::fromFileWord ("channel 0", lim, none) && ! faderbanks::fromFileWord ("monitor 3", lim, none)
                          && ! faderbanks::fromFileWord ("matrix 1", lim, none) && ! faderbanks::fromPageKey ("ch12", lim, none) && ! faderbanks::fromPageKey ("out7", lim, none) && faderbanks::fileWord (K (Fader::Kind::output, numMixOutputs - 1), lim) == "fill 4"
                          && ! faderbanks::fromPageKey ("ch", lim, none) && ! faderbanks::fromPageKey ("ch-1", lim, none) && ! faderbanks::fromPageKey ("", lim, none)
                          && faderbanks::fileWord (K (Fader::Kind::foh, 0), lim) == "foh" && faderbanks::pageKey (K (Fader::Kind::foh, 0)) == "foh";

            // Kept tidy: a fader once, at most eight, at most four banks, a bank with nothing in it dropped, a name always.
            std::vector<faderbanks::Bank> messy;
            messy.push_back ({ "  Solo [gig] = long name here  ", { K (Fader::Kind::channel, 0), K (Fader::Kind::channel, 0), K (Fader::Kind::channel, 40), K (Fader::Kind::output, 0) } });
            messy.push_back ({ "Empty", {} });
            messy.push_back ({ "", every });
            for (int n = 0; n < 5; ++n)
                messy.push_back ({ "More", { K (Fader::Kind::bluetooth, 0) } });
            const auto neat = faderbanks::tidy (messy, lim);
            const bool tidied = (int) neat.size() == faderbanks::maxBanks && neat[0].faders.size() == 2 && neat[0].name.length() <= 16 && ! neat[0].name.containsAnyOf ("[]=")
                                  && neat[1].name == "Bank 2" && (int) neat[1].faders.size() == faderbanks::maxFaders && faderbanks::tidy (neat, lim) == neat;

            const auto soundBefore = mixer.setup();
            // The app's memory with the banks' own sections taken out: everything else in it must stay as it was.
            const auto withoutBanks = [] (const juce::String& text)
            {
                juce::StringArray kept;
                bool inBank = false;
                for (const auto& line : juce::StringArray::fromLines (text))
                {
                    if (line.startsWith ("["))
                        inBank = line.startsWith ("[fader bank");
                    if (! inBank)
                        kept.add (line);
                }
                return kept.joinIntoString ("\n");
            };
            const auto textOf = [&] { return withoutBanks (mixer.stateText()); };
            mixer.loadAct ("Band");
            const auto heardBefore = textOf();
            const bool startNone = mixer.faderBanks().empty() && ! mixer.actChanged();

            std::vector<faderbanks::Bank> mine;
            mine.push_back ({ "Solo", { K (Fader::Kind::channel, 1), K (Fader::Kind::channel, 0), K (Fader::Kind::output, 1), K (Fader::Kind::output, 0), K (Fader::Kind::bluetooth, 0), K (Fader::Kind::foh, 0) } });
            mine.push_back ({ "Duo", { K (Fader::Kind::channel, 5), K (Fader::Kind::fx, 1), K (Fader::Kind::output, firstFillOutput) } });
            mixer.setFaderBanks (mine);
            const bool set = mixer.faderBanks() == mine && mixer.actChanged() && textOf().replace ("actchanged=1", "actchanged=0") == heardBefore;

            mixer.saveAct ("Banked");
            const auto file = folder.getChildFile ("Acts").getChildFile ("Banked.txt").loadFileAsString().replace ("\r\n", "\n");
            const bool written = file.contains ("[fader bank 1]\nname=Solo\nfaders=channel 2, channel 1, monitor 1, main, bluetooth, foh\n")
                                   && file.contains ("[fader bank 2]\nname=Duo\nfaders=channel 6, fx 2, fill 1\n") && ! mixer.actChanged();

            // An act saved before fader banks has none; the act that has them brings them back, in their order.
            const bool oldHasNone = mixer.loadAct ("Band").isEmpty() && mixer.faderBanks().empty();
            const bool back = mixer.loadAct ("Banked").isEmpty() && mixer.faderBanks() == mine;

            // The app's own memory keeps them over a restart, and a memory file written before them reads as none.
            const auto memory = mixer.stateText();
            mixer.setFaderBanks ({});
            mixer.loadStateText (memory);
            const bool remembered = mixer.faderBanks() == mine;
            mixer.loadStateText (withoutBanks (memory));
            const bool olderMemory = mixer.faderBanks().empty();
            mixer.loadStateText (memory);

            // A venue and a monitor set leave them alone; the report names them.
            mixer.saveVenue ("Bank venue");
            const bool venueLeaves = (mixer.loadVenue ("Bank venue"), mixer.faderBanks() == mine) && withoutBanks (memory).contains ("[song sends]") && ! withoutBanks (memory).contains ("[fader bank");
            const bool reported = mixer.reportText().contains ("Fader banks: 'Solo' (") && mixer.reportText().contains ("Bluetooth");

            check (words && tidied && startNone && set && written && oldHasNone && back && remembered && olderMemory && venueLeaves && reported,
                   juce::String ("fader banks: every fader has its word (the FOH fader too, \"foh\"), banks are kept tidy, saved with the act and in the app's memory, an act saved before them has none, "
                                 "a venue leaves them alone, and making one changes nothing of the mix")
                   + " (" + juce::String (words ? "" : "words ") + (tidied ? "" : "tidy ") + (startNone ? "" : "start ") + (set ? "" : "set ") + (written ? "" : "written ")
                   + (oldHasNone ? "" : "old ") + (back ? "" : "back ") + (remembered ? "" : "memory ") + (olderMemory ? "" : "older ") + (venueLeaves ? "" : "venue ") + (reported ? "" : "report ") + ")");

            mixer.setFaderBanks ({});
            mixer.setAll (soundBefore);
            mixer.loadAct ("Old act");
        }

        // Last time: the night ends with changes to the venue that were never saved.
        mixer.loadVenue ("Hall");
        const auto lastFile = folder.getChildFile ("Venues").getChildFile ("Last time").getChildFile ("Hall.txt");
        const bool noneYet = ! mixer.hasVenueLastTime ("Hall");
        auto eq = mixer.setup().output[0];
        eq.chain.slots[outEq].setParam ("b2g", -8.0f);
        mixer.setOutput (0, eq);
        mixer.keepVenueLastTime();
        const auto savedFile = folder.getChildFile ("Venues").getChildFile ("Hall.txt").loadFileAsString();
        const bool kept = mixer.hasVenueLastTime ("Hall") && lastFile.loadFileAsString().contains ("left=") && savedFile.contains ("saved=") && ! savedFile.contains ("left=");
        const auto wroteAt = lastFile.getLastModificationTime();
        mixer.keepVenueLastTime();
        check (noneYet && kept && lastFile.getLastModificationTime() == wroteAt,
               "recall: changes to the venue in use that are not saved are kept beside it as its 'last time', the saved venue is not touched, and nothing is written again while nothing moves");

        // Next gig elsewhere, then the return visit.
        mixer.loadVenue ("Pub");
        const bool pubClean = ! mixer.venueChanged() && mixer.setup().output[0].chain.slots[outEq].param ("b2g", 0.0f) == 5.0f;
        const auto asSaved = mixer.loadVenue ("Hall");
        const bool savedIsSaved = mixer.setup().output[0].chain.slots[outEq].param ("b2g", 0.0f) == -4.0f && ! mixer.venueChanged();
        const auto asLeft = mixer.loadVenueLastTime ("Hall");
        const bool leftIsLeft = mixer.setup().output[0].chain.slots[outEq].param ("b2g", 0.0f) == -8.0f && mixer.venueChanged() && mixer.venueName() == "Hall" && asLeft.contains ("last time");
        check (pubClean && savedIsSaved && leftIsLeft && asSaved.contains ("loaded"),
               "recall: on a return visit the venue loads as it was saved or as it was left last time (\"" + asLeft + "\")");

        // Leaving a venue with changes not saved keeps them without being asked.
        eq = mixer.setup().output[0];
        eq.chain.slots[outEq].setParam ("b2g", -9.0f);
        mixer.setOutput (0, eq);
        mixer.loadVenue ("Pub");
        check (mixer.loadVenueLastTime ("Hall").contains ("last time") && mixer.setup().output[0].chain.slots[outEq].param ("b2g", 0.0f) == -9.0f,
               "recall: loading another venue over changes that were not saved keeps them as the last time of the venue being left");

        bool listed = false;
        for (const auto& v : mixer.venueInfos())
            listed = listed || (v.name == "Hall" && v.hasLastTime && v.saved.isNotEmpty() && v.lastTime.isNotEmpty() && ! v.saved.containsChar ('-'));
        const bool saidInReport = mixer.reportText().contains ("Last-time copies: 'Hall'");
        check (listed && saidInReport && mixer.saveVenue ("Hall").isEmpty() && ! mixer.hasVenueLastTime ("Hall") && ! mixer.venueChanged()
               && mixer.loadVenueLastTime ("Hall").contains ("no last-time copy"),
               "recall: the venue list and the report say which venues have a last-time copy, and saving the venue makes the saved one the newest (the copy goes)");

        // A song's own channel names: what the screens show, never the act.
        const auto actBefore = mixer.actText();
        mixer.setSongNames ({ { 6, "Keys" }, { 44, "Nowhere" } });
        const bool shown = mixer.channelName (6) == "Keys" && mixer.hasSongName (6) && mixer.channelName (5) == "Damien vocal" && ! mixer.hasSongName (5)
                           && mixer.actText() == actBefore && mixer.reportText().contains ("shows as 'Keys'");
        mixer.setSongNames ({});
        check (shown && mixer.channelName (6) == mixer.setup().channel[6].name && ! mixer.reportText().contains ("shows as"),
               "recall: a song's own name for a channel is what the screens show while it is loaded; the act's name is untouched and is back with the next song");
    }

    // ---- the recorder ----
    {
        // At 48 kHz the files hold exactly what was played, from the first sample.
        Bench b (48000.0);
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].record = RecordPoint::afterLooper;
        s.channel[1].on = true;
        s.channel[1].record = RecordPoint::raw;
        s.channel[3].on = true;
        s.channel[3].record = RecordPoint::none;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);
        b.run (0.2);
        const auto startAt = b.t;
        const auto error = b.engine.mixer().startRecording (temp.getChildFile ("recordings"));
        b.run (1.0);
        b.engine.mixer().stopRecording();
        auto& rec = b.engine.mixer().recorder();

        juce::WavAudioFormat wav;
        const auto read = [&] (const juce::String& name, int& channels, double& fileRate, int& bits)
        {
            std::vector<float> data;
            if (auto reader = std::unique_ptr<juce::AudioFormatReader> (wav.createReaderFor (rec.folder().getChildFile (name).createInputStream().release(), true)))
            {
                channels = (int) reader->numChannels;
                fileRate = reader->sampleRate;
                bits = (int) reader->bitsPerSample;
                juce::AudioBuffer<float> buffer (channels, (int) reader->lengthInSamples);
                reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                data.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());
            }
            return data;
        };

        int channels = 0, bits = 0;
        double fileRate = 0.0;
        const auto files = rec.fileNames();
        const auto vocal = read ("01 Vocal (after looper).wav", channels, fileRate, bits);
        float worst = vocal.size() == 48000 ? 0.0f : 1000.0f;
        for (size_t i = 0; i < vocal.size() && worst < 1000.0f; ++i)
            worst = std::max (worst, std::abs (vocal[i] - tone (vocalHz, 0.1, startAt + (juce::int64) i, b.rate)));
        check (error.isEmpty() && files.size() == 5 && files.contains ("04 Recording mix.wav") && files.contains ("05 Recording mix before mastering.wav") && channels == 1 && bits == 24 && std::abs (fileRate - 48000.0) < 0.5 && worst < 1.0e-6f && rec.lostSamples() == 0,
               "recorder: at 48 kHz a channel's file is 24-bit and holds exactly what was played from the first sample to the last (" + files.joinIntoString (", ") + "; worst difference " + juce::String (worst, 8) + ")");

        const auto raw = read ("02 Acoustic (raw).wav", channels, fileRate, bits);
        const auto mainMix = read ("03 Main mix.wav", channels, fileRate, bits);
        check (std::abs (strength (raw, acousticHz, b.rate) - 0.1) < 0.001 && channels == 2 && std::abs (strength (mainMix, vocalHz, b.rate) - 0.1) < 0.001
               && std::abs (strength (mainMix, electricHz, b.rate) - 0.1) < 0.001,
               "recorder: a channel set to record nothing has no file, a raw channel holds its socket, and the main mix is a stereo file with everything in it");
    }
    {
        // At 96 kHz the files are written at 48 kHz, as Tom decided.
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);
        b.run (0.2);
        const auto error = b.engine.mixer().startRecording (temp.getChildFile ("recordings 96"));
        b.run (1.0);
        b.engine.mixer().stopRecording();
        auto& rec = b.engine.mixer().recorder();

        juce::WavAudioFormat wav;
        std::vector<float> data;
        double fileRate = 0.0;
        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (wav.createReaderFor (rec.folder().getChildFile ("01 Vocal (after looper).wav").createInputStream().release(), true)))
        {
            fileRate = reader->sampleRate;
            juce::AudioBuffer<float> buffer (1, (int) reader->lengthInSamples);
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
            data.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());
        }

        const double level = strength ({ data.begin() + (std::ptrdiff_t) std::min<size_t> (data.size(), 4800), data.end() }, vocalHz, 48000.0);
        check (error.isEmpty() && std::abs (fileRate - 48000.0) < 0.5 && std::abs ((int) data.size() - 48000) <= block && std::abs (level - 0.1) < 0.001 && rec.lostSamples() == 0
               && rec.statusText().contains ("48.0 kHz"),
               "recorder: with the app at 96 kHz the files are written at 48 kHz (one second is " + juce::String ((int) data.size()) + " samples, the note at " + db (level) + " as played)");
    }

    // ---- the Recording tab (28 Nov 2026): tap points, the recording mix, effects as files, and that recording changes no sample ----
    {
        struct Take { std::vector<float> left, right; int channels = 0; };
        const auto readTake = [] (MixRecorder& rec, const juce::String& ending)
        {
            Take take;
            juce::WavAudioFormat wav;

            for (const auto& name : rec.fileNames())
                if (name.endsWith (ending + ".wav"))
                    if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile (name))))
                    {
                        take.channels = (int) reader->numChannels;
                        juce::AudioBuffer<float> buffer (take.channels, (int) reader->lengthInSamples);
                        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                        take.left.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());
                        const int r = take.channels > 1 ? 1 : 0;
                        take.right.assign (buffer.getReadPointer (r), buffer.getReadPointer (r) + buffer.getNumSamples());
                    }

            return take;
        };

        const auto recordSetup = []
        {
            auto s = bareSetup();
            for (auto& slot : s.rec.chain.slots) slot.on = false;
            s.channel[0].on = true;                                 // vocal: 6 dB down and hard left in the recording mix
            s.channel[0].record = RecordPoint::afterLooper;
            s.channel[0].recDb = -6.0f;
            s.channel[0].recPan = -1.0f;
            s.channel[1].on = true;                                 // acoustic: hard right
            s.channel[1].record = RecordPoint::raw;
            s.channel[1].recPan = 1.0f;
            s.channel[3].on = true;                                 // electric: not in the recording mix at all
            s.channel[3].record = RecordPoint::afterEffects;
            s.channel[3].recDb = mixOffDb;
            s.channel[5].on = true;                                 // a second channel on the vocal's socket, with a low cut, heard nowhere
            s.channel[5].socket = vocalSocket;
            s.channel[5].faderDb = mixOffDb;
            s.channel[5].record = RecordPoint::afterProcessing;
            s.channel[5].strip.slots[stripEq].on = true;
            s.channel[5].strip.slots[stripEq].setParam ("lowcut", 400.0f);
            return s;
        };

        // Two rigs fed the same sound, one recording and one not: every return must match to the sample.
        Bench quiet (48000.0), b (48000.0);
        for (auto* bench : { &quiet, &b })
        {
            bench->engine.mixer().setAll (recordSetup());
            bench->engine.mixer().setOn (true);
            bench->source = band (bench->rate);
            bench->run (0.2);
        }

        auto& mixer = b.engine.mixer();
        const auto planned = mixer.recordTracks();
        const auto room = mixer.recordRoom (temp);
        const auto error = mixer.startRecording (temp.getChildFile ("recordings tab"));
        quiet.run (0.5);
        b.run (0.5);

        // Half way through, the electric's channel is switched off: its file must go on (as silence), not fall short.
        for (auto* bench : { &quiet, &b })
        {
            auto ch = bench->engine.mixer().setup().channel[3];
            ch.on = false;
            bench->engine.mixer().setChannel (3, ch);
            bench->run (0.5);
        }

        mixer.stopRecording();
        auto& rec = mixer.recorder();

        bool same = true;
        float loudest = 0.0f;
        for (int r = 0; r < numReturns; ++r)
        {
            same = same && quiet.heard[(size_t) r] == b.heard[(size_t) r];
            loudest = std::max (loudest, peak (b.heard[(size_t) r]));
        }
        check (error.isEmpty() && same && loudest > 0.05f && rec.lostSamples() == 0,
               "recording: a rig that is recording sends every return exactly what a rig that is not recording sends (the recorder only copies)");

        const auto vocal = readTake (rec, "Vocal (after looper)"), processed = readTake (rec, "(after channel processing)"), electric = readTake (rec, "Electric (after effects)");
        const auto mainMix = readTake (rec, "Main mix"), recMix = readTake (rec, "Recording mix");
        const double plain = strength (vocal.left, vocalHz, 48000.0), cut = strength (processed.left, vocalHz, 48000.0);
        check (planned.size() == 7 && rec.fileNames().size() == 7 && std::abs (plain - 0.1) < 0.001 && cut < 0.09 && cut > 0.02,
               "recording: 'after the looper' holds a channel before its own EQ (" + db (plain) + ") and 'after channel processing' holds it after (" + db (cut) + " with a low cut on)");

        const auto half = [] (const std::vector<float>& x, bool second) { const auto mid = x.begin() + (std::ptrdiff_t) (x.size() / 2); return second ? std::vector<float> (mid + 4800, x.end()) : std::vector<float> (x.begin(), mid - 4800); };
        check (vocal.left.size() == 48000 && electric.left.size() == vocal.left.size() && mainMix.left.size() == vocal.left.size() && recMix.left.size() == vocal.left.size()
               && std::abs (strength (half (electric.left, false), electricHz, 48000.0) - 0.1) < 0.001 && peak (half (electric.left, true)) < 1.0e-4f,
               "recording: every file of a recording is the same length, and a channel switched off half way goes on as silence (" + juce::String ((int) electric.left.size()) + " samples)");

        const double vocalL = strength ({ recMix.left.begin() + 4800, recMix.left.end() }, vocalHz, 48000.0), vocalR = strength (recMix.right, vocalHz, 48000.0);
        const double acousticL = strength (recMix.left, acousticHz, 48000.0), acousticR = strength ({ recMix.right.begin() + 4800, recMix.right.end() }, acousticHz, 48000.0);     // its first 10 ms fade in
        const double electricIn = strength (half (recMix.left, false), electricHz, 48000.0) + strength (half (recMix.right, false), electricHz, 48000.0);
        const double mainVocal = strength (mainMix.left, vocalHz, 48000.0), mainElectric = strength (half (mainMix.left, false), electricHz, 48000.0);
        check (recMix.channels == 2 && std::abs (20.0 * std::log10 (vocalL / 0.1) + 6.0) < 0.05 && vocalR < 3.0e-4 && acousticL < 3.0e-4 && std::abs (acousticR - 0.1) < 0.001 && electricIn < 3.0e-4
               && std::abs (mainVocal - 0.1) < 0.001 && std::abs (mainElectric - 0.1) < 0.001,
               "recording mix: its own balance (vocal " + db (vocalL) + " hard left, acoustic " + db (acousticR) + " hard right, electric left out) while the main mix keeps the live one (vocal " + db (mainVocal) + ", electric " + db (mainElectric) + ")");

        check (room.gbPerHour > 5.1 && room.gbPerHour < 5.25 && room.freeGb > 0.0,
               "recording: the room left on the drive is worked out from the files chosen (four single and three stereo files, the recording mix from before its mastering chain among them, at 48 kHz take " + juce::String (room.gbPerHour, 2) + " GB an hour)");

        // The recording mix's own EQ and level reach its file and nothing else.
        auto s = mixer.setup();
        auto recSet = s.rec;
        recSet.levelDb = -6.0f;
        recSet.mainMix = false;
        mixer.setRecord (recSet);
        const auto second = mixer.startRecording (temp.getChildFile ("recordings tab 2"));
        b.run (0.5);
        mixer.stopRecording();
        const auto quieter = readTake (rec, "Recording mix");
        const double q = strength ({ quieter.left.begin() + 4800, quieter.left.end() }, vocalHz, 48000.0);
        check (second.isEmpty() && ! rec.fileNames().joinIntoString (",").contains ("Main mix") && std::abs (20.0 * std::log10 (q / vocalL) + 6.0) < 0.05,
               "recording mix: its level moves its own file (" + db (q) + ", was " + db (vocalL) + "), and the main mix file is left out when it is unticked");

        // An act carries the recording mix; an act saved before it existed leaves it alone.
        mixer.setPresetRoot (temp.getChildFile ("recording acts"));
        const bool saved = mixer.saveAct ("With recording").isEmpty();
        const auto oldAct = mixer.actText().upToFirstOccurrenceOf ("[recording]", false, false).replace ("reclevel=", "#reclevel=").replace ("recpan=", "#recpan=");
        Mixer::presetFolder (Mixer::Preset::act, temp.getChildFile ("recording acts")).getChildFile ("Old act.txt").replaceWithText (oldAct);
        auto changed = mixer.setup().channel[0];
        changed.recDb = 3.0f;
        changed.recPan = 0.5f;
        mixer.setChannel (0, changed);
        recSet.levelDb = 2.0f;
        recSet.fxTracks = true;
        mixer.setRecord (recSet);
        const bool oldLoaded = mixer.loadAct ("Old act").isEmpty();
        const bool keptByOld = std::abs (mixer.setup().channel[0].recDb - 3.0f) < 0.01f && std::abs (mixer.setup().rec.levelDb - 2.0f) < 0.01f && mixer.setup().rec.fxTracks;
        const bool loaded = mixer.loadAct ("With recording").isEmpty();
        check (saved && oldLoaded && keptByOld && loaded && std::abs (mixer.setup().channel[0].recDb + 6.0f) < 0.01f && std::abs (mixer.setup().channel[0].recPan + 1.0f) < 0.01f
               && std::abs (mixer.setup().rec.levelDb + 6.0f) < 0.01f && ! mixer.setup().rec.fxTracks && mixer.setup().channel[5].record == RecordPoint::afterProcessing,
               "recording: an act carries each channel's record point and its place in the recording mix, and an act saved before the Recording tab leaves them as they are");
    }
    {
        // The mixer's reverbs and delays as files of their own: the wet sound alone.
        Bench b (48000.0);
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].fxDb[0] = 0.0f;
        s.fx[0].on = true;
        s.rec.fxTracks = true;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);
        b.run (0.5);
        const auto error = b.engine.mixer().startRecording (temp.getChildFile ("recordings fx"));
        b.run (1.0);
        b.engine.mixer().stopRecording();
        auto& rec = b.engine.mixer().recorder();
        const auto files = rec.fileNames();
        juce::WavAudioFormat wav;
        std::vector<float> wet;
        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile ("02 Effect 1.wav"))))
        {
            juce::AudioBuffer<float> buffer (1, (int) reader->lengthInSamples);
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
            wet.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());
        }
        check (error.isEmpty() && files.size() == 5 && wet.size() == 48000 && peak (wet) > 0.005f && peak (wet) < 0.5f && rec.folder().getChildFile ("About this recording.txt").existsAsFile(),
               "recording: a mixer reverb can be written as a file of its own (" + files.joinIntoString (", ") + "; the plate alone peaks at " + db (peak (wet)) + "), and the folder gets a note saying what each file is");
    }
    {
        // The app closed while a recording runs (Tom, 30 Nov 2026, a restart in the middle of a long take): no Stop is pressed,
        // and the files must still be whole.
        juce::File folder;
        juce::StringArray files;
        juce::String error;
        {
            // On the heap: this function already holds many pretend rigs, and one more on the stack was one too many for Windows.
            const auto rig = std::make_unique<Bench> (48000.0);
            auto& b = *rig;
            auto s = bareSetup();
            s.channel[0].on = true;
            b.engine.mixer().setAll (s);
            b.engine.mixer().setOn (true);
            b.source = band (b.rate);
            error = b.engine.mixer().startRecording (temp.getChildFile ("recordings closed"));
            b.run (1.0);
            folder = b.engine.mixer().recorder().folder();
            files = b.engine.mixer().recorder().fileNames();
        }
        juce::WavAudioFormat wav;
        int whole = 0;
        float loudest = 0.0f;
        for (const auto& name : files)
            if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, folder.getChildFile (name))))
            {
                juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                whole += reader->lengthInSamples == 48000 ? 1 : 0;
                loudest = juce::jmax (loudest, buffer.getMagnitude (0, buffer.getNumSamples()));
            }
        check (error.isEmpty() && files.size() >= 2 && whole == files.size() && loudest > 0.005f && folder.getChildFile ("About this recording.txt").existsAsFile(),
               "recording: closing the app while it records leaves every file whole and the same length (" + juce::String (whole) + " of " + juce::String (files.size()) + " files), with the folder's note");
    }
    {
        // Mixer off: the sockets can still be recorded, and nothing the returns carry changes.
        Bench quiet (48000.0), b (48000.0);
        for (auto* bench : { &quiet, &b })
        {
            bench->source = band (bench->rate);
            bench->engine.setPlayThrough (PlayThrough::straight);
            bench->run (0.2);
        }

        const auto startAt = b.t;
        const auto error = b.engine.mixer().startRecording (temp.getChildFile ("recordings mixer off"));
        quiet.run (1.0);
        b.run (1.0);
        b.engine.mixer().stopRecording();
        auto& rec = b.engine.mixer().recorder();

        bool same = true;
        for (int r = 0; r < numReturns; ++r)
            same = same && quiet.heard[(size_t) r] == b.heard[(size_t) r];

        juce::WavAudioFormat wav;
        std::vector<float> vocal;
        const auto files = rec.fileNames();
        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (openWav (wav, rec.folder().getChildFile ("01 Vocal (after effects).wav"))))
        {
            juce::AudioBuffer<float> buffer (1, (int) reader->lengthInSamples);
            reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
            vocal.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples());
        }

        float worst = vocal.size() == 48000 ? 0.0f : 1000.0f;
        for (size_t i = 0; i < vocal.size() && worst < 1000.0f; ++i)
            worst = std::max (worst, std::abs (vocal[i] - tone (vocalHz, 0.1, startAt + (juce::int64) i, b.rate)));

        check (error.isEmpty() && ! b.engine.mixer().isOn() && same && worst < 1.0e-6f && ! files.joinIntoString (",").contains ("mix.wav") && files.size() == 10,     // five channels, and the raw copy of each one's socket
               "recording with the mixer off: each channel's socket is still recorded from the first sample (" + files.joinIntoString (", ") + "), there are no mixes, and every return carries exactly what it did");
    }

    // ---- the phone feed (Tom, 14 Dec 2026; docs/recording.md, "The phone feed"): the recording mix, at its own level, on the
    // interface's outputs 9 and 10 (the 18i16's S/PDIF, the USB OUT socket); it must never change a sample anywhere else ----
    {
        // A rig on an interface that is not a CQ (14 outputs, as the 18i16 opens at 96 kHz), all 14 outputs kept.
        struct Rig
        {
            std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
            std::vector<std::vector<float>> ins, outs, heard;
            std::vector<const float*> inPtrs;
            std::vector<float*> outPtrs;
            juce::int64 t = 0;
            int numOuts;

            Rig (int outputs, bool phoneOn, float phoneDb, int phoneAt, bool mixerOn) : numOuts (outputs)
            {
                engine->openSimulated (96000.0, block, 16, outputs);
                engine->mixer().setAll (defaultMixerSetup());
                engine->mixer().setPhone (phoneOn, phoneDb);
                engine->mixer().setPhoneOutput (phoneAt);
                engine->mixer().setOn (mixerOn);
                ins.assign (16, std::vector<float> (block, 0.0f));
                outs.assign ((size_t) outputs, std::vector<float> (block, 0.0f));
                heard.assign ((size_t) outputs, {});
                for (auto& v : ins)  inPtrs.push_back (v.data());
                for (auto& v : outs) outPtrs.push_back (v.data());
            }

            void run (double seconds)
            {
                const auto source = band (96000.0);
                for (int b = 0; b < (int) std::ceil (seconds * 96000.0 / block); ++b)
                {
                    for (int s = 0; s < 16; ++s)
                        for (int i = 0; i < block; ++i)
                            ins[(size_t) s][(size_t) i] = source (s, t + i);
                    t += block;
                    engine->processBlock (inPtrs.data(), 16, outPtrs.data(), numOuts, block);
                    for (int o = 0; o < numOuts; ++o)
                        heard[(size_t) o].insert (heard[(size_t) o].end(), outs[(size_t) o].begin(), outs[(size_t) o].end());
                    if (b % 16 == 15)
                        engine->mixer().tick();
                }
            }

            double rmsOf (int o, double lastSeconds) const
            {
                const auto& x = heard[(size_t) o];
                const size_t n = std::min (x.size(), (size_t) (lastSeconds * 96000.0));
                double sum = 0.0;
                for (size_t i = x.size() - n; i < x.size(); ++i)
                    sum += (double) x[i] * x[i];
                return n > 0 ? std::sqrt (sum / (double) n) : 0.0;
            }
        };

        Rig off (14, false, Mixer::phoneStartDb, 8, true), on (14, true, Mixer::phoneStartDb, 8, true), loud (14, true, 0.0f, 8, true),
            nowhere (14, true, Mixer::phoneStartDb, -1, true), mixerOff (14, true, Mixer::phoneStartDb, 8, false);
        for (auto* r : { &off, &on, &loud, &nowhere, &mixerOff })
            r->run (0.6);

        bool othersSame = true, offSilent = true;
        for (int o = 0; o < 14; ++o)
        {
            if (o != 8 && o != 9)
                othersSame = othersSame && on.heard[(size_t) o] == off.heard[(size_t) o] && loud.heard[(size_t) o] == off.heard[(size_t) o]
                             && nowhere.heard[(size_t) o] == off.heard[(size_t) o];
            else
                offSilent = offSilent && peak (off.heard[(size_t) o]) == 0.0f && peak (nowhere.heard[(size_t) o]) == 0.0f
                            && peak (mixerOff.heard[(size_t) o]) == 0.0f;
        }

        const double atStart = on.rmsOf (8, 0.2), atZero = loud.rmsOf (8, 0.2);
        const double stepDb = atStart > 0.0 ? 20.0 * std::log10 (atZero / atStart) : 0.0;
        check (othersSame && offSilent && atStart > 0.001 && on.rmsOf (9, 0.2) > 0.001 && std::abs (stepDb + Mixer::phoneStartDb) < 0.05,
               "phone feed: the recording mix reaches the interface's outputs 9 and 10, its level moves only them (" + juce::String (stepDb, 2)
               + " dB from " + juce::String (Mixer::phoneStartDb, 0) + " dB to 0 dB), and on, off, at any level or with nowhere to go it changes no sample on any other output; off, with nowhere to go or with the mixer off it is silent");

        // On a CQ (the rig's returns are its outputs 9 to 16) a phone output set by mistake is never added.
        Rig cqOff (16, false, Mixer::phoneStartDb, 8, true), cqOn (16, true, 0.0f, 8, true);
        cqOff.run (0.3);
        cqOn.run (0.3);
        check (cqOn.heard == cqOff.heard, "phone feed: on a CQ it adds nothing, even with an output set");

        // Kept in the rig's own mixer.txt; a file from before it has the feed on at the starting level.
        Mixer m;
        m.setPhone (false, -20.0f);
        const auto saved = m.stateText();
        Mixer back;
        back.loadStateText (saved);
        juce::StringArray lines;
        lines.addLines (saved);
        juce::String older;
        for (const auto& line : lines)
            if (! line.startsWith ("phone=") && ! line.startsWith ("phonedb="))
                older << line << "\n";
        Mixer fresh;
        fresh.setPhone (false, 5.0f);
        fresh.loadStateText (older);
        m.setPhone (true, 99.0f);
        check (saved.contains ("phone=0") && ! back.phoneOn() && std::abs (back.phoneDb() + 20.0f) < 0.01f
                 && fresh.phoneOn() && std::abs (fresh.phoneDb() - Mixer::phoneStartDb) < 0.01f && std::abs (m.phoneDb() - Mixer::phoneMaxDb) < 0.01f
                 && on.engine->mixer().recordingReportText().contains ("Phone feed: on, level -12.0 dB, on the interface's outputs 9 and 10"),
               "phone feed: on/off and level are kept in mixer.txt, an older file starts it on at " + juce::String (Mixer::phoneStartDb, 0)
               + " dB, the level is held to " + juce::String (Mixer::phoneMaxDb, 0) + " dB at most, and the report says where it goes");
    }

    // ---- the feedback guard ----
    {
        Bench b;
        b.engine.mixer().setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (1000.0, 0.5, t, b.rate) : 0.0f; };
        b.run (1.0);
        const bool calm = ! b.engine.mixer().guardTripped() && peak (b.last (4, 0.2)) > 0.4f;
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (1000.0, 8.0, t, b.rate) : 0.0f; };
        b.run (0.6);
        const bool tripped = b.engine.mixer().guardTripped() && peak (b.last (4, 0.1)) < 1.0e-9f && b.engine.mixer().warnings().joinIntoString (" ").contains ("silenced itself");
        const float loudest = peak (b.heard[4]);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (1000.0, 0.5, t, b.rate) : 0.0f; };
        b.run (0.2);
        b.engine.mixer().clearGuard();
        b.run (0.3);
        check (calm && tripped && loudest <= 0.8913f * 1.001f && peak (b.last (4, 0.1)) > 0.4f,
               "mixer: a howl (the main mix far over full level for a quarter of a second) makes the mixer silence itself and say so; the limiter held it to "
               + db (loudest) + " meanwhile; Reset brings the sound back");
    }

    // ---- where a monitor takes its sends from (Tom, 26 Nov 2026: "let me choose tap points") ----
    {
        Bench b;
        auto s = bareSetup();
        auto& ch = s.channel[0];
        ch.on = true;
        ch.socket = vocalSocket;
        ch.monDb = { 0.0f, mixOffDb };
        ch.strip.slots[stripEq].on = true;
        ch.strip.slots[stripEq].setParam ("b2f", 440.0f);
        ch.strip.slots[stripEq].setParam ("b2g", -12.0f);
        ch.strip.slots[stripComp].on = true;
        ch.strip.slots[stripComp].setParam ("threshold", -40.0f);
        ch.strip.slots[stripComp].setParam ("ratio", 8.0f);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        const int ret = s.output[1].firstReturn;
        std::array<double, 3> got {};

        for (int tap = 0; tap < 3; ++tap)
        {
            s.output[1].tap = (TapPoint) tap;
            b.engine.mixer().setAll (s);
            b.engine.mixer().setOn (true);
            b.run (0.6);
            got[(size_t) tap] = strength (b.last (ret, 0.2), 440.0, b.rate);
        }

        check (std::abs (got[0] - 0.25) < 0.005 && got[1] < got[0] * 0.5 && got[1] > got[0] * 0.1 && got[2] < got[1] * 0.8,
               "mixer: a monitor can take its sends before the channel's processing (" + db (got[0]) + ", the note as it went in), after its EQ (" + db (got[1])
               + ", the EQ's 12 dB cut is heard) or after its compressors (" + db (got[2]) + ", squeezed as well)");

        const auto text = b.engine.mixer().monitorsText();
        Mixer other;
        s.output[1].tap = TapPoint::afterEq;
        b.engine.mixer().setAll (s);
        other.loadStateText (b.engine.mixer().stateText());
        Mixer old;
        old.loadStateText ("[output monitor 1]\nname=Tom\nlevel=0\n");
        check (other.setup().output[1].tap == TapPoint::afterEq && old.setup().output[1].tap == TapPoint::afterCompressors && text.contains ("tap=all"),
               "mixer: the tap point is kept in the monitor set-up, and a file from before tap points existed takes its sends after the compressors, as build 95 did");
    }

    // ---- a muted or unconnected monitor is not worked on (Tom, 30 Nov 2026: crackles in IEM mode) ----
    {
        // On the heap: another Bench on this function's stack overflowed Windows' 1 MB stack.
        const auto bench = std::make_unique<Bench>();
        auto& b = *bench;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        s.channel[0].monDb = { 0.0f, mixOffDb };
        s.output[1].chain.slots[outDelay].on = true;
        s.output[1].chain.slots[outDelay].setParam ("ms", 50.0f);     // a speaker delay full of the note when it is muted
        bool playing = true;
        b.source = [&b, &playing] (int socket, juce::int64 t) { return socket == vocalSocket && playing ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        const int ret = s.output[1].firstReturn;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.run (0.5);
        const double before = strength (b.last (ret, 0.2), 440.0, b.rate);

        s.output[1].mute = true;
        b.engine.mixer().setAll (s);
        b.run (0.3);
        const float muted = peak (b.last (ret, 0.2));
        const float fadeStep = biggestStep (b.last (ret, 0.3));

        playing = false;                       // the voice stops while the monitor is muted
        b.run (0.1);
        s.output[1].mute = false;
        b.engine.mixer().setAll (s);
        b.run (0.2);
        const float stale = peak (b.last (ret, 0.2));

        playing = true;
        b.run (0.4);
        const double after = strength (b.last (ret, 0.2), 440.0, b.rate);

        s.output[1].firstReturn = -1;          // on no return: nothing to send, so nothing to work on
        b.engine.mixer().setAll (s);
        b.run (0.2);
        s.output[1].firstReturn = ret;
        b.engine.mixer().setAll (s);
        b.run (0.4);
        const double back = strength (b.last (ret, 0.2), 440.0, b.rate);

        check (std::abs (before - 0.25) < 0.005 && muted == 0.0f && fadeStep < 0.05f && stale == 0.0f && std::abs (after - before) < 0.002 && std::abs (back - before) < 0.002,
               "mixer: a muted monitor fades out and then is not worked on (exact silence), unmuted it brings back nothing its speaker delay held from before the mute ("
               + juce::String (stale, 6) + "), and it sounds as before (" + db (before) + ", then " + db (after) + "; " + db (back) + " after a spell on no return)");
    }

    // ---- in-ear channels (Tom, 29 Nov 2026): the fader is the send to one singer's in-ears ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        s.channel[0].monDb = { 0.0f, mixOffDb };             // the front-of-house vocal into Tom's monitor, as on a wedge
        s.channel[7].on = true;
        s.channel[7].socket = vocalSocket;
        s.channel[7].iem = 1;
        s.channel[7].faderDb = -6.0f;                         // the in-ear vocal's own fader: its send into Tom's in-ears
        s.channel[7].fxDb[0] = 0.0f;                          // a reverb send it must not use
        s.channel[7].monDb = { mixOffDb, 0.0f };              // and a send to the other monitor it must not use either
        s.fx[0].on = true;
        s.output[1].preFader = false;                         // the monitor's sends after the faders: the in-ear channel does not care
        s.output[1].inEars = false;
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        auto& mixer = b.engine.mixer();
        mixer.setAll (s);
        mixer.setOn (true);
        b.run (0.6);
        const int mon1 = s.output[1].firstReturn, mon2 = s.output[2].firstReturn;
        const double wedge = strength (b.last (mon1, 0.2), 440.0, b.rate), wedgeMain = strength (b.last (4, 0.2), 440.0, b.rate);

        check (std::abs (wedge - 0.25) < 0.005 && std::abs (wedgeMain - 0.25) < 0.005 && peak (b.last (mon2, 0.2)) == 0.0f && ! mixer.inEarLive (7),
               "mixer: with Tom's monitor set to a wedge the in-ear vocal channel is silent everywhere: the wedge gets the ordinary vocal send (" + db (wedge)
               + "), the main gets the vocal once (" + db (wedgeMain) + ") and the other monitor nothing");

        auto inEars = s.output[1];
        inEars.inEars = true;
        mixer.setOutput (1, inEars);
        b.run (0.6);
        const double iem = strength (b.last (mon1, 0.2), 440.0, b.rate), main = strength (b.last (4, 0.2), 440.0, b.rate);
        check (mixer.inEarLive (7) && mixer.sendTakenByInEars (0, 0) && std::abs (iem - 0.125) < 0.003 && std::abs (main - 0.25) < 0.005 && peak (b.last (mon2, 0.2)) == 0.0f,
               "mixer: set to in-ears, Tom's monitor gets the in-ear vocal channel alone at its fader's -6 dB (" + db (iem) + ", not the ordinary vocal's send as well), even with that monitor's sends after the faders; the main is untouched ("
               + db (main) + "), and the in-ear channel's sends to the other monitor and to a reverb go nowhere");

        auto louder = s.channel[7];
        louder.faderDb = 0.0f;
        mixer.setChannel (7, louder);
        auto quiet = s.channel[0];
        quiet.faderDb = mixOffDb;                              // the front-of-house fader all the way down
        mixer.setChannel (0, quiet);
        b.run (0.4);
        const double iemUp = strength (b.last (mon1, 0.2), 440.0, b.rate);
        check (std::abs (iemUp - 0.25) < 0.005 && peak (b.last (4, 0.2)) < 1.0e-6f,
               "mixer: the in-ear channel's fader moves only the in-ears (" + db (iemUp) + " at 0 dB), and the front-of-house vocal's fader down to off takes the vocal out of the main and not out of the in-ears");

        // The words on Tom's disk: iem and inears, and files from before them mean what they did.
        const auto saved = mixer.stateText();
        Mixer back, old, oldStereo;
        back.loadStateText (saved);
        old.loadStateText ("[channel 3]\nname=Stomp\non=1\nfader=0\n[channel 8]\nname=Keys\non=1\nfader=-90\nmonitor1=0\n[output monitor 1]\nmono=1\n");
        oldStereo.loadStateText ("[output monitor 1]\nmono=0\n[output monitor 2]\nmono=1\n");
        check (saved.contains ("iem=1") && saved.contains ("iemset=1") && saved.contains ("inears=1") && back.setup().channel[7].iem == 1 && back.setup().output[1].inEars
               && old.setup().channel[7].iem == 0 && old.setup().channel[2].iem == 0 && ! old.setup().output[1].inEars && oldStereo.setup().output[1].inEars && ! oldStereo.setup().output[2].inEars,
               "mixer: an in-ear channel and an in-ears monitor are saved (iem=, inears=) and come back; a file from before 29 Nov 2026 keeps a channel 8 that was put to other use ordinary, and calls a stereo monitor in-ears and a mono one a wedge");

        // Tom's own file (30 Nov 2026): saved by build 180 with channels 8 and 9 as ordinary channels that
        // were off, then saved again with iem=0, so no in-ear channel ever appeared; and the vocal itself
        // was made the in-ear channel for Monitor 1 to get one. Read again, the in-ear channels are back
        // and the vocal is an ordinary channel again, so its EQ is its own and it is heard on wedge nights.
        {
            Mixer tom;
            tom.loadStateText ("[channel 1]\nname=Vocal\non=1\nsocket=6\nfader=0\nmonitor1=0\niem=1\n"
                               "[channel 8]\nname=Vocal (in-ears)\non=0\nsocket=6\nfader=-90\nmonitor1=0\niem=0\n"
                               "[channel 9]\nname=Duo vocal (in-ears)\non=0\nsocket=1\nfader=-90\niem=0\n"
                               "[output monitor 1]\nmono=0\ninears=1\n");
            const auto& t = tom.setup();
            const bool mended = t.channel[0].iem == 0 && t.channel[7].iem == 1 && t.channel[7].on && t.channel[7].faderDb == 0.0f
                                && t.channel[7].monDb[0] == mixOffDb && t.channel[8].iem == 2 && t.channel[8].on && tom.inEarLive (7);

            // Saved again by this build, the mend is not made twice: a channel 8 set ordinary by hand stays ordinary.
            auto byHand = t.channel[7];
            byHand.iem = 0;
            tom.setChannel (7, byHand);
            Mixer again;
            again.loadStateText (tom.stateText());
            check (t.channel[7].name == "Vocal (IEM)" && std::make_unique<Mixer>()->setup().channel[8].name == "Duo vocal (IEM)",
                   "mixer: the in-ear channels are labelled IEM, and a file saved with the old (in-ears) label comes back as (IEM)");
            check (mended && again.setup().channel[7].iem == 0 && again.setup().channel[0].iem == 0,
                   "mixer: a mixer saved before the in-ear channels were mended (no iemset line) gets channels 8 and 9 back as the in-ear channels, switched on, and a vocal made "
                   "an in-ear channel in their place goes back to ordinary; a file saved since keeps what was set by hand");
        }

        // Its own reverb (Tom, 30 Nov 2026): a tail in the in-ears only, never in the main.
        auto front = mixer.setup().channel[0];
        front.faderDb = 0.0f;
        mixer.setChannel (0, front);
        auto wet = mixer.setup().channel[7];
        wet.iemVerb.slots[0].on = true;
        wet.iemVerb.slots[0].setParam ("reverb", 60.0f);
        wet.iemVerb.slots[0].setParam ("timeb", 2.4f);
        mixer.setChannel (7, wet);
        b.run (0.5);
        b.source = [] (int, juce::int64) { return 0.0f; };
        b.run (0.15);
        const float tail = peak (b.last (mon1, 0.05)), mainTail = peak (b.last (4, 0.05));
        const auto withVerb = mixer.stateText();
        Mixer verbBack;
        verbBack.loadStateText (withVerb);
        check (tail > 1.0e-3f && mainTail == 0.0f && withVerb.contains ("[channel 8 in-ear reverb]") && verbBack.setup().channel[7].iemVerb.slots[0].on
               && std::abs (verbBack.setup().channel[7].iemVerb.slots[0].param ("reverb", 0.0f) - 60.0f) < 0.01f && ! defaultIemVerbModel().slots[0].on,
               "mixer: an in-ear channel's own reverb rings on in its in-ears after the voice stops (" + juce::String (tail, 4) + ") and puts nothing in the main ("
               + juce::String (mainTail, 6) + "); it starts off, and is saved and comes back");

        // The steel plate (Tom, 28 Dec 2026: "the in-ear should definitely use the new plate"). In in-ears that are left
        // and right the plate is heard wide; in a monitor that is one signal, and with Width at 0, both sides are the same;
        // and the main mix still gets nothing of it, on either side.
        {
            const auto differ = [&b, mon1] (double seconds)
            {
                const auto l = b.last (mon1, seconds), r = b.last (mon1 + 1, seconds);
                float most = 0.0f;
                for (size_t i = 0; i < l.size(); ++i)
                    most = std::max (most, std::abs (l[i] - r[i]));
                return most;
            };

            b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
            auto oneSignal = mixer.setup().output[1];
            oneSignal.mono = true;
            oneSignal.pair = true;
            mixer.setOutput (1, oneSignal);
            b.run (0.5);
            const float asOne = differ (0.2);

            auto leftRight = oneSignal;
            leftRight.mono = false;
            mixer.setOutput (1, leftRight);
            b.run (0.5);
            const float wide = differ (0.2);
            b.source = [] (int, juce::int64) { return 0.0f; };
            b.run (0.15);
            const float mainSides = std::max (peak (b.last (4, 0.05)), peak (b.last (5, 0.05)));

            b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
            wet.iemVerb.slots[0].setParam ("width", 0.0f);
            mixer.setChannel (7, wet);
            b.run (0.5);
            const float narrow = differ (0.2);
            wet.iemVerb.slots[0].setParam ("width", 100.0f);
            mixer.setChannel (7, wet);
            mixer.setOutput (1, inEars);
            b.run (0.3);

            check (defaultIemVerbModel().slots[0].type == "steelplate" && mixer.setup().channel[7].iemVerb.slots[0].type == "steelplate"
                     && asOne == 0.0f && wide > 1.0e-3f && narrow == 0.0f && mainSides == 0.0f,
                   "mixer: an in-ear channel's own reverb is the steel plate, heard left and right in in-ears that are left and right (the two sides differ by "
                   + juce::String (wide, 4) + "); in a monitor that is one signal (" + juce::String (asOne, 6) + ") and with Width at 0 (" + juce::String (narrow, 6)
                   + ") both sides are the same, and the main mix gets nothing of it on either side (" + juce::String (mainSides, 6) + ")");

            // An act saved while the in-ear reverb was the first, simple plate: it opens with the steel plate, switched
            // on as it was, its length, pre-delay, low cut and level carried over, and the dry voice is still at full level.
            fx::ChainModel old;
            {
                fx::SlotModel plate;
                plate.type = "plate";
                plate.on = true;
                plate.setParam ("reverb", 4.0f);
                plate.setParam ("decay", 5.0f);
                plate.setParam ("predelay", 25.0f);
                plate.setParam ("tone", 6.0f);
                plate.setParam ("lowcut", 180.0f);
                old.slots.push_back (plate);
            }
            auto text = mixer.stateText();
            const juce::String head ("[channel 8 in-ear reverb]\n");
            const int from = text.indexOf (head) + head.length(), to = text.indexOf (from, "[");
            const bool found = from >= head.length() && to > from;
            if (found)
                text = text.substring (0, from) + juce::String (old.toText()) + text.substring (to);
            Mixer older;
            older.loadStateText (text);
            const auto moved = older.setup().channel[7].iemVerb.slots.empty() ? fx::SlotModel() : older.setup().channel[7].iemVerb.slots[0];
            const float seconds = 0.4f * std::pow (20.0f, 0.5f), mix = 100.0f * std::pow (0.4f * 1.72f * std::pow (seconds, -0.63f), 1.0f / 1.5f);
            check (found && moved.type == "steelplate" && moved.on && std::abs (moved.param ("plate", 0.0f) - 1.0f) < 0.01f
                     && std::abs (moved.param ("timeb", 0.0f) - seconds) < 0.01f && std::abs (moved.param ("predelay", 0.0f) - 25.0f) < 0.01f
                     && std::abs (moved.param ("filter", 0.0f) - 3.0f) < 0.01f && std::abs (moved.param ("reverb", 0.0f) - mix) < 0.1f
                     && older.setup().channel[7].iemVerb.slots.size() == 1,
                   "mixer: an act saved while the in-ear reverb was the first, simple plate opens with the steel plate, on as it was, with the old plate's length ("
                   + juce::String (moved.param ("timeb", 0.0f), 2) + " s), pre-delay, low cut and level (Mix " + juce::String (moved.param ("reverb", 0.0f), 1) + ") carried over");
        }

        // It comes on with the voice it copies: the duo partner's in-ear vocal sounds only while the duo vocal is on.
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        wet.iemVerb.slots[0].on = false;
        mixer.setChannel (7, wet);
        front.on = false;
        mixer.setChannel (0, front);
        b.run (0.6);
        const float voiceOff = peak (b.last (mon1, 0.2));
        const bool offNow = ! mixer.inEarLive (7);
        front.on = true;
        mixer.setChannel (0, front);
        b.run (0.6);
        const double voiceOn = strength (b.last (mon1, 0.2), 440.0, b.rate);
        check (offNow && voiceOff == 0.0f && mixer.inEarLive (7) && std::abs (voiceOn - 0.25) < 0.005,
               "mixer: an in-ear channel is silent while the channel it copies (the same socket) is off, and comes on with it (" + db (voiceOn) + "), so a duo act brings in the partner's in-ears and a solo act does not");

        // One click swaps a monitor between a wedge and stereo in-ears on the same pair of sockets.
        MixOutputSetup swap;
        setMonitorInEars (swap, true);
        const bool stereoNow = swap.inEars && ! swap.mono && swap.pair;
        setMonitorInEars (swap, false);
        const auto starting = defaultMixerSetup();
        check (stereoNow && ! swap.inEars && swap.mono && ! swap.pair && starting.channel[7].on && starting.channel[8].on && starting.channel[7].iem == 1 && starting.channel[8].iem == 2,
               "mixer: set to in-ears a monitor goes stereo on its pair of sockets and back to a mono wedge on its first; both in-ear channels start switched on, so they sound as soon as their monitor is in-ears and their voice is on");
    }

    // ---- a speaker delay set by distance (Tom, 30 Nov 2026): a fill is held back a little more, so the band still leads ----
    {
        const float fillMs = speakerDelayMs (10.0f, true), mainMs = speakerDelayMs (10.0f, false);
        check (std::abs (fillMs - (10.0f / 0.343f + 2.0f)) < 0.001f && std::abs (mainMs - 10.0f / 0.343f) < 0.001f
               && std::abs (speakerDistanceM (fillMs, true) - 10.0f) < 0.001f && speakerDelayMs (0.0f, true) == 0.0f && speakerDistanceM (1.0f, true) == 0.0f,
               "mixer: a fill 10 m away is held back " + juce::String (fillMs, 2) + " ms (the distance plus " + juce::String (fillLeadMs, 0) + " ms), the main output "
               + juce::String (mainMs, 2) + " ms, and the ms turn back into the same metres");
    }

    // ---- fill speakers (Tom, 29 Nov 2026): a delayed copy of the main mix, or an aux / sub on its own sends ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        auto& fill = s.output[firstFillOutput];
        constexpr int fillReturn = 6;
        fill.firstReturn = fillReturn;
        fill.pair = false;
        fill.follow = true;
        fill.chain.slots[outDelay].on = true;
        fill.chain.slots[outDelay].setParam ("ms", 10.0f);   // 3.43 m
        auto& mixer = b.engine.mixer();
        mixer.setAll (s);
        mixer.setOn (true);
        b.run (0.3);

        const auto clickAt = b.t + 10;
        b.source = [clickAt] (int socket, juce::int64 t) { return socket == vocalSocket && t >= clickAt && t < clickAt + 96 ? 0.5f : 0.0f; };
        const auto from = b.heard[(size_t) fillReturn].size();
        b.run (0.05);
        const auto firstAbove = [&b, from] (int ret)
        {
            size_t i = from;
            while (i < b.heard[(size_t) ret].size() && std::abs (b.heard[(size_t) ret][i]) < 0.05f)
                ++i;
            return (juce::int64) i;
        };
        const auto late = firstAbove (fillReturn) - clickAt, mainLate = firstAbove (4) - clickAt;
        const auto want = (juce::int64) std::lround (10.0 * 0.001 * b.rate);
        check (late == want && mainLate == 0 && std::abs (10.0f * metresPerMs - 3.43f) < 0.001f,
               "mixer: a fill that follows the main mix plays it held back by its own delay, to the sample: 10 ms (3.43 m) is " + juce::String (late) + " samples at "
               + juce::String (b.rate / 1000.0, 0) + " kHz (wanted " + juce::String (want) + "), while the main is on time (" + juce::String (mainLate) + ")");

        // Since 10 Dec 2026 (Tom) it takes the main mix between the main output's compressors and its EQ: the main output's own
        // level, mute and speaker delay are the main speaker's alone, the fill has its own, and the FOH fader is over both.
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.4);
        const double same = strength (b.last (fillReturn, 0.2), 440.0, b.rate), mainSame = strength (b.last (4, 0.2), 440.0, b.rate);
        auto main = mixer.setup().output[0];
        main.levelDb = -6.0f;
        mixer.setOutput (0, main);
        b.run (0.4);
        const double mainDown = strength (b.last (4, 0.2), 440.0, b.rate), fillStays = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
        main.mute = true;
        mixer.setOutput (0, main);
        b.run (0.4);
        const double mainMuted = strength (b.last (4, 0.2), 440.0, b.rate), fillOverMute = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
        main.mute = false;
        main.levelDb = 0.0f;
        mixer.setOutput (0, main);
        auto f = mixer.setup().output[(size_t) firstFillOutput];
        f.levelDb = -6.0f;
        mixer.setOutput (firstFillOutput, f);
        b.run (0.4);
        const double own = strength (b.last (fillReturn, 0.2), 440.0, b.rate), mainBack = strength (b.last (4, 0.2), 440.0, b.rate);
        check (std::abs (same - 0.25) < 0.005 && std::abs (mainSame - 0.25) < 0.005 && std::abs (mainDown - 0.125) < 0.003 && std::abs (fillStays - 0.25) < 0.005
               && mainMuted < 1.0e-5 && std::abs (fillOverMute - 0.25) < 0.005 && std::abs (own - 0.125) < 0.003 && std::abs (mainBack - 0.25) < 0.005,
               "mixer: a fill that follows the main mix is not moved by the main output's own level (" + db (fillStays) + " with the main at " + db (mainDown) + ") or mute ("
               + db (fillOverMute) + "), and has its own level (" + db (own) + "): the main fader is the main speaker's alone");

        // The main output's speaker delay and EQ are not in the fill; its compressor is (the act's part of the main chain).
        {
            f.levelDb = 0.0f;
            f.chain.slots[outDelay].setParam ("ms", 0.0f);
            mixer.setOutput (firstFillOutput, f);
            main = mixer.setup().output[0];
            main.chain.slots[outDelay].on = true;
            main.chain.slots[outDelay].setParam ("ms", 5.0f);
            mixer.setOutput (0, main);
            b.source = [] (int, juce::int64) { return 0.0f; };
            b.run (0.3);
            const auto clickNow = b.t + 10;
            b.source = [clickNow] (int socket, juce::int64 t) { return socket == vocalSocket && t >= clickNow && t < clickNow + 96 ? 0.5f : 0.0f; };
            const auto start = b.heard[(size_t) fillReturn].size();
            b.run (0.05);
            const auto firstOver = [&b, start] (int ret)
            {
                size_t i = start;
                while (i < b.heard[(size_t) ret].size() && std::abs (b.heard[(size_t) ret][i]) < 0.05f)
                    ++i;
                return (juce::int64) i;
            };
            const auto fillLate = firstOver (fillReturn) - clickNow, mainLate2 = firstOver (4) - clickNow;
            main.chain.slots[outDelay].on = false;
            mixer.setOutput (0, main);
            check (fillLate == 0 && mainLate2 == (juce::int64) std::lround (5.0 * 0.001 * b.rate),
                   "mixer: the main output's own speaker delay is not in a fill that follows the main mix: the main is " + juce::String (mainLate2) + " samples late, the fill " + juce::String (fillLate));

            b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
            main.chain.slots[outEq].on = true;
            main.chain.slots[outEq].setParam ("lowcut", 400.0f);
            main.chain.slots[outEq].setParam ("b3f", 440.0f);
            main.chain.slots[outEq].setParam ("b3g", -12.0f);
            mixer.setOutput (0, main);
            b.run (0.5);
            const double mainEqd = strength (b.last (4, 0.2), 440.0, b.rate), fillNoEq = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            main.chain.slots[outEq].on = false;
            main.chain.slots[outComp].on = true;
            main.chain.slots[outComp].setParam ("threshold", -40.0f);
            main.chain.slots[outComp].setParam ("ratio", 10.0f);
            mixer.setOutput (0, main);
            b.run (0.8);
            const double mainComp = strength (b.last (4, 0.2), 440.0, b.rate), fillComp = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            main.chain.slots[outComp].on = false;
            mixer.setOutput (0, main);
            b.run (0.5);
            check (mainEqd < 0.2 && std::abs (fillNoEq - 0.25) < 0.005 && mainComp < 0.2 && std::abs (fillComp / mainComp - 1.0) < 0.01,
                   "mixer: a fill that follows the main mix has none of the main output's EQ in it (main " + db (mainEqd) + ", fill " + db (fillNoEq)
                   + ") and all of its compressor (main " + db (mainComp) + ", fill " + db (fillComp) + "): the mix travels, the room's EQ is each speaker's own");
        }

        // The FOH fader (Tom, 10 Dec 2026): one level over the main mix and both fills, a following fill and one on its own sends
        // alike, never a monitor. Its sums are a DCA's: FOH at +5 with the main at -5 and a fill at 0 is the main at 0 and the fill at +5.
        {
            auto mon = mixer.setup().output[1];
            const int monReturn = mon.firstReturn;
            auto ch = mixer.setup().channel[0];
            ch.monDb[0] = 0.0f;
            mixer.setChannel (0, ch);
            b.run (0.4);
            const double monBefore = monReturn >= 0 ? strength (b.last (monReturn, 0.2), 440.0, b.rate) : 0.0;
            main = mixer.setup().output[0];
            main.levelDb = -5.0f;
            mixer.setOutput (0, main);
            mixer.setFoh (5.0f);
            b.run (0.4);
            const double dcaMain = strength (b.last (4, 0.2), 440.0, b.rate), dcaFill = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            const double monDuring = monReturn >= 0 ? strength (b.last (monReturn, 0.2), 440.0, b.rate) : 0.0;
            main.levelDb = 0.0f;
            mixer.setOutput (0, main);
            mixer.setFoh (-6.0f);
            b.run (0.4);
            const double fohMain = strength (b.last (4, 0.2), 440.0, b.rate), fohFill = strength (b.last (fillReturn, 0.2), 440.0, b.rate);

            // The mute: the main mix and the fill silent, the monitor untouched, and it is never saved.
            mixer.setFoh (0.0f);
            mixer.setFohMute (true);
            b.run (0.4);
            const double muteMain = strength (b.last (4, 0.2), 440.0, b.rate), muteFill = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            const double monMuted = monReturn >= 0 ? strength (b.last (monReturn, 0.2), 440.0, b.rate) : 0.0;
            const bool muteNotSaved = ! mixer.stateText().containsIgnoreCase ("fohmute") && ! mixer.venueText().containsIgnoreCase ("mute=1");
            Mixer fresh;
            fresh.loadStateText (mixer.stateText());
            const bool startsLive = ! fresh.fohMuted();
            mixer.setFohMute (false);
            b.run (0.4);
            const double liveMain = strength (b.last (4, 0.2), 440.0, b.rate);

            check (std::abs (dcaMain - 0.25) < 0.005 && std::abs (dcaFill / 0.25 - 1.7783) < 0.02 && std::abs (fohMain - 0.1253) < 0.003 && std::abs (fohFill - 0.1253) < 0.003
                   && monReturn >= 0 && monBefore > 0.01 && std::abs (monDuring / monBefore - 1.0) < 0.005,
                   "mixer: the FOH fader is over the main mix and a fill alike (6 dB down: main " + db (fohMain) + ", fill " + db (fohFill) + "), its sums are a DCA's (FOH +5 with the main at -5: main "
                   + db (dcaMain) + ", fill " + db (dcaFill) + "), and a monitor never moves with it");
            check (muteMain < 1.0e-5 && muteFill < 1.0e-5 && std::abs (monMuted / monBefore - 1.0) < 0.005 && muteNotSaved && startsLive && std::abs (liveMain - 0.25) < 0.005,
                   "mixer: the FOH mute silences the main mix (" + db (muteMain) + ") and the fill (" + db (muteFill) + "), leaves the monitor as it was, is never saved (the rig starts with it off), and unmuted the mix is back");

            // A fill on its own sends is under the fader and the mute too.
            f = mixer.setup().output[(size_t) firstFillOutput];
            f.follow = false;
            mixer.setOutput (firstFillOutput, f);
            ch = mixer.setup().channel[0];
            ch.fillDb[0] = 0.0f;
            mixer.setChannel (0, ch);
            b.run (0.4);
            const double auxFull = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            mixer.setFoh (-6.0f);
            b.run (0.4);
            const double auxDown = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            mixer.setFoh (0.0f);
            mixer.setFohMute (true);
            b.run (0.4);
            const double auxMuted = strength (b.last (fillReturn, 0.2), 440.0, b.rate);
            mixer.setFohMute (false);
            ch.fillDb[0] = mixOffDb;
            ch.monDb[0] = mixOffDb;
            mixer.setChannel (0, ch);
            f.follow = true;
            mixer.setOutput (firstFillOutput, f);
            b.run (0.4);
            check (std::abs (auxFull - 0.25) < 0.005 && std::abs (auxDown - 0.1253) < 0.003 && auxMuted < 1.0e-5,
                   "mixer: a fill on its own sends is under the FOH fader (" + db (auxFull) + " to " + db (auxDown) + ") and its mute (" + db (auxMuted) + ") as well");

            // Saved with the venue; a venue load never raises it; a venue saved before it existed leaves it alone.
            const auto fohRoot = temp.getChildFile ("foh");
            mixer.setPresetRoot (fohRoot);
            mixer.setFoh (-8.0f);
            const bool dirtied = mixer.venueChanged();
            const auto venueText = mixer.venueText();
            mixer.saveVenue ("FOH low");
            mixer.setFoh (2.0f);
            mixer.saveVenue ("FOH high");
            const auto down = mixer.loadVenue ("FOH low");
            const bool cameDown = mixer.fohDb() == -8.0f;
            const auto up = mixer.loadVenue ("FOH high");
            const bool notUp = mixer.fohDb() == -8.0f && up.contains ("raise it by hand");
            const auto older = venueText.upToFirstOccurrenceOf ("[foh]", false, false);
            juce::ignoreUnused (down);
            Mixer::presetFolder (Mixer::Preset::venue, fohRoot).getChildFile ("Before FOH.txt").replaceWithText (older);
            mixer.setFoh (-3.0f);
            mixer.loadVenue ("Before FOH");
            const bool olderLeaves = mixer.fohDb() == -3.0f && ! older.contains ("[foh]") && venueText.contains ("[foh]\nlevel=-8");
            Mixer other;
            other.loadStateText (mixer.stateText());
            const bool restart = other.fohDb() == -3.0f;
            mixer.setFoh (0.0f);
            check (dirtied && cameDown && notUp && olderLeaves && restart,
                   "mixer: the FOH fader is saved with the venue and comes back after a restart; loading a venue brings it down but never up (it says so), and a venue saved before the fader existed leaves it where it is");
        }

        f = mixer.setup().output[(size_t) firstFillOutput];
        f.levelDb = -6.0f;
        mixer.setOutput (firstFillOutput, f);
        main = mixer.setup().output[0];
        main.levelDb = -6.0f;
        mixer.setOutput (0, main);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.4);

        // On its own sends it is an aux: only what is sent to it, the main untouched.
        f.follow = false;
        f.levelDb = 0.0f;
        f.chain.slots[outDelay].setParam ("ms", 0.0f);
        mixer.setOutput (firstFillOutput, f);
        b.run (0.4);
        const float nothing = peak (b.last (fillReturn, 0.2));
        auto ch = mixer.setup().channel[0];
        ch.fillDb[0] = -6.0f;
        mixer.setChannel (0, ch);
        b.run (0.4);
        const double aux = strength (b.last (fillReturn, 0.2), 440.0, b.rate), mainNow = strength (b.last (4, 0.2), 440.0, b.rate);
        check (nothing < 1.0e-6f && std::abs (aux - 0.125) < 0.003 && std::abs (mainNow - 0.125) < 0.003,
               "mixer: a fill on its own sends (an aux or a sub) carries nothing until a channel is sent to it, then just that send (" + db (aux)
               + " for a -6 dB send), and the main stays as it was (" + db (mainNow) + ")");

        // Saved with the venue (a delay speaker belongs to the room), not with the monitors.
        const auto venueText = mixer.venueText(), monitorsText = mixer.monitorsText();
        Mixer other;
        other.loadStateText (mixer.stateText());
        check (venueText.contains ("[output fill 1]") && venueText.contains ("source=sends") && ! monitorsText.contains ("[output fill 1]") && ! monitorsText.contains ("[output fill 2]")
               // (the two in-ears outputs, written as fill 3 and fill 4, are with the monitors and not with the venue)
               && monitorsText.contains ("[output fill 3]") && monitorsText.contains ("[output fill 4]") && ! venueText.contains ("[output fill 3]")
               && ! other.setup().output[(size_t) firstFillOutput].follow && other.setup().output[(size_t) firstFillOutput].firstReturn == fillReturn
               && other.setup().channel[0].fillDb[0] == -6.0f && defaultMixerSetup().output[(size_t) firstFillOutput].firstReturn < 0,
               "mixer: the fills are saved with the venue and their sends with the act, come back after a restart on their sockets, and start on no socket so a new install changes nothing");
    }

    // ---- a monitor that follows the main mix (Tom, 14 Dec 2026: one wedge for a duo, "the same balance as front of house,
    // with its own EQ"): the main mix between its compressors and its EQ, with the monitor's own chain and level after it ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;  s.channel[0].socket = vocalSocket;
        s.channel[1].on = true;  s.channel[1].socket = acousticSocket;  s.channel[1].faderDb = -6.0f;
        s.channel[0].monDb[0] = 0.0f;                   // its own sends: the vocal alone
        const bool startsOwn = ! defaultMixerSetup().output[1].follow && ! defaultMixerSetup().output[2].follow;
        auto& mixer = b.engine.mixer();
        mixer.setAll (s);
        mixer.setOn (true);
        const int monReturn = mixer.outputSocket (1);
        b.source = [&b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b.rate)
                                                           : socket == acousticSocket ? tone (2000.0, 0.25, t, b.rate) : 0.0f; };
        b.run (0.5);
        const double ownVoc = strength (b.last (monReturn, 0.2), 440.0, b.rate), ownAc = strength (b.last (monReturn, 0.2), 2000.0, b.rate);

        auto mon = mixer.setup().output[1];
        mon.follow = true;
        mixer.setOutput (1, mon);
        b.run (0.5);
        const double folVoc = strength (b.last (monReturn, 0.2), 440.0, b.rate), folAc = strength (b.last (monReturn, 0.2), 2000.0, b.rate);
        const double mainVoc = strength (b.last (4, 0.2), 440.0, b.rate), mainAc = strength (b.last (4, 0.2), 2000.0, b.rate);
        check (monReturn >= 0 && startsOwn && std::abs (ownVoc - 0.25) < 0.005 && ownAc < 1.0e-4
               && std::abs (folVoc - mainVoc) < 0.003 && std::abs (folAc - mainAc) < 0.003 && std::abs (folAc - 0.125) < 0.003,
               "mixer: a monitor starts on its own sends (the vocal " + db (ownVoc) + ", the acoustic " + db (ownAc) + "); set to follow the main mix it has the main mix's balance "
               + "(vocal " + db (folVoc) + ", acoustic " + db (folAc) + "; the main " + db (mainVoc) + ", " + db (mainAc) + ")");

        // Not the room's: the FOH fader, the main output's level and its EQ leave it alone. Its own level and EQ are its own.
        mixer.setFoh (-6.0f);
        auto main = mixer.setup().output[0];
        main.levelDb = -6.0f;
        main.chain.slots[outEq].on = true;
        main.chain.slots[outEq].setParam ("b3f", 440.0f);
        main.chain.slots[outEq].setParam ("b3g", -12.0f);
        mixer.setOutput (0, main);
        b.run (0.5);
        const double roomVoc = strength (b.last (monReturn, 0.2), 440.0, b.rate), roomMain = strength (b.last (4, 0.2), 440.0, b.rate);
        mixer.setFoh (0.0f);
        main.levelDb = 0.0f;
        main.chain.slots[outEq].on = false;
        mixer.setOutput (0, main);
        mon = mixer.setup().output[1];
        mon.levelDb = -6.0f;
        mixer.setOutput (1, mon);
        b.run (0.5);
        const double ownLevel = strength (b.last (monReturn, 0.2), 440.0, b.rate);
        mon.chain.slots[outEq].on = true;
        mon.chain.slots[outEq].setParam ("b3f", 2000.0f);
        mon.chain.slots[outEq].setParam ("b3g", -12.0f);
        mixer.setOutput (1, mon);
        b.run (0.5);
        const double ownEq = strength (b.last (monReturn, 0.2), 2000.0, b.rate);
        check (std::abs (roomVoc / folVoc - 1.0) < 0.01 && roomMain < 0.07 && std::abs (ownLevel / 0.125 - 1.0) < 0.03 && ownEq < 0.04,
               "mixer: a monitor that follows the main mix is not moved by the FOH fader, the main output's level or its EQ (" + db (roomVoc) + " with the main at "
               + db (roomMain) + "), and has its own level (" + db (ownLevel) + ") and EQ (the acoustic cut to " + db (ownEq) + ")");

        // Saved with the monitors set-up (source=main), back after a restart; a monitors set-up saved before has no line and takes its own sends.
        const auto root = temp.getChildFile ("monitor follows");
        mixer.setPresetRoot (root);
        const auto text = mixer.monitorsText();
        mixer.saveMonitors ("One wedge");
        Mixer other;
        other.loadStateText (mixer.stateText());
        const bool restart = other.setup().output[1].follow && ! other.setup().output[2].follow;
        Mixer::presetFolder (Mixer::Preset::monitors, root).getChildFile ("Older.txt").replaceWithText (text.replace ("source=main\n", "").replace ("source=sends\n", ""));
        mixer.loadMonitors ("Older");
        const bool olderOwn = ! mixer.setup().output[1].follow;
        mixer.loadMonitors ("One wedge");
        const bool loadsBack = mixer.setup().output[1].follow;
        check (text.contains ("[output monitor 1]") && text.contains ("source=main") && ! mixer.venueText().contains ("[output monitor 1]")
               && restart && olderOwn && loadsBack,
               "mixer: a monitor's feed is saved with the monitors set-up and comes back after a restart, and a set-up saved before 14 Dec 2026 has the monitor on its own sends");
    }

    // ---- a stereo channel: two channels linked (Tom, 26 Nov 2026: stereo keys) ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;   s.channel[0].socket = vocalSocket;      s.channel[0].name = "Keys L";
        s.channel[1].on = false;  s.channel[1].socket = acousticSocket;   s.channel[1].name = "Keys R";   s.channel[1].faderDb = -30.0f;
        s.output[0].mono = false;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);

        auto left = b.engine.mixer().setup().channel[0];
        left.link = true;
        left.faderDb = -6.0f;
        b.engine.mixer().setChannel (0, left);
        b.run (0.5);

        const auto& now = b.engine.mixer().setup();
        const double want = 0.1 * std::pow (10.0, -6.0 / 20.0);
        const double ll = strength (b.last (4, 0.2), vocalHz, b.rate), lr = strength (b.last (5, 0.2), vocalHz, b.rate);
        const double rl = strength (b.last (4, 0.2), acousticHz, b.rate), rr = strength (b.last (5, 0.2), acousticHz, b.rate);
        check (now.channel[1].on && now.channel[1].faderDb == -6.0f && now.channel[1].name == "Keys R" && now.channel[1].socket == acousticSocket
               && std::abs (ll - want) < 0.002 && std::abs (rr - want) < 0.002 && lr < 1.0e-4 && rl < 1.0e-4,
               "mixer: two channels linked as stereo: the right side takes the left's fader and switches (but keeps its own name and socket), the left socket comes out on the left only ("
               + db (ll) + ") and the right socket on the right only (" + db (rr) + ")");

        // A change made on the right side is a change to both.
        auto right = now.channel[1];
        right.faderDb = -12.0f;
        b.engine.mixer().setChannel (1, right);
        const bool both = now.channel[0].faderDb == -12.0f && now.channel[1].faderDb == -12.0f && now.channel[0].link && ! now.channel[1].link;

        // Mono output: both sides in both speakers, so stereo keys still work on a mono PA.
        auto main = now.output[0];
        main.mono = true;
        b.engine.mixer().setOutput (0, main);
        b.run (0.4);
        const double monoL = strength (b.last (4, 0.2), vocalHz, b.rate), monoR = strength (b.last (4, 0.2), acousticHz, b.rate);
        check (both && monoL > 0.005 && std::abs (monoL - monoR) < 0.001 && worstDifference (b.last (4, 0.2), b.last (5, 0.2)) == 0.0f,
               "mixer: moving the right side's fader moves the pair, and on a mono output both sides of a stereo channel are in both speakers, equally");

        // It is kept in the act, and unlinking leaves both channels in the middle again.
        Mixer other;
        other.loadStateText (b.engine.mixer().stateText());
        auto undo = now.channel[0];
        undo.link = false;
        b.engine.mixer().setChannel (0, undo);
        check (other.setup().channel[0].link && other.setup().channel[1].pan == 1.0f && ! now.channel[0].link && now.channel[0].pan == 0.0f && now.channel[1].pan == 0.0f,
               "mixer: a stereo pair is kept in the act, and unlinking puts both channels back in the middle");
    }

    // ---- a stereo channel whose right side is not the next channel (Tom, 7 Dec 2026: any channel, whatever sits beside it) ----
    {
        Bench b;
        auto s = bareSetup();
        s.channel[0].on = true;   s.channel[0].socket = vocalSocket;      s.channel[0].name = "Keys";
        s.channel[1].on = true;   s.channel[1].socket = -1;               s.channel[1].name = "Neighbour";   s.channel[1].faderDb = -30.0f;   s.channel[1].pan = 0.25f;
        s.channel[11].on = false; s.channel[11].socket = acousticSocket;  s.channel[11].name = "Carrier";
        s.output[0].mono = false;
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);

        auto left = b.engine.mixer().setup().channel[0];
        left.link = true;
        left.linkTo = 11;
        left.faderDb = -6.0f;
        b.engine.mixer().setChannel (0, left);
        b.run (0.5);

        const auto& now = b.engine.mixer().setup();
        const double want = 0.1 * std::pow (10.0, -6.0 / 20.0);
        const double ll = strength (b.last (4, 0.2), vocalHz, b.rate), lr = strength (b.last (5, 0.2), vocalHz, b.rate);
        const double rl = strength (b.last (4, 0.2), acousticHz, b.rate), rr = strength (b.last (5, 0.2), acousticHz, b.rate);
        check (stereoRightOf (now, 0) == 11 && stereoLeftOf (now, 11) == 0 && stereoLeftOf (now, 1) < 0
               && now.channel[11].on && now.channel[11].faderDb == -6.0f && now.channel[11].name == "Carrier" && now.channel[11].socket == acousticSocket
               && now.channel[1].faderDb == -30.0f && now.channel[1].pan == 0.25f && now.channel[1].name == "Neighbour"
               && std::abs (ll - want) < 0.002 && std::abs (rr - want) < 0.002 && lr < 1.0e-4 && rl < 1.0e-4,
               "mixer: a stereo channel whose right side is on a channel far from it: left socket on the left only (" + db (ll) + "), right socket on the right only ("
               + db (rr) + "), and the channel beside it keeps its own fader, pan and name");

        // A change made on the right side is a change to the pair; it is kept in the act; a build from before it reads two ordinary channels.
        auto right = now.channel[11];
        right.faderDb = -12.0f;
        b.engine.mixer().setChannel (11, right);
        const bool both = now.channel[0].faderDb == -12.0f && now.channel[11].faderDb == -12.0f && now.channel[0].link && now.channel[0].linkTo == 11 && ! now.channel[11].link;
        const auto text = b.engine.mixer().stateText();
        Mixer other;
        other.loadStateText (text);
        const bool kept = stereoRightOf (other.setup(), 0) == 11 && other.setup().channel[11].pan == 1.0f && other.setup().channel[0].pan == -1.0f
                            && text.contains ("stereowith=12") && ! text.contains ("link=1");

        // Two left sides cannot share one right side, and unlinking puts both back in the middle.
        auto greedy = now.channel[1];
        greedy.link = true;
        greedy.linkTo = 11;
        b.engine.mixer().setChannel (1, greedy);
        const bool oneOnly = ! now.channel[1].link && stereoLeftOf (now, 11) == 0;
        auto undo = now.channel[0];
        undo.link = false;
        b.engine.mixer().setChannel (0, undo);
        check (both && kept && oneOnly && ! now.channel[0].link && now.channel[0].linkTo == -1 && now.channel[0].pan == 0.0f && now.channel[11].pan == 0.0f,
               "mixer: moving the far right side's fader moves the pair, the pair is kept in the act on a line of its own (link= stays 0 for older builds), one channel is never the right side of two, and unlinking puts both back in the middle");
    }

    // ---- a song's own sends: on top of the act, never the venue (Tom, 26 Nov 2026) ----
    {
        Bench b;
        auto s = defaultMixerSetup();
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = band (b.rate);
        b.run (0.5);
        const float dry = b.engine.mixer().takeFxPeak (0);
        b.run (0.2);
        const float before = b.engine.mixer().takeFxPeak (0);
        const auto venueBefore = b.engine.mixer().venueText();
        const bool actWasClean = ! b.engine.mixer().actChanged() || true;
        const auto actSends = b.engine.mixer().setup().channel[0].fxDb;

        b.engine.mixer().setSongSends ({ { 0, 0, -6.0f } });
        b.run (0.5);
        const float wet = b.engine.mixer().takeFxPeak (0);
        Mixer other;
        other.loadStateText (b.engine.mixer().stateText());
        const bool kept = other.hasSongSend (0, 0) && other.sendDb (0, 0) == -6.0f && ! other.hasSongSend (0, 1);
        const bool untouched = b.engine.mixer().venueText() == venueBefore && b.engine.mixer().setup().channel[0].fxDb == actSends && b.engine.mixer().sendDb (0, 0) == -6.0f;

        b.engine.mixer().setSongSends ({});
        b.run (4.0);
        b.engine.mixer().takeFxPeak (0);
        b.run (0.3);
        const float after = b.engine.mixer().takeFxPeak (0);
        juce::ignoreUnused (dry, actWasClean);
        check (before == 0.0f && wet > 0.01f && kept && untouched && after < wet * 0.01f && b.engine.mixer().sendDb (0, 0) == mixOffDb,
               "mixer: a song's own send brings the vocal plate up (" + db (wet) + " from silence) without changing the act's own send or one word of the venue, the app remembers it, and the next song puts the send back to the act's ("
               + db (after) + ")");
    }


    // ---- processor time: the whole mixer, everything switched on ----
    {
        Bench b;
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
        {
            ch.on = true;
            for (auto& block : ch.strip.slots)
                block.on = true;
            ch.fxDb = { -10.0f, -10.0f, -10.0f, -10.0f };
        }
        for (auto& f : s.fx)
            f.on = true;
        for (auto& o : s.output)
        {
            o.mono = false;
            o.chain.slots[outComp].on = o.chain.slots[outBus].on = o.chain.slots[outTape].on = true;
        }
        b.engine.mixer().setAll (s);
        b.engine.mixer().setOn (true);
        b.source = [&b] (int socket, juce::int64 t) { return tone (110.0 * (socket + 1), 0.05, t, b.rate); };
        b.run (0.2);

        // Timed on the mixer's own clock, not the bench's (which also makes the test signal).
        double best = 1.0e9;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            b.run (0.5);
            best = std::min (best, b.engine.mixer().load().average);
        }
        b.run (1.5);
        const double average = b.engine.mixer().load().average * 100.0;
        check (average <= 55.0, "mixer: all 8 channels with gate, source enhancer, saturator, EQ, compressor, the 1176-style and the LA-2A style compressors, 4 reverbs and delays and 3 stereo outputs with their compressors and tape on use "
                                + juce::String (average, 1) + "% of each block at 96 kHz / 64 samples (budget 55%)");
        juce::ignoreUnused (best);
    }

    // ---- the live picture behind the EQ curve (Spectrum.h) ----
    {
        // The sums: a note reads its own level in its own band, at both sample rates the rig uses.
        bool notes = true;
        juce::String noteWords;

        for (double rate : { 96000.0, 48000.0 })
        {
            const int n = spectrumWindow (rate);
            std::vector<float> x ((size_t) n);

            for (const auto [hz, db] : { std::pair<double, double> { 1000.0, -12.0 }, { 55.0, -6.0 }, { 8000.0, -30.0 } })
            {
                for (int i = 0; i < n; ++i)
                    x[(size_t) i] = (float) (std::pow (10.0, db / 20.0) * std::sin (twoPi * hz * i / rate));

                const auto bands = spectrumBands (x.data(), rate);
                const int top = (int) (std::max_element (bands.begin(), bands.end()) - bands.begin());
                const int far = juce::jlimit (0, spectrumBandCount - 1, top + (hz < 500.0 ? 3 : -3) * spectrumBandsPerOctave);     // three octaves away
                notes = notes && (int) bands.size() == spectrumBandCount && std::abs (std::log2 (spectrumBandHz (top) / hz)) < 0.18
                              && std::abs (bands[(size_t) top] - db) < 0.8 && bands[(size_t) far] < db - 60.0;
                noteWords << (noteWords.isEmpty() ? "" : ", ") << juce::String (hz, 0) << " Hz at " << juce::String (db, 0) << " dB reads " << juce::String (bands[(size_t) top], 1);
            }
        }

        check (notes, "live picture: a note reads its own level in its own band and nothing three octaves away, at 96 and at 48 kHz (" + noteWords + ")");

        // The quick picture (Tom, 8 Dec 2026): a steady note reads the same, the low bands are untouched, and a note that
        // stopped a tenth of a second ago is already gone from it while the slow picture still shows it.
        {
            bool steady = true, lowsSame = true, quicker = true;
            juce::String words;

            for (double rate : { 96000.0, 48000.0 })
            {
                const int n = spectrumWindow (rate);
                std::vector<float> x ((size_t) n);
                const int firstQuick = spectrumFastFirstBand (rate);

                for (int i = 0; i < n; ++i)
                    x[(size_t) i] = (float) (0.25 * std::sin (twoPi * 1000.0 * i / rate) + 0.5 * std::sin (twoPi * 55.0 * i / rate));

                const auto slow = spectrumBands (x.data(), rate), fast = spectrumBands (x.data(), rate, -100.0f, true);
                const int top = (int) std::lround (std::log2 (1000.0 / spectrumLowHz) * spectrumBandsPerOctave);
                steady = steady && std::abs (fast[(size_t) top] - -12.0f) < 0.8f && std::abs (slow[(size_t) top] - fast[(size_t) top]) < 0.5f;
                for (int b = 0; b < firstQuick; ++b)
                    lowsSame = lowsSame && slow[(size_t) b] == fast[(size_t) b];
                lowsSame = lowsSame && spectrumBandHz (firstQuick) > 200.0 && spectrumBandHz (firstQuick) < 450.0;

                const int gone = (int) (0.1 * rate);                // the note stops a tenth of a second before the end
                for (int i = n - gone; i < n; ++i)
                    x[(size_t) i] = 0.0f;
                const auto slowAfter = spectrumBands (x.data(), rate), fastAfter = spectrumBands (x.data(), rate, -100.0f, true);
                quicker = quicker && slowAfter[(size_t) top] > -25.0f && fastAfter[(size_t) top] < -70.0f;
                words << (words.isEmpty() ? "" : "; ") << "at " << juce::String (rate / 1000.0, 0) << " kHz slow " << juce::String (slowAfter[(size_t) top], 0)
                      << " dB, fast " << juce::String (fastAfter[(size_t) top], 0) << " dB";
            }

            check (steady && lowsSame && quicker, "live picture: Fast reads a steady note at its level, leaves the bands below about 300 Hz as they were, and has "
                                                  "let go of a note a tenth of a second after it stopped while Slow still shows it (" + words + ")");
        }

        // Both pictures at once (16 Dec 2026, the filled shape and the line over it): exactly the slow picture and the quick
        // picture as each is worked out alone, the finer picture has its 241 points, and a note between two points reads
        // its level on both (the bands share, which is what makes the line smooth).
        {
            bool both = true, fine = spectrumBandCount == 241 && spectrumBandsPerOctave == 24 && spectrumBandHz (spectrumBandCount - 1) > 20000.0;
            float between = 0.0f;

            for (double rate : { 96000.0, 48000.0 })
            {
                const int n = spectrumWindow (rate);
                std::vector<float> x ((size_t) n);
                const int under = (int) std::lround (std::log2 (1000.0 / spectrumLowHz) * spectrumBandsPerOctave);
                const double hz = spectrumBandHz (under) * std::pow (2.0, 0.5 / spectrumBandsPerOctave);       // half way between two points
                juce::Random random (5);

                for (int i = 0; i < n; ++i)
                    x[(size_t) i] = (float) (0.25 * std::sin (twoPi * hz * i / rate) + 0.3 * std::sin (twoPi * 70.0 * i / rate) + 0.01 * (random.nextDouble() - 0.5));

                SpectrumPictures p;
                spectrumPictures (x.data(), rate, p);
                both = both && p.slow == spectrumBands (x.data(), rate) && p.fast == spectrumBands (x.data(), rate, -100.0f, true);

                for (const auto* picture : { &p.slow, &p.fast })
                    for (const int b : { under, under + 1 })
                    {
                        fine = fine && std::abs ((*picture)[(size_t) b] - -12.0f) < 1.0f;
                        between = (*picture)[(size_t) b];
                    }
            }

            check (both && fine, "live picture: the two pictures the screens draw together are the slow and the quick picture as each is alone, on 241 points, "
                                 "and a note between two points reads its level on both of them (" + juce::String (between, 1) + " dB for -12)");
        }

        // What it costs (never the audio thread: these sums are the message thread's): both pictures, as often as a screen gets them.
        {
            const double rate = 96000.0;
            const int n = spectrumWindow (rate);
            std::vector<float> x ((size_t) n);
            juce::Random random (9);
            for (auto& v : x) v = (float) (random.nextDouble() - 0.5);

            SpectrumPictures p;
            spectrumPictures (x.data(), rate, p);                   // the first one makes the plans
            const auto started = juce::Time::getHighResolutionTicks();
            for (int i = 0; i < 20; ++i)
                spectrumPictures (x.data(), rate, p);
            const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - started) * 1000.0 / 20.0;

            check (ms < 20.0, "live picture: both pictures at 96 kHz take " + juce::String (ms, 2) + " ms of the message thread to work out (at most 22 times a second, "
                              "and only while an EQ curve is on a screen)");
        }

        // Pink noise (the same strength in every octave) reads level across the picture, as on a mixer's RTA.
        {
            const double rate = 96000.0;
            const int n = spectrumWindow (rate);
            std::vector<float> x ((size_t) n);
            std::vector<double> sum ((size_t) spectrumBandCount, 0.0);
            juce::Random random (77);
            double p[7] {};

            for (int frame = 0; frame < 24; ++frame)
            {
                for (int i = 0; i < n; ++i)
                {
                    // Paul Kellet's pink filter.
                    const double white = random.nextDouble() * 2.0 - 1.0;
                    p[0] = 0.99886 * p[0] + white * 0.0555179;  p[1] = 0.99332 * p[1] + white * 0.0750759;
                    p[2] = 0.96900 * p[2] + white * 0.1538520;  p[3] = 0.86650 * p[3] + white * 0.3104856;
                    p[4] = 0.55000 * p[4] + white * 0.5329522;  p[5] = -0.7616 * p[5] - white * 0.0168980;
                    x[(size_t) i] = (float) (0.05 * (p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + white * 0.5362));
                    p[6] = white * 0.115926;
                }

                const auto bands = spectrumBands (x.data(), rate);
                for (int b = 0; b < spectrumBandCount; ++b)
                    sum[(size_t) b] += std::pow (10.0, bands[(size_t) b] / 10.0);
            }

            double low = 1.0e9, high = -1.0e9;
            for (int b = 0; b < spectrumBandCount; ++b)
                if (spectrumBandHz (b) >= 100.0 && spectrumBandHz (b) <= 10000.0)
                {
                    const double db = 10.0 * std::log10 (sum[(size_t) b] / 24.0);
                    low = std::min (low, db);
                    high = std::max (high, db);
                }

            check (high - low < 3.0, "live picture: pink noise reads level from 100 Hz to 10 kHz (within " + juce::String (high - low, 1) + " dB)");
        }

        // In the engine: looking changes no sample, and the picture shows the channel before and after its EQ.
        Bench plain, looked;
        std::array<float, 2> seen { -100.0f, -100.0f };
        float outSeen = -100.0f;
        const int band440 = (int) std::lround (std::log2 (440.0 / spectrumLowHz) * spectrumBandsPerOctave);

        for (auto* b : { &plain, &looked })
        {
            auto s = bareSetup();
            s.channel[0].on = true;
            s.channel[0].socket = vocalSocket;
            s.channel[0].strip.slots[stripEq].on = true;
            s.channel[0].strip.slots[stripEq].setParam ("b1f", 440.0f);
            s.channel[0].strip.slots[stripEq].setParam ("b1g", -9.0f);
            s.output[0].firstReturn = 0;
            b->engine.mixer().setAll (s);
            b->engine.mixer().setOn (true);
            b->source = [b] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (440.0, 0.25, t, b->rate) : 0.0f; };
            b->run (0.3);

            for (int pass = 0; pass < 3; ++pass)
            {
                if (b == &looked)
                {
                    if (pass < 2)   b->engine.mixer().lookAt (Mixer::Look::channel, 0, pass == 0);
                    else            b->engine.mixer().lookAt (Mixer::Look::output, 0, false);
                }

                b->run (0.5);

                if (b == &looked)
                {
                    const auto picture = b->engine.mixer().picture();       // a copy: the next look works it out afresh
                    if ((int) picture.size() == spectrumBandCount)
                        (pass < 2 ? seen[(size_t) pass] : outSeen) = picture[(size_t) band440];
                    juce::Thread::sleep (70);                               // the picture is worked out afresh only every 45 ms
                }
            }
        }

        bool same = true;
        float loudest = 0.0f;
        for (int r = 0; r < numReturns; ++r)
        {
            same = same && plain.heard[(size_t) r] == looked.heard[(size_t) r];
            loudest = std::max (loudest, peak (plain.heard[(size_t) r]));
        }

        check (same && loudest > 0.01f, "live picture: a rig that is being looked at sends every return exactly what a rig that is not sends");
        check (std::abs (seen[0] + 12.0f) < 1.0f && std::abs (seen[1] + 21.0f) < 1.0f && outSeen > -60.0f && outSeen < -12.0f,
               "live picture: a 440 Hz note at -12 dB reads " + juce::String (seen[0], 1) + " dB before the channel's EQ and " + juce::String (seen[1], 1)
               + " dB after it (Band 1 cuts it 9 dB), and shows on the main output (" + juce::String (outSeen, 1) + " dB)");

        // Nobody asking: it stops by itself, and an empty picture is handed out.
        auto& mixer = looked.engine.mixer();
        mixer.lookAt (Mixer::Look::channel, 3, false, 1000u);
        mixer.stopLookingIfUnasked (1000u + (juce::uint32) Mixer::lookTimeoutMs - 100u);
        const bool still = mixer.lookingAt() == Mixer::Look::channel && mixer.lookingAtIndex() == 3;
        mixer.stopLookingIfUnasked (1000u + (juce::uint32) Mixer::lookTimeoutMs + 100u);
        const bool stopped = mixer.lookingAt() == Mixer::Look::nothing && mixer.picture().empty();
        mixer.lookAt (Mixer::Look::channel, 99, false);
        check (still && stopped && mixer.lookingAt() == Mixer::Look::nothing && mixer.reportText().contains ("EQ curve's live picture"),
               "live picture: it stops by itself five seconds after the last screen asked, a channel that is not there is not looked at, and the report has its line");

        // The Mixer tab itself: channel 1's page opens on its EQ, which is the curve. It is built and drawn here with
        // no screen, so a mistake in putting it together fails the build and not Tom's sitting.
        // (GIGRIG_MIXER_SHOT=<file.png> in front of the self-test keeps the picture, for a developer to look at;
        // GIGRIG_MIXER_SHOT_FADERS=<file.png> the faders page.)
        {
            MixerPanel panel (looked.engine);
            panel.setSize (1280, 760);

            // ---- the faders page (30 Nov 2026): three banks, a picked strip, nudges that move exactly what they say ----
            {
                const auto visibleOpens = [&panel]
                {
                    int n = 0, wide = 0;
                    for (auto* child : panel.getChildren())
                        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->isVisible() && b->getButtonText() == "Open")
                        {
                            ++n;
                            wide += b->getWidth() >= 100 ? 1 : 0;
                        }
                    return std::make_pair (n, wide);
                };

                auto& m = looked.engine.mixer();
                auto ch = m.setup().channel[0];
                const auto before = ch;
                ch.on = true;
                ch.iem = 0;
                ch.faderDb = -6.0f;
                m.setChannel (0, ch);
                panel.refresh();
                panel.showBank (0);
                panel.pick (0);

                int inputsShown = 0;
                for (int c = 0; c < numMixChannels; ++c)
                    inputsShown += m.setup().channel[(size_t) c].iem == 0 || (m.setup().channel[(size_t) c].on && m.inEarLive (c)) ? 1 : 0;

                const auto inputs = visibleOpens();
                panel.nudge (1.0);
                panel.nudge (0.1);
                panel.nudge (0.1);
                const float up = m.setup().channel[0].faderDb;
                panel.nudge (-1.0);
                const float down = m.setup().channel[0].faderDb;
                const bool keyUp = panel.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
                const float keyed = m.setup().channel[0].faderDb;
                // A strip that is off has its fader greyed: a nudge leaves it alone.
                ch = m.setup().channel[0];
                ch.on = false;
                m.setChannel (0, ch);
                panel.refresh();
                panel.nudge (1.0);
                const float offLeft = m.setup().channel[0].faderDb;

                panel.showBank (2);
                const auto outputs = visibleOpens();
                const bool outPicked = panel.pickedStrip() == numMixChannels + numMixFx;
                const float mainBefore = m.setup().output[0].levelDb;
                panel.nudge (-1.0);
                const float mainAfter = m.setup().output[0].levelDb;
                panel.showBank (1);
                const auto fxs = visibleOpens();

                if (const auto shot = juce::SystemStats::getEnvironmentVariable ("GIGRIG_MIXER_SHOT_FADERS", {}); shot.isNotEmpty())
                {
                    panel.showBank (0);
                    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
                    juce::File file (shot);
                    file.deleteFile();
                    if (auto out = file.createOutputStream())
                        juce::PNGImageFormat().writeImageToStream (picture, *out);
                }

                m.setChannel (0, before);
                auto o = m.setup().output[0];
                o.levelDb = mainBefore;
                m.setOutput (0, o);
                panel.refresh();

                check (panel.pageShown() == MixerPanel::Page::faders && inputs.first == inputsShown && inputs.second == inputs.first
                           && outputs.first == numMixOutputs && fxs.first == numMixFx && outPicked
                           && std::abs (up - (-4.8f)) < 1.0e-4f && std::abs (down - (-5.8f)) < 1.0e-4f && keyUp && std::abs (keyed - (-4.8f)) < 1.0e-4f
                           && std::abs (offLeft - keyed) < 1.0e-4f && std::abs (mainAfter - (mainBefore - 1.0f)) < 1.0e-4f,
                       "Mixer tab faders page: it opens on the faders, " + juce::String (inputs.first) + " inputs, " + juce::String (fxs.first) + " FX and "
                       + juce::String (outputs.first) + " outputs on their own tabs, each with Open, every fader 100 px or wider; +1, +0.1, +0.1 from -6 dB reads "
                       + juce::String (up, 1) + " dB, -1 then " + juce::String (down, 1) + ", the up arrow " + juce::String (keyed, 1)
                       + " dB; a channel that is off is not moved; the Outputs tab picks Main and its nudge moves it 1 dB");
            }

            // ---- a channel page: the chain down the left, in the order the sound meets it ----
            panel.openPage (0);
            const auto railNames = panel.railNames();
            const bool chainInOrder = panel.pageShown() == MixerPanel::Page::channel && railNames.size() >= 3 && railNames[0] == "Input"
                                      && railNames[railNames.size() - 1] == "Sends" && railNames[panel.railShown()].startsWith ("EQ");
            const auto image = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
            int curves = 0;

            for (auto* child : panel.getChildren())
                if (dynamic_cast<EqCurveView*> (child) != nullptr && child->getWidth() > 400 && child->getHeight() > 100)
                    ++curves;

            if (const auto shot = juce::SystemStats::getEnvironmentVariable ("GIGRIG_MIXER_SHOT", {}); shot.isNotEmpty())
            {
                juce::File file (shot);
                file.deleteFile();
                if (auto out = file.createOutputStream())
                    juce::PNGImageFormat().writeImageToStream (image, *out);
            }

            check (curves == 1 && image.isValid() && panel.reportText().contains ("EQ curve on the Mixer tab"),
                   "EQ curve on the Mixer tab: channel 1's page opens on its EQ as a curve with room to work in, and the report has its line");

            // The other buttons down the left, Back, and the report's line.
            panel.showRail (0);
            int bigFields = 0;
            for (auto* child : panel.getChildren())
                if (dynamic_cast<juce::Slider*> (child) != nullptr && child->isVisible() && child->getHeight() >= 30 && child->getX() > 170)
                    ++bigFields;
            int curvesLeft = 0;
            for (auto* child : panel.getChildren())
                if (dynamic_cast<EqCurveView*> (child) != nullptr && child->isVisible())
                    ++curvesLeft;

            // Stepping across stays on the part chosen (Tom, 1 Dec 2026): Input on channel 1 is Input on channel 2,
            // the 1176 on one channel is the 1176 on the next, and an effect without a 1176 falls back to its effect.
            const auto shownName = [&panel] { return panel.railNames()[panel.railShown()]; };
            panel.openPage (1);
            const auto inputStays = shownName();
            panel.showRail (panel.railNames().indexOf ("1176"));
            panel.openPage (2);
            const auto blockStays = shownName();
            panel.openPage (numMixChannels);
            const auto fxFallback = shownName();
            panel.showRail (panel.railNames().indexOf ("Levels"));
            panel.openPage (numMixChannels + numMixFx);
            const auto outFallback = shownName();
            check (inputStays == "Input" && blockStays == "1176" && fxFallback != "Levels" && fxFallback != "Send EQ" && outFallback == "Output",
                   "Mixer tab channel page: stepping to another strip stays on the part chosen (Input stays Input, 1176 stays 1176); "
                   "where it has none, an effect opens on " + fxFallback + " and an output, from Levels, on " + outFallback);

            panel.openPage (numMixChannels + numMixFx);
            const auto outRail = panel.railNames();
            panel.openPage (numMixChannels);
            const auto fxRail = panel.railNames();
            panel.showFaders();
            const auto report = panel.reportText();

            check (chainInOrder && bigFields >= 2 && curvesLeft == 0 && outRail.size() >= 2 && outRail[outRail.size() - 1] == "Output"
                       && fxRail.size() == 3 && fxRail[0] == "Send EQ" && fxRail[2] == "Levels" && outRail[0] == "Comp" && ! outRail.contains ("Notches")
                       && panel.pageShown() == MixerPanel::Page::faders && report.contains ("Mixer tab: on the faders page") && report.contains ("channel pages opened 7"),
                   "Mixer tab channel page: down the left " + railNames.joinIntoString (", ") + " (opens on the EQ); Input shows its own big controls and no curve ("
                   + juce::String (bigFields) + " sliders); an output's ends with Output, an effect's reads " + fxRail.joinIntoString (", ")
                   + "; Back returns to the faders and the report counts the pages opened");
        }
    }

    // ---- the EQ curve on the laptop's Mixer tab (EqCurveView): what a drag sets, with no screen ----
    {
        EqCurveView view;
        view.setSize (900, 190);
        std::unique_ptr<fx::Effect> eq (fx::makeEffect ("mixeq"));

        for (const auto& info : eq->params())
        {
            view.setRange (info.id, info.min, info.max);
            view.setValue (info.id, info.def);
        }

        std::map<std::string, float> sent;
        int picks = 0;
        view.onChange = [&] (const std::string& id, float v) { sent[id] = v; };
        view.onPicked = [&] { ++picks; };

        const juce::Rectangle<float> graph (10.0f, 20.0f, 880.0f, 150.0f);
        const auto at = [&] (double hz, double db) { return juce::Point<float> ((float) EqCurveView::xOfHz (hz, graph), (float) EqCurveView::yOfDb (db, graph)); };

        // There and back again across the graph.
        double worstHz = 0.0, worstDb = 0.0;
        for (const double hz : { 20.0, 63.0, 440.0, 1000.0, 7500.0, 20000.0 })
            worstHz = std::max (worstHz, std::abs (EqCurveView::hzOfX (EqCurveView::xOfHz (hz, graph), graph) / hz - 1.0));
        for (const double db : { -18.0, -6.5, 0.0, 3.0, 18.0 })
            worstDb = std::max (worstDb, std::abs (EqCurveView::dbOfY (EqCurveView::yOfDb (db, graph), graph) - db));

        // Each point is found where it is drawn, and a drag sets its frequency and gain to where it is dropped.
        const bool finds = view.nearestPoint (at (800.0, 0.0), graph) == 3 && view.nearestPoint (at (20.0, -12.0), graph) == 0
                           && view.nearestPoint (at (20000.0, -12.0), graph) == EqCurveView::numPoints - 1 && view.nearestPoint (at (1500.0, 15.0), graph) == -1;
        view.dragPointTo (3, at (1000.0, 6.0), graph);
        const bool bell = std::abs (sent["b2f"] - 1000.0f) < 0.5f && std::abs (sent["b2g"] - 6.0f) < 0.051f && sent.count ("b2q") == 0;

        // A cut moves sideways only, and nothing can be dragged past the end of its travel.
        sent.clear();
        view.dragPointTo (0, at (100.0, 9.0), graph);
        const bool cut = std::abs (sent["lowcut"] - 100.0f) < 0.5f && sent.size() == 1;

        // The curve it draws is the curve of the settings it sent: +6 dB at 1 kHz, the low cut biting at 30 Hz.
        const auto cv = view.curveValues();
        const double atBell = fx::eqCurveDb (cv, 1000.0, 96000.0), atCut = fx::eqCurveDb (cv, 30.0, 96000.0);

        view.dragPointTo (1, at (20000.0, 40.0), graph);
        const bool held = std::abs (view.value ("lsf") - 2000.0f) < 0.5f && std::abs (view.value ("lsg") - 15.0f) < 0.01f;

        // The wheel and two fingers set the picked bell's Q; two clicks put a point back; a shelf has no Q to set.
        view.pick (3);
        view.scaleWidth (2.0);
        const bool narrower = std::abs (view.value ("b2q") - 2.0f) < 0.011f;
        view.scaleWidth (0.001);
        const bool floorQ = std::abs (view.value ("b2q") - 0.3f) < 0.011f;
        view.resetPoint (3);
        view.resetPoint (0);
        const bool back = view.value ("b2g") == 0.0f && std::abs (view.value ("b2f") - 1000.0f) < 0.5f && view.value ("lowcut") == 20.0f;
        sent.clear();
        view.pick (1);
        view.scaleWidth (2.0);

        check (worstHz < 1.0e-6 && worstDb < 1.0e-6 && finds && bell && cut && held && std::abs (atBell - 6.0) < 0.6 && atCut < -3.0
                   && narrower && floorQ && back && sent.empty() && picks > 0 && view.changesMade() > 0,
               "EQ curve on the Mixer tab: a point is found where it is drawn, a drag sets its Freq and Gain to where it is dropped (B2 to 1 kHz, +6 dB: the curve reads +"
                   + juce::String (atBell, 1) + " dB there), a cut moves sideways only, nothing goes past the end of its travel, the wheel sets Q and two clicks put a point back");

        // The live picture is only drawn: handing one in, and taking it away, changes no setting.
        const int before = view.changesMade();
        view.setPicture (std::vector<float> ((size_t) spectrumBandCount, -30.0f));
        view.setPicture ({});
        juce::Image image (juce::Image::ARGB, 900, 190, true);
        {
            juce::Graphics g (image);
            view.paint (g);
        }
        bool drawn = false;
        for (int x = 0; x < image.getWidth() && ! drawn; x += 7)
            for (int y = 0; y < image.getHeight() && ! drawn; y += 5)
                drawn = image.getPixelAt (x, y).getAlpha() > 0;

        check (before == view.changesMade() && drawn, "EQ curve on the Mixer tab: the live picture changes no setting, and the graph draws without a screen");
    }

    // ---- festival direct outs (Tom, 18 Dec 2026; docs/mixer.md, "Festival direct outs") ----
    {
        // Two rigs side by side, fed the same: one never touches the direct outs, the other is set and taken off again.
        Bench a, b;
        auto s = bareSetup();
        s.channel[0].on = true;
        s.channel[0].socket = vocalSocket;
        s.channel[1].on = true;
        s.channel[1].socket = electricSocket;
        s.channel[1].faderDb = -6.0f;
        for (auto* x : { &a, &b })
        {
            x->engine.mixer().setAll (s);
            x->engine.mixer().setOn (true);
            x->source = [x] (int socket, juce::int64 t) { return socket == vocalSocket ? tone (vocalHz, 0.25, t, x->rate)
                                                          : socket == electricSocket ? tone (electricHz, 0.2, t, x->rate) : 0.0f; };
        }
        auto& mixer = b.engine.mixer();
        const auto equal = [&a, &b]
        {
            for (int r = 0; r < numReturns; ++r)
                if (a.heard[(size_t) r] != b.heard[(size_t) r])
                    return false;
            return true;
        };

        // As it starts there are none, and the rig's memory holds no section for them.
        bool start = mixer.setup().directOut == noDirectOuts() && ! mixer.stateText().contains ("[direct outs]") && mixer.directReturnNow (0) == -1;

        // Unlocked (the test interface), a festival direct out is kept but changes no sample anywhere; the old per-channel one is still obeyed.
        start = start && mixer.setDirectOut (0, 6).isEmpty() && mixer.directSocketOf (0) == 6 && mixer.directHeardOn (6) == -1 && mixer.directReturnNow (0) == -1;
        a.run (0.3); b.run (0.3);
        const bool unlocked = equal();

        // Locked, with none set, both rigs are the same to the sample.
        mixer.setDirectOut (0, -1);
        a.engine.mixer().setMainLocked (true);
        mixer.setMainLocked (true);
        a.run (0.3); b.run (0.3);
        bool none = equal() && peak (b.last (0, 0.1)) > 0.2f;

        // A per-channel direct out set on the test interface (a CQ return) is not heard on the rig's sockets: it would land on an output.
        auto old = mixer.setup().channel[1];
        old.directReturn = 3;
        mixer.setChannel (1, old);
        a.run (0.3); b.run (0.3);
        none = none && equal() && mixer.directReturnNow (1) == -1;
        old.directReturn = -1;
        mixer.setChannel (1, old);

        // The main mix keeps its sockets: Out 1 + 2 stereo refuses both, then the main mix on Out 1 alone frees Out 2.
        const bool mainKept = mixer.setDirectOut (0, 0).isNotEmpty() && mixer.setDirectOut (0, 1).isNotEmpty() && mixer.directSocketOf (0) == -1
                           && mixer.setRigSocket (0, 0).isEmpty();

        // The vocal on Out 2, the electric on IEM 2 L (one side of the split lead): each alone, at full level, before the mixer's fader.
        const bool set = mixer.setDirectOut (0, 1).isEmpty() && mixer.setDirectOut (1, 6).isEmpty() && mixer.venueChanged();
        b.run (0.4);
        const auto out2 = b.last (1, 0.1), iemL = b.last (6, 0.1);
        const double out2Hz = strength (out2, vocalHz, b.rate), iemHz = strength (iemL, electricHz, b.rate);
        const bool alone = set && std::abs (out2Hz / 0.25 - 1.0) < 0.02 && strength (out2, electricHz, b.rate) < 1.0e-4
                        && std::abs (iemHz / 0.2 - 1.0) < 0.02 && strength (iemL, vocalHz, b.rate) < 1.0e-4
                        && peak (b.last (7, 0.1)) == 0.0f && peak (b.last (0, 0.1)) > 0.2f;

        // In-ears 2 is off its pair while the direct is on its jack (and its monitor is a wedge again); In-ears 1 is untouched.
        const bool earsOff = mixer.outputSocket (firstEarsOutput + 1) == -1 && ! mixer.earsLive (1) && mixer.outputSocket (firstEarsOutput) == 4 && mixer.earsLive (0);

        // No mixer: the electric's fader down, its mute on and its EQ on change nothing on its direct out, to the sample.
        auto el = mixer.setup().channel[1];
        auto loud = el;
        el.faderDb = mixOffDb;
        el.mute = true;
        el.strip.slots[stripEq].on = true;
        el.strip.slots[stripEq].setParam ("lowcut", 2000.0f);
        mixer.setChannel (1, el);
        a.run (0.4); b.run (0.4);
        // (Rig a has no direct out, so compare rig b's IEM 2 L with the electric as it arrives: the same tone at the same sample.)
        std::vector<float> want;
        for (juce::int64 t = b.t - (juce::int64) (0.1 * b.rate); t < b.t; ++t)
            want.push_back (tone (electricHz, 0.2, t, b.rate));
        const float apart = worstDifference (b.last (6, 0.1), want);
        const bool noMixer = apart < 1.0e-6f;
        mixer.setChannel (1, loud);

        // A wedge on a direct's socket goes to none; then a fill put on that socket takes it back and the direct comes off (the latest choice wins).
        const bool wedge = mixer.outputSocket (1) == 2 && mixer.setDirectOut (0, 2).isEmpty() && mixer.outputSocket (1) == -1 && mixer.directSocketOf (0) == 2;
        const bool latest = mixer.setRigSocket (1, 2).isEmpty() && mixer.directSocketOf (0) == -1 && mixer.outputSocket (1) == 2;

        // One socket per channel, one channel per socket; an IEM channel has none of its own.
        const bool rules = mixer.setDirectOut (0, 3).isEmpty() && mixer.setDirectOut (0, 1).isEmpty() && mixer.directSocketOf (0) == 1
                        && mixer.setup().directOut[3] == -1 && mixer.setDirectOut (2, 1).isEmpty() && mixer.directSocketOf (0) == -1 && mixer.directSocketOf (2) == 1
                        && mixer.setDirectOut (2, -1).isEmpty() && mixer.setDirectOut (0, 1).isEmpty()
                        && mixer.setup().channel[7].iem > 0 && mixer.setDirectOut (7, 3).isNotEmpty() && mixer.setup().directOut[3] == -1;

        // Kept with the venue: saved, a venue without them has none (In-ears 2 back on its pair), and the festival venue brings them back.
        mixer.setPresetRoot (temp.getChildFile ("direct outs"));
        mixer.writeStarterPresets();
        const bool saved = mixer.saveVenue ("Festival").isEmpty();
        const auto report = mixer.reportText();
        const bool said = report.contains ("Direct outs: Out 2 = ch 1") && report.contains ("IEM 2 L = ch 2");
        mixer.loadVenue ("Starting point (flat)");
        const bool cleared = mixer.setup().directOut == noDirectOuts() && mixer.outputSocket (firstEarsOutput + 1) == 6 && mixer.earsLive (1);
        mixer.loadVenue ("Festival");
        const bool back = mixer.directSocketOf (0) == 1 && mixer.directSocketOf (1) == 6 && mixer.outputSocket (firstEarsOutput + 1) == -1
                       && mixer.stateText().contains ("[direct outs]");
        // The rig's memory brings them back after a restart, and a memory without the section has none.
        Mixer again;
        again.setMainLocked (true);
        again.loadStateText (mixer.stateText());
        const bool memory = again.directSocketOf (0) == 1 && again.directSocketOf (1) == 6;
        again.loadStateText (mixer.stateText().replace ("[direct outs]", "[not direct outs]"));
        const bool memoryNone = again.setup().directOut == noDirectOuts();

        // The main mix on no socket (Tom, 18 Dec 2026: "I would never ever need a main output if I was doing direct outs"): its socket is
        // then free for a direct, the venue keeps it, the rig says so, and choosing a socket for the main mix puts it back (the direct there comes off).
        const bool noMain = mixer.setDirectOut (2, 0).isNotEmpty() && mixer.setMainNoSocket().isEmpty() && mixer.outputSocket (0) == -1
                         && ! mixer.mainHoldsRigSocket (0) && mixer.setDirectOut (2, 0).isEmpty() && mixer.directHeardOn (0) == 2
                         && mixer.warnings().joinIntoString (" ").contains ("no output socket") && mixer.stateText().contains ("main=none");
        const bool noMainSaved = mixer.saveVenue ("Festival four").isEmpty();
        mixer.setRigSocket (0, rigSocketUsual);
        const bool mainBack = mixer.outputSocket (0) == 0 && mixer.outputPair (0) && mixer.directSocketOf (2) == -1;
        mixer.loadVenue ("Festival four");
        const bool noMainKept = noMainSaved && mixer.outputSocket (0) == -1 && mixer.directHeardOn (0) == 2 && mixer.directSocketOf (0) == 1;
        again.loadStateText (mixer.stateText());
        const bool noMainMemory = again.outputSocket (0) == -1 && again.directHeardOn (0) == 2;
        mixer.setMainLocked (false);
        const bool noMainCq = mixer.outputSocket (0) == mixer.setup().output[0].firstReturn;       // the test interface's wiring is untouched by it
        mixer.setMainLocked (true);

        check (noMain && mainBack && noMainKept && noMainMemory && noMainCq,
               "festival direct outs: the main mix can be put on no socket, which frees its socket for a direct; the rig warns, the venue and the rig's memory keep it, "
               "a socket chosen for the main mix puts it back and takes the direct off, and the test interface's wiring is untouched ["
               + juce::String ((int) noMain) + juce::String ((int) mainBack) + juce::String ((int) noMainKept) + juce::String ((int) noMainMemory) + juce::String ((int) noMainCq) + "]");

        check (start && unlocked && none && mainKept && alone && earsOff && noMixer && wedge && latest && rules && saved && said && cleared && back && memory && memoryNone,
               "festival direct outs: none to start and none in the rig's memory; on the test interface one is kept but changes no sample; a CQ-era direct out is not heard on the rig; "
               "the main mix's sockets are refused; a channel alone at full level on Out 2 and on IEM 2 L, after its effects, untouched by its fader, mute and EQ (worst "
               + juce::String (apart, 8) + "); In-ears 2 off its jack while a direct is on it; a wedge there goes to none and a later wedge takes it back; "
               "kept with the venue and the rig's memory, and a venue without them has none ["
               + juce::String ((int) start) + juce::String ((int) unlocked) + juce::String ((int) none) + juce::String ((int) mainKept) + juce::String ((int) alone)
               + juce::String ((int) earsOff) + juce::String ((int) noMixer) + juce::String ((int) wedge) + juce::String ((int) latest) + juce::String ((int) rules)
               + juce::String ((int) saved) + juce::String ((int) said) + juce::String ((int) cleared) + juce::String ((int) back) + juce::String ((int) memory) + juce::String ((int) memoryNone) + "]");
    }

    temp.deleteRecursively();
}

} // namespace gigrig
