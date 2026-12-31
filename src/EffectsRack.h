#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "effects/Chain.h"
#include "BassSwitch.h"
#include "QueuedWriter.h"

#include <array>
#include <functional>
#include <atomic>
#include <memory>
#include <vector>

namespace gigrig
{

/** The effects stage inside the audio engine (built 23 Nov 2026, see docs/effects.md).

    Up to four chains. Each takes one input socket, runs it through its row of effects and
    sends the result out on a return (or a pair), so the mixer (or an amp pedal fed from a
    mixer output) hears it. The looper records the effected sound in place of a socket,
    so effects are baked into loops, as the design says.

    Also here, because they need the same audio: listening A/B against the dry sound or
    a real pedal on another socket, the level match, Capture (dry, reference and effected
    into one WAV), and the amp capture (a test sound out through an amp pedal and back,
    for making a NAM model of it). */
class EffectsRack
{
public:
    static constexpr int numChains = 4;
    static_assert (numChains == BlockLaps::chainsTimed && fx::Chain::maxSlots == BlockLaps::slotsTimed, "effects/BlockLaps.h counts the chains and their slots: keep it in step");

    enum class Listen { effects, dry, reference };

    /** Where a chain's sound goes: a return pair, one return, or nowhere. */
    struct Output
    {
        int firstReturn = 2;    // 0-based: 2 = return 3 (ST1 left on the CQ)
        bool pair = true;       // also on the next return (the same mono sound on both)
        bool operator== (const Output&) const = default;
    };

    struct Routing
    {
        bool on = false;
        int source = 9;         // 0-based input: 9 = socket 10
        Output out;
        int looperHears = -2;   // socket the looper hears it as: -2 = its own socket, -1 = not at all, else 0-based socket
        Listen listen = Listen::effects;
        int reference = 7;      // 0-based input for A/B against a real pedal (socket 8: where the board and the Dream come back)
        float trimDb = 0.0f;    // the chain's own level, set by hand or by the level match
        juce::String name;      // "Drive test", shown on screen
    };

    EffectsRack();
    ~EffectsRack();

    //==============================================================================
    // Message thread.

    double sampleRate() const noexcept                  { return rate; }

    void setEnabled (bool on) noexcept                  { enabled.store (on); }
    bool isEnabled() const noexcept                     { return enabled.load(); }

    fx::Chain& chain (int c)                            { return chains[(size_t) c].chain; }
    Routing routing (int c) const;
    void setRouting (int c, const Routing& r);
    void setListen (int c, Listen l);
    /** Effects -> dry or reference -> effects, as a pedal switch would. */
    void toggleListen (int c);

