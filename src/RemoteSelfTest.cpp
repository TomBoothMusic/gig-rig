#include "AmpModels.h"
#include "effects/amp/NamAmp.h"
#include "RemoteServer.h"
#include "LooperLayout.h"
#include "StompSound.h"
#include "BinaryData.h"
#include "effects/Registry.h"
#include "EffectsPanel.h"

namespace gigrig
{

/** The checks for the remote screen (docs/remote.md): a song's looper layout as words and as
    numbers, what the page can ask the rig to do, and the little server that hands the page out.
    No audio device and no real network card are needed: the engine is the pretend one, and the
    one socket check talks to this computer itself. */
void runRemoteSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    // ---- a looper layout as lines in a song file ----
    {
        int wordsOk = 0, numbersOk = 0, saidInWords = 0, total = 0;
        juce::String firstBad;

        for (int i = 0; i < numBuiltInSongs(); ++i)
        {
            const auto& song = builtInSong (i);
            const auto lines = layout::toLines (song);

            SongSetup back;
            juce::StringArray problems;
            back.assign[0] = decodeRcAssign (13, 1);        // something to be cleared, so "looper links = none" is proven too
            layout::fromLines (lines, back, problems);
            bool same = problems.isEmpty() && layout::toLines (back) == lines && back.beatsPerBar == song.beatsPerBar
                        && back.recThenPlay == song.recThenPlay && back.quantise == song.quantise;

            for (int t = 0; t < numLoopTracks && same; ++t)
                same = back.track[(size_t) t].rcInputs == song.track[(size_t) t].rcInputs && back.track[(size_t) t].bars == song.track[(size_t) t].bars
                       && back.track[(size_t) t].stopMode == song.track[(size_t) t].stopMode && back.track[(size_t) t].returnMode == song.track[(size_t) t].returnMode
                       && back.track[(size_t) t].level == song.track[(size_t) t].level;

            for (int b = 0; b < numLoopBanks && same; ++b)
                for (int sw = 0; sw < 9 && same; ++sw)
                {
                    same = layout::functionWords (back.bank[b][sw]) == layout::functionWords (song.bank[b][sw]);
                    ++total;
                    saidInWords += layout::functionWords (song.bank[b][sw]).startsWith ("rc ") ? 0 : 1;
                }

            wordsOk += same ? 1 : 0;
            if (! same && firstBad.isEmpty())
                firstBad = song.title() + (problems.isEmpty() ? juce::String() : ": " + problems[0]);

            SongSetup viaJson;
            numbersOk += layout::fromJson (layout::toJson (song), viaJson).isEmpty() && layout::toLines (viaJson) == lines ? 1 : 0;
        }

        check (wordsOk == numBuiltInSongs() && numBuiltInSongs() > 0,
               "looper layout: every built-in song written as song-file lines reads back the same (" + juce::String (wordsOk) + " of " + juce::String (numBuiltInSongs())
               + (firstBad.isNotEmpty() ? ", first wrong: " + firstBad : juce::String()) + ")");
        check (numbersOk == numBuiltInSongs(),
               "looper layout: every built-in song sent to the remote screen as numbers comes back the same (" + juce::String (numbersOk) + " of " + juce::String (numBuiltInSongs()) + ")");
        check (saidInWords * 10 >= total * 9,
               "looper layout: the words cover the switch functions Tom's songs use (" + juce::String (saidInWords) + " of " + juce::String (total) + " switches, the rest kept as RC-600 numbers)");

        // The words themselves are saved on Tom's disk: these exact lines must always mean this.
        const juce::StringArray lines { "looper beats = 3",
                                        "looper order = record overdub play",
                                        "looper new track = starts at once",
                                        "looper track 1 = acoustic + stomp / free / in place / stops at once / level 100",
                                        "looper track 2 = bass / 4 bars / from its first bar / stops at the end of its loop / level 96",
                                        "looper track 3 = vocal / 2 bars / from its first note / fades out / level 120",
                                        "looper switch 1.1 = track 1 / record play, hold undo",
                                        "looper switch 1.2 = track 2 / play stop",
                                        "looper switch 1.3 = current track / undo redo",
                                        "looper switch 1.9 = all start stop",
                                        "looper switch 2.7 = bank",
                                        "looper switch 2.8 = rc 201",
                                        "looper link = switch 1.3 / track 1 / play stop",
                                        "looper link = switch CTL3 / all start stop",
                                        "looper link = track 1 plays / track 3 / record play",
                                        "looper switch 3.1 = track 1 / stop",
                                        "looper track 2 = bass / as long as a piece of string",
                                        "looper switch 1.4 = track 9 / stop" };
        SongSetup s;
        juce::StringArray problems;
        const bool used = layout::fromLines (lines, s, problems);
        const auto& t = s.track;
        check (used && s.beatsPerBar == 3 && ! s.recThenPlay && ! s.quantise
                 && t[0].rcInputs == (rcInst1L | rcInst1R) && t[0].bars == 0 && t[0].returnMode == ReturnMode::inPlace && t[0].stopMode == StopMode::immediate && t[0].level == 100
                 && t[1].rcInputs == rcInst2L && t[1].bars == 4 && t[1].returnMode == ReturnMode::fromBarLine && t[1].stopMode == StopMode::loopEnd && t[1].level == 96
                 && t[2].rcInputs == rcMic1 && t[2].bars == 2 && t[2].returnMode == ReturnMode::atOnce && t[2].stopMode == StopMode::fade && t[2].level == 120,
               "looper layout: the saved words for beats, order, sources, length, how a track comes back and stops, and level mean what they always did");
        check (s.bank[0][0] == 2 && s.bank[0][1] == 218 && s.bank[0][2] == 157 + 14 && s.bank[0][8] == 186 && s.bank[1][6] == 193 && s.bank[1][7] == 201,
               "looper layout: the saved words for switches give the RC-600 function numbers the looper already knows (and 'rc 201' keeps a number the words cannot say)");
        check (s.assign[0].rcSource == 15 && s.assign[0].rcTarget == 1 && s.assign[0].source == LoopAssign::Source::pedal && s.assign[0].action == LoopAction::playStop
                 && s.assign[1].rcSource == 42 && s.assign[1].action == LoopAction::allStartStop
                 && s.assign[2].source == LoopAssign::Source::trackPlayStop && s.assign[2].sourceTrack == 0 && s.assign[2].targetTrack == 2 && s.assign[2].action == LoopAction::recPlay
                 && s.assign[3].source == LoopAssign::Source::off,
               "looper layout: the saved words for links give a switch link, a CTL link and a track link");
        check (problems.size() == 3 && t[1].bars == 4 && s.bank[0][3] == 0,
               "looper layout: lines it cannot use are reported and change nothing (" + juce::String (problems.size()) + " reported: a bank 3, a nonsense length, a track 9)");

        int code = -1;
        check (layout::functionFromWords ("Track 2 / Record Play,  hold undo", code) && code == 28 && ! layout::functionFromWords ("track 2 / moonwalk", code)
                 && layout::functionWords (0) == "nothing" && layout::sourceWords (rcMic1 | rcInst2R) == "vocal + electric",
               "looper layout: capital letters and spacing do not matter, and words it does not know are refused");
    }

