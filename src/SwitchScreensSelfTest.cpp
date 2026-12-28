#include "SwitchScreens.h"

#include "effects/Registry.h"

#include <functional>
#include <limits>
#include <memory>

// Checks for the footswitch screens (28 Nov 2026), run by the automatic builds. The drawing and
// the messages checked here are the very code the board's controller runs (firmware/shared), so
// this is also the only automatic proof that code has: the messages survive the trip and a
// damaged one is refused, every tile fits its screen, the colours follow Tom's rules of
// 28 Nov 2026 (loop states, the stop switch, undo, all start/stop, bank, effects on and off in
// the three off looks, chain colours, tap tempo in time), and that switched off nothing is sent.

namespace gigrig
{

void runSwitchScreensSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    using namespace tile;
    using Inputs = SwitchScreens::Inputs;
    SwitchScreens::memoryOnDisk = false;

    const auto job = [] (LoopAction action, int track)
    {
        SwitchFunction f;
        f.push = action;
        f.track = track;
        return f;
    };
    const auto firstWords = [] (const Tile& t)
    {
        for (int i = 0; i < t.numItems; ++i)
            if (t.items[i].kind == itemWords)
                return juce::String (t.items[i].text);
        return juce::String();
    };
    const auto dotsOf = [] (const Tile& t, bool flashOn, bool* fits = nullptr)
    {
        std::vector<Colour> dots ((size_t) (side * side));
        const bool ok = draw (t, flashOn, dots.data());
        if (fits != nullptr) *fits = ok;
        return dots;
    };

    // ---- the messages ----
    {
        bool allBack = true, allSmall = true, allSevenBit = true, wrapped = true;
        int longest = 0;

        for (int page = 0; page < numDemoPages(); ++page)
            for (int p = 0; p < demoTilesPerPage; ++p)
            {
                const auto t = demoTile (page, p);
                uint8_t body[maxMessage + 8] = {};
                const int n = encodeTile ((page + p) % maxScreens, t, body);
                longest = juce::jmax (longest, n);
                allSmall = allSmall && n > 0 && n <= maxMessage;
                for (int i = 0; i < n; ++i)
                    allSevenBit = allSevenBit && body[i] < 128;

                Message m;
                allBack = allBack && decode (body, n, m) && m.command == commandTile && m.screen == (page + p) % maxScreens && sameTile (m.tile, t);

                uint8_t whole[maxMessage + 8] = { 0xF0 };
                memcpy (whole + 1, body, (size_t) n);
                whole[n + 1] = 0xF7;
                Message w;
                wrapped = wrapped && decode (whole, n + 2, w) && sameTile (w.tile, t);
            }

        check (allBack, "switch screens: every sample tile comes out of its message exactly as it went in");
        check (allSmall && allSevenBit, "switch screens: every message is short and MIDI-safe (longest " + juce::String (longest) + " bytes, none above 127)");
        check (wrapped, "switch screens: a message is read the same with its MIDI start and end bytes on");

        uint8_t body[maxMessage] = {};
        const auto t = demoTile (0, 2);
        const int n = encodeTile (4, t, body);
        Message m;
        bool refused = true;

        for (int i = 0; i < n; ++i)         // one damaged byte anywhere
        {
            uint8_t bad[maxMessage];
            memcpy (bad, body, (size_t) n);
            bad[i] = (uint8_t) ((bad[i] + 1) & 0x7F);
            refused = refused && ! decode (bad, n, m);
        }

        for (int cut = 0; cut < n; ++cut)   // cut short anywhere
            refused = refused && ! decode (body, cut, m);

        check (refused, "switch screens: a damaged or cut-off message is refused, never drawn");
        check (! decode (nullptr, 0, m) && ! decode (body, n + 1, m), "switch screens: nothing, and a message with a byte too many, are refused");

        // A kind of item this program has never heard of (from a newer app) is left out; the rest is kept.
        uint8_t newer[maxMessage];
        memcpy (newer, body, (size_t) n);
        newer[19] = 99;
        int sum = 0;
        for (int i = 0; i < n - 1; ++i) sum += newer[i];
        newer[n - 1] = (uint8_t) (sum & 0x7F);
        check (decode (newer, n, m) && m.tile.numItems == t.numItems && m.tile.items[0].kind == itemNone && m.tile.items[1].kind == itemLanes
               && m.tile.background == t.background,
               "switch screens: an item of a kind this program does not know is left out and the rest of the tile is kept");

        Status s;
        s.program = 2; s.screens = 17; s.tilesHeard = 12345; s.mode = showDemoPage; s.page = 9;
        const int sn = encodeStatus (s, body);
        check (decode (body, sn, m) && m.command == commandStatus && m.status.program == 2 && m.status.screens == 17 && m.status.tilesHeard == 12345
               && m.status.mode == showDemoPage && m.status.page == 9, "switch screens: the controller's answer (program, screens, tiles taken in) is read back");
        const int hn = encodeHello (body);
        const bool hello = decode (body, hn, m) && m.command == commandHello;
        const int shn = encodeShow (showDemoPage, 7, body);
        check (hello && decode (body, shn, m) && m.command == commandShow && m.mode == showDemoPage && m.page == 7, "switch screens: 'are you there' and 'show this' are read back");
    }

