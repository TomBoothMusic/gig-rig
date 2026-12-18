#include "AudioEngine.h"
#include "ExpressionPedal.h"
#include "RemoteApi.h"
#include "SongBook.h"

#include <functional>

// Checks for the expression pedal's MIDI input (27 Nov 2026), run by the automatic builds:
// how a controller value becomes a position, that Learn finds the pedal and its ends and never
// takes a footswitch for one, that only the learned controller moves anything, that fast moves
// are merged, and that a move reaches the volume pedals (the blend) and, with the toe switch
// on, the wah, through the same door the on-screen sliders use.

namespace gigrig
{

void runExpressionSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    using Setup = ExpressionInput::Setup;
    const auto cc = [] (int channel, int number, int value) { return juce::MidiMessage::controllerEvent (channel, number, value); };

    // ---- a value becomes a position ----
    {
        Setup s;
        s.cc = 11;
        check (ExpressionInput::positionFor (s, 0) == 0.0f && ExpressionInput::positionFor (s, 127) == 100.0f
               && ExpressionInput::positionFor (s, 2) == 0.0f && ExpressionInput::positionFor (s, 125) == 100.0f,
               "expression pedal: the last couple of steps at each end count as the heel and the toe");
        const float mid = ExpressionInput::positionFor (s, 64);
        check (mid > 49.0f && mid < 52.0f, "expression pedal: half way is half way (" + juce::String (mid, 1) + ")");

        s.heel = 20; s.toe = 100;
        check (ExpressionInput::positionFor (s, 5) == 0.0f && ExpressionInput::positionFor (s, 120) == 100.0f && std::abs (ExpressionInput::positionFor (s, 60) - 50.0f) < 1.0f,
               "expression pedal: a pedal that only reaches 20 to 100 still covers heel to toe");

        s.heel = 127; s.toe = 0;
        check (ExpressionInput::positionFor (s, 127) == 0.0f && ExpressionInput::positionFor (s, 0) == 100.0f && ExpressionInput::positionFor (s, 100) < 30.0f,
               "expression pedal: heel and toe swapped turns the pedal round");

        bool rising = true;
        s.heel = 0; s.toe = 127;
        for (int v = 1; v < 128; ++v)
            rising = rising && ExpressionInput::positionFor (s, v) >= ExpressionInput::positionFor (s, v - 1);
        check (rising, "expression pedal: the position never goes backwards as the pedal goes forwards");
    }

    // ---- Learn ----
    {
        ExpressionInput in;
        in.setDeliverByItself (false);
        std::vector<float> moves;
        in.onMove = [&] (float p) { moves.push_back (p); };

        in.handleMidi ("RC-600", cc (1, 11, 64));
        in.deliver();
        check (moves.empty() && ! in.isSetUp(), "expression pedal: before a pedal is learned, nothing moves anything");

        const int savedBefore = in.timesSaved();
        in.startLearning();
        const auto nothing = in.finishLearning();
        check (! in.isSetUp() && nothing.contains ("Nothing arrived") && in.timesSaved() == savedBefore,
               "expression pedal: Learn with no pedal moved says so, changes nothing and writes no memory file");

        in.startLearning();
        for (int i = 0; i < 6; ++i)
        {
            in.handleMidi ("RC-600", cc (1, 22, 127));      // a footswitch pressed and let go while learning
            in.handleMidi ("RC-600", cc (1, 22, 0));
        }
        const auto onlySwitch = in.finishLearning();
        check (! in.isSetUp() && onlySwitch.contains ("footswitch") && in.timesSaved() == savedBefore,
               "expression pedal: a footswitch is never taken for a pedal, and nothing is saved");

        in.startLearning();
        in.handleMidi ("RC-600", cc (1, 22, 127));
        in.handleMidi ("RC-600", cc (1, 22, 0));
        for (int v = 3; v <= 124; v += 2)
            in.handleMidi ("RC-600", cc (2, 31, v));
        for (int v = 124; v >= 3; v -= 3)
            in.handleMidi ("RC-600", cc (2, 31, v));
        const bool listening = in.learningLine().contains ("controller 31");
        const auto found = in.finishLearning();
        const auto s = in.setup();
        check (listening && s.cc == 31 && s.channel == 2 && s.device == "RC-600" && s.heel == 3 && s.toe == 124 && found.contains ("Learned")
                 && in.timesSaved() == savedBefore + 1,
               "expression pedal: Learn picks the controller that swept, with its channel, its device and its two ends, and saves it once (" + found + ")");
        check (moves.empty(), "expression pedal: nothing moves while learning");

        // ---- only the learned controller counts, and fast moves are merged ----
        in.handleMidi ("RC-600", cc (2, 30, 100));
        in.handleMidi ("RC-600", cc (1, 31, 100));
        in.handleMidi ("Other device", cc (2, 31, 100));
        in.deliver();
        check (moves.empty(), "expression pedal: another controller, channel or device moves nothing");

        in.handleMidi ("RC-600", cc (2, 31, 10));
        in.handleMidi ("RC-600", cc (2, 31, 60));
        in.handleMidi ("RC-600", cc (2, 31, 124));
        in.deliver();
        in.deliver();
        check (moves.size() == 1 && moves[0] == 100.0f && in.messages() == 3, "expression pedal: moves that arrive in a rush are merged, and the newest one is what counts");

        // ---- the settings file ----
        ExpressionInput other;
        other.loadStateText (in.stateText());
        check (other.setup() == in.setup() && other.stateText() == in.stateText(), "expression pedal: the learned pedal comes back from the app's memory file");
        check (in.reportText().contains ("Controller 31"), "expression pedal: the report has its part");
    }

