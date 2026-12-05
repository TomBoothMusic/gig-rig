#include "AudioEngine.h"
#include "Backup.h"
#include "Brightness.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"
#include "SwitchScreens.h"

#include "../firmware/shared/BoardPins.h"
#include "../firmware/shared/ScreenDimmer.h"

#include <functional>
#include <vector>

// Checks for the screens' brightness (5 Dec 2026, docs/brightness.md), run by the automatic builds.
// The sums in firmware/shared/ScreenDimmer.h are the very code the board's controller runs, and until Tom's
// parts are wired this is the only test they get. Then the app's side: what each set-up sends, the wake, the
// video lead's command, the file, what rides on the switch screens' lead, and the remote page's orders.

namespace gigrig
{

void runBrightnessSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    namespace dm = gigrig::dimmer;
    namespace pn = gigrig::pins;

    // ---- the shared sums ----
    {
        check (dm::levelForPercent (100) == 127 && dm::levelForPercent (10) == 13 && dm::levelForPercent (0) == 13 && dm::levelForPercent (500) == 127
                 && dm::percentForLevel (127) == 100 && dm::percentForLevel (dm::levelForPercent (30)) == 30 && dm::percentForLevel (dm::levelForPercent (50)) == 50,
               "brightness: a setting of 10 to 100 travels as a level of 13 to 127, and comes back as itself");

        bool rising = true, neverOff = true;

        for (int level = 1; level <= 127; ++level)
        {
            rising = rising && (level == 1 || dm::duty (level) >= dm::duty (level - 1));
            neverOff = neverOff && dm::duty (level) >= 1 && dm::duty (level) <= dm::pwmTop;
        }

        check (rising && neverOff && dm::duty (127) == dm::pwmTop && dm::duty (0) == dm::duty (1) && dm::duty (-5) >= 1 && dm::duty (9999) == dm::pwmTop,
               "brightness: a backlight is never switched fully off, is full at full, and only ever rises with the level");

        const int half = dm::duty (dm::levelForPercent (50)), third = dm::duty (dm::levelForPercent (30));
        check (std::abs (half - dm::pwmTop / 4) < 40 && std::abs (third - dm::pwmTop * 9 / 100) < 30 && dm::lightForPercent (50) == 2500 && dm::lightForPercent (30) == 900,
               "brightness: a setting of 50 asks a backlight for a quarter of its light and 30 for 9%, so it looks about half and a third as bright");

        check (dm::pinValue (127, true) == 0 && dm::pinValue (127, false) == dm::pwmTop && dm::pinValue (40, true) == dm::pwmTop - dm::duty (40)
                 && pn::switchBacklightLowIsBright,
               "brightness: the switch screens' transistor conducts while its pin is low, so full is the pin held low (and a pin that lets go leaves the screens on)");

        bool sameAtFull = true, neverBrighter = true;

        for (int c = 0; c < 65536; c += 7)
        {
            const auto colour = (uint16_t) c;
            sameAtFull = sameAtFull && dm::darkened (colour, 127) == colour;

            for (int level : { 1, 13, 38, 64, 126 })
            {
                const auto d = dm::darkened (colour, level);
                neverBrighter = neverBrighter && (d >> 11) <= (colour >> 11) && ((d >> 5) & 63) <= ((colour >> 5) & 63) && (d & 31) <= (colour & 31);
            }
        }

        const auto white = (uint16_t) 0xFFFF, halfWhite = dm::darkened (white, 64);
        check (sameAtFull && neverBrighter && dm::darkened (0, 40) == 0 && (halfWhite >> 11) == 16 && ((halfWhite >> 5) & 63) == 32 && (halfWhite & 31) == 16,
               "brightness: a darkened picture is dot for dot the same at full, never brighter anywhere, black stays black, and white at half is mid grey");

        dm::Levels held;
        check (held.switchBacklight == 127 && held.mainScreen == 127 && held.switchPicture == 127
                 && held.take (2, dm::ccSwitchPicture, 40) == 0 && held.take (1, 99, 40) == 0 && held.take (1, 80, 40) == 0 && held.switchPicture == 127,
               "brightness: the controller starts at full and takes no notice of another channel's or another part's messages");
        check (held.take (1, dm::ccSwitchPicture, 40) == dm::ccSwitchPicture && held.switchPicture == 40 && held.take (1, dm::ccSwitchPicture, 40) == 0
                 && held.take (1, dm::ccSwitchBacklight, 0) == dm::ccSwitchBacklight && held.switchBacklight == 1
                 && held.take (1, dm::ccMainScreen, 90) == dm::ccMainScreen && held.mainScreen == 90 && held.switchPicture == 40,
               "brightness: each level is taken by its own message, the same level twice changes nothing, and 0 is taken as the dimmest, never off");

        check (dm::ccSwitchBacklight == 100 && dm::ccMainScreen == 101 && dm::ccSwitchPicture == 102 && dm::channel == board::channel
                 && ! board::isCheckMessage (1, 100) && ! board::isCheckMessage (1, 102) && board::decode (1, 100, 64).kind == board::Event::none
                 && board::decode (1, 101, 64).kind == board::Event::none && board::decode (1, 102, 64).kind == board::Event::none,
               "brightness: its three message numbers are 100, 101 and 102, and mean nothing to the switches, the knobs or the board check");

        check (pn::switchBacklight == 6 && pn::mainScreenDim == 7 && pn::canPwm (6) && pn::canPwm (7) && pn::jobsOnBoard (6) == 1 && pn::jobsOnBoard (7) == 1
                 && ! pn::canPwm (pn::screenSense) && ! pn::canPwm (34),
               "brightness: the two dimmer wires are on the controller's pins 6 and 7, which can switch fast and have no other job on the board");
    }

