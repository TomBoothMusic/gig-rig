#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace gigrig
{

/** The health list on the Rig screen (built 3 Dec 2026, docs/remote.md, "Rig"): one line per thing that has to be right
    before a gig, each green, amber or red, worked out from what the rig already knows. No screen and no disk in here:
    RemoteApi fills Inputs and the page draws the lines. Checked by src/BackupSelfTest.cpp (part "backup"). The ids are
    read by the page: never rename them, only add. */
namespace health
{
    enum Level { good = 0, check = 1, bad = 2, info = 3 };

    struct Line
    {
        juce::String id;        // "audio", "inputs", "song", "dsp", "late", "pedal", "disk", "backup", "restore", "lock", "notes", "recover", "trend", "spare", "wifi", "phone"
        Level level = good;
        juce::String label;     // a short label: Audio, In, Song, DSP, Late, Pedal, Disk, Backup, Restore, Lock
        juce::String text;      // in words
    };

    /** An input socket in use (a mixer channel that is on, or an effects chain that is on, with the mixer off), and the
        loudest it has been since the app started or since the start-up check's Check again (AudioEngine::inputHeld). */
    struct Socket
    {
        int socket = 0;                     // 0-based
        juce::String name;
        float held = 0.0f;                  // 0..1
    };

    /** Heard: the loudest moment reached -50 dBFS. Hot: it touched full scale (the interface's gain is too high). */
    constexpr float heardLevel = 0.00316f, hotLevel = 0.99f;

    struct Inputs
    {
        bool audioOpen = false;
        juce::String device;
        double rate = 0.0;
        int buffer = 0;
        int soundLost = -1;                 // while the SOUND LOST chip is up: the share of the sound taken, in percent; -1: not up
        double dspPeak = 0.0;               // 0..1, the busiest block so far
        int dspHotSeconds = -1;             // seconds this run in which a block used HealthLog::hotLoad (175%) or more (-1 = not known: the peak alone decides)
        int runSeconds = 0;                 // seconds this run with a device open
        int lateBlocks = 0;                 // since the app started
        bool rc600 = false, board = false;
        double freeGb = -1.0;               // where recordings go; below 0: unknown
        juce::int64 newestBackupMs = 0;     // 0: none found
        juce::int64 nowMs = 0;
        juce::String restoreAtStart;        // what Backup::applyPending said at this start
        juce::String restorePending;        // a backup waiting for the next start
        bool locked = false;
        std::vector<Socket> sockets;        // the start-up check (3 Dec 2026): every socket in use, in socket order
        juce::String song;                  // the loaded song's name; empty: none
        juce::StringArray songProblems;     // what went wrong loading it (a preset not found ...)
        juce::String cameBack;              // crash recovery: what came back at this start (empty: an ordinary start)
        juce::String recoverTrouble;        // crash recovery: why loops are not being kept (empty: fine)
        juce::String trend;                 // the health history's sentence (src/HealthLog.h); empty: no line
        bool trendRising = false;           // trouble is coming more often than before
        juce::String spare;                 // the spare drive in a sentence (src/SpareDrive.h); empty: not set up, no line
        Level spareLevel = info;
        juce::String wifi;                  // the rig's own Wi-Fi in a sentence (src/RigWifi.h); empty: not set up, no line
        Level wifiLevel = info;
        juce::String phone;                 // internet from the phone over USB (src/RigWifi.h); empty: no phone, no line
        Level phoneLevel = info;
    };

    std::vector<Line> lines (const Inputs&);
    Level worst (const std::vector<Line>&);

    /** Blocks near their limit that come now and then are the computer, not the effects (8 Dec 2026): fewer than three
        such seconds this run, or fewer than one for every two minutes with a device open. */
    inline bool dspStray (int hotSeconds, int runSeconds) noexcept    { return hotSeconds < 3 || hotSeconds * 120 <= runSeconds; }
    juce::String reportText (const std::vector<Line>&);
}

/** Tom's notes for a later Claude (Tom, 2 Dec 2026): a box on the Rig screen whose words are kept in
    Documents/GigRig/Notes for Claude.txt (on Tom's disk: never rename it), backed up with the songs, and put at the top of
    the report so they arrive with it. */
namespace rignotes
{
    juce::File file();
    /** Set, the notes are kept here instead (the self-test does). */
    inline juce::File fileOverride;
    juce::String load();
    bool save (const juce::String& text);
    constexpr int maxLength = 20000;
}

} // namespace gigrig
