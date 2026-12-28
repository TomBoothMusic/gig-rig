#include "AudioEngine.h"
#include "Pedal.h"
#include "PreampControl.h"
#include "RemoteApi.h"
#include "ScarlettPreamps.h"
#include "SongBook.h"

#include <cmath>
#include <functional>
#include <map>
#include <vector>

// Checks for the interface's preamp Gain (7 Dec 2026, src/PreampControl.h, docs/mixer.md "Gain"), run by the automatic
// builds. No interface can be set from the rig yet, so the first half proves that "no control" really is nothing: no
// order taken, nothing saved, nothing sent, the act files as before. The second half plugs in a pretend interface, which
// is the only test the plumbing gets until a real one is bought: the right preamp is told the right figure, once.

namespace gigrig
{

namespace
{
    /** A pretend interface: In 1 to In 4 have a Gain of 0 to 60 dB (In 1 and 2 have 48 V), the rest have none. It notes all it is told. */
    struct PretendPreamps final : PreampBackend
    {
        struct Told { int socket; float db; };
        std::vector<Told>* told = nullptr;
        int* phantoms = nullptr;
        int refuseSocket = -1;

        juce::String name() const override                  { return "Pretend interface"; }
        Socket socket (int s) const override                { return s >= 0 && s < 4 ? Socket { true, 0.0f, 60.0f, s < 2 } : Socket {}; }
        bool setGain (int s, float db) override             { told->push_back ({ s, db }); return s != refuseSocket; }
        bool setPhantom (int, bool) override                { ++*phantoms; return true; }
    };

    /** A pretend Scarlett 18i16 card, with the controls fcp-server makes (names and ranges from its fcp-alsa-map-821c.json):
        Line In 1 to 4 have Gain (0 to 70 steps, 0 to 69 dB), 48 V, Air (Off, Presence, Presence + Drive), Safe and Auto Gain (switch + status), Line In 1 and 2 have Line / Inst. `helper` false =
        fcp-server not running: the card is there with none of them. */
    struct PretendCard final : CardControls
    {
        struct Control { Info info; long value = 0; };
        bool there = true, helper = true;
        int opens = 0;
        std::map<juce::String, Control> controls;
        std::vector<std::pair<juce::String, long>> writes;

        PretendCard()
        {
            for (int s = 0; s < 4; ++s)
            {
                Info g;
                g.exists = true; g.kind = Info::Kind::integer; g.min = 0; g.max = 70; g.hasDb = true; g.minDb = 0.0f; g.maxDb = 69.0f;
                controls[ScarlettPreamps::gainControl (s)] = { g, 10 };
                Info p;
                p.exists = true; p.kind = Info::Kind::boolean;
                controls[ScarlettPreamps::phantomControl (s)] = { p, 0 };
                Info a;
                a.exists = true; a.kind = Info::Kind::enumerated; a.items = { "Off", "Presence", "Presence + Drive" };
                controls[ScarlettPreamps::airControl (s)] = { a, 0 };
                Info f;
                f.exists = true; f.kind = Info::Kind::boolean;
                controls[ScarlettPreamps::safeControl (s)] = { f, 0 };
                controls[ScarlettPreamps::autoControl (s)] = { f, 0 };
                Info w;
                w.exists = true; w.kind = Info::Kind::enumerated;
                w.items = { "Success", "DRover", "MinGainLimit", "DRunder", "MaxGainLimit", "Clipped", "Cancelled", "Root" };
                controls[ScarlettPreamps::autoStatusControl (s)] = { w, 0 };
                if (s < 2)
                {
                    Info l;
                    l.exists = true; l.kind = Info::Kind::enumerated; l.items = { "Line", "Inst" };
                    controls[ScarlettPreamps::instControl (s)] = { l, 0 };
                }
            }
            Info clock;
            clock.exists = true; clock.kind = Info::Kind::enumerated; clock.items = { "Internal", "S/PDIF" };
            controls["Clock Source Clock Source"] = { clock, 0 };
        }

        bool live (const juce::String& n) const     { return there && (helper || n.startsWith ("Clock")) && controls.count (n) > 0; }
        bool open() override                        { ++opens; return there; }
        juce::String cardName() const override      { return "Scarlett 18i16 4th Gen (card 1)"; }
        Info info (const juce::String& n) const override   { return live (n) ? controls.at (n).info : Info {}; }
        bool read (const juce::String& n, long& v) override { if (! live (n)) return false; v = controls[n].value; return true; }
        bool write (const juce::String& n, long v) override { if (! live (n)) return false; controls[n].value = v; writes.push_back ({ n, v }); return true; }
        int writesTo (const juce::String& part) const { int k = 0; for (const auto& w : writes) k += w.first.contains (part) ? 1 : 0; return k; }
    };
}

void runPreampSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test preamp gain");
    root.deleteRecursively();
    const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
    songDir.createDirectory();
    presetDir.createDirectory();