    // ---- the drawing ----
    {
        bool allFit = true, cornersRight = true, allHaveInk = true;
        juce::String misfit;

        for (int page = 0; page < numDemoPages(); ++page)
            for (int p = 0; p < demoTilesPerPage; ++p)
            {
                const auto t = demoTile (page, p);
                bool fits = false;
                const auto dots = dotsOf (t, false, &fits);

                if (! fits)
                {
                    allFit = false;
                    misfit = demoPageName (page);
                }

                const Colour edge = t.borderWidth > 0 ? t.border : t.background;
                cornersRight = cornersRight && dots[0] == edge && dots[(size_t) (side * side - 1)] == edge
                            && dots[(size_t) ((t.borderWidth + 1) * side + t.borderWidth + 1)] == t.background;

                int other = 0;
                for (const auto d : dots)
                    other += d != t.background && d != edge ? 1 : 0;
                allHaveInk = allHaveInk && other > 400;
            }

        check (allFit, "switch screens: every sample tile fits its 240 by 240 screen" + (misfit.isEmpty() ? juce::String() : " (not: " + misfit + ")"));
        check (cornersRight, "switch screens: each tile's edge is its border colour and inside it is the background colour");
        check (allHaveInk, "switch screens: every sample tile has something drawn on it");

        const auto recording = demoTile (0, 1);
        check (recording.flashCentis == 50 && dotsOf (recording, false)[0] == colours::red && dotsOf (recording, true)[0] == colours::redDark,
               "switch screens: a recording track flashes between red and dark red, half a second each");

        Tile tooLong;
        tooLong.items[tooLong.numItems++] = demoTile (14, 2).items[0];
        snprintf (tooLong.items[0].text, sizeof tooLong.items[0].text, "%s", "WWWWWWWWWWWWWWW");
        bool fits = true;
        dotsOf (tooLong, false, &fits);
        check (! fits, "switch screens: words too wide for the screen even at the smallest size are reported, not hidden");

        // Words that do not fit on one line go onto two, then down a size: the same words are narrower one size down.
        check (textWidth ("Delay throw", textWords) > textWidth ("Delay throw", textSmall) && textWidth ("Delay throw", textSmall) > textWidth ("Delay throw", textTiny)
               && textWidth ("8", textBig) > textWidth ("8", textWords), "switch screens: the four sizes of letters are four different sizes");

        // Every effect the rig has, as a switch tile in each of the three off looks, on and off.
        bool effectsFit = true, namesShort = true;
        juce::String worst;

        for (const auto& type : fx::effectTypes())
        {
            const auto name = SwitchScreens::shortName (type.name);
            namesShort = namesShort && name.isNotEmpty() && name.length() <= maxText;

            for (int look = 0; look < numOffLooks; ++look)
                for (int kind = 0; kind < numPedalKinds; ++kind)
                    for (int on = 0; on < 2; ++on)
                    {
                        bool ok = false;
                        dotsOf (effectTile (name.toRawUTF8(), nullptr, on == 1, look, colours::electric, kind, colours::green, colours::white), false, &ok);
                        if (! ok) { effectsFit = false; worst = type.name; }
                    }
        }

        // The gear pictures (17 Dec 2026): every effect a chain can hold has one, each lies inside its own size, and each
        // fits on a tile in every look, on and off, under a name of two lines.
        {
            bool allHave = true, allInside = true, allFit = true, jobsHave = true;
            juce::String missing, outside, notFitting;

            for (const auto& type : fx::effectTypes())
                if (type.id != "wetfilter" && gearKind (type.id.c_str()) < firstGearKind)
                {
                    allHave = false;
                    missing << type.id << " ";
                }

            for (const char* job : { "@tuner", "@tap", "@take", "@ab", "@expression" })
                jobsHave = jobsHave && gearKind (job) >= firstGearKind;

            for (int i = 0; i < numGearPictures(); ++i)
            {
                if (! gearPictureFits (i) || gearKind (gearPictureId (i)) != firstGearKind + i)
                {
                    allInside = false;
                    outside << gearPictureId (i) << " ";
                }

                for (int look = 0; look < numOffLooks; ++look)
                    for (int on = 0; on < 2; ++on)
                        for (const char* second : { (const char*) nullptr, "Suppressor" })
                        {
                            bool ok = false;
                            dotsOf (effectTile ("Noise Suppress", second, on == 1, look, colours::electric, gearKind (gearPictureId (i)), 0, 0), false, &ok);
                            if (! ok) { allFit = false; notFitting << gearPictureId (i) << " "; }
                        }
            }

            check (allHave && jobsHave, "switch screens: every effect has a picture of its gear, and so do the tuner, tap, test take, A/B and the expression pedal"
                                        + (missing.isEmpty() ? juce::String() : " (not: " + missing.trim() + ")"));
            check (allInside && firstGearKind + numGearPictures() <= 127, "switch screens: every gear picture lies inside its own size and has its own number (below 128, as MIDI needs)"
                                        + (outside.isEmpty() ? juce::String() : " (not: " + outside.trim() + ")"));
            {
                // Room to spare goes to the picture (Tom, 17 Dec 2026: they looked small on the bench screen): a tall stomp box
                // under a short name is drawn taller than its own 150 dots (159 since that day; the name's chip takes the rest).
                const auto dots = dotsOf (effectTile ("TS", nullptr, false, lookChainBorder, colours::electric, gearKind ("ts"), 0, 0), false, nullptr);
                const auto rowUsed = [&dots] (int y) { for (int x = 100; x < 140; ++x) if (dots[(size_t) (y * side + x)] != colours::black) return true; return false; };
                int top = 12;           // below the 10-dot border
                while (top < side && ! rowUsed (top)) ++top;
                int bottom = top;
                while (bottom < side && rowUsed (bottom)) ++bottom;
                check (bottom - top >= 155, "switch screens: a gear picture grows into the room the words leave (a stomp box "
                                            + juce::String (bottom - top) + " dots tall)");
            }
            check (allFit, "switch screens: every gear picture fits on a tile under a two-line name, in every look, on and off"
                           + (notFitting.isEmpty() ? juce::String() : " (not: " + notFitting.trim() + ")"));

            // A gear picture travels as a pedal kind like any other: the same message an older program reads, which then
            // draws its plain stomp box in the colours sent (so the app sends them too).
            Tile t = effectTile ("Uni-Vibe", nullptr, true, lookChainBorder, colours::electric, gearKind ("univibe"), colours::green, colours::white);
            uint8_t bytes[maxMessage];
            Message m;
            const int n = encodeTile (2, t, bytes);
            check (n > 0 && decode (bytes, n, m) && sameTile (m.tile, t) && m.tile.items[0].pedalKind == gearKind ("univibe") && m.tile.items[0].body == colours::green,
                   "switch screens: a gear picture goes to the controller in the message it already reads, with plain colours for an older program");

            // Lit and unlit draw differently (the lamp, the meter's light), and a picture changes no dot outside its tile's middle.
            const auto onDots = dotsOf (effectTile ("1176LN", nullptr, true, lookFullWhite, colours::electric, gearKind ("comp"), 0, 0), false);
            auto offTile = effectTile ("1176LN", nullptr, true, lookFullWhite, colours::electric, gearKind ("comp"), 0, 0);
            offTile.items[0].lit = 0;
            check (onDots != dotsOf (offTile, false), "switch screens: a gear picture's lamp shows whether the effect is on");
        }

        // Tom's own names for the gear (17 Dec 2026): his name in place of the plain one, two lines when it is long.
        {
            SwitchScreens named;
            named.setGearNames (gearnames::parse ("ts = Tube Screamer | Overdrive Pro | Maker\ngate = Noise Suppressor | NS | Maker\nbuscomp = G Bus Compressor\n"));
            const auto ts = named.effectWords ("ts", "Tube Screamer style"), gate = named.effectWords ("gate", "Noise gate"),
                       bus = named.effectWords ("buscomp", "Bus compressor (SSL style)"), fuzz = named.effectWords ("fuzz", "Fuzz Face style");
            check (ts.first == "Tube Screamer" && ts.second.isEmpty() && gate.first == "Noise" && gate.second == "Suppressor"
                     && bus.first == "G Bus" && bus.second == "Compressor" && fuzz.first == "Fuzz Face" && fuzz.second.isEmpty(),
                   "switch screens: an effect switch shows Tom's own name for the gear (two lines when it is long), else the plain name");
        }

        check (namesShort, "switch screens: every effect's name cuts down to 15 letters or fewer for its tile");
        check (effectsFit, "switch screens: every effect's tile fits, in every look and with every kind of pedal picture" + (worst.isEmpty() ? juce::String() : " (not: " + juce::String (worst) + ")"));
        check (SwitchScreens::shortName ("1176 style compressor") == "1176 comp" && SwitchScreens::shortName ("Whammy style pedal") == "Whammy",
               "switch screens: an effect's name is cut down the way the phone screen cuts it (\"1176 style compressor\" is \"1176 comp\")");
    }