    // ---- pedal switches (an RC-600 switch taken from the looper) ----
    /** action: 0 = A/B (effects against dry or the reference), 1 = the whole chain on/off,
        2 = tap tempo (for synced delays, any chain), 3 = bend the chain's whammy while the
        switch is held (toe down on the press, heel on the release), 4 = the test take (record,
        then play, then stop; any chain), 5 = a delay throw while the switch is held (the chain's
        delay catches what is played or sung; let go and the repeats ring out), 6 = rock the chain's
        wah while the switch is held (toe on the press, heel on the release), 7 = the chain's next
        amp sound (steps round the amp models, see nextAmp), 10 + k = slot k on/off; 91 and 92 (3 Dec 2026) =
        the chain's next and previous drive preset (stepDrive, done by SongBook through onStepDrive), 93 = the
        previous amp sound. These belong to the song: loading a song that names switches replaces them all (SongBook).
        The numbers are only in memory (song files use words), but keep them: the remote page sends them. */
    struct PedalAssign
    {
        int sw = -1;        // pedal switch (0..8 = switches 1 to 9, 9 = CTL3, 10 = CTL4, 11 to 16 the board's own, Pedal.h), -1 = none
        int chain = 0;
        int action = 0;
        int bank = 0;       // 0 = both looper banks (every row before 27 Dec 2026); 2 = looper Bank 2's own row (bankOwn)
    };
    /** FX switches by looper bank (Tom, 27 Dec 2026; docs/songs.md, "FX switches in Bank 2"): Bank 2 plays the same rows as
        Bank 1 unless a switch has rows of its own for Bank 2 (bank 2); then, in Bank 2, that switch does only those.
        actionFree on a Bank 2 row gives the switch back to the looper in Bank 2. Nothing marked: exactly as before. */
    static constexpr int bankOwn = 2;
    static constexpr int actionFree = 95;
    /** Actions that work on no chain in particular. */
    static constexpr bool needsNoChain (int action) noexcept  { return action == 2 || action == 4 || action == actionPedalToe || action == actionFree; }
    /** Is this row what the switch does with the looper in this bank (0 = Bank 1, 1 = Bank 2)? */
    bool rowActs (const PedalAssign& a, int sw, int loopBankNow) const noexcept;
    /** Audio thread, after the looper's block: the looper's bank now (0 or 1). One number, no work. */
    void setLoopBank (int b) noexcept                   { loopBank.store (b); }
    int loopBankNow() const noexcept                    { return loopBank.load(); }
    /** The jobs a switch has in one bank, as pedalUse says them for the bank in use. */
    juce::String pedalUseIn (int sw, int loopBankNow) const;
    static constexpr int numPedalAssigns = 24;     // 6 until 2 Dec 2026, 12 until 3 Dec (a song with the looper off can give all 17 switches to the effects)
    static constexpr int actionPedalToe = 90;       // a held switch stands in for the expression pedal: toe down while held, heel down when let go
    static constexpr int actionNextDrive = 91;      // the chain's next drive preset (Tom, 3 Dec 2026)
    static constexpr int actionPreviousDrive = 92;  // the chain's previous drive preset
    static constexpr int actionPreviousAmp = 93;    // the chain's previous amp sound (7 is the next)
    /** The amp's own Vibrato on and off (30 Dec 2026, Tom: the tremolo is on the amp's face now, and its footswitch must still
        work): the switch flips the setting "vibrato" of the chain's amp, as the real amp's footswitch does. A slot action
        (10 + k) switches a whole effect, and the amp must stay on, so this is a job of its own. 94 is the BASS switch, 95 Free. */
    static constexpr int actionAmpVibrato = 96;
    /** 10 + k: slot k on/off. Every other number at 10 or above is an action of its own. */
    static constexpr bool isSlotAction (int action) noexcept    { return action >= 10 && action < actionPedalToe; }
    PedalAssign pedalAssign (int i) const noexcept;
    void setPedalAssign (int i, PedalAssign a) noexcept;
    /** Any thread. True if the effects use this switch (so the looper must not); presses are
        carried out on the message thread. */
    bool takePedal (int sw, bool isDown, bool stillHeld = false);
    /** Hold an effect switch to open that effect's page on the board's screen (Tom, 6 Dec 2026). A switch held
        for the looper's two seconds asks for the page of what it switches: a slot's own page, or the chain's
        pedalboard (slot -1) for chain on/off, compare, the toe switch and the drive steps, or the chain's amp
        (slot openTheAmp) for the amp steps. Switches whose job IS the hold (wah, whammy, throw, harmony, pedal toe), tap and the test
        take ask for nothing. Only a request for the screen: it changes nothing that is heard (the press itself
        has already done its job). 'count' goes up by one with each request; any thread. */
    static constexpr int openTheAmp = -2;
    struct OpenAsk { int count = 0, chain = -1, slot = -1; };
    OpenAsk openAsk() const noexcept    { return { openCount.load(), openChain.load(), openSlot.load() }; }
    /** What a hold on this row would open: false for none. */
    bool openTargetFor (const PedalAssign& a, int& chainOut, int& slotOut) const noexcept;
    /** Message thread: the same press or release carried out before this returns (takePedal hands
        it on and returns at once). tapMs is the moment of the press on the tap tempo's clock. For
        the virtual soundcheck, which makes a recording's switch presses again. */
    bool takePedalNow (int sw, bool isDown, double tapMs);
    /** Message thread: for a switch row whose action flips something (a slot, a chain, A/B, the
        toe switch) 1 or 0 as it stands now; -1 for any other action or an empty row. The virtual
        soundcheck uses it to start a recording's switches where they were on the night. */
    int pedalToggleState (const PedalAssign& a) const;
    /** Message thread: what a pedal press does. */
    void doPedalAction (const PedalAssign& a);
    /** Message thread. The SONG knob turned while a harmony switch is held changes that harmony's key, one key a click,
        round from B to C (Tom, 17 Dec 2026: the quick way to change key on the vocal chain). A harmony switch is one whose
        job is the harmony while held, or the on/off of a harmony slot. An on/off switch whose key was turned while it was down
        is put back as it was when it is let go, so changing the key never switches the harmony off or on. Returns the line for
        the report, empty when no harmony switch is down (the knob then browses songs as before). */
    juce::String turnHeldHarmonyKey (int clicks);
    /** Any thread: is this switch down now, as the effects last heard it. */
    bool switchIsDown (int sw) const noexcept   { return sw >= 0 && sw < maxSwitches && switchDown[(size_t) sw].load(); }

    /** Message thread: moves the Pedal of the first whammy in a chain to the toe (down) or the
        heel. The whammy's Bend time sets how fast it gets there. False if the chain has none. */
    bool bendWhammy (int chain, bool toeDown);
    /** Message thread: the same for the first wah in a chain. Its Sweep time sets how fast it travels. */
    bool sweepWah (int chain, bool toeDown);
    /** Message thread: the delay throw. Sets the "throw" setting of the first effect in the chain
        that has one to Catching (held) or Ready (let go). False if the chain has none. */
    bool holdThrow (int chain, bool held);
    /** The harmony sings only while a switch is held: its "hold" setting goes to Singing and back to Ready.
        A harmony that is switched off is switched on by the first press. False when the chain has none. */
    bool holdHarmony (int chain, bool held);
    /** Message thread: the amp-cycling switch. Sets the first amp in the chain to the next amp
        model in the chain's list (setAmpCycle), or in the models folder when the list is empty,
        going round to the first after the last. The amp fades from one to the other by itself.
        Returns a line for the screen ("Chain 1 amp: Dream 65 - Driven"). */
    /** Message thread: the chain's amp's Vibrato on or off (actionAmpVibrato); -1 when the chain has no amp. */
    int ampVibratoOn (int chain) const;
    juce::String flipAmpVibrato (int chain);
    juce::String nextAmp (int chain, int step = 1);
    /** Message thread: the drive-stepping switches. The rack does not know the presets, so SongBook does the
        swap (SongBook::stepDrive); set once at start. step +1 next, -1 previous. */
    std::function<void (int chain, int step)> onStepDrive;
    /** The drive presets the drive-stepping switches step through on a chain ("drives =" lines; empty = every drive preset). */
    void setDriveCycle (int chain, const juce::StringArray& presets);
    juce::StringArray driveCycle (int chain) const;
    /** The last thing a drive-stepping switch did, for the screen and the report (SongBook writes it). */
    juce::String driveNote;
    /** The amp models the amp-cycling switch steps through on a chain (empty = every model installed). */
    void setAmpCycle (int chain, const juce::StringArray& models);
    juce::StringArray ampCycle (int chain) const;
    /** The last thing nextAmp() did, for the screen and the report. */
    juce::String ampNote;

