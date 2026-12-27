#pragma once

#include "../Effect.h"

#include <vector>

namespace gigrig::fx
{

/** Split and Join (27 Dec 2026, Tom's DI and amp blend for the bass; docs/effects.md, "Split and Join").

    In a chain:   ... Split  [DI side effects]  Amp side  [amp side effects]  Join ...
    The sound reaching Split goes down both sides: first through the effects between Split and Amp side (the DI
    side), then, afresh, through the effects between Amp side and Join (the amp side). Join blends the two, with
    each side's delay lined up so they do not cancel, and Align to nudge the DI side later (or earlier) by hand: a
    capture recorded with a microphone arrives a little late. Blend 100 is the amp side alone, 0 the DI side alone.

    The splitting itself is the chain's (Chain::runBuilt): these blocks only mark the places. On their own, or
    out of order, each one passes the sound through untouched. Split with no Amp side after it before Join makes a
    plain wet and dry blend: the effects between Split and Join on one side, the sound as it reached Split on the
    other. A split region sends no stereo side signal (Width) out. Ids `split`, `splitamp`, `join` and the
    settings `blend`, `align`: on Tom's disk, never rename. */
class SplitStart final : public Effect
{
public:
    std::string typeId() const override     { return "split"; }
    Lane lane() const noexcept override     { return Lane::split; }

private:
    void onPrepare (double, int) override {}
    void onReset() noexcept override {}
    void processChunk (float* const*, int, int) noexcept override {}
};

class SplitAmpSide final : public Effect
{
public:
    std::string typeId() const override     { return "splitamp"; }
    Lane lane() const noexcept override     { return Lane::ampSide; }

private:
    void onPrepare (double, int) override {}
    void onReset() noexcept override {}
    void processChunk (float* const*, int, int) noexcept override {}
};

class SplitJoin final : public Effect
{
public:
    SplitJoin();
    std::string typeId() const override     { return "join"; }
    Lane lane() const noexcept override     { return Lane::join; }
    void joinWith (const float* di, int diDelay, int ampDelay) noexcept override;

    static constexpr float maxAlignMs = 5.0f;
    /** How much each side is held back so the DI side lands `align` samples after the amp side. */
    static void extras (int diDelay, int ampDelay, int alignSamples, int& extraDi, int& extraAmp) noexcept;
    /** Align's setting (as set, not gliding) in samples at the prepared rate. Message thread. */
    int alignSamplesSet() const noexcept;
    /** The most delay either side may need lined up; more than this is held at it. */
    int maxLineUp() const noexcept          { return ringSize - 1; }

private:
    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    int pBlend, pAlign;
    const float* di = nullptr;
    int diAt = 0, sideDi = 0, sideAmp = 0;      // audio thread: from joinWith
    std::vector<float> ringDi, ringAmp;
    int ringSize = 1, write = 0;
    int nowDi = 0, nowAmp = 0, wasDi = 0, wasAmp = 0;
    int fade = 0, fadeLen = 480;
    bool primed = false;
};

} // namespace gigrig::fx
