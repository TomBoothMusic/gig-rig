#include "SlowBlockWatch.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#if defined (__linux__)
 #ifndef _GNU_SOURCE
  #define _GNU_SOURCE
 #endif
 #include <cerrno>
 #include <fcntl.h>
 #include <fstream>
 #include <sched.h>
 #include <sstream>
 #include <sys/resource.h>
 #include <time.h>
 #include <unistd.h>
#endif

namespace gigrig
{

unsigned SlowBlockWatch::flagsFor (const Row& row, double periodMs) noexcept
{
    unsigned f = 0;

    if (row.speedStart < slowSpeed || row.speedEnd < slowSpeed)     f |= slowCpu;
    if (row.coreBefore >= 0 && row.core != row.coreBefore)          f |= moved;
    if (row.pushed > 0)                                             f |= pushedAside;
    if (row.waited > 0)                                             f |= waitedFor;
    if (row.faults > 0)                                             f |= fetched;
    if (row.wallMs - row.workedMs > periodMs * heldShare)           f |= held;

    return f;
}

void SlowBlockWatch::keepWorst (Row* rows, int& count, const Row& row) noexcept
{
    int at = count;

    while (at > 0 && rows[at - 1].wallMs < row.wallMs)
        --at;

    if (at >= numWorst)
        return;

    const int last = std::min (count, numWorst - 1);

    for (int i = last; i > at; --i)
        rows[i] = rows[i - 1];

    rows[at] = row;
    count = std::min (count + 1, numWorst);
}

void SlowBlockWatch::hottest (const float* ms, const float* usualMs, int count, Row::Hot* hot) noexcept
{
    for (int h = 0; h < Row::numHot; ++h)
        hot[h] = {};

    for (int i = 0; i < count; ++i)
    {
        const float over = ms[i] - usualMs[i];

        if (over <= 0.0f)
            continue;

        // Into its place, furthest over first; the last one falls off the end.
        for (int h = 0; h < Row::numHot; ++h)
            if (hot[h].piece < 0 || over > hot[h].ms - hot[h].usualMs)
            {
                for (int k = Row::numHot - 1; k > h; --k)
                    hot[k] = hot[k - 1];

                hot[h] = { i, ms[i], usualMs[i] };
                break;
            }
    }
}

int SlowBlockWatch::chiefPiece (const Row& row) noexcept
{
    if (row.hot[0].piece < 0)
        return -1;

    const double extra = row.wallMs - (double) row.usualTotalMs;
    const double itsOwn = (double) row.hot[0].ms - (double) row.hot[0].usualMs;
    return extra > 0.0 && itsOwn >= 0.5 * extra ? row.hot[0].piece : -1;
}

#if defined (__linux__)

namespace
{
    double nowNs (clockid_t clock) noexcept
    {
        timespec t {};
        clock_gettime (clock, &t);
        return (double) t.tv_sec * 1.0e9 + (double) t.tv_nsec;
    }

    std::string readFirstLine (const std::string& path)
    {
        std::ifstream in (path);
        std::string line;
        std::getline (in, line);

        while (! line.empty() && (line.back() == '\n' || line.back() == ' ' || line.back() == '\r'))
            line.pop_back();

        return line;
    }

