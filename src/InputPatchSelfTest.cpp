#include "AudioEngine.h"
#include "InputPatch.h"
#include "Pedal.h"
#include "PreampControl.h"
#include "RemoteApi.h"
#include "ScarlettPreamps.h"
#include "SongBook.h"

#include <cmath>
#include <functional>
#include <map>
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
        }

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

        // Tom's plan (docs/linux-setup.md): In 1 electric, In 3 his vocal, In 4 the duo partner's vocal, In 7 the acoustic,
        // landing on the CQ's numbers that every saved act and song names (electric 8, vocal 6, duo vocal 1, acoustic 7).
        const auto d = defaultMixerSetup();
        const auto socketOf = [&d] (const char* name) { for (const auto& ch : d.channel) if (ch.name == name) return ch.socket; return -2; };
        check (inputs::unitOf (Layout::scarlett, socketOf ("Electric")) == 0 && inputs::unitOf (Layout::scarlett, socketOf ("Vocal")) == 2
                 && inputs::unitOf (Layout::scarlett, socketOf ("Duo vocal")) == 3 && inputs::unitOf (Layout::scarlett, socketOf ("Acoustic")) == 6
                 && inputs::unitOf (Layout::scarlett, socketOf ("Stomp")) == socketOf ("Stomp") && inputs::unitOf (Layout::scarlett, socketOf ("Bass")) == socketOf ("Bass"),
               "inputs: with the Scarlett layout the starting act's Electric hears In 1, Vocal In 3, Duo vocal In 4 and Acoustic In 7, and the stomp and bass made inside the rig keep their own sockets");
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
        const bool named = inputs::label (7) == "In 1" && inputs::label (5) == "In 3" && inputs::label (0) == "In 4" && inputs::label (9) == "In 10"
                           && inputs::label (7, "Socket") == "Socket 1" && inputs::label (-1) == "none"
                           && inputs::reportName (7) == "socket 8 (In 1)" && inputs::reportLine().contains ("In 1->8");
        const bool listed = order == std::vector<int> { 7, 4, 5, 0, 1, 2, 6, 3, 8, 9 };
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
        s.channel[0].on = true;             // Vocal, on the rig's socket 6: In 3
        s.channel[0].socket = 5;
        engine.mixer().setAll (s);
        engine.mixer().setOn (true);
        engine.preamps().follow (engine.mixer());

        const bool toIn1 = told.size() == 1 && told[0].first == 0 && std::abs (told[0].second - 30.0f) < 0.01f;
        const bool canIn3 = engine.preamps().forChannel (engine.mixer().setup(), 0).gain;     // In 3 has a Gain on the pretend unit, the rig's socket 6 would not
        const auto report = engine.preamps().reportText (engine.mixer().setup());
        inputs::setLive (Layout::straight);

        check (toIn1 && canIn3 && report.contains ("In 1 (channel 4)"),
               "inputs: with the Scarlett layout a channel's Gain goes to the Scarlett socket its lead is in (the Electric's to In 1), its 48 V and Inst likewise, and the report names the socket as engraved");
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

    // ---- the headphone sockets play the in-ears ----
    {
        auto cardOwned = std::make_unique<RoutingCard>();
        auto* card = cardOwned.get();
        ScarlettPreamps scarlett ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        scarlett.lookAgainMs = 0;
        scarlett.poll();

        bool ears = true;
        for (int o = 4; o < 8; ++o)
            ears = ears && card->playing (o) == "PCM " + juce::String (o + 1);
        const bool restAlone = card->playing (0) == "Mix A" && card->playing (1) == "Mix B" && card->playing (2) == "PCM 3" && card->playing (3) == "PCM 4";
        const auto firstWrites = card->writes.size();
        const bool said = scarlett.detail().contains ("Headphone sockets: set to the rig's returns 5 to 8") && scarlett.detail().contains ("out 5 was Mix A");

        // Looked at again (a helper that restarted): nothing more is written once it is right.
        ScarlettPreamps again ("Scarlett 18i16 4th Gen", std::unique_ptr<CardControls> (new RoutingCard (*card)));
        again.poll();

        // Another model is left as it is.
        auto otherOwned = std::make_unique<RoutingCard>();
        auto* other = otherOwned.get();
        ScarlettPreamps bigger ("Scarlett 18i20 4th Gen", std::move (otherOwned));
        bigger.poll();

        check (ears && restAlone && firstWrites == 4 && said && again.routeWrites() == 0 && again.detail().contains ("Headphone sockets: right")
                 && other->writes.empty() && other->playing (4) == "Mix A",
               "inputs: on an 18i16 the headphone sockets (analogue outputs 5 to 8) are set to play the rig's returns 5 to 8 (In-ears 1 and 2), once, nothing else of the unit's routing is touched, the report says what it did, and other models are left alone");
    }

    inputs::setLive (Layout::straight);
    root.deleteRecursively();
}

} // namespace gigrig
