#include "SelfTest.h"
#include "Looper.h"
#include "LooperLayout.h"

#include <cmath>
#include <map>
#include <memory>

// Checks for stage 2 (press, hold, double-press) and stage 3 (the looper),
// run by the automatic builds. The looper is driven the way the audio device
// drives it, with a pretend instrument whose every sample is known, so its
// timing can be checked to the sample.

namespace gigrig
{

namespace
{
    using Check = std::function<void (bool, const juce::String&)>;

    int songIndex (const char* name)
    {
        for (int i = 0; i < numBuiltInSongs(); ++i)
            if (builtInSong (i).title() == name)
                return i;

        return -1;
    }

    /** A looper with a pretend world round it: an instrument, the delay into the
        computer, the delay back out, and a recording of what is heard. */
    struct Rig
    {
        static constexpr int inputs = 16;

        Looper looper;
        double rate;
        int block;
        int delayIn, delayOut;
        juce::int64 time = 0;                 // engine time, which is also real time here
        std::vector<float> heard;             // the loop playback as heard on return 5, by real time
        std::vector<float> heardOn3;          // and on return 3
        std::function<float (juce::int64, int)> instrument;   // (real time, input socket) -> sample
        std::vector<LoopLogEntry> log;
        bool spanClock = false;               // loop blocks: the looper is told the time, so it says where each loop was played
        juce::int64 spanOffset = 0;

        Rig (double sampleRate, int blockSize, int in, int out, const char* song, bool fixedTempo = false, int outputMode = 0, int leadMs = 0)
            : rate (sampleRate), block (blockSize), delayIn (in), delayOut (out)
        {
            looper.prepare (rate, 30.0);
            looper.setCompensation (in + out);

            LooperOptions options;
            options.fixedTempo = fixedTempo;
            options.outputMode = outputMode;
            options.firstLoopLeadMs = leadMs;       // off unless a test asks: the older tests count from the press itself
            looper.setOptions (options);
            looper.setSong (selfTestSong (song));

            // Every socket carries a different, noise-like signal that is the same every time it is asked for.
            instrument = [] (juce::int64 t, int socket)
            {
                auto x = (juce::uint64) (t + 1000003) * 0x9E3779B97F4A7C15ull + (juce::uint64) (socket + 1) * 0xBF58476D1CE4E5B9ull;
                x ^= x >> 31;  x *= 0x94D049BB133111EBull;  x ^= x >> 29;
                return (float) ((double) (x >> 40) / (double) (1 << 24) - 0.5) * 0.25f;
            };

            run (block * 4);
        }

        void run (juce::int64 samples)
        {
            std::vector<std::vector<float>> in ((size_t) inputs, std::vector<float> ((size_t) block)), out ((size_t) numLoopOutputs, std::vector<float> ((size_t) block));
            std::vector<const float*> inPointers;
            std::vector<float*> outPointers;

            for (auto& c : in)   inPointers.push_back (c.data());
            for (auto& c : out)  outPointers.push_back (c.data());

            for (const auto end = time + samples; time < end; time += block)
            {
                if (spanClock)
                    looper.setSpanClock (time + spanOffset);

                for (int ch = 0; ch < 10; ++ch)
                    for (int i = 0; i < block; ++i)
                        in[(size_t) ch][(size_t) i] = instrument (time + i - delayIn, ch);

                for (auto& c : out)
                    std::fill (c.begin(), c.end(), 0.0f);

                looper.process (inPointers.data(), inputs, outPointers.data(), block);

                const auto needed = (size_t) (time + block + delayOut);

                if (heard.size() < needed)
                {
                    heard.resize (needed, 0.0f);
                    heardOn3.resize (needed, 0.0f);
                }

                // Returns 5 and 6 carry the same thing in the default routing; listen to 5.
                for (int i = 0; i < block; ++i)
                {
                    heard[(size_t) (time + i + delayOut)] = out[4][(size_t) i];
                    heardOn3[(size_t) (time + i + delayOut)] = out[2][(size_t) i];
                }

                LoopLogEntry entries[64];
                const auto count = looper.takeLog (entries, 64);
                log.insert (log.end(), entries, entries + count);
            }
        }

        void runSeconds (double seconds)    { run ((juce::int64) (seconds * rate / block) * block); }

        void send (PedalEvent::Kind kind, int sw, bool isDouble = false)
        {
            PedalEvent e;
            e.kind = kind;
            e.sw = sw;
            e.isDouble = isDouble;
            looper.pedal (e);
        }

        /** A quick press and release. Returns the time the press landed. */
        juce::int64 tap (int sw)
        {
            const auto at = time;
            send (PedalEvent::Kind::down, sw);
            run (block * 8);
            send (PedalEvent::Kind::up, sw);
            run (block);
            return at;
        }

        juce::int64 doubleTap (int sw)
        {
            send (PedalEvent::Kind::down, sw);
            run (block * 8);
            send (PedalEvent::Kind::up, sw);
            runSeconds (0.15);
            const auto at = time;
            send (PedalEvent::Kind::down, sw, true);
            run (block * 8);
            send (PedalEvent::Kind::up, sw);
            run (block);
            return at;
        }

        void hold (int sw)
        {
            send (PedalEvent::Kind::down, sw);
            runSeconds (2.0);
            send (PedalEvent::Kind::hold, sw);
            runSeconds (0.3);
            send (PedalEvent::Kind::up, sw);
            run (block);
        }

        TrackView track (int t) const       { return looper.snapshot().track[(size_t) t]; }
        juce::int64 length (int t) const    { return (juce::int64) std::llround (track (t).seconds * rate); }
        juce::int64 bar() const             { return (juce::int64) std::llround (looper.snapshot().barSeconds * rate); }

        static juce::int64 mod (juce::int64 value, juce::int64 length)     { return ((value % length) + length) % length; }

        /** What a loop of `socket`, pressed into record at `recStart` and `length` long, must sound
            like at real time t: every sound exactly a whole number of loops after it was played.

            Only the round trip (in + out) can be measured on a real mixer, not its two halves, so the
            looper lines its memory up on the round trip. The loop then holds what was played from
            `delayOut` after the press, for one loop length. Going round and round that is the same
            loop; it only moves where the 8 ms join sits. */
        float loop (int socket, juce::int64 recStart, juce::int64 length, juce::int64 t) const
        {
            return instrument (recStart + delayOut + mod (t - delayOut - recStart, length), socket);
        }

        /** True in the last 8 ms before a loop's join, where the blend is (plus a little margin). */
        bool nearJoin (juce::int64 recStart, juce::int64 length, juce::int64 t) const
        {
            return mod (t - delayOut - recStart, length) >= length - (juce::int64) (rate * 0.008) - 16;
        }

        /** The biggest difference between what was heard over [from, to) and what `expected` says it
            should be, leaving out any time `skip` says to. The time asked for must already have run. */
        float worst (juce::int64 from, juce::int64 to, const std::function<float (juce::int64)>& expected,
                     const std::function<bool (juce::int64)>& skip = nullptr) const
        {
            return worstOn (heard, from, to, expected, skip);
        }

        float worstOn (const std::vector<float>& listened, juce::int64 from, juce::int64 to, const std::function<float (juce::int64)>& expected,
                       const std::function<bool (juce::int64)>& skip = nullptr) const
        {
            if (from < 0 || to > (juce::int64) listened.size() || to <= from)
                return 1000.0f;

            float worstSoFar = 0.0f;

            for (auto t = from; t < to; ++t)
                if (skip == nullptr || ! skip (t))
                    worstSoFar = juce::jmax (worstSoFar, std::abs (listened[(size_t) t] - expected (t)));

            return worstSoFar;
        }

        int count (LoopLogEntry::Kind kind, int trackIndex = -1) const
        {
            int n = 0;

            for (const auto& e : log)
                n += e.kind == kind && (trackIndex < 0 || e.track == trackIndex) ? 1 : 0;

            return n;
        }
    };

    constexpr float exact = 1.0e-6f;
}

void runLooperSelfTest (const Check& check);

void runLooperSelfTest (const Check& check)
{
    // =========================================================================
    // Stage 2: press, hold and double-press
    // =========================================================================
    {
        check (pedalSwitchForCC (1, 20) == 0 && pedalSwitchForCC (1, 28) == 8 && pedalSwitchForCC (1, 30) == 10,
               "CC 20 to 28 are switches 1 to 9, CC 29 and 30 are CTL3 and CTL4");
        check (pedalSwitchForCC (2, 20) == -1 && pedalSwitchForCC (1, 31) == -1 && pedalSwitchForCC (1, 19) == -1,
               "other channels and other CC numbers are not switches");
        check (pedalSwitchName (0) == "Switch 1" && pedalSwitchName (9) == "CTL3" && pedalSwitchRole (6) == "bank",
               "switches have their names");

        GestureDecoder d;
        PedalEvent e, holds[numPedalSwitches];

        check (d.press (2, 10.0, e) && e.kind == PedalEvent::Kind::down && ! e.isDouble && e.sw == 2, "a press is reported the moment the switch goes down");
        check (! d.press (2, 10.01, e), "the same press arriving twice is reported once");
        check (d.pollHolds (11.9, holds, numPedalSwitches) == 0, "1.9 seconds is not a hold yet");
        check (d.pollHolds (12.0, holds, numPedalSwitches) == 1 && holds[0].kind == PedalEvent::Kind::hold && holds[0].sw == 2, "2 seconds held is a hold");
        check (d.pollHolds (12.5, holds, numPedalSwitches) == 0, "a hold is reported once");
        check (d.release (2, 12.6, e) && e.kind == PedalEvent::Kind::up, "the release is reported");
        check (! d.release (2, 12.7, e), "a release with no press is ignored");

        check (d.press (2, 20.0, e) && ! e.isDouble, "a press long after the last one is a single press");
        d.release (2, 20.1, e);
        check (d.press (2, 20.3, e) && e.isDouble, "a second press 0.3 s after the first is a double-press");
        d.release (2, 20.4, e);
        check (d.press (2, 20.6, e) && ! e.isDouble, "a third quick press starts again as a single press");
        d.release (2, 20.7, e);
        check (d.press (2, 21.2, e) && ! e.isDouble, "0.6 s apart is two single presses");
        d.release (2, 21.3, e);
        d.press (3, 21.4, e);
        check (! e.isDouble, "quick presses on two different switches are not a double-press");
        d.release (3, 21.5, e);
        d.press (4, 30.0, e);
        d.release (4, 30.5, e);
        check (d.pollHolds (33.0, holds, numPedalSwitches) == 0, "a switch that was let go is never a hold");

        d.setDoubleWindow (0.3);
        d.press (5, 40.0, e);
        d.release (5, 40.1, e);
        check (d.press (5, 40.35, e) && ! e.isDouble, "the double-press window can be made shorter");
    }

    // =========================================================================
    // Reading the RC-600's numbers
    // =========================================================================
    {
        const auto recPlay2 = decodeRcFunction (2);
        check (recPlay2.push == LoopAction::recPlay && recPlay2.hold == LoopAction::undoRedo && recPlay2.click == LoopAction::none && recPlay2.track == 0,
               "RC-600 function 2 is track 1 rec/play with hold to undo");
        const auto stop4 = decodeRcFunction (37);
        check (stop4.push == LoopAction::stop && stop4.hold == LoopAction::clear && stop4.track == 1, "function 37 is track 2 stop with hold to clear");
        const auto recPlay4 = decodeRcFunction (134);
        check (recPlay4.push == LoopAction::recPlay && recPlay4.hold == LoopAction::undoOrClear && recPlay4.click == LoopAction::stop && recPlay4.track == 5,
               "function 134 is track 6 rec/play with hold to undo or clear and double-press to stop");
        check (decodeRcFunction (171).push == LoopAction::undoRedo && decodeRcFunction (171).track == -1, "function 171 is undo/redo on the current track");
        check (decodeRcFunction (186).push == LoopAction::allStartStop && decodeRcFunction (193).push == LoopAction::bankToggle, "186 is all start/stop and 193 is the bank switch");
        check (describeFunction (decodeRcFunction (28)) == "T2 rec/play" && describeFunction (decodeRcFunction (196)) == "Effect (later)", "functions read in plain words");

        const auto a = decodeRcAssign (15, 35);
        check (a.source == LoopAssign::Source::pedal && a.bank == 0 && a.sw == 2 && a.action == LoopAction::stop && a.targetTrack == 3,
               "assign source 15, target 35 is: switch 3 in bank 1 also stops track 4");
        const auto b = decodeRcAssign (6, 23);
        check (b.source == LoopAssign::Source::trackPlayStop && b.sourceTrack == 0 && b.action == LoopAction::playStop && b.targetTrack == 2,
               "assign source 6, target 23 is: track 1 finishing a recording toggles track 3");
        check (decodeRcAssign (42, 34).sw == 9 && decodeRcAssign (42, 34).action == LoopAction::playStop, "assign source 42 is CTL3");
        check (songIndex ("Standard layout") >= 0 && songIndex ("One press per track") >= 0 && songIndex ("Dirty Slap") >= 0 && songIndex ("Dreams") >= 0 && songIndex ("Kiss Me") >= 0, "the test songs are built in");
        check (describeSong (builtInSong (songIndex ("Dreams"))).contains ("Switch 4 (bank 1) also does: T3 stop"), "a song's linked actions read in plain words");
    }

    // =========================================================================
    // The first loop: it sets the tempo, and comes back exactly where it was played
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Standard layout");
        auto& rig = *rigOwner;
        const auto f = [&] (juce::int64 t) { return rig.instrument (t, 6); };      // track 1 hears socket 7 (acoustic and stomp)

        const auto start = rig.tap (0);
        check (rig.track (0).state == TrackState::recording, "a press on an empty track starts recording at once");
        check (rig.looper.snapshot().running && ! rig.looper.snapshot().tempoKnown, "the tempo is not known until the first loop closes");

        rig.run (64 * 3000 - (rig.time - start));       // exactly 192,000 samples: 4.000 s
        const auto stop = rig.tap (0);
        const auto length = rig.length (0);

        check (rig.track (0).state == TrackState::playing, "the second press closes the loop and plays it");
        check (stop - start == 192000 && length == 192000, "the loop is exactly as long as the time between the two presses");
        check (rig.bar() == 96000 && std::abs (rig.looper.snapshot().bpm - 120.0) < 0.001, "4 seconds with no preset is taken as 2 bars at 120 BPM (inside 80 to 160)");
        check (std::abs (rig.track (0).bars - 2.0) < 1.0e-9, "and the track shows as 2 bars");

        rig.runSeconds (13.0);
        const int fadeIn = 96 + 8;                      // the 2 ms start ramp at 48 kHz
        const auto loop = [&] (juce::int64 t) { return rig.loop (6, start, length, t); };
        const auto join = [&] (juce::int64 t) { return rig.nearJoin (start, length, t); };

        check (rig.worst (stop + 250 + fadeIn, stop + length, [&] (juce::int64 t) { return f (t - length); }, join) < exact,
               "first time round, every sample comes back exactly one loop after it was played");
        check (rig.worst (stop + length, stop + 3 * length, loop, join) < exact,
               "and round again twice more: still exact, with only the 8 ms blend at the join left out");
        check (rig.worst (stop + length + 250, stop + 2 * length - 400, [&] (juce::int64 t) { return f (t - 2 * length); }) < exact,
               "what was played in the first pass is heard two loops later, to the sample");
        check (rig.worst (stop, stop + 250, [] (juce::int64) { return 0.0f; }) < exact,
               "nothing can come out before the output delay has passed (4 to 5 ms on the CQ): that is physics, not a bug");

        // The blend: the last 8 ms before the join turn into what was heard just before the loop began.
        const auto joinAt = start + 3 * length + 250;
        check (std::abs (rig.heard[(size_t) (joinAt - 1)] - f (start + 250 - 1)) < 0.002f,
               "the last sample before the join has become the sample from just before the loop's first");
        check (std::abs (rig.heard[(size_t) (joinAt - 384 - 1)] - loop (joinAt - 384 - 1)) < exact,
               "and 8 ms before the join the blend has not begun");
    }

