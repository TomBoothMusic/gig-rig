#pragma once

#include <juce_core/juce_core.h>

namespace gigrig
{

/** The upload to Google Drive (29 Dec 2026, Tom: "once I'm on my own Wi-Fi", masters and client copies only;
    docs/drive-upload.md is the guide).

    All the uploading is linux/drive-upload.sh, run every ten minutes by a timer of the desktop's own log-in, outside the
    app. The app does two small things only, both here:

      - It says whether now is a bad time, in one file the script reads, "rig-busy.txt" in the app's settings folder:
            busy: none            (or: recording, soundcheck, master, tune, client copy, gig mode)
            at: <seconds since 1970>
        written on the message thread when the word changes and once a minute (so a stale file means the app is gone or
        hung, and the script then waits). Its words are read by the script: never rename them, only add.
      - It reads the script's own state file (~/gigrig/drive-upload/state.txt) for the report's "DRIVE UPLOAD:" line.

    Nothing here touches the network, Google, a password or a token, and nothing is started. */
namespace drive
{
    /** What the rig is doing that must not share the computer with an upload, as the busy file's word ("none" = nothing). */
    struct Doing
    {
        bool recording = false, soundcheck = false, master = false, tune = false, clientCopy = false, gig = false;
    };
    juce::String busyWord (const Doing&);

    /** The busy file's text. */
    juce::String busyText (const juce::String& word, juce::int64 secondsNow);

    /** Writes the busy file when the word changed or a minute has passed. Message thread. */
    class BusyFile
    {
    public:
        /** The file. Empty (as in the self-test's engines) writes nothing: only the app's own window sets it, so a
            self-test run beside the app (linux/update.sh) can never tell the script "none" while the app records. */
        juce::File file;
        static juce::File defaultFile();

        /** Returns true when it wrote. */
        bool update (const juce::String& word, juce::int64 secondsNow);
        juce::String lastWord() const       { return last; }

    private:
        juce::String last;
        juce::int64 lastAt = 0;
    };

    /** The report's line from the script's state file (one line, nothing at all when the script was never set up). */
    juce::String reportText (const juce::File& stateFile);
    juce::String reportTextHere();
}

} // namespace gigrig
