#include "SpareDrive.h"
#include "Launch.h"

#include <cmath>

namespace gigrig
{

namespace
{
    // "key: value" (the script's state files) or "key = value" (its set-up file).
    juce::String valueOf (const juce::File& f, const juce::String& key, const char* mark)
    {
        if (! f.existsAsFile())
            return {};

        juce::StringArray lines;
        lines.addLines (f.loadFileAsString());

        for (const auto& l : lines)
            if (l.startsWith (key) && l.substring (key.length()).trimStart().startsWith (mark))
                return l.fromFirstOccurrenceOf (mark, false, false).trim();

        return {};
    }

    juce::String ago (juce::int64 thenMs, juce::int64 nowMs)
    {
        if (thenMs <= 0)
            return {};

        const auto then = juce::Time (thenMs), now = juce::Time (nowMs);
        const auto days = (int) ((nowMs - thenMs) / (24LL * 60 * 60 * 1000));

        if (days <= 0 && then.getDayOfYear() == now.getDayOfYear())
            return "today";

        return days <= 1 ? juce::String ("yesterday") : juce::String (days) + " days ago";
    }
}

SpareDrive::Places SpareDrive::realPlaces()
{
    Places p;
   #if JUCE_LINUX
    p.conf = juce::File ("/etc/gigrig-spare/spare-drive.conf");
    p.confDir = juce::File ("/etc/gigrig-spare");
    p.stateDir = juce::File ("/var/lib/gigrig-spare");
    p.helper = juce::File ("/usr/local/sbin/gigrig-spare-drive");
    p.drivesById = juce::File ("/dev/disk/by-id");
    p.proc = juce::File ("/proc");
    p.bootId = juce::File ("/proc/sys/kernel/random/boot_id");
    const auto rig = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("gigrig");
    p.currentBuild = rig.getChildFile ("current");
    p.log = rig.getChildFile ("logs").getChildFile ("spare-drive.log");
    p.memory = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("spare-drive.txt");
   #endif
    return p;
}

SpareDrive::Status SpareDrive::read (const Places& p, juce::int64 nowMs)
{
    Status s;

    if (p.conf == juce::File() || ! p.conf.existsAsFile())
        return s;                                   // not set up: nothing else is looked at

    s.model = valueOf (p.conf, "spare model", "=");
    const auto serial = valueOf (p.conf, "spare serial", "=");
    s.running = p.currentBuild.isSymbolicLink() ? p.currentBuild.getLinkedTarget().getFileName() : juce::String();

    const auto lastGood = p.stateDir.getChildFile ("Last good.txt");
    const auto copying = p.stateDir.getChildFile ("Copying.txt");
    const auto unfinished = p.stateDir.getChildFile ("Not finished.txt");
    const auto marker = p.confDir.getChildFile ("This is the spare drive.txt");
    const auto badMarker = p.confDir.getChildFile ("Not finished.txt");

    const auto fill = [&s] (const juce::File& f)
    {
        s.build = valueOf (f, "build", ":");
        s.markedAtMs = valueOf (f, "marked-at", ":").getLargeIntValue() * 1000;
        s.tookSeconds = valueOf (f, "took", ":").getIntValue();
    };

    const auto held = [&s, nowMs]
    {
        return "marked as good " + ago (s.markedAtMs, nowMs) + (s.build.isNotEmpty() ? ", " + s.build : juce::String());
    };

    if (badMarker.existsAsFile())
    {
        s.is = Is::onBadSpare;
        s.text = "The computer started from the spare drive, and the copy on it never finished. Do not gig on this: start from the main drive.";
        return s;
    }

    if (marker.existsAsFile())
    {
        s.is = Is::onSpare;
        fill (marker);
        s.text = "RUNNING FROM THE SPARE DRIVE (" + held() + "). The main drive is as it was left.";
        return s;
    }

    // A copy is running when its note names a program that is still there, started since the computer was.
    if (copying.existsAsFile())
    {
        const auto pid = valueOf (copying, "pid", ":");
        const auto start = valueOf (copying, "start", ":");
        const bool alive = pid.containsOnly ("0123456789") && pid.isNotEmpty() && p.proc.getChildFile (pid).isDirectory()
                            && start.isNotEmpty() && start == p.bootId.loadFileAsString().trim();

        if (alive)
        {
            s.is = Is::copying;
            s.step = valueOf (copying, "step", ":");
            s.text = "Copying, " + s.step + ".";
            return s;
        }
    }

    if (copying.existsAsFile() || unfinished.existsAsFile())
    {
        s.is = Is::unfinished;
        const auto why = valueOf (unfinished, "why", ":");
        s.text = "The last copy did not finish" + (why.isNotEmpty() ? " (" + why + ")" : juce::String())
               + ". The spare can not be relied on until one does: mark as good again.";
        s.canMark = true;
        return s;
    }

    // Is the drive in the computer? Every drive that is has a name holding its serial number.
    bool here = serial.isEmpty() || ! p.drivesById.isDirectory();

    if (! here)
        for (const auto& entry : juce::RangedDirectoryIterator (p.drivesById, false, "*", juce::File::findFilesAndDirectories))
            if (entry.getFile().getFileName().contains (serial))
            {
                here = true;
                break;
            }

    if (lastGood.existsAsFile())
        fill (lastGood);

    if (! here)
    {
        s.is = Is::missing;
        s.text = "The spare drive is not in the computer.";
        return s;
    }

    s.canMark = true;

    if (lastGood.existsAsFile())
    {
        s.is = Is::good;
        s.text = "Spare " + held() + "." + (s.running.isNotEmpty() && s.build.isNotEmpty() && s.running != s.build ? " Running now: " + s.running + "." : juce::String());
    }
    else
    {
        s.is = Is::ready;
        s.text = "The spare drive is ready. Nothing has been marked as good yet.";
    }

    return s;
}

SpareDrive::Status SpareDrive::status (juce::int64 nowMs)
{
    if (cachedAtMs != 0 && nowMs - cachedAtMs >= 0 && nowMs - cachedAtMs < 1000)
        return cached;

    cached = read (places, nowMs);
    cachedAtMs = nowMs;
    countRunning (cached, nowMs);
    cached.hoursOnBuild = countedSeconds / 3600.0;
    cached.remind = reminderFor (cached, cached.hoursOnBuild, nowMs);

    // A copy asked for here: has it shown itself, and how did it end?
    if (askedAtMs != 0)
    {
        if (cached.is == Is::copying)
            sawItCopying = true;
        else if (cached.is == Is::good && cached.markedAtMs >= askedAtMs - 1000)
            askedAtMs = 0;                              // it finished
        else if (sawItCopying || nowMs - askedAtMs > startWaitMs)
        {
            // It stopped, or never started. The script's own last word says why.
            juce::String why;
            juce::StringArray lines;
            lines.addLines (places.log.existsAsFile() ? places.log.loadFileAsString() : juce::String());

            for (const auto& l : lines)
                if (l.startsWith ("STOPPED:"))
                    why = l.fromFirstOccurrenceOf ("STOPPED:", false, false).trim();

            lastTrouble = sawItCopying ? "The copy stopped before it finished." + (why.isNotEmpty() ? " " + why : juce::String())
                                       : "The copy did not start. " + (why.isNotEmpty() ? why : juce::String ("In a Terminal, linux/spare-drive.sh status says more."));
            askedAtMs = 0;
        }
    }

    if (cached.is == Is::copying || askedAtMs != 0)
        cached.canMark = false;

    return cached;
}

juce::String SpareDrive::reminderFor (const Status& s, double hours, juce::int64 nowMs)
{
    if (s.is != Is::good && s.is != Is::ready)
        return {};                          // not set up, copying, in trouble or on the spare: other words matter more

    const auto ran = juce::String (juce::roundToInt (std::floor (hours))) + " hours";
    const auto running = s.running.isNotEmpty() ? s.running : juce::String ("This build");

    if (s.is == Is::ready)
        return hours >= remindAfterHours ? running + " has run for " + ran + " here and nothing is on the spare drive yet. If the rig has proved itself, mark as good."
                                         : juce::String();

    if (s.running.isNotEmpty() && s.build.isNotEmpty() && s.running != s.build && hours >= remindAfterHours)
        return running + " has run for " + ran + " here and the spare still holds " + s.build + ". If it has proved itself at a gig, mark as good.";

    const auto days = s.markedAtMs > 0 ? (int) ((nowMs - s.markedAtMs) / (24LL * 60 * 60 * 1000)) : 0;

    if (days >= remindAfterDays)
        return "The spare was marked as good " + juce::String (days) + " days ago. Songs and settings made since are not on it: mark as good when the rig is as you want it.";

    return {};
}

// How long the build in use has run on this computer: counted here once a second while the app is open, kept in the
// settings folder so it adds up over days. Only when a spare is set up and the computer is on its main drive.
void SpareDrive::countRunning (const Status& s, juce::int64 nowMs)
{
    if (s.is == Is::notSetUp || s.is == Is::onSpare || s.is == Is::onBadSpare || s.running.isEmpty())
    {
        lastCountMs = 0;
        return;
    }

    if (s.running != countedBuild)
    {
        countedBuild = s.running;
        countedSeconds = 0.0;
        lastCountMs = 0;
        lastSavedMs = nowMs;

        if (places.memory.existsAsFile() && valueOf (places.memory, "build", "=") == countedBuild)
            countedSeconds = juce::jmax (0.0, valueOf (places.memory, "seconds", "=").getDoubleValue());
    }

    // Only time the app saw pass: a gap (the computer asleep, the clock set) is not running time.
    if (lastCountMs != 0 && nowMs > lastCountMs && nowMs - lastCountMs < 5000)
        countedSeconds += (double) (nowMs - lastCountMs) / 1000.0;

    lastCountMs = nowMs;

    if (nowMs - lastSavedMs >= 5 * 60 * 1000)
    {
        saveMemory();
        lastSavedMs = nowMs;
    }
}

void SpareDrive::saveMemory()
{
    if (places.memory == juce::File() || countedBuild.isEmpty())
        return;

    places.memory.getParentDirectory().createDirectory();
    places.memory.replaceWithText ("build = " + countedBuild + "\nseconds = " + juce::String (juce::roundToInt (countedSeconds)) + "\n");
}

juce::String SpareDrive::markGood (juce::int64 nowMs, bool recording, bool soundchecking)
{
    cachedAtMs = 0;
    const auto s = status (nowMs);

    if (s.is == Is::notSetUp)       return "The spare drive is not set up on this computer.";
    if (s.is == Is::onSpare || s.is == Is::onBadSpare)
                                    return "The computer is running from the spare drive, so there is nothing newer to mark as good.";
    if (s.is == Is::copying || askedAtMs != 0)
                                    return "A copy is already running.";
    if (s.is == Is::missing)        return "The spare drive is not in the computer.";
    if (recording)                  return "Stop the recording first: a drive hard at work can make the sound click.";
    if (soundchecking)              return "Stop the virtual soundcheck first: a drive hard at work can make the sound click.";

    if (! (launch != nullptr ? launch() : launchForReal()))
        return "The copy could not be started. In a Terminal, linux/spare-drive.sh mark-good does the same.";

    lastTrouble = {};
    askedAtMs = nowMs;
    sawItCopying = false;
    cachedAtMs = 0;
    return {};
}

bool SpareDrive::launchForReal() const
{
   #if JUCE_LINUX
    if (! places.helper.existsAsFile())
        return false;

    // One fixed command: the script's root-owned copy with the one word sudo lets this user run it with, set going on its
    // own (so the app closing does not stop a copy part way) with what it says kept in the log. Nothing here comes from the page.
    // launch::run, never juce::ChildProcess: see Launch.h (starting a program the ordinary way makes the sound wait).
    const auto ran = launch::run (juce::StringArray { "/bin/sh", "-c",
                                                      "mkdir -p \"$HOME/gigrig/logs\" && setsid -f sudo -n /usr/local/sbin/gigrig-spare-drive copy > \"$HOME/gigrig/logs/spare-drive.log\" 2>&1" }, 4000);
    return ran.started && ran.finished && ran.exitCode == 0;
   #else
    return false;
   #endif
}

juce::String SpareDrive::reportText (juce::int64 nowMs)
{
    cachedAtMs = 0;
    const auto s = status (nowMs);
    juce::String t;
    t << "SPARE DRIVE (docs/spare-drive.md)\n";

    if (s.is == Is::notSetUp)
        return t << "  Not set up on this computer (linux/spare-drive.sh setup).\n";

    t << "  " << s.text << "\n";
    t << "  drive: " << (s.model.isNotEmpty() ? s.model : juce::String ("unnamed")) << "\n";

    if (s.tookSeconds > 0)
        t << "  the last copy took " << s.tookSeconds << " s\n";

    if (lastTrouble.isNotEmpty())
        t << "  trouble: " << lastTrouble << "\n";

    if (s.running.isNotEmpty())
        t << "  " << s.running << " has run " << juce::String (s.hoursOnBuild, 1) << " h on this computer\n";

    if (s.remind.isNotEmpty())
        t << "  reminder: " << s.remind << "\n";

    return t;
}

} // namespace gigrig
