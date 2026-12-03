#include "Backup.h"
#include "Health.h"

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
        check (lines[1].id == "inputs" && lines[1].label == "In" && lines[1].text == "All 2 heard: Vox 1, Elec." && lines[2].id == "song" && lines[2].text == "\"Dirty Slap\" is loaded.",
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
        x = in; x.dspPeak = 0.7;
        check (levelOf (x, "dsp") == health::check, "health: DSP at 70% is amber");
        x.dspPeak = 0.9;
        check (levelOf (x, "dsp") == health::bad, "health: DSP at 90% is red");
        x = in; x.lateBlocks = 3;
        check (levelOf (x, "late") == health::check, "health: a few late blocks are amber");
        x.lateBlocks = 12;
        check (levelOf (x, "late") == health::bad, "health: many late blocks are red");
        x = in; x.rc600 = false;
        check (levelOf (x, "pedal") == health::check, "health: no pedal and no board is amber");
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
        check (levelOf (x, "inputs") == health::check && health::lines (x)[1].text.startsWith ("Not heard yet: Elec (in 3)."), "start-up check: a socket in use that has heard only noise is amber, by name and socket");
        x.sockets[1].held = health::heardLevel;
        check (levelOf (x, "inputs") == health::good, "start-up check: -50 dBFS counts as heard");
        x.sockets[0].held = 1.0f;
        check (levelOf (x, "inputs") == health::check && health::lines (x)[1].text.contains ("Hit full scale: Vox 1 (in 1). Turn its gain down."), "start-up check: a socket that touched full scale is amber");
        x = in; x.sockets.clear();
        check (levelOf (x, "inputs") == health::check, "start-up check: no socket in use is amber");
        x = in; x.song = {};
        check (levelOf (x, "song") == health::check, "start-up check: no song loaded is amber");
        x = in; x.songProblems = { "The preset \"Gone\" is not in the Effect presets folder.", "Another." };
        check (levelOf (x, "song") == health::check && health::lines (x)[2].text.contains ("\"Gone\"") && health::lines (x)[2].text.endsWith ("And 1 more on the Songs screen."),
               "start-up check: a song that loaded with a problem is amber and says the first problem");
    }
}

} // namespace gigrig
