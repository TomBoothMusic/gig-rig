#include "Backup.h"
#include "Health.h"
#include "HealthLog.h"
#include "SlowBlockWatch.h"
#include "effects/Chain.h"
#include "effects/Registry.h"

#include <functional>

// Checks for the safety net and the health list (3 Dec 2026, docs/backup.md), run by the automatic builds. Everything
// happens in a folder of its own under the computer's temporary folder, standing in for Documents/GigRig, the settings
// folder and a USB stick: Tom's own files are never touched.

namespace gigrig
{

namespace
{
    void write (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }
}

void runBackupSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig backup check " + juce::String (juce::Random::getSystemRandom().nextInt (1000000)));
    base.deleteRecursively();
    const auto docs = base.getChildFile ("Documents GigRig"), sets = base.getChildFile ("Settings"), stick = base.getChildFile ("USB stick");
    stick.createDirectory();

    write (docs.getChildFile ("Songs/Wagon Wheel.txt"), "song one\n");
    write (docs.getChildFile ("Effect presets/Electric Base 1.txt"), "preset\n");
    write (docs.getChildFile ("Mixer/Acts/Duo.txt"), "act\n");
    write (docs.getChildFile ("Recordings/2026-12-01 20-00-00/main.wav"), "big recording");
    write (docs.getChildFile ("Break music/mix.wav"), "big mix");
    write (sets.getChildFile ("mixer.txt"), "mixer on\n");
    write (sets.getChildFile ("lock.txt"), "locked = 0\n");

    Backup b;
    b.documents = [docs] { return docs; };
    b.settings = [sets] { return sets; };
    b.drives = [stick] { return std::vector<RecordingLibrary::Drive> { { "STICK", stick, 8.0 } }; };
    juce::String blocked;
    b.copyBlocked = [&blocked] { return blocked; };

    // ---- where backups can go ----
    {
        const auto places = b.places();
        check (places.size() == 2 && places[0].name == "STICK" && places[1].name == Backup::thisComputer,
               "backup: the USB stick is offered first, then this computer");
        check (b.make ("NOT THERE").contains ("no drive"), "backup: a drive that is not plugged in is refused in words");
        blocked = "Stop the recording first.";
        check (b.make ("STICK") == blocked, "backup: refused while a recording or soundcheck is using the drive");
        blocked = {};
    }

    // ---- making one ----
    const auto made = b.make ("STICK");
    check (made.isEmpty() && b.waitFor (10000), "backup: a backup to the stick starts and finishes");
    const auto onStick = b.places()[0].backups;
    check (onStick.size() == 1 && ! b.progress().failed && b.progress().result.startsWith ("Backed up 4 files"),
           "backup: it is listed on the stick, with 4 files (songs, presets, mixer, settings: no recordings, break music or lock)");

    juce::String backupName;

    if (onStick.size() == 1)
    {
        backupName = onStick[0].name;
        const auto folder = stick.getChildFile (Backup::driveFolder).getChildFile (backupName);
        check (folder.getChildFile ("Documents/Songs/Wagon Wheel.txt").loadFileAsString().trim() == "song one"
               && folder.getChildFile ("Documents/Mixer/Acts/Duo.txt").existsAsFile()
               && folder.getChildFile ("Settings/mixer.txt").existsAsFile(),
               "backup: songs, mixer set-ups and settings are in it, in the same folders");
        check (! folder.getChildFile ("Documents/Recordings").exists() && ! folder.getChildFile ("Documents/Break music").exists()
               && ! folder.getChildFile ("Settings/lock.txt").exists(),
               "backup: recordings, break music and the carry lock are left out");
        check (onStick[0].madeMs > 0 && onStick[0].build.isNotEmpty(), "backup: it says when it was made and by which build");
        check (b.newest().toMilliseconds() == onStick[0].madeMs, "backup: the newest backup is found for the health list");
    }

    // ---- an unfinished backup is never offered ----
    write (stick.getChildFile (Backup::driveFolder).getChildFile ("2026-12-01 10-00-00/Documents/Songs/half.txt"), "half");
    check (b.places()[0].backups.size() == 1, "backup: a folder without its About file (a backup that did not finish) is not offered");

    // ---- putting it back ----
    write (docs.getChildFile ("Songs/Wagon Wheel.txt"), "song one, changed after the backup\n");
    write (docs.getChildFile ("Songs/New song.txt"), "made after the backup\n");
    write (sets.getChildFile ("mixer.txt"), "mixer off\n");
    write (sets.getChildFile ("lock.txt"), "locked = 1\n");

    check (b.restore ("STICK", "../nowhere").isNotEmpty() && b.restore ("STICK", "no such").isNotEmpty(), "restore: a backup that is not there is refused");
    check (b.restore ("STICK", backupName).isEmpty() && b.waitFor (10000) && ! b.progress().failed, "restore: the backup is read and checked");
    check (b.pendingName() == backupName, "restore: it waits for the next start");
    check (docs.getChildFile ("Songs/Wagon Wheel.txt").loadFileAsString().contains ("changed"), "restore: nothing in use is written over before the next start");

