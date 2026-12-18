#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AudioEngine.h"
#include "Style.h"

namespace gigrig
{

/** The "Effects" tab (stage 6, first batch 23 Nov 2026): up to four chains, each an input
    socket through a row of effects out to a return. Every setting is a live slider, a
    chain can be saved as a named preset, and A/B, the level match and Capture make
    comparing against the dry sound or a real pedal fair. */
class EffectsPanel final : public juce::Component,
                           private juce::Timer
{
public:
    explicit EffectsPanel (AudioEngine&);
    ~EffectsPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Brings every control in line with the rack (after loading, or a pedal press). */
    void refresh();

    static juce::File presetFolder();
    static juce::Array<juce::File> presetsIn (const juce::File& folder);   // what the preset list shows, in its order

    /** One row of "which switch does what", shared with the Songs tab: fills the two boxes
        from the rack's switch i, and writes them back. */
    static void fillPedalRow (EffectsRack&, int i, juce::ComboBox& switchBox, juce::ComboBox& actionBox);
    static void pushPedalRow (EffectsRack&, int i, const juce::ComboBox& switchBox, const juce::ComboBox& actionBox);
    static juce::File captureFolder();

private:
    void timerCallback() override;
    void chooseChain (int c);
    void chooseSlot (int s);
    void rebuildSlotTiles();
    void rebuildEditor();
    void pushRouting();
    void fillInputBox (juce::ComboBox&, bool allowNone);
    void refreshPresets();
    void savePreset();
    void loadPreset (const juce::File&);
    void addPreset (const juce::File&);
    void levelMatch();
    void fillPedalBoxes();
    void pushPedal (int i);

    AudioEngine& engine;
    EffectsRack& rack;
    int chainIndex = 0, slotIndex = 0;
    int outNamesFor = -1;           // the Output list was last named for: 1 the CQ, 0 any other interface (18 Dec 2026)

    juce::ToggleButton rackOn { "Effects on" }, chainOn { "This chain on" };
    juce::OwnedArray<juce::TextButton> chainButtons;
    juce::TextEditor nameEditor;
    juce::Label inLabel, outLabel, looperLabel, listenLabel, levelLabel, slotsLabel, presetLabel, pedalLabel, statusLabel, descriptionLabel;
    juce::ComboBox inBox, outBox, looperBox, refBox;
    juce::TextButton listenEffects { "Effects" }, listenDry { "Dry" }, listenRef { "Reference" };
    juce::TextButton matchButton { "Level match" }, captureButton { "Capture" }, copyButton { "Copy effects results" }, tapButton { "Tap tempo" };
    juce::Label tempoLabel;
    juce::Slider levelSlider;

    // The row of slots.
    juce::OwnedArray<juce::TextButton> slotButtons;
    juce::OwnedArray<juce::ToggleButton> slotToggles;
    juce::ComboBox addBox;
    juce::TextButton addButton { "Add" };

    // The selected slot.
    juce::ComboBox typeBox;
    juce::TextButton leftButton { "Move left" }, rightButton { "Move right" }, removeButton { "Remove" };
    juce::OwnedArray<juce::Label> paramLabels;
    juce::OwnedArray<juce::Slider> paramSliders;
    juce::OwnedArray<juce::ComboBox> paramChoices;
    juce::OwnedArray<juce::ToggleButton> paramToggles;
    juce::OwnedArray<juce::TextButton> paramResets;

    // For an effect that loads a file (the amp's model, a response file): which one, and its folder.
    bool showModel = false;
    std::string fileKey;        // "model" or "file": the effect's text setting the box sets
    juce::Label modelLabel;
    juce::ComboBox modelBox;
    juce::TextButton modelFolderButton { "Open folder" };
    juce::StringArray modelNames;

    // The test take.
    juce::Label takeHeading, takeLabel;
    juce::TextButton takeRecordButton { "Record a take" }, takePlayButton { "Play the take" };
    juce::ComboBox takeBox;
    juce::Array<juce::File> takeFiles;
    void refreshTakes();

    // Presets.
    juce::ComboBox presetBox;
    juce::TextEditor presetName;
    juce::TextButton loadButton { "Load" }, addPresetButton { "Add to chain" }, saveButton { "Save as" }, updateButton { "Update its presets" }, folderButton { "Open folder" };
    juce::Array<juce::File> presetFiles;
    int presetLookTicks = 0;

    // Pedal switches.
    static constexpr int shownPedalRows = 2;     // the first two of the rack's rows; the Songs tab shows them all
    std::array<juce::ComboBox, shownPedalRows> pedalSwitchBoxes, pedalActionBoxes;

    juce::Rectangle<int> meterArea;
    float inDb = -100.0f, outDb = -100.0f, refDb = -100.0f;
    juce::String levelNote, captureNote;
    int ticks = 0, copiedTicks = 0;
    double loadShown = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsPanel)
};