    // ---- what each set-up sends ----
    {
        Brightness::Settings s;
        auto out = Brightness::outputFor (s, false);
        check (out.pagePercent == 100 && out.mainWireLevel == 127 && out.backlightLevel == 127 && out.pictureLevel == 127 && out.ddc == -1 && out == Brightness::Output(),
               "brightness: Day at its starting levels changes nothing anywhere");

        s.mode = Brightness::night;
        out = Brightness::outputFor (s, false);
        check (out.pagePercent == 30 && out.pictureLevel == dm::levelForPercent (30) && out.mainWireLevel == 127 && out.backlightLevel == 127 && out.ddc == -1,
               "brightness: Night with no extra parts darkens the board's page and the small screens' picture to 30, and leaves the wires at full");

        s.mainHow = Brightness::mainByWire;
        s.switchHow = Brightness::switchByBacklight;
        out = Brightness::outputFor (s, false);
        check (out.pagePercent == 100 && out.pictureLevel == 127 && out.mainWireLevel == dm::levelForPercent (30) && out.backlightLevel == dm::levelForPercent (30) && out.ddc == -1,
               "brightness: with the dimmer wires chosen the pictures are left alone and the two wires carry the level");

        s.mainHow = Brightness::mainByDdc;
        s.mode = Brightness::saver;
        out = Brightness::outputFor (s, false);
        check (out.pagePercent == 100 && out.mainWireLevel == 127 && out.ddc == 25 && out.backlightLevel == dm::levelForPercent (50),
               "brightness: over the video lead a setting of 50 asks the screen for 25 of 100, a quarter of its light");

        s.main = { 500, -3, 7 };
        s.switches = { 100, 30, 999 };
        s.mode = 99;
        s.wakeSeconds = 0;
        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        b.setSettings (s);
        const auto t = b.settings();
        check (t.main[0] == 100 && t.main[1] == 10 && t.main[2] == 10 && t.switches[2] == 100 && t.mode == Brightness::saver && t.wakeSeconds == 3,
               "brightness: numbers out of range are brought into range, and nothing can be set dimmer than 10");
    }

