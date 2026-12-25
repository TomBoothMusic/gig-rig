#include "Brightness.h"
#include "Launch.h"
#include "HealthLog.h"

#include <cmath>

namespace gigrig
{

//==============================================================================
/** Runs the ddc command away from the message thread: it can take a second. Only ever started when the main screen
    is set to dim over its video lead. */
class Brightness::DdcThread final : public juce::Thread
{
public:
    explicit DdcThread (Brightness& b) : juce::Thread ("screen brightness"), owner (b) {}

    void run() override
    {
        while (! threadShouldExit())
        {
            if (! owner.serviceDdc())
                wait (-1);
        }
    }

private:
    Brightness& owner;
};

/** The usual way on Linux: the ddcutil program talks to the screen down its HDMI lead. */
static juce::String ddcutilSet (int value)
{
   #if JUCE_LINUX
    // launch::run, never juce::ChildProcess: see Launch.h (starting a program the ordinary way makes the sound wait).
    const auto ran = launch::run (juce::StringArray { "ddcutil", "setvcp", "10", juce::String (value), "--noverify" }, 8000);

    if (! ran.started || ran.exitCode == 127)
        return "The ddcutil program is not installed. Run linux/screen-dimming.sh once.";

    if (! ran.finished)
        return "The screen did not answer within 8 seconds.";

    const auto said = ran.said.trim();

    if (ran.exitCode != 0)
        return "The screen did not take the setting. ddcutil said: " + (said.isEmpty() ? juce::String ("nothing") : said.replace ("\n", " ").substring (0, 200));

    return {};
   #else
    juce::ignoreUnused (value);
    return "Dimming over the video lead is built for the rig computer (Linux) only.";
   #endif
}

//==============================================================================
Brightness::Brightness() = default;

Brightness::~Brightness()
{
    stopTimer();

    if (ddcThread != nullptr)
    {
        ddcThread->signalThreadShouldExit();
        ddcThread->notify();
        ddcThread->stopThread (10000);
    }
}

Brightness::Settings Brightness::tidy (Settings s)
{
    s.mode = juce::jlimit (0, (int) numModes - 1, s.mode);
    s.mainHow = juce::jlimit (0, (int) numMainHows - 1, s.mainHow);
    s.switchHow = juce::jlimit (0, (int) numSwitchHows - 1, s.switchHow);
    s.wakeSeconds = juce::jlimit (3, 120, s.wakeSeconds);
    s.nightBy = juce::jlimit (0, (int) numNightBys - 1, s.nightBy);
    s.nightMinutes = juce::jlimit (0, 1439, s.nightMinutes);
    s.latitude = std::isfinite (s.latitude) ? juce::jlimit (-90.0, 90.0, s.latitude) : -42.88;
    s.longitude = std::isfinite (s.longitude) ? juce::jlimit (-180.0, 180.0, s.longitude) : 147.33;

    for (auto& p : s.main)      p = dimmer::clampPercent (p);
    for (auto& p : s.switches)  p = dimmer::clampPercent (p);

    return s;
}

int Brightness::levelInUse (const Settings& s, bool mainScreen, bool isDark)
{
    const auto& levels = mainScreen ? s.main : s.switches;
    const int own = levels[(size_t) juce::jlimit (0, (int) numModes - 1, s.mode)];
    // On a bank after dark there is no call for a screen brighter than Night's.
    return s.mode == saver && isDark && s.nightBy != nightByHand ? juce::jmin (own, levels[night]) : own;
}

Brightness::Output Brightness::outputFor (const Settings& given, bool awake, bool isDark)
{
    const auto s = tidy (given);
    const int inUse = levelInUse (s, true, isDark);
    // Awake, the main screen goes to its Day brightness (never dimmer than the set-up in use). The small screens stay.
    const int mainPercent = awake && s.wake ? juce::jmax (s.main[day], inUse) : inUse;
    const int switchPercent = levelInUse (s, false, isDark);

    Output o;
    o.pagePercent = s.mainHow == mainByPicture ? mainPercent : 100;
    o.mainWireLevel = s.mainHow == mainByWire ? dimmer::levelForPercent (mainPercent) : dimmer::full;
    o.ddc = s.mainHow == mainByDdc ? juce::jlimit (1, 100, (dimmer::lightForPercent (mainPercent) + 50) / 100) : -1;
    o.backlightLevel = s.switchHow == switchByBacklight ? dimmer::levelForPercent (switchPercent) : dimmer::full;
    o.pictureLevel = s.switchHow == switchByPicture ? dimmer::levelForPercent (switchPercent) : dimmer::full;
    return o;
}

bool Brightness::canWake() const noexcept
{
    return now.wake && levelInUse (now, true, dark == 1) < now.main[day];
}

void Brightness::push()
{
    const auto out = output();

    if (everPushed && out == lastOut)
        return;

    // Leaving the video lead's way: the screen is put back to full once, so it is not left dim with no control over it.
    const bool leavingDdc = everPushed && lastOut.ddc >= 0 && out.ddc < 0;
    const int wanted = out.ddc >= 0 ? out.ddc : leavingDdc ? 100 : -1;

    if (wanted >= 0)
    {
        ddcWanted = wanted;

        if (realThreads)
        {
            if (ddcThread == nullptr)
            {
                ddcThread = std::make_unique<DdcThread> (*this);
                ddcThread->startThread (juce::Thread::Priority::low);
            }

            ddcThread->notify();
        }
    }

    lastOut = out;
    everPushed = true;

    if (onOutput != nullptr)
        onOutput (out);
}

bool Brightness::serviceDdc()
{
    const int wanted = ddcWanted.load();

    if (wanted < 0 || wanted == ddcDone)
        return false;

    const auto said = runDdc != nullptr ? runDdc (wanted) : ddcutilSet (wanted);
    ddcDone = wanted;       // a failure is not tried again until the level next changes: a screen that cannot do it is not asked ten times a second

    const juce::ScopedLock sl (ddcLock);
    ++ddcTries;
    ddcSaid = said.isEmpty() ? "Set to " + juce::String (wanted) + " of 100." : said;
    return true;
}

juce::String Brightness::ddcResult() const
{
    const juce::ScopedLock sl (ddcLock);
    return ddcSaid;
}

void Brightness::setSettings (const Settings& s)
{
    const auto to = tidy (s);
    const bool changed = ! (to == now);
    const bool clockChanged = to.nightBy != now.nightBy || to.nightMinutes != now.nightMinutes
                           || to.latitude != now.latitude || to.longitude != now.longitude;
    const bool wireSwitchedOn = to.saverByWire && ! now.saverByWire;
    now = to;

    if (clockChanged)
    {
        dark = -1;              // the clock's next turn starts afresh, and acts at once
        timesKnown = false;
    }

    if (wireSwitchedOn)
        actOnPower (0);         // what the wire says now counts as news

    if (! canWake())
        awakeUntil = 0;

    if (changed)
        saveState();

    push();

    if (realThreads && ! isTimerRunning())
        startTimer (1000);
}

void Brightness::setMode (int mode)
{
    auto s = now;
    s.mode = mode;
    awakeUntil = 0;         // a set-up picked by hand shows as itself at once
    setSettings (s);
}

void Brightness::setLevel (bool mainScreen, int percent)
{
    auto s = now;
    (mainScreen ? s.main : s.switches)[(size_t) s.mode] = percent;

    if (mainScreen)
        awakeUntil = 0;     // so the level being set is the level seen

    setSettings (s);
}

void Brightness::wake (juce::int64 nowMs)
{
    if (! canWake())
        return;

    if (awakeUntil == 0)
        ++woken;

    awakeUntil = juce::jmax ((juce::int64) 1, nowMs + now.wakeSeconds * 1000);

    if (realThreads)
        startTimer (250);       // while awake, so it dims on time

    push();
}

void Brightness::tick (juce::int64 nowMs)
{
    if (awakeUntil != 0 && nowMs >= awakeUntil)
    {
        awakeUntil = 0;
        push();
    }

    if (awakeUntil == 0 && realThreads)
        startTimer (1000);      // back to once a second: only the clock is being watched
}

void Brightness::timerCallback()
{
    const auto ms = juce::Time::currentTimeMillis();
    tick (ms);

    // The rig's clock is the computer's plus Tom's shift (HealthLog.h, rigclock), so sunset moves with the shift too.
    const int shift = rigclock::shiftMinutes();
    const juce::Time shown (ms + (juce::int64) shift * 60000);
    clockTick (rigclock::minutesNow (ms), shown.getDayOfYear(), juce::Time (ms).getUTCOffsetSeconds() / 60 + shift);
}

//==============================================================================
// Night by the clock.

Brightness::SunTimes Brightness::sunTimes (int dayOfYear, double latitude, double longitude)
{
    // The usual short sums for the sun's place in the sky (the ones the US weather service publishes): good to a
    // couple of minutes, which is plenty for dimming a screen.
    const double pi = juce::MathConstants<double>::pi;
    const double g = 2.0 * pi / 365.0 * (double) dayOfYear;
    const double clockAgainstSun = 229.18 * (0.000075 + 0.001868 * std::cos (g) - 0.032077 * std::sin (g) - 0.014615 * std::cos (2 * g) - 0.040849 * std::sin (2 * g));
    const double tilt = 0.006918 - 0.399912 * std::cos (g) + 0.070257 * std::sin (g) - 0.006758 * std::cos (2 * g) + 0.000907 * std::sin (2 * g)
                      - 0.002697 * std::cos (3 * g) + 0.00148 * std::sin (3 * g);
    const double lat = latitude * pi / 180.0;
    // 90.833 degrees: the sun's top edge on the horizon, with the air's bending of the light.
    const double c = std::cos (90.833 * pi / 180.0) / (std::cos (lat) * std::cos (tilt)) - std::tan (lat) * std::tan (tilt);

    if (! std::isfinite (c) || c < -1.0 || c > 1.0)
        return {};              // no sunrise or no sunset that day (far north or south)

    const double halfDay = std::acos (c) * 180.0 / pi;
    const auto wrapped = [] (double minutes) { return ((juce::roundToInt (minutes) % 1440) + 1440) % 1440; };

    SunTimes t;
    t.ok = true;
    t.riseUtc = wrapped (720.0 - 4.0 * (longitude + halfDay) - clockAgainstSun);
    t.setUtc = wrapped (720.0 - 4.0 * (longitude - halfDay) - clockAgainstSun);
    return t;
}

Brightness::NightTimes Brightness::nightTimes (const Settings& given, int dayOfYear, int utcOffsetMinutes)
{
    const auto s = tidy (given);
    const auto sun = sunTimes (dayOfYear, s.latitude, s.longitude);
    const auto local = [utcOffsetMinutes] (int utc) { return (((utc + utcOffsetMinutes) % 1440) + 1440) % 1440; };

    NightTimes t;
    t.bySun = s.nightBy == nightBySunset && sun.ok;
    t.begins = t.bySun ? local (sun.setUtc) : s.nightMinutes;
    t.ends = sun.ok ? local (sun.riseUtc) : 6 * 60;
    return t;
}

bool Brightness::isDarkAt (int m, const NightTimes& t)
{
    // The usual case: Night begins in the evening and ends the next morning, so it wraps round midnight.
    return t.begins > t.ends ? (m >= t.begins || m < t.ends) : (m >= t.begins && m < t.ends);
}

void Brightness::changeModeByItself (int mode)
{
    auto s = now;
    s.mode = mode;
    awakeUntil = 0;
    setSettings (s);
}

void Brightness::clockTick (int minutesAfterMidnight, int dayOfYear, int utcOffsetMinutes)
{
    if (now.nightBy == nightByHand)
    {
        if (dark != -1)
        {
            dark = -1;
            timesKnown = false;
            push();
        }

        return;
    }

    times = nightTimes (now, dayOfYear, utcOffsetMinutes);
    timesKnown = true;
    const int is = isDarkAt (minutesAfterMidnight, times) ? 1 : 0;

    if (is == dark)
        return;

    dark = is;

    // Only Day and Night follow the clock. Saver stays Saver (its levels take the dark into account by themselves).
    if (is == 1 && now.mode == day)
    {
        lastByItself = "Night by the clock at " + rigclock::text (minutesAfterMidnight) + ".";
        changeModeByItself (night);
    }
    else if (is == 0 && now.mode == night)
    {
        lastByItself = "Day by the clock at " + rigclock::text (minutesAfterMidnight) + ".";
        changeModeByItself (day);
    }
    else
    {
        if (! canWake())
            awakeUntil = 0;

        push();
    }
}

juce::String Brightness::nightText() const
{
    if (now.nightBy == nightByHand || ! timesKnown)
        return {};

    return "Night at " + rigclock::text (times.begins) + (now.nightBy == nightBySunset ? (times.bySun ? " (sunset)" : " (no sunset today, so the set time)") : "")
         + ", Day at " + rigclock::text (times.ends) + ".";
}

//==============================================================================
// Saver by the power sense wire.

void Brightness::powerHeard (int value)
{
    if (value != power::onMains && value != power::onBank)
        return;

    ++powerHeardTimes;
    const int was = heardPower;
    heardPower = value;

    if (was != value)
        actOnPower (was);
}

void Brightness::batteryHeard (int value, juce::uint32 nowMs)
{
    if (value < 0 || value > 127)
        return;

    ++batteryHeardTimes;
    heardBattery = value;
    batteryHeardAt = nowMs;
}

int Brightness::batteryMillivoltsAt (juce::uint32 nowMs) const noexcept
{
    if (batteryHeardTimes == 0 || (juce::uint32) (nowMs - batteryHeardAt) > batteryStaleMs)
        return 0;

    return power::batteryMillivolts (heardBattery);
}

void Brightness::actOnPower (int was)
{
    juce::ignoreUnused (was);

    if (! now.saverByWire || heardPower == 0)
        return;

    if (heardPower == power::onBank)
    {
        if (now.mode != saver)
        {
            beforeSaver = now.mode;
            lastByItself = "Saver, because the mains went.";
            changeModeByItself (saver);
        }
    }
    else if (now.mode == saver)
    {
        // Back on the mains: what the clock says if it is being asked, else what was in use before.
        lastByItself = "Out of Saver, because the mains is on.";
        changeModeByItself (dark >= 0 ? (dark == 1 ? night : day) : beforeSaver == saver ? day : beforeSaver);
    }
}

//==============================================================================
juce::String Brightness::modeWord (int mode)        { return mode == night ? "night" : mode == saver ? "saver" : "day"; }
juce::String Brightness::modeLabel (int mode)       { return mode == night ? "Night" : mode == saver ? "Saver" : "Day"; }
juce::String Brightness::mainHowWord (int how)      { return how == mainByDdc ? "ddc" : how == mainByWire ? "wire" : "picture"; }
juce::String Brightness::switchHowWord (int how)    { return how == switchByBacklight ? "backlight" : "picture"; }
juce::String Brightness::nightByWord (int by)       { return by == nightBySunset ? "sunset" : by == nightByTime ? "time" : "off"; }

int Brightness::modeFromWord (const juce::String& word)
{
    for (int m = 0; m < numModes; ++m)
        if (word.trim().equalsIgnoreCase (modeWord (m)))
            return m;

    return -1;
}

juce::String Brightness::note() const
{
    const bool open = controllerOpen == nullptr || controllerOpen();
    const bool mainNeedsLead = now.mainHow == mainByWire;
    const bool switchesDimmed = now.switches[(size_t) now.mode] < 100;

    if (now.mainHow == mainByDdc)
    {
        const auto said = ddcResult();

        if (said.isNotEmpty() && ! said.startsWith ("Set to"))
            return "Main screen: " + said;
    }

    if (! open && (mainNeedsLead || switchesDimmed))
        return "Nothing is being sent to the board's controller, so " + juce::String (mainNeedsLead ? "these levels do" : "the switch screens' level does")
             + " not reach it. Tick Send on the laptop's Switch screens tab.";

    if (now.saverByWire && heardPower == 0)
        return "Saver by itself is on, but the board's controller has not said what the rig runs from (no controller, or one with an older program).";

    if (now.mode == saver && (now.mainHow == mainByPicture || now.switchHow == switchByPicture))
        return "A darkened picture saves no power. Only a dimmed backlight does (DDC, Wire, Backlight).";

    return {};
}

juce::String Brightness::reportText() const
{
    juce::String t;
    t << "=== Screen brightness (how bright the screens look, 10 to 100) ===\n";
    t << "In use: " << modeLabel (now.mode) << ". Main screen " << now.main[(size_t) now.mode] << ", switch screens " << now.switches[(size_t) now.mode] << ".";

    for (int m = 0; m < numModes; ++m)
        t << (m == 0 ? " Set-ups: " : ", ") << modeLabel (m) << " " << now.main[(size_t) m] << " / " << now.switches[(size_t) m];

    t << ".\n";
    t << "The main screen dims by: "
      << (now.mainHow == mainByDdc ? "its own backlight, over the video lead (ddc)" : now.mainHow == mainByWire ? "a wire from the controller's pin 7 (wire)" : "the page darkening itself (picture)")
      << ". The switch screens dim by: "
      << (now.switchHow == switchByBacklight ? "a transistor on the controller's pin 6 (backlight)" : "the controller darkening their picture (picture)") << ".\n";

    const auto out = output();
    t << "Going out now: the page at " << out.pagePercent << "%, to the controller main wire " << out.mainWireLevel << ", backlight " << out.backlightLevel
      << ", picture " << out.pictureLevel << " (each of 127)"
      << (controllerOpen != nullptr ? (controllerOpen() ? juce::String (", and the lead to the controller is open") : juce::String (", but nothing is being sent to the controller")) : juce::String()) << ".\n";
    t << "Wake: " << (now.wake ? "on, " + juce::String (now.wakeSeconds) + " seconds" : juce::String ("off")) << ". Woken " << woken
      << (woken == 1 ? " time" : " times") << " since the start" << (isAwake() ? ", and awake now" : "") << ".\n";

    t << "Night by itself: " << (now.nightBy == nightBySunset ? "at sunset" : now.nightBy == nightByTime ? "at " + rigclock::text (now.nightMinutes) : juce::String ("off"));

    if (now.nightBy != nightByHand)
        t << " (place " << juce::String (now.latitude, 2) << ", " << juce::String (now.longitude, 2) << "). "
          << (timesKnown ? nightText() + " The clock says it is " + (dark == 1 ? "dark" : "light") + " now." : juce::String ("The clock has not been asked yet."));
    else
        t << ".";

    t << "\n";
    t << "Saver by itself (power sense wire): " << (now.saverByWire ? "on" : "off") << ". The controller says: "
      << (heardPower == power::onMains ? "mains" : heardPower == power::onBank ? "no mains (bank, or no wire fitted)" : "nothing yet")
      << " (heard " << powerHeardTimes << (powerHeardTimes == 1 ? " time" : " times") << ").\n";

    {
        const int mv = batteryMillivolts();
        t << "Battery (wire on pin 23): ";

        if (mv > 0)
            t << juce::String (mv / 1000.0, 1) << " V, about " << power::batteryPercent (mv) << "%"
              << (power::batteryPercent (mv) <= power::batteryVeryLowPercent ? " (very low)" : power::batteryPercent (mv) <= power::batteryLowPercent ? " (low)" : "");
        else
            t << (batteryHeardTimes == 0 ? "nothing heard (no controller, or one with an older program)"
                                         : heardBattery == power::batteryNone ? "none (no wire, or the plug out)" : "nothing heard lately");

        t << " (heard " << batteryHeardTimes << (batteryHeardTimes == 1 ? " time" : " times") << ").\n";
    }

    if (lastByItself.isNotEmpty())
        t << "Last change made by itself: " << lastByItself << "\n";

    if (now.mainHow == mainByDdc || ddcResult().isNotEmpty())
    {
        const juce::ScopedLock sl (ddcLock);
        t << "Video lead (ddc): " << (ddcSaid.isEmpty() ? juce::String ("not tried yet") : ddcSaid) << " Tries: " << ddcTries << ".\n";
    }

    const auto n = note();

    if (n.isNotEmpty())
        t << "Note: " << n << "\n";

    return t;
}

//==============================================================================
juce::File Brightness::stateFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("GigRig").getChildFile (fileName);
}