    const auto said = Backup::applyPending (docs, sets, "test");
    check (said.startsWith ("Put back the backup \"" + backupName + "\""), "restore: at the start it is put in place: " + said);
    check (docs.getChildFile ("Songs/Wagon Wheel.txt").loadFileAsString().trim() == "song one" && sets.getChildFile ("mixer.txt").loadFileAsString().trim() == "mixer on",
           "restore: songs and settings are back as they were in the backup");
    check (docs.getChildFile ("Songs/New song.txt").existsAsFile(), "restore: a song made after the backup is left alone");
    check (sets.getChildFile ("lock.txt").loadFileAsString().trim() == "locked = 1", "restore: the carry lock's file is never put back");
    check (! sets.getChildFile (Backup::pendingFolder).exists() && b.pendingName().isEmpty(), "restore: nothing is left waiting afterwards");

    const auto local = Backup::backupsIn (docs.getChildFile (Backup::localFolder));
    check (local.size() == 1 && local[0].name.startsWith ("Before restore"), "restore: what was there before is kept on this computer first");
    check (docs.getChildFile (Backup::localFolder).getChildFile (local.empty() ? juce::String() : local[0].name).getChildFile ("Documents/Songs/Wagon Wheel.txt")
               .loadFileAsString().contains ("changed"),
           "restore: the kept copy holds the songs as they were just before");
    check (b.newest().toMilliseconds() == (onStick.empty() ? 0 : onStick[0].madeMs), "restore: a 'Before restore' copy does not count as a backup for the health list");
    check (Backup::applyPending (docs, sets, "test").isEmpty(), "restore: a second start with nothing waiting does nothing");

    // ---- a restore that was still being read when the app closed is thrown away, not half put back ----
    write (sets.getChildFile (Backup::pendingFolder).getChildFile ("Documents/Songs/Wagon Wheel.txt"), "half read");
    check (Backup::applyPending (docs, sets, "test").isEmpty() && ! sets.getChildFile (Backup::pendingFolder).exists()
               && docs.getChildFile ("Songs/Wagon Wheel.txt").loadFileAsString().trim() == "song one",
           "restore: one that never finished reading is thrown away and changes nothing");

    // ---- a power cut after the copy was kept but before everything was put back: the next start finishes the job ----
    check (b.restore ("STICK", backupName).isEmpty() && b.waitFor (10000), "restore: a second restore is read");
    write (sets.getChildFile (Backup::pendingFolder).getChildFile (Backup::keptFile), "Before restore earlier\n");
    const auto keptBefore = Backup::backupsIn (docs.getChildFile (Backup::localFolder)).size();
    check (Backup::applyPending (docs, sets, "test").contains ("Before restore earlier")
               && Backup::backupsIn (docs.getChildFile (Backup::localFolder)).size() == keptBefore,
           "restore: after a power cut part way through it finishes without keeping the half-done state again");

    // ---- a backup from another computer keeps this computer's sound device and timing ----
    {
        write (sets.getChildFile ("audio-settings.txt"), "device = the laptop's\n");
        check (b.make ("STICK").isEmpty() && b.waitFor (10000), "other computer: a backup with the sound device in it");
        const auto newest = b.places()[0].backups.front();
        check (newest.computer == juce::SystemStats::getComputerName(), "other computer: the backup says which computer made it");
        write (sets.getChildFile ("audio-settings.txt"), "device = the rig's\n");
        b.computerName = [] { return juce::String ("the rig"); };
        check (b.restore ("STICK", newest.name).isEmpty() && b.waitFor (10000) && b.progress().result.contains ("another computer"),
               "other computer: putting it back on another computer says so");
        Backup::applyPending (docs, sets, "test");
        check (sets.getChildFile ("audio-settings.txt").loadFileAsString().trim() == "device = the rig's"
                   && sets.getChildFile ("mixer.txt").loadFileAsString().trim() == "mixer on",
               "other computer: everything else comes back, but the rig keeps its own sound device");
        b.computerName = [] { return juce::SystemStats::getComputerName(); };
        check (b.restore ("STICK", newest.name).isEmpty() && b.waitFor (10000) && ! b.progress().result.contains ("another computer"),
               "other computer: on the computer that made it, the sound device comes back too");
        Backup::applyPending (docs, sets, "test");
        check (sets.getChildFile ("audio-settings.txt").loadFileAsString().trim() == "device = the laptop's",
               "other computer: ... and is put back");
    }

    // ---- cancelling ----
    check (b.restore ("STICK", backupName).isEmpty() && b.waitFor (10000) && b.cancelRestore().isEmpty() && b.pendingName().isEmpty(),
           "restore: one that is waiting can be forgotten");

