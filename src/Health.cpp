#include "Health.h"
#include "InputPatch.h"

namespace gigrig
{

namespace health
{
    std::vector<Line> lines (const Inputs& in)
    {
        std::vector<Line> all;
        const auto add = [&all] (const char* id, Level level, const char* label, const juce::String& text) { all.push_back ({ id, level, label, text }); };

        if (! in.audioOpen)
            add ("audio", bad, "Audio", "No audio device is open, so nothing can be heard or looped.");
        else
        {
            const auto what = in.device + ", " + juce::String (in.rate / 1000.0, in.rate == std::floor (in.rate / 1000.0) * 1000.0 ? 0 : 1) + " kHz, " + juce::String (in.buffer) + " samples";

            // The W1, 14 Dec 2026: the red SOUND LOST chip was up while this line still said all was well. The chip wins.
            if (in.soundLost >= 0)
                add ("audio", bad, "Audio", what + ". Sound lost: the interface takes only " + juce::String (in.soundLost)
                                            + "% of the sound it should. Choose a bigger buffer on the Audio tab.");
            else if (in.buffer > 128)
                add ("audio", check, "Audio", what + ". The buffer is big, so playing will feel late.");
            else if (in.rate < 88000.0)
                add ("audio", check, "Audio", what + ". The rig is set up for 96 kHz.");
            else
                add ("audio", good, "Audio", what + ".");
        }

        // ---- the start-up check's two lines (3 Dec 2026): something heard on every socket in use, and a song loaded ----
        {
            juce::StringArray quiet, hot, names;

            for (const auto& k : in.sockets)
            {
                const auto name = (k.name.isNotEmpty() ? k.name : inputs::label (k.socket, "Input"));
                names.add (name);

                if (k.held < heardLevel)
                    quiet.add (name + " (in " + juce::String (k.socket + 1) + ")");
                else if (k.held >= hotLevel)
                    hot.add (name + " (in " + juce::String (k.socket + 1) + ")");
            }

            if (in.sockets.empty())
                add ("inputs", check, "In", "No input in use: switch on a mixer channel or an effects chain.");
            else if (quiet.isEmpty() && hot.isEmpty())
                add ("inputs", good, "In", (names.size() == 1 ? juce::String ("Heard: ") : "All " + juce::String (names.size()) + " heard: ") + names.joinIntoString (", ") + ".");
            else
                add ("inputs", check, "In",
                     (quiet.isEmpty() ? juce::String() : "Not heard yet: " + quiet.joinIntoString (", ") + ". Play or speak into each.")
                     + (quiet.isEmpty() || hot.isEmpty() ? "" : " ")
                     + (hot.isEmpty() ? juce::String() : "Hit full scale: " + hot.joinIntoString (", ") + ". Turn its gain down."));

            if (in.song.isEmpty())
                add ("song", check, "Song", "No song loaded. Load the first song of the set.");
            else if (! in.songProblems.isEmpty())
                add ("song", check, "Song", "\"" + in.song + "\": " + in.songProblems[0]
                     + (in.songProblems.size() > 1 ? " And " + juce::String (in.songProblems.size() - 1) + " more on the Songs screen." : juce::String()));
            else
                add ("song", good, "Song", "\"" + in.song + "\" is loaded.");
        }

        const int pct = juce::roundToInt (in.dspPeak * 100.0);
        // 8 Dec 2026: a block close to its limit now and then is the computer (Windows moving the work to a slow core), not the
        // effects, and one of them must not read "take an effect out" for the rest of the night. Red only when it keeps coming.
        const bool stray = pct >= 85 && in.dspHotSeconds >= 0 && dspStray (in.dspHotSeconds, in.runSeconds);
        add ("dsp", pct >= 85 && ! stray ? bad : pct >= 60 ? check : good, "DSP",
             "The busiest block so far used " + juce::String (pct) + "% of its time."
                 + (stray ? " Only " + juce::String (in.dspHotSeconds == 1 ? "one moment" : juce::String (in.dspHotSeconds) + " moments")
                                + " near the limit since the app started: now and then is the computer, not the effects."
                    : pct >= 85 ? " Close to clicking, and it keeps coming: take an effect out." : pct >= 60 ? " Some room left." : ""));

        add ("late", in.lateBlocks >= 10 ? bad : in.lateBlocks > 0 ? check : good, "Late",
             in.lateBlocks == 0 ? juce::String ("No late blocks since the app started.")
                                : juce::String (in.lateBlocks) + (in.lateBlocks == 1 ? " late block" : " late blocks") + " since the app started (each one can be a click).");

        // The health history (4 Dec 2026, docs/health-warning.md): the last 7 days against the 30 before.
        if (in.trend.isNotEmpty())
            add ("trend", in.trendRising ? check : good, "Trend", in.trend);

        // The RC-600 is named only while one is plugged in (Tom, 14 Dec 2026: it will never be gigged with the new rig;
        // docs/handover.md, "The RC-600 is hidden").
        if (in.rc600 || in.board)
            add ("pedal", good, "Pedal", juce::String (in.board && in.rc600 ? "The board and the RC-600 are both heard." : in.board ? "The board is heard." : "The RC-600 is connected."));
        else
            add ("pedal", check, "Pedal", "No board heard: only the screens work the looper.");

        if (in.freeGb >= 0.0)
            add ("disk", in.freeGb < 5.0 ? bad : in.freeGb < 20.0 ? check : good, "Disk",
                 juce::String (in.freeGb, in.freeGb < 10.0 ? 1 : 0) + " GB free for recordings." + (in.freeGb < 5.0 ? " A long recording will not fit: clear old ones." : ""));

        if (in.newestBackupMs <= 0)
            add ("backup", check, "Backup", "No backup found. Plug in a USB stick and press Back up now.");
        else
        {
            const auto days = (int) ((in.nowMs - in.newestBackupMs) / (24LL * 60 * 60 * 1000));
            add ("backup", days > 7 ? check : good, "Backup",
                 days <= 0 ? juce::String ("Backed up today.") : "Last backed up " + juce::String (days) + (days == 1 ? " day ago." : " days ago.")
                 + (days > 7 ? " Plug in a USB stick and press Back up now." : ""));
        }

        if (in.restorePending.isNotEmpty())
            add ("restore", check, "Restore", "The backup \"" + in.restorePending + "\" is waiting to be put back: press Restart now.");
        else if (in.restoreAtStart.isNotEmpty())
            add ("restore", in.restoreAtStart.startsWith ("Put back") ? info : bad, "Restore", in.restoreAtStart);

        // Crash recovery (docs/crash-recovery.md): what came back at this start, and a drive that will not take the loops.
        if (in.recoverTrouble.isNotEmpty())
            add ("recover", check, "Recover", in.recoverTrouble);
        else if (in.cameBack.isNotEmpty())
            add ("recover", info, "Recover", in.cameBack);

        // The spare drive (docs/spare-drive.md): only there once one is set up on this computer.
        if (in.spare.isNotEmpty())
            add ("spare", in.spareLevel, "Spare", in.spare);

        // The rig's own Wi-Fi (docs/rig-wifi.md): only there once linux/rig-wifi.sh has set it up on this computer.
        if (in.wifi.isNotEmpty())
            add ("wifi", in.wifiLevel, "Wi-Fi", in.wifi);

        if (in.locked)
            add ("lock", info, "Lock", "The controls are locked (ENC 1 and ENC 6 for 2 seconds unlocks).");

        return all;
    }

    Level worst (const std::vector<Line>& all)
    {
        Level w = good;

        for (const auto& l : all)
            if (l.level != info && l.level > w)
                w = l.level;

        return w;
    }

    juce::String reportText (const std::vector<Line>& all)
    {
        static const char* words[] = { "OK   ", "CHECK", "BAD  ", "NOTE " };
        juce::String t;
        t << "HEALTH (the Rig screen's list)\n";

        for (const auto& l : all)
            t << "  " << words[(int) l.level] << " " << l.label << ": " << l.text << "\n";

        return t;
    }
}

namespace rignotes
{
    juce::File file()
    {
        if (fileOverride != juce::File())
            return fileOverride;

        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Notes for Claude.txt");
    }

    juce::String load()
    {
        return file().existsAsFile() ? file().loadFileAsString() : juce::String();
    }

    bool save (const juce::String& text)
    {
        const auto t = text.substring (0, maxLength);

        if (t.trim().isEmpty())
            return ! file().existsAsFile() || file().deleteFile();

        return file().getParentDirectory().createDirectory() && file().replaceWithText (t);
    }
}

} // namespace gigrig