    /** Whether delays and reverbs ring out when a chain's effects are changed (another song,
        another preset), or are cut in 10 ms. On by default; a rig setting, saved with the rack. */
    void setTailsRingOut (bool shouldRing);
    bool tailsRingOut() const noexcept                  { return tails; }
    /** How many chains have an old set of effects still ringing out right now. */
    int tailsRinging() const noexcept;

    /** The presets a chain was built from, in the order they were loaded and added (empty when
        the chain was built by hand). Kept so "Keep these sounds for this song" can name the
        presets instead of copying their settings. Message thread. */
    juce::StringArray recipe (int chain) const;
    void setRecipe (int chain, const juce::StringArray& presets);
    /** The chain as it was when it was last loaded (by a song, or by Load and Add to chain), so
        "Update its presets" can tell which knobs were turned since and save only those: a
        song's own changes on top of a preset must not leak into the preset. Saved with the rack. */
    const fx::ChainModel& baseline (int chain) const;
    void setBaseline (int chain, const fx::ChainModel&);

    /** Message thread: moves the Pedal of every volume pedal in every chain to one position
        (0 heel .. 100 toe). Tom's one pedal is a blend: the electric chain's volume pedal as
        it is and the acoustic chain's reversed both follow it. Where a real expression pedal
        will arrive. Returns how many it moved. */
    int moveVolumePedals (float position);
    /** Where the expression pedal is now, for volume pedals in a chain that is just being loaded. */
    float livePedal() const noexcept                    { return toeOn ? 100.0f : blendPosition; }
    bool pedalHasMoved() const noexcept                 { return pedalMoved; }
    /** Where the expression pedal itself was last put (0 heel .. 100 toe), and how many times it has been moved. */
    float expressionNow() const noexcept                { return expressionAt.load(); }
    int expressionMoves() const noexcept                { return expressionCount.load(); }

    /** Message thread: the one expression pedal (0 heel .. 100 toe). It is the blend (every
        volume pedal follows it) until the toe switch is on; then it rocks the wah or whammy
        the toe switch engaged. A real pedal, and the Pedal sliders on screen, call this. */
    void moveExpressionPedal (float position);
    // ---- the BASS switch (BassSwitch.h; Tom, 18 Dec 2026: SW 7 is the bass in every song) ----
    /** Message thread. Setup.on false gives CTL3 back to the songs' rows and changes no sample. */
    void setBassSetup (const bass::Setup&);
    /** Message thread: true when a chain hands its sound to the looper and the mixer on this socket in place of a socket of
        its own (its "Looper in" set to that socket), switched on or not: the BASS switch plays the bass chain while it is off. */
    bool feedsSocket (int socket) const
    {
        for (int c = 0; c < numChains; ++c)
            if (socket >= 0 && chains[(size_t) c].route.looperHears == socket)
                return true;
        return false;
    }
    bass::Setup bassSetup() const noexcept              { return bassSet; }
    /** Which chain is the bass, which are the guitars, which one the pedal blends back in, as the chains stand now. */
    bass::Roles bassRoles() const;
    /** True while the bass plays and the guitars are silent. Never saved: the rig always starts with the guitars. */
    bool bassPlaying() const noexcept                   { return bassOn; }
    /** Loop blocks (LoopBlocks.h, 29 Dec 2026): a loop that was played through the bass chain, lent to that chain's own
        input for this block, so it sits under whatever the guitars are doing. Sound thread, before process(); nullptr
        (always, but while a bass loop block goes round) = nothing lent, and then not one sample changes. The chain is
        heard while it is lent whatever the BASS switch says, and with the bass playing the two are added. */
    void lendBass (const float* block) noexcept        { lentBass = block; }
    /** The chain the BASS switch plays, as last worked out (-1: none, or the switch is off). */
    int bassChainNow() const noexcept                   { return bassChainIs.load(); }
    /** Message thread: the press of the BASS switch, or the screen's button. Starting the bass puts the blend guitar at
        nothing until the pedal moves (heel = bass alone); stopping it puts every volume pedal back where the pedal stands. */
    void setBassPlaying (bool shouldPlay);
    /** The blend guitar's level now, 0 to 1 (0 until the pedal moves after the bass started). */
    float bassBlendLevel() const noexcept               { return bassBlend; }
    /** A made-up pedal action for the BASS switch, only for the virtual soundcheck's "where the switches stood" lines
        (pedalToggleState, doPedalAction): never in a song file. */
    static constexpr int actionBass = 94;
    /** Any thread: true when a press of CTL3 / SW 7 is the BASS switch's and not the song's rows'. */
    bool bassTakesSwitch() const noexcept               { return bassTaken.load(); }
    /** The BASS switch's lines for the report. */
    juce::String bassText() const;

