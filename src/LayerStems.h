#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace gigrig
{

/** A stem for every loop and every overdub (29 Dec 2026, Tom: "if you have 3 loops stacked into a track all on the same
    chain, it'd be nice to have those separated out into their own stems"; docs/recording.md, "A stem for every loop").

    The looper keeps a loop and its overdubs added together (an older overdub is folded into the loop when the next one
    starts), so a finished loop can not be pulled apart. But a virtual soundcheck builds every loop again from the raw
    files, and while it is recorded again with layer stems on, the looper keeps a copy of each layer as it is folded in,
    in memory lent to it here, and plays every layer onto an output of its own beside the loop itself. The loop itself,
    and everything that is heard, is untouched.

    This is the go-between of three parties:
      - the mixer (message thread) switches a pass on and off, and names the files afterwards from `who`;
      - the looper (sound thread) takes memory from the store for the layers it keeps, says which loop layer each output
        carries, and plays the layers into the outputs;
      - the mixer (sound thread) writes each output to its file.

    Nothing here allocates or locks on the sound thread: the store is made by the message thread before the pass, and
    it is let go only after the sound thread has said it no longer uses it. */
constexpr int numLayerOuts = 32;        // files of loop layers in one recording
constexpr int maxLoopLayers = 8;        // layers of one loop that get a file each; later ones share the last

class LayerStems
{
public:
    /** Which loop layer an output carries. */
    struct Who
    {
        int track = -1;         // the looper's track, from 0
        int socket = -1;        // the rig socket the lane was recorded from (-1: none)
        int layer = -1;         // 0 = the first recording, 1 = the first overdub ...
        bool used() const noexcept      { return track >= 0; }
    };

    // ---- message thread ----
    /** Once, before the sound starts (and again when the block size or rate changes). */
    void prepare (int maxBlock)
    {
        block = juce::jmax (1, maxBlock);
        outData.assign ((size_t) numLayerOuts * (size_t) block, 0.0f);
    }

    /** A pass begins: memory for `seconds` of one layer's sound in all (every layer kept takes its loop's length). */
    void begin (double rate, double seconds = 16.0 * 60.0, bool rawLayers = false)
    {
        tidy();
        rawAsked.store (rawLayers);
        const auto wanted = (juce::int64) (juce::jmax (1.0, rate) * seconds);

        if (store == nullptr || storeSamples != wanted)
        {
            if (store != nullptr)
                retired.push_back (std::move (store));      // the sound thread may still hold it: let go in tidy()

            store.reset (new (std::nothrow) float[(size_t) wanted]);
            storeSamples = store != nullptr ? wanted : 0;
        }

        on = true;
        dataAsked.store (store.get());
        sizeAsked.store (storeSamples);
        serialAsked.fetch_add (1);
    }

    /** The pass is over: the looper keeps no more layers apart. */
    void end()
    {
        if (! on)
            return;

        on = false;
        dataAsked.store (nullptr);
        sizeAsked.store (0);
        serialAsked.fetch_add (1);
    }

    /** Lets go of memory the sound thread has said it no longer uses. Any time, from the message thread. */
    void tidy()
    {
        if (serialSeen.load() != serialAsked.load())
            return;

        retired.clear();

        if (! on)
        {
            store.reset();
            storeSamples = 0;
        }
    }

    bool isOn() const noexcept                  { return on; }

    Who who (int out) const noexcept
    {
        Who w;
        const int packed = out >= 0 && out < numLayerOuts ? whoPacked[(size_t) out].load() : -1;

        if (packed >= 0)
        {
            w.track = packed >> 16;
            w.socket = ((packed >> 8) & 0xff) - 1;
            w.layer = packed & 0xff;
        }

        return w;
    }

    /** Layers that could not be kept apart because the store was full (they are in the layer before them), and
        layers that found no output left (they are in no file). 0 and 0 = every layer has its own. */
    int mergedLayers() const noexcept           { return merged.load(); }
    int lostLayers() const noexcept             { return lost.load(); }

    // ---- sound thread: the looper ----
    /** At the start of a block. True when the store has changed (a pass began or ended): every layer kept so far
        is to be forgotten, because its memory is no longer the looper's. */
    bool adopt() noexcept
    {
        usedMask = 0;
        const auto serial = serialAsked.load (std::memory_order_acquire);

        if (serial == serialNow)
            return false;

        data = dataAsked.load();
        size = data != nullptr ? sizeAsked.load() : 0;
        rawNow = data != nullptr && rawAsked.load();
        taken = 0;
        outsUsed = 0;
        for (auto& w : whoPacked)
            w.store (-1);
        merged.store (0);
        lost.store (0);
        serialNow = serial;
        serialSeen.store (serial, std::memory_order_release);
        return true;
    }

    bool keeping() const noexcept               { return data != nullptr; }

    /** Raw layers (29 Dec 2026): the pass keeps each layer as it came in at the socket, with no effect and no channel
        processing, in place of the finished layer. The looper's own loops are what they always are. */
    bool raw() const noexcept                   { return rawNow; }

    /** `count` samples of the store, or null when it is full. */
    float* take (juce::int64 count) noexcept
    {
        if (data == nullptr || count <= 0 || taken + count > size)
        {
            merged.fetch_add (1, std::memory_order_relaxed);
            return nullptr;
        }

        auto* p = data + taken;
        taken += count;
        return p;
    }

    /** No loop holds a kept layer any more: the whole store is free again. */
    void allFree() noexcept                     { taken = 0; }

    /** The output that carries this loop layer (the same one every time it is asked), or -1 when all are in use. */
    int outputFor (int track, int socket, int layer) noexcept
    {
        const int packed = (track << 16) | (((socket < 0 ? -1 : juce::jmin (socket, 250)) + 1) << 8) | (layer & 0xff);

        for (int i = 0; i < outsUsed; ++i)
            if (whoPacked[(size_t) i].load (std::memory_order_relaxed) == packed)
                return i;

        if (outsUsed >= numLayerOuts)
        {
            lost.fetch_add (1, std::memory_order_relaxed);
            return -1;
        }

        whoPacked[(size_t) outsUsed].store (packed);
        return outsUsed++;
    }

    /** Where to add an output's sound in this block: cleared the first time it is asked for in a block. */
    float* play (int out, int numSamples) noexcept
    {
        auto* p = outData.data() + (size_t) out * (size_t) block;

        if ((usedMask & (1u << out)) == 0)
        {
            juce::FloatVectorOperations::clear (p, juce::jmin (numSamples, block));
            usedMask |= 1u << out;
        }

        return p;
    }

    // ---- sound thread: the mixer, after the looper ----
    /** An output's sound in this block, or null when nothing played into it. */
    const float* played (int out) const noexcept
    {
        return out >= 0 && out < numLayerOuts && (usedMask & (1u << out)) != 0 ? outData.data() + (size_t) out * (size_t) block : nullptr;
    }

private:
    // message thread
    std::unique_ptr<float[]> store;
    std::vector<std::unique_ptr<float[]>> retired;
    juce::int64 storeSamples = 0;
    bool on = false;

    // shared
    std::atomic<float*> dataAsked { nullptr };
    std::atomic<juce::int64> sizeAsked { 0 };
    std::atomic<bool> rawAsked { false };
    std::atomic<juce::uint32> serialAsked { 0 }, serialSeen { 0 };
    std::array<std::atomic<int>, numLayerOuts> whoPacked = makeEmpty();
    std::atomic<int> merged { 0 }, lost { 0 };

    // sound thread
    float* data = nullptr;
    juce::int64 size = 0, taken = 0;
    bool rawNow = false;
    juce::uint32 serialNow = 0, usedMask = 0;
    int outsUsed = 0;
    std::vector<float> outData;
    int block = 1;

    static std::array<std::atomic<int>, numLayerOuts> makeEmpty() noexcept
    {
        return {};
    }

public:
    LayerStems()
    {
        for (auto& w : whoPacked)
            w.store (-1);
    }

    JUCE_DECLARE_NON_COPYABLE (LayerStems)
};

} // namespace gigrig
