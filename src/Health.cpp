#include "Health.h"
#include "InputPatch.h"
#include "HealthLog.h"

namespace gigrig
{

namespace health
{
    std::vector<Line> lines (const Inputs& in)
    {
        std::vector<Line> all;
        const auto add = [&all] (const char* id, Level level, const char* label, const juce::String& text) { all.push_back ({ id, level, label, text }); };

        if (! in.audioOpen)
            add ("audio", bad, "Audio", "No audio device open.");
        else
        {
            const auto what = in.device + ", " + juce::String (in.rate / 1000.0, in.rate == std::floor (in.rate / 1000.0) * 1000.0 ? 0 : 1) + " kHz, " + juce::String (in.buffer) + " samples";

            // The W1, 14 Dec 2026: the red SOUND LOST chip was up while this line still said all was well. The chip wins.
            if (in.soundLost >= 0)
                add ("audio", bad, "Audio", what + ". Sound lost: the interface takes only " + juce::String (in.soundLost)
                                            + "% of the sound it should. Choose a bigger buffer on the Audio tab.");
            else if (in.buffer > 128)
                add ("audio", check, "Audio", what + ". Big buffer: feels late.");
            else if (in.rate < 88000.0)
                add ("audio", check, "Audio", what + ". Rig is set for 96 kHz.");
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
                    quiet.add (name + " (" + inputs::label (k.socket) + ")");
                else if (k.held >= hotLevel)
                    hot.add (name + " (" + inputs::label (k.socket) + ")");
            }

            if (in.sockets.empty())
                add ("inputs", check, "In", "No input in use.");
            else if (quiet.isEmpty() && hot.isEmpty())
                add ("inputs", good, "In", (names.size() == 1 ? juce::String ("Heard: ") : "All " + juce::String (names.size()) + " heard: ") + names.joinIntoString (", ") + ".");
            else
                add ("inputs", check, "In",
                     (quiet.isEmpty() ? juce::String() : "Not heard: " + quiet.joinIntoString (", ") + ".")
                     + (quiet.isEmpty() || hot.isEmpty() ? "" : " ")
                     + (hot.isEmpty() ? juce::String() : "Clipped: " + hot.joinIntoString (", ") + "."));

            if (in.song.isEmpty())
                add ("song", check, "Song", "No song loaded.");
            else if (! in.songProblems.isEmpty())
                add ("song", check, "Song", "\"" + in.song + "\": " + in.songProblems[0]
                     + (in.songProblems.size() > 1 ? " +" + juce::String (in.songProblems.size() - 1) + " more (Songs)." : juce::String()));
            else
                add ("song", good, "Song", "\"" + in.song + "\"");
        }

        const int pct = juce::roundToInt (in.dspPeak * 100.0);
        const int hotPct = juce::roundToInt (HealthLog::hotLoad * 100.0);
        // 8 Dec 2026: a block close to its limit now and then is the computer (Windows moving the work to a slow core), not the
        // effects, and one of them must not read "take an effect out" for the rest of the night. Red only when it keeps coming.
        // 19 Dec 2026 (Tom): red from 175% (HealthLog::hotLoad), amber from 100%; was 85% and 60%, which every heavy song reached.
        const bool stray = pct >= hotPct && in.dspHotSeconds >= 0 && dspStray (in.dspHotSeconds, in.runSeconds);
        add ("dsp", pct >= hotPct && ! stray ? bad : pct >= 100 ? check : good, "DSP",
             "Peak " + juce::String (pct) + "%."
                 + (stray ? " " + juce::String (in.dspHotSeconds == 1 ? "1 hot moment" : juce::String (in.dspHotSeconds) + " hot moments")
                                + ": the computer, not the effects."
                    : pct >= hotPct ? " Near clicking: take an effect out." : ""));

        add ("late", in.lateBlocks >= 10 ? bad : in.lateBlocks > 0 ? check : good, "Late",
             in.lateBlocks == 0 ? juce::String ("None since start.")
                                : juce::String (in.lateBlocks) + " since start.");

        // The health history (4 Dec 2026, docs/health-warning.md): the last 7 days against the 30 before.
        if (in.trend.isNotEmpty())
            add ("trend", in.trendRising ? check : good, "Trend", in.trend);

        // The RC-600 is named only while one is plugged in (Tom, 14 Dec 2026: it will never be gigged with the new rig;
        // docs/handover.md, "The RC-600 is hidden").
        if (in.rc600 || in.board)
            add ("pedal", good, "Pedal", juce::String (in.board && in.rc600 ? "Board and RC-600 heard." : in.board ? "Board heard." : "RC-600 heard."));
        else
            add ("pedal", check, "Pedal", "No board heard: screens only.");

        if (in.freeGb >= 0.0)
            add ("disk", in.freeGb < 5.0 ? bad : in.freeGb < 20.0 ? check : good, "Disk",
                 juce::String (in.freeGb, in.freeGb < 10.0 ? 1 : 0) + " GB free." + (in.freeGb < 5.0 ? " Clear old recordings." : ""));

        if (in.newestBackupMs <= 0)
            add ("backup", check, "Backup", "None. Plug in a USB stick: Back up now.");
        else
        {
            const auto days = (int) ((in.nowMs - in.newestBackupMs) / (24LL * 60 * 60 * 1000));
            add ("backup", days > 7 ? check : good, "Backup",
                 days <= 0 ? juce::String ("Today.") : juce::String (days) + (days == 1 ? " day ago." : " days ago.")
                 + (days > 7 ? " Back up now." : ""));
        }

        if (in.restorePending.isNotEmpty())
            add ("restore", check, "Restore", "\"" + in.restorePending + "\" waiting: Restart now.");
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

        // Internet from the phone (docs/rig-wifi.md, "Internet from the phone"): only while a phone is plugged in.
        if (in.phone.isNotEmpty())
            add ("phone", in.phoneLevel, "Phone", in.phone);

        if (in.locked)
            add ("lock", info, "Lock", "Locked. ENC 1 + ENC 6, 2 s, unlocks.");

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
