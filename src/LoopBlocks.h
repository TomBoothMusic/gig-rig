#pragma once

#include "Looper.h"
#include "Soundcheck.h"

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace gigrig
{

/** Loop blocks (Tom, 29 Dec 2026; docs/recording.md, "Loop blocks: mixing to a loop in time").

    Tom: "it would be a way to click on the loops that I recorded, and it would literally just be a loop that plays back
    of the audio section that I looped in the song, because we've already recorded the button presses down to the sample
    ... I could just do my processing and EQ moves to that loop ... I'd be mixing to something that's in time."

    A loop the looper holds has the sound of the moment it was recorded in it, so a change to an effect or a channel is
    not heard in it until it is built again. A loop block is the other way round: the stretch of the recording's RAW
    files that went into the loop, played round and round into the sockets it came from, so the effects, the channel and
    the mixer work on it as they are now and every move is heard at once, in time.

    Three things:
    - **Where each loop is.** While a recording is made, and whenever one is played back as a soundcheck, the looper says
      where each loop and each overdub was played (Looper::SpanNote). They are kept in the recording's folder in
      "Loop blocks.txt" (on Tom's disk: never rename it or reword its lines, only add). A recording made before this
      has none until its songs have been played back once.
    - **The section.** One stretch of the recording goes round: a block's own stretch (a tap on the block), or any
      stretch Tom picks (a live verse). Every raw file plays in it, and the switches, the pedal and the kicks of that
      stretch are made again (LoopReplay, with its region), so it sounds as it did there.
    - **The loops under it.** Any other blocks, ticked, play with it from memory, each at the place in its loop it had at
      that moment of the night ((t - anchor) mod length), so they are in time with no lining up. A block played while
      the BASS switch was on ("bass 1") goes to the bass chain's own input, not to its socket, so a bass line played on
      the electric sits under a live electric (EffectsRack::lendBass).

    Threads: the message thread reads the files and builds a set of pieces; the sound thread only adds them up
    (it never reads a file, asks for memory or waits). **Not playing, feed() reads one flag and hands back the inputs
    it was given: no sample changes** (a check). */
class LoopBlocks
{
public:
    static constexpr const char* fileName = "Loop blocks.txt";
    static constexpr double longestSection = 180.0;        // seconds

    LoopBlocks() = default;

    struct Block
    {
        int id = 0;                     // its place in the file
        int track = 0, layer = 1;       // layer 1 is the loop itself, 2 and up its overdubs
        bool overdub = false, bass = false;
        juce::uint32 sockets = 0;
        juce::int64 from = 0, to = 0, anchor = 0, length = 0;      // samples at 'rate', from the start of the recording
        juce::int64 bar = 0;            // one bar of the song, in samples (0: not known)
        double rate = 0.0;
    };

    /** What the effects say about the bass (BassSwitch.h): its chain, the socket that chain listens to, and the sockets
        of the guitars the BASS switch silences. */
    struct Plan
    {
        int bassChain = -1, bassSocket = -1;
        int bassHeard = -1;             // the socket the looper hears the bass chain on
        juce::uint32 guitarSockets = 0;
    };

    //==============================================================================
    // Message thread: the notes.

    static std::vector<Block> read (const juce::File& recordingFolder);
    /** The same block in samples of another rate (a recording noted at 96 kHz, played with the rig at 48). */
    static Block atRate (Block, double rate);
    /** Notes a loop or an overdub the looper has just finished. False: it was there already (the recording played again). */
    static bool note (const juce::File& recordingFolder, double rate, const Looper::SpanNote&, bool bass);
    /** The sockets that had something on them while the block was played (a track often listens to more than were
        used), read from the raw files: for the block's name on the screens. 0: none found, or no raw files. */
    static juce::uint32 heardIn (const juce::File& recordingFolder, const Block&);
    /** A move noted by the looper (SpanNote::moved): the loops of that track were put to play from another place. */
    static bool noteMove (const juce::File& recordingFolder, double rate, const Looper::SpanNote&);
    /** Where a loop or overdub sits on the clock at 'when' (samples at its rate): its own anchor, moved by every move of
        its track noted after it was played and up to then (bug check, 30 Dec 2026: loops stopped and started again). */
    static juce::int64 anchorAt (const juce::File& recordingFolder, const Block&, juce::int64 when);
    /** The stretch that goes round for a block: the loop's own, or for an overdub the whole turns of the loop it was played over. */
    static void sectionOf (const Block&, juce::int64& from, juce::int64& length);

    //==============================================================================
    // Message thread: the player.

    void prepare (double sampleRate, int maxBlock);

    /** Plays a section of this recording round and round with these blocks under it. Already playing the same section of
        the same recording, only the blocks under it change and it does not miss a beat. Returns an error, or nothing. */
    juce::String start (const juce::File& recordingFolder, juce::int64 sectionFrom, juce::int64 sectionLength,
                        const std::vector<Block>& under, const Plan&);
    void stop();
    /** Raw samples 'start' to 'start + count' of a file, counted at 'rate', with silence past either end. The rig's
        recordings are written at 48 kHz when it runs at 96 (MixRecorder.h), so they are brought up to its rate here. */
    static std::vector<float> stretchOf (juce::AudioFormatReader&, double rate, juce::int64 start, juce::int64 count);

    bool isPlaying() const noexcept                 { return playing.load(); }
    juce::String name() const                       { return folder.getFileName(); }
    juce::int64 sectionFrom() const noexcept        { return from; }
    juce::int64 sectionLength() const noexcept      { return length; }
    /** One pass of the whole recording, in samples. */
    juce::int64 passFrames() const noexcept         { return pass; }
    /** Where it is in the recording's own time, counted on and on past the section's end (LoopReplay's region turns it
        back into a place), or -1 when nothing plays. */
    juce::int64 placeNow() const noexcept           { return playing.load() ? from + played.load() : -1; }
    double positionSeconds() const noexcept;
    int piecesPlaying() const noexcept              { return pieceCount; }
    int bassPieces() const noexcept                 { return bassCount; }
    juce::String reportText() const;

    //==============================================================================
    // Sound thread.

    /** Hands back the inputs with the recording's sockets swapped for the section and its loops. */
    const float* const* feed (const float* const* inputs, int numIns, int numSamples) noexcept;
    /** After feed(): this block's place (as placeNow), or -1 if it played nothing; and how many samples it played. */
    juce::int64 blockStart() const noexcept         { return blockAt; }
    int blockTaken() const noexcept                 { return taken; }
    /** After feed(): what goes to the bass chain's input in this block, or nullptr. */
    const float* bassFeed() const noexcept          { return bassUsed ? bassBuf.data() : nullptr; }

private:
    using Data = std::shared_ptr<const std::vector<float>>;

    struct Piece
    {
        Data data;
        juce::int64 length = 0, anchor = 0;
        juce::int64 soundsFrom = 0;     // a loop finished inside the section: silent before this place in each turn
        int target = 0;                 // a socket, or -1 for the bass chain
        bool section = false, leaving = false;
        float gain = 0.0f;              // sound thread
        juce::int64 key = 0;
    };

    struct Set
    {
        std::vector<Piece> pieces;
    };

    void halt();
    Data pieceFor (juce::AudioFormatReader&, const Block*, int socket, juce::int64 sectionFrom, juce::int64 sectionLength);

    double rate = 0.0;
    int block = 0;
    juce::File folder;
    juce::int64 from = 0, length = 0, pass = 0;
    int pieceCount = 0, bassCount = 0;
    juce::AudioFormatManager formats;
    std::map<juce::int64, Data> cache, used;                // message thread: what has been read, by block and socket (used: by the set being built)

    juce::SpinLock lock;                                    // held by the message thread only while the set is swapped
    std::unique_ptr<Set> live;
    std::vector<std::vector<float>> out;                    // sound thread: this block, a buffer for each socket stood in for
    std::vector<float> bassBuf;
    std::array<int, Soundcheck::maxInputs> slotOf {};
    std::array<const float*, Soundcheck::maxInputs> swapped {};
    std::atomic<bool> playing { false }, wantStop { false }, faded { false };
    std::atomic<juce::int64> played { 0 };
    juce::int64 blockAt = -1;                               // sound thread
    int taken = 0;
    bool bassUsed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopBlocks)
};

} // namespace gigrig