juce::String Brightness::stateText() const
{
    juce::String t;
    t << "# How bright the board's screens are (docs/brightness.md). 10 to 100 is how bright a screen looks.\n";
    t << "mode = " << modeWord (now.mode) << "\n";

    for (int m = 0; m < numModes; ++m)
    {
        t << modeWord (m) << " main = " << now.main[(size_t) m] << "\n";
        t << modeWord (m) << " switches = " << now.switches[(size_t) m] << "\n";
    }

    t << "main by = " << mainHowWord (now.mainHow) << "\n";
    t << "switches by = " << switchHowWord (now.switchHow) << "\n";
    t << "wake = " << (now.wake ? "on" : "off") << "\n";
    t << "wake seconds = " << now.wakeSeconds << "\n";
    t << "# Night by itself: off, sunset (worked out for the place below) or time.\n";
    t << "night by = " << nightByWord (now.nightBy) << "\n";
    t << "night time = " << now.nightMinutes / 60 << ":" << juce::String (now.nightMinutes % 60).paddedLeft ('0', 2) << "\n";
    t << "latitude = " << juce::String (now.latitude, 2) << "\n";
    t << "longitude = " << juce::String (now.longitude, 2) << "\n";
    t << "# Saver by itself from the power sense wire: hand or wire.\n";
    t << "saver by = " << (now.saverByWire ? "wire" : "hand") << "\n";
    return t;
}

