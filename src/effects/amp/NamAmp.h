#pragma once

#include "../Effect.h"
#include "../Oversampler.h"
#include "AmpVibrato.h"
#include "AmpReverb.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace nam { class DSP; }

namespace gigrig::fx
{

/** "amp": plays a Neural Amp Modeler model (a .nam file), such as the ones trained from
    the Amp capture tab (Tom's Dream '65 settings). The model is the amp and its cab together.

    How it works: the model runs at the rate it was trained at (48 kHz). When the app runs
    at 96 kHz, the sound is taken down to 48 kHz and back up around the model with the same
    half-band filters the drives use, which costs a few samples of delay.

    Settings: input (how hard the model is driven; 0 dB = as hard as during the capture,
    when socket 10's gain is unchanged), output, and the text setting "model": the file name
    of a .nam file in the models folder (or a full path). Changing model fades across
    over 20 ms, so it never clicks.

    Its cab (29 Dec 2026, Tom's high gain Marshall): a capture of an amp HEAD needs a speaker cabinet after it, and
    one with its cab built in (Tom's Dream '65 captures) must not get a second. So a model can bring its own cab: a
    line in "Cabs.txt" in the model's folder, "<model name> = <response file> | <level dB> | <input dB>", and the cab is
    played inside the model at the model's rate (no more delay), fading across with it when the amp switch changes model.
    Level and input are that model's own trims (a head capture and a Dream capture want very different levels, and the
    amp's Input and Output knobs are shared by every model the switch steps through); either may be left off (0 dB), and
    the cab may be "none" (a model with its cab built in that only needs its levels). A model with no line plays as every
    build before, sample for sample. The file's words and layout are on Tom's disk: never rename, only add.

    Its Vibrato (30 Dec 2026, Tom: the pulsing volume on the amp's own face, named as the amp names it): the black-panel
    combo's oscillator, neon lamp and light cell worked out from its drawing (AmpVibrato.h), after the capture. Settings
    "vibrato" (the footswitch: on or off), "speed" and "intensity" (1 to 10, as the panel), added after every older
    setting and saved with presets and songs like Input and Output (not kept per capture: it is switched per song).
    Off, or Intensity at 1, is the amp as before, sample for sample.

    Its Reverb (30 Dec 2026, Tom: the spring reverb on the amp's own face): the same combo's reverb, its send, its long
    two-spring tank and its return with the Reverb pot, worked out from the drawing, the tank's data sheet and the
    published model of a spring (AmpReverb.h), after the capture and before the Vibrato, as in the amp. Setting "reverb"
    (1 to 10, as the panel), added after every older setting and saved with presets and songs. At 1, how it starts and how
    every older file reads, it is the amp as before, sample for sample. With Reverb up the amp has a tail (hasTail).

    The bass head's own tone controls (1 Jan 2027, Tom: "building the EQ into the amp, the SVT"): the 1970s-style valve
    bass head's panel as its manual gives it, six more settings after "reverb": "hbass" (Bass, 12 dB of cut or boost at
    40 Hz), "hmid" (Midrange, 20 dB of cut or 10 dB of boost) at "hfreq" (Frequency, the five-way switch: 220 Hz, 450 Hz,
    800 Hz, 1.6 kHz, 3 kHz), "htreble" (Treble, 20 dB of cut or 15 dB of boost at 4 kHz), and the two buttons "ultrahi"
    (9 dB up at 8 kHz) and "ultralo" (2 dB up at 40 Hz and 10 dB down at 500 Hz). Knobs 0 to 10, 5 = flat. They sit where
    the tone knobs sit (after the capture, before its cab) and are kept per capture with them, in "Amp tones.txt" (the
    line's fifth to tenth figures; a line of four reads them as flat, 800 Hz, both buttons out). Only the bass head's face
    shows them. Every knob at 5 and both buttons out (how they start, and how every older file reads) is the amp as
    before, sample for sample: the filters are not run. The knobs' law (straight in dB each side of 5) and the curves'
    widths are ours; the figures at the named frequencies are the manual's.

    Loading happens on the message thread; the audio thread only swaps pointers. */
class NamAmp final : public Effect
{
public:
    NamAmp();
    ~NamAmp() override;

