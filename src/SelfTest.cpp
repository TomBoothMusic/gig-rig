#include "effects/EffectChecks.h"
#include "RtWatch.h"
#include "PageTurner.h"
#include "Brightness.h"
#include "SelfTest.h"
#include "effects/Registry.h"
#include "BoardCheck.h"
#include "AudioEngine.h"
#include "InputPatch.h"
#include "DeviceReport.h"
#include "ExpressionPedal.h"
#include "LatencyProbe.h"
#include "MidiMonitor.h"

namespace gigrig
{

void runKickPadSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runLooperSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runLooperFeetSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runMixerRandomSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runSongRandomSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runStompsSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runRaceSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runEffectsSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runSongSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runMixerSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runRecordingsSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runTuneSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runRemoteSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBreakMusicSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runExpressionSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runSwitchScreensSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runRigLockSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runTunerSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBoardSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBackupSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runPageTurnerSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runChordBookSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runRecoverySelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBoardCheckSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBrightnessSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runPreampSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runInputPatchSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runSpareDriveSelfTest (const std::function<void (bool, const juce::String&)>& check);
void runBassSwitchSelfTest (const std::function<void (bool, const juce::String&)>& check);

namespace
{
    juce::StringArray channels (int count)
    {
        juce::StringArray names;

        for (int i = 1; i <= count; ++i)
            names.add ("Ch " + juce::String (i));

        return names;
    }

    AudioDeviceEntry device (const juce::String& type, const juce::String& name, int ins, int outs)
    {
        AudioDeviceEntry e;
        e.typeName = type;
        e.name = name;
        e.inputChannels = channels (ins);
        e.outputChannels = channels (outs);
        return e;
    }