    // ---- the wake: a touch or a knob lights the main screen up, and it dims again by itself ----
    {
        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        std::vector<Brightness::Output> sent;
        b.onOutput = [&sent] (const Brightness::Output& o) { sent.push_back (o); };
        b.setSettings (b.settings());
        check (sent.size() == 1 && sent[0] == Brightness::Output(), "brightness: the levels are handed on once at the start");

        const juce::int64 t0 = 1000000;
        b.wake (t0);
        check (! b.isAwake() && ! b.canWake() && sent.size() == 1 && b.timesWoken() == 0, "brightness: in Day there is nothing to wake, and a touch changes nothing");

        b.setMode (Brightness::night);
        check (b.canWake() && sent.size() == 2 && sent.back().pagePercent == 30 && sent.back().pictureLevel == dm::levelForPercent (30),
               "brightness: choosing Night dims both at once");

        b.wake (t0);
        check (b.isAwake() && sent.size() == 3 && sent.back().pagePercent == 100 && sent.back().pictureLevel == dm::levelForPercent (30) && b.timesWoken() == 1,
               "brightness: a touch or a knob lights the main screen up to its Day brightness, and the small screens stay dim");

        b.tick (t0 + 9999);
        const bool still = b.isAwake() && sent.size() == 3;
        b.tick (t0 + 10000);
        check (still && ! b.isAwake() && sent.size() == 4 && sent.back().pagePercent == 30, "brightness: ten seconds after the last touch it dims again by itself, and not before");

        b.wake (t0 + 20000);
        b.wake (t0 + 26000);
        b.tick (t0 + 31000);
        const bool held = b.isAwake() && b.timesWoken() == 2;
        b.tick (t0 + 36000);
        check (held && ! b.isAwake(), "brightness: each touch while it is lit starts the ten seconds again");

        b.wake (t0 + 40000);
        b.setLevel (true, 45);
        check (! b.isAwake() && b.output().pagePercent == 45 && b.settings().main[Brightness::night] == 45 && b.settings().main[Brightness::day] == 100,
               "brightness: setting the level shows that level at once, and sets it for the set-up in use only");

        auto s = b.settings();
        s.wake = false;
        b.setSettings (s);
        b.wake (t0 + 50000);
        check (! b.isAwake() && b.output().pagePercent == 45, "brightness: with Wake off a touch leaves the screen dim");

        s.wake = true;
        s.wakeSeconds = 4;
        s.main[Brightness::day] = 80;
        b.setSettings (s);
        b.wake (t0 + 60000);
        const bool toDay = b.output().pagePercent == 80;
        b.tick (t0 + 64000);
        check (toDay && ! b.isAwake(), "brightness: awake is the Day brightness, whatever that is set to, for as long as Wake says");
    }

    // ---- the video lead (ddc): one command for each change, on its own thread, and a screen that cannot do it is said plainly ----
    {
        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        std::vector<int> asked;
        juce::String answer;
        b.runDdc = [&] (int value) { asked.push_back (value); return answer; };
        b.setSettings (b.settings());
        check (! b.serviceDdc() && asked.empty() && b.ddcResult().isEmpty() && ! b.reportText().contains ("Video lead"),
               "brightness: unless the video lead is chosen, no command is ever run");

        auto s = b.settings();
        s.mainHow = Brightness::mainByDdc;
        s.mode = Brightness::night;
        b.setSettings (s);
        const bool ran = b.serviceDdc(), again = b.serviceDdc();
        check (ran && ! again && asked == std::vector<int> { 9 } && b.ddcResult() == "Set to 9 of 100." && b.note().isEmpty(),
               "brightness: Night over the video lead asks the screen for 9 of 100 once, and not again until the level changes");

        answer = "The screen did not take the setting.";
        b.setLevel (true, 60);
        b.serviceDdc();
        check (asked.back() == 36 && b.note().contains ("did not take the setting") && b.reportText().contains ("did not take the setting") && ! b.serviceDdc(),
               "brightness: a screen that will not dim over its lead is said so on the card and in the report, and is not asked over and over");

        answer = {};
        s = b.settings();
        s.mainHow = Brightness::mainByPicture;
        b.setSettings (s);
        b.serviceDdc();
        check (asked.back() == 100 && b.output().ddc == -1 && b.output().pagePercent == 60 && ! b.serviceDdc(),
               "brightness: leaving the video lead puts the screen back to full once, so it is never left dim with nothing to turn it up");
    }

