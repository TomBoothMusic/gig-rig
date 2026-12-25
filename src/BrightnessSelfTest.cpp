#include "AudioEngine.h"
#include "Backup.h"
#include "BoardInput.h"
#include "Brightness.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"
#include "SwitchScreens.h"

#include "HealthLog.h"

#include "../firmware/shared/BoardControls.h"
#include "../firmware/shared/BoardPins.h"
#include "../firmware/shared/PowerSense.h"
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
    namespace bc = gigrig::board;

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

        {
            bool speedRises = true;
            for (int l = 2; l <= 127; ++l)
                speedRises = speedRises && dm::dimSpeed (l, 200, 2000) >= dm::dimSpeed (l - 1, 200, 2000);
            check (speedRises && dm::dimSpeed (127, 200, 2000) == 2000 && dm::dimSpeed (1, 200, 2000) == 200 && dm::dimSpeed (-3, 200, 2000) == 200
                     && dm::dimSpeed (dm::levelForPercent (50), 200, 2000) > 550 && dm::dimSpeed (dm::levelForPercent (50), 200, 2000) < 700
                     && pn::mainScreenSlowHz == 200 && pn::mainScreenFastHz == 2000,
                   "brightness: the Newhaven's wire (dims by speed) runs at 2000 a second at full, 200 at the lowest, rises with the level, and 50 is about a quarter of the way up, as by duty");
        }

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

        check (pn::switchBacklight == 36 && pn::mainScreenDim == 28 && pn::canPwm (36) && pn::canPwm (28) && pn::jobsOnBoard (36) == 1 && pn::jobsOnBoard (28) == 1
                 && ! pn::canPwm (pn::screenSense) && ! pn::canPwm (34),
               "brightness: the two dimmer wires are on the controller's pins 36 and 28, which can switch fast and have no other job on the board");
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
        s.nightBy = Brightness::nightByTime;
        s.nightMinutes = 19 * 60 + 30;
        s.latitude = -41.44;
        s.longitude = 147.14;
        s.saverByWire = true;
        b.setSettings (s);
        const auto text = b.stateText();

        Brightness c;
        c.setUseRealThreads (false);
        c.loadStateText (text + "something new = 5\nnight glow = 3\n");
        check (c.settings() == s && text.contains ("mode = saver") && text.contains ("night main = 25") && text.contains ("saver switches = 45")
                 && text.contains ("main by = wire") && text.contains ("switches by = backlight") && text.contains ("wake = off") && text.contains ("wake seconds = 20"),
               "brightness: its file brings every setting back, in the words it has always used, and a line from a newer build is passed over");

        Brightness older;
        older.setUseRealThreads (false);
        older.loadStateText ("mode = night\nnight main = 25\nwake = on\n");
        check (text.contains ("night by = time") && text.contains ("night time = 19:30") && text.contains ("latitude = -41.44") && text.contains ("longitude = 147.14")
                 && text.contains ("saver by = wire") && older.settings().nightBy == Brightness::nightBySunset && older.settings().nightMinutes == 19 * 60
                 && ! older.settings().saverByWire && older.settings().latitude == -42.88 && older.settings().main[Brightness::night] == 25,
               "brightness: the file keeps Night by itself, its time, the place and Saver by itself; a file from before them starts at sunset in Hobart with the wire off");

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

    // ---- Night by the clock (Tom, 5 Dec 2026): sunset from the date and the place, or a set time ----
    {
        const auto near = [] (int minutes, int hour, int minute) { return std::abs (minutes - (hour * 60 + minute)) <= 6; };
        const auto hobartSummer = Brightness::nightTimes ({}, 338, 660);      // 5 December, daylight saving
        const auto hobartWinter = Brightness::nightTimes ({}, 171, 600);      // 21 June
        check (hobartSummer.bySun && near (hobartSummer.begins, 20, 36) && near (hobartSummer.ends, 5, 27),
               "brightness: sunset in Hobart on 5 December is worked out as about 8:36 pm and sunrise about 5:27 am (got "
                 + rigclock::text (hobartSummer.begins) + " and " + rigclock::text (hobartSummer.ends) + ")");
        check (hobartWinter.bySun && near (hobartWinter.begins, 16, 43) && near (hobartWinter.ends, 7, 42),
               "brightness: and on 21 June about 4:43 pm and 7:42 am (got " + rigclock::text (hobartWinter.begins) + " and " + rigclock::text (hobartWinter.ends) + ")");

        const auto equator = Brightness::sunTimes (79, 0.0, 0.0);
        const auto farNorth = Brightness::sunTimes (171, 80.0, 20.0);
        check (equator.ok && std::abs (equator.riseUtc - 6 * 60) <= 15 && std::abs (equator.setUtc - 18 * 60) <= 15 && ! farNorth.ok,
               "brightness: on the equator the sun rises and sets near six, and where it does not set at all the sums say so");

        Brightness::Settings byTime;
        byTime.nightBy = Brightness::nightByTime;
        const auto timed = Brightness::nightTimes (byTime, 338, 660);
        Brightness::Settings north;
        north.latitude = 80.0;
        north.longitude = 20.0;
        const auto noSun = Brightness::nightTimes (north, 171, 120);
        check (! timed.bySun && timed.begins == 19 * 60 && timed.ends == hobartSummer.ends && ! noSun.bySun && noSun.begins == 19 * 60 && noSun.ends == 6 * 60,
               "brightness: by a set time Night begins at 7 pm and still ends at sunrise; with no sunset to be had it falls back to the set time and 6 am");
        check (Brightness::isDarkAt (21 * 60, timed) && Brightness::isDarkAt (2 * 60, timed) && ! Brightness::isDarkAt (12 * 60, timed)
                 && ! Brightness::isDarkAt (19 * 60 - 1, timed) && Brightness::isDarkAt (19 * 60, timed) && ! Brightness::isDarkAt (timed.ends, timed)
                 && Brightness::isDarkAt (3 * 60, { 2 * 60, 5 * 60, false }) && ! Brightness::isDarkAt (6 * 60, { 2 * 60, 5 * 60, false }),
               "brightness: dark runs from Night's time round midnight to sunrise");

        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        std::vector<int> pages;
        b.onOutput = [&pages] (const Brightness::Output& o) { pages.push_back (o.pagePercent); };
        b.setSettings (b.settings());
        const bool untouched = b.settings().nightBy == Brightness::nightBySunset && b.darkNow() == -1 && b.nightText().isEmpty();
        b.clockTick (12 * 60, 338, 660);
        const bool noon = b.settings().mode == Brightness::day && b.darkNow() == 0;
        b.clockTick (20 * 60, 338, 660);
        const bool stillLight = b.settings().mode == Brightness::day;
        b.clockTick (20 * 60 + 45, 338, 660);
        check (untouched && noon && stillLight && b.settings().mode == Brightness::night && b.darkNow() == 1 && pages.back() == 30
                 && b.nightText().startsWith ("Night at 8:3") && b.nightText().contains ("(sunset)") && b.nightText().contains ("Day at 5:2"),
               "brightness: with Night at sunset, Day turns to Night by itself once the sun is down in Hobart, and not at 8 pm in December (" + b.nightText() + ")");

        b.setMode (Brightness::day);        // Tom wants it bright after all
        b.clockTick (22 * 60, 338, 660);
        b.clockTick (23 * 60 + 59, 338, 660);
        b.clockTick (1, 339, 660);
        const bool handStays = b.settings().mode == Brightness::day;
        b.clockTick (7 * 60, 339, 660);
        const bool morning = b.settings().mode == Brightness::day && b.darkNow() == 0;
        b.clockTick (21 * 60, 339, 660);
        const bool nextEvening = b.settings().mode == Brightness::night;
        b.clockTick (6 * 60, 340, 660);
        check (handStays && morning && nextEvening && b.settings().mode == Brightness::day,
               "brightness: a set-up picked by hand after dark stays until the next crossing; Night turns back to Day at sunrise");

        // Saver is left alone by the clock, and a rig started after dark goes to Night on the clock's first turn.
        b.setMode (Brightness::saver);
        b.clockTick (21 * 60, 340, 660);
        const bool saverKept = b.settings().mode == Brightness::saver;
        Brightness late;
        late.setUseRealThreads (false);
        late.setSettings (late.settings());
        late.clockTick (22 * 60, 338, 660);
        check (saverKept && late.settings().mode == Brightness::night, "brightness: the clock never takes the rig out of Saver, and a rig started after dark goes to Night at once");

        auto s = late.settings();
        s.nightBy = Brightness::nightByHand;
        s.mode = Brightness::day;
        late.setSettings (s);
        late.clockTick (22 * 60, 338, 660);
        late.clockTick (23 * 60, 338, 660);
        const bool offDoesNothing = late.settings().mode == Brightness::day && late.darkNow() == -1 && late.nightText().isEmpty();
        s.nightBy = Brightness::nightByTime;
        late.setSettings (s);
        late.clockTick (18 * 60 + 59, 338, 660);
        const bool before = late.settings().mode == Brightness::day;
        late.clockTick (19 * 60, 338, 660);
        const bool atSeven = late.settings().mode == Brightness::night && late.nightText().startsWith ("Night at 7:00 pm, Day at 5:2");
        s = late.settings();
        s.mode = Brightness::day;
        s.nightMinutes = 19 * 60 + 30;
        late.setSettings (s);
        late.clockTick (19 * 60 + 10, 338, 660);
        const bool notYet = late.settings().mode == Brightness::day;
        late.clockTick (19 * 60 + 30, 338, 660);
        check (offDoesNothing && before && atSeven && notYet && late.settings().mode == Brightness::night,
               "brightness: switched off the clock changes nothing; by a set time Night comes at 7 pm, or at whatever time is set");
    }

    // ---- Saver by the power sense wire (Tom, 5 Dec 2026) ----
    {
        namespace pw = gigrig::power;

        // The controller's side, on a pretend pin.
        pw::MainsWatcher w;
        std::vector<std::pair<int, uint32_t>> said;
        const auto run = [&] (bool high, uint32_t from, uint32_t to) { for (uint32_t t = from; t < to; ++t) if (const int v = w.read (high, t)) said.push_back ({ v, t }); };
        run (true, 1000, 1400);
        run (false, 1400, 1450);        // a plug bouncing on its way in
        run (true, 1450, 6000);
        const bool first = said.size() == 3 && said[0] == std::make_pair (pw::onMains, (uint32_t) 1950) && said[1].second == 3950 && said[2].second == 5950;
        run (false, 6000, 7000);
        check (first && said.size() == 4 && said[3] == std::make_pair (pw::onBank, (uint32_t) 6500),
               "power sense: the controller says mains or bank once the pin has held still for half a second, and again every two seconds");
        check (pw::pinMillivolts (16500) >= pw::surelyHighMillivolts && pw::pinMillivolts (19000) >= pw::surelyHighMillivolts && pw::pinMillivolts (20000) <= pw::pinMaxMillivolts
                 && pw::pinMillivolts (0) == 0 && pw::isSourceMessage (1, 103) && ! pw::isSourceMessage (2, 103) && ! pw::isSourceMessage (1, 102)
                 && ! bc::isCheckMessage (1, 103) && bc::decode (1, 103, 127).kind == bc::Event::none && ! dm::isDimmerMessage (1, 103),
               "power sense: its two resistors give the pin a sure \"on\" from a 16.5 to 20 volt supply without going over the pin's 3.3 volts, and CC 103 is nobody else's number");
        check (pn::jobsOnBoard (pn::powerSense) == 1 && pn::powerSense != pn::pad + 1 && pn::powerSense != pn::pad - 1, "power sense: its pin has no other job and is not beside the kick pad's");

        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        auto s = b.settings();
        s.nightBy = Brightness::nightByHand;
        b.setSettings (s);
        b.powerHeard (pw::onBank);
        const bool offIgnores = b.settings().mode == Brightness::day && b.powerNow() == pw::onBank && ! b.settings().saverByWire;
        s.saverByWire = true;
        b.setSettings (s);
        const bool atOnce = b.settings().mode == Brightness::saver;
        b.setMode (Brightness::day);        // a wedding in the sun on a bank: Tom wants it bright
        b.powerHeard (pw::onBank);
        b.powerHeard (pw::onBank);
        b.powerHeard (64);                  // not a value the controller sends
        const bool handStays = b.settings().mode == Brightness::day;
        b.powerHeard (pw::onMains);
        const bool mainsKeeps = b.settings().mode == Brightness::day;
        b.setMode (Brightness::night);
        b.powerHeard (pw::onBank);
        const bool toSaver = b.settings().mode == Brightness::saver;
        b.powerHeard (pw::onMains);
        check (offIgnores && atOnce && handStays && mainsKeeps && toSaver && b.settings().mode == Brightness::night,
               "brightness: Saver by itself is off until switched on; then the mains going puts the rig in Saver, the mains returning puts back what was in use, and a set-up picked by hand in between stays");
        check (b.note().isEmpty() && Brightness().note().isEmpty(), "brightness: nothing is said about the wire once the controller has spoken, or while Saver by itself is off");

        // With the clock asked too: back on the mains goes to what the clock says, and Saver after dark is no brighter than Night.
        Brightness c;
        c.setUseRealThreads (false);
        auto cs = c.settings();
        cs.saverByWire = true;
        c.setSettings (cs);
        const bool waiting = c.note().contains ("has not said");
        c.clockTick (12 * 60, 338, 660);
        c.powerHeard (pw::onBank);
        const bool dayOnBank = c.settings().mode == Brightness::saver && c.output().pagePercent == 50 && c.output().pictureLevel == dm::levelForPercent (50);
        c.clockTick (21 * 60, 338, 660);
        const bool darkOnBank = c.settings().mode == Brightness::saver && c.output().pagePercent == 30 && c.output().pictureLevel == dm::levelForPercent (30);
        c.wake (1000);
        const bool wakes = c.isAwake() && c.output().pagePercent == 100 && c.output().pictureLevel == dm::levelForPercent (30);
        c.tick (20000);
        c.powerHeard (pw::onMains);
        check (waiting && dayOnBank && darkOnBank && wakes && c.settings().mode == Brightness::night,
               "brightness: on a bank after dark each screen takes the dimmer of Saver and Night, a touch still wakes the main screen, and back on the mains the clock's set-up returns");
    }

    // ---- The battery wire (Tom, 25 Dec 2026; PowerSense.h) ----
    {
        namespace pw = gigrig::power;
        const auto readingFor = [] (int packMv) { return (int) ((int64_t) pw::batteryPinMillivolts (packMv) * 4095 / 3300); };

        check (pw::batteryPinMillivolts (16800) < 2700 && pw::batteryPinMillivolts (20000) < pw::pinMaxMillivolts && pw::batteryPinMillivolts (12000) > 1500
                 && std::abs (pw::packMillivoltsFromReading (readingFor (16800)) - 16800) <= 10 && std::abs (pw::packMillivoltsFromReading (readingFor (12000)) - 12000) <= 10,
               "battery: a full 4S pack (16.8 V) and even 20 V stay under the pin's 3.3 volts, and the reading turns back into the pack's voltage to within 10 mV");
        check (pw::batteryValue (14800) == 68 && pw::batteryMillivolts (68) == 14800 && pw::batteryValue (8500) == pw::batteryNone && pw::batteryValue (19500) == pw::batteryNone
                 && pw::batteryMillivolts (0) == 0 && pw::isBatteryMessage (1, 104) && ! pw::isBatteryMessage (1, 103) && ! pw::isSourceMessage (1, 104)
                 && ! bc::isCheckMessage (1, 104) && bc::decode (1, 104, 68).kind == bc::Event::none && ! dm::isDimmerMessage (1, 104)
                 && isBoardControlMessage ("Gig Rig Controller", juce::MidiMessage::controllerEvent (1, 104, 68)),
               "battery: CC 104 carries the pack in tenths of a volt, 0 for a voltage no 4S pack can have, and is nobody else's number (and never a pedal)");

        int lastPc = -1;
        bool rises = true;

        for (int mv = 12000; mv <= 17000; mv += 50)
        {
            const int pc = pw::batteryPercent (mv);
            rises = rises && pc >= lastPc && pc >= 0 && pc <= 100;
            lastPc = pc;
        }

        check (rises && pw::batteryPercent (16800) == 100 && pw::batteryPercent (12000) == 0 && pw::batteryPercent (15360) == 50,
               "battery: the percentage climbs with the voltage, 0 at 3.0 V a cell, 50 at 3.84 V, 100 at 4.2 V (16.8 V for four cells)");

        // The controller's side, on a pretend pin: once a second a steadied reading and one with the pull-down on.
        const auto runFor = [&] (pw::BatteryWatcher& w, int freeReading, int pulledReading, uint32_t from, uint32_t to, std::vector<std::pair<int, uint32_t>>& said)
        {
            for (uint32_t t = from; t < to; t += 1000)
                if (const int v = w.read (freeReading, pulledReading, t); v >= 0)
                    said.push_back ({ v, t });
        };
        const int full = readingFor (16000);

        pw::BatteryWatcher wired;
        std::vector<std::pair<int, uint32_t>> fromPack;
        runFor (wired, full, full * 87 / 100, 1000, 10000, fromPack);
        runFor (wired, readingFor (15950), readingFor (15950) * 87 / 100, 10000, 12000, fromPack);   // a twentieth of a volt: not said till the repeat
        runFor (wired, readingFor (15600), readingFor (15600) * 87 / 100, 12000, 13000, fromPack);   // 0.4 V down: said at once
        check (fromPack.size() >= 3 && fromPack[0] == std::make_pair (80, (uint32_t) 3000) && fromPack[1] == std::make_pair (80, (uint32_t) 8000)
                 && fromPack.back() == std::make_pair (76, (uint32_t) 12000),
               "battery: the controller says the pack's voltage once it has held for two seconds, again every five, and at once when it moves 0.2 V");

        pw::BatteryWatcher loose;
        std::vector<std::pair<int, uint32_t>> fromNothing;
        runFor (loose, full, 3, 1000, 20000, fromNothing);           // a loose pin that happens to float up: the pull-down drags it to nothing
        runFor (loose, 0, 0, 20000, 30000, fromNothing);
        bool allNone = ! fromNothing.empty();

        for (const auto& p : fromNothing)
            allNone = allNone && p.first == pw::batteryNone;

        check (allNone && ! pw::batteryWired (0, 0) && pw::batteryWired (full, full * 82 / 100) && ! pw::batteryWired (full, full / 3),
               "battery: a pin with nothing on it is never taken for a battery, however it floats (it drops when the pull-down comes on)");

        // The app's side: shown only while the controller says there is one, and forgotten when it goes quiet.
        Brightness b;
        b.setUseRealThreads (false);
        b.memoryOnDisk = false;
        const bool nothingAtFirst = b.batteryMillivoltsAt (5000) == 0;
        b.batteryHeard (80, 5000);
        const bool heard = b.batteryMillivoltsAt (6000) == 16000;
        b.batteryHeard (pw::batteryNone, 7000);
        const bool none = b.batteryMillivoltsAt (7500) == 0;
        b.batteryHeard (70, 8000);
        const bool stale = b.batteryMillivoltsAt (8000 + Brightness::batteryStaleMs + 1) == 0;
        const auto settingsBefore = b.settings();
        check (nothingAtFirst && heard && none && stale && b.settings().mode == settingsBefore.mode && b.reportText().contains ("Battery (wire on pin 23)"),
               "battery: the app shows the pack only while the controller says there is one, forgets it when the controller goes quiet, changes nothing by itself and has a line in the report");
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

            d = api.live()["dim"];
            const bool starts = d["auto"].toString() == "sunset" && (int) d["nightAt"] == 19 * 60 && ! (bool) d["saverAuto"] && d["power"].toString().isEmpty();
            b.powerHeard (power::onMains);
            check (starts && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"auto\",\"value\":\"time\"}")) && b.settings().nightBy == Brightness::nightByTime
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"nightAt\",\"value\":1170}")) && b.settings().nightMinutes == 1170
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"saverAuto\",\"value\":true}")) && b.settings().saverByWire
                     && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"lat\",\"value\":-41.44}")) && fine (cmd ("{\"op\":\"bright.set\",\"what\":\"lon\",\"value\":147.14}"))
                     && std::abs (b.settings().latitude + 41.44) < 0.001 && std::abs (b.settings().longitude - 147.14) < 0.001
                     && ! fine (cmd ("{\"op\":\"bright.set\",\"what\":\"auto\",\"value\":\"dusk\"}")) && b.settings().nightBy == Brightness::nightByTime
                     && api.live()["dim"]["auto"].toString() == "time" && (int) api.live()["dim"]["nightAt"] == 1170 && (bool) api.live()["dim"]["saverAuto"]
                     && api.live()["dim"]["power"].toString() == "mains",
                   "remote: the live data carries Night by itself, its time, Saver by itself and what the rig runs from, and bright.set sets them and the place");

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
