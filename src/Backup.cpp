#include "Backup.h"

namespace gigrig
{

namespace
{
    juce::String mb (juce::int64 bytes)
    {
        const double m = (double) bytes / 1.0e6;
        return m >= 10.0 ? juce::String (juce::roundToInt (m)) + " MB" : juce::String (m, 1) + " MB";
    }

    /** Copies one file so that the target is either the old file or the whole new one, never half of either: written
        beside it under a hidden name, read back and compared, then put in its place in one step. */
    bool copyWhole (const juce::File& from, const juce::File& to, juce::String& error, const std::function<bool()>& stop)
    {
        constexpr int chunk = 1 << 20;
        juce::HeapBlock<char> a (chunk), b (chunk);

        if (! to.getParentDirectory().createDirectory())
        {
            error = "Could not make the folder for \"" + to.getFileName() + "\".";
            return false;
        }

        juce::TemporaryFile temp (to, juce::TemporaryFile::useHiddenFile);

        {
            juce::FileInputStream in (from);
            juce::FileOutputStream out (temp.getFile());

            if (! in.openedOk() || ! out.openedOk())
            {
                error = "\"" + from.getFileName() + "\" could not be " + (in.openedOk() ? "written" : "read") + ".";
                return false;
            }

            while (! in.isExhausted())
            {
                if (stop != nullptr && stop())
                {
                    error = "It was stopped.";
                    return false;
                }

                const auto n = in.read (a.getData(), chunk);

                if (n <= 0)
                    break;

                if (! out.write (a.getData(), (size_t) n))
                {
                    error = "The drive stopped taking \"" + from.getFileName() + "\" (is it full, or was it pulled out?).";
                    return false;
                }
            }

            out.flush();

            if (out.getStatus().failed())
            {
                error = "The drive stopped taking \"" + from.getFileName() + "\".";
                return false;
            }
        }

        {
            juce::FileInputStream one (from), two (temp.getFile());

            if (! one.openedOk() || ! two.openedOk() || one.getTotalLength() != two.getTotalLength())
            {
                error = "The copy of \"" + from.getFileName() + "\" is not the same size as the original.";
                return false;
            }

            for (;;)
            {
                const auto n = one.read (a.getData(), chunk);
                const auto m = two.read (b.getData(), chunk);

                if (n != m || (n > 0 && std::memcmp (a.getData(), b.getData(), (size_t) n) != 0))
                {
                    error = "The copy of \"" + from.getFileName() + "\" does not match the original.";
                    return false;
                }

                if (n <= 0)
                    break;
            }
        }

        if (! temp.overwriteTargetFileWithTemporary())
        {
            error = "\"" + to.getFileName() + "\" could not be put in place.";
            return false;
        }

        return true;
    }

    juce::String nowName()          { return juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"); }
    juce::String nowWords()         { return juce::Time::getCurrentTime().formatted ("%d %b %Y at %H:%M"); }

    juce::File freshFolder (const juce::File& parent, const juce::String& name)
    {
        auto f = parent.getChildFile (name);

        for (int n = 2; f.exists(); ++n)
            f = parent.getChildFile (name + " (" + juce::String (n) + ")");

        return f;
    }

    juce::String aboutText (const juce::StringArray& relative, juce::int64 bytes, const juce::String& build, const juce::String& why)
    {
        juce::String t;
        t << "A Gig Rig backup. Put it back from the Rig screen (Backup), or copy the files by hand:\n"
          << "Documents goes into Documents/GigRig, Settings into the app's settings folder. See docs/backup.md.\n\n"
          << "made: " << nowWords() << "\n"
          << "made-at: " << juce::String (juce::Time::currentTimeMillis()) << "\n"
          << "build: " << build << "\n"
          << "computer: " << juce::SystemStats::getComputerName() << "\n"
          << "files: " << relative.size() << "\n"
          << "bytes: " << juce::String (bytes) << "\n";

        if (why.isNotEmpty())
            t << "why: " << why << "\n";

        for (const auto& r : relative)
            t << "file: " << r << "\n";

        return t;
    }

    juce::String valueOf (const juce::StringArray& lines, const juce::String& key)
    {
        for (const auto& l : lines)
            if (l.startsWith (key + ":"))
                return l.fromFirstOccurrenceOf (":", false, false).trim();

        return {};
    }
}

Backup::Backup() : juce::Thread ("Backup copy")
{
    documents = [] { return defaultDocuments(); };
    settings = [] { return defaultSettings(); };
}

Backup::~Backup()
{
    stopThread (8000);
}

juce::File Backup::defaultDocuments()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig");
}

juce::File Backup::defaultSettings()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig");
}

