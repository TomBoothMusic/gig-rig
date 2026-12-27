#pragma once

#include "DelayLine.h"

namespace gigrig::fx
{

/** The second line of repeats a delay keeps for its Width (27 Dec 2026; the studio delay's way of 18 Dec 2026, shared by the
    digital, tape and analogue delays): every other repeat turned upside down is the side signal (half of left minus right),
    so the first repeat is on the left, the second on the right, and so on (a ping-pong), while the two sides together are
    the mono repeats exactly. It runs only while Width is up; when Width comes back to 0 the line is emptied a piece per
    chunk, so the next time it starts from silence and never from old sound. No JUCE, audio thread only. */
struct SideLine
{
    DelayLine line;

    /** From onPrepare, as long as the delay's own line. */
    void prepare (int maxSamples)               { line.setMaxSamples (maxSamples); reset(); }
    void reset() noexcept                       { line.clear(); on = false; clearAt = -1; }

    /** Once a chunk, before the side's work: whether the side runs in this chunk. */
    bool start (bool wanted) noexcept
    {
        if (wanted)
        {
            if (clearAt < 0)
                on = true;
            return on;
        }

        if (on)
        {
            on = false;
            clearAt = 0;
        }

        return false;
    }

    /** Once a chunk, after start: empties a piece of the line while it is being emptied. True in the chunk it finishes,
        when the caller empties its own filters on the side too. */
    bool clearSome() noexcept
    {
        if (clearAt < 0)
            return false;

        constexpr int piece = 8192;
        line.clearPart (clearAt, piece);
        clearAt += piece;

        if (clearAt < line.size())
            return false;

        clearAt = -1;
        return true;
    }

private:
    bool on = false;
    int clearAt = -1;            // emptying the line: how far it has got (-1 = not emptying)
};

} // namespace gigrig::fx
