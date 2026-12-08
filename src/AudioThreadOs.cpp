#include "AudioThreadOs.h"

#if defined (_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
    // The Windows calls below are looked up by name rather than linked, so the app still
    // starts on a Windows that lacks one, and no newer Windows header is needed to build.
    // The structures are the documented ones, written out here for the same reason.
    struct PowerThrottlingState
    {
        ULONG version, controlMask, stateMask;
    };

    constexpr ULONG powerThrottlingVersion = 1;
    constexpr ULONG executionSpeed = 0x1;            // THREAD/PROCESS_POWER_THROTTLING_EXECUTION_SPEED
    constexpr ULONG ignoreTimerResolution = 0x4;     // PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    constexpr int threadPowerThrottlingClass = 3;    // ThreadPowerThrottling
    constexpr int processPowerThrottlingClass = 4;   // ProcessPowerThrottling

    using SetThreadInformationFn  = BOOL (WINAPI*) (HANDLE, int, LPVOID, DWORD);
    using SetProcessInformationFn = BOOL (WINAPI*) (HANDLE, int, LPVOID, DWORD);
    using GetCpuSetsFn            = BOOL (WINAPI*) (void*, ULONG, PULONG, HANDLE, ULONG);
    using AvSetMmFn               = HANDLE (WINAPI*) (LPCWSTR, LPDWORD);
    using SetThreadCpuSetsFn      = BOOL (WINAPI*) (HANDLE, const ULONG*, ULONG);

    template <typename Fn>
    Fn find (const wchar_t* module, const char* name) noexcept
    {
        auto handle = GetModuleHandleW (module);

        if (handle == nullptr)
            handle = LoadLibraryW (module);

        return handle != nullptr ? reinterpret_cast<Fn> (reinterpret_cast<void*> (GetProcAddress (handle, name))) : nullptr;
    }

    // Logical processor (group * 64 + number) to its kind. Built once.
    constexpr int maxProcessors = 512;

    struct CoreTable
    {
        std::array<std::uint8_t, maxProcessors> kind {};   // 0 unknown, 1 efficiency, 2 performance
        int performance = 0, efficiency = 0;
        std::vector<ULONG> fastIds;                         // the CPU set ids of the performance cores, for SetThreadSelectedCpuSets

        CoreTable()
        {
            const auto getCpuSets = find<GetCpuSetsFn> (L"kernel32.dll", "GetSystemCpuSetInformation");

            if (getCpuSets == nullptr)
                return;

            ULONG needed = 0;
            getCpuSets (nullptr, 0, &needed, GetCurrentProcess(), 0);

            if (needed == 0)
                return;

            std::vector<unsigned char> data (needed);

            if (! getCpuSets (data.data(), needed, &needed, GetCurrentProcess(), 0))
                return;

            // SYSTEM_CPU_SET_INFORMATION: Size (DWORD, 0), Type (4), Id (8), Group (WORD, 12),
            // LogicalProcessorIndex (BYTE, 14), CoreIndex (15), LastLevelCacheIndex (16),
            // NumaNodeIndex (17), EfficiencyClass (18). A higher class is a faster core.
            struct Entry { int index; int efficiencyClass; ULONG id; };
            std::vector<Entry> entries;
            int lowest = 255, highest = 0;

            for (ULONG at = 0; at + 19 <= needed;)
            {
                DWORD size = 0, type = 0;
                WORD group = 0;
                std::memcpy (&size, data.data() + at, sizeof (size));
                std::memcpy (&type, data.data() + at + 4, sizeof (type));
                std::memcpy (&group, data.data() + at + 12, sizeof (group));

                if (size == 0)
                    break;

                if (type == 0)   // CpuSetInformation
                {
                    const int index = (int) group * 64 + data[at + 14];
                    const int cls = data[at + 18];
                    ULONG id = 0;
                    std::memcpy (&id, data.data() + at + 8, sizeof (id));
                    entries.push_back ({ index, cls, id });
                    lowest = cls < lowest ? cls : lowest;
                    highest = cls > highest ? cls : highest;
                }

                at += size;
            }

            if (entries.empty() || lowest == highest)
                return;   // one kind of core: nothing to tell apart

            for (const auto& e : entries)
            {
                if (e.index < 0 || e.index >= maxProcessors)
                    continue;

                const bool slow = e.efficiencyClass == lowest;
                kind[(size_t) e.index] = slow ? 1 : 2;
                ++(slow ? efficiency : performance);

                if (! slow)
                    fastIds.push_back (e.id);
            }
        }
    };

    const CoreTable& cores()
    {
        static const CoreTable table;
        return table;
    }
}

