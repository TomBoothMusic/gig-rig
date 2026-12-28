#pragma once

// The recording mix's master chain (Tom, 28 Dec 2026; docs/recording.md, "The master chain"): a row of effects that works on
// BOTH sides of the recording mix at once, so its compressors and limiters turn left and right down together (the stereo
// picture stays put) and its mid-side equaliser can see the middle and the edges. Before that day the recording mix ran two
// separate mono chains, one a side, and each side's compressor and limiter moved on its own.
//
// Its shape never changes once built (the recording mix's model is always conformed to defaultRecordModel), so the sound
// thread never builds anything: the message thread only moves settings (which glide) and switches (which fade over 10 ms).
// The blocks run in the order given at prepare, which need not be the order the model holds them in (the file's order only
// ever grows at its end). A block that is off and faded out does no work at all.
//
// Threads: prepare on the message thread while the sound is stopped; setModel and effect() on the message thread; process on
// the sound thread only (no memory asked for, no lock).

#include "effects/Chain.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace gigrig
{

class MasterChain
{
public:
    static constexpr int maxBlocks = 16;

    /** Builds one effect for each slot of `shape`, run in `runOrder` (indices into shape's slots; every slot once). */
    void prepare (double sampleRate, int maxBlockSize, const fx::ChainModel& shape, const std::vector<int>& runOrder);
    /** Settings and switches from a model of the same shape (a slot of another type is left as it is). */
    void setModel (const fx::ChainModel& model);
    /** The effect of slot `i` (the model's numbering), or null. Message thread: for meters. */
    fx::Effect* effect (int i) const;
    /** Delay through the blocks that are on, in samples. */
    int latencySamples() const;

    /** Sound thread, when the recording mix starts being worked on after a rest: every block straight to where its switch
        says, with no fade, and starting afresh (what it last heard was another moment). */
    void snap() noexcept;

    /** Sound thread: both sides, worked on in place. */
    void process (float* left, float* right, int numSamples) noexcept;

private:
    struct Block
    {
        std::unique_ptr<fx::Effect> fx;
        std::string type;
        std::atomic<bool> wanted { false };
        float g = 0.0f;                 // sound thread: how far in it is (0 = out and resting)
        bool resting = true;
    };

    std::array<Block, maxBlocks> blocks;
    int count = 0;
    std::vector<int> order;
    std::array<std::vector<float>, 2> dry;
    float step = 1.0f;
};

} // namespace gigrig