    std::string cpuPath (int cpu, const char* leaf)
    {
        return "/sys/devices/system/cpu/cpu" + std::to_string (cpu) + "/" + leaf;
    }
}

float SlowBlockWatch::timeTheSum() noexcept
{
    // A short sum that cannot be hurried: each step needs the one before. About a microsecond at full speed.
    const double before = nowNs (CLOCK_MONOTONIC);
    std::uint64_t x = seed;

    for (int i = 0; i < 1200; ++i)
    {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }

    sink = x;
    const double took = nowNs (CLOCK_MONOTONIC) - before;

    if (took <= 0.0)
        return 1.0f;

    if (took < bestNs)
        bestNs = took;

    return (float) std::min (1.0, bestNs / took);
}

void SlowBlockWatch::applyCore() noexcept
{
    const int want = wantCore.load (std::memory_order_relaxed);

    if (want == appliedCore)
        return;

    auto* original = reinterpret_cast<cpu_set_t*> (originalMask);
    static_assert (sizeof (originalMask) >= sizeof (cpu_set_t), "room for the system's own set of cores");

    if (! haveOriginalMask)
        haveOriginalMask = sched_getaffinity (0, sizeof (cpu_set_t), original) == 0;

    int error = 0;

    if (want >= 0)
    {
        cpu_set_t one;
        CPU_ZERO (&one);
        CPU_SET (want, &one);

        if (sched_setaffinity (0, sizeof (one), &one) != 0)
            error = errno;
    }
    else if (haveOriginalMask)
    {
        if (sched_setaffinity (0, sizeof (cpu_set_t), original) != 0)
            error = errno;
    }

    appliedCore = want;

    if (! busy.test_and_set (std::memory_order_acquire))
    {
        live.oneCore = error == 0 ? want : -1;
        live.oneCoreError = error;
        busy.clear (std::memory_order_release);
    }
}

void SlowBlockWatch::begin() noexcept
{
    applyCore();

    if (resetAsked.exchange (false))
    {
        if (! busy.test_and_set (std::memory_order_acquire))
        {
            const int core = live.oneCore, error = live.oneCoreError;
            live = Summary();
            live.oneCore = core;
            live.oneCoreError = error;
            busy.clear (std::memory_order_release);
            speedSum = 0.0;
        }
        else
        {
            resetAsked.store (true);        // the report is reading: next block
        }
    }

    rusage use {};
    mark.good = getrusage (RUSAGE_THREAD, &use) == 0;
    mark.faults = use.ru_minflt + use.ru_majflt;
    mark.pushed = use.ru_nivcsw;
    mark.waited = use.ru_nvcsw;
    mark.core = sched_getcpu();
    mark.speed = timeTheSum();
    mark.cpuNs = nowNs (CLOCK_THREAD_CPUTIME_ID);
    mark.startNs = nowNs (CLOCK_MONOTONIC);
}

void SlowBlockWatch::end (double periodSeconds, double wallSeconds, double atSeconds, const BlockLaps* laps) noexcept
{
    if (! mark.good || periodSeconds <= 0.0)
        return;

    const double workedNs = nowNs (CLOCK_THREAD_CPUTIME_ID) - mark.cpuNs;
    const bool wasSlow = wallSeconds > periodSeconds;
    const bool wasMoved = lastCore >= 0 && mark.core != lastCore;

    Row row;

    if (wasSlow)
    {
        rusage use {};
        getrusage (RUSAGE_THREAD, &use);

        row.atSeconds = atSeconds;
        row.wallMs = wallSeconds * 1000.0;
        row.workedMs = workedNs * 1.0e-6;
        row.loadPercent = 100.0 * wallSeconds / periodSeconds;
        row.coreBefore = lastCore;
        row.core = mark.core;
        row.speedStart = mark.speed;
        row.speedEnd = timeTheSum();
        row.pushed = (int) (use.ru_nivcsw - mark.pushed);
        row.waited = (int) (use.ru_nvcsw - mark.waited);
        row.faults = (int) (use.ru_minflt + use.ru_majflt - mark.faults);
    }

    // Where the time went. Whatever no piece claimed (the watch itself, the meters, the checks round the engine) is "the rest".
    const bool lapped = laps != nullptr && laps->on;

    if (lapped)
    {
        float ms[BlockLaps::count];
        float claimed = 0.0f;

        for (int i = 0; i < BlockLaps::count; ++i)
            claimed += (ms[i] = laps->ms[i]);

        ms[BlockLaps::rest] += std::max (0.0f, (float) (wallSeconds * 1000.0) - claimed);

        if (wasSlow)
        {
            hottest (ms, usualMs, BlockLaps::count, row.hot);

            for (const float u : usualMs)
                row.usualTotalMs += u;
        }
        else if (! usualStarted)
        {
            std::copy (ms, ms + BlockLaps::count, usualMs);
            usualStarted = true;
        }
        else
        {
            // A slow block never moves the usual: the usual is what it is measured against.
            for (int i = 0; i < BlockLaps::count; ++i)
                usualMs[i] += (ms[i] - usualMs[i]) * (1.0f / 512.0f);
        }
    }

    lastCore = sched_getcpu();
    speedSum += mark.speed;

    if (busy.test_and_set (std::memory_order_acquire))
        return;                                         // the report is reading: this block goes uncounted

    live.supported = true;
    ++live.blocks;
    live.meanSpeed = speedSum / (double) live.blocks;
    live.lowestSpeed = std::min (live.lowestSpeed, mark.speed);
    live.bestSumNs = bestNs;

    if (wasMoved)
        ++live.moves;

    if (wasSlow)
    {
        const unsigned f = flagsFor (row, periodSeconds * 1000.0);

        ++live.slow;
        if (f & slowCpu)      ++live.slowCpu;
        if (f & moved)        ++live.slowMoved;
        if (f & pushedAside)  ++live.slowPushed;
        if (f & waitedFor)    ++live.slowWaited;
        if (f & fetched)      ++live.slowFetched;
        if (f & held)         ++live.slowHeld;
        if (f == 0)           ++live.slowPlain;

        if (lapped)
        {
            if (const int chief = chiefPiece (row); chief >= 0)
                ++live.slowIn[chief];
            else
                ++live.slowSpread;
        }

        keepWorst (live.worst, live.worstCount, row);
    }

    if (lapped)
    {
        live.lapped = true;
        std::copy (usualMs, usualMs + BlockLaps::count, live.usualMs);
    }

    busy.clear (std::memory_order_release);
}

SlowBlockWatch::Summary SlowBlockWatch::summary() const noexcept
{
    while (busy.test_and_set (std::memory_order_acquire))
        sched_yield();

    const Summary copy = live;
    busy.clear (std::memory_order_release);
    return copy;
}

int SlowBlockWatch::coreToUse() noexcept
{
    // The last whole core: its first thread. Core 0 is where the system's own odd jobs tend to land.
    for (int cpu = 255; cpu >= 1; --cpu)
    {
        const auto siblings = readFirstLine (cpuPath (cpu, "topology/thread_siblings_list"));

        if (siblings.empty())
            continue;

        if (readFirstLine (cpuPath (cpu, "online")) == "0")
            continue;

        if (std::atoi (siblings.c_str()) == cpu)
            return cpu;
    }

    return -1;
}

void SlowBlockWatch::setOneCore (bool on) noexcept
{
    wantCore.store (on ? coreToUse() : coreFree);
}

//==============================================================================
namespace
{
    int awakeFile = -1;
    int awakeState = 0;
}

int CpuAwake::hold (bool on) noexcept
{
    if (! on)
    {
        if (awakeFile >= 0)
            ::close (awakeFile);

        awakeFile = -1;
        return awakeState = 0;
    }

    if (awakeFile >= 0)
        return awakeState = 1;

    // The request lasts as long as the file is held open, and goes by itself if the app stops for any reason.
    awakeFile = ::open ("/dev/cpu_dma_latency", O_WRONLY | O_CLOEXEC);

    if (awakeFile < 0)
        return awakeState = -errno;

    const std::int32_t none = 0;

    if (::write (awakeFile, &none, sizeof (none)) != (ssize_t) sizeof (none))
    {
        const int error = errno;
        ::close (awakeFile);
        awakeFile = -1;
        return awakeState = -error;
    }

    return awakeState = 1;
}

int CpuAwake::state() noexcept      { return awakeState; }

//==============================================================================
std::vector<std::string> processorFacts()
{
    std::vector<std::string> lines;

    {
        std::string line = "System: Linux " + readFirstLine ("/proc/sys/kernel/osrelease");
        const auto version = readFirstLine ("/proc/version");

        if (version.find ("PREEMPT_RT") != std::string::npos)            line += " (realtime kernel)";
        else if (version.find ("PREEMPT_DYNAMIC") != std::string::npos)  line += " (ordinary kernel, pre-emption chosen at start)";

        // Only the options that matter here: the whole line names the drive.
        std::istringstream words (readFirstLine ("/proc/cmdline"));
        std::string word, kept;

        for (const char* want : { "preempt=", "threadirqs", "amd_pstate", "processor.max_cstate", "idle=", "nosmt", "isolcpus", "nohz", "usbcore.autosuspend", "mitigations" })
        {
            words.clear();
            words.seekg (0);

            while (words >> word)
                if (word.rfind (want, 0) == 0)
                    kept += (kept.empty() ? "" : " ") + word;
        }

        lines.push_back (line + ". Start-up options: " + (kept.empty() ? std::string ("none of the rig's") : kept) + ".");
    }

    {
        const auto driver = readFirstLine (cpuPath (0, "cpufreq/scaling_driver"));
        std::string line = "Speed control: " + (driver.empty() ? std::string ("not readable") : driver);
        const auto status = readFirstLine ("/sys/devices/system/cpu/amd_pstate/status");

        if (! status.empty())
            line += " (" + status + ")";

        long low = 0, high = 0, top = 0, floor = 0;
        int cpus = 0;

        for (int cpu = 0; cpu < 256; ++cpu)
        {
            const auto now = readFirstLine (cpuPath (cpu, "cpufreq/scaling_cur_freq"));

            if (now.empty())
                break;

            const long khz = std::atol (now.c_str());
            low = cpus == 0 ? khz : std::min (low, khz);
            high = std::max (high, khz);
            top = std::max (top, std::atol (readFirstLine (cpuPath (cpu, "cpufreq/cpuinfo_max_freq")).c_str()));
            floor = std::max (floor, std::atol (readFirstLine (cpuPath (cpu, "cpufreq/scaling_min_freq")).c_str()));
            ++cpus;
        }

        if (cpus > 0)
            line += ". Right now the " + std::to_string (cpus) + " threads run between " + std::to_string (low / 1000) + " and "
                      + std::to_string (high / 1000) + " MHz (top speed " + std::to_string (top / 1000) + ", allowed down to "
                      + std::to_string (floor / 1000) + ")";

        auto boost = readFirstLine ("/sys/devices/system/cpu/cpufreq/boost");

        if (boost.empty())
            boost = readFirstLine (cpuPath (0, "cpufreq/boost"));

        if (! boost.empty())
            line += std::string (", boost ") + (boost == "1" ? "on" : "off");

        const auto smt = readFirstLine ("/sys/devices/system/cpu/smt/active");

        if (! smt.empty())
            line += std::string (", two threads per core ") + (smt == "1" ? "on" : "off");

        lines.push_back (line + ".");
    }

    {
        std::string states;

        for (int s = 0; s < 12; ++s)
        {
            const auto base = cpuPath (0, "cpuidle/state") + std::to_string (s) + "/";
            const auto name = readFirstLine (base + "name");

            if (name.empty())
                break;

            states += (states.empty() ? "" : ", ") + name + " (" + readFirstLine (base + "latency") + " us"
                        + (readFirstLine (base + "disable") == "1" ? ", switched off" : "") + ")";
        }

        const int awake = CpuAwake::state();
        lines.push_back ("Sleep states of a core: " + (states.empty() ? std::string ("not readable") : states) + ". Kept awake by the app: "
                           + (awake == 1 ? std::string ("yes")
                              : awake == 0 ? std::string ("no")
                              : "refused (" + std::string (std::strerror (-awake)) + ": run linux/install.sh again)") + ".");
    }

    {
        long hottest = 0;

        for (int z = 0; z < 32; ++z)
        {
            const auto t = readFirstLine ("/sys/class/thermal/thermal_zone" + std::to_string (z) + "/temp");

            if (! t.empty())
                hottest = std::max (hottest, std::atol (t.c_str()));
        }

        for (int h = 0; h < 16; ++h)
        {
            const auto base = "/sys/class/hwmon/hwmon" + std::to_string (h) + "/";

            if (readFirstLine (base + "name") == "k10temp")
                hottest = std::max (hottest, std::atol (readFirstLine (base + "temp1_input").c_str()));
        }

        std::string line = "Hottest reading: " + (hottest > 0 ? std::to_string (hottest / 1000) + " C" : std::string ("not readable"));
        line += ". Busy-ness of the whole computer (1, 5, 15 min): " + readFirstLine ("/proc/loadavg").substr (0, 14);
        line += ". Realtime share allowed: " + readFirstLine ("/proc/sys/kernel/sched_rt_runtime_us") + " of "
                  + readFirstLine ("/proc/sys/kernel/sched_rt_period_us");
        line += ". Big memory pages: " + readFirstLine ("/sys/kernel/mm/transparent_hugepage/enabled");
        lines.push_back (line + ".");
    }

    // The graphics core's own power saving: the cause of the W1's spikes (10 Dec 2026). The rig's tuning service
    // holds it off at every start and leaves one word here (linux/install.sh, gigrig-tune).
    {
        const auto word = readFirstLine ("/run/gigrig-tune/gfxoff");
        std::string line = "Graphics core's power saving: ";

        if (word == "off")              line += "held off (the graphics core stays on, so its wake-ups cannot stall the sound work).";
        else if (word == "allowed")     line += "ALLOWED. Each wake of the graphics core stalls every core for about 2 ms: run linux/install.sh again.";
        else if (word == "missing")     line += "AMD graphics found but the setting could not be reached: run linux/install.sh again.";
        else if (word == "none")        line += "no AMD built-in graphics here, nothing to hold off.";
        else                            line += "not looked at since this start (linux/install.sh sets it up).";

        lines.push_back (line);
    }

    // The cores' deepest sleep (18 Dec 2026, the stress test on the W1): a core woken from it ran the next block slow
    // in every part at once. The tuning service switches off every sleep state slower than 100 us to wake.
    {
        const auto word = readFirstLine ("/run/gigrig-tune/deepsleep");
        std::string line = "Processor's deepest sleep: ";

        if (word == "off")              line += "not used (the cores still rest in their lighter sleep).";
        else if (word == "allowed")     line += "STILL ALLOWED. A few blocks an hour may run slow: run linux/install.sh again.";
        else if (word == "none")        line += "this processor has none slow enough to matter.";
        else                            line += "not looked at since this start (linux/install.sh sets it up).";

        lines.push_back (line);
    }

    return lines;
}

#else   // not Linux: nothing here does anything

float SlowBlockWatch::timeTheSum() noexcept                         { return 1.0f; }
void SlowBlockWatch::applyCore() noexcept                           {}
void SlowBlockWatch::begin() noexcept                               {}
void SlowBlockWatch::end (double, double, double, const BlockLaps*) noexcept {}
SlowBlockWatch::Summary SlowBlockWatch::summary() const noexcept    { return {}; }
int SlowBlockWatch::coreToUse() noexcept                            { return -1; }
void SlowBlockWatch::setOneCore (bool) noexcept                     {}
int CpuAwake::hold (bool) noexcept                                  { return 0; }
int CpuAwake::state() noexcept                                      { return 0; }
std::vector<std::string> processorFacts()                           { return {}; }

#endif

} // namespace gigrig
