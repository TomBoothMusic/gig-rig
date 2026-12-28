#pragma once

#include <juce_events/juce_events.h>
#include <functional>
#include <set>
#include <vector>

namespace gigrig
{

/** Fader and send moves remembered between passes of a remix (Tom, 28 Dec 2026: "automate the volumes first for the
    instruments and then go through and do effects on a second run"; docs/recording.md, "Moves remembered between passes").

    While a soundcheck is being recorded again (Rec on the player bar), every move of a channel's fader, mute, pan or send,
    of a mixer effect's level, or of their levels in the recording mix, is noted with the place in the recording where it
    was made. The next time that recording plays through the Remix window, or is recorded again, the moves are made again
    at the same places, through the very door a screen's order uses. So a second pass keeps the first pass's rides.

    - A control touched in a pass is that pass's: its older moves from the pass's start up to where the pass has got to are
      forgotten as the pass goes by them, and the value it had before the first touch holds from the pass's start.
    - A pass starts at every start, jump or Rec. Its first act is to put every remembered control where it stood at that
      point (the last move before it), so a jump into the middle of a song is right too.
    - Moves are noted only while Rec runs; made again while Rec runs, or while the Remix window has asked (setOn), so an
      ordinary soundcheck at a venue never has its faders moved for it.
    - Kept in the recording's folder in "Remix moves.txt", lines "<seconds> <control> = <value>" (on Tom's disk: never
      rename). Undo takes back the last pass that noted anything; Clear forgets them all.

    Message thread only; it changes the mixer only through `apply`. No recording playing, it does nothing at all. */
class MixMoves final : private juce::Timer
{
public:
    MixMoves();
    ~MixMoves() override;

    static constexpr const char* fileName = "Remix moves.txt";

    struct Now
    {
        bool playing = false, writing = false;      // a soundcheck is playing; its Rec is running
        double seconds = 0.0;                       // where it is in the recording
        int start = 0;                              // counts every start and jump of the soundcheck
        juce::File folder;                          // the recording's folder (none = no soundcheck in hand)
    };

    /** What the soundcheck is doing (set by the engine). */
    std::function<Now()> now;
    /** Makes one move: a control ("ch 3 fader", "fx 1 ret") and its value, through the door a screen's order uses. */
    std::function<void (const juce::String& control, float value)> apply;

    /** A screen moved a control: its value before and after. Noted only while Rec runs (and never a move made by apply). */
    void note (const juce::String& control, float was, float is);

    /** The Remix window asks for the moves to be made again while the soundcheck only plays. Off again when it stops. */
    void setOn (bool shouldBeOn) noexcept       { on = shouldBeOn; }
    bool isOn() const noexcept                  { return on; }
    int count() const noexcept                  { return (int) moves.size(); }
    /** Moves noted by the last pass that noted any (what Undo would take back). */
    int lastPassCount() const noexcept          { return undoable ? juce::jmax (0, (int) moves.size() - (int) before.size()) : 0; }
    bool canUndo() const noexcept               { return undoable; }
    juce::String undo();
    juce::String clear();

    /** One look (the timer's, thirty times a second; the checks call it themselves). */
    void poll();
    void withoutTimer()                         { stopTimer(); }
    juce::String reportText() const;

    struct Move { double at = 0.0; juce::String control; float value = 0.0f; int pass = 0; };
    const std::vector<Move>& all() const noexcept   { return moves; }
    static std::vector<Move> read (const juce::File& folder);

private:
    void timerCallback() override               { poll(); }
    void open (const juce::File&);
    void save();
    void beginPass (double at, bool writing);
    void put (const Move&);

    std::vector<Move> moves, before;            // sorted by place; `before` = as they were when the last noting pass began
    std::set<juce::String> touched;
    juce::File folder;
    bool on = false, wasPlaying = false, wasWriting = false, applying = false, dirty = false, undoable = false, snapped = false;
    double passStart = 0.0, last = 0.0;
    int pass = 0, made = 0, startSeen = -1;
};

} // namespace gigrig