    // ---- the pedal's own toe switch (18 Dec 2026) ----
    {
        ExpressionInput in;
        in.setDeliverByItself (false);
        std::vector<bool> toes;
        std::vector<float> moves;
        in.onToe = [&] (bool down) { toes.push_back (down); };
        in.onMove = [&] (float p) { moves.push_back (p); };

        // Learn: rock the pedal and click its toe switch; a switch on another device is never its toe switch.
        in.startLearning();
        for (int v = 0; v <= 127; v += 3)
            in.handleMidi ("EV-1-WL", cc (1, 11, v));
        in.handleMidi ("EV-1-WL", cc (1, 12, 127));
        in.handleMidi ("EV-1-WL", cc (1, 12, 0));
        in.handleMidi ("EV-1-WL", cc (1, 12, 127));
        in.handleMidi ("EV-1-WL", cc (1, 12, 0));
        in.handleMidi ("Other pedal", cc (1, 13, 127));
        in.handleMidi ("Other pedal", cc (1, 13, 0));
        in.handleMidi ("Other pedal", cc (1, 13, 127));
        in.handleMidi ("Other pedal", cc (1, 13, 0));
        in.handleMidi ("Other pedal", cc (1, 13, 127));
        const auto found = in.finishLearning();
        check (in.setup().cc == 11 && in.setup().toeCc == 12 && in.setup().toeChannel == 1 && found.contains ("Toe switch: controller 12") && toes.empty(),
               "expression pedal: Learn takes a switch clicked on the pedal's own device as its toe switch, and never one from another device (" + found + ")");

        // A press and release that arrive together are both delivered, in order; a value that stays on one side is not a press.
        in.handleMidi ("EV-1-WL", cc (1, 12, 127));
        in.handleMidi ("EV-1-WL", cc (1, 12, 120));
        in.handleMidi ("EV-1-WL", cc (1, 12, 0));
        in.deliver();
        check (toes == std::vector<bool> { true, false } && in.toePresses() == 1 && ! in.toeIsDown() && moves.empty(),
               "expression pedal: the toe switch's press and release reach the rig in order, once each, and move no pedal");
        toes.clear();

        in.handleMidi ("Other pedal", cc (1, 12, 127));
        in.handleMidi ("EV-1-WL", cc (2, 12, 127));
        in.deliver();
        check (toes.empty(), "expression pedal: the same controller from another device or channel is not the toe switch");

        // Learning again without a click keeps the toe switch of the same pedal; the memory file holds it.
        in.startLearning();
        for (int v = 127; v >= 0; v -= 3)
            in.handleMidi ("EV-1-WL", cc (1, 11, v));
        const auto again = in.finishLearning();
        ExpressionInput other;
        other.loadStateText (in.stateText());
        check (in.setup().toeCc == 12 && again.contains ("kept from before") && other.setup() == in.setup() && in.stateText().contains ("toecc=12"),
               "expression pedal: Learn again without a click keeps the toe switch, and it comes back from the memory file");

        // An older memory file (before the toe switch) reads as a pedal with none.
        ExpressionInput old;
        old.loadStateText ("[expression pedal]\ncc=11\nchannel=1\ndevice=EV-1-WL\nheel=0\ntoe=127\n");
        check (old.setup().cc == 11 && old.setup().toeCc == -1 && old.statusLine().contains ("No toe switch"),
               "expression pedal: a memory file from before the toe switch reads as a pedal with no toe switch");

        // Swap and Forget (the page's buttons).
        in.swapEnds();
        const bool swapped = in.setup().heel == 127 && in.setup().toe == 1;
        in.forget();
        check (swapped && ! in.isSetUp() && in.setup().toeCc == -1, "expression pedal: Swap turns the ends round and Forget forgets the pedal and its toe switch");
    }

