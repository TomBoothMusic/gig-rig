#include "AudioEngine.h"
#include "Pedal.h"
#include "PreampControl.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <cmath>
#include <functional>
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
        check (phantoms == 0, "gain: nothing here ever switches 48 V (Tom's rule: the app asks first, every time; no screen has the switch yet)");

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