    /** Message thread: the toe switch under the pedal (CTL4 on the RC-600 for now), pedal
        action 9. On: the electric goes to full and the acoustic is muted (every volume pedal
        to the toe), and the first wah or whammy in the chain is switched on and takes over the
        pedal. Off: that effect is switched off and the blend comes back where the pedal was
        left. Returns true if it is now on. */
    bool toeSwitch (int chain);
    /** Any thread: the switch whose row gives it the toe switch job in this song (CTL4 in Tom's songs), or -1. The
        expression pedal's own toe switch presses this switch, so it does what the song says and a soundcheck notes it. */
    int toeSwitchSwitch() const noexcept
    {
        for (int i = 0; i < numPedalAssigns; ++i)
            if (const auto a = pedalAssign (i); a.sw >= 0 && a.action == 9 && rowActs (a, a.sw, loopBank.load()))
                return a.sw;
        return -1;
    }
    bool toeSwitchOn() const noexcept                   { return toeOn; }

    /** Called on the message thread after a pedal press changed something (so the screen can follow). */
    std::function<void()> onPedalAction;
    /** A line for each switch the effects use, for the report and the screen. */
    juce::String pedalText() const;
    /** What the effects do with one pedal switch, in a few words ("chain 2 wah sweep while held"),
        or nothing when the looper has it: the effects are off, or no row names the switch.
        The Looper tab shows it on the switch's tile, so a switch that no longer loops says so. */
    juce::String pedalUse (int sw) const;
    /** A bit for each pedal switch (0 to 31) whose own looper job never happens because the effects or the BASS switch have it:
        for the looper's safety check (LooperLayout.h, dangers). */
    juce::uint32 switchesTaken() const      { return switchesTakenIn (0) | switchesTakenIn (1); }      // in either bank
    /** The same for one looper bank (0 = Bank 1, 1 = Bank 2): what the safety check works from since 28 Dec 2026, because a
        switch can be the looper's in one bank and an effect's in the other. */
    juce::uint32 switchesTakenIn (int loopBankNow) const
    {
        juce::uint32 mask = 0;
        for (int sw = 0; sw < 32; ++sw)
            if (pedalUseIn (sw, loopBankNow).isNotEmpty())
                mask |= 1u << (unsigned) sw;
        return mask;
    }
    /** What switchesTakenIn would say with these rows in place of the rack's own (the effects on, the BASS switch as it is):
        for judging a change before it is made. */
    static juce::uint32 switchesTakenBy (const std::vector<PedalAssign>& rows, int loopBankNow) noexcept
    {
        juce::uint32 mask = 0;
        for (int sw = 0; sw < 32; ++sw)
        {
            bool own = false, ownActs = false, shared = false;
            for (const auto& a : rows)
                if (a.sw == sw)
                {
                    if (a.bank == bankOwn)  { own = true; ownActs = ownActs || a.action != actionFree; }
                    else                    shared = true;
                }
            if (loopBankNow == 1 && own ? ownActs : shared)
                mask |= 1u << (unsigned) sw;
        }
        return mask;
    }

    /** Loudest peak on an input since the last call (every input, whether a chain uses it or not). */
    float takeSocketMax (int input) noexcept            { return input >= 0 && input < 16 ? socketMax[(size_t) input].exchange (0.0f) : 0.0f; }

    /** Frees old effect sets, and saves the rack's state if it changed. Call about 10 times a second. */
    void tick();

    // ---- Match (Tom, 31 Dec 2026; effects/LevelMatch.h; docs/effects.md, "Swapping drives") ----
    /** Message thread. Sets one drive's level so what leaves it is as loud as what goes in, judged on what is being
        played now. One match at a time: a new one takes the place of one still listening. An error in plain words,
        or nothing. The work is done by tick(). */
    juce::String startMatch (int chain, int slot);
    void stopMatch();
    struct MatchNow
    {
        int chain = -1, slot = -1;      // -1: nothing to show
        bool busy = false, failed = false;
        double progress = 0.0;          // 0 to 1 of this round's listening
        juce::String text;              // "Match: keep playing... 1.2 of 3 s", "Matched: Level 3.2 (was 5.0)"
    };
    /** What the screens show: a match at work, or the last one's outcome for a few seconds after it ended. */
    MatchNow matchNow() const;
    /** tick() calls this with the time gone by; the self-test calls it with its own clock. */
    void matchTick (double seconds);

    /** The rack's whole state (routing and every chain) as text, for the app's own memory. */
    juce::String stateText() const;
    void loadStateText (const juce::String& text);
    static juce::File stateFile();
    void saveState();

