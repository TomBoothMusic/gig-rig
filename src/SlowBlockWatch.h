#pragma once

#include "effects/BlockLaps.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

/** What a slow block of audio looked like, and two switches to try against it (9 Dec 2026).

    The rig computer's first night (Tom's Acemagic W1, Ubuntu 24.04): the average load was light, yet several blocks a
    second took longer than their own time, whatever the buffer size. The cause could not be told from the totals, so this
    looks at every block as it runs and keeps what the slow ones had in common:

      - was the processor itself running slowly when the block began (a short fixed sum is timed at the start and the end
        of every block and compared with the quickest it has ever run: "speed", 1 = full speed),
      - had the thread just been moved to another core,
      - was it pushed aside by something more urgent, did it wait for something, did it have to fetch memory,
      - or did the clock on the wall run on while the thread's own processor time did not (interrupts).

    The two switches (both off unless Tom turns them on, Audio tab; kept in the settings folder's `audio-tuning.txt`):
      - oneCore: the audio thread stays on one core, so it is never moved to a core that is asleep or busy,
      - CpuAwake: the processor's cores are kept out of their deep sleep states while the app runs (the system's
        "cpu_dma_latency" request, which audio programs on Linux use; linux/install.sh gives the audio group the right).

    Plain C++ with no JUCE. Only Linux does anything: everywhere else begin() and end() return at once and the switches
    report "not here". The audio thread makes four short calls into the system per block and takes no lock it could wait on. */
namespace gigrig
{

class SlowBlockWatch
{
public:
    static constexpr int numWorst = 6;
    static constexpr float slowSpeed = 0.6f;       // the processor at under 60% of its best speed counts as "running slowly"
    static constexpr double heldShare = 0.25;      // wall time more than a quarter of a block longer than the thread's own time

    struct Row
    {
        double atSeconds = 0.0;        // into the watch
        double wallMs = 0.0, workedMs = 0.0, loadPercent = 0.0;
        int core = -1, coreBefore = -1;
        float speedStart = 1.0f, speedEnd = 1.0f;
        int pushed = 0, waited = 0, faults = 0;

        // Where the time went (17 Dec 2026, `effects/BlockLaps.h`): the pieces of the block that ran longest over their
        // usual time, longest first, and what the whole block usually takes. piece is -1 where there is none.
        struct Hot { int piece = -1; float ms = 0.0f, usualMs = 0.0f; };
        static constexpr int numHot = 3;
        Hot hot[numHot];
        float usualTotalMs = 0.0f;
    };

    /** The numHot pieces furthest over their usual time, furthest first (only pieces that are over it). Pure. */
    static void hottest (const float* ms, const float* usualMs, int count, Row::Hot* hot) noexcept;

    /** The one piece that explains a slow block: the first of 'hot' when it alone took at least half of the time the block
        ran over its usual; -1 when the extra time was spread over several pieces (or nothing was timed). Pure. */
    static int chiefPiece (const Row&) noexcept;

    enum Flag : unsigned { slowCpu = 1, moved = 2, pushedAside = 4, waitedFor = 8, fetched = 16, held = 32 };

    /** What a slow block had (the flags above). Pure, so the self-test can hold it. */
    static unsigned flagsFor (const Row&, double periodMs) noexcept;

    /** Keeps the numWorst longest rows, longest first. Pure. */
    static void keepWorst (Row* rows, int& count, const Row& row) noexcept;

    struct Summary
    {
        bool supported = false;
        std::int64_t blocks = 0, slow = 0, moves = 0;
        std::int64_t slowCpu = 0, slowMoved = 0, slowPushed = 0, slowWaited = 0, slowFetched = 0, slowHeld = 0, slowPlain = 0;
        double meanSpeed = 1.0;        // at the start of every block
        float lowestSpeed = 1.0f;
        double bestSumNs = 0.0;        // the quickest the fixed sum has run: lower = a faster processor
        int worstCount = 0;
        Row worst[numWorst];
        // Where the slow blocks' extra time went: how often each piece was the one that explains the block, how often
        // it was spread over several, and what each piece usually takes (ms a block).
        bool lapped = false;
        int slowIn[BlockLaps::count] {};
        std::int64_t slowSpread = 0;
        float usualMs[BlockLaps::count] {};
        int oneCore = -1;              // the core the thread is kept on, -1 when it is free
        int oneCoreError = 0;          // the system's error number when it refused
    };

    /** Audio thread, round the work of one block. */
    void begin() noexcept;
    void end (double periodSeconds, double wallSeconds, double atSeconds, const BlockLaps* laps = nullptr) noexcept;

    /** Any thread: start counting afresh (applied by the audio thread at its next block). */
    void reset() noexcept                           { resetAsked.store (true); }

    Summary summary() const noexcept;

    /** Message thread. On: the audio thread is kept on one core (the last whole core, away from core 0). */
    void setOneCore (bool on) noexcept;
    bool oneCoreWanted() const noexcept             { return wantCore.load() >= 0; }

    /** The core setOneCore would choose on this computer, -1 when it cannot tell. */
    static int coreToUse() noexcept;

private:
    struct Mark
    {
        double startNs = 0.0, cpuNs = 0.0;
        long faults = 0, pushed = 0, waited = 0;
        float speed = 1.0f;
        int core = -1;
        bool good = false;
    };

    float timeTheSum() noexcept;
    void applyCore() noexcept;

    Mark mark;
    float usualMs[BlockLaps::count] {};     // each piece's usual time, from the blocks that were not slow
    bool usualStarted = false;
    int lastCore = -1;
    double bestNs = 1.0e12;
    double speedSum = 0.0;
    volatile std::uint64_t seed = 88172645463325252ull;
    volatile std::uint64_t sink = 0;

    static constexpr int coreFree = -1, coreUnset = -2;
    std::atomic<int> wantCore { coreFree };
    int appliedCore = coreFree;
    bool haveOriginalMask = false;
    unsigned char originalMask[128] {};

    std::atomic<bool> resetAsked { false };
    mutable std::atomic_flag busy = ATOMIC_FLAG_INIT;
    Summary live;
};

/** The processor kept out of its deep sleep states while this is held (Linux; message thread). */
namespace CpuAwake
{
    /** 1 = held, 0 = not held, below zero = the system refused (minus its error number). */
    int hold (bool on) noexcept;
    int state() noexcept;
}

/** Lines for the report: what this computer's processor is set up to do (Linux; message thread; reads small system files). */
std::vector<std::string> processorFacts();

} // namespace gigrig
