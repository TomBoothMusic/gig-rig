#include "AudioEngine.h"
#include "Health.h"
#include "Pedal.h"
#include "RemoteApi.h"
#include "SongBook.h"
#include "SpareDrive.h"
#include "RigWifi.h"
#include "RemoteServer.h"
#include "Launch.h"

#if JUCE_LINUX
 #include <sys/mman.h>
 #include <sys/resource.h>
 #include <atomic>
 #include <thread>
 #include <vector>
#endif

#include <cmath>
#include <functional>

// Checks for the app's side of the spare drive (6 Dec 2026, docs/spare-drive.md), run by the automatic builds.
// The copying itself is linux/spare-drive.sh, which CI proves against pretend drives (linux/spare-drive-test.sh).
// Here: the app reads the script's files truthfully, shows and starts nothing until a spare is set up, and lets
// Mark as good through only when it is safe.

namespace gigrig
{

void runSpareDriveSelfTest (const std::function<void (bool, const juce::String&)>& check)
{
    using Is = SpareDrive::Is;

    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test spare drive");
    root.deleteRecursively();

    SpareDrive::Places p;
    p.confDir = root.getChildFile ("etc");
    p.conf = p.confDir.getChildFile ("spare-drive.conf");
    p.stateDir = root.getChildFile ("state");
    p.helper = root.getChildFile ("helper");
    p.drivesById = root.getChildFile ("by-id");
    p.proc = root.getChildFile ("proc");
    p.bootId = root.getChildFile ("boot_id");
    p.currentBuild = root.getChildFile ("current");
    p.log = root.getChildFile ("spare-drive.log");
    p.stateDir.createDirectory();
    p.drivesById.createDirectory();
    p.proc.getChildFile ("4242").createDirectory();
    p.bootId.replaceWithText ("this-start\n");

    const juce::int64 now = 1796500000000LL;            // a fixed moment, so "3 days ago" can be checked
    const auto day = 24LL * 60 * 60 * 1000;
    const auto lastGood = p.stateDir.getChildFile ("Last good.txt");
    const auto copying = p.stateDir.getChildFile ("Copying.txt");
    const auto unfinished = p.stateDir.getChildFile ("Not finished.txt");
    const auto marker = p.confDir.getChildFile ("This is the spare drive.txt");
    const auto setUp = [&p]
    {
        p.confDir.createDirectory();
        p.conf.replaceWithText ("spare serial = S5GXNX0T123456\nspare model = Fast SSD 500\nspare root = aaaa\nspare efi = BBBB-CCCC\nmain serial = MAIN999\nmain root = dddd\nmain efi = EEEE-FFFF\nuser = rig\nset up = 2026-12-08 10:00\n");
    };
    const auto marked = [&] (juce::int64 atMs, const juce::String& build)
    {
        lastGood.replaceWithText ("marked: 2026-12-08 10:30\nmarked-at: " + juce::String (atMs / 1000) + "\nbuild: " + build + "\ntook: 312 s\n");
    };

    // ---- nothing set up: nothing shown, nothing started ----
    {
        int launched = 0;
        SpareDrive spare (p);
        spare.launch = [&launched] { ++launched; return true; };
        const auto s = spare.status (now);
        const auto refused = spare.markGood (now, false, false);
        check (s.is == Is::notSetUp && ! s.canMark && s.text.isEmpty() && refused.isNotEmpty() && launched == 0
                 && spare.reportText (now).contains ("Not set up"),
               "spare drive: with none set up there is nothing to show, Mark as good is refused and nothing is started");

        SpareDrive nowhere { SpareDrive::Places() };
        check (nowhere.status (now).is == Is::notSetUp && nowhere.markGood (now, false, false).isNotEmpty(),
               "spare drive: on a computer with no place for one (Windows, a Mac) it is simply not there");
    }

    // ---- set up: each thing the script can leave is read as what it is ----
    setUp();
    {
        auto s = SpareDrive::read (p, now);
        check (s.is == Is::missing && ! s.canMark && s.model == "Fast SSD 500",
               "spare drive: set up, but the drive is not in the computer: it says so, and Mark as good is not offered");

        p.drivesById.getChildFile ("nvme-Fast_SSD_500_S5GXNX0T123456").create();
        s = SpareDrive::read (p, now);
        check (s.is == Is::ready && s.canMark && s.markedAtMs == 0, "spare drive: the drive is found by its serial number, and it is ready with nothing marked yet");

        marked (now - 3 * day, "build-311");
        juce::File (p.currentBuild).deleteFile();
        s = SpareDrive::read (p, now);
        check (s.is == Is::good && s.canMark && s.build == "build-311" && s.tookSeconds == 312 && s.text.contains ("3 days ago") && s.text.contains ("build-311")
                 && ! s.text.contains ("Running now"),
               "spare drive: a finished copy says when it was marked as good and which build it holds");

        copying.replaceWithText ("pid: 4242\nstart: this-start\nbegan: 2026-12-08 10:30\nstep: 2 of 4: copying the system (the longest part)\n");
        s = SpareDrive::read (p, now);
        check (s.is == Is::copying && s.step.startsWith ("2 of 4") && s.text.contains ("2 of 4"), "spare drive: a copy that is running says where it is up to");

        copying.replaceWithText ("pid: 4243\nstart: this-start\nstep: 2 of 4\n");
        const bool deadProgram = SpareDrive::read (p, now).is == Is::unfinished;
        copying.replaceWithText ("pid: 4242\nstart: an-earlier-start\nstep: 2 of 4\n");
        const bool cutByPower = SpareDrive::read (p, now).is == Is::unfinished;
        copying.replaceWithText ("pid: \nstart: this-start\nstep: 2 of 4\n");
        const bool noProgram = SpareDrive::read (p, now).is == Is::unfinished;
        check (deadProgram && cutByPower && noProgram && SpareDrive::read (p, now).canMark,
               "spare drive: a copy cut short (the program gone, or the power cut) is unfinished, never 'still copying' and never 'good'");
        copying.deleteFile();

        unfinished.replaceWithText ("when: 2026-12-08 10:31\nwhy: the copying program reported a problem\n");
        s = SpareDrive::read (p, now);
        check (s.is == Is::unfinished && s.text.contains ("the copying program reported a problem") && s.text.contains ("can not be relied on"),
               "spare drive: a copy that failed says why, and that the spare can not be relied on, even with an older good copy noted");
        unfinished.deleteFile();

        marker.replaceWithText ("marked: 2026-12-08 10:30\nmarked-at: " + juce::String ((now - day) / 1000) + "\nbuild: build-311\n");
        s = SpareDrive::read (p, now);
        const bool onSpare = s.is == Is::onSpare && ! s.canMark && s.text.contains ("RUNNING FROM THE SPARE DRIVE") && s.text.contains ("build-311");
        p.confDir.getChildFile ("Not finished.txt").replaceWithText ("when: x\nwhy: y\n");
        s = SpareDrive::read (p, now);
        check (onSpare && s.is == Is::onBadSpare && ! s.canMark,
               "spare drive: started from the spare, it says so in capitals; started from a half-made copy, it says not to gig on it");
        p.confDir.getChildFile ("Not finished.txt").deleteFile();
        marker.deleteFile();
    }

    // ---- Mark as good: let through only when safe, started once, and its ending is told truthfully ----
    {
        int launched = 0;
        SpareDrive spare (p);
        spare.launch = [&launched] { ++launched; return true; };

        const bool recording = spare.markGood (now, true, false).contains ("recording") && launched == 0;
        const bool checking = spare.markGood (now, false, true).contains ("soundcheck") && launched == 0;
        check (recording && checking, "spare drive: Mark as good is refused while recording and while a virtual soundcheck plays");

        const bool started = spare.markGood (now, false, false).isEmpty() && launched == 1;
        const bool notTwice = spare.markGood (now + 500, false, false).isNotEmpty() && launched == 1 && ! spare.status (now + 600).canMark;
        check (started && notTwice, "spare drive: Mark as good starts the copy once, and a second press while it is starting is refused");

        copying.replaceWithText ("pid: 4242\nstart: this-start\nstep: 1 of 4: getting the drive ready\n");
        const bool seen = spare.status (now + 2000).is == Is::copying && spare.markGood (now + 2100, false, false).isNotEmpty() && launched == 1;
        copying.deleteFile();
        marked (now + 300000, "build-313");
        const auto done = spare.status (now + 301000);
        check (seen && done.is == Is::good && done.canMark && done.build == "build-313" && done.text.contains ("today") && spare.trouble().isEmpty(),
               "spare drive: when the copy finishes the card says marked as good today, with no trouble");

        // A copy that stops part way.
        const auto later = now + 400000;
        spare.markGood (later, false, false);
        copying.replaceWithText ("pid: 4242\nstart: this-start\nstep: 2 of 4\n");
        spare.status (later + 1500);
        copying.deleteFile();
        unfinished.replaceWithText ("when: x\nwhy: the copying program reported a problem\n");
        p.log.replaceWithText ("== 2 of 4\nSTOPPED: the copy did not finish (the copying program reported a problem).\n");
        const auto stopped = spare.status (later + 3000);
        check (launched == 2 && stopped.is == Is::unfinished && spare.trouble().contains ("stopped before it finished") && stopped.canMark,
               "spare drive: a copy that stops part way is told as trouble, and Mark as good is offered again");
        unfinished.deleteFile();

        // A copy that never shows itself (the rule that lets the app start it is missing, say).
        const auto again = later + 100000;
        p.log.replaceWithText ("sudo: a password is required\n");
        spare.markGood (again, false, false);
        const bool waiting = spare.status (again + 3000).is == Is::good && spare.trouble().isEmpty() && ! spare.status (again + 3000).canMark;
        const auto gaveUp = spare.status (again + SpareDrive::startWaitMs + 2000);
        check (launched == 3 && waiting && spare.trouble().contains ("did not start") && gaveUp.canMark && gaveUp.is == Is::good,
               "spare drive: a copy that never starts is said to have not started after a few seconds, and the older good copy still stands");

        SpareDrive wontStart (p);
        wontStart.launch = [] { return false; };
        check (wontStart.markGood (again, false, false).contains ("could not be started"), "spare drive: when the copy can not be started at all the answer says so");
    }

    // ---- the remote page's order, the live data and the health line ----
    {
        const auto songDir = root.getChildFile ("Songs"), presetDir = root.getChildFile ("Effect presets");
        songDir.createDirectory();
        presetDir.createDirectory();

        AudioEngine engine;
        engine.openSimulated (96000.0, 64, 16, 16);
        engine.mixer().setPresetRoot (root.getChildFile ("Mixer"));
        PedalInput pedal;
        SongBook book (engine, songDir, presetDir);
        RemoteApi api (engine, pedal, book);
        const auto cmd = [&api] (const juce::String& json) { return api.command (juce::JSON::parse (json)); };
        const auto fine = [] (const juce::var& r) { return (bool) r.getProperty ("ok", false); };
        const auto healthHas = [&api] (const juce::String& id)
        {
            for (const auto& l : health::lines (api.healthInputs()))
                if (l.id == id)
                    return true;

            return false;
        };

        check (! api.live().hasProperty ("spare") && ! fine (cmd ("{\"op\":\"spare.mark\"}")) && ! healthHas ("spare"),
               "remote: a rig with no spare drive shows no card and no health line, and refuses the order");

        // Set up on the rig, but not on this one: still nothing.
        int launched = 0;
        SpareDrive none { SpareDrive::Places() };
        none.launch = [&launched] { ++launched; return true; };
        api.setSpareDrive (&none);
        check (! api.live().hasProperty ("spare") && ! fine (cmd ("{\"op\":\"spare.mark\"}")) && ! healthHas ("spare") && launched == 0,
               "remote: until a spare drive is set up the page shows nothing, the health list has no line and the order starts nothing");

        marked (juce::Time::currentTimeMillis() - 2 * day, "build-311");
        SpareDrive spare (p);
        spare.launch = [&launched] { ++launched; return true; };
        api.setSpareDrive (&spare);
        const auto live = api.live()["spare"];
        bool green = false;

        for (const auto& l : health::lines (api.healthInputs()))
            if (l.id == "spare")
                green = l.level == health::good && l.label == "Spare" && l.text.contains ("build-311");

        check (live["is"].toString() == "good" && (bool) live["can"] && live["text"].toString().contains ("2 days ago") && green
                 && ! juce::JSON::toString (api.live()["spare"]).contains ("S5GXNX0T123456") && ! juce::JSON::toString (api.live()["spare"]).contains (root.getFullPathName()),
               "remote: a marked spare shows on the page and as a green health line, with no serial number and no path from the disk");

        // The page can only say "mark": whatever else it sends is not read, and one copy is started.
        const auto r = cmd ("{\"op\":\"spare.mark\",\"run\":\"rm -rf /\",\"drive\":\"/dev/nvme0n1\",\"path\":\"/tmp/x\"}");
        check (fine (r) && launched == 1 && ! (bool) api.live()["spare"]["can"] && ! fine (cmd ("{\"op\":\"spare.mark\"}")) && launched == 1,
               "remote: Mark as good starts the one fixed copy whatever else the page sends, and not twice");

        engine.rigLock().lock ("the self-test");
        SpareDrive locked (p);
        locked.launch = [&launched] { ++launched; return true; };
        api.setSpareDrive (&locked);
        const bool refused = ! fine (cmd ("{\"op\":\"spare.mark\"}")) && launched == 1;
        engine.rigLock().unlock ("the self-test");
        check (refused, "remote: Mark as good is refused while the controls are locked");

        unfinished.replaceWithText ("when: x\nwhy: the drive could not be opened\n");
        SpareDrive bad (p);
        api.setSpareDrive (&bad);
        bool amber = false;

        for (const auto& l : health::lines (api.healthInputs()))
            if (l.id == "spare")
                amber = l.level == health::check;

        marker.replaceWithText ("marked: x\nmarked-at: 1\nbuild: build-311\n");
        p.confDir.getChildFile ("Not finished.txt").replaceWithText ("why: y\n");
        SpareDrive onBad (p);
        api.setSpareDrive (&onBad);
        bool red = false;

        for (const auto& l : health::lines (api.healthInputs()))
            if (l.id == "spare")
                red = l.level == health::bad;

        check (amber && red && api.live()["spare"]["is"].toString() == "onBadSpare",
               "remote: an unfinished copy turns the health line amber, and running from a half-made spare turns it red");
        api.setSpareDrive (nullptr);
    }

    // ---- the reminder to mark as good (Tom, 6 Dec 2026): it only ever says so ----
    {
        SpareDrive::Status g;
        g.is = Is::good;
        g.build = "build-311";
        g.running = "build-313";
        g.markedAtMs = now - 2 * day;
        const auto soon = SpareDrive::reminderFor (g, 2.9, now), due = SpareDrive::reminderFor (g, 3.2, now);
        g.running = "build-311";
        const auto same = SpareDrive::reminderFor (g, 500.0, now);
        g.markedAtMs = now - 31 * day;
        const auto old = SpareDrive::reminderFor (g, 0.0, now);
        SpareDrive::Status r;
        r.is = Is::ready;
        r.running = "build-313";
        const auto never = SpareDrive::reminderFor (r, 4.0, now), neverYet = SpareDrive::reminderFor (r, 1.0, now);
        bool quietElsewhere = true;

        for (const auto is : { Is::notSetUp, Is::copying, Is::unfinished, Is::missing, Is::onSpare, Is::onBadSpare })
        {
            SpareDrive::Status o = g;
            o.is = is;
            o.running = "build-313";
            quietElsewhere = quietElsewhere && SpareDrive::reminderFor (o, 100.0, now).isEmpty();
        }

        check (soon.isEmpty() && due.contains ("build-313") && due.contains ("build-311") && due.contains ("3 hours") && same.isEmpty()
                 && old.contains ("31 days ago") && never.contains ("nothing is on the spare") && neverYet.isEmpty() && quietElsewhere,
               "spare drive: the reminder comes after 3 hours on a build the spare does not hold, or 30 days since it was marked, and at no other time");

        // Nothing set up: nothing is counted and nothing is written.
        auto off = p;
        off.conf = root.getChildFile ("no-such.conf");
        off.memory = root.getChildFile ("off-memory.txt");
        {
            SpareDrive none (off);

            for (int i = 0; i < 400; ++i)
                none.status (now + i * 1000LL);

            none.saveMemory();
        }
        check (! off.memory.exists(), "spare drive: with no spare set up no running time is counted and no file is written");

        // The running time adds up second by second, is kept in its file, and a gap is not counted.
        unfinished.deleteFile();
        marker.deleteFile();
        p.confDir.getChildFile ("Not finished.txt").deleteFile();
        marked (now - 2 * day, "build-311");
        root.getChildFile ("builds").getChildFile ("build-313").createDirectory();

        if (root.getChildFile ("builds").getChildFile ("build-313").createSymbolicLink (p.currentBuild, true))    // (not on a computer that refuses links)
        {
            auto q = p;
            q.memory = root.getChildFile ("spare-drive.txt");
            q.memory.replaceWithText ("build = build-313\nseconds = 10790\n");
            int launched = 0;
            juce::String before, after;
            {
                SpareDrive spare (q);
                spare.launch = [&launched] { ++launched; return true; };
                before = spare.status (now).remind;

                for (int i = 1; i <= 15; ++i)
                    after = spare.status (now + i * 1000LL).remind;

                const auto gap = spare.status (now + 15000 + 20 * 60 * 1000LL);     // twenty minutes the app did not see: not counted, and time to save
                check (before.isEmpty() && after.contains ("build-313") && after.contains ("build-311") && launched == 0
                         && std::abs (gap.hoursOnBuild * 3600.0 - 10805.0) < 1.5 && q.memory.loadFileAsString().contains ("seconds = 1080"),
                       "spare drive: running time adds up while the app is open, a gap is not counted, the reminder appears at 3 hours and nothing is copied by itself");
            }

            q.memory.replaceWithText ("build = build-299\nseconds = 999999\n");
            SpareDrive fresh (q);
            const bool newBuildStartsAtZero = fresh.status (now).remind.isEmpty() && fresh.status (now).hoursOnBuild < 0.01;

            q.memory.replaceWithText ("build = build-313\nseconds = 20000\n");
            SpareDrive due2 (q);
            const bool reminded = due2.status (now).remind.isNotEmpty();
            marked (now, "build-313");
            const bool cleared = due2.status (now + 2000).remind.isEmpty();
            check (newBuildStartsAtZero && reminded && cleared,
                   "spare drive: a new build starts its count at nothing, and marking as good ends the reminder");

            // The page and the health list.
            marked (juce::Time::currentTimeMillis() - 2 * day, "build-311");
            const auto songDir = root.getChildFile ("Songs 2"), presetDir = root.getChildFile ("Effect presets 2");
            songDir.createDirectory();
            presetDir.createDirectory();
            AudioEngine engine;
            engine.openSimulated (96000.0, 64, 16, 16);
            engine.mixer().setPresetRoot (root.getChildFile ("Mixer 2"));
            PedalInput pedal;
            SongBook book (engine, songDir, presetDir);
            RemoteApi api (engine, pedal, book);
            SpareDrive spare (q);
            api.setSpareDrive (&spare);
            bool amber = false;

            for (const auto& l : health::lines (api.healthInputs()))
                if (l.id == "spare")
                    amber = l.level == health::check && l.text.contains ("mark as good");

            check (amber && api.live()["spare"]["remind"].toString().contains ("build-313") && (bool) api.live()["spare"]["can"],
                   "remote: the reminder shows on the Spare drive card and turns the health line amber, with Mark as good still offered");
            api.setSpareDrive (nullptr);
        }
    }

    root.deleteRecursively();

    // Starting another program (10 Dec 2026, docs/health-warning.md, "A folder button made one late block"): the app's own
    // way, launch::run, must not make a working thread fetch its memory afresh, which the ordinary way (fork) does.
   #if JUCE_LINUX
    {
        const auto ran = launch::run ({ "/bin/sh", "-c", "echo hello; echo trouble 1>&2; exit 3" }, 4000);
        check (ran.started && ran.finished && ran.exitCode == 3 && ran.said.contains ("hello") && ran.said.contains ("trouble"),
               "launch: a program run to its end gives back what it said and how it ended (" + juce::String (ran.exitCode) + ")");

        const auto slow = launch::run ({ "sleep", "20" }, 150);
        check (slow.started && ! slow.finished, "launch: a program still going at the time limit is stopped and said to be unfinished");

        const auto none = launch::run ({ "gigrig-no-such-program" }, 1000);
        check (! none.started || none.exitCode == 127, "launch: a program that is not there is said not to have started");

        // A pretend sound thread writes all over 8 MB it already holds (2,048 pages) once a millisecond and counts the
        // pages the system makes it fetch. After fork() every one is fetched again; after launch::run none is.
        std::vector<float> work ((size_t) 2 << 20, 0.0f);
        std::atomic<long> fetched { 0 };
        std::atomic<bool> going { true };

        const auto faults = []
        {
            rusage r {};
            getrusage (RUSAGE_THREAD, &r);
            return (long) (r.ru_minflt + r.ru_majflt);
        };

        std::thread worker ([&]
        {
            while (going.load())
            {
                const auto before = faults();

                for (size_t i = 0; i < work.size(); i += 512)
                    work[i] += 1.0f;

                fetched += faults() - before;
                juce::Thread::sleep (1);
            }
        });

        juce::Thread::sleep (200);
        fetched = 0;
        juce::Thread::sleep (200);
        const auto idle = fetched.exchange (0);

        const auto quiet = launch::run ({ "true" }, 4000);
        juce::Thread::sleep (200);
        const auto after = fetched.exchange (0);
        going = false;
        worker.join();

        check (quiet.started && quiet.finished && idle <= 16 && after <= 16,
               "launch: starting another program makes a working thread fetch no memory afresh (idle " + juce::String ((int) idle)
                   + " pages, after a start " + juce::String ((int) after) + "; the ordinary way would be about 2,048)");
    }
   #endif

    // ---- the rig's own Wi-Fi (13 Dec 2026, docs/rig-wifi.md): the app reads linux/rig-wifi.sh's two files truthfully,
    //      says nothing until it is set up, and has no way to show the password (it is never in those files) ----
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GigRig self-test rig wifi");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto conf = dir.getChildFile ("wifi.conf"), state = dir.getChildFile ("state.txt");
        const juce::int64 wnow = 1797000000000LL;

        auto r = rigwifi::read (conf, state, 0, wnow);
        check (! r.setUp && r.text.isEmpty() && rigwifi::reportText (r).contains ("not set up"),
               "rig Wi-Fi: not set up, nothing is said (no health line)");

        health::Inputs in;
        bool noLine = true;
        for (const auto& l : health::lines (in)) noLine = noLine && l.id != "wifi";
        check (noLine, "rig Wi-Fi: no line in the health list when it is not set up");

        conf.replaceWithText ("mode = auto\nname = GigRig\ncountry = AU\nhost = w1\naddress = 192.168.1.23\n");
        r = rigwifi::read (conf, state, 0, wnow);
        check (r.setUp && r.level == health::check && r.now.isEmpty(), "rig Wi-Fi: set up but nothing said since the start is amber");

        state.replaceWithText ("mode: auto\nnow: hotspot\nname: GigRig\naddress: 192.168.1.23\nband: 5 GHz\njoined: 1\nat: 1797000000\n");
        r = rigwifi::read (conf, state, 8080, wnow);
        check (r.level == health::good && r.text.contains ("http://192.168.1.23:8080") && r.text.contains ("5 GHz") && r.text.contains ("Joined: 1"),
               "rig Wi-Fi: the hotspot on reads green, with the tablet's address (the home address) and who joined: " + r.text);

        state.replaceWithText ("now: home\nhome: Booth Home\naddress: 192.168.1.23\n");
        r = rigwifi::read (conf, state, 0, wnow);
        check (r.level == health::good && r.text.contains ("Home Wi-Fi") && r.text.contains ("192.168.1.23:8080"),
               "rig Wi-Fi: at home it says the home Wi-Fi and the same address");

        state.replaceWithText ("now: trying\nband: 2.4 GHz\nuntil: " + juce::String (wnow / 1000 + 600) + "\n");
        r = rigwifi::read (conf, state, 0, wnow);
        check (r.level == health::info && r.text.contains ("in 10 minutes"), "rig Wi-Fi: a test says when it goes back: " + r.text);

        state.replaceWithText ("now: failed\nwhy: The hotspot would not start: Error: AP mode refused\n");
        r = rigwifi::read (conf, state, 0, wnow);
        check (r.level == health::check && r.text.contains ("AP mode refused"), "rig Wi-Fi: a hotspot that will not start is amber, with why");

        {
            const juce::String arp = "IP address       HW type     Flags       HW address            Mask     Device\n"
                                     "192.168.1.57     0x1         0x2         aa:bb:cc:dd:ee:01     *        wlp2s0\n"
                                     "192.168.1.58     0x1         0x0         00:00:00:00:00:00     *        wlp2s0\n"
                                     "192.168.1.1      0x1         0x2         aa:bb:cc:dd:ee:02     *        enp1s0\n";
            const auto st = dir.getChildFile ("state2.txt");
            st.replaceWithText ("now: trying\nband: 2.4 GHz\ndevice: wlp2s0\njoined: 0\n");
            const auto t = rigwifi::read (conf, st, 0, wnow, arp);
            check (rigwifi::countNeighbours (arp, "wlp2s0") == 1 && t.text.contains ("Joined: 1."),
                   "rig Wi-Fi: a tablet on the hotspot is counted from the computer's own list when the script's count is old: " + t.text);
        }

        in.wifi = r.text;
        in.wifiLevel = r.level;
        bool line = false;
        for (const auto& l : health::lines (in)) line = line || (l.id == "wifi" && l.level == health::check);
        check (line, "rig Wi-Fi: set up, it has its line in the health list");

        dir.deleteRecursively();
    }

