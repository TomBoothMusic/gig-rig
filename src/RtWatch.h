#pragma once

// The sound thread's watch (18 Dec 2026). The sound thread must never ask the system for memory or wait for a lock
// (docs/handover.md, "The audio thread"), and nothing in the ordinary self-test fails when it does: it shows as a rare
// click on a gig. In a build made with -DGIGRIG_RT_WATCH=ON every door into the sound thread's work puts one of these
// on the stack, and any memory asked for or lock taken while one is standing is counted, with where it was asked from.
// The self-test then fails with the list (src/RtWatch.cpp). In every ordinary build this is nothing at all.
//
// Plain C++ with no JUCE, so the effects can use it.

namespace rtwatch
{
#if GIGRIG_RT_WATCH
    struct Scope
    {
        Scope() noexcept;
        ~Scope();
    };

    /** While one of these stands the watch looks away: for the few places that are allowed (a check's own bookkeeping). */
    struct Pause
    {
        Pause() noexcept;
        ~Pause();
    };

    /** How many different places were caught, and the list written to a file (one place per paragraph). */
    int placesCaught() noexcept;
    void writeList (const char* file);
#else
    struct Scope { Scope() noexcept {} ~Scope() {} };
    struct Pause { Pause() noexcept {} ~Pause() {} };
    inline int placesCaught() noexcept { return 0; }
    inline void writeList (const char*) {}
#endif
}