    // ---- what the page can see and do, against the pretend engine and folders of its own ----
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test remote");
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
        int told = 0;
        api.onRigChanged = [&told] { ++told; };

        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
        const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };

        const auto state = api.state();
        const auto live = api.live();
        const auto has = [] (const juce::var& v, std::initializer_list<const char*> keys)
        {
            for (const auto* k : keys)
                if (! v.hasProperty (k))
                    return false;
            return true;
        };

        check (has (state, { "build", "rig", "songs", "current", "layout", "functions", "sources", "switches", "effects", "mixer", "types", "maxLanes", "maxLinks" })
                 && state["songs"].size() == book.numEntries() && state["layout"]["tracks"].size() == numLoopTracks && state["layout"]["banks"][1].size() == 9
                 && state["mixer"]["channels"].size() == numMixChannels && state["effects"]["chains"].size() > 0 && state["functions"].size() == (int) layout::functionChoices().size(),
               "remote: the state the page is given has the songs, the looper layout, the effects chains and the mixer");
        {
            // The Build page's inputs (Tom, 14 Dec 2026): every other mixer input, named as its channel strip is now, kept by its socket.
            const auto findBit = [&api] (int bit)
            {
                const auto st = api.state();
                if (const auto* list = st["sources"].getArray())
                    for (const auto& src : *list)
                        if ((int) src["bit"] == bit)
                            return src;
                return juce::var();
            };
            const auto duo = findBit (rcSocketBit (0));
            const bool named = duo.isObject() && duo["label"].toString() == "Duo vocal" && (int) duo["channel"] == 6 && (bool) duo["off"]
                               && (int) duo["socket"] == 1 && ! findBit (rcSocketBit (5)).isObject();     // socket 6 is Tom's own vocal, listed once
            auto ch = engine.mixer().setup().channel[5];
            ch.name = "Bianca vocal";                   // as the page's mix.name does (not sent here: the commands below are counted)
            engine.mixer().setChannel (5, ch);
            const auto after = findBit (rcSocketBit (0));
            check (named && after["label"].toString() == "Bianca vocal" && (int) after["bit"] == rcSocketBit (0),
                   "remote: the Build page lists the duo partner's inputs by their channel names, and a renamed channel keeps its place in a layout");
            ch.name = "Duo vocal";
            engine.mixer().setChannel (5, ch);
        }

        check (has (live, { "looper", "load", "late", "open" }) && live["looper"]["tracks"].size() == numLoopTracks && ! live.hasProperty ("mix"),
               "remote: the live part has the six tracks, and no mixer meters while the mixer is off");

        {
            // The Tap switch's tempo reaches the screens (live "tap"), with no audio device open: this engine has none.
            const bool none = (double) api.live()["tap"] == 0.0;
            engine.effects().tap (50000.0);
            engine.effects().tap (50500.0);
            check (none && std::abs ((double) api.live()["tap"] - 120.0) < 0.05,
                   "remote: two taps half a second apart reach the screens as 120 BPM tapped (live, tap), with no audio device running");
        }

        {
            // The board's screen lights the switch a foot is on and shows which one was stepped on last (live "feet").
            const auto feet = [&api] { return api.live()["feet"]; };
            const int pressesBefore = (int) feet()["p"][2];
            const bool noneDown = feet()["d"].size() == 0 && feet()["p"].size() == numPedalSwitches;
            api.pedal (2, true);
            const auto held = feet();
            const bool shownDown = held["d"].size() == 1 && (int) held["d"][0] == 2 && (int) held["p"][2] == pressesBefore + 1;
            api.pedal (2, false);
            const auto after = feet();
            check (noneDown && shownDown && after["d"].size() == 0 && (int) after["p"][2] == pressesBefore + 1,
                   "remote: the live part says which foot switch is down and counts each press, so the board's screen can light it");
        }

        const int wicked = book.entryNamed ("Wicked Game");
        auto r = cmd ("{\"op\":\"song.load\",\"index\":" + juce::String (wicked) + "}");
        check (fine (r) && book.currentIndex() == wicked && told == 1 && api.commandsDone() == 1 && ! fine (cmd ("{\"op\":\"song.load\",\"index\":999}")),
               "remote: the page loads a song by its place in the list, and a place that is not there is refused");

        {
            // The Switches pages (Tom, 1 Dec 2026): a foot there only picks a switch to edit. The screen still sees
            // the press, but nothing reaches the looper or the effects, so editing a song never starts a loop.
            int reached = 0;
            pedal.onEvent = [&reached] (const PedalEvent&) { ++reached; };
            const auto presses = [&api] { return (int) api.live()["feet"]["p"][4]; };
            const int before = presses();

            const bool on = fine (cmd ("{\"op\":\"feet.pick\",\"on\":true}")) && (bool) api.live()["feet"]["pick"];
            api.pedal (4, true);
            api.pedal (4, false);
            const bool pickedOnly = reached == 0 && presses() == before + 1;

            const bool off = fine (cmd ("{\"op\":\"feet.pick\",\"on\":false}")) && ! (bool) api.live()["feet"]["pick"];
            api.pedal (4, true);
            api.pedal (4, false);
            const bool playsAgain = reached == 2 && presses() == before + 2;
            pedal.onEvent = nullptr;

            check (on && pickedOnly && off && playsAgain,
                   "remote: with a Switches page open a foot only picks the switch (the looper and effects get nothing), and after it they play again");

            // The rules on their own, with the time passed in: the page must keep asking, and a press keeps its release.
            SwitchPicking p;
            PedalEvent down, up, hold;
            down.sw = up.sw = hold.sw = 3;
            up.kind = PedalEvent::Kind::up;
            hold.kind = PedalEvent::Kind::hold;
            p.set (true, 10.0);
            const bool taken = ! p.admit (down, 10.5) && ! p.admit (hold, 12.5) && ! p.admit (up, 20.0);     // released long after picking ran out
            const bool lapsed = ! p.active (10.0 + SwitchPicking::leaseSeconds) && p.admit (down, 14.0);
            p.set (true, 14.5);
            const bool keptRelease = p.admit (up, 14.6);         // that press went to the looper, so its release does too
            p.set (false, 15.0);
            check (taken && lapsed && keptRelease && ! p.active (15.0) && p.pickedCount() == 1,
                   "remote: switch picking lapses by itself when the screen stops asking, and a press keeps its release where it went");
        }

        // Build: take the loaded layout, change it, try it, save it, find it in the file, read it back.
        r = cmd ("{\"op\":\"layout.of\",\"index\":" + juce::String (wicked) + "}");
        auto wanted = r["layout"].clone();
        const auto before = layout::toLines (book.song());
        wanted["tracks"][1].getDynamicObject()->setProperty ("bars", 4);
        wanted["tracks"][1].getDynamicObject()->setProperty ("inputs", rcInst2L);
        wanted["banks"][0].getArray()->set (4, 189);
        wanted.getDynamicObject()->setProperty ("beats", 3);

        auto ask = new juce::DynamicObject();
        ask->setProperty ("op", "layout.try");
        ask->setProperty ("layout", wanted);
        juce::var askVar (ask);
        r = api.command (askVar);
        check (fine (r) && book.layoutIsTried() && book.song().track[1].bars == 4 && book.song().bank[0][4] == 189 && book.song().beatsPerBar == 3
                 && book.currentEntry().sounds.layoutLines.isEmpty() && songDir.getNumberOfChildFiles (juce::File::findFiles) == 0,
               "remote: trying a layout from the builder puts it on the looper and saves nothing");

        r = cmd ("{\"op\":\"layout.forget\"}");
        check (fine (r) && ! book.layoutIsTried() && layout::toLines (book.song()) == before,
               "remote: stopping a try puts the song's saved layout back");

        ask->setProperty ("op", "layout.save");
        r = api.command (askVar);
        const auto file = songDir.getChildFile ("Wicked Game.txt");
        const auto text = file.loadFileAsString();
        check (fine (r) && text.contains ("looper track 2 = bass / 4 bars") && text.contains ("looper switch 1.5 = clear all") && text.contains ("looper beats = 3")
                 && ! book.currentEntry().sounds.layoutLines.isEmpty() && book.currentEntry().sounds.notUnderstood.isEmpty(),
               "remote: saving a layout writes it into the song's file as 'looper' lines");

        // The looper's safety check (18 Dec 2026): a layout that adds a way to get stuck is refused with the pop-up's words.
        {
            auto stuck = wanted.clone();
            for (int b = 0; b < numLoopBanks; ++b)
                for (int sw = 0; sw < 9; ++sw)
                    stuck["banks"][b].getArray()->set (sw, 0);
            stuck["banks"][0].getArray()->set (0, 1);           // T1 REC/PLAY1 and nothing that stops it
            stuck.getDynamicObject()->setProperty ("links", juce::Array<juce::var>());
            auto* q = new juce::DynamicObject();
            q->setProperty ("op", "layout.check");
            q->setProperty ("layout", stuck);
            juce::var qv (q);
            const auto looked = api.command (qv);
            q->setProperty ("op", "layout.try");
            const auto refused = api.command (qv);
            check (fine (looked) && looked["fresh"].size() >= 1 && refused["error"].toString().startsWith ("Not allowed:") && ! book.layoutIsTried()
                     && api.state().hasProperty ("looperDangers"),
                   "remote: a layout that could leave a loop with no way to stop it is refused with a 'Not allowed' pop-up, and nothing is tried ("
                     + refused["error"].toString() + ")");
        }

        {
            AudioEngine engine2;
            engine2.openSimulated (96000.0, 64, 16, 16);
            SongBook again (engine2, songDir, presetDir);
            const int i = again.entryNamed ("Wicked Game");
            again.load (i, "the self-test");
            check (i >= 0 && again.song().track[1].bars == 4 && again.song().bank[0][4] == 189 && again.song().beatsPerBar == 3
                     && again.entryForProgram (11) == i && again.lastProblems().isEmpty(),
                   "remote: a fresh start reads the saved layout back from the song's file, and the song keeps its program number");
        }

        ask->setProperty ("op", "layout.saveAs");
        ask->setProperty ("name", "Remote test song");
        ask->setProperty ("program", 77);
        r = api.command (askVar);
        check (fine (r) && book.entryNamed ("Remote test song") == book.currentIndex() && book.entryForProgram (77) == book.currentIndex()
                 && book.song().bank[0][4] == 189 && songDir.getChildFile ("Remote test song.txt").existsAsFile(),
               "remote: saving a layout as a new song adds the song with its program number and loads it");

        const int back = book.entryNamed ("Wicked Game");
        cmd ("{\"op\":\"song.load\",\"index\":" + juce::String (back) + "}");
        r = cmd ("{\"op\":\"layout.forget\"}");
        check (fine (r) && layout::toLines (book.song()) == before && ! file.loadFileAsString().contains ("looper "),
               "remote: taking a song's own layout out of its file puts the built-in one back");

        // The mixer and the effects, by the same numbers the page sends.
        auto& mixer = engine.mixer();
        const bool wasOff = ! mixer.isOn();
        r = cmd ("{\"op\":\"mix.ch\",\"c\":1,\"key\":\"fader\",\"value\":-6.5}");
        const bool faderSet = fine (r) && std::abs (mixer.setup().channel[1].faderDb + 6.5f) < 0.01f;
        cmd ("{\"op\":\"mix.ch\",\"c\":1,\"key\":\"fader\",\"value\":99}");
        const bool capped = std::abs (mixer.setup().channel[1].faderDb - 10.0f) < 0.01f;
        cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fx1\",\"value\":-12}");
        cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"level\",\"value\":-3}");
        cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"ret\",\"value\":-9}");
        check (wasOff && ! mixer.isOn() && faderSet && capped && std::abs (mixer.setup().channel[0].fxDb[1] + 12.0f) < 0.01f
                 && std::abs (mixer.setup().output[0].levelDb + 3.0f) < 0.01f && std::abs (mixer.setup().fx[2].returnDb + 9.0f) < 0.01f
                 && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":40,\"key\":\"fader\",\"value\":0}")) && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"volume\",\"value\":0}")),
               "remote: faders, sends, effect returns and the output level are set from the page, kept inside their limits, and moving them does not switch the mixer on");

        // Which reverb or delay a mixer effect is (18 Dec 2026, mix.fx key type): a reverb and a delay can be picked from the
        // page, anything that is not one of the slots' is refused (a pedal, and since 28 Dec 2026 the simple room and hall), and
        // picking the one it already is changes nothing.
        {
            const auto before = mixer.setup().fx[3];
            const bool hall = fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"classicverb\"}"))
                                && mixer.effectNow (3).slots.size() == 1 && mixer.effectNow (3).slots[0].type == "classicverb";
            const bool same = fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"classicverb\"}")) && mixer.effectNow (3).slots[0].type == "classicverb";
            const bool refused = ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"klon\"}"))
                                   && ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"room\"}"))
                                   && ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"hall\"}")) && mixer.effectNow (3).slots[0].type == "classicverb";
            const bool delay = fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"studiodelay\"}")) && mixer.effectNow (3).slots[0].type == "studiodelay";
            mixer.setFx (3, before);
            check (hall && same && refused && delay, "remote: a mixer effect's type is picked from the page (the classic reverb, the studio delay); a pedal such as the Klon, and the simple room and hall, are refused");
        }

        // A mixer effect's own meter for its face (28 Dec 2026, live "mix.fxm", the steel plate's VU needle): one reading per
        // slot, a number for an effect with a meter and empty for one without, and no list at all while no slot holds one.
        {
            const auto before = mixer.setup().fx;
            const bool wasOn = mixer.isOn();
            mixer.setOn (true);         // the live part has the mixer's figures only while the mixer is on
            const auto number = [] (const juce::var& v) { return v.isDouble() || v.isInt(); };
            for (int f = 0; f < numMixFx; ++f)
                cmd ("{\"op\":\"mix.fx\",\"f\":" + juce::String (f) + ",\"key\":\"type\",\"value\":\"classicverb\"}");
            const bool none = api.live()["mix"]["fxm"].isVoid();
            const bool picked = fine (cmd ("{\"op\":\"mix.fx\",\"f\":1,\"key\":\"type\",\"value\":\"steelplate\"}"));
            const auto fxm = api.live()["mix"]["fxm"];
            const bool shaped = fxm.size() == numMixFx && number (fxm[1]) && (double) fxm[1] <= 6.0 && fxm[0].isVoid() && fxm[2].isVoid();
            for (int f = 0; f < numMixFx; ++f)
                mixer.setFx (f, before[(size_t) f]);
            mixer.setOn (wasOn);
            check (none && picked && shaped, "remote: the live part carries a mixer effect's own meter for its face (the steel plate reads, the classic reverb has none), and no list while no slot holds an effect with one");
        }

        // The dynamic bands' moving line (second round, 18 Dec 2026): the live data lists an EQ only while one of its bells has a
        // Range, with a figure for each of the six bells; an EQ with none, or one switched off, is not listed, so nothing more is sent.
        {
            const bool wasOn = mixer.isOn();
            const auto before = mixer.setup().channel[2];
            mixer.setOn (true);
            const auto listed = [&api]
            {
                const auto dyn = api.live()["mix"]["dyn"];
                for (int k = 0; k < dyn.size(); ++k)
                    if (dyn[k]["w"].toString() == "ch" && (int) dyn[k]["i"] == 2)
                        return dyn[k]["db"].size();
                return -1;
            };
            const juce::String slot (stripEq);
            const bool none = listed() < 0;
            const bool on = fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":2,\"slot\":" + slot + ",\"id\":\"on\",\"value\":true}"))
                             && fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":2,\"slot\":" + slot + ",\"id\":\"b3rng\",\"value\":-6}"));
            const int with = listed();
            const bool off = fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":2,\"slot\":" + slot + ",\"id\":\"b3rng\",\"value\":0}")) && listed() < 0;
            mixer.setChannel (2, before);
            mixer.setOn (wasOn);
            check (none && on && with == 6 && off, "remote: the live data lists an EQ's six dynamic bells only while one has a Range (for the curve's moving line), and nothing for an EQ without");
        }

        // Mute inputs (5 Dec 2026): for a set break, from the page. It needs the mixer on, and touches no channel's own mute.
        {
            const bool wasOn = mixer.isOn();
            mixer.setOn (false);
            const bool refusedOff = ! fine (cmd ("{\"op\":\"mix.muteIn\",\"on\":true}")) && ! mixer.inputsMuted() && ! (bool) api.state()["mixer"]["inMute"];
            mixer.setOn (true);
            const bool muted = fine (cmd ("{\"op\":\"mix.muteIn\",\"on\":true}")) && mixer.inputsMuted() && (bool) api.state()["mixer"]["inMute"] && (bool) api.live()["inMute"]
                                 && ! mixer.setup().channel[0].mute;
            const bool live = fine (cmd ("{\"op\":\"mix.muteIn\",\"on\":false}")) && ! mixer.inputsMuted() && ! (bool) api.live()["inMute"];
            mixer.setOn (wasOn);
            check (refusedOff && muted && live, "remote: Mute inputs is switched on and off from the page, every screen is told while it is on, and with the mixer off it says why not");
        }

        // Hear left on (28 Dec 2026, found by the review): the main speakers playing the recording mix was said only on the Record
        // screen's own page. Every screen is told now (live "hear", the REC MIX ON MAIN chip), and a tap on the chip is the same order off.
        {
            const bool wasOn = mixer.isOn();
            mixer.setOn (true);
            const bool quiet = ! (bool) api.live()["hear"];
            const bool on = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"hear\",\"value\":true}")) && mixer.recordingHeard() && (bool) api.live()["hear"];
            mixer.setOn (false);
            const bool notOff = ! (bool) api.live()["hear"];        // the mixer off plays no recording mix: no chip
            mixer.setOn (true);
            const bool off = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"hear\",\"value\":false}")) && ! mixer.recordingHeard() && ! (bool) api.live()["hear"];
            mixer.setOn (wasOn);
            check (quiet && on && notOff && off, "remote: while Hear has the recording mix on the main speakers every screen is told (the REC MIX ON MAIN chip), and the same order switches it off");
        }

        // The master chain and its loudness meter (28 Dec 2026): the page is told the order the blocks work in (every block once),
        // each block's meter and the three loudness figures, and rec.set lufs starts the meter afresh.
        {
            const auto st = api.state();
            const auto* order = st["mixer"]["rec"]["order"].getArray();
            bool everyOnce = order != nullptr && order->size() == numRecBlocks;
            for (int k = 0; everyOnce && k < numRecBlocks; ++k)
                everyOnce = order->contains (k);
            const auto lv = api.live()["rec"];
            const bool told = lv["gr"].size() == numRecBlocks && lv["lufs"].size() == 3;
            const bool reset = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"lufs\"}")) && mixer.recordLoudness().integrated < -99.0f;
            check (everyOnce && told && reset, "remote: the recording mix's master chain is drawn in its working order, with each block's meter and the loudness in LUFS; rec.set lufs starts the meter afresh");
            // rec.set watch: a screen on the Rec mix page keeps the recording mix worked on, so its meters move; it saves nothing.
            const auto before = mixer.setup().rec.chain.toText();
            const bool watched = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"watch\"}")) && mixer.recordMixWatched() && lv["vu"].size() == 2
                                 && mixer.setup().rec.chain.toText() == before;
            check (watched, "remote: rec.set watch keeps the recording mix worked on while its page is open (its VU is sent as live rec.vu), and changes nothing saved");

            // rec.set order: Tom's own order (every block once), refused otherwise, "standard" puts it back; the state says which.
            std::vector<int> back (recRunOrder.rbegin(), recRunOrder.rend());
            juce::String list;
            for (const int k : back) list << (list.isEmpty() ? "" : ",") << k;
            const bool mine = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"order\",\"value\":[" + list + "]}"))
                              && recordRunOrder (mixer.setup().rec) == back && ! (bool) api.state()["mixer"]["rec"]["orderStd"]
                              && (int) api.state()["mixer"]["rec"]["order"][0] == back[0];
            const bool refused = ! fine (cmd ("{\"op\":\"rec.set\",\"key\":\"order\",\"value\":[0,1,2]}")) && recordRunOrder (mixer.setup().rec) == back;
            const bool standard = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"order\",\"value\":\"standard\"}")) && mixer.setup().rec.order.empty()
                                  && (bool) api.state()["mixer"]["rec"]["orderStd"];
            check (mine && refused && standard, "remote: rec.set order sets the master chain's own order, refuses one that misses a block, and \"standard\" puts it back");
        }

        // The 48 V question (12 Dec 2026): with no interface the rig can set, nothing waits, nothing is asked, and the answer is refused.
        {
            const auto r = cmd ("{\"op\":\"mix.phantomGo\",\"value\":true}");
            check (! fine (r) && api.live()["ask48"].isVoid() && api.state()["mixer"]["preamp"]["ask48"].isVoid(),
                   "remote: with no interface the rig can set there is no 48V question, and answering one is refused");
        }

        // The FOH fader (10 Dec 2026): its level and mute from the page.
        {
            const bool wasOn = mixer.isOn();
            const float wasDb = mixer.fohDb();
            mixer.setOn (false);
            const bool refusedOff = ! fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"mute\",\"value\":true}")) && ! mixer.fohMuted();
            mixer.setOn (true);
            const bool level = fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"level\",\"value\":-4}")) && mixer.fohDb() == -4.0f && (double) api.state()["mixer"]["foh"]["level"] == -4.0;
            const bool muted = fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"mute\",\"value\":true}")) && mixer.fohMuted() && (bool) api.state()["mixer"]["foh"]["mute"] && (bool) api.live()["fohMute"]
                                 && ! mixer.setup().output[0].mute;
            const bool live = fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"mute\",\"value\":false}")) && ! mixer.fohMuted() && ! (bool) api.live()["fohMute"];
            const bool unknown = ! fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"nonsense\",\"value\":1}"));
            mixer.setFoh (wasDb);
            mixer.setOn (wasOn);
            check (refusedOff && level && muted && live && unknown,
                   "remote: the FOH fader and its mute are set from the page, every screen is told while FOH is muted, the main output's own mute is not touched, and with the mixer off the mute says why not");
        }

        // The feedback guard (8 Dec 2026): every screen is told while the mixer has silenced itself, and any screen can reset it.
        {
            const bool nothingYet = ! (bool) api.live()["howl"] && ! fine (cmd ("{\"op\":\"mix.guardReset\"}"));
            mixer.tripGuardForChecks();
            const bool told = (bool) api.live()["howl"] && mixer.guardTripped();
            const bool reset = fine (cmd ("{\"op\":\"mix.guardReset\"}")) && ! mixer.guardTripped() && ! (bool) api.live()["howl"];
            check (nothingYet && told && reset, "remote: when the mixer has silenced itself every screen is told, a Reset from the page brings it back, and with nothing to reset it says so");
        }

        // Tom's own fader banks (5 Dec 2026): made, changed and removed from the page; a bank moves no fader.
        {
            const auto before = mixer.setup().channel[0].faderDb;
            const auto st0 = api.state()["mixer"];
            const bool told = st0["banks"].isArray() && st0["banks"].size() == 0 && (int) st0["maxBanks"] == faderbanks::maxBanks && (int) st0["maxBankFaders"] == faderbanks::maxFaders;
            const auto made = cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"Solo\",\"items\":[\"ch1\",\"ch0\",\"out1\",\"out0\",\"bt\"]}");
            const auto second = cmd ("{\"op\":\"mix.bank\",\"i\":1,\"name\":\"Duo\",\"items\":[\"ch5\",\"fx0\"]}");
            const auto b = api.state()["mixer"]["banks"];
            const bool shown = fine (made) && fine (second) && b.size() == 2 && b[0]["name"].toString() == "Solo" && b[0]["items"].size() == 5
                                 && b[0]["items"][0].toString() == "ch1" && b[0]["items"][4].toString() == "bt" && b[1]["items"][1].toString() == "fx0" && mixer.actChanged();
            const auto changed = cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"Solo gig\",\"items\":[\"out0\",\"ch0\"]}");
            const bool edited = fine (changed) && api.state()["mixer"]["banks"][0]["name"].toString() == "Solo gig" && api.state()["mixer"]["banks"][0]["items"].size() == 2
                                  && api.state()["mixer"]["banks"][0]["items"][0].toString() == "out0" && api.state()["mixer"]["banks"].size() == 2;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":5,\"name\":\"x\",\"items\":[\"ch0\"]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\" \",\"items\":[\"ch0\"]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"x\",\"items\":[]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"x\",\"items\":[\"ch0\",\"ch0\"]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"x\",\"items\":[\"ch99\"]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"name\":\"x\",\"items\":[\"ch0\",\"ch1\",\"ch2\",\"ch3\",\"ch4\",\"ch5\",\"ch6\",\"ch7\",\"ch8\"]}"))
                                   && ! fine (cmd ("{\"op\":\"mix.bank\",\"i\":7,\"remove\":true}"))
                                   && api.state()["mixer"]["banks"][0]["name"].toString() == "Solo gig";
            const bool removed = fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"remove\":true}")) && api.state()["mixer"]["banks"].size() == 1
                                   && api.state()["mixer"]["banks"][0]["name"].toString() == "Duo" && fine (cmd ("{\"op\":\"mix.bank\",\"i\":0,\"remove\":true}"))
                                   && api.state()["mixer"]["banks"].size() == 0;
            check (told && shown && edited && refused && removed && mixer.setup().channel[0].faderDb == before,
                   "remote: fader banks are made, changed and removed from the page, a wrong one is refused, and no fader moves (" + made["error"].toString() + changed["error"].toString() + ")");
        }

        // A channel's socket (4 Dec 2026): chosen from the page, so a spare channel (10 to 12) can be set up on the board's screen.
        {
            const auto before = mixer.setup().channel[9];
            const bool spare = (bool) api.state()["mixer"]["channels"][9]["spare"] && ! (bool) api.state()["mixer"]["channels"][6]["spare"]
                                 && (int) api.state()["mixer"]["channels"][9]["socket"] == 0 && ! (bool) api.state()["mixer"]["channels"][9]["on"];
            const bool set = fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"socket\",\"value\":3}")) && mixer.setup().channel[9].socket == 2
                               && (int) api.state()["mixer"]["channels"][9]["socket"] == 3;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"socket\",\"value\":17}")) && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"socket\",\"value\":-1}"))
                                 && mixer.setup().channel[9].socket == 2;
            const bool none = fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"socket\",\"value\":0}")) && mixer.setup().channel[9].socket == -1;
            mixer.setChannel (9, before);
            check (spare && set && refused && none,
                   "remote: channels 10 to 12 are marked spare, and a channel's socket is chosen from the page (mix.ch, socket), 0 for none, a socket that does not exist refused");
        }

        // Pre or Post on each send, and the channel's Pre tap (7 Dec 2026): mix.ch monTap0 / monTap1 / fillTapN / preTap.
        {
            const auto whole = mixer.setup();
            const bool starts = (int) api.state()["mixer"]["channels"][0]["monTap"][0] == 0 && (int) api.state()["mixer"]["channels"][0]["preTap"] == 2
                                  && (int) api.state()["mixer"]["channels"][0]["fillTap"][0] == 0;
            const bool set = fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"monTap0\",\"value\":1}")) && mixer.setup().channel[0].monTap[0] == sendPre
                               && mixer.setup().channel[0].monTap[1] == sendAsOutput && (int) api.state()["mixer"]["channels"][0]["monTap"][0] == 1
                               && (int) api.state()["mixer"]["channels"][0]["monTap"][1] == 0 && (int) api.state()["mixer"]["channels"][1]["monTap"][0] == 0
                               && fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"preTap\",\"value\":0}")) && mixer.setup().channel[0].preTap == TapPoint::beforeProcessing
                               && (int) api.state()["mixer"]["channels"][0]["preTap"] == 0
                               && fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fillTap2\",\"value\":1}")) && mixer.setup().channel[0].fillTap[2] == sendPre
                               && (int) api.state()["mixer"]["channels"][0]["fillTap"][2] == 1
                               && fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"monTap0\",\"value\":0}")) && mixer.setup().channel[0].monTap[0] == sendPost;
            // A monitor saved as Pre before this: its sends read Pre on the page until one is given a choice of its own.
            cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"preFader\",\"value\":true}");
            const bool follows = (int) api.state()["mixer"]["channels"][1]["monTap"][0] == 1 && (int) api.state()["mixer"]["channels"][0]["monTap"][0] == 0;
            mixer.setAll (whole);
            check (starts && set && follows, "remote: each send's Pre or Post, a fill send's, and the channel's Pre tap are set from the page (mix.ch monTap0, fillTap2, preTap) and shown in the state; a send with no choice of its own shows its monitor's");
        }

        // Stereo (7 Dec 2026): any channel as one stereo channel, set from the page; a spare channel not in use carries its right side.
        {
            const auto whole = mixer.setup();
            cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"socket\",\"value\":3}");
            const auto rightName = mixer.setup().channel[10].name;
            const bool made = fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"link\",\"value\":true}")) && mixer.setup().channel[9].link && mixer.setup().channel[9].pan == -1.0f
                                && mixer.setup().channel[10].pan == 1.0f && mixer.setup().channel[10].socket == 3 && mixer.setup().channel[10].name == rightName
                                && (bool) api.state()["mixer"]["channels"][9]["link"] && (bool) api.state()["mixer"]["channels"][10]["linked"]
                                && (int) api.state()["mixer"]["channels"][9]["right"] == 11;

            // Tom's own case: channel 7 (Duo instrument) sits before an in-ear channel. It goes stereo all the same, on the last spare
            // channel, and neither the in-ear channel after it nor the channel before it is touched.
            const auto inEar = mixer.setup().channel[7];
            const auto before6 = mixer.setup().channel[5];
            cmd ("{\"op\":\"mix.ch\",\"c\":6,\"key\":\"socket\",\"value\":2}");
            const bool anywhere = fine (cmd ("{\"op\":\"mix.ch\",\"c\":6,\"key\":\"link\",\"value\":true}")) && mixer.setup().channel[6].link && mixer.setup().channel[6].linkTo == 11
                                    && mixer.setup().channel[11].on == mixer.setup().channel[6].on && mixer.setup().channel[11].pan == 1.0f && mixer.setup().channel[11].socket == 2
                                    && mixer.setup().channel[7].iem == inEar.iem && mixer.setup().channel[7].pan == inEar.pan && mixer.setup().channel[7].faderDb == inEar.faderDb
                                    && mixer.setup().channel[5].pan == before6.pan && mixer.setup().channel[5].on == before6.on
                                    && (int) api.state()["mixer"]["channels"][6]["right"] == 12 && (bool) api.state()["mixer"]["channels"][11]["linked"]
                                    && fine (cmd ("{\"op\":\"mix.ch\",\"c\":11,\"key\":\"socket\",\"value\":5}")) && mixer.setup().channel[11].socket == 4 && mixer.setup().channel[6].socket == 1;

            // No spare left (10 and 11 carry a right side, 9 is a stereo channel): the next one is refused, in words. So are an in-ear channel and a right side.
            const bool refused = ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"link\",\"value\":true}")) && ! mixer.setup().channel[0].link
                                   && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":10,\"key\":\"link\",\"value\":true}")) && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"link\",\"value\":true}"))
                                   && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":11,\"key\":\"link\",\"value\":true}"));
            const bool undone = fine (cmd ("{\"op\":\"mix.ch\",\"c\":9,\"key\":\"link\",\"value\":false}")) && ! mixer.setup().channel[9].link
                                  && mixer.setup().channel[9].pan == 0.0f && mixer.setup().channel[10].pan == 0.0f && ! mixer.setup().channel[10].on
                                  && fine (cmd ("{\"op\":\"mix.ch\",\"c\":6,\"key\":\"link\",\"value\":false}")) && ! mixer.setup().channel[6].link && mixer.setup().channel[6].linkTo == -1
                                  && mixer.setup().channel[6].pan == 0.0f && ! mixer.setup().channel[11].on && mixer.setup().channel[11].socket == -1
                                  && (int) api.state()["mixer"]["channels"][6]["right"] == 0 && ! (bool) api.state()["mixer"]["channels"][11]["linked"];
            mixer.setAll (whole);
            check (made, "remote: a channel is made stereo from the page (mix.ch, link): its right side takes the next socket and pans right, and the state names the channel that carries it");
            check (anywhere, "remote: a channel that sits before an in-ear channel goes stereo too: a spare channel carries its right side, R from is set on it, and the channels beside it are not touched");
            check (refused && undone,
                   "remote: with no spare channel left a stereo channel is refused, as are an in-ear channel and a right side; mono again puts the pans back to the middle and frees the spare channel");
        }

        // The compressor's key (4 Dec 2026): another channel's number, 0 for none, never its own.
        {
            const bool none = (int) api.state()["mixer"]["channels"][4]["compKey"] == 0;
            const bool set = fine (cmd ("{\"op\":\"mix.ch\",\"c\":4,\"key\":\"compKey\",\"value\":3}")) && mixer.setup().channel[4].compKey == 2
                               && (int) api.state()["mixer"]["channels"][4]["compKey"] == 3;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":4,\"key\":\"compKey\",\"value\":5}")) && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":4,\"key\":\"compKey\",\"value\":99}"))
                                 && mixer.setup().channel[4].compKey == 2;
            const bool cleared = fine (cmd ("{\"op\":\"mix.ch\",\"c\":4,\"key\":\"compKey\",\"value\":0}")) && mixer.setup().channel[4].compKey == -1;
            check (none && set && refused && cleared,
                   "remote: a channel compressor's key is chosen from the page (mix.ch, compKey) and taken away again, and its own channel or a channel that does not exist is refused");
        }

        // Three kinds of channel EQ (Tom, 28 Dec 2026): the page picks curve, console or program for the EQ's place (mix.ch, eq);
        // the state shows seven blocks with the chosen one at the EQ's place, and that place's settings go to the chosen EQ.
        {
            const auto before = mixer.setup();
            const auto shown = [&] { return api.state()["mixer"]["channels"][5]; };
            const auto typeAt = [&] { return shown()["strip"][stripEq]["type"].toString(); };
            const juce::String place (stripEq);
            const bool starts = shown()["eq"].toString() == "curve" && typeAt() == "mixeq" && shown()["strip"].size() == numStripBlocks;
            fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":5,\"slot\":" + place + ",\"id\":\"lowcut\",\"value\":90}"));
            const bool console = fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"eq\",\"value\":\"console\"}")) && mixer.setup().channel[5].eqKind == eqConsole
                                   && shown()["eq"].toString() == "console" && typeAt() == "consoleeq" && shown()["strip"].size() == numStripBlocks;
            // the curve EQ's HPF came across at the first swap: 90 Hz is nearest the console's 80
            const bool carried = (int) std::lround (mixer.setup().channel[5].strip.slots[(size_t) stripEqConsole].param ("hpf", 0.0f)) == 2;
            const bool setThere = fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":5,\"slot\":" + place + ",\"id\":\"mid\",\"value\":6}"))
                                    && std::abs (mixer.setup().channel[5].strip.slots[(size_t) stripEqConsole].param ("mid", 0.0f) - 6.0f) < 0.01f
                                    && std::abs ((double) shown()["strip"][stripEq]["v"]["mid"] - 6.0) < 0.01;
            const bool onIsPlace = fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":5,\"slot\":" + place + ",\"id\":\"on\",\"value\":true}"))
                                     && mixer.setup().channel[5].strip.slots[(size_t) stripEq].on && (bool) shown()["strip"][stripEq]["on"];
            const bool program = fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"eq\",\"value\":\"program\"}")) && typeAt() == "programeq" && shown()["eq"].toString() == "program"
                                   && std::abs (mixer.setup().channel[5].strip.slots[(size_t) stripEqProgram].param ("hpf", 0.0f) - 90.0f) < 0.5f;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"eq\",\"value\":\"graphic\"}")) && mixer.setup().channel[5].eqKind == eqProgram
                                   && ! fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":5,\"slot\":" + juce::String (stripEqConsole) + ",\"id\":\"mid\",\"value\":3}"));
            const bool back = fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"eq\",\"value\":\"curve\"}")) && typeAt() == "mixeq"
                                && std::abs ((double) shown()["strip"][stripEq]["v"]["lowcut"] - 90.0) < 0.5
                                && fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"eq\",\"value\":\"console\"}"))
                                && std::abs ((double) shown()["strip"][stripEq]["v"]["mid"] - 6.0) < 0.01;
            mixer.setAll (before);
            check (starts && console && carried, "remote: a channel's EQ starts as the curve EQ; the page swaps it for the console EQ (mix.ch, eq) and the state still shows seven blocks, the console EQ at the EQ's place with the curve EQ's HPF carried across");
            check (setThere && onIsPlace, "remote: a setting sent to the EQ's place goes to the EQ that is in it, and On there is the place's own switch");
            check (program && refused && back, "remote: the program EQ takes the place the same way, a kind that does not exist and a setting sent straight to a held EQ are refused, and each kind keeps its settings while another is in the place");
        }

        // The de-esser (30 Dec 2026): every channel's state has it apart from the seven blocks ("deEsser"), off at its starting
        // settings; the page sets it as slot stripDeEsser (mix.param), and the live news has how far each channel's is turning down ("dess").
        {
            const auto before = mixer.setup();
            const auto shown = [&] { return api.state()["mixer"]["channels"][3]["deEsser"]; };
            const juce::String slot (stripDeEsser);
            const bool starts = shown()["type"].toString() == "deesser" && ! (bool) shown()["on"] && std::abs ((double) shown()["v"]["range"] - 5.0) < 0.01
                                && api.state()["mixer"]["channels"][3]["strip"].size() == numStripBlocks;
            const bool set = fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":3,\"slot\":" + slot + ",\"id\":\"range\",\"value\":8}"))
                             && fine (cmd ("{\"op\":\"mix.param\",\"where\":\"ch\",\"i\":3,\"slot\":" + slot + ",\"id\":\"on\",\"value\":true}"))
                             && mixer.setup().channel[3].strip.slots[(size_t) stripDeEsser].on && (bool) shown()["on"]
                             && std::abs (mixer.setup().channel[3].strip.slots[(size_t) stripDeEsser].param ("range", 0.0f) - 8.0f) < 0.01f;
            mixer.setAll (before);
            check (starts && set, "remote: each channel's de-esser is in the state apart from the seven blocks, off at Range 5; the page switches it on and sets it (mix.param, slot "
                                      + slot + ")");
        }

        // The strip's own colour (Tom, 23 Dec 2026): one of the colour words, "" for its sound's colour; looks only.
        {
            const auto before = mixer.setup();
            const bool none = api.state()["mixer"]["channels"][5]["colour"].toString().isEmpty();
            const bool set = fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"colour\",\"value\":\"green\"}")) && mixer.setup().channel[5].colour == channelColourIndex ("green")
                               && api.state()["mixer"]["channels"][5]["colour"].toString() == "green";
            auto onlyColour = mixer.setup();
            onlyColour.channel[5].colour = before.channel[5].colour;
            const bool nothingElse = onlyColour.channel[5].faderDb == before.channel[5].faderDb && onlyColour.channel[5].name == before.channel[5].name
                                       && mixer.setup().channel[4].colour == -1 && mixer.setup().channel[6].colour == -1;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"colour\",\"value\":\"tartan\"}")) && mixer.setup().channel[5].colour == channelColourIndex ("green");
            const bool cleared = fine (cmd ("{\"op\":\"mix.ch\",\"c\":5,\"key\":\"colour\",\"value\":\"\"}")) && mixer.setup().channel[5].colour == -1
                                   && api.state()["mixer"]["channels"][5]["colour"].toString().isEmpty();
            check (none && set && nothingElse && refused && cleared,
                   "remote: a channel strip's colour is picked from the page (mix.ch, colour) and put back to its sound's colour, no other channel or setting moves, and a colour that is not on the list is refused");
        }

        // The mixer's effect slots are Tom's to name and colour (28 Dec 2026), and may be any reverb or delay the rig has.
        {
            const auto before = mixer.setup();
            const bool named = fine (cmd ("{\"op\":\"mix.name\",\"f\":2,\"name\":\"Big hall\"}")) && mixer.setup().fx[2].name == "Big hall"
                                 && api.state()["mixer"]["fx"][2]["name"].toString() == "Big hall" && mixer.setup().channel[2].name == before.channel[2].name
                                 && mixer.setup().fx[1].name == before.fx[1].name;
            const bool nameRefused = ! fine (cmd ("{\"op\":\"mix.name\",\"f\":2,\"name\":\"  \"}")) && ! fine (cmd ("{\"op\":\"mix.name\",\"f\":9,\"name\":\"Nine\"}"))
                                       && mixer.setup().fx[2].name == "Big hall" && GigMode::changesSetUp ("mix.name", {});
            const bool none = api.state()["mixer"]["fx"][2]["colour"].toString().isEmpty();
            const bool coloured = fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"colour\",\"value\":\"teal\"}")) && mixer.setup().fx[2].colour == channelColourIndex ("teal")
                                    && api.state()["mixer"]["fx"][2]["colour"].toString() == "teal" && mixer.setup().fx[0].colour == -1;
            const bool colourRefused = ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"colour\",\"value\":\"tartan\"}")) && mixer.setup().fx[2].colour == channelColourIndex ("teal");
            const bool cleared = fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"colour\",\"value\":\"\"}")) && mixer.setup().fx[2].colour == -1;
            auto e = mixer.setup().fx[2];
            e.name = before.fx[2].name;
            mixer.setFx (2, e);

            // The page's drop-down is the rig's own list: every catalogue entry with a "slot" word, and each can be picked.
            const auto st = api.state();
            int offered = 0, wrong = 0;
            for (int k = 0; k < st["fxCatalogue"].size(); ++k)
            {
                const auto id = st["fxCatalogue"][k]["id"].toString().toStdString();
                const auto slot = st["fxCatalogue"][k]["slot"].toString();
                const bool choice = std::find (mixerFxChoices().begin(), mixerFxChoices().end(), id) != mixerFxChoices().end();
                offered += slot.isNotEmpty() ? 1 : 0;
                const auto group = mixerFxGroup (id);
                wrong += slot.isNotEmpty() != (group == "Reverb" || group == "Delay" || group == "Mod") || (slot.isNotEmpty() && (! choice || slot != group)) ? 1 : 0;
            }
            int kept = 0;
            for (const auto& id : mixerFxChoices())
                kept += mixerFxGroup (id) == "Kept" ? 1 : 0;
            bool everyPicked = true;
            for (const auto& id : mixerFxChoices())
                everyPicked = everyPicked && fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"" + juce::String (id) + "\"}"))
                                && ! mixer.effectNow (3).slots.empty() && mixer.effectNow (3).slots[0].type == id;
            const bool notAnEffect = ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":3,\"key\":\"type\",\"value\":\"klon\"}"));
            mixer.setFx (3, before.fx[3]);
            const auto screens = juce::String::fromUTF8 (BinaryData::screens_js, BinaryData::screens_jsSize);

            // Slots 5 to 8 (Tom, 28 Dec 2026): the page is told which slots are spare, so it leaves one out until it is on;
            // a spare slot is switched on, sent to and named like any other.
            {
                const auto fxState = api.state()["mixer"]["fx"];
                bool marked = fxState.size() == numMixFx && api.state()["mixer"]["channels"][0]["fx"].size() == numMixFx;
                for (int f = 0; f < numMixFx; ++f)
                    marked = marked && (bool) fxState[f]["spare"] == (f >= firstSpareFx) && (f < firstSpareFx || ! (bool) fxState[f]["on"]);
                const bool used = fine (cmd ("{\"op\":\"mix.fx\",\"f\":6,\"key\":\"on\",\"value\":true}")) && mixer.setup().fx[6].on
                                    && (bool) api.state()["mixer"]["fx"][6]["on"]
                                    && fine (cmd ("{\"op\":\"mix.ch\",\"c\":1,\"key\":\"fx6\",\"value\":-12}")) && std::abs (mixer.setup().channel[1].fxDb[6] + 12.0f) < 0.01f
                                    && fine (cmd ("{\"op\":\"mix.name\",\"f\":7,\"name\":\"Long echo\"}")) && mixer.setup().fx[7].name == "Long echo"
                                    && ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":8,\"key\":\"on\",\"value\":true}"));
                mixer.setFx (6, before.fx[6]);
                mixer.setFx (7, before.fx[7]);
                mixer.setChannel (1, before.channel[1]);
                check (marked && used && screens.contains ("hiddenFx") && screens.contains ("'+ FX'"),
                       "remote: the state marks effect slots 5 to 8 as spare (off on a fresh rig, so the page leaves them out until + FX), and a spare slot is switched on, sent to and named like the first four");
            }

            // Removing a slot (Tom, 1 Jan 2027: "couldn't find a way to delete them"): any of the eight, FX 2 here. It is switched
            // off, goes back to how a slot starts (its level into the main mix stays: that is the venue's), every channel's send
            // to it is taken away, the state marks it spare so the screens leave it out, and + FX (key on) brings it back as an
            // ordinary slot. No other slot and no other send moves.
            {
                auto mine = before.fx[1];
                mine.name = "Slap";
                mine.on = true;
                mine.returnDb = -3.0f;
                mine.monDb[0] = -8.0f;
                mixer.setFx (1, mine);
                auto sender = before.channel[2];
                sender.fxDb[1] = -6.0f;
                sender.fxDb[0] = -4.0f;
                mixer.setChannel (2, sender);
                // A loaded song's own send to it (1 Jan 2027, a review): it goes with the slot, or a slot added again was fed by it.
                const auto songSendsBefore = mixer.songSends();
                mixer.setSongSend (3, 1, -2.0f);
                mixer.setSongSend (3, 0, -5.0f);
                const auto others = mixer.setup();
                const bool removed = fine (cmd ("{\"op\":\"mix.fx\",\"f\":1,\"key\":\"remove\",\"value\":true}"));
                const bool songSendGone = ! mixer.hasSongSend (3, 1) && mixer.sendDb (3, 1) <= mixOffDb
                                            && mixer.hasSongSend (3, 0) && std::abs (mixer.sendDb (3, 0) + 5.0f) < 0.01f;
                const auto& now = mixer.setup();
                const auto plain = defaultMixerSetup().fx[1];
                bool gone = removed && ! now.fx[1].on && now.fx[1].removed && now.fx[1].name == plain.name && now.fx[1].monDb[0] <= mixOffDb
                              && std::abs (now.fx[1].returnDb + 3.0f) < 0.01f && now.fx[1].effect.toText() == plain.effect.toText()
                              && (bool) api.state()["mixer"]["fx"][1]["spare"] && ! (bool) api.state()["mixer"]["fx"][0]["spare"];
                for (int c = 0; c < numMixChannels; ++c)
                    gone = gone && now.channel[(size_t) c].fxDb[1] <= mixOffDb;
                const bool restUntouched = std::abs (now.channel[2].fxDb[0] + 4.0f) < 0.01f && now.fx[0].name == others.fx[0].name && now.fx[0].on == others.fx[0].on
                                             && now.fx[2].name == others.fx[2].name && now.fx[2].on == others.fx[2].on;
                // Reset (the same day): the slot's name, effect and EQ go back to how a fresh slot starts; whether it is on, where
                // it is sent and every channel's send to it stay.
                // Its Duck stays too, and a loaded song's own effect for the slot goes (the effect heard is the fresh one).
                mixer.setFx (0, [&] { auto x = before.fx[0]; x.name = "Vocal plate"; x.on = true; x.returnDb = -5.0f; x.monDb[1] = -7.0f; x.effect.slots[0].type = "hall";
                                      x.duckKey = 1; x.duckDb = 11.0f; x.duckThreshDb = -25.0f; x.duckReleaseMs = 700.0f; return x; }());
                mixer.setSongFx (0, [&] { auto x = before.fx[0].effect; x.slots[0].type = "hall"; return x; }());
                const bool wasReset = fine (cmd ("{\"op\":\"mix.fx\",\"f\":0,\"key\":\"reset\",\"value\":true}"))
                                        && ! mixer.hasSongFx (0) && mixer.effectNow (0).toText() == defaultMixerSetup().fx[0].effect.toText()
                                        && mixer.setup().fx[0].duckKey == 1 && std::abs (mixer.setup().fx[0].duckDb - 11.0f) < 0.01f
                                        && std::abs (mixer.setup().fx[0].duckThreshDb + 25.0f) < 0.01f && std::abs (mixer.setup().fx[0].duckReleaseMs - 700.0f) < 0.01f
                                        && mixer.setup().fx[0].name == defaultMixerSetup().fx[0].name && mixer.setup().fx[0].effect.toText() == defaultMixerSetup().fx[0].effect.toText()
                                        && mixer.setup().fx[0].eq.toText() == defaultMixerSetup().fx[0].eq.toText()
                                        && mixer.setup().fx[0].on && ! mixer.setup().fx[0].removed && std::abs (mixer.setup().fx[0].returnDb + 5.0f) < 0.01f
                                        && std::abs (mixer.setup().fx[0].monDb[1] + 7.0f) < 0.01f && std::abs (mixer.setup().channel[2].fxDb[0] + 4.0f) < 0.01f;
                mixer.setFx (0, before.fx[0]);
                const bool back = fine (cmd ("{\"op\":\"mix.fx\",\"f\":1,\"key\":\"on\",\"value\":true}")) && mixer.setup().fx[1].on && ! mixer.setup().fx[1].removed
                                    && ! (bool) api.state()["mixer"]["fx"][1]["spare"] && mixer.sendDb (3, 1) <= mixOffDb;
                // Switched on by another road (the laptop's Mixer tab hands in the whole slot): never left marked removed.
                const bool otherRoad = [&]
                {
                    auto x = mixer.setup().fx[1];
                    x.on = false;
                    x.removed = true;
                    mixer.setFx (1, x);
                    const bool held = mixer.setup().fx[1].removed;
                    x.on = true;
                    mixer.setFx (1, x);
                    const bool byFx = ! mixer.setup().fx[1].removed;
                    x.on = false;
                    mixer.setFx (1, x);
                    auto all = mixer.setup();
                    all.fx[1].on = true;
                    mixer.setAll (all);
                    return held && byFx && ! mixer.setup().fx[1].removed;
                }();
                mixer.setFx (1, before.fx[1]);
                mixer.setChannel (2, before.channel[2]);
                mixer.setSongSends (songSendsBefore);
                check (gone && songSendGone && otherRoad && restUntouched && wasReset && back && screens.contains ("fxRemoveButton") && screens.contains ("fxSetupPage") && screens.contains ("fxFeedsPage") && screens.contains ("'Save as default'") && screens.contains ("fx-off-note"),
                       "remote: removing an effect slot switches it off, clears it and every channel's send to it and takes it off the screens, nothing else moves, and + FX brings it back; a loaded song's own sends to it go with it (the song's other sends stay); a slot switched on by any road (the laptop's Mixer tab, a whole set-up) is never left marked removed; Reset puts a slot's name, effect and EQ back to a fresh slot's, takes away a loaded song's own effect for it, and leaves its levels, its Duck and every send; the slot's first page, Setup, has its name, colour, On / Off, both saves and Remove, its Feeds page has every channel's send, and every page of the slot says so while it is off");
            }

            // Duck (1 Jan 2027): the page sets an effect's key channel and its three settings, the state says them back, a
            // number that is no channel is refused, and Reset takes the key away again.
            {
                const bool mixerWasOn = mixer.isOn();
                mixer.setOn (true);         // the live part has the mixer's figures only while the mixer is on
                const bool set = fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duckKey\",\"value\":1}")) && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duck\",\"value\":9}"))
                                   && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duckThresh\",\"value\":-30}")) && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duckRelease\",\"value\":500}"));
                const auto& e = mixer.setup().fx[2];
                const auto st = api.state()["mixer"]["fx"][2];
                const bool said = set && e.duckKey == 0 && std::abs (e.duckDb - 9.0f) < 0.01f && std::abs (e.duckThreshDb + 30.0f) < 0.01f && std::abs (e.duckReleaseMs - 500.0f) < 0.01f
                                    && (int) st["duckKey"] == 1 && std::abs ((double) st["duck"] - 9.0) < 0.01 && (int) api.state()["mixer"]["fx"][0]["duckKey"] == 0
                                    && api.live()["mix"].hasProperty ("duck") && api.live()["mix"]["duck"].size() == numMixFx;
                const bool refused = ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duckKey\",\"value\":99}"));
                // The effect's own level in a monitor's in-ears (the same day): a number sets it, "monitor" hands it back.
                const bool earSet = api.state()["mixer"]["fx"][2]["ear"].size() == numMixMonitors && api.state()["mixer"]["fx"][2]["ear"][1].isVoid()
                                      && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"ear1\",\"value\":-9}")) && std::abs (mixer.setup().fx[2].earDb[1] + 9.0f) < 0.01f
                                      && std::abs ((double) api.state()["mixer"]["fx"][2]["ear"][1] + 9.0) < 0.01 && mixer.setup().fx[2].earDb[0] >= earsAsMonitor
                                      && ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"ear1\",\"value\":\"loud\"}"))
                                      && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"ear1\",\"value\":\"monitor\"}")) && mixer.setup().fx[2].earDb[1] >= earsAsMonitor;
                // Reset keeps the Duck (it is a level, like the sends: 1 Jan 2027, a review); key 0 takes it away.
                const bool cleared = fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"reset\",\"value\":true}")) && mixer.setup().fx[2].duckKey == 0
                                       && fine (cmd ("{\"op\":\"mix.fx\",\"f\":2,\"key\":\"duckKey\",\"value\":0}")) && mixer.setup().fx[2].duckKey == -1
                                       && ! api.live()["mix"].hasProperty ("duck");
                mixer.setFx (2, before.fx[2]);
                mixer.setOn (mixerWasOn);
                check (said && refused && earSet && cleared && screens.contains ("fxDuckRow") && screens.contains ("' IEM'") && screens.contains ("iemSendFader") && screens.contains ("'monitor'") && screens.contains ("btCan"),
                       "remote: an effect's Duck key, Depth, Thresh and Rel are set from the page and said back, the live data gives each slot's dip only while one has a key, a number that is no channel is refused, Reset keeps the key and key 0 takes it away; an effect's own in-ear level is set by a number and handed back by the word monitor, which the page sends on a double tap or Follow; the page has the in-ear fader and Bluetooth among the inputs");
            }

            // Tom's front, middle, back and room reverbs (28 Dec 2026): a slot set up as one becomes the classic reverb with E/L on
            // and that one's settings, the EQ in front gets its HPF and LPF, an "FX N" name becomes the role's; its sends, return and
            // on switch stay as they were. A name of Tom's own is kept, and a word that is no role is refused.
            {
                auto start = before.fx[5];
                start.on = true;
                start.returnDb = -4.0f;
                mixer.setFx (5, start);
                const bool set = fine (cmd ("{\"op\":\"mix.fx\",\"f\":5,\"key\":\"spatial\",\"value\":\"back\"}"));
                const auto& e = mixer.setup().fx[5];
                const auto& r = e.effect.slots.empty() ? fx::SlotModel {} : e.effect.slots[0];
                const bool back = set && r.type == "classicverb" && r.param ("split", 0.0f) == 1.0f && r.param ("early", 0.0f) == 82.0f
                                    && r.param ("width", 0.0f) == 8.0f && r.param ("depth", 0.0f) == 55.0f && r.param ("predelay", -1.0f) == 12.0f
                                    && e.eq.slots[0].param ("lowcut", 0.0f) == 200.0f && e.eq.slots[0].param ("highcut", 0.0f) == 7000.0f
                                    && e.name == "Back" && e.on && e.returnDb == -4.0f;
                auto own = mixer.setup().fx[5];
                own.name = "Far";
                mixer.setFx (5, own);
                const bool room = fine (cmd ("{\"op\":\"mix.fx\",\"f\":5,\"key\":\"spatial\",\"value\":\"Room\"}"))
                                    && mixer.setup().fx[5].name == "Far" && mixer.setup().fx[5].effect.slots[0].param ("early", 0.0f) == 5.0f
                                    && mixer.setup().fx[5].effect.slots[0].param ("predelay", -1.0f) == 0.0f;
                const bool refused = ! fine (cmd ("{\"op\":\"mix.fx\",\"f\":5,\"key\":\"spatial\",\"value\":\"side\"}"));
                const auto demo = juce::String::fromUTF8 (BinaryData::demo_js, BinaryData::demo_jsSize);
                mixer.setFx (5, before.fx[5]);
                check (back && room && refused && screens.contains ("spatial:") && demo.contains ("'spatial'"),
                       "remote: a slot set up as the Back reverb is the classic reverb with E/L, Early 82, its Width, Depth, Pre-Dly, HPF and LPF, and is named Back; its "
                       "return and on switch stay; Room keeps a name of Tom's own; a place that is not front, mid, back or room is refused");
            }

            check (named && nameRefused && none && coloured && colourRefused && cleared && offered == (int) mixerFxChoices().size() - kept && wrong == 0 && everyPicked      // all but the ones kept for older acts and not offered (the spring, the plain digital delay) && notAnEffect
                     && screens.contains ("GR.mixFxGroups") && ! screens.contains ("GR.mixFxTypes = ["),
                   "remote: a mixer effect slot is named (mix.name with f) and coloured (mix.fx, colour) from the page, an empty name and a colour not on the list are refused, "
                   "and the page's Type drop-down is the rig's own list of reverbs and delays (" + juce::String (offered) + "), each of which a slot takes");
        }

        // Rearrange (3 Dec 2026): a channel's blocks in a new order, and orders that are refused.
        {
            const bool standardFirst = api.state()["mixer"]["channels"][2]["order"].size() == numStripBlocks && (int) api.state()["mixer"]["channels"][2]["order"][3] == stripEq;
            const auto set = cmd ("{\"op\":\"mix.order\",\"c\":2,\"order\":[0,1,2,4,3,5,6]}");
            const bool moved = fine (set) && mixer.setup().channel[2].order == StripOrder { stripGate, stripEnhancer, stripWarmth, stripComp, stripEq, stripInsert, stripOpto }
                               && (int) api.state()["mixer"]["channels"][2]["order"][3] == stripComp;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.order\",\"c\":2,\"order\":[0,1,2,3,3,5,6]}")) && ! fine (cmd ("{\"op\":\"mix.order\",\"c\":2,\"order\":[0,1,2]}"))
                                 && ! fine (cmd ("{\"op\":\"mix.order\",\"c\":40,\"order\":[0,1,2,3,4,5,6]}")) && ! fine (cmd ("{\"op\":\"mix.order\",\"c\":2,\"order\":[0,1,2,3,4,5,9]}"))
                                 && mixer.setup().channel[2].order[3] == stripComp;
            cmd ("{\"op\":\"mix.order\",\"c\":2,\"order\":[0,1,2,3,4,5,6]}");
            check (standardFirst && moved && refused && mixer.setup().channel[2].order == standardStripOrder,
                   "remote: a channel's blocks are put in a new order from the page (mix.order) and back, and an order that leaves a block out or has one twice is refused and changes nothing");
        }

        cmd ("{\"op\":\"mix.on\",\"on\":true}");
        const bool nowOn = mixer.isOn() && api.live().hasProperty ("mix");

        // ---- the meter beside Gain (10 Dec 2026): the rig itself counts blocks at the interface's full scale ----
        {
            const auto clipsOf = [&] (int socket)
            {
                const auto ins = api.live()["ins"];
                for (int i = 0; i < ins.size(); ++i)
                    if ((int) ins[i]["s"] == socket + 1)
                        return ins[i].hasProperty ("c") ? (int) ins[i]["c"] : -1;
                return -2;
            };

            int sock = -1;
            if (const auto ins = api.live()["ins"]; ins.size() > 0)
                sock = (int) ins[0]["s"] - 1;

            std::vector<std::vector<float>> in (16, std::vector<float> (64, 0.0f)), out (16, std::vector<float> (64, 0.0f));
            std::vector<const float*> inP;
            std::vector<float*> outP;
            for (auto& v : in)  inP.push_back (v.data());
            for (auto& v : out) outP.push_back (v.data());
            const auto play = [&] (float level, int blocks)
            {
                if (sock >= 0)
                    for (int i = 0; i < 64; ++i)
                        in[(size_t) sock][(size_t) i] = level * (float) std::sin (0.2 * i);
                for (int b = 0; b < blocks; ++b)
                    engine.processBlock (inP.data(), 16, outP.data(), 16, 64);
            };

            const int before = sock >= 0 ? clipsOf (sock) : -3;
            play (0.9f, 20);
            const int afterLoud = sock >= 0 ? clipsOf (sock) : -3;
            play (1.0f, 5);
            const int afterFull = sock >= 0 ? clipsOf (sock) : -3;
            play (0.0f, 20);
            const int afterQuiet = sock >= 0 ? clipsOf (sock) : -3;
            check (sock >= 0 && before >= 0 && afterLoud == before && afterFull == before + 5 && afterQuiet == afterFull && engine.inputClips (sock) == afterFull,
                   "remote: the meter beside Gain: loud sound under full scale lights no clip, every block at full scale is counted, and the count stays for the lamp to hold ("
                       + juce::String (before) + ", " + juce::String (afterLoud) + ", " + juce::String (afterFull) + ", " + juce::String (afterQuiet) + ")");
        }


        // The compressors' meters as the page draws them (7 Dec 2026, Tom's step 129: they went out above zero and no needle moved).
        {
            const auto lm = api.live()["mix"];
            bool shape = lm["gr"].size() == numMixChannels && lm["grb"].size() == numMixChannels && lm["ogr"].size() == numMixOutputs
                         && lm["lamp"].size() == numMixChannels && lm["dess"].size() == numMixChannels;

            for (int c = 0; shape && c < numMixChannels; ++c)
            {
                shape = lm["grb"][c].size() == 3 && (double) lm["gr"][c] <= 0.0 && ((int) lm["lamp"][c] == 0 || (int) lm["lamp"][c] == 1) && (double) lm["dess"][c] <= 0.0;
                for (int k = 0; shape && k < 3; ++k)
                    shape = (double) lm["grb"][c][k] <= 0.0;
            }

            for (int o = 0; shape && o < numMixOutputs; ++o)
                shape = lm["ogr"][o].size() == 2 && (double) lm["ogr"][o][0] <= 0.0 && (double) lm["ogr"][o][1] <= 0.0
                          && lm["olim"].size() == numMixOutputs && (double) lm["olim"][o] <= 0.0;

            check (shape, "remote: the live news carries each channel's compressors (\"gr\" together, \"grb\" one figure each) and each output's two (\"ogr\") and its limiter (\"olim\"), all as dB at or below zero, which is how the page's meters read them, each channel's source enhancer lamp (\"lamp\", 1 or 0) and how far its de-esser is turning down (\"dess\", 30 Dec 2026)");
        }
        cmd ("{\"op\":\"mix.on\",\"on\":false}");
        check (nowOn && ! mixer.isOn(), "remote: the page switches the mixer on and off, and the meters come only while it is on");

        // ---- the EQ curve's live picture (28 Nov 2026) ----
        {
            const bool quiet = ! api.live().hasProperty ("rta");
            const int doneBefore = api.commandsDone();
            const bool asked = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"ch\",\"i\":2,\"before\":true}"));
            const auto rta = api.live()["rta"];
            const bool comes = rta["where"].toString() == "ch" && (int) rta["i"] == 2 && (bool) rta["before"] && rta["db"].size() == spectrumBandCount && rta["quick"].size() == spectrumBandCount
                               && (int) rta["perOctave"] == spectrumBandsPerOctave && (double) rta["lowHz"] == spectrumLowHz;
            const bool output = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"out\",\"i\":0}")) && api.live()["rta"]["where"].toString() == "out" && ! (bool) api.live()["rta"]["before"];
            const bool refused = ! fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"ch\",\"i\":40}")) && ! fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"moon\"}"));
            const bool slowAsBefore = ! (bool) api.live()["rta"]["fast"];
            const bool fastOn = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"out\",\"i\":0,\"fast\":true}")) && (bool) api.live()["rta"]["fast"] && mixer.pictureIsFast();
            const bool fastKept = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"out\",\"i\":0}")) && mixer.pictureIsFast();
            const bool fastOff = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"out\",\"i\":0,\"fast\":false}")) && ! mixer.pictureIsFast();
            check (slowAsBefore && fastOn && fastKept && fastOff, "remote: the live picture is Slow unless the page asks for Fast, and an ask that names no speed leaves it as it is");
            const bool off = fine (cmd ("{\"op\":\"mix.rta\",\"where\":\"off\"}")) && ! api.live().hasProperty ("rta");
            check (quiet && asked && comes && output && refused && off && api.commandsDone() == doneBefore && ! mixer.isOn(),
                   "remote: the EQ curve's live picture comes only while a screen asks for it (a channel or an output, before or after its EQ), and asking changes nothing else");
        }

        // ---- the Record screen (28 Nov 2026) ----
        {
            Mixer::recordingFolderOverride = root.getChildFile ("Recordings");
            cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"rec\",\"value\":\"processed\"}");
            cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recLevel\",\"value\":-4}");
            cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recPan\",\"value\":-0.5}");
            cmd ("{\"op\":\"mix.fx\",\"f\":0,\"key\":\"recLevel\",\"value\":-3}");
            cmd ("{\"op\":\"rec.set\",\"key\":\"level\",\"value\":-2}");
            cmd ("{\"op\":\"rec.set\",\"key\":\"main\",\"value\":false}");
            const auto eqSet = cmd ("{\"op\":\"mix.param\",\"where\":\"rec\",\"i\":0,\"slot\":0,\"id\":\"lowcut\",\"value\":80}");
            const auto& set = mixer.setup();
            const auto recState = api.state()["mixer"]["rec"];
            check (set.channel[0].record == RecordPoint::afterProcessing && std::abs (set.channel[0].recDb + 4.0f) < 0.01f && std::abs (set.channel[0].recPan + 0.5f) < 0.01f
                     && std::abs (set.fx[0].recDb + 3.0f) < 0.01f && std::abs (set.rec.levelDb + 2.0f) < 0.01f && ! set.rec.mainMix && fine (eqSet)
                     && std::abs (set.rec.chain.slots[recEq].param ("lowcut", 0.0f) - 80.0f) < 0.01f && recState["points"].size() == numRecordPoints && recState["files"].size() > 0
                     && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"rec\",\"value\":\"everything\"}")) && ! fine (cmd ("{\"op\":\"rec.set\",\"key\":\"volume\",\"value\":1}")),
                   "remote: a channel's record point, its level and pan in the recording mix, the mixes to write and the recording mix's EQ are set from the page, and a wrong word is refused");

            // The page's recording mix faders and its big Level knob (6 Dec 2026) run on the mixer's own fader scale: every place
            // they can stand, down to off, is taken as it is, and a pan stops at hard left and right.
            {
                cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recLevel\",\"value\":-45}");
                const bool low = std::abs (mixer.setup().channel[0].recDb + 45.0f) < 0.01f;
                cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recLevel\",\"value\":" + juce::String (mixOffDb) + "}");
                cmd ("{\"op\":\"mix.fx\",\"f\":0,\"key\":\"recLevel\",\"value\":10}");
                cmd ("{\"op\":\"rec.set\",\"key\":\"level\",\"value\":" + juce::String (mixOffDb) + "}");
                cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recPan\",\"value\":3}");
                const auto& now = mixer.setup();
                check (low && now.channel[0].recDb <= mixOffDb + 0.01f && std::abs (now.fx[0].recDb - 10.0f) < 0.01f && now.rec.levelDb <= mixOffDb + 0.01f
                         && std::abs (now.channel[0].recPan - 1.0f) < 0.01f,
                       "remote: the recording mix's faders and its Level knob are taken over the whole fader scale, down to off, and a pan stops at hard right");
                cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recLevel\",\"value\":-4}");
                cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"recPan\",\"value\":-0.5}");
                cmd ("{\"op\":\"mix.fx\",\"f\":0,\"key\":\"recLevel\",\"value\":-3}");
                cmd ("{\"op\":\"rec.set\",\"key\":\"level\",\"value\":-2}");
            }

            // The phone feed (14 Dec 2026): switched and levelled from the Record screen, kept by the rig and not the act.
            {
                const auto actBefore = mixer.setup().rec.levelDb;
                const bool offOk = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"phone\",\"value\":false}"));
                const bool dbOk = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"phoneDb\",\"value\":-20}"));
                const auto st = api.state()["mixer"]["rec"];
                const bool shown = ! (bool) st["phone"] && std::abs ((double) st["phoneDb"] + 20.0) < 0.01 && ! (bool) st["phoneOut"]
                                   && (double) st["phoneMin"] == (double) Mixer::phoneMinDb && (double) st["phoneMax"] == (double) Mixer::phoneMaxDb;
                cmd ("{\"op\":\"rec.set\",\"key\":\"phoneDb\",\"value\":50}");
                const bool held = std::abs (mixer.phoneDb() - Mixer::phoneMaxDb) < 0.01f;
                cmd ("{\"op\":\"rec.set\",\"key\":\"phone\",\"value\":true}");
                cmd ("{\"op\":\"rec.set\",\"key\":\"phoneDb\",\"value\":" + juce::String (Mixer::phoneStartDb) + "}");
                check (offOk && dbOk && shown && held && mixer.phoneOn() && std::abs (mixer.setup().rec.levelDb - actBefore) < 0.001f,
                       "remote: the phone feed is switched and its level set from the Record screen (held to its range), the page is told whether this interface has somewhere for it, and the act's recording mix is untouched");
            }

            const bool refused = ! fine (cmd ("{\"op\":\"rec.stop\"}"));
            const auto started = cmd ("{\"op\":\"rec.start\"}");
            const bool running = (bool) api.live()["rec"]["on"] && (int) api.live()["rec"]["files"] > 0 && ! fine (cmd ("{\"op\":\"rec.start\"}"));

            {
                // A little sound goes by, so the files hold something a soundcheck can play.
                std::vector<std::vector<float>> in (16, std::vector<float> (64, 0.05f)), out (16, std::vector<float> (64, 0.0f));
                std::vector<const float*> inPtrs;
                std::vector<float*> outPtrs;
                for (auto& v : in)  inPtrs.push_back (v.data());
                for (auto& v : out) outPtrs.push_back (v.data());

                for (int i = 0; i < 400; ++i)
                    engine.processBlock (inPtrs.data(), 16, outPtrs.data(), 16, 64);
            }

            const auto stopped = cmd ("{\"op\":\"rec.stop\"}");
            const auto liveText = juce::JSON::toString (api.live()["rec"]);
            check (refused && fine (started) && running && fine (stopped) && ! (bool) api.live()["rec"]["on"] && mixer.recorder().folder().isAChildOf (root)
                     && ! liveText.contains (root.getFullPathName()) && ! juce::JSON::toString (api.state()).contains (root.getFullPathName()),
                   "remote: the page starts and stops a recording, a second start or a stop with nothing running is refused, and no path from the disk is sent to the page");

            // ---- the Recordings page: soundcheck, keep, copy to USB, clear (28 Nov 2026) ----
            {
                const auto recName = mixer.recorder().folder().getFileName();
                const auto q = [] (const juce::String& s) { return "\"" + s + "\""; };
                const auto listNow = [&api] { return api.state()["recordings"]["list"]; };
                const auto newest = [&listNow] { const auto l = listNow(); return l.size() > 0 ? l[0] : juce::var(); };
                const auto first = newest();
                const bool listed = listNow().size() == 1 && first["name"].toString() == recName && (int) first["check"] > 0 && (int) first["files"] > 0 && ! (bool) first["kept"];

                // The list says how many raw vocals the soundcheck plays tuned (29 Dec 2026): none at first, one once a tuned copy
                // is in use, none again when the list says raw, and the raw file is never touched.
                {
                    const auto folder = mixer.recorder().folder();
                    const auto vocals = VocalTuning::vocalsIn (folder);
                    bool counts = ! vocals.empty() && (int) first["tuned"] == 0;
                    if (counts)
                    {
                        const auto raw = folder.getChildFile (vocals[0].file);
                        const auto copy = folder.getChildFile (VocalTuning::tunedNameFor (vocals[0].file));
                        const auto rawSize = raw.getSize();
                        counts = raw.copyFileTo (copy);
                        const auto say = [&] (const char* use) { VocalTuning::listFile (folder).replaceWithText (juce::String ("[file ") + vocals[0].file + "]\ntuned = "
                                                                                                                + copy.getFileName() + "\nuse = " + use + "\n"); };
                        say ("tuned");
                        counts = counts && (int) newest()["tuned"] == 1;
                        say ("raw");
                        counts = counts && (int) newest()["tuned"] == 0 && raw.getSize() == rawSize;
                        copy.deleteFile();
                        VocalTuning::listFile (folder).deleteFile();
                    }
                    check (counts, "remote: the recordings list says how many of a recording's raw vocals play tuned, none until a tuned copy is in use");
                }

                const auto played = cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}");
                const bool playing = (bool) api.live()["check"]["on"] && api.live()["check"]["name"].toString() == recName;
                const bool busy = ! fine (cmd ("{\"op\":\"recs.delete\",\"name\":" + q (recName) + "}"));
                const bool plain = fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + ",\"loops\":false}")) && api.live()["check"]["loops"].toString().isEmpty();
                const auto stoppedCheck = cmd ("{\"op\":\"check.stop\"}");
                check (listed && fine (played) && playing && busy && plain && fine (stoppedCheck) && ! (bool) api.live()["check"]["on"] && ! fine (cmd ("{\"op\":\"check.stop\"}"))
                         && ! fine (cmd ("{\"op\":\"check.start\",\"name\":\"no such recording\"}")),
                       "remote: the page lists the recordings, starts and stops a virtual soundcheck, and a recording that is playing cannot be deleted (" + juce::JSON::toString (listNow(), true) + ")");

                // The soundcheck controls (18 Dec 2026): pause, play, the songs, previous and next, Repeat.
                {
                    const bool started = fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}"));
                    const bool songs = api.live()["check"]["songs"].size() >= 1 && (int) api.live()["check"]["at"] == 0;
                    const bool paused = fine (cmd ("{\"op\":\"check.pause\"}")) && (bool) api.live()["check"]["paused"] && ! (bool) api.live()["check"]["on"]
                                          && api.live()["check"]["name"].toString() == recName && ! fine (cmd ("{\"op\":\"check.pause\"}"));
                    const bool resumed = fine (cmd ("{\"op\":\"check.play\"}")) && (bool) api.live()["check"]["on"] && ! (bool) api.live()["check"]["paused"];
                    const bool repeat = fine (cmd ("{\"op\":\"check.repeat\",\"on\":true}")) && (bool) api.live()["check"]["repeat"];
                    const bool moved = fine (cmd ("{\"op\":\"check.song\",\"n\":0}")) && fine (cmd ("{\"op\":\"check.next\"}")) && fine (cmd ("{\"op\":\"check.prev\"}"))
                                         && ! fine (cmd ("{\"op\":\"check.song\",\"n\":40}"));
                    cmd ("{\"op\":\"check.pause\"}");
                    const bool stopsPaused = fine (cmd ("{\"op\":\"check.stop\"}")) && ! (bool) api.live()["check"]["paused"] && ! (bool) api.live()["check"]["on"]
                                               && ! fine (cmd ("{\"op\":\"check.play\"}")) && ! fine (cmd ("{\"op\":\"check.next\"}"));
                    check (started && songs && paused && resumed && repeat && moved && stopsPaused,
                           juce::String ("remote: the soundcheck controls pause and play, go to a song, the next and the previous, switch Repeat, and Stop ends a paused soundcheck too")
                             + " (" + (started ? "" : "start ") + (songs ? "" : "songs ") + (paused ? "" : "pause ") + (resumed ? "" : "play ") + (repeat ? "" : "repeat ")
                             + (moved ? "" : "move ") + (stopsPaused ? "" : "stop ") + ")");
                }

                // The player bar, the Remix window and mastering again (28 Dec 2026, Tom's ask): Studio, the master player, Rec.
                {
                    const bool studio = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"studio\",\"value\":true}")) && (bool) api.live()["studio"]["on"]
                                          && fine (cmd ("{\"op\":\"rec.set\",\"key\":\"studioDb\",\"value\":-30}")) && std::abs ((double) api.live()["studio"]["db"] + 30.0) < 0.01
                                          && fine (cmd ("{\"op\":\"rec.set\",\"key\":\"studio\",\"value\":false}")) && ! (bool) api.live()["studio"]["on"];
                    const bool closed = ! fine (cmd ("{\"op\":\"master.play\"}")) && ! fine (cmd ("{\"op\":\"master.rec\"}")) && ! fine (cmd ("{\"op\":\"master.close\"}"))
                                          && ! fine (cmd ("{\"op\":\"master.open\",\"name\":\"no such recording\"}")) && ! (bool) api.live()["master"]["on"]
                                          && ! fine (cmd ("{\"op\":\"master.discard\"}")) && ! fine (cmd ("{\"op\":\"check.keep\"}")) && ! fine (cmd ("{\"op\":\"check.discard\"}"));
                    bool player = true;

                    if ((bool) newest()["pre"])      // the recording holds its mix from before the mastering chain
                    {
                        const bool opened = fine (cmd ("{\"op\":\"master.open\",\"name\":" + q (recName) + "}")) && (bool) api.live()["master"]["on"]
                                              && api.live()["master"]["name"].toString() == recName && (double) api.live()["master"]["len"] > 0.0 && (bool) api.live()["studio"]["on"];
                        const bool busy = ! fine (cmd ("{\"op\":\"rec.start\"}")) && ! fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}"))
                                            && ! fine (cmd ("{\"op\":\"recs.delete\",\"name\":" + q (recName) + "}"));
                        const bool moves = fine (cmd ("{\"op\":\"master.seek\",\"t\":0.05}")) && fine (cmd ("{\"op\":\"master.section\",\"a\":0.0,\"b\":0.3}"))
                                             && fine (cmd ("{\"op\":\"master.loop\",\"on\":true}")) && (bool) api.live()["master"]["loop"] && (double) api.live()["master"]["b"] > 0.2
                                             && fine (cmd ("{\"op\":\"master.play\"}")) && (bool) api.live()["master"]["play"]
                                             && fine (cmd ("{\"op\":\"master.pause\"}")) && ! (bool) api.live()["master"]["play"]
                                             && fine (cmd ("{\"op\":\"master.section\",\"a\":0.0,\"b\":0.0}"));
                        const auto picture = cmd ("{\"op\":\"master.peaks\"}");
                        const bool drawn = fine (picture) && picture["master"]["peaks"].isArray() && picture["master"]["songs"].isArray();
                        const bool shut = fine (cmd ("{\"op\":\"master.close\"}")) && ! (bool) api.live()["master"]["on"] && ! (bool) api.live()["studio"]["on"];
                        player = opened && busy && moves && drawn && shut && ! juce::JSON::toString (api.live()["master"]).contains (root.getFullPathName());
                    }

                    // Rec on a soundcheck, then Discard: the list is as it was.
                    const int before = listNow().size();
                    const bool rec = fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + "}")) && (bool) api.live()["check"]["rec"]
                                       && ! fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + "}"));
                    cmd ("{\"op\":\"check.stop\"}");
                    engine.tick();
                    cmd ("{\"op\":\"check.discard\"}");

                    // Rec with a stem for every loop and overdub (29 Dec 2026): "stems" may be the word "layers".
                    const auto layerAnswer = cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + ",\"stems\":\"layers\"}");
                    const bool layerOn = engine.mixer().layerStems().isOn();
                    const bool layerRec = fine (layerAnswer) && (bool) api.live()["check"]["rec"] && layerOn == engine.mixer().isOn();      // the layers are the mixer's: with it off there are none
                    cmd ("{\"op\":\"check.stop\"}");
                    engine.tick();
                    cmd ("{\"op\":\"check.discard\"}");
                    const bool rawRec = fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + ",\"stems\":\"raw\"}")) && (bool) api.live()["check"]["rec"]
                                          && engine.mixer().layerStems().isOn() == engine.mixer().isOn();
                    cmd ("{\"op\":\"check.stop\"}");
                    engine.tick();
                    cmd ("{\"op\":\"check.discard\"}");
                    const bool layersDone = layerRec && rawRec && ! engine.mixer().layerStems().isOn() && listNow().size() == before;
                    const juce::String layerSaid = layersDone ? juce::String() : "layers: " + juce::JSON::toString (layerAnswer, true) + " on " + juce::String ((int) layerOn) + ", off after " + juce::String ((int) ! engine.mixer().layerStems().isOn())
                                                                                   + ", list " + juce::String (listNow().size()) + " of " + juce::String (before) + " ";

                    // Rec from where it is playing (Tom: wait out the chat, press Rec just before the song), and Rec again ends it.
                    const bool notPlaying = ! fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + ",\"now\":true}")) && ! fine (cmd ("{\"op\":\"check.recStop\"}"));
                    engine.mixMoves().withoutTimer();
                    const bool noMoves = ! fine (cmd ("{\"op\":\"check.moves\",\"on\":true}"));
                    bool fromHere = fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}"))
                                      && fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + ",\"now\":true}")) && (bool) api.live()["check"]["rec"]
                                      && (bool) api.live()["check"]["on"];

                    // A fader moved while Rec runs is remembered (its value before, and the move); Undo takes the pass back.
                    engine.mixMoves().poll();
                    const float faderWas = engine.mixer().setup().channel[0].faderDb;
                    const bool rode = fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fader\",\"value\":" + juce::String (faderWas - 3.0f) + "}"))
                                        && (int) api.live()["check"]["moves"]["n"] == 2 && ! fine (cmd ("{\"op\":\"check.moves\",\"undo\":true}"));
                    fromHere = fromHere && fine (cmd ("{\"op\":\"check.recStop\"}")) && ! (bool) api.live()["check"]["rec"] && (bool) api.live()["check"]["on"];
                    engine.mixMoves().poll();
                    const bool movesKept = rode && fine (cmd ("{\"op\":\"check.moves\",\"on\":true}")) && (bool) api.live()["check"]["moves"]["on"]
                                             && (int) api.live()["check"]["moves"]["undo"] == 2 && fine (cmd ("{\"op\":\"check.moves\",\"undo\":true}"))
                                             && (int) api.live()["check"]["moves"]["n"] == 0 && fine (cmd ("{\"op\":\"check.moves\",\"clear\":true}")) && noMoves;
                    cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fader\",\"value\":" + juce::String (faderWas) + "}");
                    cmd ("{\"op\":\"check.stop\"}");
                    engine.tick();
                    const auto made = api.live()["check"]["made"].toString();
                    const bool asked = made.isNotEmpty() && made != recName && ! (bool) api.live()["check"]["rec"];
                    const bool gone = fine (cmd ("{\"op\":\"check.discard\"}")) && listNow().size() == before && api.live()["check"]["made"].toString().isEmpty();
                    check (studio && closed && player && rec && layersDone && notPlaying && fromHere && movesKept && asked && gone,
                           juce::String ("remote: Studio goes on and off with its level, the master player opens a recording, seeks, loops a section and closes (and is refused with nothing open), and a soundcheck's Rec (from its start, with a stem for every loop or raw stems too, or from where it is playing until Rec again; a fader moved meanwhile is remembered and Undo takes it back) asks Keep or Discard and Discard leaves the list as it was")
                             + " (" + (studio ? "" : "studio ") + (closed ? "" : "closed ") + (player ? "" : "player ") + (rec ? "" : "rec ") + layerSaid + (notPlaying ? "" : "notPlaying ") + (fromHere ? "" : "fromHere ") + (movesKept ? "" : "moves ") + (asked ? "" : "asked ") + (gone ? "" : "gone ") + ")");

                    // A song's start and the listening cursor (28 Dec 2026).
                    const bool idle = ! fine (cmd ("{\"op\":\"check.listen\",\"t\":0.1}")) && ! fine (cmd ("{\"op\":\"check.startAt\",\"n\":0,\"t\":0.1}"));
                    const bool going = fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}")) && ! (bool) api.live()["check"]["listen"];
                    const auto songsNow = api.live()["check"]["songs"];
                    const int songCount = songsNow.isArray() ? songsNow.size() : 0;
                    const bool noSuchSong = ! fine (cmd ("{\"op\":\"check.startAt\",\"n\":99,\"t\":0.1}"));
                    const bool startOk = songCount == 0 ? ! fine (cmd ("{\"op\":\"check.startAt\",\"n\":0,\"t\":0.1}"))
                                                        : (songsNow[0].hasProperty ("b") && songsNow[0].hasProperty ("lo") && songsNow[0].hasProperty ("hi")
                                                             && fine (cmd ("{\"op\":\"check.startAt\",\"n\":0,\"t\":0.1,\"play\":true}")) && fine (cmd ("{\"op\":\"check.startAt\",\"n\":0}"))
                                                             && (double) api.live()["check"]["songs"][0]["b"] == (double) api.live()["check"]["songs"][0]["lo"]);
                    const bool hears = fine (cmd ("{\"op\":\"check.listen\",\"t\":0.1}")) && (bool) api.live()["check"]["listen"] && (bool) api.live()["check"]["on"]
                                         && ! fine (cmd ("{\"op\":\"check.rec\",\"name\":" + q (recName) + ",\"now\":true}"));
                    cmd ("{\"op\":\"check.stop\"}");
                    engine.tick();
                    const bool over = ! (bool) api.live()["check"]["listen"] && ! (bool) api.live()["check"]["on"];
                    check (idle && going && noSuchSong && startOk && hears && over,
                           juce::String ("remote: a song's start is moved and put back by an order (refused for a song that is not there or with nothing playing), and listening from a point is an order too, shown in the live data, with Rec refused while it lasts")
                             + " (" + (idle ? "" : "idle ") + (going ? "" : "going ") + (noSuchSong ? "" : "noSuchSong ") + (startOk ? "" : "start ") + (hears ? "" : "hears ") + (over ? "" : "over ") + ")");

                    // Loop blocks (29 Dec 2026; LoopBlocks.h): the loops of the recording in the player, looped on their own or under a section.
                    {
                        const auto recFolder = Mixer::recordingFolder().getChildFile (recName);
                        const double r = engine.sampleRate();
                        const auto unit = (juce::int64) (0.05 * r);
                        Looper::SpanNote loop;
                        loop.from = loop.anchor = unit;  loop.length = 6 * unit;  loop.to = loop.from + loop.length;  loop.bar = 2 * unit;  loop.sockets = 1u << 5;
                        LoopBlocks::note (recFolder, r, loop, false);
                        const bool noneYet = ! fine (cmd ("{\"op\":\"check.block\",\"id\":0}")) && ! fine (cmd ("{\"op\":\"check.section\",\"t\":0}"))
                                               && ! fine (cmd ("{\"op\":\"check.under\",\"id\":0,\"on\":true}")) && ! fine (cmd ("{\"op\":\"check.blockStop\"}"));
                        cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}");
                        const auto seen = api.live()["check"]["blocks"];
                        const bool listed = seen.isArray() && seen.size() == 1 && (int) seen[0]["tr"] == 1 && (int) seen[0]["layer"] == 1 && ! (bool) seen[0]["bass"] && ! (bool) seen[0]["under"]
                                              && std::abs ((double) seen[0]["len"] - 0.3) < 0.002 && std::abs ((double) seen[0]["bar"] - 0.1) < 0.002 && seen[0]["name"].toString().isNotEmpty()
                                              && ! api.live()["check"].hasProperty ("round");
                        const auto tapAnswer = cmd ("{\"op\":\"check.block\",\"id\":0}");
                        const auto round = api.live()["check"]["round"];
                        const bool tapped = fine (tapAnswer) && (int) round["id"] == 0 && std::abs ((double) round["len"] - 0.3) < 0.002 && (bool) api.live()["check"]["paused"]
                                              && ! fine (cmd ("{\"op\":\"check.block\",\"id\":7}")) && (int) api.live()["check"]["round"]["id"] == 0;
                        const bool stops = fine (cmd ("{\"op\":\"check.blockStop\"}")) && ! api.live()["check"].hasProperty ("round") && (bool) api.live()["check"]["paused"];
                        // A section: the nearest bar to where it was asked for, whole turns of the shortest loop ticked.
                        const bool ticked = fine (cmd ("{\"op\":\"check.under\",\"id\":0,\"on\":true}")) && (bool) api.live()["check"]["blocks"][0]["under"];
                        const auto secAnswer = cmd ("{\"op\":\"check.section\",\"t\":0.17,\"turns\":2}");
                        const auto sec = api.live()["check"]["round"];
                        const bool inBars = fine (secAnswer) && sec["said"].toString().contains ("6 bars") && (int) sec["id"] == -1
                                              && std::abs ((double) sec["from"] - 0.15) < 0.002 && std::abs ((double) sec["len"] - 0.6) < 0.002 && (int) sec["turns"] == 2;
                        cmd ("{\"op\":\"check.under\",\"id\":0,\"on\":false}");
                        const bool freeLength = fine (cmd ("{\"op\":\"check.section\",\"t\":0.2,\"secs\":1.5}")) && std::abs ((double) api.live()["check"]["round"]["len"] - 1.5) < 0.002
                                                  && std::abs ((double) api.live()["check"]["round"]["from"] - 0.2) < 0.002;
                        const bool backToSong = fine (cmd ("{\"op\":\"check.play\"}")) && ! api.live()["check"].hasProperty ("round") && (bool) api.live()["check"]["on"];
                        cmd ("{\"op\":\"check.stop\"}");
                        engine.tick();
                        const bool allOver = ! engine.loopBlocks().isPlaying() && ! api.live()["check"].hasProperty ("blocks");
                        recFolder.getChildFile (LoopBlocks::fileName).deleteFile();
                        check (noneYet && listed && tapped && stops && ticked && inBars && freeLength && backToSong && allOver,
                               juce::String ("remote: the loops of the recording in the player are listed by channel with their length in bars; one is looped by an order (the soundcheck held), a section starts on the nearest bar and lasts whole turns of the shortest loop ticked under it, or any length with none ticked; Play goes back to the song, and with nothing in the player every one of these orders is refused")
                                 + " (" + (noneYet ? "" : "noneYet ") + (listed ? "" : "listed ") + (tapped ? "" : "tapped ") + (stops ? "" : "stops ") + (ticked ? "" : "ticked ") + (inBars ? "" : "bars ")
                                 + (freeLength ? "" : "free ") + (backToSong ? "" : "back ") + (allOver ? "" : "over ") + tapAnswer["error"].toString() + secAnswer["error"].toString() + ")");
                    }
                }

                // Gig mode (18 Dec 2026, Tom's yes): set-ups cannot be changed from the screens; playing and mixing work as normal.
                {
                    api.gigModeFile = root.getChildFile ("gig-mode.txt");
                    const bool on = fine (cmd ("{\"op\":\"gig.set\",\"on\":true}")) && (bool) api.state()["rig"]["gig"] && engine.gigMode().isOn()
                                      && api.gigModeFile.loadFileAsString().contains ("gig = on");
                    const bool refused = ! fine (cmd ("{\"op\":\"mix.save\",\"kind\":\"act\",\"name\":\"Gig test\"}"))
                                           && ! fine (cmd ("{\"op\":\"recs.delete\",\"name\":" + q (recName) + "}")) && listNow().size() == 1
                                           && ! fine (cmd ("{\"op\":\"layout.save\"}")) && ! fine (cmd ("{\"op\":\"audio.rate\",\"fast\":true}"))
                                           && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":1}"))
                                           && ! fine (cmd ("{\"op\":\"wifi.password\",\"password\":\"abcdefgh12\"}"))
                                           && cmd ("{\"op\":\"mix.save\",\"kind\":\"act\",\"name\":\"Gig test\"}")["error"].toString().contains ("Gig mode");
                    const bool plays = fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"level\",\"value\":-3}")) && fine (cmd ("{\"op\":\"mix.foh\",\"key\":\"level\",\"value\":0}"))
                                         && fine (cmd ("{\"op\":\"check.start\",\"name\":" + q (recName) + "}")) && fine (cmd ("{\"op\":\"check.stop\"}"))
                                         && fine (cmd ("{\"op\":\"tuner.on\",\"on\":true}")) && fine (cmd ("{\"op\":\"tuner.on\",\"on\":false}"))
                                         && fine (cmd ("{\"op\":\"pedal\",\"sw\":0,\"down\":false}"));
                    const bool off = fine (cmd ("{\"op\":\"gig.set\",\"on\":false}")) && ! (bool) api.state()["rig"]["gig"] && api.gigModeFile.loadFileAsString().contains ("gig = off")
                                       && engine.gigMode().turnedAway() >= 6;
                    bool every = true;
                    const auto gigKey = [] (const char* key) { auto* o = new juce::DynamicObject(); o->setProperty ("key", key); return juce::var (o); };

                    for (const auto* op : { "layout.save", "layout.try", "fx.switches", "fx.bassSetup", "fx.save", "song.new", "mix.save", "mix.forget", "mix.name", "mix.bank", "backup.restore", "wifi.password", "audio.open", "audio.tests" })
                        every = every && GigMode::changesSetUp (op, {});

                    // The studio work of 28 Dec 2026: a master, a tuned vocal, a soundcheck's new recording, and the two players that
                    // stand in for the main mix on OUT 1 and 2 (bug check). Their meters and Hear still work.
                    for (const auto* op : { "master.open", "master.rec", "master.discard", "check.rec", "check.discard", "tune.play", "tune.keep", "tune.back", "tune.use", "recs.client" })
                        every = every && GigMode::changesSetUp (op, {});
                    every = every && GigMode::changesSetUp ("rec.set", gigKey ("order")) && GigMode::changesSetUp ("rec.set", gigKey ("studio"))
                                  && ! GigMode::changesSetUp ("rec.set", gigKey ("watch")) && ! GigMode::changesSetUp ("rec.set", gigKey ("level"));

                    for (const auto* op : { "pedal", "song.load", "mix.foh", "mix.muteIn", "mix.preset", "mix.param", "fx.param", "fx.preset", "check.start", "check.pause", "check.next", "rec.start", "tuner.on", "break.play", "lock.set", "knob", "report" })
                        every = every && ! GigMode::changesSetUp (op, {});

                    check (on && refused && plays && off && every,
                           juce::String ("remote: gig mode refuses every order that changes a saved set-up (saving, Build, Switches, names, sockets, audio settings, the Wi-Fi password, deleting) with a sentence that says so, ")
                             + "while the looper, faders, mutes, EQ, songs, the tuner, recording and the soundcheck controls work as normal; it is kept on the disk (" + (on ? "" : "on ") + (refused ? "" : "refused ")
                             + (plays ? "" : "plays ") + (off ? "" : "off ") + (every ? "" : "list ") + ")");
                }

                const auto usb = root.getChildFile ("USB");
                usb.createDirectory();
                RecordingLibrary::drivesOverride = { usb };
                RecordingLibrary::useDrivesOverride = true;
                const auto kept = cmd ("{\"op\":\"recs.keep\",\"name\":" + q (recName) + ",\"on\":true}");
                const bool keptRefuses = ! fine (cmd ("{\"op\":\"recs.delete\",\"name\":" + q (recName) + "}")) && (bool) newest()["kept"];
                const bool driveSeen = juce::JSON::toString (api.state()["recordings"]["drives"], true).contains ("\"name\": \"USB\"");
                const auto copying = cmd ("{\"op\":\"recs.copy\",\"names\":[" + q (recName) + "],\"drive\":\"USB\"}");
                const bool finished = engine.recordings().waitForCopy (20000);
                cmd ("{\"op\":\"recs.keep\",\"name\":" + q (recName) + ",\"on\":false}");
                const bool copied = (bool) newest()["copied"] && usb.getChildFile (RecordingLibrary::driveFolder).getChildFile (recName).isDirectory()
                                      && api.live()["copy"]["result"].toString().contains ("USB") && ! (bool) api.live()["copy"]["failed"];
                const auto cleared = cmd ("{\"op\":\"recs.clear\",\"copied\":true}");
                const auto wholeText = juce::JSON::toString (api.state()) + juce::JSON::toString (api.live());
                check (fine (kept) && keptRefuses && driveSeen && fine (copying) && finished && copied && fine (cleared) && listNow().size() == 0 && ! wholeText.contains (root.getFullPathName())
                         && ! fine (cmd ("{\"op\":\"recs.copy\",\"drive\":\"NOT A DRIVE\"}")) && ! fine (cmd ("{\"op\":\"recs.zap\"}")),
                       "remote: the page keeps a recording, copies it to a USB drive, clears the copied ones, and still no path from the disk is sent to the page");

                // ---- the Rig screen: the Backup card, the notes and the health list (3 Dec 2026) ----
                {
                    auto& bk = engine.backup();
                    const auto docs = root.getChildFile ("backup docs"), sets = root.getChildFile ("backup settings");
                    docs.getChildFile ("Songs").createDirectory();
                    docs.getChildFile ("Songs").getChildFile ("A song.txt").replaceWithText ("song\n");
                    sets.createDirectory();
                    sets.getChildFile ("mixer.txt").replaceWithText ("on = 1\n");
                    bk.documents = [docs] { return docs; };
                    bk.settings = [sets] { return sets; };
                    rignotes::fileOverride = docs.getChildFile ("Notes for Claude.txt");
                    const auto drive = q (usb.getFileName());

                    const auto made = cmd ("{\"op\":\"backup.make\",\"place\":" + drive + "}");
                    const bool madeDone = bk.waitFor (10000);
                    const auto onDrive = api.state()["backup"]["places"][0];
                    const auto name = onDrive["list"][0]["name"].toString();
                    const auto restoring = cmd ("{\"op\":\"backup.restore\",\"place\":" + drive + ",\"name\":" + q (name) + "}");
                    const bool restoreRead = bk.waitFor (10000);
                    const bool waiting = api.state()["backup"]["pending"].toString() == name
                                          && juce::JSON::toString (api.live()["health"]).contains ("\"restore\"");
                    const auto forgot = cmd ("{\"op\":\"backup.cancelRestore\"}");
                    const auto noted = cmd ("{\"op\":\"notes.set\",\"text\":\"The kick was late in song 3.\"}");
                    const auto wholeText = juce::JSON::toString (api.state()) + juce::JSON::toString (api.live());
                    check (fine (made) && madeDone && onDrive["name"].toString() == usb.getFileName() && (bool) onDrive["usb"] && onDrive["list"].size() == 1
                             && fine (restoring) && restoreRead && waiting && fine (forgot) && api.state()["backup"]["pending"].toString().isEmpty()
                             && fine (noted) && api.state()["notes"].toString() == "The kick was late in song 3." && api.live()["health"].size() >= 6
                             && ! fine (cmd ("{\"op\":\"backup.make\",\"place\":\"NOT A DRIVE\"}")) && ! fine (cmd ("{\"op\":\"backup.restore\",\"place\":" + drive + ",\"name\":\"none\"}"))
                             && ! wholeText.contains (root.getFullPathName()),
                           "remote: the Rig screen backs up to a USB drive, reads a backup back to put in place at the next start and forgets it, saves the notes "
                           "and shows the health list, and still no path from the disk is sent to the page");
                    bk.documents = [] { return Backup::defaultDocuments(); };
                    bk.settings = [] { return Backup::defaultSettings(); };
                    rignotes::fileOverride = juce::File();

                    // ---- the start-up check (3 Dec 2026): the In and Song lines, the meters, and Check again ----
                    const auto l1 = api.live();
                    const auto healthText = juce::JSON::toString (l1["health"]);
                    const auto reset = cmd ("{\"op\":\"start.reset\"}");
                    bool allUnheard = true;
                    for (int i = 0; i < numMeteredInputs; ++i)
                        allUnheard = allUnheard && engine.inputHeld (i) == 0.0f;
                    check (healthText.contains ("\"inputs\"") && healthText.contains ("\"song\"") && l1["ins"].isArray() && (double) l1["start"] > 0.0 && (double) api.live()["start"] == (double) l1["start"] && fine (reset) && allUnheard,
                           "remote: the start-up check has its In and Song lines and its meters, the same start number each time (so the board opens it once), and Check again starts every socket unheard");

                    // ---- the In line leaves out a socket the rig fills itself (Tom, 25 Dec 2026: "Bass not heard (in 9)" at every start) ----
                    {
                        auto& mix = engine.mixer();
                        auto& fx = engine.effects();
                        auto& kick = engine.kick();
                        const auto mixWas = mix.setup();
                        const bool mixOnWas = mix.isOn(), kickOnWas = kick.isOn();
                        const int kickSocketWas = kick.getSocket(), piezoWas = kick.getPiezoSocket();
                        const auto routeWas = fx.routing (2);

                        mix.setOn (true);
                        const auto put = [&mix] (int c, int socket, const juce::String& name)
                        {
                            auto ch = mix.setup().channel[(size_t) c];
                            ch.on = true; ch.iem = 0; ch.socket = socket; ch.name = name;
                            mix.setChannel (c, ch);
                        };
                        put (0, 0, "Elec");
                        put (1, 8, "Bass");
                        put (2, 9, "Stomp");
                        for (int c = 3; c < numMixChannels; ++c)
                        {
                            auto ch = mix.setup().channel[(size_t) c];
                            ch.on = false;
                            mix.setChannel (c, ch);
                        }

                        auto bassRoute = routeWas;
                        bassRoute.source = 0; bassRoute.looperHears = 8; bassRoute.name = "Bass";
                        fx.setRouting (2, bassRoute);
                        kick.setOn (true); kick.setSocket (9); kick.setPiezoSocket (-1);

                        const auto listed = [&api] (int socket)
                        {
                            for (const auto& k : api.healthInputs().sockets)
                                if (k.socket == socket)
                                    return true;
                            return false;
                        };
                        const bool inside = listed (0) && ! listed (8) && ! listed (9);
                        kick.setPiezoSocket (9);                    // a piezo plugged into the kick's socket is a lead to check
                        const bool piezo = listed (9);
                        kick.setPiezoSocket (-1);
                        auto own = bassRoute;
                        own.looperHears = -2;                       // the chain hears its own socket: socket 9 is an ordinary input again
                        fx.setRouting (2, own);
                        const bool plain = listed (8);
                        check (inside && piezo && plain,
                               "remote: the start-up check's In line leaves out a socket an effects chain plays into (the Bass chain) and the kick's socket, "
                               "but keeps a piezo plugged into the kick's socket and every ordinary input");

                        fx.setRouting (2, routeWas);
                        kick.setOn (kickOnWas); kick.setSocket (kickSocketWas); kick.setPiezoSocket (piezoWas);
                        for (int c = 0; c < numMixChannels; ++c)
                            mix.setChannel (c, mixWas.channel[(size_t) c]);
                        mix.setOn (mixOnWas);
                    }

                    // ---- the health warning, its history and the clock (4 Dec 2026, docs/health-warning.md) ----
                    {
                        // The tests from afar (11 Dec 2026): read with no test running, and a latency run starts and is read back.
                        {
                            const auto idle = cmd ("{\"op\":\"audio.tests\"}");
                            const bool readable = fine (idle) && ! (bool) idle["tests"]["measuring"] && idle["tests"]["latency"].isArray()
                                                  && idle["tests"]["glitch"]["state"].toString() == "off" && (int) idle["tests"]["outs"] == engine.numOutputs();
                            const auto started = cmd ("{\"op\":\"audio.latency\",\"returns\":[1]}");
                            const bool running = fine (started) && engine.isMeasuring() && engine.pingReturns() == 1 && (bool) cmd ("{\"op\":\"audio.tests\"}")["tests"]["measuring"]
                                                 && ! fine (cmd ("{\"op\":\"audio.latency\"}")) && ! fine (cmd ("{\"op\":\"audio.glitch\",\"on\":true}"));
                            const bool stopped = fine (cmd ("{\"op\":\"audio.latency\",\"stop\":true}")) && ! engine.isMeasuring();
                            check (readable && running && stopped, "remote: audio.tests reads both tests, audio.latency starts a measurement with the ping on the returns asked for, and a second test is refused while it runs, and stop ends it");
                            engine.setPingReturnsOnAnyDevice (false);
                            engine.setPingReturns (0b00110000);
                        }
                        const auto none = cmd ("{\"op\":\"health.log\"}");
                        const bool quiet = fine (none) && ! (bool) none["log"]["can"] && (int) api.live()["warn"]["lv"] == 0 && ! fine (cmd ("{\"op\":\"health.test\"}"));
                        HealthLog hl;
                        hl.fromText ("day = " + HealthLog::dateOf (juce::Time::currentTimeMillis()) + " / seconds 7200 / late 3 / hot 2 / peak 91 / crashes 1\n");
                        api.setHealthLog (&hl);
                        const auto got = cmd ("{\"op\":\"health.log\"}");
                        const auto day = got["log"]["days"][0];
                        const bool listed = fine (got) && (bool) got["log"]["can"] && got["log"]["days"].size() == 1 && (int) day["drop"] == 3 && (int) day["hot"] == 2 && (int) day["peak"] == 91
                                            && (int) day["crash"] == 1 && (double) day["h"] == 2.0 && (bool) got["log"]["rising"] && got["log"]["text"].toString().contains ("3 dropouts in 2.0 hours");
                        const bool trendLine = juce::JSON::toString (api.live()["health"]).contains ("\"trend\"");
                        const bool sample = fine (cmd ("{\"op\":\"health.test\"}")) && (int) api.live()["warn"]["lv"] == 1 && api.live()["warn"]["label"].toString() == "TEST";
                        {
                            // screens.send (18 Dec 2026): refused where no switch screens run, and otherwise it hands the tick on and answers in words.
                            const bool refusedSend = ! fine (cmd ("{\"op\":\"screens.send\",\"on\":true}"));
                            int asked = -1;
                            api.screensSend = [&asked] (bool on) { asked = on ? 1 : 0; return juce::String (on ? "on" : "off"); };
                            const auto onAnswer = cmd ("{\"op\":\"screens.send\",\"on\":true}");
                            const bool wentOn = fine (onAnswer) && asked == 1 && onAnswer["note"].toString() == "on";
                            const bool wentOff = fine (cmd ("{\"op\":\"screens.send\"}")) && asked == 0;
                            api.screensSend = nullptr;
                            check (refusedSend && wentOn && wentOff, "remote: screens.send is refused where no switch screens run, and otherwise switches the sending on and off and answers in words");
                        }
                        // A test day (18 Dec 2026): left out of the comparison, still listed with its counts, and the mark is in the file.
                        const bool refusedDay = ! fine (cmd ("{\"op\":\"health.testDay\",\"d\":\"2001-01-01\"}")) && ! fine (cmd ("{\"op\":\"health.testDay\",\"d\":\"today; rm\"}"));
                        const bool marked = fine (cmd ("{\"op\":\"health.testDay\",\"on\":true}"));
                        const auto after = cmd ("{\"op\":\"health.log\"}");
                        const bool leftOut = marked && ! (bool) after["log"]["rising"] && (bool) after["log"]["days"][0]["test"] && (int) after["log"]["days"][0]["drop"] == 3
                                             && hl.toText().contains (" / test 1");
                        HealthLog again;
                        again.fromText (hl.toText());
                        const bool kept = again.days (1)[0].test && again.days (1)[0].late == 3;
                        const bool unmarked = fine (cmd ("{\"op\":\"health.testDay\",\"on\":false}")) && (bool) cmd ("{\"op\":\"health.log\"}")["log"]["rising"] && ! hl.toText().contains ("test");
                        check (refusedDay && leftOut && kept && unmarked,
                               "remote: health.testDay marks a day the rig ran as a test day (left out of the comparison, its counts kept, the mark saved and read back) and takes the mark off again");
                        api.setHealthLog (nullptr);
                        check (quiet && listed && trendLine && sample,
                               "remote: the History card's days and sentence arrive with order health.log, the health list gains its Trend line, and Test the warning shows the chip in the live data");

                        rigclock::fileOverride = root.getChildFile ("clock.txt");
                        const auto was = api.live()["clk"].toString();
                        const bool back = fine (cmd ("{\"op\":\"clock.shift\",\"min\":-60}")) && (int) api.live()["clkShift"] == -60;
                        const bool more = fine (cmd ("{\"op\":\"clock.shift\",\"min\":1}")) && (int) api.live()["clkShift"] == -59;
                        const bool own = fine (cmd ("{\"op\":\"clock.reset\"}")) && (int) api.live()["clkShift"] == 0 && ! rigclock::fileOverride.existsAsFile();
                        rigclock::fileOverride = juce::File();
                        check ((was.endsWith (" am") || was.endsWith (" pm")) && back && more && own,
                               "remote: every screen gets the clock in the live data, and the Clock card shifts it by an hour or a minute and puts it back to the computer's time");
                    }
                }

                RecordingLibrary::useDrivesOverride = false;
                RecordingLibrary::drivesOverride.clear();
            }

            cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"rec\",\"value\":\"looper\"}");
            cmd ("{\"op\":\"rec.set\",\"key\":\"main\",\"value\":true}");
            Mixer::recordingFolderOverride = juce::File();
        }

        check (! fine (cmd ("{\"op\":\"fx.param\",\"chain\":50,\"slot\":0,\"id\":\"drive\",\"value\":3}")) && ! fine (cmd ("{\"op\":\"self.destruct\"}")) && ! fine (cmd ("[1,2,3]"))
                 && cmd ("{\"op\":\"self.destruct\"}")["error"].toString().contains ("self.destruct"),
               "remote: a chain that is not there, an order this build does not know, and nonsense are all refused with a reason");


        // ---- phase 2 (27 Nov 2026): the row of effects, presets, mixer set-ups, break music, the knob, the tuner ----
        {
            auto& rack = engine.effects();
            const auto slotsOf = [&rack] { return rack.chain (0).model().slots; };
            const auto before0 = slotsOf();
            const auto st = api.state();
            const auto firstType = st["fxCatalogue"][0]["id"].toString();
            check (st["fxCatalogue"].size() == (int) fx::effectTypes().size() && (int) st["fxMaxSlots"] == fx::Chain::maxSlots && firstType.isNotEmpty()
                     && st["fxCatalogue"][0].hasProperty ("name") && st["fxCatalogue"][0].hasProperty ("group"),
                   "remote: the state lists every effect that can be added and how many a chain holds");

            {
                // An effect that was retired (the old digital delay pedal and the old tape delay, Tom, 28 Dec 2026) is marked so the page's Add list leaves it out,
                // but it is still on the list and still added by an order that names it, so what was saved with it loads as it did.
                int retired = 0;
                bool pedalIs = false, tapeIs = false, klonIs = false, vibeIs = false, fuzzIs = false, wahIs = false;
                for (int k = 0; k < st["fxCatalogue"].size(); ++k)
                    if ((bool) st["fxCatalogue"][k].getProperty ("retired", false))
                    {
                        ++retired;
                        pedalIs = pedalIs || st["fxCatalogue"][k]["id"].toString() == "digitaldelay";
                        tapeIs = tapeIs || st["fxCatalogue"][k]["id"].toString() == "tapedelay";
                        klonIs = klonIs || st["fxCatalogue"][k]["id"].toString() == "klon";       // the first gold overdrive and vibe (Tom, 30 Dec 2026)
                        vibeIs = vibeIs || st["fxCatalogue"][k]["id"].toString() == "univibe";
                        fuzzIs = fuzzIs || st["fxCatalogue"][k]["id"].toString() == "fuzz";         // the first fuzz and wah (Tom, 30 Dec 2026)
                        wahIs = wahIs || st["fxCatalogue"][k]["id"].toString() == "wah";
                    }
                const auto took = cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"digitaldelay\",\"at\":0}");
                const bool there = slotsOf().size() == before0.size() + 1 && slotsOf()[0].type == "digitaldelay";
                cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":0}");
                check (retired >= 6 && pedalIs && tapeIs && klonIs && vibeIs && fuzzIs && wahIs && fine (took) && there && slotsOf().size() == before0.size(),
                       "remote: the old digital delay pedal, the old tape delay, the first gold overdrive and the first vibe are marked retired, so the page no longer offers them, yet an order that names one still adds it (a chain or song saved with it loads)");
                bool boxIs = false;     // the stack-in-a-box pedal, since the high gain amp captures (Tom, 30 Dec 2026)
                for (int k = 0; k < st["fxCatalogue"].size(); ++k)
                    boxIs = boxIs || (st["fxCatalogue"][k]["id"].toString() == "marshall" && (bool) st["fxCatalogue"][k].getProperty ("retired", false));
                check (boxIs, "remote: the stack-in-a-box drive pedal is marked retired, so the page no longer offers it");
            }

            auto added = cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"boost\",\"at\":0}");
            auto afterAdd = slotsOf();
            const bool addedFirst = fine (added) && afterAdd.size() == before0.size() + 1 && afterAdd[0].type == "boost" && afterAdd[0].on;
            cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"tremolo\"}");
            afterAdd = slotsOf();
            check (addedFirst && afterAdd.size() == before0.size() + 2 && afterAdd.back().type == "tremolo" && ! fine (cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"flux capacitor\"}")),
                   "remote: an effect is added where the page says (or at the end), switched on, and a type that does not exist is refused");

            {
                // Swapping drives (31 Dec 2026): the boost just added started at its bypass level, and the Match button's order.
                const float boostAt = slotsOf()[0].param ("boost", -999.0f);
                const auto* table = fx::driveLevelFor ("boost");
                const bool wasEnabled = rack.isEnabled();
                auto route = rack.routing (0);
                const bool wasOn = route.on;
                rack.setEnabled (false);
                const bool needsChain = ! fine (cmd ("{\"op\":\"fx.match\",\"chain\":0,\"slot\":0}")) && api.live()["fxMatch"].isVoid();
                rack.setEnabled (true);
                route.on = true;
                rack.setRouting (0, route);

                const int n = (int) slotsOf().size();
                const bool notADrive = ! fine (cmd ("{\"op\":\"fx.match\",\"chain\":0,\"slot\":" + juce::String (n - 1) + "}"));
                const bool notThere = ! fine (cmd ("{\"op\":\"fx.match\",\"chain\":0,\"slot\":99}")) && ! fine (cmd ("{\"op\":\"fx.match\",\"chain\":50,\"slot\":0}"));
                const auto asked = cmd ("{\"op\":\"fx.match\",\"chain\":0,\"slot\":0}");
                const auto m = api.live()["fxMatch"];
                const bool listening = fine (asked) && (int) m["c"] == 0 && (int) m["i"] == 0 && (int) m["busy"] == 1 && m["text"].toString().startsWith ("Match:")
                                       && rack.chain (0).watchedSlot() == 0 && rack.reportText().contains ("Match: listening now");
                const bool stopped = fine (cmd ("{\"op\":\"fx.match\",\"chain\":0,\"slot\":0,\"stop\":true}")) && api.live()["fxMatch"].isVoid()
                                     && rack.chain (0).watchedSlot() == -1 && slotsOf()[0].param ("boost", -999.0f) == boostAt;

                route.on = wasOn;
                rack.setRouting (0, route);
                rack.setEnabled (wasEnabled);
                check (table != nullptr && boostAt == table->bypass && boostAt == 0.0f,
                       "remote: a boost added from the page starts at its bypass level (Boost 0 dB), not where the effect itself starts");
                check (needsChain && notADrive && notThere && listening && stopped,
                       "remote: Match (fx.match) is refused with the chain off, for an effect that is no drive and for a place that is not there; asked for a drive it listens (live fxMatch, the report's Match line), and stop ends it with the level untouched");
            }

            {
                // A drive preset may carry its own EQ (31 Dec 2026): still a drive preset, so the Drive page swaps it and the drive steps find it.
                const auto is = [] (const char* text) { return isDrivePreset (fx::ChainModel::fromText (text)); };
                check (is ("slot=bd\non=1\n") && is ("slot=bd\non=1\nslot=klon\non=0\nslot=eq\non=1\nb800=-2\n") && is ("slot=ts\nslot=eq\nslot=boost\nslot=eq\n")
                       && ! is ("slot=eq\non=1\nslot=bd\non=1\n") && ! is ("slot=eq\non=1\n") && ! is ("slot=bd\nslot=peq\n") && ! is ("slot=bd\nslot=eq\nslot=amp\n") && ! is (""),
                       "songs: a preset of drives with a graphic EQ after a drive is still a drive preset; an EQ in front of the drives, another kind of EQ or any other effect makes it some other preset");
            }

            {
                // The gear faces' VU needles (live "fxm"): one reading per slot, a number for an effect with a meter, empty for one without.
                const bool addedComp = fine (cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"comp\"}"));
                const auto fxm = api.live()["fxm"];
                const int n = (int) slotsOf().size();
                const bool shaped = fxm.size() == EffectsRack::numChains && fxm[0].size() == n;
                const bool compReads = shaped && (fxm[0][n - 1].isDouble() || fxm[0][n - 1].isInt()) && (double) fxm[0][n - 1] <= 0.0;
                const bool boostSilent = shaped && fxm[0][0].isVoid();
                cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":" + juce::String (n - 1) + "}");
                check (addedComp && shaped && compReads && boostSilent && (int) slotsOf().size() == n - 1,
                       "remote: the live part carries each effect's own meter for the gear faces (a compressor reads, a boost has none)");
            }

            // Its settings travel with it when it moves.
            struct First { juce::String id; float min = 0.0f, max = 1.0f; };
            const auto firstParam = [&api] (const std::string& type)
            {
                const auto p = api.state()["types"][juce::Identifier (juce::String (type))]["params"][0];
                return First { p["id"].toString(), (float) (double) p["min"], (float) (double) p["max"] };
            };
            const auto boostParam = firstParam ("boost");
            cmd ("{\"op\":\"fx.param\",\"chain\":0,\"slot\":0,\"id\":\"" + boostParam.id + "\",\"value\":" + juce::String (boostParam.max) + "}");
            const int last = (int) slotsOf().size() - 1;
            auto moved = cmd ("{\"op\":\"fx.move\",\"chain\":0,\"slot\":0,\"to\":" + juce::String (last) + "}");
            auto afterMove = slotsOf();
            const bool movedOk = fine (moved) && afterMove.back().type == "boost" && afterMove[(size_t) last - 1].type == "tremolo"
                                 && std::abs (afterMove.back().param (boostParam.id.toStdString(), -999.0f) - boostParam.max) < 1.0e-4f;
            check (movedOk && ! fine (cmd ("{\"op\":\"fx.move\",\"chain\":0,\"slot\":0,\"to\":99}")) && ! fine (cmd ("{\"op\":\"fx.move\",\"chain\":0,\"slot\":99,\"to\":0}")),
                   "remote: an effect moves along the chain with its settings, and a move off the end is refused");

            auto removed = cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":" + juce::String (last) + "}");
            check (fine (removed) && slotsOf().size() == before0.size() + 1 && slotsOf().back().type == "tremolo" && ! fine (cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":99}")),
                   "remote: an effect is removed, and one that is not there is refused");

            for (int i = 0; i < fx::Chain::maxSlots + 2; ++i)
                cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"boost\"}");
            check ((int) slotsOf().size() == fx::Chain::maxSlots && cmd ("{\"op\":\"fx.add\",\"chain\":0,\"type\":\"boost\"}")["error"].toString().contains ("full"),
                   "remote: a full chain refuses another effect and says why");
            while ((int) slotsOf().size() > 2)
                cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":0}");

            auto saved = cmd ("{\"op\":\"fx.save\",\"chain\":0,\"name\":\"Remote test sound\"}");
            const auto presetFile = presetDir.getChildFile ("Remote test sound.txt");
            const bool savedOk = fine (saved) && presetFile.existsAsFile() && presetFile.loadFileAsString().contains ("boost") && ! fine (cmd ("{\"op\":\"fx.save\",\"chain\":0,\"name\":\"  \"}"));
            cmd ("{\"op\":\"fx.remove\",\"chain\":0,\"slot\":0}");
            const bool gone = slotsOf().size() == 1;
            auto loaded = cmd ("{\"op\":\"fx.preset\",\"chain\":0,\"name\":\"Remote test sound\"}");
            check (savedOk && gone && fine (loaded) && slotsOf().size() == 2 && juce::JSON::toString (api.state()["effects"]["presets"]).contains ("Remote test sound"),
                   "remote: a chain is saved as a preset under a typed name, a blank name is refused, and the preset loads back ("
                   + juce::String (savedOk ? "" : "not saved: " + saved["error"].toString() + " ") + (gone ? "" : "not removed ") + (fine (loaded) ? "" : "not loaded ") + juce::String ((int) slotsOf().size()) + " effects)");

            check (EffectsPanel::presetsIn (presetDir).contains (presetFile),
                   "remote: a preset saved from the phone is in what the laptop's own preset list finds in the folder (it looks once a second)");

            // Update its presets: a change made on the page goes back into the preset the chain was made from.
            const auto p0 = firstParam (slotsOf()[0].type);
            cmd ("{\"op\":\"fx.param\",\"chain\":0,\"slot\":0,\"id\":\"" + p0.id + "\",\"value\":" + juce::String (p0.min) + "}");
            cmd ("{\"op\":\"fx.param\",\"chain\":0,\"slot\":1,\"id\":\"" + firstParam (slotsOf()[1].type).id + "\",\"value\":" + juce::String (firstParam (slotsOf()[1].type).max) + "}");
            const auto textBefore = presetFile.loadFileAsString();
            auto updated = cmd ("{\"op\":\"fx.update\",\"chain\":0}");
            check (fine (updated) && presetFile.loadFileAsString() != textBefore, "remote: 'update its presets' writes the chain's changes back into the preset it was made from (" + updated["note"].toString() + ")");
        }

        // ---- the Drive page (1 Dec 2026): stack a drive preset on a chain, swap it for another in place ----
        {
            auto& rack = engine.effects();
            const auto types = [&rack] { juce::StringArray t; for (const auto& s : rack.chain (0).model().slots) t.add (juce::String (s.type)); return t.joinIntoString (","); };
            presetDir.getChildFile ("Swap base.txt").replaceWithText ("slot=comp\non=1\nslot=amp\non=1\n");
            presetDir.getChildFile ("Swap drive A.txt").replaceWithText ("slot=bd\non=1\n");
            presetDir.getChildFile ("Swap drive B.txt").replaceWithText ("slot=klon\non=0\nslot=ts\non=1\n");

            cmd ("{\"op\":\"fx.preset\",\"chain\":0,\"name\":\"Swap base\"}");
            const auto stacked = cmd ("{\"op\":\"fx.stack\",\"chain\":0,\"name\":\"Swap drive A\"}");
            auto st = api.state();
            const bool stackOk = fine (stacked) && types() == "comp,bd,amp" && rack.recipe (0) == juce::StringArray ("Swap base", "Swap drive A")
                              && (bool) st["effects"]["chains"][0]["matches"] && st["fxDrives"].indexOf ("Swap drive A") >= 0
                              && st["fxDrives"].indexOf ("Swap drive B") >= 0 && st["fxDrives"].indexOf ("Swap base") < 0;
            check (stackOk, "remote: a drive preset stacks in front of the amp, the chain still matches its presets, and only drive-only presets are offered as drives (" + types() + ")");

            const auto p0 = api.state()["types"]["comp"]["params"][0];
            struct { juce::String id; float max; } first0 { p0["id"].toString(), (float) (double) p0["max"] };
            cmd ("{\"op\":\"fx.param\",\"chain\":0,\"slot\":0,\"id\":\"" + first0.id + "\",\"value\":" + juce::String (first0.max) + "}");
            const auto swapped = cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":1,\"name\":\"Swap drive B\"}");
            const bool kept = std::abs (rack.chain (0).model().slots[0].param (first0.id.toStdString(), -999.0f) - first0.max) < 1.0e-4f;
            check (fine (swapped) && types() == "comp,klon,ts,amp" && kept && rack.recipe (0) == juce::StringArray ("Swap base", "Swap drive B")
                     && ! rack.chain (0).model().slots[1].on && rack.chain (0).model().slots[2].on && (bool) api.state()["effects"]["chains"][0]["matches"],
                   "remote: swapping the drive replaces only the drive's effects, fresh from the new preset, and the comp keeps the knob turned before (" + types() + ")");

            // A swap by hand keeps the boost as it was (Tom, 1 Dec 2026): the Klon switched on stays on in the new drive.
            presetDir.getChildFile ("Swap drive C.txt").replaceWithText ("slot=klon\non=0\nslot=fuzz\non=1\n");
            cmd ("{\"op\":\"fx.slotOn\",\"chain\":0,\"slot\":1,\"on\":true}");
            const auto boosted = cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":1,\"name\":\"Swap drive C\"}");
            const bool boostKept = fine (boosted) && types() == "comp,klon,fuzz,amp" && rack.chain (0).model().slots[1].on && rack.chain (0).model().slots[2].on;
            cmd ("{\"op\":\"fx.slotOn\",\"chain\":0,\"slot\":1,\"on\":false}");
            cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":1,\"name\":\"Swap drive B\"}");
            check (boostKept && ! rack.chain (0).model().slots[1].on && types() == "comp,klon,ts,amp",
                   "remote: swapping the drive by hand keeps the boost as it was, on or off (" + types() + ")");

            cmd ("{\"op\":\"fx.move\",\"chain\":0,\"slot\":0,\"to\":3}");
            const bool unmatched = ! (bool) api.state()["effects"]["chains"][0]["matches"];
            const auto rebuilt = cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":1,\"name\":\"Swap drive A\"}");
            check (unmatched && fine (rebuilt) && rebuilt["note"].toString().contains ("afresh") && types() == "comp,bd,amp"
                     && ! fine (cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":5,\"name\":\"Swap drive B\"}"))
                     && ! fine (cmd ("{\"op\":\"fx.swap\",\"chain\":0,\"part\":1,\"name\":\"No such drive\"}"))
                     && ! fine (cmd ("{\"op\":\"fx.stack\",\"chain\":0,\"name\":\"No such drive\"}")),
                   "remote: a chain rearranged by hand is built afresh from its presets on a swap (and says so), and a place or preset that is not there is refused");
        }

        // ---- the Amp page (1 Dec 2026): the amp model is picked by name from the models folder ----
        {
            auto& rack = engine.effects();
            const auto modelsBefore = fx::NamAmp::modelFolder();      // put back after: other parts' checks use the models folder too
            ampmodels::setUp (root.getChildFile ("Amp models"));      // the three built-in models, as the app copies them on start
            presetDir.getChildFile ("Amp pick base.txt").replaceWithText ("slot=comp\non=1\nslot=amp\non=1\n");
            cmd ("{\"op\":\"fx.preset\",\"chain\":0,\"name\":\"Amp pick base\"}");
            const auto amps = api.state()["fxAmps"];
            const auto modelNow = [&rack] { return juce::String (rack.chain (0).model().slots[1].text ("model")); };
            const juce::String want = amps.size() > 1 ? amps[amps.size() - 1].toString() : juce::String();
            const auto picked = cmd ("{\"op\":\"fx.text\",\"chain\":0,\"slot\":1,\"key\":\"model\",\"value\":" + juce::JSON::toString (want) + "}");
            const bool pickedOk = fine (picked) && modelNow() == want
                               && api.state()["effects"]["chains"][0]["slots"][1]["t"]["model"].toString() == want
                               && juce::JSON::toString (amps).indexOf ("/") < 0 && juce::JSON::toString (amps).indexOf ("\\\\") < 0;
            const bool refused = ! fine (cmd ("{\"op\":\"fx.text\",\"chain\":0,\"slot\":1,\"key\":\"model\",\"value\":\"No such amp\"}"))
                              && ! fine (cmd ("{\"op\":\"fx.text\",\"chain\":0,\"slot\":1,\"key\":\"model\",\"value\":\"../../secret\"}"))
                              && ! fine (cmd ("{\"op\":\"fx.text\",\"chain\":0,\"slot\":0,\"key\":\"model\",\"value\":" + juce::JSON::toString (want) + "}"))
                              && ! fine (cmd ("{\"op\":\"fx.text\",\"chain\":0,\"slot\":9,\"key\":\"model\",\"value\":" + juce::JSON::toString (want) + "}"))
                              && modelNow() == want;
            check (amps.size() >= 3 && pickedOk && refused,
                   "remote: the Amp page lists the amp models by name (no paths), one tap sets the chain's amp model, and a name not in the folder, a path, "
                   "an effect with no model or a place with no effect is refused and changes nothing (" + juce::String (amps.size()) + " models, now " + modelNow() + ", "
                   + picked["error"].toString() + ")");
            if (! modelsBefore.empty())
                fx::NamAmp::setModelFolder (modelsBefore);
        }

        // ---- the Switches page (1 Dec 2026): the rows are set live, kept in the song only on Save, and forgotten again ----
        {
            auto& rack = engine.effects();
            const bool wasEnabled = rack.isEnabled();
            rack.setEnabled (true);
            const auto set = cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":9,\"chain\":0,\"action\":11},{\"sw\":10,\"chain\":1,\"action\":7}]}");
            const auto a0 = rack.pedalAssign (0), a1 = rack.pedalAssign (1), a2 = rack.pedalAssign (2);
            const auto rows = api.state()["fxSwitches"]["rows"];
            check (fine (set) && a0.sw == 9 && a0.chain == 0 && a0.action == 11 && a1.sw == 10 && a1.action == 7 && a2.sw == -1
                     && rows.size() == EffectsRack::numPedalAssigns && (int) rows[0]["sw"] == 9 && rack.takePedal (9, true) && rack.pedalUse (9).isNotEmpty()
                     && ! fine (cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":50,\"chain\":0,\"action\":1}]}"))
                     && ! fine (cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":1,\"chain\":0,\"action\":99}]}"))
                     && ! fine (cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":1,\"chain\":7,\"action\":1}]}"))
                     && rack.pedalAssign (0).sw == 9,
                   "remote: the switch rows are set from the page and the effects take those switches at once; a switch, chain or action that is not there is refused and changes nothing ("
                   + set["error"].toString() + " " + juce::String (a0.sw) + "/" + juce::String (a0.action) + " " + juce::String (a1.sw) + " " + juce::String (rows.size()) + ")");
            rack.takePedal (9, false);

            // The looper's safety check and FX switches by bank (28 Dec 2026): the bank switch given an effect job in Bank 2 only
            // would go to Bank 2 with no way back. Refused with the pop-up's words, and nothing is set.
            if (! book.looperIsOff())
            {
                std::vector<EffectsRack::PedalAssign> rowsWere;         // the rows the checks after this one lean on
                for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
                    rowsWere.push_back (rack.pedalAssign (i));
                const auto layoutWas = book.song();
                const bool wasTried = book.layoutIsTried();
                cmd ("{\"op\":\"fx.switches\",\"rows\":[]}");
                SongSetup banks;
                juce::String ("Two banks").copyToUTF8 (banks.name, sizeof (banks.name) - 1);
                banks.bank[0][8] = 193;         // the bank switch, in both banks
                banks.bank[1][8] = 193;
                book.tryLayout (banks);
                const auto refused = cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":8,\"chain\":0,\"action\":1,\"bank\":2}]}");
                const bool nothingSet = rack.pedalAssign (0).sw == -1;
                const auto elsewhere = cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":3,\"chain\":0,\"action\":1,\"bank\":2}]}");
                const auto bothBanks = cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":8,\"chain\":0,\"action\":1},{\"sw\":8,\"chain\":0,\"action\":95,\"bank\":2}]}");
                check (refused["error"].toString().startsWith ("Not allowed:") && refused["error"].toString().contains ("Bank 2") && nothingSet
                         && fine (elsewhere) && fine (bothBanks),
                       "remote: an effect job in Bank 2 only on the looper's bank switch is refused (no way back to Bank 1); on another switch, or with the switch held in Bank 1 and free in Bank 2, it is allowed ("
                         + refused["error"].toString() + ")");
                if (wasTried)   book.tryLayout (layoutWas);
                else            cmd ("{\"op\":\"layout.forget\"}");
                for (int i = 0; i < EffectsRack::numPedalAssigns; ++i)
                    rack.setPedalAssign (i, rowsWere[(size_t) i]);
            }

            // The BASS switch from the page (18 Dec 2026): set-up, the screen's own button, and its parts of the state.
            {
                const bool wasOn = rack.bassSetup().on;
                const bool setUp = fine (cmd ("{\"op\":\"fx.bassSetup\",\"on\":true,\"chain\":-2,\"blend\":-1}"));
                const bool badChain = ! fine (cmd ("{\"op\":\"fx.bassSetup\",\"chain\":9}"));
                const auto st = api.state();
                check (setUp && badChain && rack.bassSetup().on && rack.bassSetup().blendChain == -1 && st.hasProperty ("bass") && st.hasProperty ("songWaiting")
                         && st["bass"].hasProperty ("guitars") && ! fine (cmd ("{\"op\":\"song.waiting\",\"do\":\"now\"}")),
                       "remote: the BASS switch is set up from the page, a chain that is not there is refused, and the state has its parts");
                cmd ("{\"op\":\"fx.bassSetup\",\"on\":false}");
                check (! fine (cmd ("{\"op\":\"fx.bass\"}")) && ! rack.bassPlaying(), "remote: the screen's BASS button is refused while the switch is off");
                auto back = rack.bassSetup();
                back.on = wasOn;
                back.blendChain = bass::automatic;
                rack.setBassSetup (back);
            }

            // Hold an effect switch (6 Dec 2026): the live part asks the board's screen for that effect's page, once a hold,
            // and the hold changes nothing in the chains. A switch whose job is the hold itself, and one the effects do not have, ask for nothing.
            {
                const auto fxo = [&api] { return api.live()["fxo"]; };
                const int n0 = (int) fxo()["n"];
                const auto slotsBefore = juce::JSON::toString (api.state()["effects"]["chains"]);
                const int want = rack.chain (0).model().slots.size() > 1 ? 1 : -1;
                const auto bassBefore = rack.bassSetup();
                auto bassOff = bassBefore;
                bassOff.on = false;                         // CTL3's own row (with the BASS switch on, SW 7 opens no page)
                rack.setBassSetup (bassOff);
                const bool held = rack.takePedal (9, false, true);
                rack.setBassSetup (bassBefore);
                const auto one = fxo();
                const bool same = juce::JSON::toString (api.state()["effects"]["chains"]) == slotsBefore;
                rack.takePedal (10, false, true);       // next amp on chain 2: its amp's page, or the chain's pedalboard
                const auto two = fxo();
                const bool noSwitch = ! rack.takePedal (3, false, true) && (int) fxo()["n"] == n0 + 2;
                rack.setPedalAssign (1, { 10, 1, 6 });      // a wah rocked while held: the hold is its job
                const bool wahKeeps = rack.takePedal (10, false, true) && (int) fxo()["n"] == n0 + 2;
                rack.setPedalAssign (1, { 10, 1, 7 });
                check (held && (int) one["n"] == n0 + 1 && (int) one["c"] == 0 && (int) one["i"] == want && same
                         && (int) two["n"] == n0 + 2 && (int) two["c"] == 1 && noSwitch && wahKeeps,
                       "remote: an effect switch held for two seconds asks the board's screen for that effect's page and changes nothing that is heard; a wah's hold and a looper switch ask for nothing ("
                       + juce::JSON::toString (one, true) + " " + juce::JSON::toString (two, true) + ")");
            }

            rack.setEnabled (wasEnabled);

            const auto songFile = songDir.getChildFile (juce::File::createLegalFileName (book.currentEntry().name) + ".txt");
            const auto kept = cmd ("{\"op\":\"fx.keepSwitches\"}");
            const auto text = songFile.loadFileAsString();
            const bool keptOk = fine (kept) && text.contains ("switch CTL3 = chain 1 /") && text.contains ("switch CTL4 = chain 2 / next amp")
                              && api.state()["fxSwitches"]["from"].toString() == "song" && rack.pedalAssign (0).sw == 9;
            const auto forgot = cmd ("{\"op\":\"fx.forgetSwitches\"}");
            check (keptOk && fine (forgot) && ! songFile.loadFileAsString().contains ("switch CTL") && api.state()["fxSwitches"]["from"].toString() != "song",
                   "remote: Save writes the switch lines into the loaded song's file and nothing is set again; Use default takes them out again ("
                   + kept["note"].toString() + " / " + forgot["note"].toString() + ")");
            cmd ("{\"op\":\"fx.switches\",\"rows\":[]}");

            // The drive- and amp-stepping actions (3 Dec 2026) are taken from the page; the looper is turned off and on for the loaded song.
            const auto steps = cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":0,\"chain\":0,\"action\":91},{\"sw\":1,\"chain\":0,\"action\":92},{\"sw\":2,\"chain\":0,\"action\":93}]}");
            bool stepsOk = fine (steps) && rack.pedalAssign (0).action == EffectsRack::actionNextDrive && rack.pedalAssign (2).action == EffectsRack::actionPreviousAmp;
            // And the amp's Vibrato on and off (30 Dec 2026); a number that is no job is still refused.
            stepsOk = stepsOk && fine (cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":3,\"chain\":0,\"action\":96}]}")) && rack.pedalAssign (0).action == EffectsRack::actionAmpVibrato
                              && ! fine (cmd ("{\"op\":\"fx.switches\",\"rows\":[{\"sw\":3,\"chain\":0,\"action\":97}]}"));
            cmd ("{\"op\":\"fx.switches\",\"rows\":[]}");
            const auto off = cmd ("{\"op\":\"song.looper\",\"on\":false}");
            const bool offOk = fine (off) && (bool) api.state()["looperOff"] && engine.looper().isSwitchedOff() && songFile.loadFileAsString().contains ("use looper = no")
                            && (bool) api.state()["songs"][book.currentIndex()]["noLooper"];
            const auto on = cmd ("{\"op\":\"song.looper\",\"on\":true}");
            check (stepsOk && offOk && fine (on) && ! (bool) api.state()["looperOff"] && ! engine.looper().isSwitchedOff() && ! fine (cmd ("{\"op\":\"song.looper\"}")),
                   "remote: the next and previous drive and previous amp switches are taken from the page, and Looper off and on reach the song and the looper ("
                   + steps["error"].toString() + off["error"].toString() + ")");
        }

        {
            cmd ("{\"op\":\"mix.ch\",\"c\":3,\"key\":\"fader\",\"value\":-7.5}");
            auto a = cmd ("{\"op\":\"mix.save\",\"kind\":\"act\",\"name\":\"Remote act\"}");
            auto v = cmd ("{\"op\":\"mix.save\",\"kind\":\"venue\",\"name\":\"Remote venue\"}");
            auto m = cmd ("{\"op\":\"mix.save\",\"kind\":\"monitors\",\"name\":\"Remote monitors\"}");
            cmd ("{\"op\":\"mix.ch\",\"c\":3,\"key\":\"fader\",\"value\":0}");
            auto back = cmd ("{\"op\":\"mix.preset\",\"kind\":\"act\",\"name\":\"Remote act\"}");
            const auto st = api.state();
            check (fine (a) && fine (v) && fine (m) && fine (back) && std::abs (mixer.setup().channel[3].faderDb + 7.5f) < 0.01f
                     && juce::JSON::toString (st["mixer"]["acts"]).contains ("Remote act")
                     && juce::JSON::toString (st["mixer"]["venues"]).contains ("Remote venue") && juce::JSON::toString (st["mixer"]["monitorSets"]).contains ("Remote monitors")
                     && ! fine (cmd ("{\"op\":\"mix.save\",\"kind\":\"act\",\"name\":\"\"}")) && ! fine (cmd ("{\"op\":\"mix.save\",\"kind\":\"lighting\",\"name\":\"x\"}")),
                   "remote: an act, a venue and a monitor set-up are saved from the page under typed names, show in the lists and load back");
        }

        // Delete (8 Dec 2026, Tom's ask): a saved set-up leaves the lists, a copy is kept, and what is loaded stays loaded.
        {
            cmd ("{\"op\":\"mix.save\",\"kind\":\"venue\",\"name\":\"Remote gone\"}");
            cmd ("{\"op\":\"mix.save\",\"kind\":\"act\",\"name\":\"Remote gone act\"}");
            const auto before = mixer.setup();
            const auto gone = cmd ("{\"op\":\"mix.forget\",\"kind\":\"venue\",\"name\":\"Remote gone\"}");
            const auto goneAct = cmd ("{\"op\":\"mix.forget\",\"kind\":\"act\",\"name\":\"Remote gone act\"}");
            const auto st2 = api.state();
            const auto bin = Mixer::presetFolder (Mixer::Preset::venue, mixer.presetRootInUse()).getChildFile (Mixer::deletedFolderName);
            const bool kept = bin.findChildFiles (juce::File::findFiles, false, "Remote gone (deleted *.txt").size() == 1;
            const bool offLists = ! juce::JSON::toString (st2["mixer"]["venues"]).contains ("Remote gone") && ! juce::JSON::toString (st2["mixer"]["acts"]).contains ("Remote gone act");
            const bool same = mixer.setup().output[0].levelDb == before.output[0].levelDb && mixer.setup().channel[0].faderDb == before.channel[0].faderDb
                              && mixer.venueName() == "Remote gone" && mixer.venueChanged() && mixer.actChanged();
            const bool refused = ! fine (cmd ("{\"op\":\"mix.forget\",\"kind\":\"venue\",\"name\":\"Remote gone\"}")) && ! fine (cmd ("{\"op\":\"mix.forget\",\"kind\":\"lighting\",\"name\":\"x\"}"))
                                 && ! fine (cmd ("{\"op\":\"mix.forget\",\"kind\":\"act\",\"name\":\"..\\\\..\\\\x\"}"));
            check (fine (gone) && fine (goneAct) && kept && offLists && same && refused,
                   "remote: the page deletes a saved venue and act (mix.forget): they leave the lists, a copy of each is kept in Deleted, the set-up in use stays as it is and is marked changed, and a name that is not there is refused");
        }

        // Recall (4 Dec 2026): a venue as it was left last time, and channel names for the act and for the song.
        {
            cmd ("{\"op\":\"mix.preset\",\"kind\":\"venue\",\"name\":\"Remote venue\"}");
            const bool none = ! fine (cmd ("{\"op\":\"mix.preset\",\"kind\":\"venue\",\"name\":\"Remote venue\",\"last\":true}"))
                              || cmd ("{\"op\":\"mix.preset\",\"kind\":\"venue\",\"name\":\"Remote venue\",\"last\":true}")["note"].toString().contains ("no last-time");
            cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"level\",\"value\":-12}");
            mixer.keepVenueLastTime();
            cmd ("{\"op\":\"mix.preset\",\"kind\":\"venue\",\"name\":\"Remote venue\"}");
            const bool savedBack = ! mixer.venueChanged();
            const auto last = cmd ("{\"op\":\"mix.preset\",\"kind\":\"venue\",\"name\":\"Remote venue\",\"last\":true}");
            const auto info = juce::JSON::toString (api.state()["mixer"]["venueInfo"]);
            check (none && savedBack && fine (last) && mixer.venueChanged() && mixer.venueName() == "Remote venue" && info.contains ("Remote venue") && info.contains ("\"hasLast\": true"),
                   "remote: the page loads a venue as it was saved or as it was left last time, and the venue list says which venues have a last-time copy (" + last["error"].toString() + ")");

            const auto actName = mixer.setup().channel[5].name;
            const auto named = cmd ("{\"op\":\"mix.name\",\"c\":5,\"name\":\"Damien vocal\"}");
            const bool actNamed = fine (named) && mixer.setup().channel[5].name == "Damien vocal" && api.state()["mixer"]["channels"][5]["name"].toString() == "Damien vocal" && mixer.actChanged();
            const auto forSong = cmd ("{\"op\":\"mix.name\",\"c\":5,\"name\":\"Keys\",\"song\":true}");
            const auto ch = api.state()["mixer"]["channels"][5];
            const bool songNamed = fine (forSong) && ch["name"].toString() == "Keys" && ch["actName"].toString() == "Damien vocal" && (bool) ch["nameSong"]
                                   && mixer.setup().channel[5].name == "Damien vocal" && book.currentEntry().sounds.channelNames.size() == 1;
            const auto off = cmd ("{\"op\":\"mix.name\",\"c\":5,\"name\":\"\",\"song\":true}");
            const bool songOff = fine (off) && api.state()["mixer"]["channels"][5]["name"].toString() == "Damien vocal" && book.currentEntry().sounds.channelNames.empty();
            check (actNamed && songNamed && songOff && ! fine (cmd ("{\"op\":\"mix.name\",\"c\":5,\"name\":\" \"}")) && ! fine (cmd ("{\"op\":\"mix.name\",\"c\":77,\"name\":\"x\"}")),
                   "remote: a channel is named from the page for the act, or for the loaded song alone (written into the song's file, the act's name untouched), and the song's name is taken off again ("
                   + named["error"].toString() + forSong["error"].toString() + off["error"].toString() + ")");
            auto back = mixer.setup().channel[5];
            back.name = actName;
            mixer.setChannel (5, back);
        }

        // In-ear channels and fills from the page (29 Nov 2026): mix.ch iem / fill0, mix.out inEars / follow / preFader.
        {
            const bool iemSet = fine (cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"iem\",\"value\":1}"));
            const bool earsOn = fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"inEars\",\"value\":true}"));
            cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"on\",\"value\":true}");
            const auto st = api.state();
            const bool shown = (int) st["mixer"]["channels"][7]["iem"] == 1 && (bool) st["mixer"]["channels"][7]["iemLive"] && (bool) st["mixer"]["outputs"][1]["inEars"];
            const bool own = fine (cmd ("{\"op\":\"mix.out\",\"o\":3,\"key\":\"follow\",\"value\":false}"))
                          && fine (cmd ("{\"op\":\"mix.out\",\"o\":3,\"key\":\"preFader\",\"value\":true}"))
                          && fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fill0\",\"value\":-3}"))
                          && fine (cmd ("{\"op\":\"mix.fx\",\"f\":0,\"key\":\"fill1\",\"value\":-9}"))
                          // The old spare mixes' send keys are still taken (they are in act files); there is no fifth.
                          && fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fill3\",\"value\":-4}")) && mixer.setup().channel[0].fillDb[3] == -4.0f
                          && ! fine (cmd ("{\"op\":\"mix.ch\",\"c\":0,\"key\":\"fill4\",\"value\":-4}"))
                          && (int) api.state()["mixer"]["outputs"].size() == numMixOutputs && api.state()["mixer"]["outputs"][6]["name"].toString() == "In-ears 2"
                          && (int) api.state()["mixer"]["outputs"][6]["ears"] == 2 && ! (bool) api.state()["mixer"]["outputs"][6]["isFill"];
            const auto& now = mixer.setup();
            const bool refused = ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"inEars\",\"value\":true}")) && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"follow\",\"value\":false}"))
                                 && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":5,\"key\":\"follow\",\"value\":true}"));
            // A monitor may follow the main mix since 14 Dec 2026 (one wedge for a duo); put back to its own sends after.
            const bool monFollows = fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"follow\",\"value\":true}")) && mixer.setup().output[1].follow
                                    && fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"follow\",\"value\":false}")) && ! mixer.setup().output[1].follow;
            check (iemSet && earsOn && shown && own && refused && monFollows && ! now.output[3].follow && now.output[3].preFader && std::abs (now.channel[0].fillDb[0] + 3.0f) < 0.01f
                     && std::abs (now.fx[0].fillDb[1] + 9.0f) < 0.01f && (bool) api.state()["mixer"]["outputs"][3]["isFill"],
                   "remote: the page makes a channel an in-ear channel, sets a monitor to in-ears (the channel then shows as live), puts a fill on its own sends with a channel's and an effect's send to it, and the main cannot be in-ears nor follow, nor an in-ears output follow, while a monitor can follow the main mix and go back to its own sends");
            // 30 Nov 2026: in-ears also makes the monitor stereo on its pair; the in-ear channel's own reverb.
            const bool stereo = ! mixer.setup().output[1].mono && mixer.setup().output[1].pair;
            const bool verb = fine (cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"iemVerb\",\"value\":true}"))
                           && fine (cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"iemVerbAmount\",\"value\":45}"))
                           && fine (cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"iemVerbDecay\",\"value\":2}"));
            const auto vs = api.state()["mixer"]["channels"][7]["iemVerb"];
            const auto plate = mixer.setup().channel[7].iemVerb.slots[0];
            check (stereo && verb && (bool) vs["on"] && std::abs ((double) vs["amount"] - 45.0) < 0.01 && std::abs ((double) vs["decay"] - 2.0) < 0.01
                     && plate.on && plate.type == "steelplate" && std::abs (plate.param ("reverb", 0.0f) - 45.0f) < 0.01f && std::abs (plate.param ("timeb", 0.0f) - 2.0f) < 0.01f,
                   "remote: in-ears makes the monitor stereo on its pair of sockets, and the page switches an in-ear channel's own reverb on and sets it (the steel plate's "
                   "Mix, 0 to 100, and its time in seconds)");
            cmd ("{\"op\":\"mix.ch\",\"c\":7,\"key\":\"iemVerb\",\"value\":false}");
            cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"inEars\",\"value\":false}");
            cmd ("{\"op\":\"mix.out\",\"o\":3,\"key\":\"follow\",\"value\":true}");
        }

        // The output sockets from the page (6 Dec 2026): mix.out socket. Out 1 and Out 2 are the main mix's own once locked.
        {
            const auto keep = mixer.setup();
            const bool was = mixer.mainLocked();
            mixer.setMainLocked (false);
            const bool free = fine (cmd ("{\"op\":\"mix.out\",\"o\":3,\"key\":\"socket\",\"value\":2}")) && mixer.setup().output[3].firstReturn == 1
                           && api.state()["mixer"]["outSockets"][0].toString() == "Ret 1" && ! (bool) api.state()["mixer"]["outputs"][0]["locked"];
            mixer.setMainLocked (true);
            // A delay speaker put on Out 4 has it to itself: the wedge that was there (Monitor 2) goes to no socket.
            const bool set = mixer.outputSocket (2) == 3 && fine (cmd ("{\"op\":\"mix.out\",\"o\":3,\"key\":\"socket\",\"value\":4}")) && mixer.setup().output[3].rigSocket == 3
                          && mixer.outputSocket (2) == -1;
            const bool none = fine (cmd ("{\"op\":\"mix.out\",\"o\":4,\"key\":\"socket\",\"value\":0}")) && mixer.setup().output[4].rigSocket == -1;
            const int mainSaved = mixer.setup().output[0].firstReturn;
            const bool refused = ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":5}")) && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"socket\",\"value\":2}"))
                              && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"socket\",\"value\":5}")) && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":5,\"key\":\"socket\",\"value\":3}"))
                              && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"inEars\",\"value\":true}"))
                              && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"socket\",\"value\":9}")) && mixer.setup().output[0].firstReturn == mainSaved;
            const auto st = api.state()["mixer"];
            // The main mix on one socket (Tom, 9 Dec 2026): on Out 1 alone it is one signal, Out 2 can then take a fill, and no output takes the
            // socket it is on; back on both, the fill gives way, and Mono says whether both carry one signal or left and right.
            const auto main = [&api] { return api.state()["mixer"]["outputs"][0]; };
            const bool monoOn = fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"mono\",\"value\":false}")) && ! (bool) main()["mono"] && (bool) main()["pair"]
                             && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":1}")) && (bool) main()["mono"] && ! (bool) main()["pair"] && (int) main()["socket"] == 1
                             && fine (cmd ("{\"op\":\"mix.out\",\"o\":4,\"key\":\"socket\",\"value\":2}"))
                             && (int) api.state()["mixer"]["outputs"][4]["socket"] == 2 && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":4,\"key\":\"socket\",\"value\":1}"))
                             && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"mono\",\"value\":true}"))
                             && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":3}")) && (int) main()["socket"] == 3
                             && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":0}")) && (bool) main()["pair"] && ! (bool) main()["mono"]
                             && (int) api.state()["mixer"]["outputs"][4]["socket"] == 0
                             && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"mono\",\"value\":true}")) && (bool) main()["mono"] && (bool) main()["pair"]
                             && (bool) api.state()["mixer"]["rigSockets"] && (bool) api.state()["mixer"]["venueChanged"];
            check (free && set && none && refused && monoOn && ! (bool) st["outputs"][0]["locked"] && (int) st["outputs"][0]["socket"] == 1 && (bool) st["outputs"][0]["pair"]
                     && (int) st["outputs"][3]["socket"] == 4 && (int) st["outputs"][4]["socket"] == 0 && ! (bool) st["outputs"][4]["connected"]
                     && (bool) st["outputs"][5]["locked"] && (int) st["outputs"][5]["socket"] == 5 && (bool) st["outputs"][5]["pair"] && ! (bool) st["outputs"][5]["mono"]
                     && (int) st["outputs"][6]["socket"] == 7 && (bool) st["outputs"][1]["hasEars"] && ! (bool) st["outputs"][1]["inEars"]
                     && st["outSockets"].size() == 8 && st["outSockets"][0].toString() == "Out 1" && st["outSockets"][1].toString() == "Out 2"
                     && st["outSockets"][2].toString() == "Out 3" && st["outSockets"][3].toString() == "Out 4" && st["outSockets"][4].toString() == "IEM 1 L" && st["outSockets"][7].toString() == "IEM 2 R",
                   "remote: the page chooses the socket a monitor or a fill leaves on (Out 1 to Out 4 or none), and the one chosen has it to itself; with the rig's own sockets the two in-ears cannot be moved, no other output can take theirs or one the main mix is on, the main mix on one socket is one signal there and frees the other, a monitor cannot be switched to in-ears, and the sockets carry their names");
            // Festival direct outs (Tom, 18 Dec 2026): mix.direct puts a channel alone on a socket, shows it in the state, refuses the main mix's
            // socket and a channel or socket that is not there; on IEM 2 L the In-ears 2 output shows as off; 0 takes it off; unlocked it is refused.
            {
                const auto ch = [&api] (int c) { return api.state()["mixer"]["channels"][c]; };
                const bool onOut = fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":4}")) && mixer.directSocketOf (0) == 3 && (int) ch (0)["direct"] == 4 && (bool) ch (0)["directOn"]
                                && ! fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":1}")) && ! fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":9}"))
                                && ! fine (cmd ("{\"op\":\"mix.direct\",\"c\":40,\"socket\":4}")) && mixer.directSocketOf (0) == 3;
                const bool onEars = fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":7}")) && (int) ch (0)["direct"] == 7
                                 && ! (bool) api.state()["mixer"]["outputs"][6]["connected"] && ! (bool) api.state()["mixer"]["outputs"][2]["hasEars"];
                const bool off = fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":0}")) && (int) ch (0)["direct"] == 0
                              && (bool) api.state()["mixer"]["outputs"][6]["connected"] && mixer.setup().directOut == noDirectOuts();
                // The main mix on no socket (mix.out socket -1, main only): its socket then takes a direct; a socket for the main puts it back.
                const auto mainWas = mixer.setup().output[0];
                const bool noMain = ! fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"socket\",\"value\":-1}"))
                                 && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":-1}")) && ! (bool) api.state()["mixer"]["outputs"][0]["connected"]
                                 && fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":1}")) && (bool) ch (0)["directOn"]
                                 && fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":1}")) && (bool) api.state()["mixer"]["outputs"][0]["connected"]
                                 && (int) ch (0)["direct"] == 0;
                mixer.setOutput (0, mainWas);
                mixer.setMainLocked (false);
                const bool cq = ! fine (cmd ("{\"op\":\"mix.direct\",\"c\":0,\"socket\":4}")) && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"socket\",\"value\":-1}"));
                mixer.setMainLocked (true);
                check (noMain, "remote: mix.out socket -1 puts the main mix on no socket (the main only), its socket then takes a direct out, and a socket chosen for the main mix puts it back");
                check (onOut && onEars && off && cq, "remote: mix.direct puts a channel's festival direct out on a socket (refusing the main mix's, a socket or channel not there, and the test interface), "
                       "the state shows it, and on an in-ear jack that In-ears output shows as off until it is taken off");
            }
            // The MON knob (Tom, 11 Dec 2026): mix.out knob turns a monitor's board knob over to its live in-ears and back; refused on any other output.
            {
                const bool over = fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"knob\",\"value\":true}")) && mixer.setup().output[1].knobEars
                               && (bool) api.state()["mixer"]["outputs"][1]["knobEars"] && (int) api.state()["mixer"]["outputs"][1]["knobTo"] == firstEarsOutput;
                const bool backOver = fine (cmd ("{\"op\":\"mix.out\",\"o\":1,\"key\":\"knob\",\"value\":false}")) && ! mixer.setup().output[1].knobEars
                                   && (int) api.state()["mixer"]["outputs"][1]["knobTo"] == 1;
                const bool notOthers = ! fine (cmd ("{\"op\":\"mix.out\",\"o\":0,\"key\":\"knob\",\"value\":true}"))
                                    && ! fine (cmd ("{\"op\":\"mix.out\",\"o\":5,\"key\":\"knob\",\"value\":true}"));
                check (over && backOver && notOthers, "remote: the page sets whether a monitor's MON knob turns the wedge or its in-ears, and only a monitor has the choice");
            }
            mixer.setMainLocked (was);
            mixer.setAll (keep);
        }

        {
            auto& music = engine.breakMusic();
            const auto folder = root.getChildFile ("Break music");
            folder.createDirectory();
            music.setFolder (folder);
            {
                juce::AudioBuffer<float> buf (2, 9600);
                for (int i = 0; i < 9600; ++i) { buf.setSample (0, i, 0.2f * std::sin ((float) i * 0.05f)); buf.setSample (1, i, 0.2f * std::sin ((float) i * 0.07f)); }
                juce::WavAudioFormat wav;
                auto out = std::unique_ptr<juce::OutputStream> (folder.getChildFile ("Quiet one.wav").createOutputStream());
                if (auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (16)))
                    w->writeFromAudioSampleBuffer (buf, 0, 9600);
            }

            const auto st = api.state();
            const bool listed = juce::JSON::toString (st["breakMusic"]["mixes"]).contains ("Quiet one") && has (st["breakMusic"], { "mix", "level", "minLevel", "maxLevel", "fadeDown", "fadeUp", "onSwitch", "onSong", "onSound", "soundDb" })
                                && ! juce::JSON::toString (st["breakMusic"]).contains (folder.getParentDirectory().getFullPathName());
            const bool silentStart = ! music.isPlaying() && ! (bool) api.live()["breakMusic"]["playing"];
            auto played = cmd ("{\"op\":\"break.play\",\"name\":\"Quiet one\"}");
            const bool playing = fine (played) && music.isPlaying() && music.isUp() && (bool) api.live()["breakMusic"]["playing"] && api.live()["breakMusic"]["mix"].toString() == "Quiet one";
            cmd ("{\"op\":\"break.level\",\"value\":-20}");
            cmd ("{\"op\":\"break.level\",\"value\":40}");
            const bool levelHeld = std::abs (music.levelDb() - BreakMusic::maxLevelDb) < 0.01f;
            cmd ("{\"op\":\"break.level\",\"value\":-18}");
            cmd ("{\"op\":\"break.down\"}");
            const bool down = ! music.isUp() && music.isPlaying();
            cmd ("{\"op\":\"break.up\"}");
            const bool upAgain = music.isUp();
            cmd ("{\"op\":\"break.set\",\"key\":\"fadeUp\",\"value\":6}");
            cmd ("{\"op\":\"break.set\",\"key\":\"onSong\",\"value\":true}");
            const auto set = music.settings();
            check (listed && silentStart && playing && levelHeld && std::abs (music.levelDb() + 18.0f) < 0.01f && down && upAgain && std::abs (set.fadeUpSeconds - 6.0) < 0.01 && set.onSong
                     && ! fine (cmd ("{\"op\":\"break.set\",\"key\":\"disco\",\"value\":1}")) && ! fine (cmd ("{\"op\":\"break.play\",\"name\":\"No such mix\"}")),
                   "remote: the page lists the mixes (and no folder path), plays one, sets its level inside the limits, fades it down and up and changes its settings");

            // Bluetooth on its own fader: the page is told whether this computer can play it, and sets its level and switch.
            {
                auto& bt = engine.bluetooth();
                const auto b0 = api.state()["bt"];
                const bool told = has (b0, { "can", "on", "level", "minLevel", "maxLevel" }) && (bool) b0["can"] == BluetoothChannel::supported() && ! (bool) b0["on"]
                                    && has (api.live()["bt"], { "on", "peak" });
                cmd ("{\"op\":\"bt.level\",\"value\":-9.5}");
                const bool set = std::abs (bt.levelDb() + 9.5f) < 0.01f && std::abs ((double) api.state()["bt"]["level"] + 9.5) < 0.01;
                cmd ("{\"op\":\"bt.level\",\"value\":99}");
                const bool held = std::abs (bt.levelDb() - BluetoothChannel::maxLevelDb) < 0.01f;
                bt.setPipe (folder.getChildFile ("bt.pipe"));
                const auto on = cmd ("{\"op\":\"bt.on\",\"on\":true}");
                const bool switched = BluetoothChannel::supported() ? fine (on) && bt.isOn() && (bool) api.live()["bt"]["on"] : ! fine (on) && ! bt.isOn();
                cmd ("{\"op\":\"bt.on\",\"on\":false}");
                check (told && set && held && switched && ! bt.isOn(),
                       "remote: the Bluetooth fader's level and switch (and on a computer that cannot play the phone, switching it on says why)");
            }

            // The knob: a hold hands it to the break music, a turn is one dB, another hold hands it back.
            auto held = cmd ("{\"op\":\"knob\",\"do\":\"hold\"}");
            const bool onBreak = (bool) api.live()["breakMusic"]["knobOnBreak"];
            cmd ("{\"op\":\"knob\",\"do\":\"left\"}");
            const bool turned = std::abs (music.levelDb() + 19.0f) < 0.01f;
            cmd ("{\"op\":\"knob\",\"do\":\"hold\"}");
            check (fine (held) && onBreak && turned && ! (bool) api.live()["breakMusic"]["knobOnBreak"] && ! fine (cmd ("{\"op\":\"knob\",\"do\":\"spin\"}")),
                   "remote: the knob's buttons work as the knob will (hold for the break music, a click is one dB, hold to hand it back)");

            cmd ("{\"op\":\"break.stop\"}");
            check (! music.isPlaying() && ! (bool) api.live()["breakMusic"]["playing"], "remote: the page stops the break music");
        }

        {
            auto& tuner = engine.tuner();
            const auto st = api.state();
            const bool offFirst = ! tuner.isOn() && ! (bool) api.live()["tuner"]["on"] && has (st["tuner"], { "socket", "reference", "mutes" });
            cmd ("{\"op\":\"tuner.on\",\"on\":true}");
            const bool nowOn = tuner.isOn() && (bool) api.live()["tuner"]["on"] && has (api.live()["tuner"], { "heard", "name", "cents", "hz", "socket" });
            cmd ("{\"op\":\"tuner.set\",\"key\":\"socket\",\"value\":2}");
            cmd ("{\"op\":\"tuner.set\",\"key\":\"reference\",\"value\":442}");
            cmd ("{\"op\":\"tuner.set\",\"key\":\"mutes\",\"value\":false}");
            const bool setOk = tuner.socket() == 2 && std::abs (tuner.reference() - 442.0) < 0.01 && ! tuner.mutes();

            // 28 Nov 2026: what goes silent (the guitars, the whole main mix, nothing), which channels are guitars, and the full screen.
            cmd ("{\"op\":\"tuner.set\",\"key\":\"silence\",\"value\":\"main\"}");
            const bool mainOk = tuner.silence() == Tuner::Silence::mainMix && api.state()["tuner"]["silence"].toString() == "main";
            cmd ("{\"op\":\"tuner.set\",\"key\":\"silence\",\"value\":\"guitars\"}");
            cmd ("{\"op\":\"tuner.set\",\"key\":\"fullScreen\",\"value\":false}");
            cmd ("{\"op\":\"tuner.set\",\"key\":\"monitors\",\"value\":false}");
            const auto st2 = api.state();
            const auto* chans = st2["tuner"]["channels"].getArray();
            const bool wordsOk = tuner.silence() == Tuner::Silence::guitars && ! tuner.fillsScreen() && ! (bool) st2["tuner"]["fullScreen"] && chans != nullptr
                                     && ! tuner.monitorsKeepGuitars() && ! (bool) st2["tuner"]["monitors"]
                                     && ! fine (cmd ("{\"op\":\"tuner.set\",\"key\":\"silence\",\"value\":\"everything\"}"));
            bool chanOk = chans != nullptr && ! chans->isEmpty();

            if (chanOk)
            {
                const auto name = (*chans)[0]["name"].toString();
                const bool was = (bool) (*chans)[0]["silent"];
                cmd ("{\"op\":\"tuner.set\",\"key\":\"channel\",\"name\":" + juce::JSON::toString (juce::var (name)) + ",\"value\":" + (was ? "false" : "true") + "}");
                const auto after = api.state();
                chanOk = tuner.goesSilent (name) != was && (bool) after["tuner"]["channels"][0]["silent"] != was && has (api.live()["tuner"], { "strobing", "strength" })
                             && ! fine (cmd ("{\"op\":\"tuner.set\",\"key\":\"channel\",\"value\":true}"));
                tuner.setGoesSilent (name, was);
            }

            cmd ("{\"op\":\"tuner.on\",\"on\":false}");
            tuner.setSocket (-1);
            tuner.setReference (440.0);
            tuner.setSilence (Tuner::Silence::guitars);
            tuner.setFillsScreen (true);
            tuner.setMonitorsKeepGuitars (true);
            check (offFirst && nowOn && setOk && ! tuner.isOn() && ! fine (cmd ("{\"op\":\"tuner.set\",\"key\":\"colour\",\"value\":1}")),
                   "remote: the page switches the tuner on and off and sets its input, its A and whether anything goes silent");
            check (mainOk && wordsOk && chanOk, "remote: the page chooses what the tuner silences (the guitars, the whole main mix or nothing), which channels are guitars, whether the monitors keep them, and whether it fills the screen");
        }

        // ---- the server: the page's files, the two JSON texts, an order, and one real trip through a socket ----
        RemoteServer server (api);
        server.refreshNow();
        const auto text8 = [] (const RemoteServer::Response& a) { return juce::String::fromUTF8 ((const char*) a.body.getData(), (int) a.body.getSize()); };

        const auto page = server.handle ("GET", "/", {});
        const auto html = text8 (page);
        int filesNamed = 0, filesServed = 0;

        for (int at = html.indexOf ("src=\""); at >= 0; at = html.indexOf (at + 1, "src=\""))
        {
            const auto name = html.substring (at + 5).upToFirstOccurrenceOf ("\"", false, false);
            ++filesNamed;
            filesServed += server.handle ("GET", "/" + name, {}).status == 200 ? 1 : 0;
        }

        check (page.status == 200 && page.type.contains ("html") && html.contains ("Black Box") && html.contains ("id=\"splash\"") && filesNamed >= 4 && filesServed == filesNamed
                 && server.handle ("GET", "/app.css", {}).status == 200,
               "remote server: the page and every file it names are inside the app (" + juce::String (filesServed) + " of " + juce::String (filesNamed) + " scripts)");

        // ---- the board look (26 Dec 2026, docs/remote.md "The board look"): the switch screens' tiles as pictures ----
        {
            const bool noneUnset = ! api.live().hasProperty ("tiles") && server.handle ("GET", "/api/tile?sw=0&f=0", {}).status == 404;
            std::array<tile::Tile, numPedalSwitches> tiles;
            for (int i = 0; i < numPedalSwitches; ++i)
                tiles[(size_t) i] = tile::wordsTile (tile::colours::white, ("Sw " + juce::String (i + 1)).toRawUTF8(), nullptr, tile::lookChainBorder);
            tiles[3] = tile::trackTile (4, tile::trackRecording, nullptr, 0, 0);       // a recording track flashes
            api.switchTile = [&tiles] (int sw) { return &tiles[(size_t) sw]; };

            const auto first = api.live()["tiles"];
            const auto again = api.live()["tiles"];
            tiles[5] = tile::wordsTile (tile::colours::green, "All stop", nullptr, tile::lookChainBorder);
            const auto changed = api.live()["tiles"];
            server.refreshNow();

            const auto png = [&] (const juce::String& q) { const auto r = server.handle ("GET", "/api/tile?" + q, {});
                                                           const auto* b = (const unsigned char*) r.body.getData();
                                                           return r.status == 200 && r.type == "image/png" && r.body.getSize() > 24 && b[1] == 'P' && b[2] == 'N'
                                                                  && ((b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19]) == tile::side; };
            const auto bytes = [&] (const juce::String& q) { return server.handle ("GET", "/api/tile?" + q, {}).body; };
            bool keysOk = first.size() == numPedalSwitches;
            for (int i = 0; i < first.size(); ++i)
                keysOk = keysOk && first[i].toString().isNotEmpty() && first[i] == again[i] && (i == 5) == (first[i] != changed[i]);

            check (noneUnset && keysOk && first[3].toString().endsWith ("~" + juce::String ((int) tiles[3].flashCentis)) && ! first[0].toString().contains ("~")
                     && png ("sw=0&f=0") && png ("sw=17&f=0") && png ("sw=3&f=1") && bytes ("sw=3&f=0") != bytes ("sw=3&f=1")
                     && bytes ("sw=0&f=1") == bytes ("sw=0&f=0") && server.handle ("GET", "/api/tile?sw=18", {}).status == 404
                     && server.handle ("GET", "/api/tile?sw=-1", {}).status == 404,
                   "remote: the board look gets every switch screen's tile as a 240-dot picture, both halves of a flash, and a new word only for a tile that changed");

            // Tom, 27 Dec 2026: with every answer marked no-store the phone fetched the pictures again at every flash, and his
            // looper presses waited up to ten seconds behind them. A picture's address names it for ever, so it may be kept;
            // nothing else the rig answers may be.
            check (server.handle ("GET", "/api/tile?sw=3&f=1&k=x", {}).keepable && ! server.handle ("GET", "/api/live", {}).keepable
                     && ! server.handle ("GET", "/api/state", {}).keepable && ! server.handle ("GET", "/api/tile?sw=18", {}).keepable,
                   "remote: a switch screen's picture may be kept by the screen that fetched it, and nothing else the rig answers may be");
            api.switchTile = nullptr;
        }

        // ---- the tablet app (20 Dec 2026, docs/tablet-app.md): what Chrome needs to install the page, and the demo helper ----
        {
            const auto manifest = server.handle ("GET", "/manifest.webmanifest", {});
            const auto m = juce::JSON::parse (text8 (manifest));
            bool iconsOk = m["icons"].size() >= 2;
            for (int i = 0; i < m["icons"].size(); ++i)
            {
                const auto icon = server.handle ("GET", "/" + m["icons"][i]["src"].toString(), {});
                const auto* b = (const unsigned char*) icon.body.getData();
                const int px = m["icons"][i]["sizes"].toString().getIntValue();
                // A PNG says its width in bytes 16 to 19 (big end first).
                iconsOk = iconsOk && icon.status == 200 && icon.type == "image/png" && icon.body.getSize() > 24 && b[1] == 'P' && b[2] == 'N'
                            && ((b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19]) == px;
            }
            check (manifest.status == 200 && manifest.type.startsWith ("application/manifest+json") && m["start_url"].toString() == "/"
                     && m["display"].toString() == "fullscreen" && m["name"].toString().isNotEmpty() && iconsOk && html.contains ("rel=\"manifest\""),
                   "tablet app: the page names its description, which opens full screen at the page and has two square icons of the sizes it says");

            const auto helper = server.handle ("GET", "/sw.js", {});
            const auto sw = text8 (helper);
            bool everyFileKept = true;
            for (int at = html.indexOf ("src=\""); at >= 0; at = html.indexOf (at + 1, "src=\""))
                everyFileKept = everyFileKept && sw.contains ("'" + html.substring (at + 5).upToFirstOccurrenceOf ("\"", false, false) + "'");
            check (helper.status == 200 && helper.type.contains ("javascript") && everyFileKept && sw.contains ("'/api/'")
                     && html.contains ("<script>GR.start();</script>") && sw.contains ("'<script>GR.start();</script>'"),
                   "tablet app: its helper keeps a copy of every script the page names (for the demo with no rig), leaves the rig's own talk alone, and finds the line it marks");
            // The strip colours (23 Dec 2026): the page's list and the act file's words are the same, in the same order.
            {
                const auto screens = text8 (server.handle ("GET", "/screens.js", {}));
                const auto list = screens.fromFirstOccurrenceOf ("GR.stripColours = [", false, false).upToFirstOccurrenceOf ("];", false, false);
                int at = 0;
                bool same = list.isNotEmpty();
                for (int k = 0; k < numChannelColours && same; ++k)
                {
                    const int found = list.indexOf (at, "id: '" + juce::String (channelColourWords[k]) + "'");
                    same = found >= at;
                    at = found + 1;
                }
                check (same && list.indexOf (at, "id: '") < 0,
                       "mixer: the page offers exactly the strip colours an act file can hold, in the same order (GR.stripColours, channelColourWords)");
            }
            check (server.handle ("GET", "/icon-1.png", {}).status == 404 && server.handle ("GET", "/x.webmanifest", {}).status == 404,
                   "tablet app: no other picture or description is handed out");
        }

        const auto stateAnswer = juce::JSON::parse (text8 (server.handle ("GET", "/api/state", {})));
        const auto liveAnswer = juce::JSON::parse (text8 (server.handle ("GET", "/api/live", {})));
        check (stateAnswer.hasProperty ("v") && stateAnswer["s"]["songs"].size() == book.numEntries() && (int) liveAnswer["v"] == (int) stateAnswer["v"] && liveAnswer["l"].hasProperty ("looper"),
               "remote server: the state and the live part come as JSON with the same version number");

        const int v1 = (int) stateAnswer["v"];
        const auto done = juce::JSON::parse (text8 (server.handle ("POST", "/api/cmd", "{\"op\":\"mix.ch\",\"c\":2,\"key\":\"mute\",\"value\":true}")));
        const int v2 = (int) juce::JSON::parse (text8 (server.handle ("GET", "/api/live", {})))["v"];
        check (fine (done) && mixer.setup().channel[2].mute && v2 != v1 && ! fine (juce::JSON::parse (text8 (server.handle ("POST", "/api/cmd", "this is not JSON")))),
               "remote server: an order from the page is carried out and moves the version number on, so every open page fetches the new state");
        check (server.handle ("GET", "/nothing-here.js", {}).status == 404 && server.handle ("GET", "/../CMakeLists.txt", {}).status == 404
                 && server.handle ("GET", "/api/report", {}).status == 200 && server.handle ("DELETE", "/api/state", {}).status >= 400,
               "remote server: anything that is not one of the page's files or the four addresses is refused");

        // ---- the rig's Wi-Fi password (13 Dec 2026): only the rig's own screen gets it or changes it ----
        {
            int shown = 0, set = 0;
            juce::String setTo;
            api.wifiShow = [&shown]
            {
                ++shown;
                rigwifi::Secret w;
                w.ok = true; w.name = "GigRig"; w.password = "pretend-pass"; w.codeBase64 = "PHN2Zz4=";
                return w;
            };
            api.wifiSet = [&set, &setTo] (const juce::String& pw, bool& restarting) { ++set; setTo = pw; restarting = true; return juce::String(); };

            const auto asked = [&] (const juce::String& body, bool here) { return juce::JSON::parse (text8 (server.handle ("POST", "/api/cmd", body, here))); };
            const auto away = asked ("{\"op\":\"wifi.show\",\"_here\":true}", false);
            const auto awaySet = asked ("{\"op\":\"wifi.password\",\"password\":\"tablet-pass\",\"_here\":true}", false);
            check (! fine (away) && ! fine (awaySet) && shown == 0 && set == 0 && ! away.hasProperty ("password"),
                   "remote server: a tablet or phone never gets the Wi-Fi password or changes it, even if it claims to be the rig's own screen");

            const auto home = asked ("{\"op\":\"wifi.show\"}", true);
            check (fine (home) && shown == 1 && home["password"].toString() == "pretend-pass" && home["code"].toString() == "PHN2Zz4=",
                   "remote server: the rig's own screen gets the password and the join code");

            const auto shortOne = asked ("{\"op\":\"wifi.password\",\"password\":\"short\"}", true);
            const auto good = asked ("{\"op\":\"wifi.password\",\"password\":\"Booth Rig 1\"}", true);
            check (! fine (shortOne) && fine (good) && set == 1 && setTo == "Booth Rig 1" && good["note"].toString().contains ("join it again"),
                   "remote server: the rig's own screen changes the password; a short one is refused before the helper is asked");

            const auto stateText = text8 (server.handle ("GET", "/api/state", {})) + text8 (server.handle ("GET", "/api/live", {}));
            check (! stateText.contains ("pretend-pass") && ! stateText.contains ("Booth Rig 1"), "remote: the Wi-Fi password is never in the state or the live part");

            std::vector<bool> switched;
            api.wifiSwitch = [&switched] (bool on) { switched.push_back (on); return juce::String(); };
            const auto awayOn = asked ("{\"op\":\"wifi.hotspot\",\"_here\":true}", false);
            const auto hereOn = asked ("{\"op\":\"wifi.hotspot\"}", true);
            const auto hereHome = asked ("{\"op\":\"wifi.home\"}", true);
            check (! fine (awayOn) && fine (hereOn) && fine (hereHome) && switched == std::vector<bool> { true, false },
                   "remote server: Use rig Wi-Fi and Back to home Wi-Fi work only from the rig's own screen");

            api.wifiShow = nullptr;
            api.wifiSet = nullptr;
            api.wifiSwitch = nullptr;
        }

        // ---- the addresses offered to a phone: only ones it can reach (Tom, 30 Nov 2026: Windows offered a group number and a dead socket) ----
        check (RemoteServer::mostConnections >= 6 * 8 && RemoteServer::idleAllowanceMs (6) == 30000 && RemoteServer::idleAllowanceMs (RemoteServer::mostConnections / 2 + 1) == 3000
                 && RemoteServer::idleAllowanceMs (RemoteServer::mostConnections - 1) == 1000,
               "remote: the server has room for eight browsers at once, and lets quiet connections go sooner as it fills");
        {
            using Kind = RemoteServer::AddressKind;
            juce::Array<juce::IPAddress> all;

            for (const auto* text : { "224.0.0.251", "169.254.92.60", "127.0.0.1", "100.72.3.9", "192.168.1.20", "239.255.255.250", "0.0.0.0", "10.0.0.7", "172.20.1.2", "255.255.255.255", "192.168.1.20" })
                all.add (juce::IPAddress (text));

            juce::StringArray leftOut;
            const auto offered = RemoteServer::usable (all, &leftOut);

            check (offered == juce::StringArray { "192.168.1.20", "10.0.0.7", "172.20.1.2", "100.72.3.9" }
                     && RemoteServer::kindOf (juce::IPAddress ("224.0.0.251")) == Kind::notAnAddress && RemoteServer::kindOf (juce::IPAddress ("169.254.92.60")) == Kind::noNetwork
                     && RemoteServer::kindOf (juce::IPAddress ("172.32.0.1")) == Kind::other && RemoteServer::kindOf (juce::IPAddress ("127.0.0.1")) == Kind::thisComputerOnly
                     && RemoteServer::kindOf (juce::IPAddress ("192.169.0.1")) == Kind::other,
                   "remote server: a phone is offered only addresses it can reach, a home network's first (" + offered.joinIntoString (", ") + ")");
            check (leftOut.size() == 4 && leftOut.joinIntoString (" ").contains ("169.254.92.60") && leftOut.joinIntoString (" ").contains ("224.0.0.251")
                     && RemoteServer::usable ({ juce::IPAddress ("224.0.0.22"), juce::IPAddress ("169.254.1.1") }).isEmpty(),
                   "remote server: group numbers and sockets with no network are left out and named in the report, and with only those there is nothing to offer");

            for (const auto& a : server.addresses())
                check (! a.contains ("//224.") && ! a.contains ("//169.254.") && ! a.contains ("//127."),
                       "remote server: this computer's own list holds only addresses a phone can reach (" + a + ")");
        }

        const auto error = server.start (0);
        juce::String firstLine;

        if (error.isEmpty())
        {
            juce::StreamingSocket socket;

            if (socket.connect ("127.0.0.1", server.port(), 2000))
            {
                const juce::String request ("GET /api/live HTTP/1.1\r\nHost: self-test\r\nConnection: close\r\n\r\n");
                socket.write (request.toRawUTF8(), (int) request.getNumBytesAsUTF8());
                char buffer[256] = {};

                if (socket.waitUntilReady (true, 3000) == 1)
                {
                    const int got = socket.read (buffer, 255, false);
                    firstLine = juce::String::fromUTF8 (buffer, juce::jmax (0, got)).upToFirstOccurrenceOf ("\r\n", false, false);
                }
            }
        }

        server.stop();
        check (error.isEmpty() && firstLine.startsWith ("HTTP/1.1 200") && ! server.isRunning() && server.reportText().isNotEmpty(),
               "remote server: a real request through a socket on this computer is answered (" + (error.isNotEmpty() ? error : firstLine) + ")");

        // ---- Tom's own names for the gear faces (GearNames.h): a file of his, never in the repository ----
        {
            const auto names = gearnames::parse ("# a note\ncomp = My Limiter | limiting amp | Studio Co.\nklon = Gold One\nnosuch = Thing\nbd =\n"
                                                 "comp = Second name | two   # the later line wins\n");
            check (names.size() == 2 && names[0].id == "comp" && names[0].name == "Second name" && names[0].sub == "two" && names[0].brand.isEmpty()
                   && names[1].id == "klon" && names[1].name == "Gold One",
                   "gear names: a line gives an effect its name, small line and maker's line; empty lines, notes and unknown effects are skipped");

            const auto caps = gearnames::parse ("amp: Gain 3 = Big Head | Classic | Maker | Head\namp = Combo\namp:   = Nothing\nnosuch: x = Thing | a | b | di\n"
                                                "amp:Clean DI = Little Box | | | di   # the words after the colon are matched in the capture's name\n");
            check (caps.size() == 3 && caps[0].id == "amp:Gain 3" && caps[0].name == "Big Head" && caps[0].look == "head"
                   && caps[1].id == "amp" && caps[1].look.isEmpty() && caps[2].id == "amp:Clean DI" && caps[2].look == "di",
                   "gear names: an amp capture's own line (amp: words = ... | look) is kept with its look; empty words and unknown effects are skipped");

            const auto first = gearnames::starter();
            check (gearnames::parse (first).empty() && first.contains ("\ncomp ") && first.contains ("\nmixcomp "),
                   "gear names: the file the app first writes lists every effect and names none");

            const auto file = root.getChildFile (gearnames::fileName);
            const auto before = api.state();
            check (before["gearNames"].isArray() && before["gearNames"].size() == 0 && file.existsAsFile() && api.gearNamesReport().contains ("none of your own"),
                   "gear names: with no file the page gets no names, and the file is written ready to fill in");

            file.replaceWithText ("klon = Gold One | pro | Maker\n");
            RemoteApi second (engine, pedal, book);
            const auto after = second.state();
            check (after["gearNames"].size() == 1 && after["gearNames"][0]["id"].toString() == "klon" && after["gearNames"][0]["name"].toString() == "Gold One"
                   && after["gearNames"][0]["sub"].toString() == "pro" && after["gearNames"][0]["brand"].toString() == "Maker"
                   && second.gearNamesReport().contains ("1 of your own"),
                   "gear names: a name in the file reaches the page and the report");
            file.deleteFile();

            // The makers' logos (30 Dec 2026): shapes only, from Tom's own folder. A made-up shape here, never a real logo.
            const auto shape = gearnames::parseLogo ("Maker", "<?xml version=\"1.0\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\"\n viewBox=\"0 0 10 4\">"
                                                              "<path fill=\"#fff\" d=\"M0 0h10v4H0z\"/><path d=\"M1 1c2 0 3 2 4 2\"/>"
                                                              "<path d=\"javascript:alert(1)\"/><path onload=\"x()\" d=\"M2 2l1 1\"/></svg>");
            check (shape.brand == "Maker" && shape.box == "0 0 10 4" && shape.paths.size() == 3 && shape.paths[0] == "M0 0h10v4H0z"
                   && ! shape.paths.joinIntoString (" ").contains ("alert") && shape.fills.size() == 3 && shape.fills[0] == "#fff" && shape.fills[1].isEmpty(),
                   "gear logos: a logo file gives the page its viewBox, the shapes of its paths and a path's plain colour, and a path holding anything but numbers and path letters is dropped");
            check (gearnames::parseLogo ("Maker", "<svg viewBox=\"0 0 1 1\"><path fill=\"url(#x)\" d=\"M0 0h1\"/><path fill=\"#12345g\" d=\"M0 0h1\"/></svg>").fills.joinIntoString ("") .isEmpty(),
                   "gear logos: a fill that is not a plain colour is left out, and the path takes the colour of the words around it");
            check (gearnames::parseLogo ("Maker", "<svg viewBox=\"0 0 url(x) 4\"><path d=\"M0 0h1\"/></svg>").paths.isEmpty()
                   && gearnames::parseLogo ("Maker", "<p>not a picture</p>").paths.isEmpty(),
                   "gear logos: a picture whose viewBox is not four numbers, or a file that is no picture, gives no logo");

            const auto logos = root.getChildFile (gearnames::logoFolder);
            check (api.state()["gearLogos"].isArray() && api.state()["gearLogos"].size() == 0 && api.gearNamesReport().contains ("Gear logos: none"),
                   "gear logos: with no folder the page gets no logos");
            logos.createDirectory();
            logos.getChildFile ("Maker.svg").replaceWithText ("<svg viewBox=\"0 0 10 4\"><path d=\"M1 1h8v2H1z\"/></svg>");
            logos.getChildFile ("notes.txt").replaceWithText ("not a logo");
            RemoteApi third (engine, pedal, book);
            const auto withLogo = third.state()["gearLogos"];
            check (withLogo.size() == 1 && withLogo[0]["brand"].toString() == "Maker" && withLogo[0]["box"].toString() == "0 0 10 4"
                   && withLogo[0]["d"].size() == 1 && ! juce::JSON::toString (withLogo).contains (logos.getFullPathName())
                   && third.gearNamesReport().contains ("Gear logos: 1"),
                   "gear logos: a logo in the folder reaches the page by its maker's name, with no path from the disk");
            logos.deleteRecursively();
        }

        // ---- the demo's copy of the state must have everything the real state has, or the demo page would break where the real one works ----
        int size = 0;
        const char* data = BinaryData::getNamedResource ("demodata_js", size);
        const auto js = data != nullptr ? juce::String::fromUTF8 (data, size) : juce::String();
        const auto demo = juce::JSON::parse (js.fromFirstOccurrenceOf ("window.GIGRIG_DEMO = ", false, false).upToLastOccurrenceOf (";\nwindow.GIGRIG_DEMO.songs", false, false));
        juce::StringArray missing;

        const std::function<void (const juce::var&, const juce::var&, const juce::String&)> sameShape = [&] (const juce::var& realOne, const juce::var& demoOne, const juce::String& where)
        {
            if (auto* o = realOne.getDynamicObject())
            {
                if (where == "types" || where.endsWith (".v") || where.endsWith (".t"))
                    return;                                             // these are keyed by effect and setting ids, which differ from rig to rig

                for (const auto& p : o->getProperties())
                {
                    if (! demoOne.hasProperty (p.name))
                        missing.add (where + "." + p.name.toString());
                    else
                        sameShape (p.value, demoOne[p.name], where.isEmpty() ? p.name.toString() : where + "." + p.name.toString());
                }
            }
            else if (realOne.isArray() && realOne.size() > 0 && demoOne.isArray() && demoOne.size() > 0)
                sameShape (realOne[0], demoOne[0], where + "[0]");
        };

        Mixer::recordingFolderOverride = root.getChildFile ("Recordings for shut-down");   // never Tom's own folder
        {
            const auto started = cmd ("{\"op\":\"rec.start\"}");
            check (fine (started), "remote: a recording starts, for the shut-down check");
        }
        // Shut down (18 Dec 2026): never while recording, never without "sure", and when the system will not, every screen is told.
        {
            int asked = 0;
            juce::String answerWith;
            api.powerOff = [&] { ++asked; return answerWith; };
            const bool whileRec = ! fine (cmd ("{\"op\":\"rig.off\",\"sure\":true}")) && asked == 0 && ! (bool) api.live()["bye"];
            cmd ("{\"op\":\"rec.stop\"}");
            const bool notSure = ! fine (cmd ("{\"op\":\"rig.off\"}")) && asked == 0;
            answerWith = "Not allowed.";
            const auto failedOff = cmd ("{\"op\":\"rig.off\",\"sure\":true}");
            const bool toldWhy = fine (failedOff) && asked == 1 && ! (bool) api.live()["bye"] && api.live()["byeFailed"].toString().contains ("Not allowed");
            answerWith = {};
            const auto off = cmd ("{\"op\":\"rig.off\",\"sure\":true}");
            const bool going = fine (off) && asked == 2 && (bool) api.live()["bye"] && ! api.live().hasProperty ("byeFailed") && (bool) api.state()["rig"]["canOff"]
                            && off["note"].toString().contains ("Switch off at the wall") && fine (cmd ("{\"op\":\"rig.off\",\"sure\":true}")) && asked == 2;
            check (whileRec && notSure && toldWhy && going,
                   "remote: Shut down is refused while recording and without sure, asks the computer once, shows every screen the switch-off page, and says why when the computer would not");
            api.powerOff = nullptr;
        }
        // The Effects screen's Stomp page (21 Dec 2026; docs/kick-pad.md, "The Stomp page"): its knobs, sounds, presets and the song's line.
        // It stays set for the demo's check below, which needs the whole of its part of the state.
        StompSound stompSound (engine.kick(), root.getChildFile ("kick-pad.txt"), root.getChildFile ("Kick sounds"), root.getChildFile ("Stomp presets"));
        {
            check (! (bool) api.state()["stomp"]["there"] && ! fine (cmd ("{\"op\":\"stomp.set\",\"key\":\"low\",\"value\":3}")),
                   "remote: with no stomp sound the page is told there is none, and its orders are refused");
            api.setStomp (&stompSound);
            const auto st = api.state()["stomp"];
            const bool shown = (bool) st["there"] && st["voices"].size() == KickPad::numVoices && st["knobs"].size() == (int) StompSound::params().size()
                               && st["knobs"][0].hasProperty ("min") && st["knobs"][0].hasProperty ("def") && ! st["rec"].toString().containsChar ('/');
            const bool knobs = fine (cmd ("{\"op\":\"stomp.set\",\"key\":\"mid\",\"value\":-6}")) && std::abs (engine.kick().getShape().midDb + 6.0f) < 1.0e-3f
                               && ! fine (cmd ("{\"op\":\"stomp.set\",\"key\":\"moon\",\"value\":1}"));
            const bool voice = fine (cmd ("{\"op\":\"stomp.voice\",\"voice\":2}")) && engine.kick().getVoice() == 2 && ! fine (cmd ("{\"op\":\"stomp.voice\",\"voice\":9}"))
                               && ! fine (cmd ("{\"op\":\"stomp.rec\",\"name\":\"../x.wav\"}"));
            const bool hit = fine (cmd ("{\"op\":\"stomp.hit\",\"strength\":90}"));
            const bool saved = fine (cmd ("{\"op\":\"stomp.save\",\"name\":\"Big room\"}")) && api.state()["stomp"]["presets"].size() == 1
                               && api.state()["stomp"]["preset"].toString() == "Big room" && fine (cmd ("{\"op\":\"stomp.load\",\"name\":\"Big room\"}"))
                               && ! fine (cmd ("{\"op\":\"stomp.load\",\"name\":\"Nothing\"}"));
            const bool song = fine (cmd ("{\"op\":\"stomp.song\",\"name\":\"Big room\"}")) && book.currentEntry().sounds.stomp == "Big room"
                              && api.state()["stomp"]["song"].toString() == "Big room" && ! fine (cmd ("{\"op\":\"stomp.song\",\"name\":\"Nothing\"}"))
                              && fine (cmd ("{\"op\":\"stomp.song\",\"name\":\"\"}")) && book.currentEntry().sounds.stomp.isEmpty();
            engine.gigMode().set (true);
            const bool gig = ! fine (cmd ("{\"op\":\"stomp.save\",\"name\":\"Other\"}")) && fine (cmd ("{\"op\":\"stomp.set\",\"key\":\"low\",\"value\":2}"));
            engine.gigMode().set (false);
            check (shown && knobs && voice && hit && saved && song && gig,
                   "remote: the Stomp page shows its knobs and sounds, turns them, saves and loads a preset, sets the song's stomp line, and gig mode keeps the presets but lets the knobs turn ("
                     + juce::String ((int) shown) + juce::String ((int) knobs) + juce::String ((int) voice) + juce::String ((int) hit) + juce::String ((int) saved) + juce::String ((int) song) + juce::String ((int) gig) + ")");
        }
        // Tune vocal (28 Dec 2026, docs/vocal-tune.md): the orders reach the page's engine; the tuning itself is checked in part `tune`.
        {
            const auto rec = Mixer::recordingFolder().getChildFile ("2026-12-28 Tune night");
            rec.createDirectory();
            const auto wav = rec.getChildFile ("01 Vocal (raw for soundcheck).wav");
            {
                std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
                juce::WavAudioFormat format;
                auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
                juce::AudioBuffer<float> sung (1, 96000);
                for (int k = 0; k < sung.getNumSamples(); ++k)        // two seconds of a made-up voice, A 440 sung 20 cents flat
                {
                    double v = 0.0;
                    for (int h = 1; h < 10; ++h) v += std::sin (6.283185307179586 * 434.9 * h * k / 48000.0) / h;
                    sung.setSample (0, k, (float) (0.1 * v * std::min (1.0, std::min (k, 96000 - k) / 2400.0)));
                }
                if (writer != nullptr) writer->writeFromAudioSampleBuffer (sung, 0, sung.getNumSamples());
            }
            rec.getChildFile ("About this recording.txt").replaceWithText ("soundcheck: 01 Vocal (raw for soundcheck).wav = socket 6\n");

            const auto settled = [&engine]
            {
                bool idle = true;
                for (int i = 0; i < 4; ++i) { idle = engine.vocalTune().waitIdle (20000) && idle; engine.vocalTune().tick (false); }   // as the engine's tick would
                return idle;
            };
            const auto listed = cmd ("{\"op\":\"tune.list\",\"name\":\"2026-12-28 Tune night\"}");
            const bool lists = fine (listed) && listed["answer"].size() == 1 && listed["answer"][0]["socket"].toString() == "6"
                               && ! fine (cmd ("{\"op\":\"tune.list\",\"name\":\"../Recordings\"}"));
            const bool refuses = ! fine (cmd ("{\"op\":\"tune.keep\"}")) && ! (bool) api.state()["tune"]["open"];
            const bool opens = fine (cmd ("{\"op\":\"tune.open\",\"name\":\"2026-12-28 Tune night\",\"file\":\"01 Vocal (raw for soundcheck).wav\"}"))
                               && ! fine (cmd ("{\"op\":\"tune.open\",\"name\":\"2026-12-28 Tune night\",\"file\":\"../x.wav\"}"))
                               && settled() && (bool) api.state()["tune"]["open"] && (bool) api.state()["tune"]["ready"];
            const bool sets = fine (cmd ("{\"op\":\"tune.set\",\"key\":\"reach\",\"value\":40}")) && settled()
                              && (double) api.state()["tune"]["set"]["reach"] == 40.0
                              && fine (cmd ("{\"op\":\"tune.set\",\"key\":\"s2on\",\"value\":false}")) && ! (bool) api.state()["tune"]["set"]["stages"][1]["on"];
            settled();
            const auto picture = cmd ("{\"op\":\"tune.lines\",\"from\":0,\"to\":2,\"n\":50}");
            const bool draws = fine (picture) && picture["answer"]["sung"].size() == 50;
            const bool here = fine (cmd ("{\"op\":\"tune.here\"}")) && fine (cmd ("{\"op\":\"tune.orig\",\"on\":true}")) && fine (cmd ("{\"op\":\"tune.loop\",\"from\":0.5,\"to\":1.5}"));
            const bool closes = fine (cmd ("{\"op\":\"tune.close\"}")) && ! (bool) api.state()["tune"]["open"] && ! api.live().hasProperty ("tune");
            check (lists && refuses && opens && sets && draws && here && closes,
                   "remote: Tune vocal lists a recording's raw files, opens one, takes its settings, draws its pitch and closes, and refuses a path or an order with nothing open ("
                     + juce::String ((int) lists) + juce::String ((int) refuses) + juce::String ((int) opens) + juce::String ((int) sets) + juce::String ((int) draws)
                     + juce::String ((int) here) + juce::String ((int) closes) + ")");
        }

        Mixer::recordingFolderOverride = juce::File();


        sameShape (api.state(), demo["state"], {});
        check (demo["songs"].size() > 0 && demo["songs"].size() == demo["state"]["songs"].size() && missing.isEmpty(),
               "remote demo: the demo's copy of the rig has every part the real state has" + (missing.isEmpty() ? juce::String() : " (missing: " + missing.joinIntoString (", ") + ")"));

        // The master chain on the screens (Tom, 28 Dec 2026: the Remaster picture showed three blocks of thirteen, because the demo's
        // copy was an older build's). The state names every block of the chain, each with its description, in the order they work
        // (a whole order: every block once); a changed order is the order the state gives; and the demo holds the very same row.
        {
            const auto recNow = [&] { return api.state()["mixer"]["rec"]; };
            const auto rec = recNow();
            const auto types = api.state()["types"];
            bool whole = rec["chain"].isArray() && rec["chain"].size() == numRecBlocks && rec["order"].isArray() && rec["order"].size() == numRecBlocks;
            juce::StringArray lacking;

            for (int i = 0; i < numRecBlocks && whole; ++i)
            {
                const auto type = rec["chain"][i]["type"].toString();
                if (! types.hasProperty (type)) lacking.add (type);
                if (! demo["state"]["types"].hasProperty (type)) lacking.add ("demo " + type);
                whole = (int) rec["order"][i] == recRunOrder[(size_t) i] && demo["state"]["mixer"]["rec"]["chain"][i]["type"].toString() == type;
                int times = 0;
                for (int j = 0; j < numRecBlocks; ++j) times += (int) rec["order"][j] == i ? 1 : 0;
                whole = whole && times == 1;
            }

            // Tom's own order: the last block first.
            juce::String moved = "[" + juce::String (recRunOrder[numRecBlocks - 1]);
            for (int i = 0; i + 1 < numRecBlocks; ++i) moved << "," << recRunOrder[(size_t) i];
            moved << "]";
            const bool set = fine (cmd ("{\"op\":\"rec.set\",\"key\":\"order\",\"value\":" + moved + "}"));
            const auto after = recNow();
            bool followed = set && after["order"].size() == numRecBlocks && (int) after["order"][0] == recRunOrder[numRecBlocks - 1] && after["chain"].size() == numRecBlocks;
            for (int i = 0; i + 1 < numRecBlocks && followed; ++i) followed = (int) after["order"][i + 1] == recRunOrder[(size_t) i];
            juce::String back = "[";
            for (int i = 0; i < numRecBlocks; ++i) back << (i ? "," : "") << recRunOrder[(size_t) i];
            cmd ("{\"op\":\"rec.set\",\"key\":\"order\",\"value\":" + back + "]}");
            check (whole && lacking.isEmpty() && followed,
                   juce::String ("remote: the screens are told every block of the master chain (") + juce::String (numRecBlocks) + "), each with its description, in the order they work, a changed order is the order they are told, and the demo holds the same row"
                     + " (" + (whole ? "" : "whole ") + (followed ? "" : "order ") + lacking.joinIntoString (" ") + ")");
        }
    }

    root.deleteRecursively();
}

} // namespace gigrig