    // ---- internet from the phone (29 Dec 2026, docs/rig-wifi.md "Internet from the phone"): read truthfully from the
    //      computer's own route table, no line without a phone, amber when its addresses clash with the rig's Wi-Fi ----
    {
        const juce::String head = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n";
        // The home Wi-Fi 192.168.1.0/24 (hex is the computer's own byte order), and a phone on 192.168.202.0/24.
        const juce::String wifiRoutes = "wlp1s0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
                                        "wlp1s0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n";
        const juce::String phoneRoutes = "usb0\t00000000\t01CAA8C0\t0003\t0\t0\t700\t00000000\t0\t0\t0\n"
                                         "usb0\t00CAA8C0\t00000000\t0001\t0\t0\t700\t00FFFFFF\t0\t0\t0\n";
        juce::Array<rigwifi::PhoneLink> phone;
        phone.add ({ "usb0", "rndis_host" });

        auto ph = rigwifi::readPhone ({}, head + wifiRoutes, true);
        check (! ph.plugged && ph.text.isEmpty() && rigwifi::phoneReportText (ph).contains ("no phone plugged in"),
               "phone internet: no phone, nothing said (no health line)");

        ph = rigwifi::readPhone (phone, head + wifiRoutes + phoneRoutes, true);
        check (ph.plugged && ! ph.carries && ! ph.clash && ph.level == health::info && ph.text.contains ("through the Wi-Fi"),
               "phone internet: at home the Wi-Fi carries the internet and the phone waits: " + ph.text);

        ph = rigwifi::readPhone (phone, head + "wlp1s0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n" + phoneRoutes, true);
        check (ph.carries && ph.level == health::good && ph.text.contains ("song searches"),
               "phone internet: on the hotspot the phone carries the internet: " + ph.text);

        ph = rigwifi::readPhone (phone, head + wifiRoutes.replace ("\t600\t00000000", "\t800\t00000000") + phoneRoutes, false);
        check (ph.carries && ph.level == health::check && ph.text.contains ("phone-internet.sh setup")
               && rigwifi::phoneReportText (ph).contains ("Not set up"),
               "phone internet: not set up and winning over the Wi-Fi is amber, with the cure: " + ph.text);

        ph = rigwifi::readPhone (phone, head + "wlp1s0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n"
                                           "usb0\t00000000\t0101A8C0\t0003\t0\t0\t700\t00000000\t0\t0\t0\n"
                                           "usb0\t0001A8C0\t00000000\t0001\t0\t0\t700\t00FFFFFF\t0\t0\t0\n", true);
        check (ph.clash && ph.level == health::check, "phone internet: the phone on the rig's own addresses is amber: " + ph.text);

        ph = rigwifi::readPhone (phone, head + wifiRoutes, true);
        check (ph.plugged && ph.level == health::check && ph.text.contains ("no internet from it yet"),
               "phone internet: a phone with no address yet is amber: " + ph.text);

        check (rigwifi::isPhoneDriver ("rndis_host") && rigwifi::isPhoneDriver ("cdc_ncm") && rigwifi::isPhoneDriver ("ipheth")
               && ! rigwifi::isPhoneDriver ("r8169") && ! rigwifi::isPhoneDriver ("mt7921e") && ! rigwifi::isPhoneDriver ("snd-usb-audio"),
               "phone internet: only a phone's tethering is taken for a phone, never the Wi-Fi, the computer's socket or the Scarlett");

        health::Inputs in;
        in.phone = ph.text;
        in.phoneLevel = ph.level;
        bool line = false;
        for (const auto& l : health::lines (in)) line = line || (l.id == "phone" && l.level == health::check);
        health::Inputs none;
        bool noLine = true;
        for (const auto& l : health::lines (none)) noLine = noLine && l.id != "phone";
        check (line && noLine, "phone internet: a line in the health list only while a phone is plugged in");
    }