    // ---- Tom's rules: what each switch's screen shows ----
    {
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        Inputs in;
        in.looperJob[0] = job (LoopAction::recPlay, 0);
        in.looperJob[1] = job (LoopAction::stop, 0);
        in.looperJob[2] = job (LoopAction::playStop, 0);
        in.looperJob[3] = job (LoopAction::undoRedo, -1);
        in.looperJob[4] = job (LoopAction::allStartStop, -2);
        in.looperJob[5] = job (LoopAction::bankToggle, -2);
        in.looperJob[6] = job (LoopAction::recPlay, -1);
        in.looperJob[7] = job (LoopAction::clear, 0);
        in.track[0].rcInputs = rcInst1L | rcInst1R;         // acoustic and stomp
        in.track[2].rcInputs = 63;                          // every socket
        in.currentTrack = 2;

        screens.update (in);
        const auto& track = screens.face (0).tile;
        check (track.background == colours::blue && track.flashCentis == 0 && firstWords (track) == "1" && track.items[0].size == textBig
               && track.items[1].kind == itemLanes && track.items[1].numPictures == 2 && track.items[1].pictures[0] == picAcoustic && track.items[1].pictures[1] == picKick,
               "switch screens: an empty loop track is blue, with its number and its lanes as pictures (acoustic guitar, kick drum)");
        check (screens.face (1).tile.background == colours::blue && firstWords (screens.face (1).tile) == "Stop 1",
               "switch screens: a stop switch is blue while its track is empty");
        check (screens.face (4).tile.background == colours::dim && firstWords (screens.face (4).tile) == "All start" && screens.face (4).tile.items[0].backing == 0,
               "switch screens: All start/stop is dim with nothing recorded (dark grey, paler words, no patch)");
        check (screens.face (5).tile.background == colours::white && firstWords (screens.face (5).tile) == "Bank 1", "switch screens: bank 1 is white");
        check (firstWords (screens.face (6).tile) == "3" && screens.face (6).tile.items[1].numPictures == 3 && screens.face (6).tile.items[1].more == 2
               && screens.face (6).tile.items[1].pictures[0] == picMic,
               "switch screens: a switch for 'the current track' shows that track's number, and five lanes show three pictures and +2");
        check (screens.face (7).tile.background == colours::dim && screens.face (8).tile.background == colours::dim && firstWords (screens.face (8).tile) == "Switch 9",
               "switch screens: a switch with nothing to do just now is dim");

        in.track[0].state = TrackState::recording;
        screens.update (in);
        check (screens.face (0).tile.background == colours::red && screens.face (0).tile.flashTo == colours::redDark && screens.face (0).tile.flashCentis == 50,
               "switch screens: a recording track flashes red");
        check (screens.face (1).tile.background == colours::red && screens.face (2).tile.background == colours::red && firstWords (screens.face (2).tile) == "Stop 1",
               "switch screens: a stop switch is red while its track records");
        check (screens.face (4).tile.background == colours::green && firstWords (screens.face (4).tile) == "All stop", "switch screens: All start/stop is green and says All stop while anything records or plays");

        in.track[0].state = TrackState::playing;
        in.track[0].hasAudio = true;
        screens.update (in);
        check (screens.face (0).tile.background == colours::green && screens.face (0).tile.flashCentis == 0, "switch screens: a playing track is green");
        check (screens.face (1).tile.background == colours::red, "switch screens: a stop switch is red while its track plays");
        check (screens.face (7).tile.background == colours::white && firstWords (screens.face (7).tile) == "Clear 1", "switch screens: a clear switch is white once its track holds a loop");

        in.track[0].state = TrackState::overdubbing;
        screens.update (in);
        check (screens.face (0).tile.background == colours::yellow, "switch screens: an overdubbing track is yellow");

        in.track[0].state = TrackState::stopped;
        screens.update (in);
        check (screens.face (0).tile.background == colours::red && screens.face (0).tile.flashCentis == 0, "switch screens: a stopped track is steady red");
        check (screens.face (1).tile.background == colours::dim && firstWords (screens.face (1).tile) == "Stop 1" && firstWords (screens.face (2).tile) == "Play 1",
               "switch screens: a stop switch is dim when its track is recorded but stopped (and a play/stop switch then says Play)");
        check (screens.face (4).tile.background == colours::red && firstWords (screens.face (4).tile) == "All start", "switch screens: All start/stop is red and says All start when everything is stopped");

        in.bank = 1;
        screens.update (in);
        check (screens.face (5).tile.background == colours::purple && firstWords (screens.face (5).tile) == "Bank 2", "switch screens: bank 2 is purple");

        // Undo: white unused, red "Redo" after an undo, green "Undo" after a redo, white again once something new is recorded.
        in.track[0].state = TrackState::playing;
        screens.update (in);
        const bool unused = screens.face (3).tile.background == colours::white && firstWords (screens.face (3).tile) == "Undo";
        in.track[0].undone = true;
        screens.update (in);
        const bool undone = screens.face (3).tile.background == colours::red && firstWords (screens.face (3).tile) == "Redo";
        in.track[0].undone = false;
        screens.update (in);
        const bool redone = screens.face (3).tile.background == colours::green && firstWords (screens.face (3).tile) == "Undo";
        screens.update (in);
        const bool stays = screens.undoLamp() == SwitchScreens::UndoLamp::redone;
        in.track[1].state = TrackState::recording;
        screens.update (in);
        const bool whiteAgain = screens.face (3).tile.background == colours::white && firstWords (screens.face (3).tile) == "Undo";
        check (unused && undone && redone && stays && whiteAgain,
               "switch screens: undo is white unused, red 'Redo' after an undo, green 'Undo' after a redo, and white again when a new loop is recorded");

        in.track[1].state = TrackState::playing;
        in.track[1].hasAudio = true;
        in.track[1].undone = true;
        screens.update (in);
        const bool red = screens.undoLamp() == SwitchScreens::UndoLamp::undone;
        in.track[1] = {};
        screens.update (in);
        check (red && screens.undoLamp() == SwitchScreens::UndoLamp::unused, "switch screens: an undone loop that is then cleared leaves undo white, not green");

        // The white-outline look turns every white tile into a white outline on black.
        auto st = screens.settings();
        st.offLook = lookWhiteOutline;
        screens.setSettings (st);
        in.bank = 0;
        screens.update (in);
        check (screens.face (5).tile.background == colours::black && screens.face (5).tile.border == colours::white && screens.face (5).tile.borderWidth > 0,
               "switch screens: with the white outline look, a white tile is a white outline on black");
    }

