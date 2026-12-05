#include "Brightness.h"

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
    juce::ChildProcess process;

    if (! process.start (juce::StringArray { "ddcutil", "setvcp", "10", juce::String (value), "--noverify" }))
        return "The ddcutil program is not installed. Run linux/screen-dimming.sh once.";

    if (! process.waitForProcessToFinish (8000))
    {
        process.kill();
        return "The screen did not answer within 8 seconds.";
    }

    const auto said = process.readAllProcessOutput().trim();

    if (process.getExitCode() != 0)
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

    for (auto& p : s.main)      p = dimmer::clampPercent (p);
    for (auto& p : s.switches)  p = dimmer::clampPercent (p);

    return s;
}

Brightness::Output Brightness::outputFor (const Settings& given, bool awake)
{
    const auto s = tidy (given);
    const int mode = s.mode;
    // Awake, the main screen goes to its Day brightness (never dimmer than the set-up in use). The small screens stay.
    const int mainPercent = awake && s.wake ? juce::jmax (s.main[day], s.main[(size_t) mode]) : s.main[(size_t) mode];
    const int switchPercent = s.switches[(size_t) mode];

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
    return now.wake && now.main[(size_t) now.mode] < now.main[day];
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
    now = to;

    if (! canWake())
        awakeUntil = 0;

    if (changed)
        saveState();

    push();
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
        startTimer (250);

    push();
}

void Brightness::tick (juce::int64 nowMs)
{
    if (awakeUntil != 0 && nowMs >= awakeUntil)
    {
        awakeUntil = 0;
        push();
    }

    if (awakeUntil == 0)
        stopTimer();
}

void Brightness::timerCallback()
{
    tick (juce::Time::currentTimeMillis());
}

//==============================================================================
juce::String Brightness::modeWord (int mode)        { return mode == night ? "night" : mode == saver ? "saver" : "day"; }
juce::String Brightness::modeLabel (int mode)       { return mode == night ? "Night" : mode == saver ? "Saver" : "Day"; }
juce::String Brightness::mainHowWord (int how)      { return how == mainByDdc ? "ddc" : how == mainByWire ? "wire" : "picture"; }
juce::String Brightness::switchHowWord (int how)    { return how == switchByBacklight ? "backlight" : "picture"; }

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
    push();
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