    /** False while the self-test runs, so its pretend rigs never write over the real memory file
        (found 27 Nov 2026: a self-test run on a real machine left the test's settings behind). */
    static inline std::atomic<bool> memoryOnDisk { true };
    void markChanged() noexcept                         { dirty = true; }

    // ---- meters and figures ----
    float takeInputPeak (int c) noexcept                { return chains[(size_t) c].inPeak.exchange (0.0f); }
    float takeOutputPeak (int c) noexcept               { return chains[(size_t) c].outPeak.exchange (0.0f); }
    float takeReferencePeak (int c) noexcept            { return chains[(size_t) c].refPeak.exchange (0.0f); }
    bool guardTripped (int c) const noexcept            { return chains[(size_t) c].guard.load(); }
    void clearGuard (int c) noexcept                    { chains[(size_t) c].guard.store (false); }
    /** Biggest share of the audio block the rack used since the last call, 0..1. */
    double takeLoad() noexcept                          { return peakLoad.exchange (0.0); }

    struct Levels
    {
        double effectsDb = -100.0, compareDb = -100.0;  // compare = the reference if one is set, else the dry
        double playedSeconds = 0.0;
    };
    /** Average levels while the guitar was played, since the last call. */
    Levels takeLevels (int c) noexcept;

    // ---- Capture: dry, reference and effected of one chain ----
    juce::String startCapture (int c, const juce::File& folder);
    void stopCapture();
    bool isCapturing() const noexcept                   { return capturing.load(); }
    double captureSeconds() const noexcept;
    juce::File lastCaptureFile() const                  { return lastCapture; }
    static constexpr double maxCaptureSeconds = 180.0;

    // ---- Amp capture: a test sound out through an amp pedal and back ----
    struct AmpCaptureSetup
    {
        Output out { 2, true };     // the return(s) that feed the amp
        int input = 7;              // 0-based socket the amp comes back on
        float levelDb = -12.0f;     // the test sound's loudest peak
        juce::String name;          // "Dream 65 A edge of breakup"
        juce::File soundFile;       // empty = the app's own test sound
        bool mic = false;           // a microphone on a speaker cabinet comes back, not an amp pedal's own output (13 Dec 2026)
        float roomNoiseDb = 1.0f;   // the room-noise check's loudest moment, dBFS; above 0 = not checked
        juce::String levelFrom;     // how the test sound's peak was set: "playing", "matched", or empty = by hand
    };
    /** Starts playing the test sound and recording. Returns an error, or an empty string. */
    juce::String startAmpCapture (const AmpCaptureSetup& setup, const juce::File& folder, double latencyMs, const juce::String& latencySource);
    void stopAmpCapture();
    bool isAmpCapturing() const noexcept                { return ampPlaying.load(); }
    /** 0..1 through the test sound. */
    double ampCaptureProgress() const noexcept;
    double ampCaptureSeconds() const noexcept;
    juce::File lastAmpCaptureFile() const               { return lastAmpCapture; }
    float takeAmpReturnPeak() noexcept                  { return ampReturnPeak.exchange (0.0f); }
    /** True once the test sound has finished by itself (it then stops recording on the next tick). */
    bool ampCaptureFinished() const noexcept            { return ampDone.load(); }

    // ---- Level match (13 Dec 2026): makes the test sound reach the amp as loud as the guitar does ----
    // A line output is far hotter than a guitar, and the Scarlett has no level knob on its line outputs, so a peak
    // in dBFS read off the guitar's input is not the same voltage on an output. With the lead that will feed the
    // amp plugged into the guitar's own input (same Gain, same Inst), a short quiet tone goes out and the level it
    // arrives at says how far apart the two are. Played like the capture: the rig plays nothing else meanwhile.
    static constexpr float levelToneDb = -40.0f;
    static constexpr double levelToneSeconds = 1.5;
    /** Starts the tone on `out`, listening on 0-based socket `input`. Returns an error, or an empty string. */
    juce::String startLevelTone (const Output& out, int input);
    void stopLevelTone() noexcept                       { tonePlaying.store (false); }
    bool isLevelToneSounding() const noexcept           { return tonePlaying.load(); }
    /** True once the tone has finished by itself; levelToneHeardDb() then says how loud it came back (-100 = nothing). */
    bool levelToneFinished() const noexcept             { return toneDone.load(); }
    float levelToneHeardDb() const noexcept;
    /** The test sound's peak that makes it arrive as loud as the guitar's peak did: the tone went out at toneDb and came
        back at heardDb, the guitar peaked at guitarDb on the same input. Held between -60 and -1 dBFS. */
    static float matchedLevel (float toneDb, float heardDb, float guitarDb) noexcept;

    /** True while the amp capture's test sound or the level tone plays. Then the rig plays nothing else: the mixer, the
        break music and Bluetooth stand aside, and AudioEngine silences every output but the capture's own. */
    bool captureSounding() const noexcept               { return ampPlaying.load() || tonePlaying.load(); }
    /** Audio thread, after process(): whether this block played the capture's sound, and (if so) puts it on its returns,
        replacing whatever is there. outputFor(r) gives return r's buffer or null. */
    bool capturedThisBlock() const noexcept             { return captureBlock; }
    template <typename OutputFor>
    void writeCaptureOutputs (OutputFor&& outputFor, int numSamples) noexcept
    {
        if (! captureBlock || numSamples > (int) captureOut.size())
            return;

        for (int r = captureFirst; r <= (capturePair ? captureFirst + 1 : captureFirst); ++r)
            if (r >= 0 && r < 8)
                if (auto* out = outputFor (r))
                    juce::FloatVectorOperations::copy (out, captureOut.data(), numSamples);
    }