    // ---- effect switches ----
    {
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        Inputs in;
        auto& drive = in.effect[0];
        drive.used = true; drive.action = 12; drive.chain = 2; drive.chainName = "Electric"; drive.effectId = "ts"; drive.effectName = "Tube screamer style drive"; drive.toggle = 0;
        auto& harmony = in.effect[1];
        harmony.used = true; harmony.action = 8; harmony.chainName = "Vocal"; harmony.second = "Key of G";
        auto& tap = in.effect[2];
        tap.used = true; tap.action = 2; tap.second = "120";
        auto& wah = in.effect[3];
        wah.used = true; wah.action = 6; wah.chainName = "Tom acoustic";
        in.effect[4].used = true; in.effect[4].action = 10; in.effect[4].chainName = "Bass"; in.effect[4].effectId = "bass9"; in.effect[4].effectName = "Bass"; in.effect[4].toggle = 1;
        in.looperJob[0] = job (LoopAction::recPlay, 0);     // the effects have taken switch 1 from the looper
        in.bpm = 120.0;

        bool looksRight = true;

        for (int look = 0; look < numOffLooks; ++look)
        {
            auto st = screens.settings();
            st.offLook = look;
            screens.setSettings (st);
            in.effect[0].toggle = 0;
            screens.update (in);
            const auto off = screens.face (0).tile;
            in.effect[0].toggle = 1;
            screens.update (in);
            const auto on = screens.face (0).tile;

            looksRight = looksRight && on.background == colours::purple && off.items[0].kind == itemPedal && off.items[0].lit == 0 && on.items[0].lit == 1
                      && firstWords (off).isNotEmpty() && firstWords (off).length() <= maxText;

            if (look == lookChainBorder)
                looksRight = looksRight && off.background == colours::black && off.border == colours::electric && on.border == colours::electric && off.borderWidth > 0 && on.borderWidth > 0;
            else if (look == lookWhiteOutline)
                looksRight = looksRight && off.background == colours::black && off.border == colours::white && off.borderWidth > 0 && on.borderWidth == 0;
            else
                looksRight = looksRight && off.background == colours::white && off.borderWidth == 0 && on.borderWidth == 0;
        }

        check (looksRight, "switch screens: an effect switch is purple when on, and off it follows the look chosen (chain colour border, white outline, or white all over), with its pedal picture");

        auto st = screens.settings();
        st.offLook = lookChainBorder;
        screens.setSettings (st);
        screens.update (in);
        check (SwitchScreens::chainColour ("Vocal") == colours::vocal && SwitchScreens::chainColour ("Tom acoustic") == colours::acoustic
               && SwitchScreens::chainColour ("Electric") == colours::electric && SwitchScreens::chainColour ("Bass on electric") == colours::electric
               && SwitchScreens::chainColour ("Bass") == colours::bass && SwitchScreens::chainColour ("Stomp") == colours::stomp
               && SwitchScreens::chainColour ("Duo vocal") == colours::duo
               && screens.face (4).tile.border == colours::bass && screens.face (3).tile.border == colours::acoustic,
               "switch screens: the chain colours are red vocal, yellow acoustic, blue electric, orange bass, purple stomp and green duo, taken from the chain's name");

        // Kept with the gear pictures (Tom, 18 Dec 2026: "the same effects on different chains, so I'll need to know which chain it's on"): an
        // effect switch's whole outer ring is its chain's colour, on and off, with its gear picture drawn inside it.
        {
            bool ringKept = true;
            juce::String odd;

            for (const int toggle : { 0, 1 })
            {
                in.effect[4].toggle = toggle;
                screens.update (in);
                const auto t = screens.face (4).tile;
                const auto dots = dotsOf (t, false);
                bool hasPicture = false;

                for (int i = 0; i < t.numItems; ++i)
                    hasPicture = hasPicture || t.items[i].kind == itemPedal;

                bool ring = t.borderWidth > 0 && t.border == colours::bass && hasPicture;

                for (int k = 0; k < side && ring; ++k)
                    ring = dots[(size_t) k] == colours::bass && dots[(size_t) ((side - 1) * side + k)] == colours::bass
                        && dots[(size_t) (k * side)] == colours::bass && dots[(size_t) (k * side + side - 1)] == colours::bass;

                if (! ring)
                    odd << (toggle ? "on " : "off ");

                ringKept = ringKept && ring;
            }

            in.effect[4].toggle = 1;
            screens.update (in);
            check (ringKept, "switch screens: with the gear pictures the chain colour border stays, all round the tile, on and off (Tom, 18 Dec 2026)"
                               + (odd.isEmpty() ? juce::String() : " (not: " + odd + ")"));
        }

        const auto& h = screens.face (1).tile;
        check (h.background == colours::black && h.border == colours::vocal && firstWords (h) == "Harmony" && h.numItems == 3 && juce::String (h.items[2].text) == "Key of G"
                 && h.items[0].kind == itemPedal && h.items[0].pedalKind == gearKind ("harmony"),
               "switch screens: a hold effect shows a picture of its gear, its name, and the key for the harmony");
        {
            auto slotIn = in;
            auto& hs = slotIn.effect[5];
            hs.used = true; hs.action = 11; hs.chainName = "Vocal"; hs.effectId = "harmony"; hs.effectName = "Harmony"; hs.second = "Key of D"; hs.toggle = 1;
            screens.update (slotIn);
            const auto& hk = screens.face (5).tile;
            check (hk.background == colours::purple && firstWords (hk) == "Harmony" && hk.numItems == 3 && juce::String (hk.items[2].text) == "Key of D"
                     && hk.items[0].kind == itemPedal && hk.items[0].pedalKind == gearKind ("harmony"),
                   "switch screens: the harmony's own on/off switch shows its key too (Tom, 17 Dec 2026: the quick way to see it)");
            screens.update (in);
        }
        in.held[1] = true;
        screens.update (in);
        check (screens.face (1).tile.background == colours::purple, "switch screens: a hold effect is purple while its switch is held");

        const auto& t = screens.face (2).tile;
        check (t.background == colours::purple && t.flashTo == colours::black && t.flashCentis == 25 && juce::String (t.items[2].text) == "120",
               "switch screens: tap tempo blinks in time (120 beats a minute is a quarter of a second on, a quarter off)");
        in.bpm = 0.0;
        in.effect[2].second = {};
        screens.update (in);
        check (screens.face (2).tile.flashCentis == 0 && screens.face (2).tile.background == colours::black, "switch screens: with no tempo yet, tap tempo is steady and off");
        check (screens.reportText().contains ("Switch 1: Tube screamer") && screens.reportText().contains ("Sending") == false && screens.reportText().contains ("Off. Nothing is opened or sent."),
               "switch screens: the report says what each switch's screen shows, and that nothing is being sent");

        // The drive- and amp-stepping switches (3 Dec 2026): words, with the drive or amp in now underneath, in the chain's colour.
        in.effect[5].used = true; in.effect[5].action = EffectsRack::actionNextDrive; in.effect[5].chainName = "Electric"; in.effect[5].second = "TubeScreamer";
        in.effect[6].used = true; in.effect[6].action = EffectsRack::actionPreviousDrive; in.effect[6].chainName = "Electric";
        in.effect[7].used = true; in.effect[7].action = EffectsRack::actionPreviousAmp; in.effect[7].chainName = "Electric"; in.effect[7].second = "Clean";
        screens.update (in);
        const auto& nd = screens.face (5).tile;
        check (firstWords (nd) == "Next drive" && nd.numItems == 3 && juce::String (nd.items[2].text) == "TubeScreamer" && nd.border == colours::electric
                 && nd.items[0].pedalKind == gearKind ("ts") && screens.face (7).tile.items[0].pedalKind == gearKind ("amp")
                 && firstWords (screens.face (6).tile) == "Prev drive" && firstWords (screens.face (7).tile) == "Prev amp" && juce::String (screens.face (7).tile.items[2].text) == "Clean",
               "switch screens: the next and previous drive and previous amp switches name themselves over a picture of the drive or amp, with the one in now underneath");
    }