    std::string typeId() const override             { return "amp"; }
    int latencySamples() const noexcept override    { return latency; }
    double cpuBudgetPercent() const noexcept override { return 45.0; }
    int pieceSize() const noexcept override         { return 128; }
    /** With its Reverb turned up the amp rings on like any reverb: a chain that is changed lets it ring out. */
    bool hasTail() const noexcept override          { return pReverb >= 0 && getParam (pReverb) > 1.0f; }
    /** But a stereo effect's side signal still ends here, Reverb or not: the amp bends the sound. */
    SideRule sideRule() const noexcept override     { return SideRule::ends; }
    /** Only the springs start afresh (Chain::resetEach): the model, its filters and the Vibrato carry on. */
    void restartTail() noexcept override;

    std::vector<std::string> textKeys() const override { return { "model" }; }
    void setText (const std::string& key, const std::string& value) override;
    std::string getText (const std::string& key) const override;
    std::string status() const override;
    void keepSetting (int index) override;

    /** The amp's tone knobs kept per capture (30 Dec 2026): "Amp tones.txt" beside the models. Bass Middle Treble Presence, 5 = as captured. */
    static constexpr const char* toneFileName = "Amp tones.txt";
    static std::array<float, 4> tonesFor (const std::string& modelFolder, const std::string& modelName);
    static bool keepTones (const std::string& modelFolder, const std::string& modelName, const std::array<float, 4>& tones);
    /** The whole line (1 Jan 2027): the four tone knobs, then the bass head's Bass, Midrange, Treble, Frequency (0 to 4),
        Ultra Hi and Ultra Lo (0 or 1). A line of four figures reads the last six as flat, 800 Hz, both out. */
    static constexpr int toneFigures = 10;
    using ToneLine = std::array<float, toneFigures>;
    static ToneLine flatTones() noexcept        { return { 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 2.0f, 0.0f, 0.0f }; }
    static ToneLine toneLineFor (const std::string& modelFolder, const std::string& modelName);
    static bool keepToneLine (const std::string& modelFolder, const std::string& modelName, const ToneLine& tones);
    /** The Frequency switch's five places, in Hz, left to right as on the panel. */
    static constexpr float headMidHz[5] { 220.0f, 450.0f, 800.0f, 1600.0f, 3000.0f };

    /** Where model file names are looked up (Documents/GigRig/Amp models). Set once at start. */
    static void setModelFolder (const std::string& folder);
    static std::string modelFolder();
    /** The model a new amp starts with when it is given none (the first of Tom's captures). */
    static void setDefaultModel (const std::string& nameOrPath);
    /** A second place a cab file named in Cabs.txt is looked for, after the model's own folder (Documents/GigRig/Responses). */
    static void setCabFolder (const std::string& folder);
    /** For the checks only: false makes models loaded from then on use the C library's own tanh, as every build
        before 10 Dec 2026 did. The rig always runs with the quick one (QuickTanh.h: the same curve, as exact). */
    static void setQuickCurve (bool quick);
    /** The most points a model's cab is given: 85 ms at 48 kHz, as the response file effect ("ir"). */
    static constexpr int maxCabTaps = 4096;
    /** The cab file's name, its level and its line's own words, as Cabs.txt gives them for a model (empty name = none). */
    struct CabLine { std::string file; float levelDb = 0.0f, inputDb = 0.0f; bool found = false; };
    static CabLine cabFor (const std::string& modelFolder, const std::string& modelName);
    /** For the checks only: true while the last block ran two models (the 20 ms fade from one to the next). */
    bool runningTwoModels() const noexcept      { return twoRunning.load (std::memory_order_relaxed); }
    /** For the checks only: true while the model rests (below). */
    bool modelResting() const noexcept          { return modelAsleep.load (std::memory_order_relaxed); }
    /** For the checks only: false keeps the model working whatever it is fed (the amp of every build before). */
    void letModelRest (bool may) noexcept       { mayRest = may; }

    /** With its Reverb up the amp rings on, and a chain that is changed runs the old row from the amp on silence until
        the springs have died away (Chain::processInner), seconds of a second model beside the new row's (review,
        1 Jan 2027: a DSP spike on every song change with the amp's Reverb up). So with Reverb up, once the amp has been
        fed nothing but exact silence for a tenth of a second and its model has put out under a millionth all that
        while, the model rests: it is not worked on and puts out silence, and the springs and Vibrato carry on. The first
        sample that is not silence wakes it where it was. With Reverb at 1 (every amp saved before the Reverb) it never
        rests: not one sample changes. */
    static constexpr double restAfterSeconds = 0.1;
    static constexpr float restBelow = 1.0e-6f;

private:
    struct Model;