    // ---- Test take: play once, then hear it round and round through the chains while turning knobs ----
    // Records the dry input of every chain that is on (before its effects). Played back, each
    // of those chains hears its part of the take in place of its socket, all in step, so a
    // whole performance (guitar and voice together, say) can be listened to hands-free. A
    // chain that was off while recording stays live, to play or sing along with the take.
    enum class TakeState { none, recording, ready, playing };
    static constexpr double maxTakeSeconds = 60.0;
    /** Starts recording. Returns an error, or an empty string. */
    juce::String startTake();
    /** Ends recording (the take is kept, with silence at either end trimmed off) or stops playback. */
    void stopTake();
    /** Plays the take round and round. Returns an error, or an empty string. */
    juce::String playTake();
    /** Ends recording, keeps the take and saves it in the takes folder. Returns a line for the screen. */
    juce::String finishTake();
    /** One press at a time: record, then (next press) keep it and play it round and round, then stop.
        What a pedal switch does. Returns a line for the screen. */
    juce::String takeStep();
    /** The last thing takeStep() or a pedal press did, for the screen. */
    juce::String takeNote;
    juce::String panelNote;         // the Effects tab's last message (a save, a load), so the report can carry it
    TakeState takeState() const noexcept;
    /** How long the take is (or how much has been recorded so far). */
    double takeSeconds() const noexcept;
    bool takeHolds (int c) const noexcept;
    juce::String takeName() const                       { return takeLabel; }
    /** A WAV with one channel per chain (silent for a chain the take does not hold). */
    juce::String saveTake (const juce::File& file);
    juce::String loadTake (const juce::File& file);
    static juce::File takeFolder();
    /** "Take 'x': 12.4 s of chains 1 and 2, playing" for the screen and the report. */
    juce::String takeText() const;

    /** How much of each audio block a chain's effects use, 0..1: on average lately, and at its busiest in the last 10 seconds. */
    struct ChainLoad { double average = 0.0, busiest = 0.0; };
    ChainLoad chainLoad (int c) const noexcept;

    /** The app's own test sound at a rate: blips to line up, sweeps, noise and plucked chords at many levels. */
    static std::vector<float> makeTestSound (double rate);

    /** The effects part of the report. */
    juce::String reportText() const;
    /** "Electric: Amp model (NAM)": a chain's effect by its place, for the report's slow-block list. Message thread. */
    juce::String slotName (int chain, int slot) const;

    //==============================================================================
    // Audio thread.

    void prepare (double sampleRate, int maxBlock, int numIns);

    /** Runs every chain. Afterwards looperInputs() holds the inputs the looper should hear. */
    void process (const float* const* inputs, int numIns, int numSamples) noexcept;
    /** Before audio starts: time every effect of every chain into 'laps' (`effects/BlockLaps.h`, 17 Dec 2026). It only reads the clock. */
    void setLaps (BlockLaps* l) noexcept
    {
        laps = l;
        for (int c = 0; c < numChains; ++c)
            chains[(size_t) c].chain.setLaps (l, BlockLaps::chainSlot + c * BlockLaps::slotsTimed, BlockLaps::rackRest);
    }
    const float* const* looperInputs (const float* const* inputs, int numIns) const noexcept
    {
        return (int) feed.size() >= numIns && numIns > 0 ? feed.data() : inputs;
    }
    /** Stereo from a chain (Tom, 28 Dec 2026: "pedal in the chain, hidden stereo"; docs/effects.md, "Stereo from a
        chain"). A chain is one signal, and what looperInputs hands on is that one signal exactly as it always was.
        A stereo effect in the chain (a chorus, a reverb or a delay with Width up) also makes a side signal: left is
        the chain's sound plus it, right the chain's sound minus it. Audio thread, after process: for each socket the
        side signal of the chain that feeds it, at the chain's own level and fades, or null where there is none in
        this block (which is every socket, always, unless such an effect is on and sounding). Only the mixer takes
        it, and adds it only to what is heard in stereo. */
    const float* const* looperSides() const noexcept    { return sideFeed.data(); }
    int numLooperSides() const noexcept                 { return (int) sideFeed.size(); }

    /** Adds the chains' sound (and the amp capture's test sound) to the returns. outputFor(r) gives return r's buffer or null. */
    template <typename OutputFor>
    void addOutputs (OutputFor&& outputFor, int numSamples) noexcept
    {
        if (! running)
            return;

        for (int r = 0; r < 8; ++r)
            if (auto* out = outputFor (r))
                if (returnUsed[(size_t) r])
                    juce::FloatVectorOperations::add (out, returnMix.data() + (size_t) r * (size_t) blockCapacity, numSamples);
    }