    // ---- the toe switch presses the song's toe switch switch, so it does what CTL4 does ----
    {
        AudioEngine engine;
        engine.openSimulated (48000.0, 64, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        check (rack.toeSwitchSwitch() == -1, "expression pedal: with no row giving a switch the toe switch job, the toe switch has no switch to press");
        rack.setPedalAssign (0, { 10, 0, 9 });
        check (rack.toeSwitchSwitch() == 10, "expression pedal: the toe switch presses the switch whose row is the toe switch (CTL4)");
        rack.setPedalAssign (0, {});
    }

    // ---- the Tools screen's orders: Learn, Done, Swap, Forget ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test expression");
        root.deleteRecursively();
        root.getChildFile ("Songs").createDirectory();
        root.getChildFile ("Effect presets").createDirectory();
        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
            PedalInput pedal;
            SongBook book (engine, root.getChildFile ("Songs"), root.getChildFile ("Effect presets"));
            RemoteApi api (engine, pedal, book);
            const auto cmd = [&api] (const juce::String& op) { return api.command (juce::JSON::parse ("{\"op\":\"" + op + "\"}")); };
            const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

            const bool bare = ! (bool) api.state()["exp"]["there"] && ! fine (cmd ("exp.learn"));
            const auto move = api.command (juce::JSON::parse ("{\"op\":\"exp.move\",\"pos\":30}"));
            const bool moved = fine (move) && std::abs (engine.effects().livePedal() - 30.0f) < 0.01f && ! fine (cmd ("exp.move"));
            engine.rigLock().lock ("the self-test");
            const bool moveLocked = ! fine (api.command (juce::JSON::parse ("{\"op\":\"exp.move\",\"pos\":80}"))) && std::abs (engine.effects().livePedal() - 30.0f) < 0.01f;
            engine.rigLock().unlock ("the self-test");
            check (moved && moveLocked, "remote: exp.move sets where the expression pedal stands, with no pedal learned; it needs a pos and a locked rig refuses it");

            ExpressionInput in;
            in.setDeliverByItself (false);
            api.setExpression (&in);
            const bool none = (bool) api.state()["exp"]["there"] && ! (bool) api.state()["exp"]["set"] && ! fine (cmd ("exp.swap")) && ! fine (cmd ("exp.done"));

            const bool learn = fine (cmd ("exp.learn")) && in.isLearning() && (bool) api.live()["exp"]["learning"] && ! fine (cmd ("exp.forget"));
            for (int v = 0; v <= 127; v += 2)
                in.handleMidi ("EV-1-WL", cc (1, 11, v));
            in.handleMidi ("EV-1-WL", cc (1, 12, 127));
            in.handleMidi ("EV-1-WL", cc (1, 12, 0));
            const auto done = cmd ("exp.done");
            const bool learned = fine (done) && done["note"].toString().contains ("Learned") && ! in.isLearning()
                              && (bool) api.state()["exp"]["set"] && (bool) api.state()["exp"]["toeSwitch"] && api.live()["exp"]["line"].toString().contains ("Controller 11");

            const bool swap = fine (cmd ("exp.swap")) && in.setup().heel > in.setup().toe;
            engine.rigLock().lock ("the self-test");
            const bool locked = ! fine (cmd ("exp.forget")) && in.isSetUp();
            engine.rigLock().unlock ("the self-test");
            engine.gigMode().set (true);
            const bool gig = ! fine (cmd ("exp.forget")) && ! fine (cmd ("exp.learn")) && in.isSetUp() && ! in.isLearning();
            engine.gigMode().set (false);
            const bool forgot = fine (cmd ("exp.forget")) && ! in.isSetUp() && ! (bool) api.state()["exp"]["set"];

            check (bare && none && learn && learned && swap && locked && gig && forgot && ! fine (cmd ("exp.dance")),
                   "remote: the Tools screen learns the expression pedal and its toe switch, swaps its ends and forgets it; a locked rig and gig mode refuse, and a rig without one says so");
            api.setExpression (nullptr);
        }
        root.deleteRecursively();
    }

    // ---- a move reaches the blend, and the wah once the toe switch is on ----
    {
        AudioEngine engine;
        engine.openSimulated (48000.0, 64, 16, 16);
        auto& rack = engine.effects();
        rack.setEnabled (true);
        rack.chain (0).setModel (fx::ChainModel::fromText ("slot=volume\nslot=wah\non=0\n"));
        rack.chain (1).setModel (fx::ChainModel::fromText ("slot=volume\nreverse=1\n"));

        ExpressionInput in;
        in.setDeliverByItself (false);
        in.onMove = [&] (float p) { rack.moveExpressionPedal (p); };
        Setup s;
        s.cc = 31;
        in.setSetup (s);

        const auto pedalOf = [&] (int chain, int slot) { return rack.chain (chain).model().slots[(size_t) slot].param ("pedal", -1.0f); };
        in.handleMidi ("Any", cc (1, 31, 64));
        in.deliver();
        const float blendA = pedalOf (0, 0), blendB = pedalOf (1, 0);
        check (std::abs (blendA - ExpressionInput::positionFor (s, 64)) < 0.01f && std::abs (blendB - blendA) < 0.01f,
               "expression pedal: a move sets every volume pedal (the blend) to the pedal's position (" + juce::String (blendA, 1) + ")");

        rack.toeSwitch (0);
        in.handleMidi ("Any", cc (1, 31, 20));
        in.deliver();
        const float wah = pedalOf (0, 1);
        check (std::abs (wah - ExpressionInput::positionFor (s, 20)) < 0.01f && pedalOf (0, 0) == 100.0f,
               "expression pedal: with the toe switch on the pedal rocks the wah and the electric stays at full (wah at " + juce::String (wah, 1) + ")");
        rack.toeSwitch (0);
    }
}

} // namespace gigrig
