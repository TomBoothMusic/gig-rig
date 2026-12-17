#include "AudioEngine.h"
#include "ComboNames.h"
#include "InputPatch.h"
#include "Pedal.h"
#include "PreampControl.h"
#include "RemoteApi.h"
#include "ScarlettPreamps.h"
#include "SongBook.h"

#include <cmath>
#include <functional>
#include <map>
#include <tuple>
#include <set>
#include <vector>

// Checks for the move to the Scarlett (12 Dec 2026, Tom: "I'll be using the Scarlett from now on"): the input layout that
// moves the Scarlett's sockets onto the rig's numbers (src/InputPatch.h), the emergency rate switch's rules, and the
// headphone sockets' routing (src/ScarlettPreamps.h). Part `inputs` (GIGRIG_SELFTEST_ONLY=inputs).

namespace gigrig
{

namespace
{
    /** A pretend interface whose every socket has a Gain: it notes which unit socket it was told. */
    struct TellingPreamps final : PreampBackend
    {
        std::vector<std::pair<int, float>>* told = nullptr;
        juce::String name() const override              { return "Pretend Scarlett"; }
        Socket socket (int s) const override            { return s >= 0 && s < 4 ? Socket { true, 0.0f, 60.0f, false } : Socket {}; }
        bool setGain (int s, float db) override         { told->push_back ({ s, db }); return true; }
        bool setPhantom (int, bool) override            { return true; }
    };

    /** A pretend 18i16 card with one Gain (so the backend is ready) and the routing of its eight analogue outputs, as the
        unit comes: outputs 1, 5, 7 play Mix A; 2, 6, 8 Mix B; 3 and 4 PCM 3 and PCM 4 (read on the W1, 12 Dec 2026). */
    struct RoutingCard final : CardControls
    {
        struct Control { Info info; long value = 0; };
        std::map<juce::String, Control> controls;
        std::vector<std::pair<juce::String, long>> writes;
        juce::StringArray sources;

        RoutingCard()
        {
            Info g;
            g.exists = true; g.kind = Info::Kind::integer; g.min = 0; g.max = 70; g.hasDb = true; g.maxDb = 69.0f;
            controls[ScarlettPreamps::gainControl (0)] = { g, 10 };

            sources.add ("Off");
            for (int i = 1; i <= 8; ++i)  sources.add ("Analogue " + juce::String (i));
            sources.add ("Mix A");
            sources.add ("Mix B");
            for (int i = 1; i <= 16; ++i) sources.add ("PCM " + juce::String (i));

            Info r;
            r.exists = true; r.kind = Info::Kind::enumerated; r.items = sources;
            const char* comes[] = { "Mix A", "Mix B", "PCM 3", "PCM 4", "Mix A", "Mix B", "Mix A", "Mix B" };
            for (int o = 0; o < 8; ++o)
                controls[ScarlettPreamps::outputRoute (o)] = { r, (long) sources.indexOf (comes[o]) };
            for (int side = 0; side < 2; ++side)        // the S/PDIF output as Tom's unit came (read on the W1, 14 Dec 2026): the in-ears' PCM 5 and 6
                controls[ScarlettPreamps::spdifRoute (side)] = { r, (long) sources.indexOf ("PCM " + juce::String (5 + side)) };
        }

        juce::String spdif (int side) const { return sources[(int) controls.at (ScarlettPreamps::spdifRoute (side)).value]; }

        juce::String playing (int o) const { return sources[(int) controls.at (ScarlettPreamps::outputRoute (o)).value]; }

        bool open() override                                { return true; }
        juce::String cardName() const override              { return "Scarlett 18i16 4th Gen (card 1)"; }
        Info info (const juce::String& n) const override    { return controls.count (n) > 0 ? controls.at (n).info : Info {}; }
        bool read (const juce::String& n, long& v) override { if (controls.count (n) == 0) return false; v = controls[n].value; return true; }
        bool write (const juce::String& n, long v) override { if (controls.count (n) == 0) return false; controls[n].value = v; writes.push_back ({ n, v }); return true; }
    };

    /** Runs a rig with the mixer on (the default act) for `blocks` blocks of 64 at 96 kHz, a different tone on each of the
        rig's sockets 0 to 9, fed in through `unitOf` (which unit socket carries rig socket r). Returns all 16 outputs. */
    std::vector<float> runRig (inputs::Layout layout, int blocks)
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        inputs::setLive (layout);
        engine.mixer().setOn (true);

