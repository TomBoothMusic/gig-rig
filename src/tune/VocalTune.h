#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

/** Vocal tuning (28 Dec 2026, Tom: "subtle auto-correction sounds brilliant"; docs/vocal-tune.md).

    Not an effect and never on the sound thread: a step on a recording's raw vocal file before a remix, so
    the soundcheck plays the tuned file in the vocal's socket and every vocal loop is built again from it.
    Plain C++ (no JUCE), so the self-test and tools/vocal_tune both use this very code.

    Three parts, each done once:
      1. analyse(): the pitch of the voice, every 5 ms, found the probabilistic-YIN way (each frame's
         likely periods weighed, then one smooth path through all of them, which is what keeps it from
         jumping an octave), and the voice's own pulses (pitch marks) for re-singing.
      2. shiftCurve(): Tom's way of tuning (28 Dec 2026): THREE corrections in series, the first extremely
         gentle and each a little quicker and firmer. They work on the pitch line only, never on the sound,
         so the voice is re-sung once however many stages there are. Each note is pulled toward the nearest
         note of the key by its centre; how quickly the correction follows the voice decides how much of the
         wobble inside a note it irons out, so a slow stage moves a flat note and leaves its vibrato alone.
         Slides between notes are left as sung.
      3. render(): the voice re-sung on the new pitch line by pitch-synchronous overlap-add (PSOLA): grains
         of two periods cut at the voice's pulses and laid down closer together or further apart. The grains
         themselves are not sped up, so the vowel sounds (formants) stay put. Time is never stretched: the
         tuned file is exactly as long as the raw one and stays in time with every other file of the
         recording. **Wherever no shift is asked for the output is the input, to the last sample** (a check),
         so breaths, consonants, rests and the guitar's spill in the gaps are never touched. */
namespace gigrig::tune
{

/** The settings Tom turns. Saved in the recording's "Tuned vocals.txt" by the words in toText(): never rename. */
struct Settings
{
    int key = 0;                    // 0 = C ... 11 = B (the key's home note)
    int scale = 0;                  // 0 major, 1 minor, 2 chromatic (every semitone is a target)
    double refCents = 0.0;          // the band's tuning against A = 440 Hz, in cents (-50 to +50)
    double amount = 100.0;          // %: scales every stage's Amount (0 = untouched)
    double speed = 100.0;           // %: scales every stage's speed (200 = all twice as quick)
    double tolCents = 0.0;          // a note this close to its target is left alone (0 = off)
    double reachCents = 60.0;       // a note further than this from its target is left alone, fading in over the last 20 c
                                    // (Tom, 28 Dec 2026: a note far off was pulled "into a weird place"); 100 = no limit
    /** Gate: anything quieter than this (dBFS, the level of 32 ms of the file) is never tuned, so the room and the
        band's spill in the vocal mic are left as they were. autoGate = the level analyse() suggests. */
    double gateDb = autoGate;
    static constexpr double autoGate = 1.0;

    struct Stage
    {
        bool on = true;
        double speedMs = 400.0;     // how slowly the correction follows the voice inside a note
        double amount = 40.0;       // % of the distance to the target taken
    };
    std::array<Stage, 3> stages { Stage { true, 420.0, 35.0 }, Stage { true, 220.0, 45.0 }, Stage { true, 110.0, 55.0 } };

    std::string toText() const;
    /** Reads what toText() wrote; anything missing keeps its starting value. */
    static Settings fromText (const std::string& text);
};

/** One note as sung: frames [start, end) of the analysis, and its centre (MIDI, 69 = A 440 Hz). */
struct Note
{
    int start = 0, end = 0;
    float centre = 0.0f;
    float levelDb = -120.0f;        // its median level
    float wobble = 0.0f;            // cents: how much the pitch shivers from 5 ms to 5 ms (a voice 1 to 4, a guitar string under 0.7)
    bool voice = true;              // false: steady and well under the voice (a guitar or keys in the mic), never tuned
};

/** What analyse() found. Frames are 5 ms apart at any sample rate (frameHop samples of the file). */
struct Analysis
{
    double rate = 0.0;
    std::size_t length = 0;             // samples in the file
    int frameHop = 0;                   // file samples per frame
    std::vector<float> midi;            // the pitch in each frame (MIDI, fractional); 0 where not voiced
    std::vector<std::uint8_t> voiced;   // 1 where the voice holds a note
    std::vector<float> levelDb;         // each frame's level
    std::vector<float> clarity;         // how cleanly one pitch fills the frame: 1 - YIN's deepest dip (a voice near 0.9, a strummed chord lower)
    float loudDb = 0.0f;                // the voice's loud parts (97th percentile of the frames' levels)
    float gateDb = -120.0f;             // the Gate it suggests: 12 dB over the bed of the file, 18 to 45 dB under the loud parts
    std::vector<Note> notes;
    std::vector<double> marks;          // the voice's pulses, in file samples, through every voiced stretch
    std::vector<std::uint8_t> markVoiced;

    double frameTime (int frame) const noexcept { return (frame + 0.5) * frameHop; }   // in file samples
    int frameAt (double sample) const noexcept;
    bool empty() const noexcept { return midi.empty(); }
};

/** What the analysis can say about the key, for the page's Find key. */
struct KeyGuess
{
    int key = 0, scale = 0;
    double refCents = 0.0;
    double confidence = 0.0;            // 0 to 1
};

/** Works out the pitch and the pulses of a mono voice. 'progress' is told 0 to 1 and may return false to stop
    (the result is then empty). Any thread but the sound thread; takes about a second for three minutes at 48 kHz. */
Analysis analyse (const float* mono, std::size_t length, double rate, const std::function<bool (float)>& progress = {});

/** Settings' key and scale's notes, by pitch class (true = a target). */
std::array<bool, 12> scaleNotes (int key, int scale) noexcept;

/** The Gate in use: the setting, or the analysis's own suggestion when the setting is autoGate. */
double gateFor (const Analysis& a, const Settings& s) noexcept;

/** The shift, in cents, of every frame: the three stages run on the pitch line. 0 where nothing moves. */
std::vector<float> shiftCurve (const Analysis& a, const Settings& s);
/** The pitch line after the stages (MIDI; 0 where not voiced), for the page's picture. */
std::vector<float> tunedLine (const Analysis& a, const std::vector<float>& shift);

KeyGuess findKey (const Analysis& a);

/** The stretches the shift touches (each a whole phrase, so the re-singing never starts mid-note), in samples [from, to). */
std::vector<std::pair<std::size_t, std::size_t>> phrases (const Analysis& a, const std::vector<float>& shift);

/** Re-sings every channel on the shifted pitch line into 'out' (same length as 'in'), but only in the phrases
    that touch [from, to); everywhere else 'out' is left as it was. With [0, length) and 'out' a copy of 'in',
    the result is the whole tuned file. The same samples whether done in one go or piece by piece. */
void render (const std::vector<const float*>& in, const std::vector<float*>& out, const Analysis& a,
             const std::vector<float>& shift, std::size_t from, std::size_t to);

/** Names for the page and the report. */
const std::vector<std::string>& keyNames();       // "C", "C#" ... "B"
const std::vector<std::string>& scaleNames();     // "Major", "Minor", "Chromatic"

} // namespace gigrig::tune