    // ---- no click at the loop point, with a real-world mismatch -----------------
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Standard layout");
        auto& rig = *rigOwner;
        // A steady low note that does not fit the loop: with no crossfade it would jump at the loop point.
        rig.instrument = [] (juce::int64 t, int) { return 0.5f * (float) std::sin ((double) t * 2.0 * juce::MathConstants<double>::pi * 110.3 / 48000.0); };

        const auto start = rig.tap (0);
        rig.run (64 * 2531 - (rig.time - start));
        const auto stop = rig.tap (0);
        const auto length = rig.length (0);
        rig.runSeconds (12.0);

        float biggestStep = 0.0f, stepAtLoopPoint = 0.0f;

        for (auto t = stop + 2000; t < stop + 3 * length; ++t)
        {
            const auto step = std::abs (rig.heard[(size_t) t] - rig.heard[(size_t) (t - 1)]);
            biggestStep = juce::jmax (biggestStep, step);

            if ((t - stop - 250) % length == 0)
                stepAtLoopPoint = juce::jmax (stepAtLoopPoint, step);
        }

        const auto naturalStep = 0.5f * (float) (2.0 * juce::MathConstants<double>::pi * 110.3 / 48000.0);
        check (biggestStep < naturalStep * 2.5f && stepAtLoopPoint < naturalStep * 1.5f,
               "no click at the loop point: the sound never jumps by more than the note itself moves");
        check (length == (64 * 2531 / 2) * 2, "an odd length is trimmed by at most one sample per bar so every bar is a whole number of samples");
    }

    // =========================================================================
    // A second track: waits for the bar, ends on the bar, stays lined up
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Standard layout");
        auto& rig = *rigOwner;

        const auto start = rig.tap (0);
        rig.run (192000 - (rig.time - start));
        rig.tap (0);                                    // 2 bars of 96,000
        const auto bar = rig.bar();

        // Press for track 2 a third of the way into a bar: it must wait for the next bar.
        rig.run ((start + 3 * bar + 32000) - rig.time);
        rig.tap (2);
        check (rig.track (1).state == TrackState::armed, "a new track pressed mid-bar waits for the next bar");
        rig.run ((start + 4 * bar + 64) - rig.time);
        check (rig.track (1).state == TrackState::recording, "and starts recording on the bar");

        // Press to finish a little early (0.2 s before the bar): it records on to the bar.
        rig.run ((start + 5 * bar - 9600) - rig.time);
        rig.tap (2);
        check (rig.track (1).state == TrackState::closing, "pressed a little early, it keeps recording to the bar");
        rig.run ((start + 5 * bar + 64) - rig.time);
        check (rig.track (1).state == TrackState::playing && rig.length (1) == bar, "and closes as exactly 1 bar: shorter than the first loop, fitting evenly inside it");

        rig.runSeconds (13.0);
        const auto t2Start = start + 4 * bar, from = start + 7 * bar;
        const auto guitar = [&] (juce::int64 t) { return rig.loop (6, start, 2 * bar, t); };
        const auto bass = [&] (juce::int64 t) { return rig.loop (8, t2Start, bar, t); };     // track 2 hears socket 9

        check (rig.worst (from, from + 4 * bar, [&] (juce::int64 t) { return guitar (t) + bass (t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, 2 * bar, t) || rig.nearJoin (t2Start, bar, t); }) < exact,
               "both tracks play back exactly where they were played, bar after bar");

        // A longer track, finished a little late (0.15 s after the bar): it ends on the bar just gone.
        rig.run ((start + 12 * bar + 20000) - rig.time);
        rig.tap (1);                                    // track 1 stop (switch 2), so only track 2 keeps the time
        rig.run ((start + 13 * bar + 30000) - rig.time);
        rig.tap (4);                                    // track 3 rec/play (switch 5)
        rig.run ((start + 14 * bar + 64) - rig.time);
        check (rig.track (2).state == TrackState::recording, "a third track starts on the bar with the first track stopped");
        rig.run ((start + 17 * bar + 7200) - rig.time);
        rig.tap (4);
        check (rig.track (2).state == TrackState::playing && rig.length (2) == 3 * bar, "pressed a little late, the loop ends on the bar just gone: 3 bars");

        const auto t3Start = start + 14 * bar;
        const auto vocal = [&] (juce::int64 t) { return rig.loop (5, t3Start, 3 * bar, t); };
        rig.runSeconds (13.0);
        const auto later = start + 20 * bar;
        check (rig.worst (later, later + 3 * bar, [&] (juce::int64 t) { return bass (t) + vocal (t); },
                          [&] (juce::int64 t) { return rig.nearJoin (t2Start, bar, t) || rig.nearJoin (t3Start, 3 * bar, t); }) < exact,
               "the 1-bar and 3-bar tracks stay lined up with each other");
    }

    // =========================================================================
    // A press just after the bar line counts as on it, and nothing played is lost
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Standard layout");
        auto& rig = *rigOwner;

        const auto start = rig.tap (0);
        rig.run (384000 - (rig.time - start));
        rig.tap (0);                                    // 2 bars of 192,000
        const auto bar = rig.bar();

        rig.run ((start + 4 * bar + 9600) - rig.time);  // 100 ms after the bar line
        rig.tap (2);
        check (rig.track (1).state == TrackState::recording, "a new track pressed 100 ms after the bar line records at once, not a bar later");
        check (std::any_of (rig.log.begin(), rig.log.end(), [] (const LoopLogEntry& e) { return e.kind == LoopLogEntry::Kind::recordingLate && e.a == 9600; }),
               "and the log says the press came 100 ms after the bar line");

        rig.run ((start + 6 * bar + 2000) - rig.time);
        rig.tap (2);
        check (rig.track (1).state == TrackState::playing && rig.length (1) == 2 * bar, "it closes as exactly 2 bars from that bar line");

        rig.runSeconds (9.0);
        const auto t2Start = start + 4 * bar, from = start + 8 * bar;
        const auto guitar = [&] (juce::int64 t) { return rig.loop (6, start, 2 * bar, t); };
        const auto bass = [&] (juce::int64 t) { return rig.loop (8, t2Start, 2 * bar, t); };

        check (rig.worst (from, from + 2 * bar, [&] (juce::int64 t) { return guitar (t) + bass (t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, 2 * bar, t) || rig.nearJoin (t2Start, 2 * bar, t); }) < exact,
               "the loop holds what was played from the bar line on, including the 100 ms before the press, in time to the sample");

        // The allowance is half a beat: 250 ms here (a 2 s bar of 4 beats).
        rig.run ((start + 13 * bar + 19200) - rig.time);  // 200 ms after the bar line: still inside half a beat
        rig.tap (4);
        check (rig.track (2).state == TrackState::recording, "a press 200 ms after the bar line (under half a beat) still starts from that bar line");
        rig.run ((start + 15 * bar + 500) - rig.time);
        rig.tap (4);
        rig.runSeconds (0.5);
        rig.tap (7);                                    // undo, so the track can be recorded again
        rig.run ((start + 17 * bar + 28800) - rig.time);  // 300 ms after: past half a beat, so it is not a slip
        rig.tap (4);
        check (rig.track (2).state == TrackState::armed, "a press 300 ms after the bar line (over half a beat) waits for the next bar");
    }

    // =========================================================================
    // The first loop starts a little before the press, so an attack struck with the switch is kept
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Standard layout", false, 0, 30);
        auto& rig = *rigOwner;
        const auto lead = (juce::int64) 2880;           // 30 ms

        rig.runSeconds (1.0);
        const auto start = rig.tap (0);
        rig.run (384000 - (rig.time - start));
        rig.tap (0);
        const auto bar = rig.bar();
        check (rig.length (0) == 384000 && bar == 192000, "with the lead-in the first loop is still exactly press to press: 2 bars of 192,000");

        rig.runSeconds (9.0);
        const auto from = start + 4 * bar;
        check (rig.worst (from, from + 2 * bar, [&] (juce::int64 t) { return rig.loop (6, start - lead, 2 * bar, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start - lead, 2 * bar, t); }) < exact,
               "the loop holds the 30 ms before the first press and still plays back in time to the sample");

        // A second track pressed right on the beat (30 ms after the bar line, as the lead-in makes it) starts on that bar line.
        rig.run ((start + 8 * bar) - rig.time);
        rig.tap (2);
        check (rig.track (1).state == TrackState::recording
                 && std::any_of (rig.log.begin(), rig.log.end(), [&] (const LoopLogEntry& e) { return e.kind == LoopLogEntry::Kind::recordingLate && e.a == lead; }),
               "a second track pressed exactly a whole number of bars after the first press starts at once, from the bar line 30 ms before");
    }

    // =========================================================================
    // Tom's presses on 22 Nov 2026, replayed: four bass takes on track 2, cleared or undone between
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Standard layout", false, 0, 0);
        auto& rig = *rigOwner;
        rig.runSeconds (1.0);
        const auto start = rig.tap (0);
        rig.run (437568 - (rig.time - start));
        rig.tap (0);
        const auto bar = rig.bar();
        const auto guitar = [&] (juce::int64 t) { return rig.loop (6, start, 2 * bar, t); };

        const auto take = [&] (int phrase, juce::int64 startOffset, juce::int64 endOffset, const char* what)
        {
            const auto begin = start + phrase * 2 * bar;
            rig.run ((begin + startOffset) - rig.time);
            rig.tap (2);
            rig.run ((begin + 2 * bar + endOffset) - rig.time);
            rig.tap (2);
            rig.run ((begin + 2 * bar + 4000) - rig.time);
            const auto ok = rig.track (1).state == TrackState::playing && rig.length (1) == 2 * bar;
            rig.run ((begin + 4 * bar + 4000) - rig.time);      // one whole pass of the new loop
            const auto bass = [&] (juce::int64 t) { return rig.loop (8, begin, 2 * bar, t); };
            const auto bad = rig.worst (begin + 2 * bar + 4000, begin + 4 * bar, [&] (juce::int64 t) { return guitar (t) + bass (t); },
                                        [&] (juce::int64 t) { return rig.nearJoin (start, 2 * bar, t) || rig.nearJoin (begin, 2 * bar, t); });
            check (ok && bad < exact, what);
        };

        take (3, 2368, 600, "take 1 (25 ms late, finished late): both bars come back as played, from the first pass");
        rig.tap (3);                                    // track 2 stop
        rig.runSeconds (0.5);
        rig.hold (3);                                   // hold stop: clear
        rig.runSeconds (0.5);

        take (7, -2016, 600, "take 2 after a clear (21 ms early, finished late): both bars come back as played");
        rig.runSeconds (0.5);
        rig.tap (7);                                    // undo
        rig.runSeconds (0.5);

        take (11, 2976, -864, "take 3 over an undone take (31 ms late, finished 9 ms early): both bars come back as played");
        rig.runSeconds (0.5);
        rig.tap (7);
        rig.runSeconds (0.5);

        take (15, -1056, 1200, "take 4 over an undone take (11 ms early, finished late): both bars come back as played");
    }

    // =========================================================================
    // Tom's Dreams session of 23 Nov 2026, replayed press for press
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dreams", false, 0, 0);
        auto& rig = *rigOwner;
        rig.runSeconds (1.0);
        const auto zero = rig.time;
        const auto at = [&] (double seconds) { const auto t = zero + (juce::int64) (seconds * 96000.0 / 64) * 64; if (t > rig.time) rig.run (t - rig.time); };
        const auto down = [&] (int sw, bool dbl = false) { rig.send (PedalEvent::Kind::down, sw, dbl); rig.run (64 * 8); rig.send (PedalEvent::Kind::up, sw); rig.run (64); };
        const auto held = [&] (int sw, bool dbl = false) { rig.send (PedalEvent::Kind::down, sw, dbl); rig.runSeconds (2.0); rig.send (PedalEvent::Kind::hold, sw); rig.runSeconds (0.2); rig.send (PedalEvent::Kind::up, sw); };

        at (0.000);   down (0);             // 17:19.046 T1 recording
        at (2.120);   down (0);             // 17:21.166 closed, 1 bar
        at (4.204);   down (0);             // 17:23.250 overdubbing
        at (9.908);   down (7);             // 17:28.954 switch 8: undo
        at (20.644);  down (0);             // 17:39.690 overdubbing
        at (21.026);  held (0, true);       // 17:40.072 double: stopped; held: redo
        at (29.002);  down (1);             // 17:48.048 T2 recording
        at (40.959);  down (0);             // 18:00.005 T1 playing
        at (44.067);  down (0);             // 18:03.113 T1 overdubbing
        at (44.491);  held (0, true);       // 18:03.537 stopped; hold: undo
        at (48.482);  down (0);             // 18:07.528 playing
        at (48.701);  held (0, true);       // 18:07.747 stopped; hold: redo
        at (52.089);  down (0);             // 18:11.135 playing
        at (52.458);  down (0, true);       // 18:11.504 stopped
        at (53.587);  down (0);             // 18:12.633 playing
        at (54.008);  down (0, true);       // 18:13.054 stopped
        at (57.885);  down (1);             // 18:16.931 T2 will finish
        at (58.300);  down (1, true);       // T2 stopped when it closes
        at (61.434);  held (1);             // 18:20.480 T2 playing; hold: cleared
        at (65.685);  held (0);             // 18:24.731 T1 playing; hold: cleared
        check (rig.track (0).state == TrackState::empty && rig.track (1).state == TrackState::empty, "Dreams replay: both tracks end up cleared, as in Tom's log");

        at (72.469);
        const auto start = rig.tap (0);     // 18:31.515 T1 recording
        rig.run (203072 - (rig.time - start));
        rig.tap (0);                        // 18:33.630 closed: 1 bar of 2.115 s
        const auto length = rig.length (0);
        rig.runSeconds (7.0);
        check (length == 203072, "Dreams replay: the second attempt is one bar of 203,072 samples");
        const auto from = start + 2 * length;
        check (rig.worst (from, from + 2 * length, [&] (juce::int64 t) { return 1.02f * rig.loop (6, start, length, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, length, t); }) < exact,
               "Dreams replay: after the earlier takes were cleared, the new one-bar loop plays back alone, with nothing left over from them");
    }

    // =========================================================================
    // Dreams: switch 4 plays track 4 and stops every other track, so track 4 starts from its own beginning
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dreams");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (192000 - (rig.time - start));
        rig.tap (0);                                    // track 1: one bar of 2 s
        const auto bar = rig.bar();
        check (bar == 192000, "Dreams restart: the first loop is one bar of 2 seconds");

        rig.run ((start + 4 * bar + 60000) - rig.time);
        rig.tap (3);                                    // switch 4: track 4 records from bar 5
        const auto t4Start = start + 5 * bar;
        rig.run ((start + 7 * bar - 4992) - rig.time);
        rig.tap (2);                                    // switch 3: track 3 records, track 4 is closed and stopped
        rig.run ((start + 9 * bar - 4992) - rig.time);
        rig.tap (2);                                    // track 3 closes and plays
        rig.run ((start + 9 * bar + 6400) - rig.time);
        check (rig.track (3).state == TrackState::stopped && rig.length (3) == 2 * bar && rig.track (2).state == TrackState::playing,
               "Dreams restart: track 4 is a stopped 2-bar loop and track 3 is playing");

        rig.run ((start + 11 * bar + 70016) - rig.time);  // well into a bar, and into track 4's second bar by the old count
        const auto press = rig.tap (3);                 // switch 4: track 4 plays; tracks 1, 3, 5 and 6 stop
        rig.runSeconds (11.0);
        check (rig.track (3).state == TrackState::playing && rig.track (2).state == TrackState::stopped && rig.track (0).state == TrackState::stopped,
               "Dreams restart: switch 4 leaves track 4 playing alone");

        // The same press stopped the other tracks, so the count carries on: track 4 (MEASURE on the RC-600)
        // lines its first bar up on the nearest bar line, exactly as it does with the maraca still playing.
        juce::ignoreUnused (press);
        const auto length = 2 * bar;
        const auto top = start + 11 * bar + rig.delayOut;
        check (rig.worst (top + bar, top + bar + 2 * length,
                          [&] (juce::int64 t) { return rig.instrument (t4Start + rig.delayOut + Rig::mod (t - top, length), 8); },
                          [&] (juce::int64 t) { return Rig::mod (t - top, length) >= length - 800; }) < exact,
               "Dreams restart: track 4 plays from its own first bar, lined up on the bar line nearest the press");
    }

    // =========================================================================
    // Dreams as Tom plays it: a one-bar loop on track 2 plays on when switch 4 brings track 4 back
    // =========================================================================
    for (const auto pressInBar : { 70016, 150016 })       // a bit after a bar line, and a bit before the next one
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dreams");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (192000 - (rig.time - start));
        rig.tap (0);                                    // track 1: one bar of 2 s
        const auto bar = rig.bar();

        rig.run ((start + bar + 60000) - rig.time);
        rig.tap (1);                                    // track 2 (the maraca): one bar, from bar 2
        rig.run ((start + 3 * bar - 4992) - rig.time);
        rig.tap (1);
        const auto t2Start = start + 2 * bar;

        rig.run ((start + 4 * bar + 60000) - rig.time);
        rig.tap (3);                                    // switch 4: track 4 records from bar 5
        const auto t4Start = start + 5 * bar;
        rig.run ((start + 7 * bar - 4992) - rig.time);
        rig.tap (2);                                    // switch 3: track 3 records, track 4 is closed and stopped
        rig.run ((start + 9 * bar - 4992) - rig.time);
        rig.tap (2);                                    // track 3 closes and plays

        rig.run ((start + 11 * bar + pressInBar) - rig.time);
        rig.tap (3);                                    // switch 4: track 4 plays; tracks 1 and 3 stop; track 2 plays on
        rig.runSeconds (14.0);
        check (rig.track (3).state == TrackState::playing && rig.track (1).state == TrackState::playing
                 && rig.track (2).state == TrackState::stopped && rig.track (0).state == TrackState::stopped && rig.length (3) == 2 * bar,
               "Dreams with the maraca: switch 4 leaves tracks 2 and 4 playing");

        const auto length = 2 * bar;
        const auto top = start + (pressInBar < bar / 2 ? 11 : 12) * bar + rig.delayOut;   // the nearest bar line, as heard
        check (rig.worst (top + bar, top + bar + 2 * length,
                          [&] (juce::int64 t) { return rig.instrument (t4Start + rig.delayOut + Rig::mod (t - top, length), 8) + rig.loop (5, t2Start, bar, t); },
                          [&] (juce::int64 t) { return Rig::mod (t - top, length) >= length - 800 || rig.nearJoin (t2Start, bar, t); }) < exact,
               pressInBar < bar / 2 ? "Dreams with the maraca: pressed just after a bar line, track 4 plays from its first bar, in time with track 2"
                                    : "Dreams with the maraca: pressed just before a bar line, track 4's first bar starts on that bar line");

        // Track 3 is set to come back in place (LOOP LENGTH on the RC-600): switch 3 brings it back where it would be by now.
        rig.run ((start + 19 * bar + pressInBar) - rig.time);
        rig.tap (2);                                    // switch 3: track 3 plays, track 4 stops, track 1 starts again
        rig.runSeconds (11.0);
        const auto t3Start = start + 7 * bar, later = start + 21 * bar;
        check (rig.worst (later, later + 3 * bar,
                          [&] (juce::int64 t) { return rig.loop (8, t3Start, length, t) + rig.loop (5, t2Start, bar, t) + 1.02f * rig.loop (6, start, bar, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (t3Start, length, t) || rig.nearJoin (t2Start, bar, t) || rig.nearJoin (start, bar, t); }) < exact,
               "Dreams with the maraca: track 3 (set to come back in place) rejoins where it would be by now");
    }

    // =========================================================================
    // Preset bar counts: Dirty Slap (4, 4, free, 4, 12 and 2 bars)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 300, 594, "Fixture: preset bars");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (609600 - (rig.time - start));          // 6.35 s: 4 bars at 151.2 BPM
        rig.tap (0);
        check (rig.bar() == 152400 && std::abs (rig.looper.snapshot().bpm - 151.18) < 0.01, "the first loop is taken as its 4 preset bars: 151.2 BPM");

        rig.runSeconds (0.3);                           // clear of the late-press allowance after the bar line
        rig.tap (6);                                    // bank 2
        check (rig.looper.snapshot().bank == 1, "switch 7 changes to bank 2");
        rig.tap (4);                                    // track 6 rec/play: preset 2 bars
        const auto t6 = start + 5 * 152400;             // the next bar line
        check (rig.track (5).state == TrackState::armed, "track 6 waits for the next bar line, not for the 4-bar loop to come round");
        rig.run ((t6 + 64) - rig.time);
        check (rig.track (5).state == TrackState::recording, "track 6 starts on the bar");
        rig.run ((t6 + 2 * 152400 + 64) - rig.time);
        check (rig.track (5).state == TrackState::playing && rig.length (5) == 2 * 152400, "a track with 2 preset bars closes itself after 2 bars, with no second press");

        rig.runSeconds (8.0);
        const auto from = t6 + 3 * 152400;
        check (rig.worst (from, from + 400000, [&] (juce::int64 t) { return rig.loop (6, start, 609600, t) + rig.loop (5, t6, 304800, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, 609600, t) || rig.nearJoin (t6, 304800, t); }) < exact,
               "at 96 kHz with the CQ's 9.3 ms round trip, both loops come back to the sample");
    }

    // ---- the other way to treat the first loop: the song's saved tempo ----------
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Fixture: preset bars", true);
        auto& rig = *rigOwner;
        check (rig.looper.snapshot().tempoKnown && rig.bar() == 76190, "with the saved-tempo option, the tempo is known before anything is recorded");
        const auto start = rig.tap (0);
        rig.run ((start + 4 * 76190 + 64) - rig.time);
        check (rig.track (0).state == TrackState::playing && rig.length (0) == 4 * 76190, "and the first track closes itself after its 4 preset bars");
    }

    // =========================================================================
    // One track, two sources: recorded with one press, kept apart, played back on separate returns
    // =========================================================================
    {
        // Track 1 of this layout hears the vocal (socket 6) and the acoustic (socket 7).
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Two sources per track", false, 3);
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        rig.tap (0);
        const auto length = rig.length (0);
        check (length == 96000 && rig.track (0).lanes == 2, "a track that hears two sockets keeps two lanes, and one press records both");

        rig.runSeconds (7.0);
        const auto from = rig.time - 3 * length, to = rig.time;
        const auto skip = [&] (juce::int64 t) { return rig.nearJoin (start, length, t); };
        check (rig.worstOn (rig.heardOn3, from, to, [&] (juce::int64 t) { return rig.loop (5, start, length, t); }, skip) < exact,
               "the vocal comes back on returns 3+4 alone, exactly in time");
        check (rig.worst (from, to, [&] (juce::int64 t) { return rig.loop (6, start, length, t); }, skip) < exact,
               "the acoustic comes back on returns 5+6 alone, exactly in time, so the two cannot drift apart");

        // An overdub goes onto both lanes, and one undo takes it off both.
        const auto dubOn = rig.tap (0);
        rig.run (length / 2);
        rig.tap (0);
        rig.runSeconds (4.5);
        const float quiet = 1.0e-4f;
        const auto differs = [&] (const std::vector<float>& listened, int socket)
        {
            return rig.worstOn (listened, rig.time - length, rig.time, [&] (juce::int64 t) { return rig.loop (socket, start, length, t); }, skip) > quiet;
        };
        check (differs (rig.heardOn3, 5) && differs (rig.heard, 6), "an overdub is added to both lanes");
        juce::ignoreUnused (dubOn);

        rig.hold (0);
        rig.runSeconds (4.5);
        check (! differs (rig.heardOn3, 5) && ! differs (rig.heard, 6), "one undo takes the overdub off both lanes together");

        // Stopping: both lanes fall silent at the same moment.
        rig.tap (1);
        rig.runSeconds (1.0);
        const auto silent = [&] (const std::vector<float>& listened)
        {
            return rig.worstOn (listened, rig.time - 20000, rig.time, [] (juce::int64) { return 0.0f; }) < exact;
        };
        check (rig.track (0).state == TrackState::stopped && silent (rig.heardOn3) && silent (rig.heard), "the stop switch stops both lanes");

        // A track with one source is not split: track 5 here hears only the vocal.
        rig.tap (7 - 1);                                // bank 2
        const auto solo = rig.tap (2);                  // track 5 rec/play
        rig.run (rig.bar() * 2);
        rig.tap (2);
        rig.runSeconds (6.0);
        const auto soloStart = rig.bar() > 0 ? solo + rig.mod (start - solo, rig.bar()) : solo;
        juce::ignoreUnused (soloStart);
        check (rig.track (4).lanes == 1 && silent (rig.heardOn3), "a track with one source has one lane and plays on 5+6 only");
        check (rig.worst (rig.time - 20000, rig.time, [] (juce::int64) { return 0.0f; }) > 0.01f, "and it is heard there");
    }

    // Three sources on one track (26 Nov 2026: vocal, a guitar and the stomp in one press): three lanes.
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Two sources per track");
        auto& rig = *rigOwner;
        rig.tap (7 - 1);                                // bank 2
        const auto start = rig.tap (4);                 // track 6 rec/play: vocal (socket 6), acoustic (7) and electric (8)
        rig.run (96000 - (rig.time - start));
        rig.tap (4);
        const auto length = rig.length (5);
        rig.runSeconds (7.0);
        check (length == 96000 && rig.track (5).lanes == 3, "a track that hears three sockets keeps three lanes, and one press records all three");
        check (rig.worst (rig.time - 3 * length, rig.time, [&] (juce::int64 t) { return rig.loop (5, start, length, t) + rig.loop (6, start, length, t) + rig.loop (7, start, length, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, length, t); }) < exact,
               "and the three lanes together are exactly the three sockets as they were played");
    }

    // Any other socket by its number (14 Dec 2026, Tom: the duo partner's vocal in a loop): its own lane, exactly as played;
    // a socket with nothing on it records silence and changes nothing else.
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Two sources per track");
        auto& rig = *rigOwner;
        auto song = selfTestSong ("Two sources per track");
        song.track[0].rcInputs = rcMic1 | rcSocketBit (0);                  // Tom's vocal (socket 6) and socket 1, the duo vocal
        song.track[1].rcInputs = rcSocketBit (12);                          // socket 13: nothing plugged in
        rig.looper.setSong (song);
        rig.run (rig.block * 4);

        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        rig.tap (0);
        const auto length = rig.length (0);
        rig.runSeconds (7.0);
        check (length == 96000 && rig.track (0).lanes == 2, "a track that holds a socket by its number keeps it in a lane of its own, recorded with the same press");
        check (rig.worst (rig.time - 3 * length, rig.time, [&] (juce::int64 t) { return rig.loop (5, start, length, t) + rig.loop (0, start, length, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, length, t); }) < exact,
               "and the vocal and the socket by its number come back exactly as they were played");

        SongSetup words;
        juce::StringArray problems;
        const bool read = layout::fromLines ({ "looper track 1 = vocal + socket 1 + Socket 13 / free / in place / stops at once / level 100",
                                               "looper track 2 = socket 17 / free / in place / stops at once / level 100",
                                               "looper track 3 = socket / free / in place / stops at once / level 100" }, words, problems);
        check (read && words.track[0].rcInputs == (rcMic1 | rcSocketBit (0) | rcSocketBit (12)) && problems.size() == 2
                 && layout::sourceWords (words.track[0].rcInputs) == "vocal + socket 1 + socket 13"
                 && describeRcInputs (rcSocketBit (1)) == "socket 2",
               "looper layout: 'socket N' in a song file is that socket by its number (1 to 16), written back the same, and anything else is refused");

        const auto back = layout::toJson (words);
        SongSetup fromPage;
        check (layout::fromJson (back, fromPage).isEmpty() && fromPage.track[0].rcInputs == words.track[0].rcInputs,
               "looper layout: a socket by its number survives the trip to the page and back");
    }

    // The default routing mixes the lanes back together, so nothing changes for a song that does not split.
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Two sources per track");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        rig.tap (0);
        const auto length = rig.length (0);
        rig.runSeconds (7.0);
        check (rig.worst (rig.time - 3 * length, rig.time, [&] (juce::int64 t) { return rig.loop (5, start, length, t) + rig.loop (6, start, length, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, length, t); }) < exact,
               "with everything on returns 5+6 the two lanes add up to exactly what one mixed track gave");
    }

    // =========================================================================
    // A hold on the very press that started a recording throws the take away
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "One press per track");
        auto& rig = *rigOwner;
        rig.hold (0);
        check (rig.track (0).state == TrackState::empty && ! rig.track (0).hasAudio && rig.count (LoopLogEntry::Kind::recordingCancelled, 0) == 1,
               "holding the switch that just started a first recording cancels it and leaves the track empty");

        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        rig.tap (0);
        check (rig.track (0).state == TrackState::playing && rig.length (0) == 96000, "and the track records normally straight afterwards");

        rig.runSeconds (0.5);
        rig.hold (1);                                   // track 2 was only waiting for the bar line
        check (rig.track (1).state == TrackState::empty && rig.track (0).state == TrackState::playing,
               "holding a switch whose track was waiting for the bar cancels that too, and leaves the others playing");
    }

    // =========================================================================
    // Overdub, undo and redo, and a press that turns into a hold or a double-press
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "One press per track");
        auto& rig = *rigOwner;
        const auto f = [&] (juce::int64 t) { return rig.instrument (t, 6); };
        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        const auto stop = rig.tap (0);                  // 1 bar of 2 s (120 BPM)
        const auto length = rig.length (0);
        check (length == 96000 && rig.bar() == 96000, "a 2 second first loop is 1 bar at 120 BPM");

        // First overdub: one whole pass and a bit.
        rig.run ((stop + 2 * length + 20000) - rig.time);
        const auto dubOn = rig.tap (0);
        check (rig.track (0).state == TrackState::overdubbing && rig.track (0).tentative, "a press while playing shows as overdubbing straight away");
        rig.runSeconds (0.5);
        check (rig.track (0).state == TrackState::overdubbing && ! rig.track (0).tentative && rig.track (0).hasOverdub, "and becomes a real overdub once the foot is off and no second press came");
        rig.run ((dubOn + 60000) - rig.time);
        const auto dubOff = rig.tap (0);
        check (rig.track (0).state == TrackState::playing, "the next press ends the overdub");
        rig.runSeconds (7.0);

        const auto layer1 = [&] (juce::int64 t)        // what the overdub added, by position in the loop
        {
            const auto played = dubOn + ((t - dubOn) % length);
            return played >= dubOn + 400 && played < dubOff - 400 ? f (played) : 0.0f;
        };
        const auto base = [&] (juce::int64 t) { return rig.loop (6, start, length, t); };

        auto from = rig.time - length - 500;
        const auto inside = [&] (juce::int64 t, juce::int64 a, juce::int64 b)   // away from the loop point and the overdub's own edges
        {
            const auto p = (t - start) % length, pa = (a - start) % length, pb = (b - start) % length;
            return p > 600 && p < length - 600 && std::abs (p - pa) > 800 && std::abs (p - pb) > 800;
        };
        const auto worstInside = [&] (juce::int64 a, juce::int64 b, const std::function<float (juce::int64)>& expected)
        {
            float w = 0.0f;
            for (auto t = from; t < from + length; ++t)
                if (inside (t, a, b))
                    w = juce::jmax (w, std::abs (rig.heard[(size_t) t] - expected (t)));
            return w;
        };

        check (worstInside (dubOn, dubOff, [&] (juce::int64 t) { return base (t) + layer1 (t); }) < exact,
               "the overdub sits exactly where it was played, including the half second before it was confirmed");

        // Hold to undo. The press that begins the hold must not record anything.
        rig.hold (0);
        check (rig.track (0).state == TrackState::playing && rig.track (0).overdubUndone, "holding the switch for 2 seconds undoes the overdub and stays playing");
        check (rig.count (LoopLogEntry::Kind::undo, 0) == 1, "one undo");
        rig.runSeconds (5.0);
        from = rig.time - 2 * length;
        check (rig.worst (from, from + length - 600, [&] (juce::int64 t) { const auto p = (t - start) % length; return p > 600 && p < length - 600 ? base (t) : rig.heard[(size_t) t]; }) < exact,
               "after the undo only the first recording is heard, and the hold itself added nothing");

        rig.hold (0);
        check (! rig.track (0).overdubUndone && rig.count (LoopLogEntry::Kind::redo, 0) == 1, "holding again brings the overdub back (redo)");
        rig.runSeconds (5.0);
        from = rig.time - 2 * length;
        check (worstInside (dubOn, dubOff, [&] (juce::int64 t) { return base (t) + layer1 (t); }) < exact, "and it is back exactly as it was");

        // A second overdub makes the first one permanent; undo then takes off only the second.
        rig.run (length - ((rig.time - start) % length) + 30000);
        const auto dub2On = rig.tap (0);
        rig.runSeconds (0.9);
        const auto dub2Off = rig.tap (0);
        rig.runSeconds (5.0);
        const auto layer2 = [&] (juce::int64 t)
        {
            const auto played = dub2On + ((t - dub2On) % length);
            return played >= dub2On + 400 && played < dub2Off - 400 ? f (played) : 0.0f;
        };
        const auto worstInside2 = [&] (const std::function<float (juce::int64)>& expected)
        {
            float w = 0.0f;
            for (auto t = from; t < from + length; ++t)
                if (inside (t, dubOn, dubOff) && inside (t, dub2On, dub2Off))
                    w = juce::jmax (w, std::abs (rig.heard[(size_t) t] - expected (t)));
            return w;
        };
        from = rig.time - 2 * length;
        check (worstInside2 ([&] (juce::int64 t) { return base (t) + layer1 (t) + layer2 (t); }) < exact, "a second overdub is added on top of the first");
        rig.hold (0);
        rig.runSeconds (5.0);
        from = rig.time - 2 * length;
        check (worstInside2 ([&] (juce::int64 t) { return base (t) + layer1 (t); }) < exact, "undo now takes off only the second overdub");

        // Double-press to stop: the first press of the pair must not leave an overdub behind.
        const auto undosBefore = rig.count (LoopLogEntry::Kind::undo, 0);
        rig.hold (0);                                   // redo, so the state is known
        rig.doubleTap (0);
        check (rig.track (0).state == TrackState::stopped, "a double-press stops the track");
        check (rig.count (LoopLogEntry::Kind::overdubCancelled, 0) == 1 && ! rig.looper.snapshot().running, "and the overdub its first press began is taken back");
        rig.runSeconds (1.0);
        check (rig.worst (rig.time - 20000, rig.time, [] (juce::int64) { return 0.0f; }) < exact, "a stopped track is silent");
        juce::ignoreUnused (undosBefore);

        // Hold on a stopped track clears it (REC/PLAY4).
        rig.hold (0);
        check (rig.track (0).state == TrackState::empty && ! rig.looper.snapshot().tempoKnown, "holding a stopped track's switch clears it, and with every track empty the tempo is forgotten");
    }

    // =========================================================================
    // Stop and start again from the top; all start/stop; undo of a whole recording
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 256, 150, 250, "Standard layout");
        auto& rig = *rigOwner;
        const auto f = [&] (juce::int64 t) { return rig.instrument (t, 6); };
        const auto start = rig.tap (0);
        rig.run (192000 - (rig.time - start));
        rig.tap (0);
        const auto length = rig.length (0);
        rig.runSeconds (3.0);

        rig.run (length / 3 + 4321);                    // somewhere in the middle of a bar
        const auto trackStop = rig.tap (1);             // switch 2: track 1 stop
        check (rig.track (0).state == TrackState::stopped && ! rig.looper.snapshot().running && rig.looper.snapshot().tempoKnown,
               "stop stops the track; the tempo is kept");
        rig.runSeconds (1.0);
        check (rig.worst (trackStop + 250 + 600, rig.time, [] (juce::int64) { return 0.0f; }) < exact,
               "a track's stop switch is immediate by default: silent within a few milliseconds, not at the end of the loop");

        for (int i = 0; i < numBuiltInSongs(); ++i)
            if (builtInSong (i).rcMemory == 0)
                for (const auto& tr : builtInSong (i).track)
                    check (tr.stopMode == StopMode::immediate, "every layout that is not copied from an RC-600 memory stops its tracks immediately");
        const auto again = rig.tap (0);
        check (rig.track (0).state == TrackState::playing, "rec/play on a stopped track plays it");
        rig.runSeconds (5.0);
        check (rig.worst (again + 250 + 200, again + length - 500, [&] (juce::int64 t) { return f (start + (t - again)); }) < exact,
               "started with everything stopped, the loop plays from its beginning");

        // All start/stop, the way Tom uses it: everything stops the moment it is pressed, wherever
        // in the bar that is, and the next press starts every track from beat 1 straight away.
        rig.run (length / 3 + 12345);                   // somewhere in the middle of a bar
        const auto allStop = rig.tap (8);               // switch 9: all stop
        check (rig.track (0).state == TrackState::stopped && ! rig.looper.snapshot().running, "all start/stop stops everything");
        rig.runSeconds (0.7);
        check (rig.worst (allStop + 250 + 600, rig.time, [] (juce::int64) { return 0.0f; }) < exact,
               "all stop is immediate: silent within a few milliseconds, not at the end of the bar");
        const auto allStart = rig.tap (8);
        check (rig.track (0).state == TrackState::playing, "and starts everything again");
        rig.runSeconds (5.0);
        check (rig.worst (allStart + 250 + 200, allStart + length - 500, [&] (juce::int64 t) { return f (start + (t - allStart)); }) < exact,
               "all start does not wait for a bar line: every loop plays from beat 1 from the press");

        rig.tap (7);                                    // switch 8: undo/redo on the current track
        check (rig.track (0).state == TrackState::empty && ! rig.looper.snapshot().tempoKnown,
               "undo with no overdub deletes the recording: the track is empty and the next first loop sets a new tempo");
        rig.runSeconds (1.0);
        check (rig.worst (rig.time - 20000, rig.time, [] (juce::int64) { return 0.0f; }) < exact, "and it is silent");
        rig.tap (0);
        rig.runSeconds (1.5);
        rig.tap (0);
        check (rig.track (0).state == TrackState::playing, "a new loop can be recorded straight after");

        rig.tap (1);
        rig.hold (1);                                   // switch 2 held: clear (STOP4)
        check (rig.track (0).state == TrackState::empty, "holding the stop switch clears the track");
    }

    // =========================================================================
    // Tom's song test of 23 Nov 2026
    // =========================================================================
    {
        // One recording at a time: pressing another track finishes the one being recorded and plays it.
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dirty Slap");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);                 // track 1 records
        rig.run (192000 - (rig.time - start));
        rig.tap (2);                                    // switch 3 = track 2 rec/play, pressed while track 1 is still recording
        const auto bar = rig.bar();
        check (rig.track (0).state == TrackState::playing && rig.length (0) == 192000 && bar == 192000,
               "pressing track 2 while track 1 records finishes track 1 there and plays it");
        check (rig.track (1).state == TrackState::recording, "and track 2 records from that same moment");
        rig.run ((start + 3 * bar - 4992) - rig.time);
        rig.tap (4);                                    // switch 5 = track 3: track 2 finishes on the bar
        rig.run ((start + 3 * bar + 6400) - rig.time);
        check (rig.track (1).state == TrackState::playing && rig.length (1) == 2 * bar && rig.track (2).state == TrackState::recording,
               "pressing track 3 while track 2 records finishes track 2 on the bar and track 3 records");
        rig.tap (7);                                    // undo: the last recording is track 3, still being recorded
        check (rig.track (2).state == TrackState::empty && rig.track (1).state == TrackState::playing, "undo while a first take is recording leaves that track empty");
        rig.runSeconds (13.0);
        const auto from = start + 5 * bar, t2Start = start + bar;
        check (rig.worst (from, from + 4 * bar,
                          [&] (juce::int64 t) { return rig.loop (6, start, bar, t) + rig.loop (8, t2Start, 2 * bar, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, bar, t) || rig.nearJoin (t2Start, 2 * bar, t); }) < exact,
               "both loops play back exactly as played");

        // Undo follows the last recording, not the last switch pressed.
        rig.tap (0);                                    // overdub on track 1
        rig.runSeconds (1.5);
        rig.tap (0);
        check (rig.track (0).hasOverdub && ! rig.track (0).overdubUndone, "an overdub is laid on track 1");
        rig.tap (3);                                    // switch 4: track 2 stop (the last switch pressed is now a track 2 switch)
        rig.runSeconds (0.5);
        rig.tap (7);
        check (rig.track (0).overdubUndone && rig.track (1).hasAudio, "undo removes the overdub on track 1, though a track 2 switch was pressed since");

        // All start: every track from its own first note, though track 2 was recorded a bar into the count.
        rig.runSeconds (0.5);
        rig.tap (8);
        rig.runSeconds (0.7);
        const auto allStart = rig.tap (8);
        rig.runSeconds (9.0);
        const auto heardFrom = allStart + rig.delayOut;
        check (rig.worst (heardFrom + 4000, heardFrom + 4 * bar,
                          [&] (juce::int64 t) { return rig.instrument (start + rig.delayOut + Rig::mod (t - heardFrom, bar), 6)
                                                         + rig.instrument (t2Start + rig.delayOut + Rig::mod (t - heardFrom, 2 * bar), 8); },
                          [&] (juce::int64 t) { return Rig::mod (t - heardFrom, bar) >= bar - 800 || Rig::mod (t - heardFrom, bar) < 4000; }) < exact,
               "all start plays every track from its own first note");
    }

    {
        // Throw Your Arms: track 3 goes into record each time track 1 plays.
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Throw Arms");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (192000 - (rig.time - start));
        rig.tap (0);
        check (rig.track (0).state == TrackState::playing && rig.track (2).state == TrackState::recording, "Throw Arms: when track 1 plays, track 3 starts recording");
        rig.runSeconds (1.0);
        rig.tap (7);
        check (rig.track (0).state == TrackState::playing && rig.track (2).state == TrackState::empty, "Throw Arms: undo sets track 3 back to empty and track 1 plays on");
        rig.runSeconds (1.0);
        rig.tap (1);                                    // switch 2: track 1 stop
        check (rig.track (0).state == TrackState::stopped && rig.track (2).state == TrackState::empty, "Throw Arms: stopping track 1 leaves track 3 empty");
        rig.runSeconds (1.0);
        rig.tap (0);
        check (rig.track (0).state == TrackState::playing && rig.track (2).state == TrackState::recording, "Throw Arms: playing track 1 again starts track 3 recording again");
        rig.runSeconds (1.0);
        rig.tap (1);
        check (rig.track (0).state == TrackState::stopped && rig.track (2).state == TrackState::empty, "Throw Arms: stopping track 1 while track 3 records throws that take away");
    }

    {
        // Kiss Me: switch 5 records track 5 and brings track 3 in under it, from track 3's first bar.
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Kiss Me");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);                 // track 1: one bar of 2 s
        rig.run (192000 - (rig.time - start));
        rig.tap (0);
        const auto bar = rig.bar();
        rig.run ((start + 2 * bar - 4992) - rig.time);
        rig.tap (2);                                    // track 3 (verse guitar): one bar, from bar 3
        const auto t3Start = start + 2 * bar;
        rig.run ((start + 3 * bar - 4992) - rig.time);
        rig.tap (2);
        rig.run ((start + 4 * bar - 4992) - rig.time);
        rig.tap (3);                                    // switch 4: track 4 records; tracks 3 and 1 stop
        rig.run ((start + 6 * bar - 4992) - rig.time);
        rig.tap (3);                                    // track 4 closes (2 bars) and plays; the same switch starts track 1 again
        rig.run ((start + 7 * bar - 40000) - rig.time);
        rig.tap (4);                                    // switch 5, a little before the bar line: track 5 records, track 3 plays, track 4 stops
        rig.runSeconds (7.0);
        check (bar == 192000 && rig.track (4).state == TrackState::recording && rig.track (2).state == TrackState::playing
                 && rig.track (3).state == TrackState::stopped && rig.track (0).state == TrackState::playing,
               "Kiss Me: switch 5 records track 5, plays track 3 and stops track 4");
        const auto top = start + 7 * bar + rig.delayOut;
        check (rig.worst (top, top + 2 * bar,
                          [&] (juce::int64 t) { return rig.instrument (t3Start + rig.delayOut + Rig::mod (t - top, bar), 6) + rig.loop (6, start, bar, t); },
                          [&] (juce::int64 t) { return Rig::mod (t - top, bar) >= bar - 800 || rig.nearJoin (start, bar, t); }) < exact,
               "Kiss Me: track 3 comes in from its first bar on the bar line where track 5 starts recording");
    }

    {
        // Dancing in the Moonlight: CTL3 plays tracks 4, 5 and 6. Play on an empty track records (the RC-600's rule).
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dancing Moon");
        auto& rig = *rigOwner;
        const auto start = rig.tap (3);                 // track 4: one bar of 2 s
        rig.run (192000 - (rig.time - start));
        rig.tap (3);
        const auto bar = rig.bar();
        rig.run ((start + 2 * bar - 4992) - rig.time);
        rig.tap (4);                                    // track 5: one bar
        rig.run ((start + 3 * bar - 4992) - rig.time);
        rig.tap (4);
        rig.run ((start + 4 * bar + 30016) - rig.time);
        rig.tap (8);                                    // all stop
        rig.runSeconds (1.0);
        check (rig.track (3).state == TrackState::stopped && rig.track (4).state == TrackState::stopped && rig.track (5).state == TrackState::empty,
               "Dancing Moon: tracks 4 and 5 are recorded and stopped, track 6 is empty");
        rig.tap (9);                                    // CTL3
        check (rig.track (3).state == TrackState::playing && rig.track (4).state == TrackState::playing && rig.track (5).state == TrackState::recording,
               "Dancing Moon: CTL3 plays tracks 4 and 5 and starts recording on the empty track 6");
        rig.runSeconds (3.0);
        rig.tap (9);
        rig.runSeconds (2.5);
        check (rig.track (3).state == TrackState::stopped && rig.track (4).state == TrackState::stopped && rig.track (5).state == TrackState::stopped && rig.track (5).hasAudio,
               "Dancing Moon: CTL3 again stops all three, and track 6 keeps what was recorded");
    }

    {
        // A switch the effects took (1 Dec 2026): Tom's combo on CTL3 did nothing, because CTL3 also switched
        // an effect and the looper never heard it. Now the looper hears such a press as "links only": the
        // combo fires, and the switch's own looper action still stays away.
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 384, 448, "Dancing Moon");
        auto& rig = *rigOwner;
        const auto start = rig.tap (3);
        rig.run (192000 - (rig.time - start));
        rig.tap (3);
        const auto bar = rig.bar();
        rig.run ((start + 2 * bar - 4992) - rig.time);
        rig.tap (4);
        rig.run ((start + 3 * bar - 4992) - rig.time);
        rig.tap (4);
        rig.run ((start + 4 * bar + 30016) - rig.time);
        rig.tap (8);
        rig.runSeconds (1.0);

        const auto linksOnly = [&] (int sw)
        {
            PedalEvent e;
            e.kind = PedalEvent::Kind::down;
            e.sw = sw;
            e.linksOnly = true;
            rig.looper.pedal (e);
            rig.run (rig.block * 8);
            e.kind = PedalEvent::Kind::up;
            rig.looper.pedal (e);       // ignored: only the press counts
            rig.run (rig.block);
        };

        linksOnly (3);                  // switch 4 has its own action (track 4) and no links: nothing happens
        check (rig.track (3).state == TrackState::stopped && rig.track (4).state == TrackState::stopped && rig.track (5).state == TrackState::empty,
               "a switch the effects took does not do its own looper action");
        linksOnly (9);                  // CTL3's links
        check (rig.track (3).state == TrackState::playing && rig.track (4).state == TrackState::playing && rig.track (5).state == TrackState::recording,
               "a switch the effects took still fires its combo: CTL3 plays tracks 4 and 5 and records track 6");
    }

    {
        const auto zombie = selfTestSong ("Zombie");
        check (decodeRcFunction (218).push == LoopAction::playStop && decodeRcFunction (218).track == 1
                 && describeSong (zombie).contains ("Switch 6: T2 play/stop"),
               "Zombie: switch 6 is track 2 play/stop (RC-600 function 218)");
    }

    // =========================================================================
    // Linked actions (Dreams) and stopping at the end of the loop (the "loop-end stops" fixture, once Songbird)
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Dreams");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));
        rig.tap (0);                                    // T1: 1 bar
        rig.runSeconds (0.6);

        const auto record = [&] (int sw)
        {
            rig.tap (sw);
            rig.run (rig.bar() - ((rig.time - start) % rig.bar()) + rig.bar() / 2);
            rig.tap (sw);
            rig.run (rig.bar());
        };

        record (3);                                     // switch 4 = track 4 (and, linked: stops tracks 3, 1, 6 and 5)
        check (rig.track (3).state == TrackState::playing, "Dreams: track 4 records and plays from switch 4");
        check (rig.track (0).state == TrackState::stopped, "Dreams: switch 4 also stops track 1 (linked action)");

        rig.tap (2);                                    // switch 3 = track 3 rec (linked: stops track 4, toggles track 1)
        check (rig.track (3).state == TrackState::stopped && rig.track (0).state == TrackState::playing,
               "Dreams: switch 3 also stops track 4 and starts track 1 again (linked actions)");
        check (rig.track (2).state == TrackState::armed || rig.track (2).state == TrackState::recording || rig.track (2).state == TrackState::closing, "Dreams: and its own track 3 goes into record");
    }

    // ---- the saved tempo as a guide: it says how many bars the first loop was ----
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Dreams");      // saved at 120.6 BPM, track 1 has no preset length
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (64 * 4600 - (rig.time - start));       // 6.13 s: three bars played a touch fast, at 117.4 BPM
        rig.tap (0);
        check (std::abs (rig.track (0).bars - 3.0) < 1.0e-9 && std::abs (rig.looper.snapshot().bpm - 117.4) < 0.1,
               "with a saved tempo of 120.6, a 6.13 s first loop is 3 bars at 117.4 BPM, not 2 bars at half speed or 4");
    }

    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Fixture: slow tempo");    // saved at 88.2 BPM
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (64 * 4000 - (rig.time - start));           // 5.33 s: two bars at 90 BPM
        rig.tap (0);
        check (std::abs (rig.track (0).bars - 2.0) < 1.0e-9 && std::abs (rig.looper.snapshot().bpm - 90.0) < 0.1,
               "a 2-bar first loop comes out at the song's real tempo (90 BPM), not half of it");
    }

    {
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Fixture: loop-end stops");
        auto& rig = *rigOwner;
        const juce::int64 bar = 48000;
        const auto start = rig.tap (0);
        rig.run (bar - (rig.time - start));
        rig.tap (0);                                    // track 1: 1 preset bar, sets the tempo
        check (rig.bar() == bar, "loop-end stops: track 1's single preset bar sets the tempo");

        rig.runSeconds (0.25);
        rig.tap (2);                                    // track 3: 17 preset bars, stops at the end of its loop
        rig.run ((start + 2 * bar + 64) - rig.time);
        check (rig.track (2).state == TrackState::recording, "loop-end stops: track 3 starts on the bar");
        rig.run ((start + 19 * bar + 64) - rig.time);
        check (rig.track (2).state == TrackState::playing && rig.length (2) == 17 * bar, "loop-end stops: and closes itself after 17 bars");

        rig.runSeconds (3.0);
        rig.doubleTap (2);                              // double-press = stop; this track's stop mode is "end of the loop"
        check (rig.track (2).state == TrackState::stopping, "loop-end stops: stop on track 3 waits for the end of its loop");
        rig.run ((start + 36 * bar - 9600) - rig.time);
        check (rig.track (2).state == TrackState::stopping, "still playing just before the loop ends");
        rig.run (9600 + 640);
        check (rig.track (2).state == TrackState::stopped, "and stopped at the loop's end");
    }

    // =========================================================================
    // Five minutes: no drift
    // =========================================================================
    {
        auto rigOwner = std::make_unique<Rig> (96000.0, 64, 300, 594, "Standard layout");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (64 * 5777 - (rig.time - start));       // an awkward length: 3.851 s
        rig.tap (0);
        const auto length = rig.length (0);
        const auto bar = rig.bar();

        rig.runSeconds (0.3);                           // clear of the late-press allowance after the bar line
        rig.tap (2);
        rig.run (bar - ((rig.time - start) % bar) + bar - 4800);
        rig.tap (2);
        rig.runSeconds (300.0);

        const auto t2 = start + length + bar;
        const auto from = (juce::int64) rig.heard.size() - 2 * length;
        check (rig.length (1) == bar, "the second track is 1 bar");
        check (rig.worst (from, from + length, [&] (juce::int64 t) { return rig.loop (6, start, length, t) + rig.loop (8, t2, bar, t); },
                          [&] (juce::int64 t) { return rig.nearJoin (start, length, t) || rig.nearJoin (t2, bar, t); }) < exact,
               "after 5 minutes at 96 kHz both loops are still exact to the sample: no drift");
    }

    // =========================================================================
    // The next song while loops play (Tom, 18 Dec 2026, the RC-600 way): every loop plays on in step and all
    // stop together at the end of the longest one, with the ordinary stop fade ending on that sample.
    // =========================================================================
    for (const int blockSize : { 32, 64, 256 })
    {
        auto rigOwner = std::make_unique<Rig> (48000.0, blockSize, 150, 250, "Standard layout");
        auto& rig = *rigOwner;
        const auto start = rig.tap (0);
        rig.run (96000 - (rig.time - start));           // 2 s: track 1 is one bar at 120 BPM
        rig.tap (0);
        const auto bar = rig.bar();

        rig.runSeconds (0.3);
        rig.tap (2);                                    // track 2, two bars long
        rig.run (2 * bar - ((rig.time - start) % bar) + bar - 4800);
        rig.tap (2);
        rig.runSeconds (1.7);

        const auto longest = juce::jmax (rig.length (0), rig.length (1));
        check (rig.track (0).state == TrackState::playing && rig.track (1).state == TrackState::playing && rig.length (1) > rig.length (0),
               "the next song: two loops of different lengths are playing (block " + juce::String (blockSize) + ")");

        const int longTrack = rig.length (1) >= rig.length (0) ? 1 : 0;
        const auto positionBefore = (double) rig.track (longTrack).position;
        const auto askedAt = rig.time;
        rig.log.clear();
        rig.looper.endAtLongestLoop();
        rig.run (blockSize);

        check (rig.track (0).state == TrackState::stopping && rig.track (1).state == TrackState::stopping,
               "the next song: both loops are told to stop, and both play on meanwhile");

        rig.run (longest + 4 * blockSize);

        std::vector<juce::int64> stops;
        for (const auto& e : rig.log)
            if (e.kind == LoopLogEntry::Kind::stopped)
                stops.push_back (e.when);

        check (stops.size() == 2 && stops[0] == stops[1], "the next song: both loops stop on the same sample");

        const auto expectedEnd = askedAt + (juce::int64) std::llround ((1.0 - positionBefore) * (double) longest);
        const auto fadeEnd = stops.empty() ? (juce::int64) 0 : stops[0];   // the fade (a few ms) starts here
        check (! stops.empty() && std::abs (fadeEnd - expectedEnd) <= (juce::int64) (blockSize + 400),
               "the next song: they stop at the end of the longest loop, not at once and not a loop later");
        check (rig.track (0).state == TrackState::stopped && rig.track (1).state == TrackState::stopped, "the next song: and then all are stopped");

        float before = 0.0f, after = 0.0f;
        if (! stops.empty())
        {
            for (auto t = stops[0] - 4800; t < stops[0] - 200; ++t)
                before = juce::jmax (before, std::abs (rig.heard[(size_t) t]));
            for (auto t = stops[0] + 2000; t < (juce::int64) rig.heard.size(); ++t)
                after = juce::jmax (after, std::abs (rig.heard[(size_t) t]));
        }

        check (before > 0.01f && after == 0.0f, "the next song: the loops are heard right up to the stop and silent after it");

        rig.looper.endAtLongestLoop();                  // nothing going: asking again does nothing
        rig.run (blockSize * 4);
        check (rig.track (0).state == TrackState::stopped && rig.track (1).state == TrackState::stopped, "the next song: asking with nothing going changes nothing");
    }

    // =========================================================================
    // Loops in stereo (28 Dec 2026, step two of "stereo from a chain"; Looper::setSides)
    // =========================================================================
    // A stereo effect in a chain hands on a side signal beside the chain's own sound. Every lane keeps a hidden side lane
    // for it, written and played by the very code that does the lane. So: handed the SAME signal as its loop, the stereo
    // part must come back exactly as the loop does, sample for sample, through a recording, an overdub, the loop going
    // round and a clear's fade. Handed none, no side bus is ever touched, and the loop is the same samples either way.
    {
        constexpr double rate = 48000.0;
        constexpr int blockSize = 64, socket = 5;       // the looper's own vocal socket

        struct Run
        {
            std::vector<float> loop, side;      // what the mixer was played, block after block
            juce::int64 played = 0, wrong = 0;  // blocks a side bus was played into; samples where it was not the loop
            bool overdubbed = false, touchedUnasked = false;
            int wideSeen = 0;
        };

        // sideFrom, sideTo: the stretch (in blocks) in which the side signal is there; it is the loop's own input then.
        const auto play = [&] (juce::int64 sideFrom, juce::int64 sideTo)
        {
            Run r;
            auto looper = std::make_unique<Looper>();
            looper->prepare (rate, 10.0);

            SongSetup song;
            juce::String ("Stereo loop").copyToUTF8 (song.name, sizeof (song.name));
            song.quantise = false;
            song.track[0].rcInputs = rcMic1;
            song.bank[0][0] = 1;        // T1 REC/PLAY
            looper->setSong (song);

            std::vector<float> in ((size_t) blockSize), bus ((size_t) blockSize), sideBus ((size_t) blockSize, 99.0f), stray ((size_t) blockSize);
            std::array<const float*, 16> ins {}, sides {};
            std::array<float*, 16> buses {}, sideBuses {};
            std::array<float*, numLoopOutputs> outs {};
            ins[socket] = in.data();
            buses[socket] = bus.data();
            sideBuses[socket] = sideBus.data();
            juce::int64 block = 0, time = 0;

            const auto run = [&] (int blocks)
            {
                for (int b = 0; b < blocks; ++b, ++block, time += blockSize)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        auto x = (juce::uint64) (time + i + 1000003) * 0x9E3779B97F4A7C15ull;
                        x ^= x >> 31;  x *= 0x94D049BB133111EBull;  x ^= x >> 29;
                        in[(size_t) i] = (float) ((double) (x >> 40) / (double) (1 << 24) - 0.5) * 0.25f;
                    }

                    std::fill (bus.begin(), bus.end(), 0.0f);
                    std::fill (stray.begin(), stray.end(), 0.0f);
                    std::fill (sideBus.begin(), sideBus.end(), 99.0f);      // the looper must clear a bus it plays into, and leave any other alone
                    sides[socket] = block >= sideFrom && block < sideTo ? in.data() : nullptr;

                    looper->setLaneBuses (buses.data(), 16, stray.data());
                    looper->setSides (sides.data(), 16, sideBuses.data(), 16);
                    looper->process (ins.data(), 16, outs.data(), blockSize);

                    const bool sidePlayed = (looper->sideBusesPlayed() >> socket & 1u) != 0;
                    r.loop.insert (r.loop.end(), bus.begin(), bus.end());

                    if (sidePlayed)
                    {
                        ++r.played;
                        r.side.insert (r.side.end(), sideBus.begin(), sideBus.end());
                        for (int i = 0; i < blockSize; ++i)
                            r.wrong += sideBus[(size_t) i] != bus[(size_t) i] ? 1 : 0;
                    }
                    else
                    {
                        r.side.insert (r.side.end(), (size_t) blockSize, 0.0f);
                        for (int i = 0; i < blockSize; ++i)
                            r.touchedUnasked = r.touchedUnasked || sideBus[(size_t) i] != 99.0f;
                    }

                    const auto view = looper->snapshot().track[0];
                    r.overdubbed = r.overdubbed || view.hasOverdub;
                    r.wideSeen |= view.wide;
                }
            };

            const auto tap = [&]
            {
                PedalEvent e;
                e.kind = PedalEvent::Kind::down;
                e.sw = 0;
                looper->pedal (e);
                run (8);
                e.kind = PedalEvent::Kind::up;
                looper->pedal (e);
                run (1);
            };

            run (40);
            tap();          // record
            run (700);
            tap();          // play
            run (900);
            tap();          // overdub
            run (500);
            tap();          // play
            run (1500);
            looper->clearAll();
            run (60);       // the cleared loop's last few milliseconds fade away
            return r;
        };

        const auto never = play (0, 0);
        const auto always = play (0, 1000000);
        const auto dubOnly = play (1300, 1000000);      // the side signal comes in after the first loop is closed

        float loud = 0.0f;
        for (const auto v : always.loop)
            loud = juce::jmax (loud, std::abs (v));

        check (loud > 0.05f && always.overdubbed && always.played > 2000 && always.wrong == 0 && ! always.touchedUnasked && always.wideSeen == 1,
               "loops in stereo: handed the very signal its loop is recorded from, a loop's stereo part comes back exactly as the loop does, sample for sample, through the recording, an overdub, the loop going round and a clear's fade ("
               + juce::String (always.played) + " blocks played, " + juce::String (always.wrong) + " samples apart" + (always.overdubbed ? "" : ", NO overdub was made") + ")");

        check (never.played == 0 && ! never.touchedUnasked && never.wideSeen == 0 && never.loop == always.loop && dubOnly.loop == always.loop,
               "loops in stereo: with no stereo part handed over no side bus is touched and the track says it holds none, and the loop itself is the same samples with a stereo part beside it, with none, or with one in the overdub only");

        // A stereo part that arrives with the overdub: nothing is played for the first loop, and after the overdub what is
        // played is the overdub alone (the first loop was recorded with none).
        juce::int64 firstPlayed = -1;
        float sideLoud = 0.0f, bothLoud = 0.0f;
        for (size_t i = 0; i < dubOnly.side.size(); ++i)
        {
            if (dubOnly.side[i] != 0.0f && firstPlayed < 0)
                firstPlayed = (juce::int64) i / blockSize;
            sideLoud = juce::jmax (sideLoud, std::abs (dubOnly.side[i]));
            bothLoud = juce::jmax (bothLoud, std::abs (dubOnly.loop[i]));
        }

        check (firstPlayed >= 1650 && dubOnly.wideSeen == 1 && sideLoud > 0.05f && sideLoud < bothLoud * 0.9f && ! dubOnly.touchedUnasked,
               "loops in stereo: a stereo part that comes in with an overdub is kept with that layer only: nothing of it plays before the overdub (first heard in block "
               + juce::String (firstPlayed) + "), and after it the stereo part is the overdub alone (peak " + juce::String (sideLoud, 3) + " beside the loop's " + juce::String (bothLoud, 3) + ")");
    }

    // =========================================================================
    // A stem for every loop and overdub (29 Dec 2026; Looper::setLayerStems, src/LayerStems.h)
    // =========================================================================
    // While a store is lent, every overdub folded into its loop is also kept by itself and every layer is played onto an
    // output of its own. So: the loop itself must be the very samples it is without any of it; the layers must add up to
    // the loop at every sample, through overdubs, the loop going round and a clear's fade; and each layer must hold its
    // own playing and nobody else's. Each stretch of the playing here is a tone of its own pitch, so a layer can be told.
    {
        constexpr double rate = 48000.0;
        constexpr int blockSize = 64, socket = 5;
        const std::array<double, 4> pitch { 220.0, 550.0, 1300.0, 2900.0 };

        struct Run
        {
            std::vector<float> loop;                                    // what the mixer was played
            std::vector<float> layersSum;                               // every layer output added together
            std::array<std::vector<float>, numLayerOuts> layer;         // what each layer output was played
            double worstSum = 0.0;                                      // the furthest the layers were from the loop
            std::array<LayerStems::Who, numLayerOuts> who;
            int merged = 0, lost = 0, outsPlayed = 0;
            bool freed = false;
        };

        // mode 0: no layer stems at all; 1: handed over but no pass begun; 2: a pass with plenty of memory;
        // 3: a pass with memory for the first overdub only; 4: a raw pass (the layers are the raw socket's);
        // 5: none of it, and the looper is played the raw socket itself (what the raw layers must add up to).
        const auto play = [&] (int mode)
        {
            Run r;
            auto looper = std::make_unique<Looper>();
            looper->prepare (rate, 10.0);
            LayerStems stems;
            stems.prepare (blockSize);

            SongSetup song;
            juce::String ("Layers").copyToUTF8 (song.name, sizeof (song.name));
            song.quantise = false;
            song.track[0].rcInputs = rcMic1;
            song.bank[0][0] = 1;        // T1 REC/PLAY
            looper->setSong (song);

            std::vector<float> in ((size_t) blockSize), rawIn ((size_t) blockSize), bus ((size_t) blockSize), stray ((size_t) blockSize);
            std::array<const float*, 16> ins {}, raws {};
            raws[socket] = rawIn.data();
            std::array<float*, 16> buses {};
            std::array<float*, numLoopOutputs> outs {};
            ins[socket] = in.data();
            buses[socket] = bus.data();
            juce::int64 time = 0;
            int stage = 0;

            const auto run = [&] (int blocks)
            {
                for (int b = 0; b < blocks; ++b, time += blockSize)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        in[(size_t) i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * pitch[(size_t) stage] * (double) (time + i) / rate);
                        rawIn[(size_t) i] = 0.15f * (float) std::sin (juce::MathConstants<double>::twoPi * 1.37 * pitch[(size_t) stage] * (double) (time + i) / rate);
                    }

                    if (mode == 5)
                        in = rawIn;

                    std::fill (bus.begin(), bus.end(), 0.0f);
                    std::fill (stray.begin(), stray.end(), 0.0f);
                    looper->setLaneBuses (buses.data(), 16, stray.data());
                    looper->setLayerStems (mode == 0 || mode == 5 ? nullptr : &stems);
                    looper->setRawInputs (raws.data(), 16);
                    looper->process (ins.data(), 16, outs.data(), blockSize);
                    r.loop.insert (r.loop.end(), bus.begin(), bus.end());

                    for (int i = 0; i < blockSize; ++i)
                    {
                        double sum = 0.0;
                        for (int o = 0; o < numLayerOuts; ++o)
                            if (const auto* played = stems.played (o))
                                sum += played[i];
                        if (mode == 2 || mode == 3)
                            r.worstSum = juce::jmax (r.worstSum, std::abs (sum - (double) bus[(size_t) i]));
                        r.layersSum.push_back ((float) sum);
                    }

                    for (int o = 0; o < numLayerOuts; ++o)
                    {
                        const auto* played = mode == 0 || mode == 5 ? nullptr : stems.played (o);
                        if (played != nullptr)  r.layer[(size_t) o].insert (r.layer[(size_t) o].end(), played, played + blockSize);
                        else                    r.layer[(size_t) o].insert (r.layer[(size_t) o].end(), (size_t) blockSize, 0.0f);
                    }
                }
            };

            const auto tap = [&]
            {
                PedalEvent e;
                e.kind = PedalEvent::Kind::down;
                e.sw = 0;
                looper->pedal (e);
                run (8);
                e.kind = PedalEvent::Kind::up;
                looper->pedal (e);
                run (1);
            };

            if (mode >= 2 && mode != 5)
                stems.begin (rate, mode == 3 ? 2.0 : 60.0, mode == 4);     // the loop is just under a second: two seconds hold the first recording and one overdub

            run (40);
            tap();          // record (the first pitch)
            run (700);
            tap();          // play
            run (300);

            for (int dub = 1; dub <= 3; ++dub)
            {
                stage = dub;
                run (100);
                tap();      // overdub, in its own pitch
                run (500);
                tap();      // play
                run (900);
            }

            looper->clearAll();
            run (60);       // the cleared loop's last few milliseconds fade away

            for (int o = 0; o < numLayerOuts; ++o)
            {
                r.who[(size_t) o] = stems.who (o);
                r.outsPlayed += r.who[(size_t) o].used() ? 1 : 0;
            }

            r.merged = stems.mergedLayers();
            r.lost = stems.lostLayers();

            // The pass ends: the looper says it has let go of the memory before it is freed.
            stems.end();
            run (2);
            stems.tidy();
            r.freed = ! stems.isOn();
            return r;
        };

        const auto none = play (0), idle = play (1), kept = play (2), tight = play (3);

        float loud = 0.0f;
        for (const auto v : none.loop)
            loud = juce::jmax (loud, std::abs (v));

        check (loud > 0.3f && idle.loop == none.loop && kept.loop == none.loop && tight.loop == none.loop,
               "a stem for every loop: the loop itself is the same samples with every layer kept apart, with too little memory to keep them all, with no pass begun and with none of it there (peak " + juce::String (loud, 3) + ")");

        check (idle.outsPlayed == 0 && kept.outsPlayed == 4 && kept.merged == 0 && kept.lost == 0 && kept.worstSum < 2.0e-6 && kept.freed,
               "a stem for every loop: a first recording and three overdubs come out as four layers that add up to the loop at every sample, through the overdubs, the loop going round and a clear's fade ("
               + juce::String (kept.outsPlayed) + " layers, furthest from the loop " + juce::String (kept.worstSum, 9) + "); with no pass begun nothing is played");

        // Each layer holds its own pitch and none of the others' (measured over the last second before the clear).
        const auto strength = [&] (const std::vector<float>& x, double hz)
        {
            const auto end = (juce::int64) x.size() - 80 * blockSize, start = end - (juce::int64) rate;
            double a = 0.0, b = 0.0;

            for (auto i = start; i < end; ++i)
            {
                const double w = juce::MathConstants<double>::twoPi * hz * (double) i / rate;
                a += x[(size_t) i] * std::sin (w);
                b += x[(size_t) i] * std::cos (w);
            }

            return 2.0 * std::sqrt (a * a + b * b) / rate;
        };

        bool apart = true, named = true;
        juce::String heard;

        for (int o = 0; o < 4; ++o)
        {
            const auto& who = kept.who[(size_t) o];
            named = named && who.track == 0 && who.socket == socket && who.layer >= 0 && who.layer < 4;

            if (! named)
                break;

            for (int p = 0; p < 4; ++p)
            {
                const double level = strength (kept.layer[(size_t) o], pitch[(size_t) p]);
                apart = apart && (p == who.layer ? level > 0.1 : level < 0.002);
                heard << (p == 0 ? (o == 0 ? "" : "; ") : " ") << juce::String (level, 3);
            }
        }

        check (named && apart, "a stem for every loop: each layer holds its own playing and none of another layer's (layer by layer, the level of each of the four pitches: " + heard + ")");

        // Too little memory: the layers that found no room are in the layer before them, nothing is lost, and the
        // layers still add up to the loop.
        check (tight.merged >= 1 && tight.lost == 0 && tight.outsPlayed >= 2 && tight.worstSum < 2.0e-6,
               "a stem for every loop: with memory for one overdub only, the later overdubs join the layer before them and the layers still add up to the loop ("
               + juce::String (tight.outsPlayed) + " layers, " + juce::String (tight.merged) + " joined, furthest " + juce::String (tight.worstSum, 9) + ")");

        // Raw stems (29 Dec 2026, Looper::setRawInputs): in a raw pass the loop is still the samples it was, and its
        // layers are the raw socket's sound: together they are what a looper played the raw socket itself plays.
        const auto raw = play (4), rawLoop = play (5);
        double rawWorst = 0.0, rawLoud = 0.0;

        for (size_t i = 0; i < raw.layersSum.size() && i < rawLoop.loop.size(); ++i)
        {
            rawWorst = juce::jmax (rawWorst, std::abs ((double) raw.layersSum[i] - (double) rawLoop.loop[i]));
            rawLoud = juce::jmax (rawLoud, std::abs ((double) rawLoop.loop[i]));
        }

        check (raw.loop == none.loop && raw.outsPlayed == 4 && raw.merged == 0 && raw.lost == 0 && rawLoud > 0.2 && rawWorst < 2.0e-6
                   && raw.layersSum.size() == rawLoop.loop.size() && raw.freed,
               "raw stems: in a raw pass the loop itself is the same samples, and its four layers are the raw socket's sound, adding up at every sample to the loop a looper played the raw socket would play ("
               + juce::String (raw.outsPlayed) + " layers, furthest " + juce::String (rawWorst, 9) + ", peak " + juce::String (rawLoud, 3) + ")");
    }

    // =========================================================================
    // Loop blocks (29 Dec 2026, LoopBlocks.h): the looper says where each loop and overdub was played
    // =========================================================================
    {
        const juce::int64 offset = 123456;
        auto rigOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Standard layout");
        auto& rig = *rigOwner;
        rig.spanClock = true;
        rig.spanOffset = offset;
        const auto in = [&] (juce::int64 looperTime) { return rig.instrument (looperTime - rig.delayIn, 6); };      // what the looper is given at its own time

        const auto start = rig.tap (0);
        rig.runSeconds (2.0);
        rig.tap (0);
        rig.runSeconds (0.5);
        const auto length = rig.length (0);

        Looper::SpanNote notes[8];
        const int first = rig.looper.takeSpans (notes, 8);
        const auto loopNote = notes[0];
        const auto anchor = loopNote.anchor - offset;

        // The loop, index by index, is what the looper was given from the anchor on.
        const auto playing = rig.time;
        rig.runSeconds (3.0);
        const float loopWorst = rig.worst (playing + 1000, playing + 1000 + length,
                                           [&] (juce::int64 t) { return in (anchor + Rig::mod (t - rig.delayOut - start, length)); },
                                           [&] (juce::int64 t) { return rig.nearJoin (start, length, t); });

        check (first == 1 && ! loopNote.overdub && loopNote.track == 0 && loopNote.length == length && loopNote.from == loopNote.anchor
                   && loopNote.to == loopNote.anchor + length && (loopNote.sockets & (1u << 6)) != 0 && loopWorst < exact,
               "loop blocks: a finished loop is noted with where it was played, in the time it was told: the loop is, sample for sample, what came in from the noted start for the noted length ("
               + juce::String (length) + " samples from " + juce::String (anchor) + ", furthest " + juce::String (loopWorst, 9) + ")");

        // An overdub: what came in between its two noted times, laid round the loop from its noted anchor.
        rig.tap (0);
        rig.runSeconds (0.9);
        rig.tap (0);
        rig.runSeconds (0.5);
        const int second = rig.looper.takeSpans (notes, 8);
        const auto dub = notes[0];
        const auto from = dub.from - offset, to = dub.to - offset, dubAnchor = dub.anchor - offset;
        const auto edge = (juce::int64) (0.012 * rig.rate);
        const auto after = rig.time;
        rig.runSeconds (3.0);
        int inDub = 0;

        const auto dubTime = [&] (juce::int64 t)        // the time of the overdub that plays at real time t, or -1
        {
            const auto index = Rig::mod (t - rig.delayOut - start, length);
            const auto at = from + Rig::mod (index - Rig::mod (from - dubAnchor, length), length);
            return at < to ? at : (juce::int64) -1;
        };

        const float dubWorst = rig.worst (after + 1000, after + 1000 + length,
                                          [&] (juce::int64 t)
                                          {
                                              const auto at = dubTime (t);
                                              inDub += at >= 0 ? 1 : 0;
                                              return in (anchor + Rig::mod (t - rig.delayOut - start, length)) + (at >= 0 ? in (at) : 0.0f);
                                          },
                                          [&] (juce::int64 t)
                                          {
                                              const auto index = Rig::mod (t - rig.delayOut - start, length);
                                              const auto at = from + Rig::mod (index - Rig::mod (from - dubAnchor, length), length);
                                              return rig.nearJoin (start, length, t) || at < from + edge || (at > to - edge && at < to + edge);
                                          });

        check (second == 1 && dub.overdub && dub.track == 0 && dub.length == length && to - from > (juce::int64) (0.7 * rig.rate) && to - from < length
                   && inDub > (int) (0.6 * rig.rate) && dubWorst < 1.0e-5f,
               "loop blocks: an overdub is noted with the two times it was open between and where it sits on the loop: the loop after it is the loop before plus what came in between those times, sample for sample ("
               + juce::String ((double) (to - from) / rig.rate, 2) + " s of overdub, furthest " + juce::String (dubWorst, 9) + ")");

        // Stopped and started again (bug check, 30 Dec 2026): the looper notes that the loop now plays from another
        // place, and the loop and its overdub then play exactly where that note says.
        rig.tap (8);                                    // all start/stop: stop
        rig.runSeconds (0.7);
        rig.tap (8);                                    // and start again, from the top
        rig.runSeconds (0.3);
        const int third = rig.looper.takeSpans (notes, 8);
        Looper::SpanNote move;
        int moves = 0;

        for (int i = 0; i < third; ++i)
            if (notes[i].moved && notes[i].track == 0)
            {
                move = notes[i];
                ++moves;
            }

        const auto shift = move.anchor - move.before;
        const auto restarted = rig.time;
        rig.runSeconds (3.0);

        const float movedWorst = rig.worst (restarted + 1000, restarted + 1000 + length,
                                            [&] (juce::int64 t)
                                            {
                                                const auto index = Rig::mod (t - rig.delayOut - start - shift, length);
                                                const auto at = from + Rig::mod (index - Rig::mod (from - dubAnchor, length), length);
                                                return in (anchor + index) + (at < to ? in (at) : 0.0f);
                                            },
                                            [&] (juce::int64 t)
                                            {
                                                const auto index = Rig::mod (t - rig.delayOut - start - shift, length);
                                                const auto at = from + Rig::mod (index - Rig::mod (from - dubAnchor, length), length);
                                                return rig.nearJoin (start + shift, length, t) || at < from + edge || (at > to - edge && at < to + edge);
                                            });

        check (moves == 1 && move.length == length && move.from - offset > after && Rig::mod (shift, length) != 0 && movedWorst < 1.0e-5f,
               "loop blocks: loops stopped and started again are noted as moved, and the loop and its overdub then play where the note says, sample for sample (moved by "
               + juce::String (Rig::mod (shift, length)) + " of " + juce::String (length) + " samples, " + juce::String (moves) + " notes, furthest " + juce::String (movedWorst, 9) + ")");

        // Not told the time, it notes nothing.
        auto quietOwner = std::make_unique<Rig> (48000.0, 64, 150, 250, "Standard layout");
        quietOwner->tap (0);
        quietOwner->runSeconds (1.0);
        quietOwner->tap (0);
        quietOwner->runSeconds (0.2);
        check (quietOwner->looper.takeSpans (notes, 8) == 0 && quietOwner->length (0) > 0, "loop blocks: a looper that is not told the time (nothing recording, no soundcheck) notes nothing");
    }
}

} // namespace gigrig