/** The "Amp capture" tab: plays a test sound out through an amp pedal (Tom's UA Dream '65)
    and records what comes back, one take per amp setting, so Claude can train a Neural Amp
    Modeler (NAM) copy of each setting.
    Since 13 Dec 2026 (Tom: a nice-to-have, rarely used) it can also capture a real amp with a
    microphone on its speaker ("Mic on a cab"): its own steps, a room-noise check, and Match level,
    which sets the test sound's level so it reaches the amp as loud as the guitar would (a line
    output is far hotter than a guitar). Outputs and inputs are named for the interface in use
    (the Scarlett's Out 1 to Out 4 and In 1 to In 8). Laptop window only: a set-up job done at home. */
class AmpCapturePanel final : public juce::Component,
                              private juce::Timer
{
public:
    explicit AmpCapturePanel (AudioEngine&);
    ~AmpCapturePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static juce::File captureFolder();
    juce::String reportText() const;

private:
    void timerCallback() override;
    void start();
    bool micMode() const    { return modeBox.getSelectedId() == 2; }
    /** Fills the output and input lists for the interface in use (the CQ's returns, or Out 1 to Out 4), with its defaults. */
    void refreshForDevice();
    /** The steps for the mode and interface. */
    void showSteps();
    void setInputDefaults();

    AudioEngine& engine;
    juce::Label stepsLabel, modeLabel, nameLabel, outLabel, inLabel, levelLabel, guitarLabel, statusLabel;
    juce::TextEditor nameEditor;
    juce::ComboBox modeBox, outBox, inBox, guitarBox;
    juce::Slider levelSlider;
    juce::TextButton fromPlayingButton { "Set from my playing (play for 10 s)" }, startButton { "Start capture" },
                     fileButton { "Use a test sound file..." }, folderButton { "Open captures folder" },
                     responseButton { "Make a response file from a capture..." },
                     matchButton { "Match level" }, noiseButton { "Check room noise (3 s)" };
    int shownKind = -1;             // which interface the lists were filled for (0 = CQ, 1 = other straight, 2 = other Scarlett layout)
    float guitarDb = 1.0f;          // the guitar's loudest peak from 'Set from my playing'; above 0 = not measured
    float roomNoiseDb = 1.0f;       // the room-noise check's loudest moment; above 0 = not checked
    juce::String levelFrom;         // "playing", "matched", or empty = by hand
    juce::String matchNote, noiseNote;
    bool matching = false;
    int noiseTicks = 0;
    float noisePeak = 0.0f;
    juce::ToggleButton toneOnlyBox { "This is a tone-only pedal (BodyRez, an EQ): make a response file when the capture finishes" };
    /** Makes a response file from a capture on a background thread, then shows what happened. */
    void makeResponse (const juce::File& capture);
    bool makingResponse = false;
    juce::String responseNote;
    juce::File soundFile;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> meterArea;
    float returnDb = -100.0f, guitarPeak = 0.0f;
    int listeningTicks = 0;
    double progress = 0.0;
    juce::String note;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpCapturePanel)
};

} // namespace gigrig