    /** The song's tempo for effects that follow it, such as a synced delay (0 = not known yet).
        Audio thread, before process(). */
    void setTempo (double looperBpm) noexcept
    {
        const double bpm = looperBpm > 0.0 ? looperBpm : tappedBpm.load (std::memory_order_relaxed);
        tempoFromLoop.store (looperBpm > 0.0, std::memory_order_relaxed);
        tempoNow.store (bpm, std::memory_order_relaxed);
        for (auto& c : chains)
            c.chain.setTempo (bpm);
    }

    /** Tap tempo, for synced delays when no loop has set the tempo. Any thread except audio:
        a press at 'ms' (Time::getMillisecondCounterHiRes). Two taps set it; up to four are
        averaged; a gap over 2 seconds starts again. */
    void tap (double ms);
    /** The tempo the effects use now, and where it came from (for the screen and report). */
    double effectsTempo() const noexcept                { return tempoNow.load(); }
    /** The tapped tempo while it is the one in use (no loop has set one), else 0: for the screens' top bar and the Tap pad. */
    double tappedTempo() const noexcept                 { return tempoFromLoop.load() ? 0.0 : tappedBpm.load(); }
    juce::String tempoText() const;

    /** Silences the rack (measuring, glitch check): nothing out, and the looper hears the raw inputs. */
    void bypassBlock (const float* const* inputs, int numIns, int numSamples) noexcept;

private:
    juce::String pedalAssignText (const PedalAssign&, bool brief) const;
    bool rockPedal (int chain, const char* type, bool toeDown);
    std::atomic<double> tempoNow { 0.0 }, tappedBpm { 0.0 };
    std::atomic<int> openCount { 0 }, openChain { -1 }, openSlot { -1 };
    static constexpr int maxSwitches = 32;
    std::array<std::atomic<bool>, maxSwitches> switchDown {};      // set by takePedal and takePedalNow
    std::array<bool, maxSwitches> keyTurnedInHold {};               // message thread: the harmony's key was turned during this hold
    /** The jobs that last as long as the foot is down: whammy, throw, wah, harmony, pedal toe. */
    static bool isHoldAction (int action) noexcept      { return action == 3 || action == 5 || action == 6 || action == 8 || action == actionPedalToe; }
    std::array<std::atomic<bool>, maxSwitches> holdsOwed {};        // a press started a hold job that its release must end
    std::array<std::array<int, 6>, maxSwitches> heldJobs {};        // message thread: chain * 256 + action + 1 of each job a press started, 0 = none
    void doHold (const PedalAssign&, bool held);
    /** Message thread: does a hold job and remembers it for the switch's release. */
    void startHold (int sw, const PedalAssign&);
    /** Message thread: lets go of every hold job the switch's press started, whatever its rows say now. True when there was one. */
    bool endHolds (int sw);
    void noteSwitch (int sw, bool isDown) noexcept      { if (sw >= 0 && sw < maxSwitches) switchDown[(size_t) sw].store (isDown); }
    /** Message thread: a switch went down (forget a turn of an earlier hold) or up (put back an on/off the key knob was used under). */
    void keyHoldEdge (int sw, bool isDown);
    std::atomic<bool> tempoFromLoop { false };
    juce::SpinLock tapLock;
    double lastTapMs = -1.0e9;
    std::vector<double> tapGaps;

    struct ChainSlot
    {
        fx::Chain chain;
        Routing route;                                  // message thread's copy
        juce::StringArray recipe, ampCycle, driveCycle; // message thread
        fx::ChainModel baseline;                        // message thread
        std::atomic<bool> on { false };
        std::atomic<int> source { 9 }, outFirst { 2 }, looperHears { -2 }, reference { 7 }, listen { 0 };
        std::atomic<bool> outPair { true };
        std::atomic<float> trim { 1.0f };
        std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, refPeak { 0.0f };
        std::atomic<bool> guard { false };
        std::atomic<float> bassTarget { 1.0f };         // the BASS switch's level for this chain (1 = untouched)
        std::atomic<bool> bassForce { false };          // the bass chain plays while the bass does, even if it is switched off
        std::atomic<bool> bassSnap { false };           // BASS pressed: the blend guitar takes its new level at once (no glide)
        std::atomic<float> loadAverage { 0.0f }, loadPeak { 0.0f };
        std::array<float, 100> loadRing {};             // message thread: the busiest block in each of the last 100 ticks
        int loadRingAt = 0;
        std::atomic<double> effSum { 0.0 }, cmpSum { 0.0 };
        std::atomic<juce::int64> played { 0 };
        std::atomic<juce::int64> playedWide { 0 };      // samples for which it handed the mixer a side signal (the report's "Stereo:" line)

        // audio thread
        std::vector<float> wet, heard, takeDry;
        std::vector<float> side, sideHeard;     // the chain's stereo effects' side signal, and as the mixer is handed it (looperSides)
        float trimNow = 1.0f;
        float mixEffects = 1.0f, mixDry = 0.0f, mixRef = 0.0f;
        float bassNow = 1.0f;
        bool bassHeld = false;      // held silent by the BASS switch: what built up inside it then was never heard
        int drainLeft = 0;          // audio thread: samples still to run on silence after it was switched off
        double env = 0.0;
        int hot = 0;
        bool wasOn = false;
        // A chain switched on or off while the rack runs (a "chain on off" switch, the Effects tab's tick) fades over 10 ms
        // (17 Dec 2026): onGain is how much of it is there, 0 to 1, and offSeen says it has stood switched off in a running
        // rack, so a chain that is simply on when the sound starts is there in full from the first sample, as it always was.
        float onGain = 1.0f;
        bool offSeen = false;
    };

