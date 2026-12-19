#include "HealthLog.h"
#include "AudioEngine.h"
#include "Backup.h"
#include "Health.h"

namespace gigrig
{

juce::String HealthLog::dateOf (juce::int64 ms)
{
    return juce::Time (ms).formatted ("%Y-%m-%d");
}

HealthLog::Day& HealthLog::today (juce::int64 nowMs)
{
    const auto date = dateOf (nowMs);

    if (all.empty() || all.back().date != date)
    {
        Day d;
        d.date = date;
        all.push_back (d);

        if ((int) all.size() > keepDays)
            all.erase (all.begin(), all.begin() + ((int) all.size() - keepDays));
    }

    return all.back();
}

void HealthLog::noteStart (juce::int64 nowMs, bool cameBack)
{
    auto& d = today (nowMs);
    ++d.starts;

    if (cameBack)
        ++d.crashes;

    dirty = true;
    dirtyTrouble = dirtyTrouble || cameBack;
}

void HealthLog::feed (juce::int64 nowMs, const Now& now)
{
    const auto elapsed = haveLast ? juce::jlimit (0.0, 5.0, (double) (nowMs - lastMs) / 1000.0) : 0.0;

    // Counters that went down were reset (Reset counts, a device opened again): start again from them, with no trouble.
    const bool same = haveLast && last.open && now.open && now.late >= last.late && now.over >= last.over
                      && ((now.dropouts < 0) == (last.dropouts < 0)) && now.dropouts >= last.dropouts;

    if (same)
    {
        auto& d = today (nowMs);
        partSeconds += elapsed;
        const int whole = (int) partSeconds;
        partSeconds -= whole;
        d.seconds += whole;
        runSeconds += whole;
        dirty = dirty || whole > 0;

        const int late = now.late - last.late, drops = now.dropouts < 0 ? 0 : now.dropouts - last.dropouts, over = now.over - last.over;
        d.late += late;
        d.dropouts += drops;
        d.over += over;
        // close to clicking: one block far over its time, or slow blocks in a row that add up to as much (19 Dec 2026)
        const bool hot = now.load >= hotLoad || now.behind >= hotBehind;

        // The first half-minute of sound after the app started (14 Dec 2026): the W1's first start once had 22 slow blocks in its first
        // 15 seconds, because the tuning step had not run yet. Counted apart, so the report shows whether a start is clean.
        if (runSeconds - whole < startSeconds)
        {
            startTrouble += late + drops;
            startOver += over;
            startHot += hot ? 1 : 0;
        }

        const int percent = juce::jlimit (0, 999, juce::roundToInt (now.load * 100.0));
        d.peak = juce::jmax (d.peak, percent);

        if (late + drops > 0)
        {
            troubleMs = nowMs;
            runTrouble += late + drops;
            lastTroubleWord = drops > 0 ? "The audio driver counted a dropout" : "A block of audio came late";
            dirty = dirtyTrouble = true;
        }

        if (hot)
        {
            ++d.hot;
            ++runHot;
            hotMs = nowMs;
            lastHotPercent = percent;
            lastHotRun = now.load >= hotLoad ? 0 : now.run;
            dirty = dirtyTrouble = true;
        }
    }

    // The short-changed link: the samples the device asked for against the clock, a window at a time.
    const auto gapMs = nowMs - lastMs;
    const bool counted = same && now.samples >= 0 && last.samples >= 0 && now.samples >= last.samples
                         && now.rate > 0.0 && now.rate == last.rate && gapMs > 0 && gapMs < 5000;

    if (! counted)
    {
        windowMs = windowSamples = 0;
        shortRunning = 0;
    }
    else
    {
        windowMs += gapMs;
        windowSamples += now.samples - last.samples;

        if (windowMs >= shortWindowMs)
        {
            const double share = (double) windowSamples / (now.rate * (double) windowMs / 1000.0);
            shortRunning = share < shortShare ? shortRunning + 1 : 0;

            if (shortRunning >= 2)
            {
                shortMs = nowMs;
                ++runShort;
                lastShortPercent = juce::jlimit (0, 99, juce::roundToInt (share * 100.0));
            }

            windowMs = windowSamples = 0;
        }
    }

    last = now;
    lastMs = nowMs;
    haveLast = true;
}

HealthLog::Warning HealthLog::warning (juce::int64 nowMs) const
{
    Warning w;
    const auto recent = [nowMs] (juce::int64 at) { return at > 0 && nowMs - at < warnSeconds * 1000LL; };

    if (recent (troubleMs))
    {
        w.level = 2;
        w.label = "DROPOUT";
        w.text = lastTroubleWord + " a moment ago: the sound may have clicked. " + juce::String (runTrouble) + " since the app started.";
    }
    else if (recent (shortMs))
    {
        w.level = 2;
        w.label = "SOUND LOST";
        w.text = "The interface is taking only " + juce::String (lastShortPercent) + "% of the sound it should: the rest is missing from what is heard. "
                 "The buffer is too small for this interface or its lead: choose a bigger one on the Audio tab.";
    }
    else if (recent (hotMs))
    {
        w.level = 1;
        w.label = lastHotRun > 1 ? "DSP x" + juce::String (lastHotRun) : "DSP " + juce::String (lastHotPercent) + "%";
        // One stray block is the computer, not the effects (Tom's report of 8 Dec 2026: three in 650,000, the work light): say how often.
        w.text = (lastHotRun > 1 ? juce::String (lastHotRun) + " blocks in a row ran over their time a moment ago (the busiest "
                                       + juce::String (lastHotPercent) + "%): together close to clicking. "
                                 : "A block used " + juce::String (lastHotPercent) + "% of its time a moment ago: close to clicking. ")
                 + (health::dspStray (runHot, runSeconds)
                        ? juce::String (runHot == 1 ? "The only one since the app started" : juce::String (runHot) + " moments like it since the app started")
                              + ": now and then is the computer, not the effects."
                        : juce::String (runHot) + " moments like it since the app started: it keeps coming, so take an effect out.");
    }
    else if (sampleMs > 0 && nowMs - sampleMs < 10000)
    {
        w.level = 1;
        w.label = "TEST";
        w.text = "This is where the health warning shows: red DROPOUT when the sound may have clicked, amber DSP when a block came close to its limit. Nothing is wrong now.";
    }

    return w;
}

bool HealthLog::markTest (juce::int64 nowMs, const juce::String& date, bool on)
{
    const auto wanted = date.isEmpty() ? dateOf (nowMs) : date;

    for (auto& d : all)
        if (d.date == wanted)
        {
            if (d.test != on)
            {
                d.test = on;
                dirty = dirtyTrouble = true;        // saved soon, like trouble: a mark made just before a restart must not be lost
            }

            return true;
        }

    return false;
}

std::vector<HealthLog::Day> HealthLog::days (int most) const
{
    std::vector<Day> out;

    for (auto it = all.rbegin(); it != all.rend() && (int) out.size() < most; ++it)
        out.push_back (*it);

    return out;
}

HealthLog::Trend HealthLog::trend (juce::int64 nowMs) const
{
    struct Sum { int seconds = 0, trouble = 0, hot = 0, crashes = 0; };
    Sum recent, before;
    int testDays = 0;
    const auto dayMs = 24LL * 60 * 60 * 1000;
    juce::StringArray recentDates, beforeDates;

    for (int i = 0; i < 37; ++i)
        (i < 7 ? recentDates : beforeDates).addIfNotAlreadyThere (dateOf (nowMs - i * dayMs));

    for (const auto& d : all)
    {
        auto* s = recentDates.contains (d.date) ? &recent : beforeDates.contains (d.date) ? &before : nullptr;

        if (s != nullptr && d.test)
        {
            testDays += s == &recent ? 1 : 0;       // a test day counts on neither side
            continue;
        }

        if (s != nullptr)
        {
            s->seconds += d.seconds;
            s->trouble += d.trouble();
            s->hot += d.hot;
            s->crashes += d.crashes;
        }
    }

    Trend t;
    const auto leftOut = testDays == 0 ? juce::String()
                                       : " (" + juce::String (testDays) + (testDays == 1 ? " test day" : " test days") + " left out.)";

    if (recent.seconds < 60 && recent.crashes == 0)
    {
        if (testDays > 0)
            t.text = "Last 7 days: only test days." ;

        return t;
    }

    const auto hours = [] (int seconds) { return juce::String (seconds / 3600.0, 1) + (seconds == 3600 ? " hour" : " hours"); };
    const auto count = [] (int n, const char* one, const char* many) { return n == 0 ? juce::String ("no ") + many : juce::String (n) + " " + (n == 1 ? one : many); };
    const auto perHour = [] (int n, int seconds) { return seconds > 0 ? n * 3600.0 / seconds : 0.0; };

    t.text = "Last 7 days: " + count (recent.trouble, "dropout", "dropouts") + " in " + hours (recent.seconds) + " of running";

    if (recent.hot > 0)
        t.text << ", " << count (recent.hot, "second", "seconds") << " close to overload";

    if (recent.crashes > 0)
        t.text << ", " << count (recent.crashes, "crash", "crashes");

    t.text << ".";

    // "More often" needs enough to go on: three or more, and at more than twice the rate of the 30 days before
    // (or nothing before to compare with, when three in a first week is already worth a look).
    const bool enoughBefore = before.seconds >= 2 * 3600;
    const bool moreTrouble = recent.trouble >= 3 && (! enoughBefore || perHour (recent.trouble, recent.seconds) > 2.0 * perHour (before.trouble, before.seconds));
    const bool moreHot = recent.hot >= 10 && (! enoughBefore || perHour (recent.hot, recent.seconds) > 2.0 * perHour (before.hot, before.seconds));
    const bool moreCrashes = recent.crashes >= 2 && recent.crashes > before.crashes;

    if (enoughBefore)
    {
        t.text << " The 30 days before: " << count (before.trouble, "dropout", "dropouts") << " in " << hours (before.seconds);

        if (before.hot > 0)
            t.text << ", " << count (before.hot, "second", "seconds") << " close to overload";

        t.text << ".";
    }

    t.rising = moreTrouble || moreHot || moreCrashes;

    if (t.rising)
        t.text << (enoughBefore ? " More often than before: worth finding out why before it gets worse." : " Nothing earlier to compare with yet, but that is worth a look.");

    t.text << leftOut;

    return t;
}

juce::String HealthLog::toText() const
{
    juce::String t;
    t << "# Gig Rig health history: one line for each day the rig ran. Written by the app.\n";

    for (const auto& d : all)
        t << "day = " << d.date << " / seconds " << d.seconds << " / starts " << d.starts << " / crashes " << d.crashes
          << " / late " << d.late << " / dropouts " << d.dropouts << " / over " << d.over << " / hot " << d.hot << " / peak " << d.peak
          << (d.test ? " / test 1" : "") << "\n";       // written only when marked, so an unmarked file is as every build before wrote it

    return t;
}

void HealthLog::fromText (const juce::String& text)
{
    all.clear();

    for (const auto& line : juce::StringArray::fromLines (text))
    {
        if (! line.trimStart().startsWith ("day"))
            continue;

        auto parts = juce::StringArray::fromTokens (line.fromFirstOccurrenceOf ("=", false, false), "/", {});
        parts.trim();

        if (parts.isEmpty() || parts[0].length() != 10)
            continue;

        Day d;
        d.date = parts[0];

        for (int i = 1; i < parts.size(); ++i)
        {
            const auto key = parts[i].upToFirstOccurrenceOf (" ", false, false);
            const auto value = juce::jmax (0, parts[i].fromFirstOccurrenceOf (" ", false, false).getIntValue());

            if (key == "seconds")        d.seconds = value;
            else if (key == "starts")    d.starts = value;
            else if (key == "crashes")   d.crashes = value;
            else if (key == "late")      d.late = value;
            else if (key == "dropouts")  d.dropouts = value;
            else if (key == "over")      d.over = value;
            else if (key == "hot")       d.hot = value;
            else if (key == "peak")      d.peak = value;
            else if (key == "test")      d.test = value != 0;
        }

        all.push_back (d);
    }

    std::stable_sort (all.begin(), all.end(), [] (const Day& a, const Day& b) { return a.date < b.date; });
    dirty = dirtyTrouble = false;
}

bool HealthLog::load (const juce::File& f)
{
    if (! f.existsAsFile())
        return false;

    fromText (f.loadFileAsString());
    return true;
}

bool HealthLog::save (const juce::File& f)
{
    if (! (f.getParentDirectory().createDirectory() && f.replaceWithText (toText())))
        return false;

    dirty = dirtyTrouble = false;
    return true;
}

juce::String HealthLog::reportText (juce::int64 nowMs) const
{
    juce::String t;
    t << "HEALTH HISTORY (the Rig screen's History card; one line for each day the rig ran)\n";
    t << "  This run: " << runTrouble << (runTrouble == 1 ? " dropout, " : " dropouts, ") << runHot << (runHot == 1 ? " second" : " seconds") << " close to overload.\n";
    t << "  Sound the interface took: " << (runShort == 0 ? juce::String ("all of it, by the clock.")
                                                           : "TOO LITTLE, " + juce::String (runShort) + (runShort == 1 ? " time" : " times") + " (last " + juce::String (lastShortPercent)
                                                                 + "% of what the sample rate calls for): sound is missing, use a bigger buffer.") << "\n";
    t << "  First " << startSeconds << " s of sound this run: " << startTrouble << (startTrouble == 1 ? " dropout, " : " dropouts, ") << startOver
      << (startOver == 1 ? " block" : " blocks") << " over time, " << startHot << (startHot == 1 ? " second" : " seconds") << " close to overload"
      << (runSeconds < startSeconds ? " (still counting)." : startTrouble + startOver + startHot == 0 ? ": a clean start." : ": not clean.") << "\n";
    const auto tr = trend (nowMs);
    t << "  " << (tr.text.isNotEmpty() ? tr.text : juce::String ("Not enough running in the last 7 days to say anything yet.")) << "\n";

    for (const auto& d : days (14))
        t << "  " << d.date << ": ran " << juce::String (d.seconds / 3600.0, 1) << " h, late blocks " << d.late << ", driver dropouts " << d.dropouts
          << ", blocks over time " << d.over << ", seconds close to overload " << d.hot << ", busiest " << d.peak << "%, starts " << d.starts
          << ", crashes " << d.crashes << (d.test ? "  (a test day: left out of the comparison)" : "") << "\n";

    return t;
}

// ------------------------------------------------------------------------------------------------ the watch

HealthWatch::HealthWatch (AudioEngine& e) : engine (e), file (Backup::defaultSettings().getChildFile (HealthLog::fileName))
{
    log.load (file);
}

HealthWatch::~HealthWatch()
{
    stopTimer();

    if (log.unsaved())
        log.save (file);
}

void HealthWatch::begin (bool cameBack)
{
    savedMs = juce::Time::currentTimeMillis();
    log.noteStart (savedMs, cameBack);
    log.save (file);
    engine.takeRecentLoad();
    startTimer (1000);
}

void HealthWatch::timerCallback()
{
    const auto now = juce::Time::currentTimeMillis();
    const auto stats = engine.dropoutStats();
    HealthLog::Now n;
    n.open = engine.isOpen();
    n.late = stats.lateCallbacks;
    n.dropouts = stats.driverDropouts;
    n.over = stats.overTimeBlocks;
    n.load = engine.takeRecentLoad();
    n.behind = engine.takeRecentBehind();
    n.run = engine.takeRecentRun();
    n.samples = engine.samplesRun();
    n.rate = engine.sampleRate();
    log.feed (now, n);

    // Trouble is on the drive within a few seconds (a crash straight after it must not lose it); the rest every five minutes.
    if (log.unsavedTrouble() && troubleSeenMs == 0)
        troubleSeenMs = now;

    if ((troubleSeenMs != 0 && now - troubleSeenMs > 5000) || (log.unsaved() && now - savedMs > 5 * 60 * 1000))
    {
        log.save (file);
        savedMs = now;
        troubleSeenMs = 0;
    }
}

// ------------------------------------------------------------------------------------------------ the clock

namespace rigclock
{
    juce::File file()
    {
        return fileOverride != juce::File() ? fileOverride : Backup::defaultSettings().getChildFile ("clock.txt");
    }