    // ---- sending ----
    {
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        std::vector<Message> got;
        int unreadable = 0;
        screens.sendMidi = [&] (const juce::MidiMessage& message)
        {
            Message m;
            if (message.isSysEx() && decode (message.getSysExData(), message.getSysExDataSize(), m))
                got.push_back (m);
            else
                ++unreadable;
        };
        const auto tilesFor = [&] (int screen)
        {
            int n = 0;
            for (const auto& m : got)
                n += m.command == commandTile && m.screen == screen ? 1 : 0;
            return n;
        };

        Inputs in;
        for (int sw = 0; sw < 6; ++sw)
            in.looperJob[(size_t) sw] = job (LoopAction::recPlay, sw);

        for (int i = 0; i < 12; ++i)
            screens.update (in);

        check (got.empty() && screens.messagesSent() == 0 && ! screens.outputIsOpen(), "switch screens: switched off (as it starts), no MIDI output is opened and nothing is sent");

        auto st = screens.settings();
        st.send = true;
        screens.setSettings (st);
        screens.update (in);
        bool first = unreadable == 0 && got.size() == 5 && got[0].command == commandShow && got[0].mode == showRig && got[1].command == commandHello;
        for (int s = 0; s < 3 && first; ++s)
            first = got[(size_t) (2 + s)].command == commandTile && got[(size_t) (2 + s)].screen == s && sameTile (got[(size_t) (2 + s)].tile, screens.face (s).tile);
        check (first, "switch screens: switched on, the controller is told what to show, asked if it is there, and sent the three bench screens' tiles");

        got.clear();
        screens.update (in);
        screens.update (in);
        check (tilesFor (0) + tilesFor (1) + tilesFor (2) == 0, "switch screens: a tile that has not changed is not sent again straight away");

        in.track[1].state = TrackState::recording;
        screens.update (in);
        check (tilesFor (1) == 1 && tilesFor (0) == 0 && tilesFor (2) == 0 && got.back().tile.flashCentis == 50,
               "switch screens: when one switch's state changes, that screen's tile goes out at once and the others do not");

        got.clear();
        for (int i = 0; i < 40; ++i)
            screens.update (in);
        check (tilesFor (0) >= 2 && tilesFor (1) >= 2 && tilesFor (2) >= 2 && tilesFor (0) <= 4,
               "switch screens: every screen's tile is sent again a little later, so a controller that missed one is put right");

        st.bench = { 5, 0, 1 };
        screens.setSettings (st);
        got.clear();
        screens.update (in);
        Message* toFirst = nullptr;
        for (auto& m : got)
            if (m.command == commandTile && m.screen == 0)
                toFirst = &m;
        check (toFirst != nullptr && sameTile (toFirst->tile, screens.face (5).tile) && screens.switchForScreen (0) == 5 && screens.switchForScreen (2) == 1,
               "switch screens: each bench screen shows the switch chosen for it");

        // The board (2 Dec 2026): a controller with 18 screens puts each one above its own switch.
        check (screens.switchForScreen (0, 18) == 0 && screens.switchForScreen (2, 18) == 2 && screens.switchForScreen (7, 18) == tunerSwitch
                 && screens.switchForScreen (9, 18) == 6 && screens.switchForScreen (12, 18) == 10 && screens.switchForScreen (16, 18) == 16
                 && screens.switchForScreen (17, 18) == pageSwitch && screens.switchForScreen (18, 18) == -1 && screens.switchForScreen (16, 17) == 16
                 && screens.switchForScreen (0, 3) == 5,
               "switch screens: on the board each screen shows the switch under it (SW 8 the tuner, SW 10 bank, SW 13 FX A, SW 18 PAGE), on the bench the ones picked");

        {
            auto board = in;
            board.tunerOn = true;
            screens.update (board);
            const bool tunerLit = screens.face (tunerSwitch).tile.background == tile::colours::purple && screens.face (tunerSwitch).words.contains ("Tuner");
            board.tunerOn = false;
            board.bpm = 96.0;
            screens.update (board);
            const auto& tunerOff = screens.face (tunerSwitch).tile;
            const auto& tap = screens.face (tapSwitch).tile;
            check (tunerLit && tunerOff.background == tile::colours::black && tunerOff.items[0].kind == itemPedal && tunerOff.items[0].pedalKind == gearKind ("@tuner")
                     && screens.face (tapSwitch).words.contains ("96") && tap.flashCentis > 0 && tap.items[0].pedalKind == gearKind ("@tap")
                     && screens.face (15).words.contains ("does nothing"),
                   "switch screens: SW 8 shows the tuner with its picture (purple when on), SW 9 the tapped tempo blinking in time, an FX switch with nothing on it says so");
            screens.update (in);
        }

        // PAGE (2 Dec 2026): held, FX D and FX E show the songs they would load, over whatever effect is on them.
        {
            auto board = in;
            board.effect[(size_t) nextSongSwitch].used = true;
            board.pageHeld = true;
            board.previousSong = "Wagon Wheel";
            board.nextSong = "";
            screens.update (board);
            const bool heldLook = screens.face (pageSwitch).words.contains ("held") && screens.face (previousSongSwitch).words.contains ("< Prev")
                                  && screens.face (previousSongSwitch).words.contains ("Wagon Wheel") && screens.face (nextSongSwitch).words.contains ("Last song");
            board.pageHeld = false;
            screens.update (board);
            check (heldLook && screens.face (pageSwitch).words.contains ("tap page down") && ! screens.face (previousSongSwitch).words.contains ("Prev")
                     && ! screens.face (nextSongSwitch).words.contains ("Last song"),
                   "switch screens: PAGE held turns FX D and E into the previous and next song (\"Last song\" at the end), let go they are effects again");
            screens.update (in);
        }

        // The controller answers: the app believes it, and sends as many screens as it says it has.
        check (! screens.controllerAnswering(), "switch screens: before the controller answers, the tab says it has not");
        Status status;
        status.program = 2; status.screens = 18; status.tilesHeard = 40;
        uint8_t body[maxMessage];
        const int n = encodeStatus (status, body);
        screens.handleMidi ("Teensy MIDI", juce::MidiMessage::createSysExMessage (body, n));
        screens.handleMidi ("Teensy MIDI", juce::MidiMessage::noteOn (10, 60, (juce::uint8) 100));
        got.clear();
        screens.update (in);
        int newScreens = 0;      // the three bench screens have theirs already
        for (int s = 3; s < maxScreens; ++s)
            newScreens += tilesFor (s) > 0 ? 1 : 0;
        check (screens.controllerAnswering() && screens.controllerStatus().screens == 18 && newScreens == numPedalSwitches - 3 && screens.statusLine().contains ("18 screens"),
               "switch screens: when the controller answers that it has 18 screens, every switch the app knows gets a screen");

        st.show = showDemoPage;
        st.page = 4;
        screens.setSettings (st);
        got.clear();
        screens.update (in);
        check (! got.empty() && got[0].command == commandShow && got[0].mode == showDemoPage && got[0].page == 4, "switch screens: choosing a sample page tells the controller at once");

        st.send = false;
        screens.setSettings (st);
        got.clear();
        for (int i = 0; i < 10; ++i)
            screens.update (in);
        check (got.empty(), "switch screens: switched off again, nothing more is sent");

        SwitchScreens other;
        other.setUseRealDevices (false);
        st.send = true;
        st.offLook = lookWhiteOutline;
        screens.setSettings (st);
        other.loadStateText (screens.stateText());
        check (other.settings() == screens.settings() && screens.stateText().contains ("off look = white outline") && screens.stateText().contains ("bench screen 1 = 6"),
               "switch screens: the choices are remembered in a small text file and read back the same");
    }