juce::StringArray Backup::skippedFolders()
{
    return { "Recordings", "Break music", "Test takes", "Amp captures", localFolder };
}

juce::StringArray Backup::skippedSettings()
{
    return { "lock.txt" };
}

juce::StringArray Backup::machineSettings()
{
    return { "audio-settings.txt", "audio-tuning.txt", "loop-timing-2.txt", "driver-delay.txt", "health-log.txt", "clock.txt", "brightness.txt", "spare-drive.txt", "rig-busy.txt" };
}

juce::Array<juce::File> Backup::filesToSave (const juce::File& docs, const juce::File& sets, juce::StringArray& relative)
{
    juce::Array<juce::File> files;
    const auto skipped = skippedFolders();

    if (docs.isDirectory())
    {
        for (const auto& f : docs.findChildFiles (juce::File::findFiles, true))
        {
            const auto rel = f.getRelativePathFrom (docs).replaceCharacter ('\\', '/');

            if (skipped.contains (rel.upToFirstOccurrenceOf ("/", false, false)) && rel.contains ("/"))
                continue;

            files.add (f);
            relative.add ("Documents/" + rel);
        }
    }

    if (sets.isDirectory())
    {
        for (const auto& f : sets.findChildFiles (juce::File::findFiles, false))
        {
            if (skippedSettings().contains (f.getFileName()))
                continue;

            files.add (f);
            relative.add ("Settings/" + f.getFileName());
        }
    }

    return files;
}

std::vector<Backup::Info> Backup::backupsIn (const juce::File& folder)
{
    std::vector<Info> found;

    if (! folder.isDirectory())
        return found;

    for (const auto& d : folder.findChildFiles (juce::File::findDirectories, false))
    {
        const auto about = d.getChildFile (aboutFile);

        if (! about.existsAsFile())
            continue;       // a backup that did not finish

        juce::StringArray lines;
        about.readLines (lines);
        Info i;
        i.name = d.getFileName();
        i.files = valueOf (lines, "files").getIntValue();
        i.bytes = valueOf (lines, "bytes").getLargeIntValue();
        i.made = valueOf (lines, "made");
        i.build = valueOf (lines, "build");
        i.madeMs = valueOf (lines, "made-at").getLargeIntValue();
        i.computer = valueOf (lines, "computer");
        found.push_back (i);
    }

    std::sort (found.begin(), found.end(), [] (const Info& a, const Info& b) { return a.madeMs != b.madeMs ? a.madeMs > b.madeMs : a.name > b.name; });
    return found;
}

juce::File Backup::placeRoot (const juce::String& placeName, double* freeGb) const
{
    if (placeName == thisComputer)
    {
        const auto f = documents().getChildFile (localFolder);

        if (freeGb != nullptr)
            *freeGb = (double) documents().getBytesFreeOnVolume() / 1.0e9;

        return f;
    }

    if (drives != nullptr)
        for (const auto& d : drives())
            if (d.name == placeName)
            {
                if (freeGb != nullptr)
                    *freeGb = d.freeGb;

                return d.root.getChildFile (driveFolder);
            }

    return {};
}

std::vector<Backup::Place> Backup::places() const
{
    std::vector<Place> all;

    if (drives != nullptr)
        for (const auto& d : drives())
            all.push_back ({ d.name, d.freeGb, backupsIn (d.root.getChildFile (driveFolder)) });

    all.push_back ({ thisComputer, (double) documents().getBytesFreeOnVolume() / 1.0e9, backupsIn (documents().getChildFile (localFolder)) });
    return all;
}

juce::Time Backup::newest() const
{
    juce::int64 best = 0;

    for (const auto& p : places())
        for (const auto& b : p.backups)
            if (! b.name.startsWith ("Before restore"))
                best = juce::jmax (best, b.madeMs);

    return best > 0 ? juce::Time (best) : juce::Time();
}