    // Read once and kept: the screens ask for the time many times a second.
    static juce::File cachedFor;
    static int cached = 0;
    static bool cachedYet = false;

    static int readShift()
    {
        for (const auto& line : juce::StringArray::fromLines (file().loadFileAsString()))
            if (line.upToFirstOccurrenceOf ("=", false, false).trim() == "shift minutes")
                return juce::jlimit (-maxShift, maxShift, line.fromFirstOccurrenceOf ("=", false, false).trim().getIntValue());

        return 0;
    }

    int shiftMinutes()
    {
        if (! cachedYet || cachedFor != file())
        {
            cachedFor = file();
            cached = readShift();
            cachedYet = true;
        }

        return cached;
    }

    bool setShift (int minutes)
    {
        const auto f = file();
        cachedYet = false;

        if (minutes == 0)
            return ! f.existsAsFile() || f.deleteFile();

        return f.getParentDirectory().createDirectory()
            && f.replaceWithText ("shift minutes = " + juce::String (juce::jlimit (-maxShift, maxShift, minutes)) + "\n");
    }

    int minutesNow (juce::int64 nowMs)
    {
        const juce::Time t (nowMs);
        return ((t.getHours() * 60 + t.getMinutes() + shiftMinutes()) % 1440 + 1440) % 1440;
    }

    juce::String text (int m)
    {
        const int hour = (m / 60) % 24, shown = hour % 12 == 0 ? 12 : hour % 12;
        return juce::String (shown) + ":" + juce::String (m % 60).paddedLeft ('0', 2) + (hour < 12 ? " am" : " pm");
    }
}

} // namespace gigrig