    // ---- gear pictures sent by the app (17 Dec 2026, Tom: a new effect's picture must never need the controller's program
    // loaded again). The pretend controller below is the very store and decoder the Teensy runs (firmware/shared). ----
    {
        const auto sendAll = [] (SentPictures& store, int& messages, bool& allSmall)
        {
            uint8_t bytes[maxMessage + 2];
            for (int i = 0; i < numGearPictures(); ++i)
                for (int first = 0; first < gearPictureShapes (i);)
                {
                    int taken = 0;
                    const int n = encodeGearPicture (i, first, i == 0 && first == 0, bytes, taken);
                    Message m;
                    if (n <= 0 || taken <= 0 || n > maxMessage || ! decode (bytes, n, m) || m.command != commandPicture)
                    {
                        allSmall = false;
                        return;
                    }
                    for (int k = 0; k < n; ++k) allSmall = allSmall && bytes[k] < 128;
                    store.take (m.piece.kind, m.piece.startOver, m.piece.total, m.piece.first, m.piece.w, m.piece.h, m.piece.shapes, m.piece.count);
                    first += taken;
                    ++messages;
                }
        };

        auto store = std::make_unique<SentPictures>();
        store->clear();
        int messages = 0;
        bool allSmall = true;
        sendAll (*store, messages, allSmall);
        int shapes = 0;
        for (int i = 0; i < numGearPictures(); ++i) shapes += gearPictureShapes (i);
        // The bound was half the store until 28 Dec 2026, when 59 pictures filled exactly half and each new effect had to thin an
        // older picture to fit. The store is emptied at the app's first send after a start and a picture sent again goes back into
        // its own room (the checks below), so a set only has to fit; two thirds leaves a third spare. Past that, give the
        // controller's program a bigger store (SentPictures::maxShapes) before adding more.
        check (allSmall && store->complete() == numGearPictures() && shapes <= SentPictures::maxShapes * 2 / 3,
               "switch screens: every gear picture goes to the controller in " + juce::String (messages) + " messages of 7-bit bytes, and comes back whole ("
               + juce::String (shapes) + " shapes, under two thirds of the controller's room)");

        // Drawn from what was sent, every picture is dot for dot the built-in one, lit and unlit, in every look.
        bool same = true;
        juce::String differ;
        for (int i = 0; i < numGearPictures(); ++i)
            for (int on = 0; on < 2; ++on)
            {
                const auto t = effectTile ("Tube Screamer", nullptr, on == 1, on == 1 ? lookChainBorder : lookWhiteOutline, colours::electric, firstGearKind + i, 0, 0);
                const auto builtIn = dotsOf (t, false);
                drawWithSentPictures (store.get());
                const auto sent = dotsOf (t, false);
                drawWithSentPictures (nullptr);
                if (builtIn != sent) { same = false; differ << gearPictureId (i) << " "; }
            }
        check (same, "switch screens: a gear picture drawn from what the app sent is dot for dot the built-in one" + (differ.isEmpty() ? juce::String() : " (not: " + differ.trim() + ")"));

        // A sent picture wins over the built-in one, and a number the controller has no picture for is drawn from what was sent.
        const int ts = gearKind ("ts"), fresh = firstGearKind + numGearPictures();
        std::vector<GearShape> red;
        {
            float w = 0, h = 0; const GearShape* sh = nullptr; int count = 0;
            store->get (ts, w, h, sh, count);
            red.assign (sh, sh + count);
            const std::vector<GearShape> plain (sh, sh + count);    // a copy: sending ts again writes into its own room in the store
            for (auto& g : red) g.rgb = 0xd42222;
            uint8_t bytes[maxMessage + 2];
            for (int k : { ts, fresh })
                for (int first = 0; first < count;)
                {
                    int taken = 0;
                    const int n = encodePicture (k, w, h, k == ts ? red.data() : plain.data(), count, first, false, bytes, taken);
                    Message m;
                    if (n > 0 && taken > 0 && decode (bytes, n, m))
                        store->take (m.piece.kind, m.piece.startOver, m.piece.total, m.piece.first, m.piece.w, m.piece.h, m.piece.shapes, m.piece.count);
                    first += juce::jmax (1, taken);
                }
        }
        const auto tileOf = [] (int kind) { return effectTile ("Drive", nullptr, true, lookChainBorder, colours::electric, kind, colours::green, colours::white); };
        const auto tsBuiltIn = dotsOf (tileOf (ts), false), freshBuiltIn = dotsOf (tileOf (fresh), false);
        drawWithSentPictures (store.get());
        const auto tsSent = dotsOf (tileOf (ts), false), freshSent = dotsOf (tileOf (fresh), false);
        drawWithSentPictures (nullptr);
        check (store->complete() == numGearPictures() + 1 && tsSent != tsBuiltIn && freshSent != freshBuiltIn && freshSent == dotsOf (tileOf (ts), false),
               "switch screens: a picture sent again is drawn in place of the built-in one, and a number the controller never had is drawn from what was sent");

        // Damage is refused: a piece out of its turn, a value that is not a number, a broken check byte; starting over forgets all.
        {
            GearShape g;
            g.v[0] = 1; g.v[1] = 1; g.v[2] = 10; g.v[3] = 10;
            const int before = store->complete();
            const bool outOfTurn = ! store->take (fresh + 1, false, 4, 2, 50, 50, &g, 1) && ! store->has (fresh + 1);
            GearShape nan = g;
            nan.v[2] = std::numeric_limits<float>::quiet_NaN();
            const bool noNan = ! store->take (fresh + 1, false, 1, 0, 50, 50, &nan, 1) && ! store->has (fresh + 1);
            uint8_t bytes[maxMessage + 2];
            int taken = 0;
            const int n = encodeGearPicture (0, 0, false, bytes, taken);
            bytes[n / 2] ^= 1;
            Message m;
            const bool damaged = ! decode (bytes, n, m);
            const bool kept = store->complete() == before;
            store->take (fresh + 1, true, 1, 0, 50, 50, &g, 1);
            check (outOfTurn && noNan && damaged && kept && store->complete() == 1,
                   "switch screens: a picture piece out of its turn, one with a value that is not a number, or a damaged message is refused; a new set forgets the old one");
        }

        // A picture sent again many times goes back into its own room, so a lossy lead never fills the store; the answer
        // says which pictures are whole and how many pieces were thrown away, and reads back as it was written.
        {
            auto room = std::make_unique<SentPictures>();
            room->clear();
            int sent = 0;
            bool small = true;
            for (int round = 0; round < 4; ++round)
            {
                int m = 0;
                uint8_t bytes[maxMessage + 2];
                for (int i = 0; i < numGearPictures(); ++i)
                    for (int first = 0; first < gearPictureShapes (i);)
                    {
                        int taken = 0;
                        const int n = encodeGearPicture (i, first, false, bytes, taken);
                        Message msg;
                        if (n <= 0 || taken <= 0 || ! decode (bytes, n, msg)) { small = false; break; }
                        room->take (msg.piece.kind, false, msg.piece.total, msg.piece.first, msg.piece.w, msg.piece.h, msg.piece.shapes, msg.piece.count);
                        first += taken;
                        ++m;
                    }
                sent += m;
            }
            GearShape g;
            g.v[2] = 5; g.v[3] = 5;
            room->take (firstGearKind + 1, false, 99, 50, 50, 50, &g, 1);         // out of turn: one piece thrown away
            Status st;
            st.takesPictures = true;
            st.pictures = room->complete();
            st.hasHeld = true;
            room->held (st.held);
            st.refused = room->refused();
            uint8_t bytes[maxMessage + 2];
            Message back;
            const bool read = decode (bytes, encodeStatus (st, bytes), back) && back.command == commandStatus && back.status.hasHeld
                              && back.status.pictures == numGearPictures() && back.status.refused == 1;
            bool bits = read;
            for (int i = 0; i < numGearPictures() + 3; ++i)
                bits = bits && heldBit (back.status.held, i) == (i < numGearPictures());
            check (small && room->complete() == numGearPictures() && bits,
                   "switch screens: the whole set sent four times over (" + juce::String (sent) + " pieces) still fits the controller's store, and its answer "
                   "names which pictures it holds and how many pieces it threw away");
        }

        // The app: nothing for an older controller program; the whole set, starting the store afresh, once a new one answers;
        // then only what it says is missing, and nothing while it holds them all.
        SwitchScreens screens;
        screens.setUseRealDevices (false);
        auto pretend = std::make_unique<SentPictures>();
        pretend->clear();
        int pieces = 0, starts = 0, tiles = 0;
        juce::uint32 lose = 0;          // a lead that loses pieces: 0 = none, else one in this many, picked by a fixed sum
        juce::uint32 dice = 12345;
        screens.sendMidi = [&] (const juce::MidiMessage& message)
        {
            Message m;
            if (! message.isSysEx() || ! decode (message.getSysExData(), message.getSysExDataSize(), m))
                return;
            if (m.command == commandTile) ++tiles;
            if (m.command != commandPicture) return;
            ++pieces;
            starts += m.piece.startOver ? 1 : 0;
            dice = dice * 1103515245u + 12345u;
            if (lose > 0 && ((dice >> 16) % lose) == 0)
                return;
            pretend->take (m.piece.kind, m.piece.startOver, m.piece.total, m.piece.first, m.piece.w, m.piece.h, m.piece.shapes, m.piece.count);
        };
        const auto answer = [&] (bool takes, int held)
        {
            Status s;
            s.program = 2; s.screens = 1; s.takesPictures = takes; s.pictures = held;
            uint8_t bytes[maxMessage];
            screens.handleMidi ("Teensy MIDI", juce::MidiMessage::createSysExMessage (bytes, encodeStatus (s, bytes)));
        };
        const auto answerFromStore = [&]
        {
            Status s;
            s.program = 2; s.screens = 1; s.takesPictures = true; s.pictures = pretend->complete();
            s.hasHeld = true;
            pretend->held (s.held);
            s.refused = pretend->refused();
            uint8_t bytes[maxMessage];
            screens.handleMidi ("Teensy MIDI", juce::MidiMessage::createSysExMessage (bytes, encodeStatus (s, bytes)));
        };
        const auto run = [&] (int passes) { Inputs in; for (int i = 0; i < passes; ++i) screens.update (in); };
        auto st = screens.settings();
        st.send = true;
        screens.setSettings (st);
        run (1);
        answer (false, 0);
        run (10);
        const bool olderNone = pieces == 0 && screens.picturesLine().contains ("built-in");

        answerFromStore();
        tiles = 0;
        run (20);
        const bool paced = pieces <= 2 * 20 + 2;                             // two pieces a pass, never a flood
        run (200);
        const bool wholeSet = pieces == messages && starts == 1 && pretend->complete() == numGearPictures() && screens.pictureSetsSent() == 1;
        answer (true, 3);                                   // an answer to a hello sent while the set was going out
        run (10);
        const bool notTwice = pieces == messages;
        juce::Thread::sleep (1600);
        answerFromStore();
        run (10);
        const bool heldLine = pieces == messages && screens.picturesLine().contains ("holds " + juce::String (numGearPictures()));
        pretend->clear();                                   // switched off and on: it lost them
        answerFromStore();
        run (220);
        check (olderNone && paced && wholeSet && notTwice && heldLine && pieces == 2 * messages && starts == 1
               && pretend->complete() == numGearPictures() && screens.pictureSetsSent() == 2 && tiles > 0,
               "switch screens: the app sends its gear pictures only to a controller program that keeps them, two pieces a pass, the whole set once, and again only after the controller says it lost them");

        // A lead that loses one piece in eight (about as many pictures lost as on the first bench try, 24 of 45 kept): each
        // round sends only what is missing, and every picture gets across.
        pretend->clear();
        lose = 8;
        const int before = pieces;
        int rounds = 0;
        for (; rounds < 14 && pretend->complete() < numGearPictures(); ++rounds)
        {
            juce::Thread::sleep (1550);
            answerFromStore();
            run (220);
        }
        const int firstLoss = pieces - before;
        lose = 0;
        juce::Thread::sleep (1550);
        answerFromStore();
        run (10);
        check (pretend->complete() == numGearPictures() && ! screens.picturesGaveUp() && firstLoss < 3 * messages
               && screens.picturesLine().contains ("threw away"),
               "switch screens: on a lead that loses one piece in eight every gear picture gets across in " + juce::String (rounds) + " rounds ("
               + juce::String (firstLoss) + " pieces), sending only what is missing");

        // A lead that loses everything: eight rounds that get nothing across, then the app stops and the report says so.
        pretend->clear();
        lose = 1;
        for (int r = 0; r < 12 && ! screens.picturesGaveUp(); ++r)
        {
            juce::Thread::sleep (1550);
            answerFromStore();
            run (220);
        }
        const int stopped = pieces;
        juce::Thread::sleep (1550);
        answerFromStore();
        run (220);
        check (screens.picturesGaveUp() && pieces == stopped && screens.picturesLine().contains ("stopped sending"),
               "switch screens: on a lead that gets no picture across the app stops after eight rounds, and the report says so");
    }
}

} // namespace gigrig