    // ---- a backup to this computer ----
    check (b.make (Backup::thisComputer).isEmpty() && b.waitFor (10000) && ! b.progress().failed, "backup: one to this computer works too");
    check (! docs.getChildFile (Backup::localFolder).getChildFile (b.places().back().backups.empty() ? juce::String() : b.places().back().backups.front().name)
                 .getChildFile ("Documents").getChildFile (Backup::localFolder).exists(),
           "backup: a backup never holds the backups folder itself");

    base.deleteRecursively();

    // ---- the health list ----
    {
        health::Inputs in;
        in.audioOpen = true; in.device = "CQ12T"; in.rate = 96000.0; in.buffer = 64; in.dspPeak = 0.3; in.rc600 = true; in.freeGb = 200.0;
        in.nowMs = (juce::int64) 1000 * 24 * 60 * 60 * 1000; in.newestBackupMs = in.nowMs - 60 * 1000;
        in.sockets = { { 0, "Vox 1", 0.2f }, { 2, "Elec", 0.5f } };
        in.song = "Dirty Slap";
        auto lines = health::lines (in);
        check (health::worst (lines) == health::good, "health: a rig with everything right is all green");
        check (lines.size() == 8 && lines[0].id == "audio" && lines[0].text == "CQ12T, 96 kHz, 64 samples.", "health: eight lines, the audio line in words");
        check (lines[1].id == "inputs" && lines[1].label == "In" && lines[1].text == "All 2 heard: Vox 1, Elec." && lines[2].id == "song" && lines[2].text == "\"Dirty Slap\"",
               "start-up check: the In and Song lines come straight after Audio, in words");

        const auto levelOf = [] (const health::Inputs& i, const char* id)
        {
            for (const auto& l : health::lines (i))
                if (l.id == id)
                    return (int) l.level;
            return -1;
        };

        auto x = in; x.audioOpen = false;
        check (levelOf (x, "audio") == health::bad && health::worst (health::lines (x)) == health::bad, "health: no audio device is red");
        x = in; x.buffer = 256;
        check (levelOf (x, "audio") == health::check, "health: a big buffer is amber");
        x = in; x.soundLost = 66;
        check (levelOf (x, "audio") == health::bad && health::lines (x)[0].text.contains ("66%") && health::worst (health::lines (x)) == health::bad,
               "health: while the SOUND LOST chip is up the Audio line is red and says how much (the W1, 14 Dec 2026)");
        x.buffer = 256;
        check (levelOf (x, "audio") == health::bad, "health: sound lost is red even with a big buffer (red wins over amber)");
        x = in; x.dspPeak = 0.9;
        const bool ninetyGood = levelOf (x, "dsp") == health::good;
        x.dspPeak = 1.2;
        check (ninetyGood && levelOf (x, "dsp") == health::check, "health: DSP at 90% is fine and at 120% amber (19 Dec 2026, Tom: late blocks matter, not a busy block)");
        x.dspPeak = 1.8;
        check (levelOf (x, "dsp") == health::bad, "health: DSP at 180% is red");
        x.dspHotSeconds = 2; x.runSeconds = 900;
        const bool strayAmber = levelOf (x, "dsp") == health::check;
        x.dspHotSeconds = 20;
        const bool manyRed = levelOf (x, "dsp") == health::bad;
        x.dspHotSeconds = 1; x.runSeconds = 5;
        check (strayAmber && manyRed && levelOf (x, "dsp") == health::check,
               "health: a block near its limit now and then is amber and says it is the computer; when it keeps coming it is red");
        x = in; x.lateBlocks = 3;
        check (levelOf (x, "late") == health::check, "health: a few late blocks are amber");
        x.lateBlocks = 12;
        check (levelOf (x, "late") == health::bad, "health: many late blocks are red");
        x = in; x.rc600 = false;
        check (levelOf (x, "pedal") == health::check, "health: no pedal and no board is amber");
        {
            bool named = false;
            for (const auto& l : health::lines (x))
                named = named || l.text.contains ("RC-600");
            check (! named, "health: with no RC-600 plugged in, no line names it (Tom, 14 Dec 2026)");
        }
        x.board = true;
        check (levelOf (x, "pedal") == health::good, "health: the board alone is enough");
        x = in; x.freeGb = 3.0;
        check (levelOf (x, "disk") == health::bad, "health: under 5 GB free is red");
        x = in; x.newestBackupMs = 0;
        check (levelOf (x, "backup") == health::check, "health: no backup is amber");
        x.newestBackupMs = in.nowMs - (juce::int64) 9 * 24 * 60 * 60 * 1000;
        check (levelOf (x, "backup") == health::check, "health: a backup 9 days old is amber");
        x = in; x.restorePending = "2026-12-03 10-00-00";
        check (levelOf (x, "restore") == health::check, "health: a restore waiting for a restart is amber");
        x = in; x.restoreAtStart = "Put back the backup \"a\" (4 files).";
        check (levelOf (x, "restore") == health::info && health::worst (health::lines (x)) == health::good, "health: a restore done at the start is a note, not a fault");
        x = in; x.locked = true;
        check (levelOf (x, "lock") == health::info, "health: the carry lock shows as a note");
        check (health::reportText (lines).contains ("OK    Audio: CQ12T"), "health: the report lists each line");

        // ---- the start-up check's lines (3 Dec 2026) ----
        x = in; x.sockets[1].held = 0.001f;         // -60 dBFS: only noise
        check (levelOf (x, "inputs") == health::check && health::lines (x)[1].text.startsWith ("Not heard: Elec (In 3)."), "start-up check: a socket in use that has heard only noise is amber, by name and socket");
        x.sockets[1].held = health::heardLevel;
        check (levelOf (x, "inputs") == health::good, "start-up check: -50 dBFS counts as heard");
        x.sockets[0].held = 1.0f;
        check (levelOf (x, "inputs") == health::check && health::lines (x)[1].text.contains ("Clipped: Vox 1 (in 1)."), "start-up check: a socket that touched full scale is amber");
        x = in; x.sockets.clear();
        check (levelOf (x, "inputs") == health::check, "start-up check: no socket in use is amber");
        x = in; x.song = {};
        check (levelOf (x, "song") == health::check, "start-up check: no song loaded is amber");
        x = in; x.songProblems = { "The preset \"Gone\" is not in the Effect presets folder.", "Another." };
        check (levelOf (x, "song") == health::check && health::lines (x)[2].text.contains ("\"Gone\"") && health::lines (x)[2].text.endsWith ("+1 more (Songs)."),
               "start-up check: a song that loaded with a problem is amber and says the first problem");

        // ---- the Trend line (4 Dec 2026): only there when the history has something to say ----
        check (! juce::JSON::toString (juce::var (health::reportText (health::lines (in)))).contains ("Trend") && health::lines (in).size() == lines.size(), "health history: no Trend line until the history has something to say");
        x = in; x.trend = "Last 7 days: no dropouts in 9.0 hours of running.";
        check (levelOf (x, "trend") == health::good && health::lines (x).size() == lines.size() + 1, "health history: a quiet week is a green Trend line");
        x.trendRising = true;
        check (levelOf (x, "trend") == health::check, "health history: trouble coming more often is an amber Trend line");
    }