namespace AudioThreadOs
{
    Tuning tuneThisThread() noexcept
    {
        Tuning t;
        t.tried = true;
        (void) cores();   // built here, once, rather than on a later block

        const auto thread = GetCurrentThread();
        t.priorityBefore = GetThreadPriority (thread);

        if (const auto avSet = find<AvSetMmFn> (L"avrt.dll", "AvSetMmThreadCharacteristicsW"))
        {
            DWORD taskIndex = 0;
            t.proAudio = avSet (L"Pro Audio", &taskIndex) != nullptr;
            t.proAudioError = t.proAudio ? 0 : GetLastError();
        }
        else
        {
            t.proAudioError = ERROR_PROC_NOT_FOUND;
        }

        // ControlMask says what this call decides; StateMask 0 means "never throttle".
        PowerThrottlingState off { powerThrottlingVersion, executionSpeed, 0 };

        if (const auto setThread = find<SetThreadInformationFn> (L"kernel32.dll", "SetThreadInformation"))
            t.threadPowerSavingOff = setThread (thread, threadPowerThrottlingClass, &off, sizeof (off)) != 0;

        if (const auto setProcess = find<SetProcessInformationFn> (L"kernel32.dll", "SetProcessInformation"))
        {
            PowerThrottlingState app { powerThrottlingVersion, executionSpeed | ignoreTimerResolution, 0 };

            // Older Windows 10 does not know the timer flag: then ask for the speed alone.
            t.appPowerSavingOff = setProcess (GetCurrentProcess(), processPowerThrottlingClass, &app, sizeof (app)) != 0
                               || setProcess (GetCurrentProcess(), processPowerThrottlingClass, &off, sizeof (off)) != 0;
        }

        // Keep it on the fast cores (8 Dec 2026: Tom's report had two of three slow blocks on efficiency cores although the
        // work was light). "Selected CPU sets" is Windows' own polite way: it prefers these cores for this one thread and
        // may still use another when it must, so nothing can be starved. On a processor with one kind of core: not asked.
        if (! cores().fastIds.empty())
            if (const auto setSets = find<SetThreadCpuSetsFn> (L"kernel32.dll", "SetThreadSelectedCpuSets"))
                t.fastCoresAsked = setSets (thread, cores().fastIds.data(), (ULONG) cores().fastIds.size()) != 0;

        t.priorityAfter = GetThreadPriority (thread);
        return t;
    }

    Core coreKind() noexcept
    {
        PROCESSOR_NUMBER where {};
        GetCurrentProcessorNumberEx (&where);
        const int index = (int) where.Group * 64 + where.Number;

        if (index < 0 || index >= maxProcessors)
            return Core::unknown;

        const auto k = cores().kind[(size_t) index];
        return k == 1 ? Core::efficiency : k == 2 ? Core::performance : Core::unknown;
    }

    void coreCounts (int& performance, int& efficiency) noexcept
    {
        performance = cores().performance;
        efficiency = cores().efficiency;
    }
}

#else

namespace AudioThreadOs
{
    Tuning tuneThisThread() noexcept           { return {}; }
    Core coreKind() noexcept                   { return Core::unknown; }
    void coreCounts (int& p, int& e) noexcept  { p = 0; e = 0; }
}

#endif