void Brightness::loadStateText (const juce::String& text)
{
    Settings s;

    for (const auto& line : juce::StringArray::fromLines (text))
    {
        if (line.trimStart().startsWithChar ('#') || ! line.containsChar ('='))
            continue;

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim().toLowerCase();

        if (key == "mode")
        {
            const int m = modeFromWord (value);
            if (m >= 0) s.mode = m;
        }
        else if (key == "main by")
        {
            for (int h = 0; h < numMainHows; ++h)
                if (value == mainHowWord (h)) s.mainHow = h;
        }
        else if (key == "switches by")
        {
            for (int h = 0; h < numSwitchHows; ++h)
                if (value == switchHowWord (h)) s.switchHow = h;
        }
        else if (key == "wake")             s.wake = value != "off";
        else if (key == "wake seconds")     s.wakeSeconds = value.getIntValue();
        else if (key == "night by")
        {
            for (int b = 0; b < numNightBys; ++b)
                if (value == nightByWord (b)) s.nightBy = b;
        }
        else if (key == "night time")       s.nightMinutes = value.upToFirstOccurrenceOf (":", false, false).getIntValue() * 60 + value.fromFirstOccurrenceOf (":", false, false).getIntValue();
        else if (key == "latitude")         s.latitude = value.getDoubleValue();
        else if (key == "longitude")        s.longitude = value.getDoubleValue();
        else if (key == "saver by")         s.saverByWire = value == "wire";
        else
        {
            for (int m = 0; m < numModes; ++m)
            {
                if (key == modeWord (m) + " main")       s.main[(size_t) m] = value.getIntValue();
                if (key == modeWord (m) + " switches")   s.switches[(size_t) m] = value.getIntValue();
            }
        }
    }

    now = tidy (s);
    awakeUntil = 0;
    dark = -1;
    timesKnown = false;
    push();

    if (realThreads && ! isTimerRunning())
        startTimer (1000);
}

void Brightness::saveState() const
{
    if (! memoryOnDisk.load())
        return;

    const auto file = stateFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (stateText());
}

} // namespace gigrig