    // ---- the health warning and its history (4 Dec 2026, docs/health-warning.md) ----
    {
        const auto noon = juce::Time (2026, 11, 4, 12, 0).toMilliseconds();        // 4 Dec 2026, midday on this computer
        const auto dayMs = 24LL * 60 * 60 * 1000;
        HealthLog log;
        HealthLog::Now n;
        n.open = true; n.dropouts = 0; n.load = 0.3;
        auto t = noon;
        const auto run = [&] (int seconds) { for (int i = 0; i < seconds; ++i) { t += 1000; log.feed (t, n); } };

        log.noteStart (t, false);
        log.feed (t, n);
        run (600);
        check (log.warning (t).level == 0 && log.days (5).size() == 1 && log.days (5)[0].seconds == 600 && log.days (5)[0].trouble() == 0 && log.days (5)[0].peak == 30 && log.days (5)[0].starts == 1,
               "health warning: ten clean minutes are ten minutes in today's line, with no warning");

        n.late = 1;
        run (1);
        auto w = log.warning (t);
        check (w.level == 2 && w.label == "DROPOUT" && w.text.contains ("came late") && log.days (1)[0].late == 1 && log.troubleThisRun() == 1 && log.unsavedTrouble(),
               "health warning: one late block shows the red DROPOUT chip at once and is counted");
        run (HealthLog::warnSeconds - 2);
        check (log.warning (t).level == 2, "health warning: the chip stays for half a minute");
        run (3);
        check (log.warning (t).level == 0 && log.days (1)[0].late == 1, "health warning: then it goes by itself, and the count stays");
        check (log.troubleAtStart() == 0 && log.reportText (t).contains ("First 30 s of sound this run: 0 dropouts, 0 blocks over time, 0 seconds close to overload: a clean start."),
               "health history: trouble after the first half-minute is not counted as the start's, and a clean start says so in the report");
        {
            HealthLog early;
            HealthLog::Now e;
            e.open = true; e.dropouts = 0; e.load = 0.3;
            auto at = noon;
            early.noteStart (at, false);
            early.feed (at, e);
            for (int i = 0; i < 15; ++i) { at += 1000; e.over += 2; e.load = i < 3 ? 1.8 : 0.3; early.feed (at, e); }
            check (early.reportText (at).contains ("(still counting)"), "health history: the start's count says it is still counting in its first half-minute");
            for (int i = 0; i < 60; ++i) { at += 1000; early.feed (at, e); }
            check (early.troubleAtStart() == 33 && early.reportText (at).contains ("30 blocks over time, 3 seconds close to overload: not clean."),
                   "health history: slow blocks in the first seconds after a start (the W1 before its tuning step ran) are counted and the start called not clean");
        }

        n.dropouts = 2;
        run (1);
        check (log.warning (t).level == 2 && log.warning (t).text.contains ("driver") && log.days (1)[0].dropouts == 2, "health warning: dropouts the driver counts are trouble too");
        run (40);

        n.load = 1.81;
        run (1);
        n.load = 0.4;
        run (1);
        w = log.warning (t);
        check (w.level == 1 && w.label == "DSP 181%" && log.days (1)[0].hot == 1 && log.days (1)[0].peak == 181 && log.hotThisRun() == 1,
               "health warning: a block at 181% of its time shows the amber DSP chip and counts one second close to overload");
        n.load = 1.74;
        run (40);
        check (log.warning (t).level == 0 && log.days (1)[0].hot == 1,
               "health warning: 174% is not a warning (19 Dec 2026: the W1's soak had hundreds up to 146% and no late block)");

        // slow blocks back to back add up (19 Dec 2026, Tom): three at 125% in a row are as far behind as one at 175%
        n.load = 1.25; n.behind = 0.75; n.run = 3;
        run (1);
        n.load = 0.4; n.behind = 0.0; n.run = 0;
        run (1);
        w = log.warning (t);
        check (w.level == 1 && w.label == "DSP x3" && w.text.contains ("3 blocks in a row") && w.text.contains ("125%") && log.days (1)[0].hot == 2,
               "health warning: slow blocks in a row that leave the sound thread three quarters of a block behind show the amber chip, saying how many");
        n.load = 1.25; n.behind = 0.5; n.run = 2;
        run (1);
        n.load = 0.4; n.behind = 0.0; n.run = 0;
        run (40);
        check (log.warning (t).level == 0 && log.days (1)[0].hot == 2, "health warning: two at 125% in a row (half a block behind) are not a warning");

        // Counters that go back to nothing (Reset counts, a device opened again) are a new count, never trouble.
        const auto before = log.days (1)[0];
        n.late = 0; n.dropouts = 0;
        run (2);
        n.late = 0; n.open = false;
        run (5);
        n.open = true; n.late = 7;       // what a device counted while it was opening is not carried in
        run (1);
        check (log.days (1)[0].trouble() == before.trouble() && log.warning (t).level == 0 && log.days (1)[0].seconds <= before.seconds + 2,
               "health warning: a reset count or a device opened again is never taken as trouble, and time with no device open is not counted");

        // The short-changed link (11 Dec 2026): the device asking for fewer samples than its rate calls for is sound lost.
        {
            HealthLog link;
            HealthLog::Now s;
            s.open = true; s.dropouts = 0; s.load = 0.2; s.rate = 96000.0; s.samples = 0;
            auto at = noon;
            const auto play = [&] (int seconds, double share) { for (int i = 0; i < seconds; ++i) { at += 1000; s.samples += (juce::int64) (96000.0 * share); link.feed (at, s); } };

            link.feed (at, s);
            play (60, 1.0);
            play (20, 0.97);
            check (link.warning (at).level == 0 && link.shortThisRun() == 0, "health warning: a link that delivers all its sound (or within a few percent, the clocks differ) gives no warning");
            play (3, 0.66);
            play (30, 1.0);
            check (link.warning (at).level == 0 && link.shortThisRun() == 0, "health warning: three thin seconds (a device settling) are not taken as sound lost");
            play (9, 0.66);
            const auto lost = link.warning (at);
            check (lost.level == 2 && lost.label == "SOUND LOST" && lost.text.contains ("66%") && lost.text.contains ("bigger") && link.shortThisRun() >= 1 && link.reportText (at).contains ("TOO LITTLE"),
                   "health warning: a link delivering two thirds of its sound shows the red SOUND LOST chip within ten seconds and says so in the report");
            check (link.soundLostPercent (at) == 66, "health warning: while SOUND LOST is up the Rig screen's Audio line is told how much was taken");
            play (HealthLog::warnSeconds + 10, 1.0);
            check (link.warning (at).level == 0 && link.soundLostPercent (at) == -1, "health warning: with the link whole again the chip goes by itself, and the Audio line with it");
            const int seen = link.shortThisRun();
            s.open = false; play (5, 0.0); s.open = true; s.rate = 48000.0; s.samples = 0; link.feed (at += 1000, s);
            for (int i = 0; i < 20; ++i) { at += 1000; s.samples += 48000; link.feed (at, s); }
            check (link.shortThisRun() == seen && link.warning (at).level == 0, "health warning: a device closed and opened again at another rate is not sound lost");
        }

        log.showSample (t);
        check (log.warning (t).label == "TEST" && log.warning (t + 11000).level == 0 && log.days (1)[0].trouble() == before.trouble(), "health warning: Test the warning shows the chip for ten seconds and counts nothing");

        // ---- the file: every word comes back, and a later build's extra words are stepped over ----
        const auto file = base.getChildFile ("health-log.txt");
        check (log.save (file) && ! log.unsaved(), "health history: saved");
        HealthLog again;
        check (again.load (file) && again.toText() == log.toText() && again.days (1)[0].late == 1 && again.days (1)[0].dropouts == 2 && again.days (1)[0].peak == 181,
               "health history: read back from the drive, every figure is as it was written");
        again.fromText ("# words\nday = 2026-12-02 / seconds 3600 / late 2 / something new 9\nrubbish\nday = 2026-12-01 / seconds 60\n");
        check (again.days (5).size() == 2 && again.days (5)[0].date == "2026-12-02" && again.days (5)[0].late == 2 && again.days (5)[1].seconds == 60,
               "health history: a file with words this build does not know still reads, newest day first");

        // ---- the trend: the last 7 days against the 30 before ----
        const auto dayLine = [&] (int daysAgo, int seconds, int late, int hot, int crashes = 0)
        {
            return "day = " + HealthLog::dateOf (noon - daysAgo * dayMs) + " / seconds " + juce::String (seconds) + " / late " + juce::String (late)
                 + " / hot " + juce::String (hot) + " / crashes " + juce::String (crashes) + "\n";
        };
        HealthLog h;
        check (h.trend (noon).text.isEmpty(), "health history: with nothing run yet there is nothing to say");
        h.fromText (dayLine (20, 4 * 3600, 0, 0) + dayLine (12, 4 * 3600, 1, 0) + dayLine (2, 3 * 3600, 0, 0) + dayLine (0, 3600, 0, 0));
        auto tr = h.trend (noon);
        check (! tr.rising && tr.text.startsWith ("Last 7 days: no dropouts in 4.0 hours of running.") && tr.text.contains ("The 30 days before: 1 dropout in 8.0 hours."),
               "health history: a clean week after a month with one dropout is said in one sentence and is not a worry");
        h.fromText (dayLine (20, 20 * 3600, 1, 0) + dayLine (2, 3 * 3600, 2, 0) + dayLine (0, 3600, 2, 0));
        tr = h.trend (noon);
        check (tr.rising && tr.text.contains ("4 dropouts in 4.0 hours") && tr.text.contains ("More often than before"), "health history: four dropouts in a week after one in a month is flagged as more often than before");
        h.fromText (dayLine (20, 4 * 3600, 4, 0) + dayLine (1, 4 * 3600, 4, 0));
        check (! h.trend (noon).rising, "health history: the same rate as before is not flagged");
        h.fromText (dayLine (20, 4 * 3600, 0, 1) + dayLine (1, 4 * 3600, 0, 30));
        check (h.trend (noon).rising && h.trend (noon).text.contains ("30 seconds close to overload"), "health history: many more seconds close to overload than before is flagged");
        h.fromText (dayLine (1, 2 * 3600, 3, 0));
        check (h.trend (noon).rising && h.trend (noon).text.contains ("Nothing earlier to compare with"), "health history: three dropouts in a first week is worth a look, with nothing earlier to compare");
        h.fromText (dayLine (1, 2 * 3600, 1, 2));
        check (! h.trend (noon).rising, "health history: one dropout in a first week is only counted");
        h.fromText (dayLine (40, 9 * 3600, 9, 9));
        check (h.trend (noon).text.isEmpty(), "health history: days more than 37 days back are left out of the sentence");
        h.fromText (dayLine (3, 3600, 0, 0, 1) + dayLine (0, 3600, 0, 0, 1));
        check (h.trend (noon).rising && h.trend (noon).text.contains ("2 crashes"), "health history: two crashes in a week are flagged");

        HealthLog starts;
        starts.noteStart (noon, true);
        starts.noteStart (noon + dayMs, false);
        check (starts.days (5).size() == 2 && starts.days (5)[1].crashes == 1 && starts.days (5)[0].crashes == 0 && starts.days (5)[0].starts == 1,
               "health history: each start is counted on its own day, and a come-back after a crash is counted as a crash");
        check (h.reportText (noon).contains ("HEALTH HISTORY") && log.reportText (t).contains ("late blocks 1, driver dropouts 2"), "health history: the report lists the days");
        check (Backup::machineSettings().contains (HealthLog::fileName) && Backup::machineSettings().contains ("clock.txt"),
               "health history: its file and the clock's belong to one computer, so a backup from the laptop never brings them to the rig");

        // ---- what a slow block looked like (9 Dec 2026, the W1's spikes; `SlowBlockWatch.h`) ----
        {
            using W = SlowBlockWatch;
            W::Row r;
            r.wallMs = 2.4; r.workedMs = 2.35; r.core = 5; r.coreBefore = 5;
            check (W::flagsFor (r, 1.333) == 0, "slow blocks: a block that was simply long has none of the marks");
            r.speedStart = 0.3f;
            check (W::flagsFor (r, 1.333) == W::slowCpu, "slow blocks: the processor at a third of its speed is marked as running slowly");
            r.speedStart = 1.0f; r.coreBefore = 11; r.pushed = 1; r.waited = 2; r.faults = 3; r.workedMs = 0.4;
            check (W::flagsFor (r, 1.333) == (W::moved | W::pushedAside | W::waitedFor | W::fetched | W::held),
                   "slow blocks: moved, pushed aside, waited, fetched memory and held up are each marked");
            r.coreBefore = -1; r.pushed = r.waited = r.faults = 0; r.workedMs = 2.2;
            check (W::flagsFor (r, 1.333) == 0, "slow blocks: the first block has no core before it, so it is not called moved, and a small gap is not held up");

            W::Row rows[W::numWorst];
            int count = 0;

            for (double ms : { 3.0, 9.0, 1.0, 5.0, 7.0, 2.0, 8.0, 0.5, 6.0 })
            {
                W::Row x;
                x.wallMs = ms;
                W::keepWorst (rows, count, x);
            }

            check (count == W::numWorst && rows[0].wallMs == 9.0 && rows[1].wallMs == 8.0 && rows[2].wallMs == 7.0 && rows[3].wallMs == 6.0
                     && rows[4].wallMs == 5.0 && rows[5].wallMs == 3.0, "slow blocks: the six longest are kept, longest first");

            W live;
            live.begin();
            live.end (0.001, 0.0005, 1.0);
            live.begin();
            live.end (0.001, 0.003, 2.0);
            const auto sum = live.summary();
           #if JUCE_LINUX
            check (sum.supported && sum.blocks == 2 && sum.slow == 1 && sum.worstCount == 1 && sum.worst[0].loadPercent > 299.0 && sum.worst[0].loadPercent < 301.0
                     && sum.meanSpeed > 0.0 && sum.meanSpeed <= 1.0 && sum.bestSumNs > 0.0,
                   "slow blocks: on Linux every block is counted, a block over its time is kept, and the processor's speed is measured");
            live.reset();
            live.begin();
            live.end (0.001, 0.0005, 3.0);
            check (live.summary().blocks == 1 && live.summary().slow == 0, "slow blocks: a reset starts the count afresh");
            check (! live.oneCoreWanted() && CpuAwake::state() == 0, "slow blocks: both speed switches are off until they are asked for");
           #else
            check (! sum.supported && sum.blocks == 0 && CpuAwake::hold (true) == 0 && SlowBlockWatch::coreToUse() == -1,
                   "slow blocks: off Linux the watch and both switches do nothing");
           #endif
            check (Backup::machineSettings().contains ("audio-tuning.txt"), "slow blocks: the two switches belong to one computer, so a backup from the laptop never brings them to the rig");
        }

        // ---- where a slow block's time went (17 Dec 2026, the W1's last small spikes; `effects/BlockLaps.h`) ----
        {
            using W = SlowBlockWatch;

            float ms[6]    { 0.10f, 0.50f, 0.02f, 0.30f, 0.05f, 0.20f };
            float usual[6] { 0.10f, 0.10f, 0.03f, 0.05f, 0.01f, 0.19f };
            W::Row::Hot hot[W::Row::numHot];
            W::hottest (ms, usual, 6, hot);
            check (hot[0].piece == 1 && hot[1].piece == 3 && hot[2].piece == 4 && hot[0].ms == 0.50f && hot[0].usualMs == 0.10f,
                   "where the time went: the pieces furthest over their usual time are named, furthest first");
            W::hottest (usual, usual, 6, hot);
            check (hot[0].piece == -1 && hot[1].piece == -1, "where the time went: a block with every piece at its usual time names none");

            W::Row row;
            row.wallMs = 0.9; row.usualTotalMs = 0.3f;
            row.hot[0] = { 7, 0.5f, 0.1f };
            check (W::chiefPiece (row) == 7, "where the time went: a piece that took half or more of a block's extra time is the one that explains it");
            row.hot[0] = { 7, 0.3f, 0.1f };
            check (W::chiefPiece (row) == -1 && W::chiefPiece (W::Row()) == -1, "where the time went: extra time spread over several pieces is put down to no one piece");

            BlockLaps off;
            off.start();
            off.mark (BlockLaps::looper);
            { const BlockLaps::Scope sc { &off, BlockLaps::mixRest, BlockLaps::mixFx }; }
            bool untouched = true;
            for (const float v : off.ms) untouched = untouched && v == 0.0f;
            check (untouched, "where the time went: switched off, the stopwatch keeps nothing");

            // The stopwatch round a row of effects: every effect gets a lap, and the sound is the same to the last bit.
            fx::ChainModel model;
            for (size_t i = 0; i < 3 && i < fx::effectTypes().size(); ++i)
            {
                fx::SlotModel sl;
                sl.type = fx::effectTypes()[i].id;
                model.slots.push_back (sl);
            }

            fx::Chain plain, timed;
            BlockLaps laps;
            laps.on = true;
            timed.setLaps (&laps, BlockLaps::chainSlot + BlockLaps::slotsTimed, BlockLaps::rackRest);
            bool same = true, everyEffect = true, nowhereElse = true;

            for (auto* c : { &plain, &timed })
            {
                c->prepare (96000.0, 64);
                c->setModel (model);
            }

            std::uint32_t seed = 12345u;
            for (int block = 0; block < 400; ++block)
            {
                float a[64], b[64];
                for (int i = 0; i < 64; ++i)
                {
                    seed = seed * 1664525u + 1013904223u;
                    a[i] = b[i] = 0.2f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
                }

                laps.start();
                plain.process (a, 64);
                timed.process (b, 64);
                same = same && std::memcmp (a, b, sizeof (a)) == 0;

                if (block > 300)      // past the fade from no row to this one
                    for (int i = 0; i < BlockLaps::count; ++i)
                    {
                        const bool its = i >= BlockLaps::chainSlot + BlockLaps::slotsTimed && i < BlockLaps::chainSlot + BlockLaps::slotsTimed + (int) model.slots.size();
                        everyEffect = everyEffect && (! its || laps.ms[i] > 0.0f);
                        nowhereElse = nowhereElse && (its || laps.ms[i] == 0.0f);
                    }
            }

            check (same, "where the time went: a chain that is being timed sends exactly the samples of one that is not");
            check (model.slots.size() == 3 && everyEffect && nowhereElse, "where the time went: each effect of a chain has its own lap, and no other piece is given its time");

           #if JUCE_LINUX
            W live;
            BlockLaps seen;
            seen.on = true;

            for (int block = 0; block < 50; ++block)
            {
                live.begin();
                seen.start();
                seen.ms[BlockLaps::looper] = 0.05f;
                seen.ms[BlockLaps::mixFx + 1] = 0.10f;
                live.end (0.001, 0.0003, 1.0 + block, &seen);
            }

            live.begin();
            seen.start();
            seen.ms[BlockLaps::looper] = 0.05f;
            seen.ms[BlockLaps::mixFx + 1] = 1.50f;
            live.end (0.001, 0.0017, 60.0, &seen);
            live.begin();
            seen.start();
            seen.ms[BlockLaps::looper] = 0.50f;
            seen.ms[BlockLaps::mixFx + 1] = 0.60f;
            seen.ms[BlockLaps::strip] = 0.45f;
            live.end (0.001, 0.0018, 61.0, &seen);
            const auto found = live.summary();
            check (found.lapped && found.slow == 2 && found.slowIn[BlockLaps::mixFx + 1] == 1 && found.slowSpread == 1
                     && found.worst[1].hot[0].piece == BlockLaps::mixFx + 1 && std::abs (found.worst[1].hot[0].usualMs - 0.10f) < 0.001f
                     && std::abs (found.worst[1].usualTotalMs - 0.30f) < 0.001f,
                   "where the time went: a slow block names the piece that ran long against what that piece usually takes, and one spread over several is counted apart");
            check (std::abs (found.usualMs[BlockLaps::looper] - 0.05f) < 0.001f && std::abs (found.usualMs[BlockLaps::rest] - 0.15f) < 0.001f,
                   "where the time went: a slow block never moves the usual times, and what no piece claims is counted as everything else");
           #endif
        }

        // ---- the clock (4 Dec 2026): the computer's time, shifted by hand, the shift remembered ----
        rigclock::fileOverride = base.getChildFile ("clock.txt");
        const auto plain = rigclock::minutesNow (noon);
        check (rigclock::shiftMinutes() == 0 && plain == 12 * 60 && rigclock::text (plain) == "12:00 pm" && rigclock::text (0) == "12:00 am" && rigclock::text (19 * 60 + 5) == "7:05 pm" && rigclock::text (9 * 60 + 42) == "9:42 am",
               "clock: with no shift it is the computer's own time, written as 7:05 pm");
        check (rigclock::setShift (-60) && rigclock::shiftMinutes() == -60 && rigclock::minutesNow (noon) == 11 * 60 && rigclock::fileOverride.loadFileAsString().contains ("shift minutes = -60"),
               "clock: an hour back (daylight saving) is one step, and is remembered in clock.txt");
        check (rigclock::setShift (13 * 60) && rigclock::minutesNow (noon) == 60, "clock: a shift past midnight wraps to the next day's time");
        check (rigclock::setShift (5000) && rigclock::shiftMinutes() == rigclock::maxShift, "clock: the shift stops at 14 hours");
        check (rigclock::setShift (0) && ! rigclock::fileOverride.existsAsFile() && rigclock::shiftMinutes() == 0, "clock: back to the computer's time removes the file");
        rigclock::fileOverride = juce::File();
    }

    base.deleteRecursively();
}

} // namespace gigrig