    void pushRouting (int c);

    std::array<ChainSlot, numChains> chains;
    BlockLaps* laps = nullptr;                              // audio thread (setLaps)
    std::atomic<bool> enabled { false };
    bool running = false;          // audio thread: this block produced output
    double rate = 48000.0;
    int blockCapacity = 0;
    std::vector<float> silence, returnMix;
    std::array<bool, 8> returnUsed {};
    std::vector<const float*> feed;
    std::vector<const float*> sideFeed;         // per socket: a chain's side signal for that block, or null (looperSides)
    std::atomic<double> peakLoad { 0.0 };
    std::array<std::atomic<float>, 16> socketMax {};
    std::array<std::atomic<int>, numPedalAssigns> assignSw, assignChain, assignAction, assignBank;
    std::atomic<int> loopBank { 0 };
    double envCoeff = 0.0;
    bool dirty = false, tails = true;
    bass::Setup bassSet;            // message thread
    std::atomic<bool> bassTaken { true };
    std::atomic<int> bassChainIs { -1 };
    const float* lentBass = nullptr;     // sound thread (lendBass)
    bool bassOn = false;            // message thread: the bass plays, the guitars are silent
    float bassBlend = 0.0f;         // message thread: the blend guitar's level, 0 to 1
    juce::String bassNote;          // what the first start with the BASS switch did to chains an old CTL3 row had left switched
    float blendGainAt (int chain, float position, bool& matched) const;    // message thread: the blend guitar's level for a pedal position
    void moveChainVolumePedals (int chain, float position);                // message thread: one chain's volume pedals only
    bool blendByPedals = false;     // message thread: under BASS the blend guitar's level is its own volume pedals' (blendGainAt)
    void applyBass();               // message thread: hands each chain its level (BassSwitch.h levelFor)
    void putOldBassToggleBack();
    bool toeOn = false;             // the toe switch: the pedal works a wah or whammy, not the blend
    int toeChain = 0;
    std::atomic<float> expressionAt { 100.0f };
    std::atomic<int> expressionCount { 0 };
    bool pedalMoved = false;        // the pedal (or a switch standing in for it) has been moved since the app started
    float blendPosition = 100.0f;   // where the blend was left when the toe switch went on
    int ticksSinceChange = 0;

    // ---- capture ----
    juce::TimeSliceThread writerThread { "Effects capture writer" };
    juce::SpinLock writerLock;
    std::unique_ptr<QueuedWriter> writer;
    std::atomic<bool> capturing { false };
    std::atomic<int> captureChain { 0 };
    std::atomic<juce::int64> capturedSamples { 0 };
    juce::File lastCapture;

    // ---- test take ----
    struct Take
    {
        std::array<std::vector<float>, numChains> data;     // all the same size
        std::array<bool, numChains> has {};
        juce::int64 start = 0, length = 0;                  // the part that is played, once trimmed
        double rate = 0.0;
    };
    std::unique_ptr<Take> take;                 // only swapped under takeLock; the audio thread uses it under a try-lock
    juce::SpinLock takeLock;
    std::atomic<int> takeMode { 0 };            // 0 = idle, 1 = recording, 2 = playing
    std::atomic<juce::int64> takeRecorded { 0 }, takePos { 0 };
    juce::String takeLabel;

    // ---- amp capture ----
    std::vector<float> testSound;               // only swapped while not playing
    std::atomic<bool> ampPlaying { false }, ampDone { false };
    std::atomic<juce::int64> ampPosition { 0 };
    std::atomic<int> ampOutFirst { 2 }, ampInput { 7 };
    std::atomic<bool> ampOutPair { true };
    std::atomic<float> ampGain { 0.25f };
    std::atomic<float> ampReturnPeak { 0.0f };
    std::unique_ptr<QueuedWriter> ampWriter;
    juce::SpinLock ampWriterLock;
    juce::File lastAmpCapture;
    juce::String ampSetupText;
    // What the capture (or level tone) plays this block, and where: audio thread only.
    std::vector<float> captureOut;
    bool captureBlock = false, capturePair = true;
    int captureFirst = 2;

    // ---- Match (message thread) ----
    fx::LevelMatcher matcher;
    int matchChain = -1;
    double matchShown = 0.0, matchClock = 0.0;      // seconds the outcome has been shown; the clock at the last tick
    juce::String matchReport;                       // the last match's line for the report

    // ---- level match tone ----
    std::atomic<bool> tonePlaying { false }, toneDone { false };
    std::atomic<juce::int64> tonePosition { 0 };
    std::atomic<int> toneOutFirst { 2 }, toneInput { 7 };
    std::atomic<bool> toneOutPair { false };
    std::atomic<float> toneHeard { 0.0f };
    double toneAngle = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsRack)
};

} // namespace gigrig