        std::vector<std::vector<float>> ins (16, std::vector<float> (64, 0.0f)), outs (16, std::vector<float> (64, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());

        std::vector<float> heard;
        juce::int64 t = 0;

        for (int b = 0; b < blocks; ++b)
        {
            for (auto& v : ins)
                std::fill (v.begin(), v.end(), 0.0f);

            for (int r = 0; r < 10; ++r)
            {
                auto& in = ins[(size_t) inputs::unitOf (layout, r)];
                for (int i = 0; i < 64; ++i)
                    in[(size_t) i] = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * (110.0 + 37.0 * r) * (double) (t + i) / 96000.0);
            }

            t += 64;
            engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);

            for (auto& o : outs)
                heard.insert (heard.end(), o.begin(), o.end());
        }

        inputs::setLive (inputs::Layout::straight);
        return heard;
    }
}

void runInputPatchSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    using inputs::Layout;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test inputs");
    root.deleteRecursively();
    root.createDirectory();

    // ---- a socket box renamed for the Scarlett keeps its choice (14 Dec 2026, build 469 on the W1) ----
    // JUCE's changeItemText left the box showing the old words, so getSelectedId() said 0 and the looper's
    // vocal, acoustic, bass and electric went to no socket: their tracks recorded silence. The fix is
    // renameItemKeepingChoice (src/ComboNames.h), used for every rename on the Looper and Kick pad tabs.
    {
        const auto renamedBox = [] (int chosen, bool useFix)
        {
            juce::ComboBox box;
            inputs::setLive (Layout::straight);
            box.addItem ("none", 100);
            for (int socket = 1; socket <= 16; ++socket)
                box.addItem (inputs::label (socket - 1, "socket"), socket);
            box.setSelectedId (chosen, juce::dontSendNotification);
            int changes = 0;
            box.onChange = [&changes] { ++changes; };

            inputs::setLive (Layout::scarlett);
            for (int socket = 1; socket <= 16; ++socket)
            {
                if (useFix)
                    renameItemKeepingChoice (box, socket, inputs::label (socket - 1, "socket"));
                else
                    box.changeItemText (socket, inputs::label (socket - 1, "socket"));
            }
            inputs::setLive (Layout::straight);

            const bool textMatches = box.getText() == box.getItemText (box.indexOfItemId (chosen));
            return std::make_tuple (box.getSelectedId(), textMatches, changes);
        };

        const auto [oldId, oldText, oldChanges] = renamedBox (6, false);
        const auto [id, text, changes] = renamedBox (6, true);
        const auto [noneId, noneText, noneChanges] = renamedBox (100, true);
        juce::ignoreUnused (oldText, oldChanges);
        check (oldId == 0 && id == 6 && text && changes == 0 && noneId == 100 && noneText && noneChanges == 0,
               "inputs: a socket box renamed for the Scarlett keeps its choice and shows the new name, quietly (a bare rename lost it: the looper's own inputs recorded silence on build 469)");
    }

    // ---- the table: a true swap of the first eight, the rest as numbered, and straight is nothing at all ----
    {
        std::set<int> seen;
        bool inverse = true, straightSame = true, restSame = true;

        for (int u = 0; u < 8; ++u)
            seen.insert (inputs::scarlettRig[(size_t) u]);

        for (int k = -1; k < inputs::maxSockets; ++k)
        {
            inverse = inverse && inputs::unitOf (Layout::scarlett, inputs::rigOf (Layout::scarlett, k)) == k
                              && inputs::rigOf (Layout::scarlett, inputs::unitOf (Layout::scarlett, k)) == k;
            straightSame = straightSame && inputs::unitOf (Layout::straight, k) == k && inputs::rigOf (Layout::straight, k) == k;
            restSame = restSame && (k < 8 || (inputs::unitOf (Layout::scarlett, k) == k && inputs::rigOf (Layout::scarlett, k) == k));
        }

        check (seen.size() == 8 && *seen.begin() == 0 && *seen.rbegin() == 7 && inverse && straightSame && restSame,
               "inputs: the Scarlett layout swaps the first eight sockets one for one (every socket feeds exactly one of the rig's), the rest stay as numbered, and the straight layout moves nothing");

        // Tom's plan (docs/linux-setup.md): In 1 electric, In 2 his vocal, In 3 the duo partner's vocal, In 5 the acoustic,
        // landing on the CQ's numbers that every saved act and song names (electric 8, vocal 6, duo vocal 1, acoustic 7).
        const auto d = defaultMixerSetup();
        const auto socketOf = [&d] (const char* name) { for (const auto& ch : d.channel) if (ch.name == name) return ch.socket; return -2; };
        check (inputs::unitOf (Layout::scarlett, socketOf ("Electric")) == 0 && inputs::unitOf (Layout::scarlett, socketOf ("Vocal")) == 1
                 && inputs::unitOf (Layout::scarlett, socketOf ("Duo vocal")) == 2 && inputs::unitOf (Layout::scarlett, socketOf ("Acoustic")) == 4
                 && inputs::unitOf (Layout::scarlett, socketOf ("Stomp")) == socketOf ("Stomp") && inputs::unitOf (Layout::scarlett, socketOf ("Bass")) == socketOf ("Bass"),
               "inputs: with the Scarlett layout the starting act's Electric hears In 1, Vocal In 2, Duo vocal In 3 and Acoustic In 5, and the stomp and bass made inside the rig keep their own sockets");
    }

    // ---- which interface gets it ----
    check (inputs::layoutFor ("Scarlett 18i16 4th Gen, USB Audio", true) == Layout::scarlett && inputs::layoutFor ("Scarlett 18i16 4th Gen, USB Audio", false) == Layout::straight
             && inputs::layoutFor ("Focusrite USB ASIO", true) == Layout::scarlett
             && inputs::layoutFor ("CQ12T, USB Audio", true) == Layout::straight && inputs::layoutFor ("UMC1820, USB Audio", true) == Layout::straight
             && inputs::layoutFor ("Simulated device", true) == Layout::straight,
           "inputs: only a Scarlett gets the Scarlett layout, and only while Tom wants it; the CQ12T and every other interface keep their sockets as numbered");

    // ---- the names the screens show, and the order they list them in ----
    {
        inputs::setLive (Layout::scarlett);
        const auto order = inputs::inUnitOrder (10);
        const bool named = inputs::label (7) == "In 1" && inputs::label (5) == "In 2" && inputs::label (0) == "In 3" && inputs::label (9) == "In 10"
                           && inputs::label (7, "Socket") == "Socket 1" && inputs::label (-1) == "none"
                           && inputs::reportName (7) == "socket 8 (In 1)" && inputs::reportLine().contains ("In 1->8");
        const bool listed = order == std::vector<int> { 7, 5, 0, 4, 6, 3, 1, 2, 8, 9 };
        inputs::setLive (Layout::straight);
        const bool plain = inputs::label (7) == "In 8" && inputs::reportName (7) == "socket 8" && inputs::inUnitOrder (3) == std::vector<int> { 0, 1, 2 }
                           && inputs::reportLine().startsWith ("Inputs: straight");

        check (named && listed && plain,
               "inputs: every screen names a socket by the interface's own number (the rig's socket 8 is \"In 1\" on the Scarlett), lists them in the interface's order, the report gives both numbers, and straight names are as before");
    }

    // ---- Tom's choice is kept, and a fresh rig wants the layout ----
    {
        const auto f = root.getChildFile ("input-patch.txt");
        const bool fresh = inputs::loadScarlettWanted (f);
        inputs::saveScarlettWanted (false, f);
        const bool off = ! inputs::loadScarlettWanted (f) && f.loadFileAsString().contains ("scarlett=straight");
        inputs::saveScarlettWanted (true, f);
        const bool on = inputs::loadScarlettWanted (f);
        check (fresh && off && on, "inputs: Tom's choice is kept in input-patch.txt (scarlett=scarlett or straight), and with no file a Scarlett gets the layout");
    }

    // ---- the sound: the Scarlett with the layout is the CQ's wiring, sample for sample ----
    {
        const auto straight = runRig (Layout::straight, 300);
        const auto moved = runRig (Layout::scarlett, 300);
        float loudest = 0.0f;
        for (const float x : straight)
            loudest = juce::jmax (loudest, std::abs (x));

        check (loudest > 0.01f && straight == moved,
               "inputs: a rig whose sockets arrive in the Scarlett's order with the layout on sends every return exactly what a rig wired the CQ's way sends, sample for sample (the layout only moves sockets, it changes no sound)");
    }

    // ---- play-through (a test of the interface itself) stays on the interface's own sockets ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        inputs::setLive (Layout::scarlett);
        engine.setPlayThrough (PlayThrough::straight);

        std::vector<std::vector<float>> ins (16, std::vector<float> (64, 0.0f)), outs (16, std::vector<float> (64, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        for (int i = 0; i < 64; ++i)
            ins[0][(size_t) i] = 0.3f;

        engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);
        const bool own = std::abs (outs[(size_t) returnToOutput (0, 16, engine.isCQ())][10] - 0.3f) < 1.0e-6f;
        const float meterIn1 = engine.takeInputPeak (7), meterRig1 = engine.takeInputPeak (0);
        inputs::setLive (Layout::straight);

        check (own && meterIn1 > 0.29f && meterRig1 == 0.0f,
               "inputs: play-through still sends the interface's In 1 to return 1, while the rig hears In 1 on its socket 8 (the Electric's)");
    }

    // ---- play-through's mix to Out 1 and 2 never takes the Loopback, which is a copy of Out 1 and 2 (17 Dec 2026) ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 14);     // not a CQ
        inputs::setLiveLoopback (8);
        engine.setPlayThrough (PlayThrough::mixToUsb);

        std::vector<std::vector<float>> ins (16, std::vector<float> (64, 0.0f)), outs (14, std::vector<float> (64, 0.0f));
        std::vector<const float*> inPtrs;
        std::vector<float*> outPtrs;
        for (auto& v : ins)  inPtrs.push_back (v.data());
        for (auto& v : outs) outPtrs.push_back (v.data());
        for (int i = 0; i < 64; ++i)
        {
            ins[0][(size_t) i] = 0.3f;
            ins[8][(size_t) i] = ins[9][(size_t) i] = 0.25f;     // the Loopback
        }

        engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 14, 64);
        const bool clean = ! engine.isCQ() && std::abs (outs[0][10] - 0.3f) < 1.0e-6f && std::abs (outs[1][10] - 0.3f) < 1.0e-6f;
        inputs::setLiveLoopback (-1);

        check (clean, "inputs: play-through's mix of inputs 1 to 10 to Out 1 and 2 leaves the Scarlett's Loopback out, so it cannot feed back on itself");
        check (returnName (0, false) == "Return 1 (Out 1)" && returnName (4, false) == "Return 5 (IEM 1 L)" && returnName (0, true) == returnName (0),
               "inputs: the Latency tab names returns by the board's sockets on any interface but the CQ, and keeps the CQ's own names on the CQ");
    }

    // ---- the preamps are the unit's: Gain goes to the socket the lead is in ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        inputs::setLive (Layout::scarlett);
        std::vector<std::pair<int, float>> told;
        auto pretend = std::make_unique<TellingPreamps>();
        pretend->told = &told;
        engine.preamps().setBackend (std::move (pretend));

        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
            ch.on = false;
        s.channel[3].on = true;             // Electric, on the rig's socket 8: the Scarlett's In 1
        s.channel[3].gainDb = 30.0f;
        s.channel[3].preampLayout = (int) Layout::scarlett;      // set with the layout on (as the page stamps it)
        s.channel[0].on = true;             // Vocal, on the rig's socket 6: In 2
        s.channel[0].socket = 5;
        engine.mixer().setAll (s);
        engine.mixer().setOn (true);
        engine.preamps().follow (engine.mixer());

        const bool toIn1 = told.size() == 1 && told[0].first == 0 && std::abs (told[0].second - 30.0f) < 0.01f;
        const bool canIn2 = engine.preamps().forChannel (engine.mixer().setup(), 0).gain;     // In 2 has a Gain on the pretend unit, the rig's socket 6 would not
        const auto report = engine.preamps().reportText (engine.mixer().setup());
        inputs::setLive (Layout::straight);

        check (toIn1 && canIn2 && report.contains ("In 1 (channel 4)"),
               "inputs: with the Scarlett layout a channel's Gain goes to the Scarlett socket its lead is in (the Electric's to In 1), its 48 V and Inst likewise, and the report names the socket as engraved");
    }

    // ---- a Gain saved for another socket stays there (the W1, 12 Dec 2026: an act from build 426 moved In 4 to 0 dB) ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        inputs::setLive (Layout::scarlett);
        std::vector<std::pair<int, float>> told;
        auto pretend = std::make_unique<TellingPreamps>();
        pretend->told = &told;
        engine.preamps().setBackend (std::move (pretend));

        // An act saved before the layout: channel on the rig's socket 1 with Gain 0, set when socket 1 was the unit's In 1.
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
            ch.on = false;
        s.channel[5].on = true;
        s.channel[5].socket = 0;            // under the Scarlett layout the rig's socket 1 is In 3
        s.channel[5].gainDb = 0.0f;
        engine.mixer().setAll (s);
        engine.mixer().setOn (true);
        engine.preamps().follow (engine.mixer());
        const bool leftAlone = told.empty();
        const auto report = engine.preamps().reportText (engine.mixer().setup());
        const bool said = report.contains ("NOT SENT") && report.contains ("Scarlett inputs off") && report.contains ("(In 1)") && report.contains ("use them on In 3");

        // Set again from the page: it now belongs to In 3, is sent there and is saved with the act.
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gigrig-preampin-check");
        root.deleteRecursively();
        root.getChildFile ("Songs").createDirectory();
        root.getChildFile ("Presets").createDirectory();
        PedalInput pedal;
        SongBook book (engine, root.getChildFile ("Songs"), root.getChildFile ("Presets"));
        RemoteApi api (engine, pedal, book);
        const bool heldShown = (bool) api.state()["mixer"]["channels"][5]["gainHeld"] && ! (bool) api.state()["mixer"]["channels"][0]["gainHeld"];
        const auto r = api.command (juce::JSON::parse (R"({"op":"mix.ch","c":5,"key":"gain","value":12})"));
        engine.preamps().follow (engine.mixer());
        const bool heldGone = ! (bool) api.state()["mixer"]["channels"][5]["gainHeld"];
        const auto& ch = engine.mixer().setup().channel[5];
        const bool setHere = (bool) r.getProperty ("ok", false) && ch.preampLayout == (int) Layout::scarlett && told.size() == 1 && told[0].first == 2
                             && engine.mixer().stateText().contains ("preamplayout=scarlett");

        // Read back from a file, the socket it belongs to comes with it; a file without the key reads as "not said".
        Mixer back, older;
        back.loadStateText (engine.mixer().stateText());
        older.loadStateText (engine.mixer().stateText().replace ("preamplayout=scarlett\n", ""));
        const bool olderNotHere = ! PreampControl::belongsHere (older.setup().channel[5]);       // read while the layout is on
        inputs::setLive (Layout::straight);
        const bool olderStraight = PreampControl::belongsHere (older.setup().channel[5]);       // and with it off, as before
        root.deleteRecursively();

        check (leftAlone && said && heldShown && heldGone && setHere && back.setup().channel[5].preampLayout == (int) Layout::scarlett && older.setup().channel[5].preampLayout == -1
                 && olderNotHere && olderStraight,
               "inputs: a channel whose Gain, Inst and 48 V were set under another input layout (an act from before the layout) leaves the preamp it now comes from alone and the report says so; set again, they belong to the layout in use, are sent and are saved (preamplayout=); an older act reads as set with no layout; the page is told (gainHeld) until it is set again");
    }

    // ---- the switch, from the page, and the emergency rate switch's rules ----
    {
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.inputPatchFile = root.getChildFile ("page input-patch.txt");
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
        const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

        const auto rig = api.state()["rig"];
        const bool shown = rig["ins"].size() == numMixSockets && rig["ins"][7].toString() == "In 8" && (int) rig["inOrder"][0] == 1
                           && rig["layout"].toString() == "straight" && ! (bool) rig["layoutCan"] && rig["rateWhyNot"].toString().isNotEmpty();

        const auto off = cmd (R"({"op":"audio.inputs","layout":"straight"})");
        const bool keptOff = fine (off) && ! engine.scarlettLayoutWanted() && ! inputs::loadScarlettWanted (engine.inputPatchFile)
                             && inputs::live() == Layout::straight && ! fine (cmd (R"({"op":"audio.inputs","layout":"sideways"})"));
        const auto on = cmd (R"({"op":"audio.inputs","layout":"scarlett"})");
        const bool keptOn = fine (on) && engine.scarlettLayoutWanted() && inputs::loadScarlettWanted (engine.inputPatchFile)
                            && inputs::live() == Layout::straight;      // the pretend device is no Scarlett: kept for when one is open

        check (shown && keptOff && keptOn,
               "inputs: the page is told each socket's name and the interface's order; audio.inputs keeps Tom's choice and moves nothing on an interface that is not a Scarlett");

        const auto badRate = cmd (R"({"op":"audio.rate","rate":44100})");
        const auto pretendRate = cmd (R"({"op":"audio.rate","rate":48000})");
        check (! fine (badRate) && badRate["error"].toString().contains ("48000") && ! fine (pretendRate) && engine.sampleRate() == 96000.0
                 && AudioEngine::standardBufferFor (96000.0) == 64 && AudioEngine::standardBufferFor (48000.0) == 32,
               "inputs: the rate switch takes only 48 kHz or 96 kHz, with the buffer that goes with each (64 at 96 kHz, 32 at 48 kHz), and changes nothing it cannot open again");
    }

    // ---- the unit's outputs play the rig's returns: the headphone sockets the in-ears, OUT 1 to 4 with no Direct monitor ----
    {
        auto cardOwned = std::make_unique<RoutingCard>();
        auto* card = cardOwned.get();
        ScarlettPreamps scarlett ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        scarlett.lookAgainMs = 0;
        scarlett.poll();

        bool pinned = true;
        for (int o = 0; o < 8; ++o)
            pinned = pinned && card->playing (o) == "PCM " + juce::String (o + 1);
        const auto firstWrites = card->writes.size();
        const bool said = scarlett.detail().contains ("Headphone sockets: set: outputs 1 to 8 play the rig's returns 1 to 8")
                          && scarlett.detail().contains ("out 1 was Mix A") && scarlett.detail().contains ("out 5 was Mix A")
                          && scarlett.detail().contains ("S/PDIF 1 was PCM 5") && scarlett.detail().contains ("S/PDIF 2 was PCM 6");
        const bool quietAtFirst = scarlett.warning().isEmpty() && scarlett.routePutBacks() == 0;

        // Changed on the unit afterwards (Direct monitor, Focusrite's own preset): put back at the next look, and the screens warn.
        card->controls[ScarlettPreamps::outputRoute (0)].value = card->sources.indexOf ("Mix A");
        scarlett.routeCheckMs = 0;
        scarlett.poll();
        const bool putBack = card->playing (0) == "PCM 1" && scarlett.routePutBacks() == 1 && scarlett.warning().contains ("out 1 was Mix A")
                             && scarlett.detail().contains ("put back 1 time(s)");
        scarlett.warnFor = 0;
        const bool warnEnds = scarlett.warning().isEmpty();

        // Looked at again (a helper that restarted): nothing more is written once it is right.
        ScarlettPreamps again ("Scarlett 18i16 4th Gen", std::unique_ptr<CardControls> (new RoutingCard (*card)));
        again.poll();

        // Another model is left as it is.
        auto otherOwned = std::make_unique<RoutingCard>();
        auto* other = otherOwned.get();
        ScarlettPreamps bigger ("Scarlett 18i20 4th Gen", std::move (otherOwned));
        bigger.poll();

        // The phone feed's S/PDIF output: pinned to PCM 9 and 10 with the rest, and put back the same way.
        const bool phonePinned = card->spdif (0) == "PCM 9" && card->spdif (1) == "PCM 10"
                                 && scarlett.detail().contains ("S/PDIF out plays PCM 9 and 10 (the phone feed)");

        check (pinned && phonePinned && firstWrites == 8 && said && quietAtFirst && putBack && warnEnds
                 && again.routeWrites() == 0 && again.detail().contains ("Headphone sockets: right") && again.warning().isEmpty()
                 && other->writes.empty() && other->playing (0) == "Mix A" && other->playing (4) == "Mix A",
               "inputs: on an 18i16 analogue outputs 1 to 8 are set to play the rig's returns 1 to 8 (OUT 1 to 4 and the in-ears, the unit's own mixer and Direct monitor out of the road) and the S/PDIF output PCM 9 and 10 (the phone feed), a change made on the unit is put back and warned about for a while, nothing more is written once right, the report says what it did, and other models are left alone");
    }

    // ---- the phone feed (14 Dec 2026): a unit without the S/PDIF controls still has its eight outputs right; only an 18i16 with returns 9 and 10 carries it ----
    {
        auto cardOwned = std::make_unique<RoutingCard>();
        auto* card = cardOwned.get();
        card->controls.erase (ScarlettPreamps::spdifRoute (0));
        card->controls.erase (ScarlettPreamps::spdifRoute (1));
        ScarlettPreamps scarlett ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        scarlett.lookAgainMs = 0;
        scarlett.poll();

        bool pinned = true;
        for (int o = 0; o < 8; ++o)
            pinned = pinned && card->playing (o) == "PCM " + juce::String (o + 1);

        // Looked at again: the eight are right, so nothing is "put back" and no warning, though the S/PDIF controls are missing.
        scarlett.routeCheckMs = 0;
        scarlett.poll();

        check (pinned && scarlett.routePutBacks() == 0 && scarlett.warning().isEmpty()
                 && scarlett.detail().contains ("PHONE FEED NOT ROUTED") && ! scarlett.detail().contains ("NOT RIGHT")
                 && ScarlettPreamps::phoneOutputFor ("Scarlett 18i16 4th Gen", 14) == 8
                 && ScarlettPreamps::phoneOutputFor ("Scarlett 18i16 4th Gen", 8) == -1
                 && ScarlettPreamps::phoneOutputFor ("Scarlett 18i20 4th Gen", 16) == -1
                 && ScarlettPreamps::phoneOutputFor ("CQ12T", 16) == -1,
               "inputs: the phone feed's S/PDIF routing is an extra: missing, it is reported on its own and never spoils the eight outputs; "
               "only an 18i16 that opened outputs 9 and 10 sends the phone feed");
    }

    // ---- firmware 3.0 (the W1, 12 Dec 2026): the monitor groups' sources are pinned too, and a Master far down is warned about ----
    {
        auto cardOwned = std::make_unique<RoutingCard>();
        auto* card = cardOwned.get();
        juce::StringArray groupItems;
        for (int i = 1; i <= 18; ++i) groupItems.add ("PCM " + juce::String (i));
        for (int i = 1; i <= 8; ++i)  groupItems.add ("Analogue " + juce::String (i));
        groupItems.add ("Mix A");
        groupItems.add ("Mix B");
        CardControls::Info g;
        g.exists = true; g.kind = CardControls::Info::Kind::enumerated; g.items = groupItems;
        for (int o = 0; o < 8; ++o)
            card->controls["Main Group Output " + juce::String (o + 1) + " Source Playback Enum"] = { g, (long) groupItems.indexOf (o % 2 == 0 ? "Mix A" : "Mix B") };
        CardControls::Info m;
        m.exists = true; m.kind = CardControls::Info::Kind::integer; m.min = -127; m.max = 0;
        card->controls["Master Playback Volume"] = { m, -127 };

        ScarlettPreamps scarlett ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        scarlett.lookAgainMs = 0;
        scarlett.poll();

        bool grouped = true;
        for (int o = 0; o < 8; ++o)
            grouped = grouped && card->controls["Main Group Output " + juce::String (o + 1) + " Source Playback Enum"].value == groupItems.indexOf ("PCM " + juce::String (o + 1));
        const bool said = scarlett.detail().contains ("main group out 1 was Mix A") && scarlett.detail().contains ("Master -127 dB (down)");
        const bool warned = scarlett.warning().contains ("turned down 127 dB");

        card->controls["Master Playback Volume"].value = 0;
        scarlett.routeCheckMs = 0;
        scarlett.poll();
        const bool quietAfter = scarlett.warning().isEmpty() && scarlett.detail().contains ("Master 0 dB (fully up)")
                                && scarlett.detail().contains ("set by the rig at the start, the unit had: ") && scarlett.detail().contains ("main group out 1 was Mix A");

        check (grouped && said && warned && quietAfter,
               "inputs: on firmware 3.0 the Main group's source for each of outputs 1 to 8 is pinned to the rig's return too (it had OUT 1 and 2 on the unit's own mix), "
               "and a Master or monitor knob far down shows a warning until it is turned up; the report keeps what the unit had after the next look");
    }

    // ---- the Scarlett's Loopback (12 Dec 2026, found on the W1): its inputs 9 and 10 carry OUT 1 and 2 back, and are heard as silence ----
    {
        // A rig with the layout on, tones on rig sockets 1 to 8, a channel on rig socket 9 and one on 10, and `onLoop` (or nothing) on the
        // unit's inputs 9 and 10. `loop` = whether the interface has a Loopback there.
        const auto run = [] (bool loop, float onLoop, juce::StringArray* said)
        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            inputs::setLive (Layout::scarlett);
            inputs::setLiveLoopback (loop ? 8 : -1);
            auto& mixer = engine.mixer();
            mixer.setOn (true);
            for (int c : { firstSpareChannel, firstSpareChannel + 1 })
            {
                auto ch = mixer.setup().channel[(size_t) c];
                ch.on = true;
                ch.socket = c == firstSpareChannel ? 8 : 9;
                ch.faderDb = 0.0f;
                mixer.setChannel (c, ch);
            }

            std::vector<std::vector<float>> ins (16, std::vector<float> (64, 0.0f)), outs (16, std::vector<float> (64, 0.0f));
            std::vector<const float*> inPtrs;
            std::vector<float*> outPtrs;
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());

            std::vector<float> heard;
            juce::int64 t = 0;
            for (int b = 0; b < 200; ++b)
            {
                for (int u = 0; u < 10; ++u)
                    for (int i = 0; i < 64; ++i)
                        ins[(size_t) u][(size_t) i] = (u < 8 ? 0.1f : onLoop) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * (110.0 + 37.0 * u) * (double) (t + i) / 96000.0);
                t += 64;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);
                for (auto& o : outs)
                    heard.insert (heard.end(), o.begin(), o.end());
            }

            if (said != nullptr)
                *said = engine.loopbackWarnings();
            inputs::setLive (Layout::straight);
            inputs::setLiveLoopback (-1);
            return heard;
        };

        juce::StringArray warned, notWarned;
        const auto loudLoop = run (true, 0.5f, &warned);
        const auto quietLoop = run (true, 0.0f, nullptr);
        const auto noLoopQuiet = run (false, 0.0f, &notWarned);
        const auto noLoopLoud = run (false, 0.5f, nullptr);

        inputs::setLive (Layout::scarlett);
        inputs::setLiveLoopback (inputs::loopbackFirst ("Scarlett 18i16 4th Gen, USB Audio"));
        const bool labels = inputs::label (8) == "Loop 1" && inputs::label (9) == "Loop 2" && inputs::label (7) == "In 1" && inputs::isLoopback (8)
                            && ! inputs::isLoopback (10) && ! inputs::isLoopback (-1);
        inputs::setLive (Layout::straight);
        inputs::setLiveLoopback (-1);
        const bool models = inputs::loopbackFirst ("Scarlett 18i16 4th Gen, USB Audio") == 8 && inputs::loopbackFirst ("Scarlett 18i20 4th Gen") == 8
                            && inputs::loopbackFirst ("Scarlett 16i16 4th Gen") == 6 && inputs::loopbackFirst ("CQ12T, USB Audio") == -1
                            && inputs::loopbackFirst ("Focusrite USB ASIO") == -1 && inputs::label (8) == "In 9";

        check (loudLoop == quietLoop && quietLoop == noLoopQuiet && noLoopLoud != noLoopQuiet && labels && models
                 && warned.size() == 2 && warned[0].contains ("Loop 1") && warned[0].contains ("silent") && notWarned.isEmpty(),
               "inputs: the Scarlett's Loopback (its inputs 9 and 10, a copy of OUT 1 and 2) is heard as silence, so a channel left on it can never feed "
               "the mix back into itself (the rig sends exactly what it sends with nothing there, and nothing else changes); the screens call them Loop 1 "
               "and Loop 2 and warn about a channel on one; the CQ and every other interface have none");
    }

    inputs::setLive (Layout::straight);
    root.deleteRecursively();
}

} // namespace gigrig