juce::String Backup::make (const juce::String& placeName)
{
    if (running.load() || isThreadRunning())
        return "A backup or restore is already running.";

    if (copyBlocked != nullptr)
        if (const auto why = copyBlocked(); why.isNotEmpty())
            return why;

    double freeGb = 0.0;
    const auto root = placeRoot (placeName, &freeGb);

    if (root == juce::File())
        return "There is no drive called \"" + placeName + "\". Is it plugged in?";

    juce::StringArray relative;
    const auto files = filesToSave (documents(), settings(), relative);

    if (files.isEmpty())
        return "There is nothing to back up yet.";

    juce::int64 total = 0;

    for (const auto& f : files)
        total += f.getSize();

    if ((double) total / 1.0e9 > freeGb - 0.01)
        return "\"" + placeName + "\" has " + juce::String (freeGb, 2) + " GB free and the backup needs " + mb (total) + ".";

    stopThread (2000);
    const auto folder = freshFolder (root, nowName());
    jobs.clear();

    for (int i = 0; i < files.size(); ++i)
        jobs.push_back ({ files[i], folder.getChildFile (relative[i]) });

    jobFolder = folder;
    jobMarker = folder.getChildFile (aboutFile);
    jobMarkerText = aboutText (relative, total, buildName, {});
    jobDone = "Backed up " + juce::String (files.size()) + " files (" + mb (total) + ") to \"" + placeName + "\" as \"" + folder.getFileName()
            + "\". Every file was read back and matched.";
    totalBytes = total;
    doneBytes.store (0);

    {
        const juce::ScopedLock guard (textLock);
        resultText.clear();
        resultFailed = false;
        nowText = "Backing up to \"" + placeName + "\"";
    }

    running.store (true);
    startThread();
    return {};
}

juce::String Backup::restore (const juce::String& placeName, const juce::String& backupName)
{
    if (running.load() || isThreadRunning())
        return "A backup or restore is already running.";

    if (copyBlocked != nullptr)
        if (const auto why = copyBlocked(); why.isNotEmpty())
            return why;

    const auto root = placeRoot (placeName);

    if (root == juce::File())
        return "There is no drive called \"" + placeName + "\". Is it plugged in?";

    const auto from = root.getChildFile (backupName);

    if (backupName.isEmpty() || backupName.containsAnyOf ("/\\") || ! from.getChildFile (aboutFile).existsAsFile())
        return "There is no finished backup called \"" + backupName + "\" on \"" + placeName + "\".";

    stopThread (2000);
    const auto pending = settings().getChildFile (pendingFolder);
    pending.deleteRecursively();
    jobs.clear();
    juce::int64 total = 0;

    // A backup from another computer keeps this computer's own sound device and timing.
    juce::StringArray aboutLines;
    from.getChildFile (aboutFile).readLines (aboutLines);
    const auto madeOn = valueOf (aboutLines, "computer");
    const auto here = computerName != nullptr ? computerName() : juce::String();
    const bool otherComputer = madeOn.isNotEmpty() && here.isNotEmpty() && ! madeOn.equalsIgnoreCase (here);
    int keptHere = 0;

    for (const auto& part : { juce::String ("Documents"), juce::String ("Settings") })
        for (const auto& f : from.getChildFile (part).findChildFiles (juce::File::findFiles, true))
        {
            if (otherComputer && part == "Settings" && machineSettings().contains (f.getFileName()))
            {
                ++keptHere;
                continue;
            }

            jobs.push_back ({ f, pending.getChildFile (part).getChildFile (f.getRelativePathFrom (from.getChildFile (part))) });
            total += f.getSize();
        }

    if (jobs.empty())
        return "The backup \"" + backupName + "\" has no files in it.";

    jobFolder = pending;
    jobMarker = pending.getChildFile (readyFile);
    jobMarkerText = "backup: " + backupName + "\nfrom: " + placeName + "\nchecked: " + nowWords() + "\n";
    jobDone = "The backup \"" + backupName + "\" is checked and waiting. It is put in place when the app starts again: press Restart now.";

    if (keptHere > 0)
        jobDone << " It was made on another computer (\"" << madeOn << "\"), so this computer keeps its own sound device and timing.";
    totalBytes = total;
    doneBytes.store (0);

    {
        const juce::ScopedLock guard (textLock);
        resultText.clear();
        resultFailed = false;
        nowText = "Reading \"" + backupName + "\" from \"" + placeName + "\"";
    }

    running.store (true);
    startThread();
    return {};
}

juce::String Backup::cancelRestore()
{
    if (running.load())
        return "Wait for the copy to finish first.";

    const auto pending = settings().getChildFile (pendingFolder);

    if (! pending.exists())
        return "No restore is waiting.";

    pending.deleteRecursively();
    return {};
}

juce::String Backup::pendingName() const
{
    juce::StringArray lines;
    const auto ready = settings().getChildFile (pendingFolder).getChildFile (readyFile);

    if (! ready.existsAsFile())
        return {};

    ready.readLines (lines);
    return valueOf (lines, "backup");
}

void Backup::cancel()
{
    if (isThreadRunning())
        signalThreadShouldExit();
}

Backup::Progress Backup::progress() const
{
    Progress p;
    p.running = running.load();
    p.done = juce::jlimit (0.0, 1.0, (double) doneBytes.load() / (double) juce::jmax ((juce::int64) 1, totalBytes));
    const juce::ScopedLock guard (textLock);
    p.now = nowText;
    p.result = resultText;
    p.failed = resultFailed;
    return p;
}

