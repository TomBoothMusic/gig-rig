#pragma once

/** What the operating system does with the audio thread, on Windows (30 Nov 2026).

    Tom's laptop has a hybrid processor (fast "performance" cores and slow "efficiency"
    cores). Windows may put the audio thread on a slow core, or slow it down to save
    power when the app is not the window in front. Either makes a block take longer than
    its own time now and then although the work itself is light, which is a crackle.

    tuneThisThread() asks Windows, once, from the audio thread itself:
      - to schedule it as "Pro Audio" (the Multimedia Class Scheduler, MMCSS, which
        every audio program on Windows uses), and
      - never to slow it, or the app, down to save power (power throttling, "EcoQoS"), and
      - since 8 Dec 2026, to keep it on the fast cores (its "selected CPU sets").
    coreKind() says, cheaply, which kind of core the calling thread is on right now, so
    the report can say whether the blocks that ran over were on slow cores.

    Plain C++ with no JUCE, so the Windows header stays out of the rest of the app.
    On Linux and macOS everything here does nothing. */
namespace AudioThreadOs
{
    struct Tuning
    {
        bool tried = false;
        bool proAudio = false;         // MMCSS "Pro Audio" accepted
        unsigned long proAudioError = 0;
        bool threadPowerSavingOff = false;
        bool appPowerSavingOff = false;
        bool fastCoresAsked = false;   // Windows was asked to keep this thread on the performance cores (8 Dec 2026), and said yes
        int priorityBefore = 0;        // Windows thread priority as the driver left it
        int priorityAfter = 0;
    };

    /** Call once, on the audio thread. Not for every block: it talks to Windows. */
    Tuning tuneThisThread() noexcept;

    enum class Core { unknown, efficiency, performance };

    /** Safe on the audio thread. unknown on a processor with one kind of core. */
    Core coreKind() noexcept;

    /** How many logical processors of each kind (0 and 0 when not a hybrid processor). */
    void coreCounts (int& performance, int& efficiency) noexcept;
}
