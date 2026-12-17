#pragma once

#include <chrono>

/** Where one block of audio spent its time (17 Dec 2026, the W1's last small spikes).

    The slow-block list (`SlowBlockWatch.h`) could say that a block's own work ran long, but not WHICH work: about eighty
    blocks a day on the W1 took three to four times their usual time with none of the system's marks on them. This is a
    stopwatch with a lap button. The audio thread presses it as it leaves each piece of work (every effect of every chain,
    every mixer channel, the looper, each of the mixer's reverbs and delays, every output), and the time since the last
    press is added to that piece's own count for the block. The watch then keeps each piece's usual time, and for a slow
    block names the pieces that took far longer than usual.

    How to read the answer: the SAME piece every time is that piece's own code doing something in bursts. A DIFFERENT piece
    each time, roughly as often as each piece's share of the block, is the processor itself standing still for a moment
    (it cannot be told from work by the thread's own clock) and no code of the app's.

    Plain C++, no JUCE, audio thread only. One press is one read of the system's clock, a few tens of nanoseconds, so the
    hundred or so presses of a block are well under a hundredth of it. The rule for whoever calls into another part: press
    for your own piece BEFORE the call, so the part that is called starts with a clean lap. Off, a press does nothing. */
namespace gigrig
{

struct BlockLaps
{
    static constexpr int chainsTimed = 4, slotsTimed = 18, channelsTimed = 12, mixFxTimed = 4, outputsTimed = 7;

    // The pieces. A chain's effects are chainSlot + chain * slotsTimed + slot.
    static constexpr int chainSlot   = 0;
    static constexpr int rackRest    = chainSlot + chainsTimed * slotsTimed;   // the effects rack's own work round its chains, and an old row ringing out
    static constexpr int strip       = rackRest + 1;                           // a mixer channel's own processing, before the looper
    static constexpr int looper      = strip + channelsTimed;
    static constexpr int mixChannel  = looper + 1;                             // a mixer channel after the looper: loops, fader, sends
    static constexpr int mixFx       = mixChannel + channelsTimed;             // the mixer's four reverbs and delays
    static constexpr int mixOutput   = mixFx + mixFxTimed;
    static constexpr int mixRest     = mixOutput + outputsTimed;               // the recording mix, break music, FOH fader, following fills
    static constexpr int rest        = mixRest + 1;                            // everything else in the block
    static constexpr int count       = rest + 1;

    bool on = false;
    float ms[count] {};

    void start() noexcept
    {
        if (! on)
            return;

        for (auto& m : ms)
            m = 0.0f;

        last = Clock::now();
    }

    /** The time since the last press (or the start) belongs to this piece. */
    void mark (int piece) noexcept
    {
        if (! on)
            return;

        const auto now = Clock::now();

        if (piece >= 0 && piece < count)
            ms[piece] += std::chrono::duration<float, std::milli> (now - last).count();

        last = now;
    }

    /** Round one piece of work inside a loop: what came before it goes to 'before', the work itself to 'piece',
        however the loop's body is left. */
    struct Scope
    {
        Scope (BlockLaps* l, int before, int p) noexcept : laps (l), piece (p)     { if (laps != nullptr) laps->mark (before); }
        ~Scope() noexcept                                                          { if (laps != nullptr) laps->mark (piece); }
        Scope (const Scope&) = delete;
        Scope& operator= (const Scope&) = delete;
        BlockLaps* const laps;
        const int piece;
    };

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point last {};
};

} // namespace gigrig