bool Backup::waitFor (int milliseconds)
{
    for (int waited = 0; waited < milliseconds && running.load(); waited += 5)
        juce::Thread::sleep (5);

    return ! running.load();
}

bool Backup::copyChecked (const juce::File& from, const juce::File& to, juce::String& error)
{
    const bool ok = copyWhole (from, to, error, [this] { return threadShouldExit(); });
    doneBytes.fetch_add (from.getSize());
    return ok;
}

void Backup::run()
{
    juce::String error;

    for (const auto& job : jobs)
        if (! copyChecked (job.from, job.to, error))
            break;

    if (error.isEmpty() && ! jobMarker.replaceWithText (jobMarkerText))
        error = "The last file, \"" + jobMarker.getFileName() + "\", could not be written.";

    if (error.isNotEmpty())
        jobFolder.deleteRecursively();      // half a backup is never offered or put back

    {
        const juce::ScopedLock guard (textLock);
        resultFailed = error.isNotEmpty();
        resultText = error.isEmpty() ? jobDone : "It stopped and nothing was kept: " + error;
        nowText.clear();
    }

    running.store (false);
}

juce::String Backup::applyPending (const juce::File& docs, const juce::File& sets, const juce::String& build)
{
    const auto pending = sets.getChildFile (pendingFolder);
    const auto ready = pending.getChildFile (readyFile);

    if (! ready.existsAsFile())
    {
        if (pending.exists())
            pending.deleteRecursively();    // a restore that was still being read when the app closed

        return {};
    }

    juce::StringArray lines;
    ready.readLines (lines);
    const auto name = valueOf (lines, "backup");
    const auto kept = pending.getChildFile (keptFile);

    // First keep what is there now, once (a second try after a power cut must not keep the half-restored one).
    if (! kept.existsAsFile())
    {
        juce::StringArray relative;
        const auto files = filesToSave (docs, sets, relative);
        const auto folder = freshFolder (docs.getChildFile (localFolder), "Before restore " + nowName());
        juce::int64 total = 0;
        juce::String error;

        for (int i = 0; i < files.size() && error.isEmpty(); ++i)
        {
            copyWhole (files[i], folder.getChildFile (relative[i]), error, {});
            total += files[i].getSize();
        }

        if (error.isEmpty())
            folder.getChildFile (aboutFile).replaceWithText (aboutText (relative, total, build, "kept just before the backup \"" + name + "\" was put back"));

        if (error.isNotEmpty() || ! kept.replaceWithText (folder.getFileName() + "\n"))
        {
            folder.deleteRecursively();
            return "The backup \"" + name + "\" was NOT put back: what is there now could not be kept first (" + error
                 + "). Nothing was changed. It tries again at the next start.";
        }
    }

    int count = 0;
    juce::String error;

    for (const auto& [part, home] : { std::pair<juce::String, juce::File> { "Documents", docs }, { "Settings", sets } })
        for (const auto& f : pending.getChildFile (part).findChildFiles (juce::File::findFiles, true))
        {
            if (part == "Settings" && skippedSettings().contains (f.getFileName()))
                continue;

            if (! copyWhole (f, home.getChildFile (f.getRelativePathFrom (pending.getChildFile (part))), error, {}))
                return "The backup \"" + name + "\" was only partly put back (" + error + "). It tries again at the next start.";

            ++count;
        }

    const auto keptName = kept.loadFileAsString().trim();
    pending.deleteRecursively();
    return "Put back the backup \"" + name + "\" (" + juce::String (count) + " files). What was there before is kept on this computer as \""
         + keptName + "\".";
}

juce::String Backup::reportText() const
{
    juce::String t;
    t << "BACKUP\n";

    if (atStart.isNotEmpty())
        t << "  At this start: " << atStart << "\n";

    if (const auto p = pendingName(); p.isNotEmpty())
        t << "  Waiting to be put back at the next start: " << p << "\n";

    for (const auto& place : places())
    {
        t << "  " << place.name << ": " << (int) place.backups.size() << (place.backups.size() == 1 ? " backup" : " backups");

        if (! place.backups.empty())
            t << ", newest " << place.backups.front().name << " (" << place.backups.front().files << " files, " << mb (place.backups.front().bytes) << ")";

        t << "\n";
    }

    const auto p = progress();

    if (p.running)
        t << "  Running now: " << p.now << " (" << juce::roundToInt (p.done * 100.0) << "%)\n";
    else if (p.result.isNotEmpty())
        t << "  Last: " << p.result << "\n";

    return t;
}

} // namespace gigrig