    juce::MidiDeviceInfo midi (const juce::String& name)
    {
        return { name, name };
    }
}

juce::String runSelfTest (bool& passed)
{
    // The checks build pretend rigs: none of them may write over this machine's own memory of the Mixer and Effects tabs.
    Mixer::memoryOnDisk = false;
    EffectsRack::memoryOnDisk = false;
    BreakMusic::memoryOnDisk = false;
    ExpressionInput::memoryOnDisk = false;
    Tuner::memoryOnDisk = false;
    PageTurner::memoryOnDisk = false;
    BoardCheck::memoryOnDisk = false;
    Brightness::memoryOnDisk = false;
    Mixer::strayRecordingFolder().deleteRecursively();

    juce::StringArray log;
    int failures = 0;

    const auto check = [&] (bool condition, const juce::String& what)
    {
        log.add ((condition ? "ok    " : "FAIL  ") + what);

        if (! condition)
            ++failures;
    };

    // For working on one part without waiting for the rest (never used by the automatic builds):
    // GIGRIG_SELFTEST_ONLY=break runs only that part's checks. Parts: break, pedal, tuner, tune, remote, looper, feet, hands, setlist, stomps, race, mixer, recordings, songs, screens, kick, lock, board, backup, pages, book, recover, bringup, bright, spare, gain, inputs, effects.
    if (const auto only = juce::SystemStats::getEnvironmentVariable ("GIGRIG_SELFTEST_ONLY", {}); only.isNotEmpty())
    {
        if (only == "break")        runBreakMusicSelfTest (check);
        else if (only == "pedal")   runExpressionSelfTest (check);
        else if (only == "tuner")   runTunerSelfTest (check);
        else if (only == "remote")  runRemoteSelfTest (check);
        else if (only == "mixer")   runMixerSelfTest (check);
        else if (only == "recordings") runRecordingsSelfTest (check);
        else if (only == "tune")    runTuneSelfTest (check);
        else if (only == "songs")   runSongSelfTest (check);
        else if (only == "screens") runSwitchScreensSelfTest (check);
        else if (only == "kick")    runKickPadSelfTest (check);
        else if (only == "lock")    runRigLockSelfTest (check);
        else if (only == "board")   runBoardSelfTest (check);
        else if (only == "backup")  runBackupSelfTest (check);
        else if (only == "pages")   runPageTurnerSelfTest (check);
        else if (only == "book")    runChordBookSelfTest (check);
        else if (only == "recover") runRecoverySelfTest (check);
        else if (only == "bringup") runBoardCheckSelfTest (check);
        else if (only == "bright")  runBrightnessSelfTest (check);
        else if (only == "gain")    runPreampSelfTest (check);
        else if (only == "inputs")  runInputPatchSelfTest (check);
        else if (only == "spare")   runSpareDriveSelfTest (check);
        else if (only == "bass")    runBassSwitchSelfTest (check);
        else if (only == "looper")  runLooperSelfTest (check);
        else if (only == "feet")    runLooperFeetSelfTest (check);
        else if (only == "hands")   runMixerRandomSelfTest (check);
        else if (only == "setlist") runSongRandomSelfTest (check);
        else if (only == "stomps")  runStompsSelfTest (check);
        else if (only == "race")    runRaceSelfTest (check);
        else if (only.startsWith ("effect:")) fx::runEffectChecksFor (only.fromFirstOccurrenceOf (":", false, false).toStdString(), [&check] (bool ok, const std::string& what) { check (ok, "effects: " + juce::String (what)); });
        else if (only == "effects") runEffectsSelfTest (check);     // GIGRIG_EFFECT=<id> narrows it to one effect's own checks
        else if (only == "ampbench")
        {
            // A developer's measuring tool, not a check (10 Dec 2026, the W1's uneven Electric chain): the amp model's
            // time block by block at 96 kHz / 128, as the rig runs it. GIGRIG_SELFTEST_ONLY=ampbench.
            auto fx = fx::makeEffect ("amp");
            const int blockSize = 128, blocks = 30000;
            // GIGRIG_AMP_BENCH_MODEL=<a .nam file> names the model (this short road sets up no model folder).
            if (const auto model = juce::SystemStats::getEnvironmentVariable ("GIGRIG_AMP_BENCH_MODEL", {}); model.isNotEmpty())
                fx->setText ("model", model.toStdString());
            fx->prepare (96000.0, blockSize);
            std::vector<float> x ((size_t) blockSize);
            std::vector<double> took ((size_t) blocks);
            juce::Random random (7);

            for (int b = 0; b < blocks; ++b)
            {
                for (auto& v : x) v = 0.1f * (random.nextFloat() * 2.0f - 1.0f);
                float* c[1] { x.data() };
                const auto t0 = juce::Time::getHighResolutionTicks();
                fx->process (c, 1, blockSize);
                took[(size_t) b] = 1.0e6 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            }

            auto sorted = took;
            std::sort (sorted.begin(), sorted.end());
            const double median = sorted[sorted.size() / 2], period = 1.0e6 * blockSize / 96000.0;
            double sum = 0.0;
            for (auto v : took) sum += v;
            log.add ("amp bench (" + juce::String (fx->status()) + "): mean " + juce::String (sum / blocks, 1) + " us, median " + juce::String (median, 1) + ", 99% "
                     + juce::String (sorted[(size_t) (blocks * 0.99)], 1) + ", 99.9% " + juce::String (sorted[(size_t) (blocks * 0.999)], 1) + ", longest " + juce::String (sorted.back(), 1)
                     + " us; a block lasts " + juce::String (period, 0) + " us");
            juce::String late;
            int lateCount = 0, last = -1;
            for (int b = 100; b < blocks; ++b)
                if (took[(size_t) b] > 1.4 * median)
                {
                    if (++lateCount <= 40)
                        late << b << (last >= 0 ? " (+" + juce::String (b - last) + ")" : juce::String()) << " " << juce::String (took[(size_t) b], 0) << "us, ";
                    last = b;
                }
            log.add ("blocks over 1.4 x the median: " + juce::String (lateCount) + ": " + late);
        }

       #if GIGRIG_RT_WATCH
        // The sound thread's watch (src/RtWatch.h): only in a build made with -DGIGRIG_RT_WATCH=ON.
        rtwatch::writeList (juce::SystemStats::getEnvironmentVariable ("GIGRIG_RT_WATCH_FILE", "rt-watch.txt").toRawUTF8());
        check (rtwatch::placesCaught() == 0, "the sound thread asked for no memory and took no lock in any check (places caught: "
                                                + juce::String (rtwatch::placesCaught()) + ", listed in rt-watch.txt)");
       #endif
        passed = failures == 0;
        log.add ({});
        log.add ((passed ? "Part '" + only + "' only: passed (" : "Part '" + only + "' only: FAILED (" + juce::String (failures) + " of ") + juce::String (log.size() - 1) + " checks)");
        return log.joinIntoString ("\n") + "\n";
    }

    using State = Verdict::State;

    // --- Name matching -------------------------------------------------------
    check (looksLikeCQ ("CQ12T"),                          "CQ12T is a CQ");
    check (looksLikeCQ ("Allen & Heath CQ ASIO Driver"),   "A&H CQ ASIO driver is a CQ");
    check (looksLikeCQ ("Line (CQ-12T)"),                  "Windows-style 'Line (CQ-12T)' is a CQ");
    check (looksLikeCQ ("Allen&Heath USB Audio"),          "Allen&Heath without the model is a CQ");
    check (! looksLikeCQ ("Realtek High Definition Audio"), "Realtek is not a CQ");
    check (! looksLikeCQ ("WING"),                         "Wing is not a CQ");
    check (! looksLikeCQ ("Acquire Capture"),              "a word containing 'cq' is not a CQ");
    check (! looksLikeCQ ("MSI MP341CQ"),                  "the monitor 'MSI MP341CQ' is not a CQ");
    check (looksLikeCQ ("CQ ASIO Driver"),                 "'CQ ASIO Driver' is a CQ");
    check (looksLikeScarlett ("Scarlett 18i16 4th Gen, USB Audio"), "the Scarlett 18i16 is a Scarlett");
    check (looksLikeInterface ("Scarlett 18i16 4th Gen, USB Audio") && looksLikeInterface ("CQ12T"), "a Scarlett and a CQ are both the rig's interface");
    check (! looksLikeInterface ("HD-Audio Generic, ALC256 Analog"), "the computer's own sound is not the interface");
    {
        // The Scarlett's standard setting (Tom, 12 Dec 2026): 96 kHz / 64 with nothing remembered for it; what was picked for it wins.
        const juce::String sc ("Scarlett 18i16 4th Gen, USB Audio");
        const auto fresh = startSettingFor (sc, {}, 0.0, 128);
        check (juce::approximatelyEqual (fresh.rate, 96000.0) && fresh.buffer == 64, "a Scarlett with nothing remembered opens at 96 kHz / 64");
        const auto other = startSettingFor (sc, "HD-Audio Generic, ALC256 Analog", 44100.0, 512);
        check (juce::approximatelyEqual (other.rate, 96000.0) && other.buffer == 64, "a Scarlett after the computer's own sound opens at 96 kHz / 64, not that device's setting");
        const auto picked = startSettingFor (sc, sc, 48000.0, 32);
        check (juce::approximatelyEqual (picked.rate, 48000.0) && picked.buffer == 32, "a rate and buffer picked for the Scarlett are kept");
        const auto cq = startSettingFor ("CQ12T", {}, 0.0, 128);
        check (juce::approximatelyEqual (cq.rate, 0.0) && cq.buffer == 128, "a CQ opens as before (no standard setting of its own)");
    }
    check (looksLikeRC600 ("RC-600"),                      "RC-600 is an RC-600");
    check (looksLikeRC600 ("MIDIIN2 (RC-600)"),            "second RC-600 port is an RC-600");
    check (! looksLikeRC600 ("RC-505mkII"),                "RC-505 is not an RC-600");

    // --- Nothing plugged in --------------------------------------------------
    {
        DeviceReport r;
        r.audioDevices.add (device ("Windows Audio", "Speakers (Realtek Audio)", 0, 2));
        judge (r);
        check (r.mixer.state == State::missing,  "no CQ -> mixer not found");
        check (r.looper.state == State::missing, "no RC-600 -> looper not found");
        // Tom, 14 Dec 2026: the new rig is never gigged with the RC-600, so it is left out unless plugged in.
        check (r.looper.hidden && ! r.toText().contains ("RC-600") && ! r.toText().contains ("NOT FOUND] CQ"),
               "no RC-600 plugged in -> no RC-600 line in the report, and the missing interface is not called a CQ");
    }

    // --- The Scarlett is the rig's interface (12 Dec 2026): found, not "CQ mixer: not found" ----
    {
        DeviceReport r;
        r.audioDevices.add (device ("ALSA", "Scarlett 18i16 4th Gen, USB Audio; Direct hardware device without any conversions", 20, 18));
        judge (r);
        check (r.mixer.state == State::found && r.mixer.headline.startsWith ("Scarlett: found, 20 inputs and 18 outputs"),
               "a Scarlett with no CQ -> the interface is found and named");
        check (r.toText().contains ("[FOUND]") && ! r.toText().contains ("NOT FOUND"), "a Scarlett rig with no RC-600 -> the report's result has no NOT FOUND line");
    }

    // --- Driver installed: ASIO shows all 16 ---------------------------------
    {
        DeviceReport r;
        r.audioDevices.add (device ("Windows Audio", "Line (CQ12T)", 16, 0));
        r.audioDevices.add (device ("Windows Audio", "Speakers (CQ12T)", 0, 16));
        r.audioDevices.add (device ("ASIO", "CQ ASIO Driver", 16, 16));
        r.midiInputs.add (midi ("RC-600"));
        r.midiOutputs.add (midi ("RC-600"));
        judge (r);
        check (r.mixer.state == State::found,           "CQ 16x16 -> mixer found");
        check (r.mixer.headline.contains ("ASIO"),      "ASIO preferred when channel counts tie");
        check (r.mixer.headline.contains ("16 inputs"), "headline gives the input count");
        check (r.looper.state == State::found && ! r.looper.hidden, "RC-600 input -> looper found, and shown");
        check (r.looper.detail.contains ("slot 65"),    "RC-600 advice points at the MIDI CTRL memory");
    }

    // --- No driver: Windows only shows a stereo pair --------------------------
    {
        DeviceReport r;
        r.audioDevices.add (device ("Windows Audio", "Line (CQ12T)", 2, 0));
        r.audioDevices.add (device ("Windows Audio", "Speakers (CQ12T)", 0, 2));
        r.midiOutputs.add (midi ("RC-600"));
        judge (r);
        check (r.mixer.state == State::partial,  "CQ with 2 channels -> partly");
        check (r.looper.state == State::partial, "RC-600 output only -> partly");
    }

    // --- Separate in and out entries still add up to a full device ------------
    {
        DeviceReport r;
        r.audioDevices.add (device ("ALSA", "CQ12T, USB Audio; Direct hardware device without any conversions", 16, 16));
        judge (r);
        check (r.mixer.state == State::found, "Linux ALSA CQ 16x16 -> mixer found");
    }

    // --- Report text and MIDI wording ----------------------------------------
    {
        DeviceReport r;
        r.audioTypeNames.add ("ASIO");
        r.audioDevices.add (device ("ASIO", "CQ ASIO Driver", 16, 16));
        judge (r);
        const auto text = r.toText();
        check (text.contains ("[FOUND]"),            "report shows a FOUND tag");
        check (text.contains ("16: Ch 16"),          "report numbers every channel");
        check (! text.contains ("RC-600"),             "report leaves out an RC-600 that is not plugged in (hidden, 14 Dec 2026)");

        AudioDeviceEntry leftAlone;
        leftAlone.typeName = "ASIO";
        leftAlone.name = "RC-600";
        leftAlone.note = "Installed, but left alone: only the CQ's ASIO driver is opened.";
        r.audioDevices.add (leftAlone);
        check (r.toText().contains ("RC-600\n      Installed, but left alone"), "an ASIO driver that was not opened says so");
    }

    check (MidiMonitor::describe (juce::MidiMessage::controllerEvent (1, 80, 127)) == "CC 80 = 127 (channel 1)",
           "CC message reads plainly");
    check (MidiMonitor::describe (juce::MidiMessage::programChange (1, 10)) == "Program change 11 (channel 1)",
           "program change is shown counting from 1");

    {
        const juce::StringArray opened { "24:0 Gig Rig Controller MIDI 1", "28:0 SPD-1K" }, without { "28:0 SPD-1K" }, back { "32:0 Gig Rig Controller MIDI 1", "28:0 SPD-1K" };
        check (! MidiMonitor::shouldOpenAgain (opened, opened, opened), "MIDI: nothing changed, nothing is opened again");
        check (! MidiMonitor::shouldOpenAgain (opened, opened, without), "MIDI: a device gone for one look is waited on");
        check (MidiMonitor::shouldOpenAgain (opened, without, without) && MidiMonitor::shouldOpenAgain (without, back, back),
               "MIDI: a device that goes, or comes back as a new one (the Teensy after a new program), is listened to again once the list settles");
    }

    // --- Latency probe: find a ping in a recording ----------------------------
    {
        const double rate = 48000.0;
        const auto ping = LatencyProbe::makePing (rate);
        juce::Random random (1234);

        const auto recordingWith = [&] (int delay, float gain, float noise)
        {
            std::vector<float> recorded ((size_t) (rate * 0.35), 0.0f);

            for (auto& sample : recorded)
                sample = noise * (random.nextFloat() * 2.0f - 1.0f);

            if (delay >= 0)
                for (size_t i = 0; i < ping.size(); ++i)
                    recorded[(size_t) delay + i] += gain * ping[i];

            return recorded;
        };

        PingHit hit;
        auto recorded = recordingWith (257, 1.0f, 0.0f);
        check (LatencyProbe::findPing (recorded.data(), (int) recorded.size(), ping, hit) && hit.delaySamples == 257,
               "ping found at exactly 257 samples");

        recorded = recordingWith (1931, -0.05f, 0.002f);
        check (LatencyProbe::findPing (recorded.data(), (int) recorded.size(), ping, hit) && hit.delaySamples == 1931,
               "quiet, upside-down ping in hiss still found to the sample");

        recorded = recordingWith (0, 0.5f, 0.0f);
        check (LatencyProbe::findPing (recorded.data(), (int) recorded.size(), ping, hit) && hit.delaySamples == 0,
               "ping with no delay at all is found at zero");

        recorded = recordingWith (-1, 0.0f, 0.0f);
        check (! LatencyProbe::findPing (recorded.data(), (int) recorded.size(), ping, hit), "silence is not a ping");

        recorded = recordingWith (-1, 0.0f, 0.1f);
        check (! LatencyProbe::findPing (recorded.data(), (int) recorded.size(), ping, hit), "noise alone is not a ping");

        const auto ping96 = LatencyProbe::makePing (96000.0);
        check (ping96.size() == ping.size() * 2, "the ping lasts the same time at 96 kHz");
    }

    // --- Return routing ------------------------------------------------------
    check (returnToOutput (0, 16) == 8 && returnToOutput (7, 16) == 15, "CQ: returns 1 to 8 leave on USB channels 9 to 16");
    check (returnToOutput (1, 2) == 1 && returnToOutput (2, 2) == -1,    "a stereo device only has returns 1 and 2");
    check (returnToOutput (0, 18, false) == 0 && returnToOutput (7, 18, false) == 7 && returnToOutput (4, 14, false) == 4 && returnToOutput (0, 16, false) == 0,
           "an interface that is not the CQ, even with 16 or more outputs (the Scarlett 18i16: 18 at 48 kHz, 14 at 96 kHz): return N leaves on output N");
    check (returnName (4) == "Return 5 (USB left)",                      "return 5 is the CQ's USB stereo channel, left");
    check (inputName (9, true) == "input socket 10",                     "CQ USB channel 10 is input socket 10");
    check (inputName (14, true).contains ("inside the mixer"),           "CQ USB channel 15 is a copy from inside the mixer");

    // --- Boiling a run of pings down to one answer -----------------------------
    {
        const auto hit = [] (int input, int delay, float level) { PingHit h; h.input = input; h.delaySamples = delay; h.match = 0.9f; h.levelDb = level; return h; };

        // Cable on input 10, the mixer's own copy on 15 and 16, a microphone hearing a speaker on input 1.
        std::vector<std::vector<PingHit>> pings;

        for (int i = 0; i < 6; ++i)
            pings.push_back ({ hit (0, 900 + i, -40.0f), hit (9, 260 + (i == 2 ? 1 : 0), -14.0f), hit (14, 210, -12.0f), hit (15, 210, -12.0f) });

        pings[3].push_back (hit (5, 5000, -60.0f));   // one stray noise on input 6

        auto row = summarisePings (pings, 16, true);
        check (row.heard.size() == 4,                                         "a one-off noise on another input is ignored");
        check (row.best >= 0 && row.heard[(size_t) row.best].input == 9,      "the loudest input socket is the answer");
        check (row.best >= 0 && row.heard[(size_t) row.best].medianSamples == 260, "the answer is the middle value of the pings");
        check (row.bestIsAnalogue,                                            "and it counts as heard through a socket");

        for (auto& ping : pings)
            ping.erase (ping.begin(), ping.begin() + 2);   // no cable, no microphone

        row = summarisePings (pings, 16, true);
        check (row.best >= 0 && ! row.bestIsAnalogue, "with no cable, the mixer's own copy is used and flagged");

        // No cable, but a microphone hears the chirp from a speaker a few metres away, louder than the mixer's own copy.
        for (auto& ping : pings)
            ping.push_back (hit (5, 210 + 450, -6.0f));

        row = summarisePings (pings, 16, true, 48000.0);
        check (row.best >= 0 && ! row.bestIsAnalogue && row.heard[(size_t) row.best].medianSamples == 210,
               "a microphone hearing a speaker is not taken for the cable: the mixer's own copy is the answer");
        check (row.acousticInput == 5 && row.acousticSamples == 660, "and the report can say which socket heard it through the air");

        for (auto& ping : pings)
            ping.back() = hit (9, 210 + 17, -14.0f);    // a real cable: a third of a millisecond after the mixer's copy

        row = summarisePings (pings, 16, true, 48000.0);
        check (row.bestIsAnalogue && row.heard[(size_t) row.best].input == 9 && row.acousticInput < 0, "a real cable is still the answer");

        // The driver's delay creeping up at the same setting.
        std::vector<DriverDelayNote> history { { 96000, 64, 384, 512, 1000 }, { 96000, 64, 384, 224, 2000 }, { 96000, 128, 448, 320, 3000 } };
        check (driverDelayGrown (history, 96000, 64, 384 + 1856) != nullptr
                 && driverDelayGrown (history, 96000, 64, 384 + 1856)->total() == 608, "23 ms where the driver once said 6 ms is flagged, against the lowest seen");
        check (driverDelayGrown (history, 96000, 64, 896) == nullptr, "the 3 ms that safe mode adds is not flagged");

        const juce::Array<int> cqSizes { 16, 32, 64, 128, 256, 512, 1024, 2048, 4096 };
        {
            const auto steps = AudioEngine::fewerChannels (20, 18);
            const auto has = [&] (int i, int o) { return std::find (steps.begin(), steps.end(), std::make_pair (i, o)) != steps.end(); };
            check (! steps.empty() && steps.front() == std::make_pair (18, 16) && has (16, 14) && steps.back() == std::make_pair (2, 2)
                   && std::all_of (steps.begin(), steps.end(), [] (auto p) { return p.first >= 2 && p.second >= 2 && p.first <= 20 && p.second <= 18; }),
                   "an interface with fewer channels at 96 kHz (the Scarlett: 20 / 18 named, 16 / 14 at 96 kHz): the app tries 18 / 16, then 16 / 14, never under 2");
            check (AudioEngine::fewerChannels (2, 2).empty() && AudioEngine::fewerChannels (4, 2) == std::vector<std::pair<int, int>> { { 2, 2 } },
                   "fewer channels: a stereo device has nothing smaller to try, and a side already at 2 stays at 2");
        }
        check (AudioEngine::nudgeBufferSize (64, cqSizes) == 128, "start-up nudge for the CQ: 64 is opened at 128 first");
        check (AudioEngine::nudgeBufferSize (4096, cqSizes) == 2048, "start-up nudge: the biggest size goes down instead of up");
        check (AudioEngine::nudgeBufferSize (64, { 64 }) == 0 && AudioEngine::nudgeBufferSize (0, cqSizes) == 0,
               "start-up nudge: nothing to do with only one size, or no size");
        check (driverDelayGrown (history, 96000, 256, 4000) == nullptr, "a setting never seen before is not flagged");

        row = summarisePings ({ {}, {}, {} }, 16, true);
        check (row.best < 0 && row.pingsSent == 3, "nothing heard gives no answer");

        // The Scarlett's Loopback (the W1, 14 Dec 2026): a copy of OUT 1 and 2 on unit inputs 9 and 10, louder than the lead and
        // 24 samples short at 96 kHz. It is the inside copy, never the lead.
        {
            const int wasLoop = inputs::liveLoopback();
            inputs::setLiveLoopback (8);
            std::vector<std::vector<PingHit>> sc;

            for (int i = 0; i < 6; ++i)
                sc.push_back ({ hit (8, 487, -12.0f), hit (9, 487, -12.5f), hit (4, 511, -24.0f) });

            auto r = summarisePings (sc, 16, false, 96000.0);
            check (r.best >= 0 && r.bestIsAnalogue && r.heard[(size_t) r.best].input == 4 && r.heard[(size_t) r.best].medianSamples == 511,
                   "a Scarlett: the lead into In 5 is the answer, not the louder Loopback (the W1's 487 against 511 samples)");
            check (inputName (8, false).contains ("Loopback") && inputName (4, false) == "input 5", "a Scarlett: the report names the Loopback as inside the unit");

            for (auto& p : sc)
                p.pop_back();       // no lead

            r = summarisePings (sc, 16, false, 96000.0);
            check (r.best >= 0 && ! r.bestIsAnalogue && r.heard[(size_t) r.best].input == 8, "a Scarlett with no lead: the Loopback is used, and flagged as no cable");

            inputs::setLiveLoopback (-1);
            r = summarisePings (sc, 16, false, 96000.0);
            check (r.best >= 0 && r.bestIsAnalogue && r.heard[(size_t) r.best].input == 8, "an interface with no Loopback: every input is a socket, the loudest wins");
            inputs::setLiveLoopback (wasLoop);
        }
    }

    // --- The whole engine against a pretend loopback cable ---------------------
    {
        constexpr int ins = 16, outs = 16, maxBlock = 256, cableDelay = 311;
        constexpr int cableFrom = 12;   // return 5: USB channel 13, the CQ's USB stereo channel, left
        constexpr int cableTo = 9;      // input socket 10

        AudioEngine engine;
        engine.openSimulated (48000.0, 64, ins, outs);

        std::vector<std::vector<float>> inData (ins, std::vector<float> (maxBlock, 0.0f)),
                                        outData (outs, std::vector<float> (maxBlock, 0.0f));
        std::vector<const float*> inPointers;
        std::vector<float*> outPointers;

        for (auto& channel : inData)   inPointers.push_back (channel.data());
        for (auto& channel : outData)  outPointers.push_back (channel.data());

        std::vector<float> cable (cableDelay, 0.0f);
        size_t cablePosition = 0;

        const auto runAudio = [&] (int samples)
        {
            for (int done = 0; done < samples;)
            {
                const auto block = engine.bufferSize();

                for (int i = 0; i < block; ++i)
                    inData[cableTo][(size_t) i] = cable[(cablePosition + (size_t) i) % cable.size()];

                engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, block);

                for (int i = 0; i < block; ++i)
                    cable[(cablePosition + (size_t) i) % cable.size()] = 0.5f * outData[cableFrom][(size_t) i];

                cablePosition = (cablePosition + (size_t) block) % cable.size();
                done += block;
            }
        };

        engine.measure ({ 64, 256, 999 });

        for (int tick = 0; tick < 2000 && engine.isMeasuring(); ++tick)
        {
            runAudio (2400);    // a twentieth of a second, like the screen's timer
            engine.tick();
        }

        const auto& rows = engine.latencyRows();
        check (! engine.isMeasuring(),                      "a measurement run finishes");
        check (rows.size() == 2,                            "one row per buffer size the device offers");
        check (engine.bufferSize() == 64,                   "the buffer size goes back to where it started");

        for (const auto& row : rows)
        {
            const bool right = row.best >= 0 && row.bestIsAnalogue
                                 && row.heard[(size_t) row.best].input == cableTo
                                 && row.heard[(size_t) row.best].medianSamples == cableDelay
                                 && row.heard[(size_t) row.best].minSamples == row.heard[(size_t) row.best].maxSamples;
            check (right, "pretend cable of " + juce::String (cableDelay) + " samples measured exactly at a buffer of "
                            + juce::String (row.bufferSize));
        }

        check (rows.size() == 2 && rows[1].bufferSize == 256, "the second row was measured at 256");
        check (engine.reportText().contains ("round trip 6.48 ms (311 samples), heard on input socket 10"),
               "the report gives the round trip in plain words");

        // Play-through: straight, then mixed, then the feedback guard.
        std::fill (cable.begin(), cable.end(), 0.0f);
        for (auto& channel : inData)
            std::fill (channel.begin(), channel.end(), 0.0f);

        std::fill (inData[2].begin(), inData[2].end(), 0.25f);
        engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);
        check (juce::approximatelyEqual (outData[10][0], 0.0f), "play-through is off to begin with");

