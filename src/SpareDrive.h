#pragma once

#include <juce_core/juce_core.h>

#include <functional>

namespace gigrig
{

/** The spare drive (built 6 Dec 2026, docs/spare-drive.md): a second drive inside the rig computer that holds a whole
    copy of the system as it was when Tom last pressed Mark as good. Starting the computer from it goes back to that day.

    All the copying is done by linux/spare-drive.sh, as root, outside the app. This class only READS the small text files
    that script leaves (so the Rig screen, the health list and the report can say how things stand) and, when asked,
    starts the script's copy through one fixed command. No screen in here; checked by src/SpareDriveSelfTest.cpp
    (part "spare").

    Off until the script's "setup" has been run on the rig: with no set-up file this reads nothing else, starts nothing,
    and the page shows no card. There is no spare drive on Windows or a Mac.

    The words read here ("spare serial =", "marked:", "build:", "step:", "why:" ...) and the file names are written by
    the script and are on Tom's disk: never rename them, only add. */
class SpareDrive
{
public:
    /** Where the script leaves its files. The self-test points these at a folder of its own. */
    struct Places
    {
        juce::File conf;            // /etc/gigrig-spare/spare-drive.conf: there = set up
        juce::File confDir;         // /etc/gigrig-spare: "This is the spare drive.txt" and "Not finished.txt" live here on the spare
        juce::File stateDir;        // /var/lib/gigrig-spare: "Last good.txt", "Copying.txt", "Not finished.txt"
        juce::File helper;          // /usr/local/sbin/gigrig-spare-drive: the script's root-owned copy
        juce::File drivesById;      // /dev/disk/by-id: a drive that is in the computer has a name here with its serial in it
        juce::File proc;            // /proc
        juce::File bootId;          // /proc/sys/kernel/random/boot_id
        juce::File currentBuild;    // ~/gigrig/current (a link to the build in use)
        juce::File log;             // ~/gigrig/logs/spare-drive.log: what the last copy the app started said
        juce::File memory;          // the settings folder's spare-drive.txt: how long the build in use has run here (for the reminder).
                                    // Unset, nothing is kept. Its words are on Tom's disk: never rename, only add.
    };

    static Places realPlaces();

    enum class Is
    {
        notSetUp,       // no set-up file: nothing shown, nothing done
        ready,          // set up, nothing marked as good yet
        good,           // the spare holds a finished copy
        copying,        // a copy is running now
        unfinished,     // the last copy did not finish: the spare can not be relied on
        missing,        // set up, but the drive is not in the computer
        onSpare,        // the computer was started from the spare (a finished copy)
        onBadSpare      // the computer was started from a spare whose copy never finished
    };

    struct Status
    {
        Is is = Is::notSetUp;
        juce::String model;             // the spare drive's own name
        juce::String build;             // the build the spare holds
        juce::String running;           // the build in use now
        juce::int64 markedAtMs = 0;     // when it was last marked as good; 0: never
        int tookSeconds = 0;            // how long the last copy took
        juce::String step;              // while copying: where it is up to
        juce::String text;              // the whole thing in a sentence or two, for the card, the health list and the report
        bool canMark = false;           // Mark as good would be let through now
        juce::String remind;            // the reminder to mark as good (Tom, 6 Dec 2026); empty: none. Filled by status(), never by read()
        double hoursOnBuild = 0.0;      // how long the build in use has run on this computer, as far as the app has counted
    };

    explicit SpareDrive (Places p = realPlaces()) : places (std::move (p)) {}

    /** How things stand, read from the script's files (never more often than once a second: this is asked for ten times a second). */
    Status status (juce::int64 nowMs);

    /** The same, read afresh from these places. */
    static Status read (const Places&, juce::int64 nowMs);

    /** Mark as good: starts the script's copy. Returns why not, or nothing when it was started. Refused while recording or
        while a virtual soundcheck plays (a drive hard at work can make the sound click), while a copy runs, when nothing is
        set up and when the computer is running from the spare. */
    juce::String markGood (juce::int64 nowMs, bool recording, bool soundchecking);

    /** Why the copy the app asked for did not start or did not finish (empty: no trouble). */
    juce::String trouble() const                    { return lastTrouble; }

    juce::String reportText (juce::int64 nowMs);

    /** Starts the copy; the self-test puts a counter here instead. The real one runs one fixed command and nothing the
        page sent is ever part of it. Returns false when it could not be started at all. */
    std::function<bool()> launch;

    /** The reminder (Tom, 6 Dec 2026): once the build in use has run this long here and the spare holds another build (or
        nothing), or once the spare's copy is this old, the card and the health line say it is time to mark as good. It only
        ever says so: nothing is copied by itself. */
    static constexpr double remindAfterHours = 3.0;
    static constexpr int remindAfterDays = 30;

    /** The reminder for this state, this long on the build in use. Empty: none. */
    static juce::String reminderFor (const Status&, double hoursOnBuild, juce::int64 nowMs);

    /** Writes the running time kept so far (the app does at its close; it is also written every five minutes). */
    void saveMemory();

    /** How long after Mark as good a copy must have shown itself before "it did not start" is said. */
    static constexpr int startWaitMs = 8000;

private:
    bool launchForReal() const;
    void countRunning (const Status&, juce::int64 nowMs);

    Places places;
    Status cached;
    juce::int64 cachedAtMs = 0;
    juce::int64 askedAtMs = 0;      // when Mark as good was last pressed here; 0: not waiting on one
    bool sawItCopying = false;
    juce::String lastTrouble;
    juce::String countedBuild;      // the build the running time below belongs to
    double countedSeconds = 0.0;
    juce::int64 lastCountMs = 0, lastSavedMs = 0;
};

} // namespace gigrig
