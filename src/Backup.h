#pragma once

#include "RecordingLibrary.h"

#include <atomic>
#include <functional>
#include <vector>

namespace gigrig
{

/** Tom's safety net (built 3 Dec 2026, docs/backup.md): one press copies his songs, presets, mixer set-ups and the
    app's settings to a USB drive (or to this computer), and one press puts a backup back.

    A backup is a folder "GigRig backups/<date and time>" on the drive with two folders inside: "Documents" (what is in
    Documents/GigRig, less the big folders listed in skippedFolders) and "Settings" (the app's own settings files). The
    file "About this backup.txt" is written last, so a folder without it is a backup that did not finish and is never
    offered. Every file is read back from the drive and compared.

    Putting a backup back is done in two steps, so nothing the app is using is written over while it runs:
      1. restore() copies the backup into the settings folder's "Restore pending" and checks it ("Ready.txt" last).
      2. At the next start, before anything reads a setting, applyPending() first keeps what is there now as the
         backup "Before restore <date>" on this computer, then puts each file in place (each one written whole or not
         at all, so a power cut can never leave half a file), then removes "Restore pending". A power cut part way
         through simply does it again at the next start.
    Files that are not in the backup are left alone: a song made after the backup stays.

    The names of the folders and files here are on Tom's disk and his USB drives: never rename them, only add.
    Copying runs on a background thread. No audio thread comes near any of this. */
class Backup final : private juce::Thread
{
public:
    struct Info
    {
        juce::String name;              // the folder's name: "2026-12-03 21-15-00", or "Before restore ..."
        int files = 0;
        juce::int64 bytes = 0;
        juce::String made;              // "3 Dec 2026 at 21:15"
        juce::String build;             // the build that made it
        juce::int64 madeMs = 0;         // when, for sorting and the health list
        juce::String computer;          // the computer it was made on (empty in backups from before 3 Dec 2026)
    };

    struct Place
    {
        juce::String name;              // a drive's name, or thisComputer
        double freeGb = 0.0;
        std::vector<Info> backups;      // newest first
    };

    struct Progress
    {
        bool running = false;
        double done = 0.0;              // 0..1
        juce::String now;
        juce::String result;            // what the last backup or restore came to (empty until one has finished)
        bool failed = false;
    };

    Backup();
    ~Backup() override;

    /** Documents/GigRig, the app's settings folder, the USB drives, and why nothing may be copied just now. The
        self-test points them somewhere else. */
    std::function<juce::File()> documents, settings;
    std::function<std::vector<RecordingLibrary::Drive>()> drives;
    std::function<juce::String()> copyBlocked;
    /** This computer's name: a backup made on another computer does not bring back machineSettings(). */
    std::function<juce::String()> computerName { [] { return juce::SystemStats::getComputerName(); } };
    juce::String buildName { GIGRIG_BUILD_LABEL };

    static juce::File defaultDocuments();
    static juce::File defaultSettings();

    /** Everywhere a backup can go or come from: each USB drive, then this computer. Reads the drives: not for a fast timer. */
    std::vector<Place> places() const;

    /** Starts a backup to a drive (or thisComputer). Returns an error, or empty. */
    juce::String make (const juce::String& placeName);
    /** Starts copying a backup into "Restore pending"; it is put in place at the next start. Returns an error, or empty. */
    juce::String restore (const juce::String& placeName, const juce::String& backupName);
    /** Forgets a restore that has not been put in place yet. */
    juce::String cancelRestore();
    /** The backup waiting for the next start, or empty. */
    juce::String pendingName() const;

    void cancel();
    Progress progress() const;
    bool waitFor (int milliseconds);

    /** At the start, before anything reads a setting (Main.cpp). Puts a waiting restore in place. Says what it did (for the
        report and the screen), or empty when nothing was waiting. */
    static juce::String applyPending (const juce::File& documents, const juce::File& settings, const juce::String& build);
    /** What applyPending said at this start. */
    static inline juce::String atStart;

    /** The finished backups in one folder, newest first. */
    static std::vector<Info> backupsIn (const juce::File& folder);

    /** When the newest backup was made anywhere the rig can see, or a null time (the health list's "Backup" line). */
    juce::Time newest() const;

    juce::String reportText() const;

    /** Folders in Documents/GigRig that are not backed up: big, and kept some other way (recordings copy to USB from the
        Recordings tab, break music and captures are Tom's own files). */
    static juce::StringArray skippedFolders();
    /** Settings files never put back: the carry lock (a restore must never lock the rig). */
    static juce::StringArray skippedSettings();
    /** Settings files that belong to one computer (its sound device and its own timing). Backed up, but only put back
        on the computer that made the backup: a laptop's backup put onto the rig keeps the rig's own. */
    static juce::StringArray machineSettings();

    static constexpr const char* thisComputer = "This computer";
    static constexpr const char* driveFolder = "GigRig backups";
    static constexpr const char* localFolder = "Backups";               // in Documents/GigRig
    static constexpr const char* aboutFile = "About this backup.txt";
    static constexpr const char* pendingFolder = "Restore pending";     // in the settings folder
    static constexpr const char* readyFile = "Ready.txt";
    static constexpr const char* keptFile = "Kept before.txt";

private:
    void run() override;
    juce::File placeRoot (const juce::String& placeName, double* freeGb = nullptr) const;
    static juce::Array<juce::File> filesToSave (const juce::File& documents, const juce::File& settings, juce::StringArray& relative);
    bool copyChecked (const juce::File& from, const juce::File& to, juce::String& error);

    struct Job { juce::File from, to; };
    std::vector<Job> jobs;              // set before the thread starts
    juce::File jobFolder, jobMarker;
    juce::String jobMarkerText, jobDone;
    juce::int64 totalBytes = 0;
    std::atomic<juce::int64> doneBytes { 0 };
    std::atomic<bool> running { false };

    mutable juce::CriticalSection textLock;
    juce::String nowText, resultText;
    bool resultFailed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Backup)
};

/** Closes the app and opens it again (Main.cpp): on the rig its launcher opens it, elsewhere a new copy is started that
    waits for this window to close. Message thread. */
void restartTheApp();

} // namespace gigrig