        engine.setPlayThrough (PlayThrough::straight);
        engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);
        check (juce::approximatelyEqual (outData[10][5], 0.25f) && juce::approximatelyEqual (outData[11][5], 0.0f),
               "straight play-through sends input 3 to return 3 only");

        engine.setPlayThrough (PlayThrough::mixToUsb);
        engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);
        check (juce::approximatelyEqual (outData[12][5], 0.25f) && juce::approximatelyEqual (outData[13][5], 0.25f)
                 && juce::approximatelyEqual (outData[10][5], 0.0f),
               "mixed play-through sends the inputs to the USB stereo channel");

        std::fill (inData[8].begin(), inData[8].end(), 0.125f);    // bass on input socket 9
        std::fill (inData[14].begin(), inData[14].end(), 0.5f);    // the mixer's own output coming back on USB 15
        engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);
        check (juce::approximatelyEqual (outData[12][5], 0.375f),
               "mixed play-through includes input 9 and leaves out the mixer's own copies");
        std::fill (inData[8].begin(), inData[8].end(), 0.0f);
        std::fill (inData[14].begin(), inData[14].end(), 0.0f);

        engine.setPlayThrough (PlayThrough::off);
        engine.setToneReturn (0);
        engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);
        float tonePeak = 0.0f, elsewhere = 0.0f;

        for (int i = 0; i < 64; ++i)
        {
            tonePeak = juce::jmax (tonePeak, std::abs (outData[8][(size_t) i]));
            elsewhere = juce::jmax (elsewhere, std::abs (outData[9][(size_t) i]));
        }

        check (tonePeak > 0.01f && tonePeak <= 0.126f && juce::approximatelyEqual (elsewhere, 0.0f),
               "the test tone sounds on the chosen return only");
        engine.setToneReturn (-1);

        engine.setPlayThrough (PlayThrough::straight);
        std::fill (inData[2].begin(), inData[2].end(), 1.5f);   // a howl: stuck past full level

        for (int block = 0; block < 400; ++block)
            engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, 64);

        check (engine.feedbackGuardTripped() && engine.playThrough() == PlayThrough::off,
               "the feedback guard switches play-through off");
        check (outData[10][5] <= 1.0f && juce::approximatelyEqual (outData[10][5], 0.0f), "and the output is silent afterwards");
    }

    // --- The glitch check against a pretend cable --------------------------------
    {
        constexpr int ins = 16, outs = 16, block = 64, cableDelay = 606;
        constexpr int cableFrom = 12, cableTo = 9;

        AudioEngine engine;
        engine.openSimulated (96000.0, block, ins, outs);

        std::vector<std::vector<float>> inData (ins, std::vector<float> (block, 0.0f)),
                                        outData (outs, std::vector<float> (block, 0.0f));
        std::vector<const float*> inPointers;
        std::vector<float*> outPointers;

        for (auto& channel : inData)   inPointers.push_back (channel.data());
        for (auto& channel : outData)  outPointers.push_back (channel.data());

        std::vector<float> cable (cableDelay, 0.0f);
        size_t cablePosition = 0;
        float cableGain = 0.5f;
        float buzz = 0.0f;          // something else on the cable besides the tone (12 Dec 2026)
        juce::Random hiss (7);

        // fault: 0 = none, 1 = one block of silence arrives, 2 = 96 samples go missing
        const auto runBlocks = [&] (int blocks, int fault = 0)
        {
            for (int b = 0; b < blocks; ++b)
            {
                if (fault == 2 && b == blocks / 2)
                    cablePosition = (cablePosition + 96) % cable.size();

                for (int i = 0; i < block; ++i)
                {
                    const auto sound = fault == 1 && b == blocks / 2 ? 0.0f : cable[(cablePosition + (size_t) i) % cable.size()];
                    inData[cableTo][(size_t) i] = sound + 0.00002f * (hiss.nextFloat() - 0.5f);
                    inData[0][(size_t) i] = 0.05f * (hiss.nextFloat() - 0.5f);     // an open microphone on input 1
                }

                engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, block);

                for (int i = 0; i < block; ++i)
                    cable[(cablePosition + (size_t) i) % cable.size()] = cableGain * outData[cableFrom][(size_t) i] + buzz * (hiss.nextFloat() - 0.5f);

                cablePosition = (cablePosition + (size_t) block) % cable.size();
            }
        };

        using State = GlitchStats::State;
        check (engine.glitchStats().state == State::off, "the glitch check is off to begin with");

        engine.setPlayThrough (PlayThrough::mixToUsb);
        engine.setGlitchCheck (true);
        runBlocks (3000);   // two seconds

        auto found = engine.glitchStats();
        check (found.state == State::locked && found.input == cableTo && found.analogue,
               "the glitch check finds its tone on the cable, not on a noisy microphone");
        check (found.glitches == 0, "a clean tone counts no glitches");
        check (std::abs (found.levelDb - (-32.0f)) < 1.0f, "and reports how loud the tone came back");

        float peak = 0.0f;
        for (int i = 0; i < block; ++i)
            peak = juce::jmax (peak, std::abs (outData[cableFrom][(size_t) i]));
        check (peak > 0.01f && peak <= 0.1001f, "play-through is silent while the glitch check runs: only the tone goes out");

        runBlocks (45000);  // thirty seconds of clean tone
        check (engine.glitchStats().glitches == 0, "thirty clean seconds still count no glitches");

        runBlocks (1500, 1);
        check (engine.glitchStats().glitches == 1, "one block of silence counts as one glitch");

        runBlocks (3000);
        runBlocks (1500, 2);
        runBlocks (3000);
        found = engine.glitchStats();
        check (found.glitches == 2, "96 samples going missing counts as one more");
        check (found.times.size() == 2 && found.times[0] > 31.0 && found.times[0] < 33.0, "each glitch is timed");
        check (engine.reportText().contains ("Glitches heard: 2") && engine.reportText().contains ("a single break"),
               "the report gives the glitch count");

        // A lead being unplugged: crackle for two seconds on the input the check is listening to.
        for (int burst = 0; burst < 20; ++burst)
            runBlocks (150, 1);

        found = engine.glitchStats();
        check (found.glitches == 3 && found.breaks >= 12 && found.breaksEach.size() == 3 && found.breaksEach[2] >= 10,
               "a run of breaks close together counts as one glitch, with its breaks noted");
        check (engine.reportText().contains ("a burst of"), "and the report calls it a burst");

        engine.resetDropoutStats();
        runBlocks (1500);
        check (engine.glitchStats().glitches == 0, "Reset count clears the glitch count");

        cableGain = 0.0f;   // the fader is pulled down
        runBlocks (6000);
        check (engine.glitchStats().state != State::locked, "a tone that goes away is reported as missing");

        cableGain = 0.5f;
        runBlocks (3000);
        check (engine.glitchStats().state == State::locked, "and it is found again when it comes back");

        engine.resetDropoutStats();
        runBlocks (1500, 1);
        engine.setGlitchCheck (false);
        check (engine.glitchStats().state == State::off && engine.glitchStats().glitches == 1
                 && engine.reportText().contains ("this is the last run") && engine.reportText().contains ("Glitches heard: 1"),
               "stopping the glitch check keeps its result in the report");

        // Nothing trustworthy (the W1 after the Scarlett's firmware 3.0, 12 Dec 2026): the report says what each input had.
        buzz = 0.01f;
        engine.setGlitchCheck (true);
        runBlocks (3000);
        found = engine.glitchStats();
        check (found.state == State::notHeard && (int) found.lookedBackground.size() > cableTo && found.lookedBackground[(size_t) cableTo] > 2.0f
                 && found.lookedDb[(size_t) cableTo] > -40.0f && engine.reportText().contains ("Last look"),
               "a tone that comes back with other sound on it is not trusted, and the report gives each input's level and background"
               + juce::String (" (state ") + juce::String ((int) found.state) + (found.lookedBackground.size() > 9 ? ", background " + juce::String (found.lookedBackground[9]) + "%, level " + juce::String (found.lookedDb[9]) + " dB)" : juce::String (")")));
        engine.setGlitchCheck (false);
        buzz = 0.0f;

        // One input asked for (the order audio.glitch's "input", 12 Dec 2026: a lead into a socket instead of the Scarlett's Loopback).
        engine.setGlitchInput (0);          // the open microphone: no tone there
        engine.setGlitchCheck (true);
        runBlocks (3000);
        check (engine.glitchStats().state == State::notHeard && engine.reportText().contains ("watching only"),
               "a glitch check told to watch one input listens only there, and says so when the tone is not on it");
        engine.setGlitchInput (cableTo);    // changed while running: it listens afresh
        runBlocks (3000);
        found = engine.glitchStats();
        check (found.state == State::locked && found.input == cableTo && found.glitches == 0 && engine.reportText().contains ("that input was asked for"),
               "and finds the tone on the input it is told to watch");
        engine.setGlitchCheck (false);
        engine.setGlitchInput (-1);

        engine.setGlitchCheck (true);
        check (engine.glitchStats().glitches == 0, "starting it again begins a fresh count");

        engine.measure ({});
        check (! engine.glitchCheckOn(), "starting a latency measurement stops the glitch check");
    }

    // ---- the looper inside the engine: pedal in, loop out on returns 5 and 6 ----
    {
        AudioEngine engine;
        const int ins = 16, outs = 16, block = 64;
        engine.openSimulated (48000.0, block, ins, outs);

        std::vector<std::vector<float>> in ((size_t) ins, std::vector<float> ((size_t) block, 0.0f)), out ((size_t) outs, std::vector<float> ((size_t) block, 0.0f));
        std::vector<const float*> inPointers;
        std::vector<float*> outPointers;

        for (auto& c : in)   inPointers.push_back (c.data());
        for (auto& c : out)  outPointers.push_back (c.data());

        std::fill (in[6].begin(), in[6].end(), 0.1f);       // a steady signal on socket 7, the acoustic

        const auto runFor = [&] (double seconds)
        {
            for (int i = 0; i < (int) (seconds * 48000.0 / block); ++i)
                engine.processBlock (inPointers.data(), ins, outPointers.data(), outs, block);
        };

        const auto tap = [&] (int sw)
        {
            PedalEvent e;
            e.sw = sw;
            e.kind = PedalEvent::Kind::down;
            engine.looper().pedal (e);
            runFor (0.01);
            e.kind = PedalEvent::Kind::up;
            engine.looper().pedal (e);
            runFor (0.01);
        };

        runFor (0.1);
        check (std::abs (out[12][0]) < 1.0e-6f, "with no loop recorded the looper sends nothing");
        tap (0);
        check (engine.looper().snapshot().track[0].state == TrackState::recording, "in the engine, switch 1 starts track 1 recording");
        runFor (2.0);
        tap (0);
        runFor (1.0);
        check (engine.looper().snapshot().track[0].state == TrackState::playing, "and the second press plays it");
        check (std::abs (out[12][0] - 0.1f) < 1.0e-4f && std::abs (out[13][0] - 0.1f) < 1.0e-4f, "the loop comes back on returns 5 and 6 (the CQ's USB stereo channel)");
        check (std::abs (out[8][0]) < 1.0e-6f && std::abs (out[10][0]) < 1.0e-6f, "and on no other return");

        engine.setGlitchCheck (true);
        runFor (0.2);
        engine.setGlitchCheck (false);
        runFor (0.2);
        check (engine.looper().snapshot().track[0].state == TrackState::playing, "a glitch check pauses the looper without losing the loop");
    }

    runKickPadSelfTest (check);
    runLooperSelfTest (check);
    runLooperFeetSelfTest (check);
    runEffectsSelfTest (check);
    runSongSelfTest (check);
    runMixerSelfTest (check);
    runMixerRandomSelfTest (check);
    runSongRandomSelfTest (check);
    runStompsSelfTest (check);
    runRaceSelfTest (check);
    runRecordingsSelfTest (check);
    runTuneSelfTest (check);
    runRemoteSelfTest (check);
    runBreakMusicSelfTest (check);
    runExpressionSelfTest (check);
    runTunerSelfTest (check);
    runSwitchScreensSelfTest (check);
    runRigLockSelfTest (check);
    runBoardSelfTest (check);
    runBackupSelfTest (check);
    runPageTurnerSelfTest (check);
    runChordBookSelfTest (check);
    runRecoverySelfTest (check);
    runBoardCheckSelfTest (check);
    runBrightnessSelfTest (check);
    runPreampSelfTest (check);
    runInputPatchSelfTest (check);
    runSpareDriveSelfTest (check);
    runBassSwitchSelfTest (check);

    // No check may record without saying where: on Tom's computers that would be his own Recordings folder.
    {
        const auto stray = Mixer::strayRecordingFolder();
        const bool none = stray.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0;
        check (none, "self-test: no check started a recording without naming its own folder (it would have landed in Tom's Recordings)");
        stray.deleteRecursively();
    }

   #if GIGRIG_RT_WATCH
    // The sound thread's watch (src/RtWatch.h): only in a build made with -DGIGRIG_RT_WATCH=ON.
    rtwatch::writeList (juce::SystemStats::getEnvironmentVariable ("GIGRIG_RT_WATCH_FILE", "rt-watch.txt").toRawUTF8());
    check (rtwatch::placesCaught() == 0, "the sound thread asked for no memory and took no lock in any check (places caught: "
                                            + juce::String (rtwatch::placesCaught()) + ", listed in rt-watch.txt)");
   #endif
    passed = failures == 0;
    log.add ({});
    log.add (passed ? "Self-test: passed (" + juce::String (log.size() - 1) + " checks)"
                    : "Self-test: FAILED (" + juce::String (failures) + " checks)");

    return log.joinIntoString ("\n") + "\n";
}

} // namespace gigrig
