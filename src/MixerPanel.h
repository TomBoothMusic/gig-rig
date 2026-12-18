#pragma once

#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

#include "AudioEngine.h"
#include "EqCurveView.h"
#include "Style.h"

#include <map>

namespace gigrig
{

/** The "Mixer" tab (built 26 Nov 2026, see docs/mixer.md): the workstation view of the mixer
    inside the engine. Since 30 Nov 2026 it has two pages, as the final screen will (design doc,
    "Faders screen and channel pages"):

    - the faders page: three banks as tabs, Inputs, FX and Outputs, like the CQ12T. Each strip has
      a name, a fader, a meter, a mute and Open. A press on the name picks the strip, and the
      nudge buttons or the arrow keys move its fader (standing in for ENC 6);
    - a channel page: Open fills the tab with one strip. Down the left, its chain in signal order
      (Input, its blocks, Sends), and the chosen one's controls fill the middle; its own fader
      stays on the right. Back returns to the faders.

    Screen only: every control writes the mixer exactly as the one-page tab did.

    The four kinds of preset (act, venue, monitors, one output) load and save along the top,
    and the three "Venue knob" buttons stand in for the board's ENC 5 until the board exists. */
class MixerPanel final : public juce::Component,
                         private juce::Timer
{
public:
    explicit MixerPanel (AudioEngine&);

    /** "Save to this song" and "Save as default" on a mixer reverb or delay: writes it into the song's file (or the default sounds) and returns a line for the screen. */
    std::function<juce::String (int fx, bool asDefault)> onKeepEffect;
    /** "Back to default for this song": takes the song's own copy out of its file and returns a line for the screen. */
    std::function<juce::String (int fx)> onDropEffect;
    ~MixerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Brings every control in line with the mixer (after a preset load). */
    void refresh();

    /** The mixer's part of the report, with what this tab knows about the sockets added. */
    juce::String reportText() const;

    bool keyPressed (const juce::KeyPress&) override;

    // The two pages. Public so the self-test can press them as Tom would.
    enum class Page { faders, channel };
    Page pageShown() const                  { return page; }
    int bankShown() const                   { return bank; }
    int pickedStrip() const                 { return chosen; }
    void showBank (int bankIndex);          // 0 Inputs, 1 FX, 2 Outputs
    void pick (int strip);                  // the strip the nudges and arrow keys move
    void openPage (int strip);              // that strip's channel page
    void showFaders();                      // Back
    void nudge (double db);                 // the picked strip's fader, as ENC 6 will
    void showRail (int item);               // a button on the channel page's left strip
    juce::StringArray railNames() const;
    int railShown() const                   { return railPick; }

private:
    enum class Kind { channel, fx, output };
    static constexpr int numStrips = numMixChannels + numMixFx + numMixOutputs;

    struct Strip
    {
        Kind kind = Kind::channel;
        int index = 0;
        juce::TextButton select, mute, open { "Open" };
        juce::Slider fader;
        juce::Rectangle<int> area, meter;
        std::array<float, 2> shownDb { -100.0f, -100.0f };
        float turnDownDb = 0.0f;
    };

    /** One labelled control in the area under the strips. */
    struct Field
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Component> control;
        int width = 120, row = 0;
    };

    void timerCallback() override;
    /** False for an in-ear channel that is off or whose monitor is a wedge: it is not drawn. */
    bool stripShown (const Strip&) const;
    static int bankOf (const Strip& s)      { return s.kind == Kind::channel ? 0 : s.kind == Kind::fx ? 1 : 2; }
    void layoutFaders (juce::Rectangle<int>);
    void layoutPage (juce::Rectangle<int>);
    void layoutStrip (Strip&, juce::Rectangle<int>, bool withOpen);
    void clearGrid();
    void refreshStrips();
    void refreshPresetBoxes();
    void rebuildDetail();
    void finishDetail();        // the block buttons and their sliders, under what rebuildDetail made
    void rebuildGrid();
    void layoutDetail();
    juce::String socketNote (int socket) const;
    juce::String socketName (int socket) const;
    const std::vector<fx::ParamInfo>& paramsOf (const std::string& type);

    // The selected strip's processing as one list of blocks, whatever kind of strip it is.
    fx::ChainModel currentChain() const;
    void setCurrentChain (const fx::ChainModel&);