    // ---- the file ----
    {
        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        auto s = b.settings();
        s.mode = Brightness::saver;
        s.main = { 90, 25, 40 };
        s.switches = { 100, 35, 45 };
        s.mainHow = Brightness::mainByWire;
        s.switchHow = Brightness::switchByBacklight;
        s.wake = false;
        s.wakeSeconds = 20;
        b.setSettings (s);
        const auto text = b.stateText();

        Brightness c;
        c.setUseRealThreads (false);
        c.loadStateText (text + "something new = 5\nnight glow = 3\n");
        check (c.settings() == s && text.contains ("mode = saver") && text.contains ("night main = 25") && text.contains ("saver switches = 45")
                 && text.contains ("main by = wire") && text.contains ("switches by = backlight") && text.contains ("wake = off") && text.contains ("wake seconds = 20"),
               "brightness: its file brings every setting back, in the words it has always used, and a line from a newer build is passed over");

        Brightness d;
        d.setUseRealThreads (false);
        d.loadStateText ("mode = midnight\nmain by = magic\nnight main = 2\n");
        check (d.settings().mode == Brightness::day && d.settings().mainHow == Brightness::mainByPicture && d.settings().main[Brightness::night] == 10,
               "brightness: a word the file should not have leaves that setting at its start, and a number too low stops at 10");

        check (Backup::machineSettings().contains (Brightness::fileName) && juce::String (Brightness::fileName) == "brightness.txt"
                 && c.reportText().contains ("In use: Saver. Main screen 40, switch screens 45.") && c.reportText().contains ("Day 90 / 100, Night 25 / 35, Saver 40 / 45")
                 && c.reportText().contains ("Wake: off"),
               "brightness: the file belongs to one computer (a backup never puts it on another), and the report says every level");

        Brightness e;
        e.setUseRealThreads (false);
        e.memoryOnDisk = false;
        e.setMode (Brightness::saver);
        const bool pictureNote = e.note().contains ("saves no power");
        auto es = e.settings();
        es.mainHow = Brightness::mainByDdc;
        es.switchHow = Brightness::switchByBacklight;
        e.runDdc = [] (int) { return juce::String(); };
        e.setSettings (es);
        check (pictureNote && e.note().isEmpty(), "brightness: Saver with only darkened pictures says that no power is saved, and says nothing once a backlight is dimmed");
    }

    // ---- the levels ride on the switch screens' lead: off sends nothing, on sends them when they change ----
    {
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        std::vector<juce::MidiMessage> ccs;
        int tiles = 0;
        screens.sendMidi = [&] (const juce::MidiMessage& m) { if (m.isController()) ccs.push_back (m); else ++tiles; };

        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        b.onOutput = [&screens] (const Brightness::Output& o) { screens.setDimLevels ({ o.backlightLevel, o.mainWireLevel, o.pictureLevel }); };

        SwitchScreens::Inputs in;
        auto set = screens.settings();
        set.send = true;
        screens.setSettings (set);
        screens.update (in);
        check (tiles > 0 && ccs.empty(), "brightness: until a brightness is set, the switch screens send nothing about it (as every build before this one)");

        set.send = false;
        screens.setSettings (set);
        b.setMode (Brightness::night);
        tiles = 0;
        screens.update (in);
        check (ccs.empty() && tiles == 0 && ! screens.outputIsOpen() && screens.dimLevels().picture == dm::levelForPercent (30),
               "brightness: with the switch screens' sending off, a dimmed rig opens no MIDI output and sends nothing");

        set.send = true;
        screens.setSettings (set);
        screens.update (in);
        const auto is = [&ccs] (size_t i, int number, int value) { return i < ccs.size() && ccs[i].getChannel() == 1 && ccs[i].getControllerNumber() == number && ccs[i].getControllerValue() == value; };
        check (ccs.size() == 3 && is (0, 100, 127) && is (1, 101, 127) && is (2, 102, dm::levelForPercent (30)),
               "brightness: switched on, the three levels go to the controller: backlight and main wire at full, the picture at Night's level");

        screens.update (in);
        const bool quiet = ccs.size() == 3;
        auto s = b.settings();
        s.switchHow = Brightness::switchByBacklight;
        s.mainHow = Brightness::mainByWire;
        b.setSettings (s);
        screens.update (in);
        check (quiet && ccs.size() == 6 && is (3, 100, dm::levelForPercent (30)) && is (4, 101, dm::levelForPercent (30)) && is (5, 102, 127),
               "brightness: they are sent again only when one changes (and with each \"are you there?\"), and choosing the wires moves the level onto them");

        b.wake (5000);
        screens.update (in);
        check (ccs.size() == 9 && is (6, 100, dm::levelForPercent (30)) && is (7, 101, 127),
               "brightness: a wake lifts the main screen's wire to full and leaves the small screens' backlight where it was");
    }