    // The password on the rig's own screen (13 Dec 2026): what the script's app-show says, the password rules, and who asks.
    {
        auto s = rigwifi::parseShow ("name: GigRig\npassword: Booth;Rig 1\ncode: PHN2Zz4=\n", true, true, 0);
        check (s.ok && s.name == "GigRig" && s.password == "Booth;Rig 1" && s.codeBase64 == "PHN2Zz4=", "rig Wi-Fi: app-show's name, password and code are read");

        s = rigwifi::parseShow ("sudo: a password is required\n", true, true, 1);
        check (! s.ok && s.password.isEmpty() && s.error.contains ("rig-wifi.sh setup"), "rig Wi-Fi: without the sudo rule it says to run setup");

        s = rigwifi::parseShow ("name: GigRig\nerror: The password could not be read.\n", true, true, 1);
        check (! s.ok && s.password.isEmpty() && s.error == "The password could not be read.", "rig Wi-Fi: a helper's error is passed on, no password kept");

        s = rigwifi::parseShow ("name: GigRig\npassword: halfway\n", true, false, -1);
        check (! s.ok && s.password.isEmpty(), "rig Wi-Fi: a helper that did not finish gives no password");

        check (rigwifi::passwordProblem ("short").isNotEmpty() && rigwifi::passwordProblem (juce::String::repeatedString ("a", 64)).isNotEmpty()
               && rigwifi::passwordProblem ("ends in space ").isNotEmpty() && rigwifi::passwordProblem (juce::String::fromUTF8 ("caf\xc3\xa9 1234")).isNotEmpty()
               && rigwifi::passwordProblem ("Booth;Rig 1").isEmpty() && rigwifi::passwordProblem ("12345678").isEmpty(),
               "rig Wi-Fi: the app's password rules match the script's");

        check (RemoteServer::isThisComputer ("127.0.0.1") && ! RemoteServer::isThisComputer ("192.168.1.23") && ! RemoteServer::isThisComputer ("10.42.0.5")
               && ! RemoteServer::isThisComputer ("") && ! RemoteServer::isThisComputer ("127.0.0.1", true),
               "rig Wi-Fi: only this computer counts as the rig's own screen, never a tablet through the https door");
    }
}

} // namespace gigrig