    // Builders for the area under the strips.
    juce::Slider* addSlider (int row, int width, const juce::String& label, double min, double max, double step, const juce::String& suffix,
                             double value, double def, std::function<void (float)> onChange);
    juce::Slider* addSend (int row, int width, const juce::String& label, float valueDb, std::function<void (float)> onChange);
    juce::ComboBox* addCombo (int row, int width, const juce::String& label, const std::vector<std::pair<int, juce::String>>& items, int selectedId, std::function<void (int)> onChange);
    void addToggle (int row, int width, const juce::String& label, const juce::String& text, bool state, std::function<void (bool)> onChange);
    void addText (int row, int width, const juce::String& label, const juce::String& text, std::function<void (juce::String)> onChange);
    void addButton (int row, int width, const juce::String& text, std::function<void()> onClick);

    AudioEngine& engine;
    Mixer& mixer;
    int chosen = 0, block = stripEq;
    Page page = Page::faders;
    int bank = 0;
    int pagesOpened = 0, nudgesMade = 0;
    juce::uint32 shownMask = 0;             // which strips are drawn, to notice an in-ear channel coming or going

    // The faders page: the bank tabs and the nudges.
    std::array<juce::TextButton, 3> bankButtons;
    std::array<juce::TextButton, 4> nudgeButtons;
    // The channel page: Back, the strips either side, and the chain down the left.
    juce::TextButton backButton { "< Faders" }, prevButton { "<" }, nextButton { ">" };

    /** One button of the chain down the left: a group of the fields (by their rows) or one block. */
    struct RailItem
    {
        juce::String name;
        int rows = 0;           // bit r set: the fields on row r are shown
        int blockIndex = -1;    // or this block's controls
    };
    std::vector<RailItem> rail;
    juce::OwnedArray<juce::TextButton> railButtons;
    int railPick = 0, wantBlock = -1;
    // The part Tom last chose down the left (Tom, 1 Dec 2026): stepping to another strip stays on it,
    // or on the nearest thing that strip has (railFor).
    juce::String lastRail;
    bool followRail = false;
    int railFor (const juce::String& name) const;

    juce::ToggleButton onButton { "Mixer on" };
    juce::TextButton recordButton { "Record" }, recordFolderButton { "Open recordings" }, resetButton { "Reset" }, copyButton { "Copy mixer results" }, folderButton { "Open presets folder" };
    juce::Label noteLabel, warningLabel;

    struct PresetRow
    {
        Mixer::Preset kind;
        juce::Label label;
        juce::ComboBox box;
        juce::TextButton load { "Load" }, save { "Save" };
    };
    std::array<PresetRow, 3> presets;

    juce::Label venueKnobLabel, venueScreen;
    juce::TextButton turnLeft { "Turn left" }, turnRight { "Turn right" }, push { "Push" }, hold { "Hold" }, lockButton { "Lock" };
    juce::String lastKnobLine;
    double lastKnobMs = -1.0e12;

    std::array<Strip, numStrips> strips;
    juce::Rectangle<int> stripsArea;

    juce::Label detailTitle, blockHint;
    std::vector<Field> fields;
    juce::ToggleButton blockOn { "On" };
    juce::OwnedArray<juce::Label> gridLabels;
    juce::OwnedArray<juce::Component> gridControls;
    int gridColumns = 3;
    juce::Rectangle<int> detailArea;

    // The EQ as a curve (29 Nov 2026): when the block shown is the mixer EQ, the grid of sliders
    // gives way to the curve, with the picked point's Freq, Gain and Q beside it.
    void buildEqCurve (const fx::SlotModel& slot, int blockIndex);
    void syncEqSide();
    /** The setting id of a bell's dynamics (which: 0 Thresh, 1 Range, 2 Att, 3 Rel, 4 Ratio), empty for a shelf or a cut. */
    static std::string eqDynId (int point, int which);
    std::unique_ptr<EqCurveView> eqView;
    juce::ComboBox* eqPointBox = nullptr;
    juce::Slider* eqFreq = nullptr;
    juce::Slider* eqGain = nullptr;
    juce::Slider* eqQ = nullptr;
    std::array<juce::Slider*, 5> eqDyn {};     // a bell's dynamics: Thresh, Range, Att, Rel, Ratio (18 Dec 2026)
    juce::TextButton* eqFlat = nullptr;
    int eqRta = 2;                  // 0 off, 1 pre (before the EQ), 2 post: remembered while the app is open
    int eqFlatArmed = 0;            // ticks left in which a second press of Flat does it
    int eqMoves = 0;                // settings changed on the curve since the app started, for the report
    juce::ComboBox* outputPresetBox = nullptr;

    std::map<std::string, std::unique_ptr<fx::Effect>> examples;     // one of each block, to ask what its settings are
    juce::String note;
    int ticks = 0, noteTicks = 0, copiedTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
};

} // namespace gigrig