    const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };
    const auto channelOf = [] (const juce::var& state, int c) { return state["mixer"]["channels"][c]; };

    // ---- the files: no Gain, no line; a Gain is one line; an older act holds none ----
    {
        Mixer mixer;
        const auto plain = mixer.actText();
        auto s = defaultMixerSetup();
        s.channel[0].gainDb = 32.5f;
        mixer.setAll (s);
        Mixer other;
        other.loadStateText (mixer.stateText());
        Mixer odd;
        odd.loadStateText ("[channel 1]\ngain=500\n[channel 2]\ngain=-7\n[channel 3]\ntrim=3\n");
        Mixer back;
        back.loadStateText (mixer.stateText());
        back.loadStateText (plain);

        check (defaultMixerSetup().channel[0].gainDb == gainNotSet && ! plain.contains ("gain=") && mixer.actText().contains ("\ngain=32.50\n")
                 && other.setup().channel[0].gainDb == 32.5f && other.setup().channel[1].gainDb == gainNotSet
                 && odd.setup().channel[0].gainDb == 80.0f && odd.setup().channel[1].gainDb == 0.0f && odd.setup().channel[2].gainDb == gainNotSet
                 && back.setup().channel[0].gainDb == gainNotSet,
               "gain: a channel's preamp Gain is one line in the act (gain), written only once it has been set, so an act with none saves exactly as before; an act without the line holds no Gain, also when loaded over one that had; a figure out of range is brought inside it");
    }

    // ---- no control (every rig today): nothing taken, nothing saved, nothing sent ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        engine.mixer().setOn (true);
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };

        auto& preamps = engine.preamps();
        const auto actBefore = engine.mixer().actText();
        const auto answer = cmd (R"({"op":"mix.ch","c":0,"key":"gain","value":30})");
        engine.tick();
        const auto state = api.state();
        const auto p = state["mixer"]["preamp"];
        bool anyOk = false;
        for (int c = 0; c < numMixChannels; ++c)
            anyOk = anyOk || (bool) channelOf (state, c)["gainOk"] || preamps.forChannel (engine.mixer().setup(), c).gain;

        check (makePreampBackend ("Simulated device") == nullptr && makePreampBackend ({}) == nullptr && ! preamps.hasControl() && preamps.name() == "No control"
                 && ! fine (answer) && answer["error"].toString().contains ("Trim")
                 && engine.mixer().setup().channel[0].gainDb == gainNotSet && engine.mixer().actText() == actBefore
                 && preamps.sentCount() == 0 && ! anyOk
                 && ! (bool) p["control"] && p["name"].toString() == "No control" && (bool) p["show"] == PreampControl::showWithoutControl
                 && ! (bool) channelOf (state, 0)["gainSet"]
                 && preamps.reportText (engine.mixer().setup()).contains ("no control"),
               "gain: with no interface the rig can set (every rig today) there is no control: the Gain order is refused in a sentence that points at Trim, nothing is saved, nothing is sent, no channel is offered a Gain, and the page and the report say \"no control\"");
    }

    // ---- a pretend interface: the right preamp is told the right figure, once ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };

        std::vector<PretendPreamps::Told> told;
        int phantoms = 0;
        auto pretend = std::make_unique<PretendPreamps>();
        pretend->told = &told;
        pretend->phantoms = &phantoms;
        auto* unit = pretend.get();

        auto& mixer = engine.mixer();
        auto& preamps = engine.preamps();
        preamps.setBackend (std::move (pretend));

        // Channel 1 on In 1, channel 2 on In 2, channel 3 on In 6 (no preamp the rig can set), and an in-ear channel sharing In 1.
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
            ch.on = false;
        s.channel[0].on = s.channel[1].on = s.channel[2].on = true;
        s.channel[0].socket = 0;
        s.channel[1].socket = 1;
        s.channel[2].socket = 5;
        int iemChannel = -1;
        for (int c = 0; c < numMixChannels; ++c)
            if (s.channel[(size_t) c].iem != 0 && iemChannel < 0)
                iemChannel = c;
        if (iemChannel >= 0)
        {
            s.channel[(size_t) iemChannel].on = true;
            s.channel[(size_t) iemChannel].socket = 0;
            s.channel[(size_t) iemChannel].gainDb = 55.0f;     // never obeyed: the voice on the socket speaks for it
        }
        mixer.setAll (s);

        // Mixer off: the preamps are left alone. On, and still nothing: no channel's Gain has ever been set.
        mixer.setOn (false);
        engine.tick();
        const bool quietWhileOff = told.empty();
        mixer.setOn (true);
        engine.tick();
        const bool quietUnset = told.empty();

        const auto first = cmd (R"({"op":"mix.ch","c":0,"key":"gain","value":32.5})");
        const bool toldAtOnce = told.size() == 1 && told[0].socket == 0 && told[0].db == 32.5f;
        engine.tick();
        engine.tick();
        const bool toldOnce = told.size() == 1;

        const auto tooHigh = cmd (R"({"op":"mix.ch","c":1,"key":"gain","value":95})");
        const bool clamped = told.size() == 2 && told[1].socket == 1 && told[1].db == 60.0f && mixer.setup().channel[1].gainDb == 60.0f;

        const auto noPreamp = cmd (R"({"op":"mix.ch","c":2,"key":"gain","value":20})");
        const auto inEar = iemChannel >= 0 ? cmd ("{\"op\":\"mix.ch\",\"c\":" + juce::String (iemChannel) + ",\"key\":\"gain\",\"value\":20}") : juce::var();
        const bool refused = ! fine (noPreamp) && noPreamp["error"].toString().contains ("In 6") && told.size() == 2 && mixer.setup().channel[2].gainDb == gainNotSet
                               && (iemChannel < 0 || (! fine (inEar) && mixer.setup().channel[(size_t) iemChannel].gainDb == 55.0f));

        // The channel moves to another socket: that socket's preamp is told, and the one it left is not touched again.
        cmd (R"({"op":"mix.ch","c":0,"key":"socket","value":3})");
        const bool moved = told.size() == 3 && told[2].socket == 2 && told[2].db == 32.5f;

        // Another fader moves: no preamp is told anything.
        cmd (R"({"op":"mix.ch","c":0,"key":"fader","value":-6})");
        cmd (R"({"op":"mix.ch","c":0,"key":"trim","value":4})");
        engine.tick();
        const bool onlyGain = told.size() == 3;

        // A unit that does not take a figure is asked once, and it is counted.
        unit->refuseSocket = 1;
        cmd (R"({"op":"mix.ch","c":1,"key":"gain","value":40})");
        engine.tick();
        engine.tick();
        const bool askedOnce = told.size() == 4 && preamps.failedCount() == 1 && preamps.sentCount() == 4;

        const auto state = api.state();
        const auto c0 = channelOf (state, 0), c2 = channelOf (state, 2);
        const bool page = (bool) state["mixer"]["preamp"]["control"] && state["mixer"]["preamp"]["name"].toString() == "Pretend interface"
                            && (bool) c0["gainOk"] && (bool) c0["gainSet"] && (double) c0["gain"] == 32.5 && (double) c0["gainMin"] == 0.0 && (double) c0["gainMax"] == 60.0
                            && ! (bool) c2["gainOk"] && ! (bool) c2["gainSet"]
                            && (iemChannel < 0 || ! (bool) channelOf (state, iemChannel)["gainOk"]);

        check (quietWhileOff && quietUnset, "gain: with the mixer off no preamp is told anything, and a channel whose Gain has never been set leaves its preamp as the interface has it");
        check (fine (first) && toldAtOnce && toldOnce, "gain: a Gain set on a channel's page reaches the preamp of that channel's socket at once, and is sent once, not again at every tick");
        check (fine (tooHigh) && clamped, "gain: a Gain past the interface's range is brought inside it, in what is sent and in what is saved");
        check (refused, "gain: a socket with no preamp the rig can set, and an in-ear channel (it shares its voice's socket), are refused in a sentence and hold nothing");
        check (moved && onlyGain, "gain: a channel that moves to another socket takes its Gain to that socket's preamp, and a fader or Trim that moves tells no preamp anything");
        check (askedOnce, "gain: an interface that does not take a figure is asked once, not again and again, and the report counts it");
        check (page && preamps.reportText (mixer.setup()).contains ("Pretend interface"), "gain: the page is told which channels have a Gain the rig can set, its range, and the interface's name");
        check (phantoms == 0, "gain: setting Gain, moving sockets and faders never switches 48 V (Tom's rule: only a screen switches it, after asking)");

        // An act saved before Gain, loaded on a rig that has control: no preamp moves.
        const auto before = told.size();
        mixer.setAll (defaultMixerSetup());
        engine.tick();
        check (told.size() == before, "gain: an act that holds no Gain (every act saved before this) moves no preamp when it is loaded");

        // The interface goes: back to no control, and the saved Gain stays in the act for when it returns.
        auto keep = defaultMixerSetup();
        keep.channel[0].socket = 0;
        keep.channel[0].on = true;
        keep.channel[0].gainDb = 28.0f;
        mixer.setAll (keep);
        preamps.setBackend (nullptr);
        engine.tick();
        check (! preamps.hasControl() && told.size() == before && mixer.setup().channel[0].gainDb == 28.0f && mixer.actText().contains ("gain=28.00"),
               "gain: when the interface goes there is no control again, nothing more is sent, and the act keeps its Gain");
    }

    // ---- the Scarlett backend (11 Dec 2026), against a pretend card with fcp-server's own control names ----
    {
        check (makeScarlettPreamps ("Simulated device") == nullptr && makeScarlettPreamps ("Scarlett 2i2 USB, USB Audio") == nullptr
                 && makeScarlettPreamps ("CQ12T, USB Audio") == nullptr,
               "gain: only a Scarlett 16i16, 18i16 or 18i20 (the 4th gen units Focusrite's helper knows) is given the Scarlett backend");

        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };

        auto cardOwned = std::make_unique<PretendCard>();
        auto* card = cardOwned.get();
        card->helper = false;
        auto scarlettOwned = std::make_unique<ScarlettPreamps> ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        auto* scarlett = scarlettOwned.get();
        scarlett->lookAgainMs = 0;

        auto& mixer = engine.mixer();
        auto& preamps = engine.preamps();
        preamps.phantomWaitMs = 0;      // these checks read the unit straight after a switch; the 48V mute has its own checks below
        mixer.setOn (true);
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
            ch.on = false;
        for (int c = 0; c < 3; ++c)
        {
            s.channel[(size_t) c].on = true;
            s.channel[(size_t) c].socket = c == 2 ? 4 : c;     // channel 1 on In 1, channel 2 on In 2, channel 3 on In 5 (a line input: no preamp)
        }
        s.channel[0].gainDb = 30.0f;
        mixer.setAll (s);
        preamps.setBackend (std::move (scarlettOwned));
        engine.tick();

        // fcp-server not running: the rig says so, offers nothing and writes nothing.
        const auto early = cmd (R"({"op":"mix.ch","c":0,"key":"gain","value":40})");
        const auto earlyState = api.state();
        check (preamps.hasControl() && preamps.status().contains ("fcp-server") && ! fine (early) && early["error"].toString().contains ("fcp-server")
                 && card->writes.empty() && ! (bool) channelOf (earlyState, 0)["gainOk"] && earlyState["mixer"]["preamp"]["status"].toString().contains ("fcp-server")
                 && preamps.reportText (mixer.setup()).contains ("NOT READY"),
               "gain: a Scarlett whose helper program (fcp-server) is not running is named, says in a sentence that the helper is needed, takes no order and is told nothing");

        // The helper starts after the app (it does at every switch-on): the rig finds the controls by itself.
        card->helper = true;
        engine.tick();
        const auto a = preamps.forChannel (mixer.setup(), 0), line = preamps.forChannel (mixer.setup(), 2);
        const bool found = preamps.status().isEmpty() && a.gain && a.phantom && a.inst && a.minDb == 0.0f && a.maxDb == 69.0f
                             && ! line.gain && ! line.phantom && ! line.inst && preamps.forChannel (mixer.setup(), 1).inst;
        // ... and the act's saved Gain for channel 1 goes out at once: 30 dB is step 30 / 69 * 70 = 30.43, so 30.
        const bool savedSent = card->controls[ScarlettPreamps::gainControl (0)].value == 30 && card->writesTo ("Gain") == 1;
        check (found && savedSent, "gain: once the helper runs the rig finds Gain on In 1 to 4 (0 to 69 dB), 48 V on In 1 to 4 and Inst on In 1 and 2 from the card's own controls, none on a line input, and sends the act's saved Gain");

        // A Gain from the page: 34.5 dB = step 35, written once.
        const auto g = cmd (R"({"op":"mix.ch","c":0,"key":"gain","value":34.5})");
        engine.tick();
        engine.tick();
        check (fine (g) && card->controls[ScarlettPreamps::gainControl (0)].value == 35 && card->writesTo ("Gain") == 2,
               "gain: a Gain set on the page reaches the Scarlett as the nearest of its steps (34.5 dB = step 35 of 70), once");

        // Tom turns the knob on the unit: the act takes it, and nothing is sent back to fight him.
        card->controls[ScarlettPreamps::gainControl (0)].value = 40;
        card->controls[ScarlettPreamps::gainControl (1)].value = 50;     // channel 2's Gain was never set from the rig
        engine.tick();
        engine.tick();
        const auto st = api.state();
        const auto c0 = channelOf (st, 0), c1 = channelOf (st, 1);
        const float took = mixer.setup().channel[0].gainDb;
        check (std::abs (took - 40.0f * 69.0f / 70.0f) < 0.01f && card->writesTo ("Gain") == 2 && preamps.takenFromUnitCount() == 1
                 && mixer.setup().channel[1].gainDb == gainNotSet && ! (bool) c1["gainSet"] && std::abs ((double) c1["gainNow"] - 50.0 * 69.0 / 70.0) < 0.01
                 && std::abs ((double) c0["gainNow"] - (double) took) < 0.01,
               "gain: a Gain turned on the unit itself is read back and taken into the act (a desk's way), nothing is sent back to undo it, and a channel never set from the rig only shows the unit's figure");

        // Inst: saved with the act, sent to the unit; refused where the socket has none.
        const auto inst = cmd (R"({"op":"mix.ch","c":0,"key":"inst","value":true})");
        const auto noInst = cmd (R"({"op":"mix.ch","c":2,"key":"inst","value":true})");
        engine.tick();
        check (fine (inst) && card->controls[ScarlettPreamps::instControl (0)].value == 1 && mixer.actText().contains ("\ninst=1\n")
                 && (int) channelOf (api.state(), 0)["inst"] == 1 && (bool) channelOf (api.state(), 0)["instNow"]
                 && ! fine (noInst) && mixer.setup().channel[2].inst == instNotSet,
               "gain: Inst set on the page is saved with the act (inst=1) and switches the unit's input to Inst; a socket with no Inst setting refuses it");

        // Air and Safe (12 Dec 2026, the Scarlett's own buttons): like Inst, saved with the act and sent; a press on the unit is taken in.
        {
            const auto air = cmd (R"({"op":"mix.ch","c":0,"key":"air","value":2})");
            const auto safe = cmd (R"({"op":"mix.ch","c":0,"key":"safe","value":true})");
            engine.tick();
            const auto c0 = channelOf (api.state(), 0);
            const bool sent = fine (air) && fine (safe) && card->controls[ScarlettPreamps::airControl (0)].value == 2
                              && card->controls[ScarlettPreamps::safeControl (0)].value == 1
                              && mixer.actText().contains ("\nair=2\n") && mixer.actText().contains ("\nsafe=1\n")
                              && (int) c0["airOk"] == 3 && (int) c0["air"] == 2 && (int) c0["airNow"] == 2 && (bool) c0["safeOk"] && (int) c0["safe"] == 1;

            // A channel on a socket without them (a line input) is refused, and nothing is saved.
            int lineCh = -1;
            for (int c = 0; c < numMixChannels && lineCh < 0; ++c)
                if (const auto& ch = mixer.setup().channel[(size_t) c]; ch.on && ch.iem == 0 && ch.socket >= 0 && preamps.forChannel (mixer.setup(), c).air == 0
                                                                        && preamps.channelFor (mixer.setup(), ch.socket) == c)
                    lineCh = c;
            const auto noAir = lineCh >= 0 ? cmd (R"({"op":"mix.ch","c":)" + juce::String (lineCh) + R"(,"key":"air","value":1})") : juce::var();
            const bool refused = lineCh >= 0 && ! fine (noAir) && mixer.setup().channel[(size_t) lineCh].air == instNotSet;

            // The AIR and SAFE buttons pressed on the unit itself.
            card->controls[ScarlettPreamps::airControl (0)].value = 1;
            card->controls[ScarlettPreamps::safeControl (0)].value = 0;
            const auto writesBefore = card->writes.size();
            engine.tick();
            engine.tick();
            const bool taken = mixer.setup().channel[0].air == 1 && mixer.setup().channel[0].safe == 0 && card->writes.size() == writesBefore;

            // Read back from the act file, and an act without the lines leaves them never set.
            Mixer back;
            back.loadStateText (mixer.stateText());
            Mixer older;
            older.loadStateText (mixer.stateText().replace ("\nair=1\n", "\n").replace ("\nsafe=0\n", "\n"));
            const bool kept = back.setup().channel[0].air == 1 && back.setup().channel[0].safe == 0
                              && older.setup().channel[0].air == instNotSet && older.setup().channel[0].safe == instNotSet;

            check (sent && refused && taken && kept && preamps.reportText (mixer.setup()).contains ("Air on 4, Safe on 4")
                     && preamps.reportText (mixer.setup()).contains ("Air Presence (the unit has Presence)"),
                   "gain: the Scarlett's Air (Off, Presence, Presence + Drive) and Safe set on the page are saved with the act (air=, safe=) and sent to "
                   "the unit; a socket without them refuses; AIR or SAFE pressed on the unit is taken into the act and nothing is sent back; an act "
                   "without the lines leaves them as the unit has them; the report lists them");
        }

        // Auto Gain (12 Dec 2026): a press starts the unit's own; nothing is sent to that preamp while it listens; when it ends the
        // Gain it chose goes into the act and the page says how it ended. A stop, a unit that never starts, a run that never ends.
        {
            const auto autoSw = ScarlettPreamps::autoControl (1), autoSt = ScarlettPreamps::autoStatusControl (1), gain1 = ScarlettPreamps::gainControl (1);
            const auto before = channelOf (api.state(), 1);
            const bool offered = (bool) before["autoOk"] && ! (bool) before["autoRun"] && before["autoLast"].toString().isEmpty();

            const auto go = cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":true})");
            const bool started = fine (go) && card->controls[autoSw].value == 1 && (bool) channelOf (api.state(), 1)["autoRun"];
            const auto again = cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":true})");

            // The unit listens and moves its Gain; the rig sends that preamp nothing and takes nothing yet.
            const int gainWrites = card->writesTo (gain1);
            card->controls[gain1].value = 30;
            engine.tick();
            card->controls[gain1].value = 33;
            engine.tick();
            const bool quiet = card->writesTo (gain1) == gainWrites && mixer.setup().channel[1].gainDb == gainNotSet && preamps.autoRunning (mixer.setup(), 1);

            // It ends: Success at step 33.
            card->controls[autoSw].value = 0;
            card->controls[autoSt].value = 0;
            engine.tick();
            engine.tick();
            const auto after = channelOf (api.state(), 1);
            const bool took = std::abs (mixer.setup().channel[1].gainDb - 33.0f * 69.0f / 70.0f) < 0.01f && (bool) after["gainSet"]
                              && ! (bool) after["autoRun"] && after["autoLast"].toString() == "Set" && card->controls[gain1].value == 33
                              && mixer.actText().contains ("\ngain=32.53\n") && ! mixer.actText().replace ("\nauto=", "\n").contains ("auto");      // "auto=" by itself is the channel compressor's Auto switch (28 Dec 2026), not this
            const bool reported = preamps.reportText (mixer.setup()).contains ("Auto Gain on 4")
                                  && preamps.reportText (mixer.setup()).contains ("Auto Gain last: Set (the unit said Success)");

            // A press while it listens stops it.
            cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":true})");
            const auto stop = cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":false})");
            // Tom, 13 Dec 2026: stopped by a press, the 18i16 says "Root" and the button read "Auto: Root" for good. Now it
            // goes back to plain Auto (no word), whatever the unit says; the report still has the unit's word.
            card->controls[autoSt].value = 7;   // "Root"
            engine.tick();
            const bool stopped = fine (stop) && card->controls[autoSw].value == 0 && preamps.autoWord (mixer.setup(), 1).isEmpty()
                                 && channelOf (api.state(), 1)["autoLast"].toString().isEmpty()
                                 && preamps.reportText (mixer.setup()).contains ("Auto Gain last: Stopped (the unit said Root)")
                                 && ! preamps.autoRunning (mixer.setup(), 1) && PreampControl::autoWordFor ("Root") == "Stopped";

            // A unit that never says it started, and a run that goes on far too long: "No answer", and the rig stops it.
            preamps.autoStartMs = 0;
            cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":true})");
            card->controls[autoSw].value = 0;
            engine.tick();
            const bool neverStarted = preamps.autoWord (mixer.setup(), 1) == "No answer";
            preamps.autoLimitMs = 0;
            cmd (R"({"op":"mix.ch","c":1,"key":"auto","value":true})");
            engine.tick();
            const bool cutOff = preamps.autoWord (mixer.setup(), 1) == "No answer" && card->controls[autoSw].value == 0 && ! preamps.autoRunning (mixer.setup(), 1);
            preamps.autoStartMs = 3000;
            preamps.autoLimitMs = 30000;

            // A socket without it refuses.
            int lineCh = -1;
            for (int c = 0; c < numMixChannels && lineCh < 0; ++c)
                if (const auto& ch = mixer.setup().channel[(size_t) c]; ch.on && ch.iem == 0 && ch.socket >= 0 && ! preamps.forChannel (mixer.setup(), c).autoGain
                                                                        && preamps.channelFor (mixer.setup(), ch.socket) == c)
                    lineCh = c;
            const bool refused = lineCh >= 0 && ! fine (cmd (R"({"op":"mix.ch","c":)" + juce::String (lineCh) + R"(,"key":"auto","value":true})"));

            const bool words = PreampControl::autoWordFor ("DRunder") == "Too quiet" && PreampControl::autoWordFor ("Clipped") == "Too loud"
                               && PreampControl::autoWordFor ("MaxGainLimit") == "At max" && PreampControl::autoWordFor ("") == "No answer";

            check (offered && started && ! fine (again) && quiet && took && reported && stopped && neverStarted && cutOff && refused && words,
                   "gain: Auto Gain starts the unit's own on a press and sends that preamp nothing while it listens; when it ends the Gain the unit chose is "
                   "taken into the act and the page and report say how it ended (Set, Too quiet ...); a second press stops it and the button says plain Auto again (never \"Auto: Root\"); a unit that never starts or a "
                   "run that never ends says No answer and is stopped; a socket without it refuses; nothing of it is saved");
        }

        // 48 V pressed on a channel: refused unless the page asked; then switched and saved with the act; off needs no question.
        const auto blunt = cmd (R"({"op":"mix.ch","c":1,"key":"phantom","value":true})");
        const bool stayedOff = card->controls[ScarlettPreamps::phantomControl (1)].value == 0 && mixer.setup().channel[1].phantom == instNotSet;
        const auto asked = cmd (R"({"op":"mix.ch","c":1,"key":"phantom","value":true,"sure":true})");
        engine.tick();
        const bool on = card->controls[ScarlettPreamps::phantomControl (1)].value == 1 && (bool) channelOf (api.state(), 1)["phantom"]
                          && mixer.actText().contains ("\nphantom=1\n") && (int) channelOf (api.state(), 1)["phantomAct"] == 1;
        const auto off = cmd (R"({"op":"mix.ch","c":1,"key":"phantom","value":false})");
        engine.tick();
        const bool offSaved = card->controls[ScarlettPreamps::phantomControl (1)].value == 0 && mixer.actText().contains ("\nphantom=0\n");
        const auto lineIn = cmd (R"({"op":"mix.ch","c":2,"key":"phantom","value":true,"sure":true})");
        check (! fine (blunt) && blunt["error"].toString().contains ("question") && stayedOff && fine (asked) && on && fine (off) && offSaved && ! fine (lineIn),
               "gain: 48V pressed on a channel is refused unless the page says it asked first, switches on once it did and is saved with the act (phantom=1), switches off with no question (phantom=0), and a line input has none");

        // An act that wants 48 V on (Tom, 12 Dec 2026): NEVER switched on by itself. One question for all its inputs, asked once.
        const int phantomWrites = card->writesTo ("Phantom");
        auto loud = defaultMixerSetup();
        for (int c = 0; c < 4; ++c)
        {
            loud.channel[(size_t) c].on = true;
            loud.channel[(size_t) c].socket = c;
            loud.channel[(size_t) c].gainDb = 20.0f;
            loud.channel[(size_t) c].inst = c < 2 ? 0 : instNotSet;
        }
        loud.channel[0].phantom = 1;
        loud.channel[2].phantom = 1;
        loud.channel[3].phantom = 0;
        card->controls[ScarlettPreamps::phantomControl (3)].value = 1;  // on at the unit: an act that says off switches it off at once
        Mixer withWords;
        withWords.setAll (loud);
        mixer.loadStateText (withWords.stateText());
        mixer.setOn (true);         // a whole set-up written as a file carries the mixer's own on/off: keep it on for this check
        engine.tick();
        engine.tick();
        const int askedOnce = preamps.phantomAskNumber();
        engine.tick();
        const auto question = api.live()["ask48"];
        const bool waits = card->controls[ScarlettPreamps::phantomControl (0)].value == 0 && card->controls[ScarlettPreamps::phantomControl (2)].value == 0
                             && card->controls[ScarlettPreamps::phantomControl (3)].value == 0 && card->writesTo ("Phantom") == phantomWrites + 1
                             && preamps.pendingPhantom() == std::vector<int> { 0, 2 } && preamps.phantomAskNumber() == askedOnce && askedOnce > 0
                             && (int) question["n"] == askedOnce && question["text"].toString().startsWith ("48V on In 1") && question["text"].toString().endsWith (". Are you sure?")
                             && question["text"].toString().contains (" and In 3") && preamps.reportText (mixer.setup()).contains ("WAITING for Continue")
                             && card->controls[ScarlettPreamps::gainControl (3)].value == 20 && card->controls[ScarlettPreamps::instControl (0)].value == 0;
        check (waits, "gain: an act that holds 48V on never switches it on by itself: it sets its Gains and Inst, switches off a 48V it holds off, and asks ONE short question for all its inputs (\"48V on In 1 ... and In 3. Are you sure?\"), once");

        // Tom, 25 Dec 2026: the question showed before the interface was open for good, and Continue then did nothing. While the
        // Scarlett's start-up reopen is still to come, no screen is asked and an answer is refused; afterwards the same question.
        engine.holdStartUpReopenForTest (true);
        const auto tooSoon = cmd (R"({"op":"mix.phantomGo","value":true})");
        const bool held = api.live()["ask48"].isVoid() && ! fine (tooSoon) && card->controls[ScarlettPreamps::phantomControl (0)].value == 0
                            && preamps.pendingPhantom() == std::vector<int> { 0, 2 };
        engine.holdStartUpReopenForTest (false);
        check (held && (int) api.live()["ask48"]["n"] == askedOnce,
               "gain: the 48V question waits until the interface is open for good (no question and no answer taken before the Scarlett's start-up reopen), then is asked as before");

        const auto go = cmd (R"({"op":"mix.phantomGo","value":true})");
        engine.tick();
        engine.tick();
        const bool continued = fine (go) && card->controls[ScarlettPreamps::phantomControl (0)].value == 1 && card->controls[ScarlettPreamps::phantomControl (2)].value == 1
                                 && preamps.pendingPhantom().empty() && api.live()["ask48"].isVoid() && preamps.phantomAskNumber() == askedOnce
                                 && ! fine (cmd (R"({"op":"mix.phantomGo","value":true})"));
        check (continued, "gain: Continue switches on every 48V the act asked for, the question goes, and it is not asked again");

        // The 48V button on the unit itself: taken into the act, and no question comes back for it.
        card->controls[ScarlettPreamps::phantomControl (0)].value = 0;
        engine.tick();
        engine.tick();
        check (mixer.setup().channel[0].phantom == 0 && preamps.pendingPhantom().empty() && preamps.phantomAskNumber() == askedOnce,
               "gain: 48V switched off on the unit itself is taken into the act, and the rig does not ask to switch it on again");

        // Not now: left off, not asked again until that channel's 48V is pressed.
        auto again = mixer.setup();
        again.channel[1].phantom = 1;
        mixer.setAll (again);
        mixer.setOn (true);
        engine.tick();
        const int secondAsk = preamps.phantomAskNumber();
        const auto later = cmd (R"({"op":"mix.phantomGo","value":false})");
        engine.tick();
        engine.tick();
        check (secondAsk == askedOnce + 1 && fine (later) && card->controls[ScarlettPreamps::phantomControl (1)].value == 0 && preamps.pendingPhantom().empty()
                 && preamps.phantomAskNumber() == secondAsk && preamps.reportText (mixer.setup()).contains ("left off (Not now)"),
               "gain: Not now leaves the 48V off and the question is not asked again");

        // The helper restarts (its controls go and come back): the rig looks again and carries on, without resending.
        const int before = (int) card->writes.size();
        card->helper = false;
        engine.tick();
        const bool noticed = preamps.status().isNotEmpty();
        card->helper = true;
        engine.tick();
        engine.tick();
        check (noticed && preamps.status().isEmpty() && (int) card->writes.size() == before && preamps.forChannel (mixer.setup(), 0).gain,
               "gain: when the Scarlett's helper restarts the rig notices, finds the controls again by itself and does not send the act again");

        const auto report = preamps.reportText (mixer.setup());
        check (report.contains ("Scarlett 18i16 4th Gen (card 1)") && report.contains ("the unit has") && report.contains ("48 V ON") && report.contains ("Line")
                 && report.contains ("Controls found: Gain on 4, 48 V on 4, Inst on 2"),
               "gain: the report names the Scarlett's card, what it found, and each input's Gain, Inst and 48 V as the unit has them");
        juce::ignoreUnused (scarlett);
    }

    // ---- the 48V mute (Tom, 13 Dec 2026: "just have it mute the channel for a few seconds while 48 turns on") ----
    {
        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };

        auto cardOwned = std::make_unique<PretendCard>();
        auto* card = cardOwned.get();
        auto scarlettOwned = std::make_unique<ScarlettPreamps> ("Scarlett 18i16 4th Gen", std::move (cardOwned));
        scarlettOwned->lookAgainMs = 0;

        auto& mixer = engine.mixer();
        auto& preamps = engine.preamps();
        preamps.phantomWaitMs = 40;
        preamps.phantomHushMs = 300;
        auto s = defaultMixerSetup();
        for (auto& ch : s.channel)
        {
            ch.on = false;
            for (auto& slot : ch.strip.slots) slot.on = false;
        }
        s.channel[0].on = s.channel[1].on = true;
        s.channel[0].socket = 0;            // In 1: its 48 V switches
        s.channel[1].socket = 1;            // In 2: must carry on untouched
        mixer.setAll (s);
        mixer.setOn (true);
        preamps.setBackend (std::move (scarlettOwned));
        engine.tick();
        engine.tick();

        // Socket 1 plays 1 kHz, socket 2 plays 700 Hz; every output is summed and each tone measured.
        constexpr int n = 64;
        constexpr double rate = 96000.0, twoPi = 6.283185307179586;
        std::vector<std::vector<float>> ins (16, std::vector<float> (n)), outs (16, std::vector<float> (n));
        std::vector<const float*> inP;
        std::vector<float*> outP;
        for (auto& v : ins)  inP.push_back (v.data());
        for (auto& v : outs) outP.push_back (v.data());
        juce::int64 t = 0;
        const auto run = [&] (double seconds)
        {
            std::vector<float> sum;
            for (int b = 0; b < (int) std::ceil (seconds * rate / n); ++b)
            {
                for (int i = 0; i < n; ++i)
                {
                    ins[0][(size_t) i] = (float) (0.1 * std::sin (twoPi * 1000.0 * (double) (t + i) / rate));
                    ins[1][(size_t) i] = (float) (0.1 * std::sin (twoPi * 700.0 * (double) (t + i) / rate));
                }
                t += n;
                engine.processBlock (inP.data(), 16, outP.data(), 16, n);
                for (int i = 0; i < n; ++i)
                {
                    float x = 0.0f;
                    for (auto& o : outs) x += o[(size_t) i];
                    sum.push_back (x);
                }
            }
            return sum;
        };
        const auto strength = [] (const std::vector<float>& x, double hz)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                re += x[i] * std::cos (twoPi * hz * (double) i / rate);
                im += x[i] * std::sin (twoPi * hz * (double) i / rate);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) juce::jmax ((size_t) 1, x.size());
        };
        const auto wait = [&] (int ms)
        {
            juce::Thread::sleep (ms);
            engine.tick();
        };

        run (0.3);
        const auto base = run (0.2);
        const double one = strength (base, 1000.0), two = strength (base, 700.0);
        const bool nothingHushed = mixer.socketsHushed() == 0 && ! preamps.phantomHushing();

        // Pressed on: the channel on In 1 goes silent FIRST, and only then is the unit told.
        const auto on = cmd (R"({"op":"mix.ch","c":0,"key":"phantom","value":true,"sure":true})");
        const bool hushedFirst = fine (on) && mixer.socketsHushed() == 1u && card->controls[ScarlettPreamps::phantomControl (0)].value == 0
                                 && mixer.reportText().contains ("48V mute: In 1");
        run (0.03);
        wait (60);
        const bool switched = card->controls[ScarlettPreamps::phantomControl (0)].value == 1 && mixer.socketsHushed() == 1u;
        const auto quiet = run (0.2);
        const double quietOne = strength (quiet, 1000.0), quietTwo = strength (quiet, 700.0);

        // A few seconds later (300 ms here) the channel comes back by itself, as loud as before.
        wait (350);
        const bool letGo = mixer.socketsHushed() == 0 && ! preamps.phantomHushing() && ! mixer.reportText().contains ("48V mute");
        run (0.2);
        const auto back = run (0.2);
        const double backOne = strength (back, 1000.0);

        // Off is muted the same way; the act says off at once, the unit hears it once the fade is done.
        const auto off = cmd (R"({"op":"mix.ch","c":0,"key":"phantom","value":false})");
        const bool offHushed = fine (off) && mixer.socketsHushed() == 1u && mixer.setup().channel[0].phantom == 0
                               && card->controls[ScarlettPreamps::phantomControl (0)].value == 1;
        engine.tick();      // the rig's own off is waiting: the act's "off" must not send it again, nor ask anything
        wait (60);
        const bool offDone = card->controls[ScarlettPreamps::phantomControl (0)].value == 0 && card->writesTo ("Phantom") == 2
                             && preamps.pendingPhantom().empty();
        wait (350);

        check (nothingHushed && one > 0.05 && two > 0.05 && hushedFirst && switched && quietOne < 1.0e-4 && std::abs (quietTwo / two - 1.0) < 0.01
                 && letGo && std::abs (backOne / one - 1.0) < 0.01 && offHushed && offDone && mixer.socketsHushed() == 0,
               "gain: the 48V mute: pressing 48V silences that input's channel BEFORE the unit is told (left " + juce::String (juce::Decibels::gainToDecibels (quietOne / one), 1)
                   + " dB), another input carries on as loud, the channel comes back by itself a few seconds later as loud as before, switching off is muted the "
                   + "same way, and each switch reaches the unit once");

        // Continue on an act's question mutes every input it switches.
        auto wants = mixer.setup();
        wants.channel[1].phantom = 1;
        mixer.setAll (wants);
        mixer.setOn (true);
        engine.tick();
        const bool asked = preamps.pendingPhantom() == std::vector<int> { 1 };
        const auto go = cmd (R"({"op":"mix.phantomGo","value":true})");
        const bool goHushed = fine (go) && mixer.socketsHushed() == 2u && card->controls[ScarlettPreamps::phantomControl (1)].value == 0;
        wait (60);
        const bool goDone = card->controls[ScarlettPreamps::phantomControl (1)].value == 1 && preamps.pendingPhantom().empty()
                            && api.live()["ask48"].isVoid();
        wait (350);
        check (asked && goHushed && goDone && mixer.socketsHushed() == 0 && ! mixer.actText().contains ("hush"),
               "gain: Continue on the act's 48V question mutes each input's channels first too, then switches, then lets them back");
    }

    // ---- Gain is the interface's knob: it changes no sample inside the rig ----
    {
        const auto render = [] (bool withGain)
        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            std::vector<PretendPreamps::Told> told;
            int phantoms = 0;

            if (withGain)
            {
                auto pretend = std::make_unique<PretendPreamps>();
                pretend->told = &told;
                pretend->phantoms = &phantoms;
                engine.preamps().setBackend (std::move (pretend));
            }

            auto s = defaultMixerSetup();
            s.channel[0].socket = 0;
            s.channel[0].on = true;
            if (withGain)
                s.channel[0].gainDb = 45.0f;
            engine.mixer().setAll (s);
            engine.mixer().setOn (true);

            std::vector<std::vector<float>> ins (16, std::vector<float> (64, 0.0f)), outs (16, std::vector<float> (64, 0.0f));
            std::vector<const float*> inPtrs;
            std::vector<float*> outPtrs;
            for (auto& v : ins)  inPtrs.push_back (v.data());
            for (auto& v : outs) outPtrs.push_back (v.data());

            std::vector<float> heard;
            juce::int64 t = 0;
            for (int b = 0; b < 600; ++b)
            {
                for (int i = 0; i < 64; ++i)
                    ins[0][(size_t) i] = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) (t + i) / 96000.0);
                t += 64;
                engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);
                if (b % 16 == 15)
                    engine.tick();
                for (auto& o : outs)
                    heard.insert (heard.end(), o.begin(), o.end());
            }

            return std::make_pair (heard, (int) told.size());
        };

        const auto plain = render (false), gained = render (true);
        float loudest = 0.0f;
        for (const float x : plain.first)
            loudest = juce::jmax (loudest, std::abs (x));

        check (gained.second == 1 && loudest > 0.01f && plain.first == gained.first,
               "gain: a rig that sets a preamp's Gain sends every return exactly what a rig with no control sends, sample for sample (Gain is the interface's knob, never a sum in the rig)");
    }

    root.deleteRecursively();
}

} // namespace gigrig