    void onPrepare (double rate, int maxBlock) override;
    void onReset() noexcept override;
    void processChunk (float* const* ch, int numCh, int n) noexcept override;

    std::unique_ptr<Model> load (const std::string& nameOrPath, std::string& error) const;
    void takeOutTheBin();
    void runModel (Model& m, const float* in, float* out, int n) noexcept;
    static bool loadCab (Model& m, const std::string& modelFolder, std::string& note);

    void updateTone() noexcept;
    void updateGuitarTone() noexcept;
    void updateHead (double modelRate) noexcept;
    void runVibrato (float* x, int n) noexcept;
    void runReverb (float* x, int n) noexcept;

    int pInput, pOutput, pBass = -1, pMiddle = -1, pTreble = -1, pPresence = -1;
    int pHBass = -1, pHMid = -1, pHTreble = -1, pHFreq = -1, pUltraHi = -1, pUltraLo = -1;
    int toneIndex[toneFigures] {};              // each figure of a tones line: its setting
    static constexpr int headBands = 6;         // the bass head's: Bass, Midrange, Treble, Ultra Hi, Ultra Lo's shelf and its dip
    float headCoef[headBands][5] {};
    float headKnob[6] { 5.0f, 5.0f, 5.0f, 2.0f, 0.0f, 0.0f };
    bool headOn = false;
    static constexpr int toneBands = 4;
    float toneCoef[toneBands][5] {};            // audio thread: the tone knobs' filters (b0 b1 b2 a1 a2)
    float toneKnob[toneBands] { 5.0f, 5.0f, 5.0f, 5.0f };
    double toneRate = 0.0;
    bool toneOn = false;
    std::string modelName, loadStatus = "no model chosen";
    std::string toneModel;                      // the loaded capture's own name, for its line in Amp tones.txt
    static std::string folderOf (const std::string& value);   // the folder a capture named so is read from

    std::unique_ptr<Model> current;             // audio thread's own (set before audio starts, or swapped in below)
    std::atomic<Model*> pending { nullptr };    // message thread -> audio thread
    std::atomic<Model*> retired { nullptr };    // audio thread -> message thread (deleted there)
    std::atomic<bool> twoRunning { false };
    Model* fadingOut = nullptr;                 // audio thread
    int fadeLeft = 0, fadeLength = 1;

    int factor = 1;                             // 2 at 88.2/96 kHz: the model runs at half the rate
    HalfBand down, up;
    float carry = 0.0f;                         // a sample waiting for its pair when the factor is 2
    bool haveCarry = false;
    float lastInGain = -1.0f, lastOutGain = -1.0f;   // where Input and Output stood at the end of the last piece (below 0: not yet)
    int hereCount = 0;                          // upsampled samples waiting to go out
    std::vector<float> inner, innerOut, oldOut, here;
    OnePole dcBlock;
    int latency = 0;

    // The amp's Vibrato (AmpVibrato.h). Audio thread, but for the two tables (made once, in the constructor).
    int pVibrato = -1, pSpeed = -1, pIntensity = -1;
    static constexpr int vibratoPoints = 64;
    std::array<float, vibratoPoints + 1> vibratoHz {}, vibratoGrid {};     // the oscillator's speed and the driver's grid swing, Speed 1 to 10
    ampvibrato::Works vibrato;
    bool vibratoAsleep = true;          // off and the cell dark again: nothing is worked on and no sample is touched
    double vibratoSleptSeconds = 1.0e6; // how long it has been so (the driver's cathode capacitor empties meanwhile)
    int vibratoEvery = 32, vibratoUntil = 0;    // the lamp and cell are worked once in this many samples...
    float vibratoLevel = 1.0f, vibratoAim = 1.0f, vibratoInc = 0.0f;   // ...and the level glides between

    // The amp's Reverb (AmpReverb.h). Audio thread.
    int pReverb = -1;
    ampreverb::Reverb reverb;
    bool reverbAsleep = true;           // at 1 and run down: nothing is worked on and no sample is touched

    // The model's rest (above). Audio thread, but for the flag the checks read.
    std::atomic<bool> modelAsleep { false };
    bool mayRest = true;
    int quietFor = 0, restAfter = 1;    // samples at the model's rate fed silence with the model all but silent; how many put it to rest
};

} // namespace gigrig::fx