    // ---- the remote page's data and orders ----
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test brightness");
        root.deleteRecursively();
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        {
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
            PedalInput pedal;
            SongBook book (engine, songDir, presetDir);
            RemoteApi api (engine, pedal, book);
            const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
            const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

            check (! api.live().hasProperty ("dim") && ! fine (cmd ("{\"op\":\"bright.mode\",\"mode\":\"night\"}")) && fine (cmd ("{\"op\":\"bright.wake\"}")),
                   "remote: a rig with no brightness control shows none and refuses its orders (a touch's wake is simply let pass)");

            Brightness b;
            b.setUseRealThreads (false);
            b.memoryOnDisk = false;
            std::vector<int> asked;
            b.runDdc = [&asked] (int v) { asked.push_back (v); return juce::String(); };
            b.setSettings (b.settings());
            api.setBrightness (&b);

            auto d = api.live()["dim"];
            check (d["mode"].toString() == "day" && (int) d["main"] == 100 && (int) d["sw"] == 100 && (int) d["page"] == 100 && ! (bool) d["awake"]
                     && d["mainHow"].toString() == "picture" && d["swHow"].toString() == "picture" && (bool) d["wake"] && (int) d["wakeSec"] == 10 && d["note"].toString().isEmpty(),
                   "remote: the live data carries the set-up in use, its two levels, how each screen dims, the wake and how far the board's page darkens itself");

            const auto night = cmd ("{\"op\":\"bright.mode\",\"mode\":\"night\"}");
            d = api.live()["dim"];
            check (fine (night) && night["note"].toString() == "Night: main screen 30, switch screens 30." && d["mode"].toString() == "night" && (int) d["page"] == 30,
                   "remote: bright.mode chooses Night, and the board's page is told to darken to 30");

            check (fine (cmd ("{\"op\":\"bright.set\",\"what\":\"main\",\"value\":42}")) && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"sw\",\"value\":3}"))
                     && b.settings().main[Brightness::night] == 42 && b.settings().switches[Brightness::night] == 10 && b.settings().main[Brightness::day] == 100
                     && (int) api.live()["dim"]["sw"] == 10,
                   "remote: bright.set moves the level of the set-up in use, and stops at 10");

            const bool woke = fine (cmd ("{\"op\":\"bright.wake\"}")) && (bool) api.live()["dim"]["awake"] && (int) api.live()["dim"]["page"] == 100;
            b.tick (juce::Time::currentTimeMillis() + 11000);
            check (woke && ! (bool) api.live()["dim"]["awake"] && (int) api.live()["dim"]["page"] == 42,
                   "remote: bright.wake (a touch on the board's screen) lights the page up, and it darkens again when the time is up");

            check (fine (cmd ("{\"op\":\"bright.set\",\"what\":\"wake\",\"value\":false}")) && ! b.settings().wake
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"wakeSec\",\"value\":30}")) && b.settings().wakeSeconds == 30
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"swHow\",\"value\":\"backlight\"}")) && b.settings().switchHow == Brightness::switchByBacklight
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"mainHow\",\"value\":\"ddc\"}")) && b.settings().mainHow == Brightness::mainByDdc
                     && b.serviceDdc() && asked == std::vector<int> { 18 } && (int) api.live()["dim"]["page"] == 100,
                   "remote: bright.set also sets the wake and how each screen dims");

            check (! fine (cmd ("{\"op\":\"bright.set\",\"what\":\"mainHow\",\"value\":\"rm -rf /\"}")) && ! fine (cmd ("{\"op\":\"bright.set\",\"what\":\"mainHow\",\"value\":\"backlight\"}"))
                     && ! fine (cmd ("{\"op\":\"bright.set\",\"what\":\"command\",\"value\":\"ddcutil\"}")) && ! fine (cmd ("{\"op\":\"bright.mode\",\"mode\":\"dusk\"}"))
                     && b.settings().mainHow == Brightness::mainByDdc && b.settings().mode == Brightness::night,
                   "remote: only the ways of dimming built in can be chosen from a screen: the page can never name a program to run");

            engine.rigLock().lock ("the self-test");
            const bool refused = ! fine (cmd ("{\"op\":\"bright.mode\",\"mode\":\"day\"}")) && ! fine (cmd ("{\"op\":\"bright.wake\"}")) && b.settings().mode == Brightness::night && ! b.isAwake();
            engine.rigLock().unlock ("the self-test");
            check (refused && fine (cmd ("{\"op\":\"bright.mode\",\"mode\":\"day\"}")) && b.settings().mode == Brightness::day,
                   "remote: with the controls locked the brightness cannot be changed and a touch wakes nothing");
        }

        root.deleteRecursively();
    }
}

} // namespace gigrig
