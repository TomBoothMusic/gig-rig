#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AudioEngine.h"
#include "AudioPanel.h"
#include "BoardCheck.h"
#include "BoardKnobs.h"
#include "Brightness.h"
#include "SpareDrive.h"
#include "BreakMusicPanel.h"
#include "DeviceCheckPanel.h"
#include "EffectsPanel.h"
#include "ExpressionPedal.h"
#include "KickPadPanel.h"
#include "LockOverlay.h"
#include "LooperPanel.h"
#include "MixerPanel.h"
#include "PedalPanel.h"
#include "RecordingPanel.h"
#include "RecordingsPanel.h"
#include "RemotePanel.h"
#include "SongBook.h"
#include "SongsPanel.h"
#include "StrobeTuner.h"
#include "SwitchScreensPanel.h"
#include "ChordBook.h"
#include "PageTurner.h"
#include "Recovery.h"
#include "HealthLog.h"
#include "TunerStrip.h"

namespace gigrig
{

/** The window's contents: a title, the Copy report button and one tab per stage. */
class MainComponent final : public juce::Component,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void moveSongsPanel (bool toOwnWindow);

    AudioEngine engine;     // declared first: the panels below use it, so it must outlive them
    PedalInput pedal;       // the RC-600's switches; feeds the looper inside the engine
    BoardInput board;       // the board's own switches and knobs (the plywood test board's controller); its switches go through the pedal
    BoardKnobs boardKnobs { engine };       // what the board's knobs do
    ExpressionInput expression;     // a real expression pedal arriving as MIDI; feeds the blend, the wah and the whammy

    SongBook songBook { engine, SongBook::defaultSongFolder(), EffectsPanel::presetFolder() };     // the song list: looper layouts and sounds

    HealthWatch healthWatch { engine };                     // the health warning and its history (docs/health-warning.md)
    Recovery recovery { engine, songBook };                 // crash recovery (docs/crash-recovery.md): the last song at every start, the loops after a crash

    /** The stomp's sound: its knobs, built-in sounds, recordings, presets and a song's choice (docs/kick-pad.md, "The Stomp page").
        Before the Kick pad tab, which reads the settings through it. */
    StompSound stompSound { engine.kick(), StompSound::defaultSettingsFile(), StompSound::defaultRecordingsFolder(), StompSound::defaultPresetsFolder() };

    juce::Label title, subtitle;
    juce::TextButton copyButton { "Copy report" };
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    AudioPanel audioPanel { engine };
    DeviceCheckPanel devicePanel;
    PedalPanel pedalPanel { pedal, expression };
    KickPadPanel kickPanel { engine, stompSound };
    LooperPanel looperPanel { engine, pedal, songBook };
    SongsPanel songsPanel { engine, songBook };
    EffectsPanel effectsPanel { engine };
    MixerPanel mixerPanel { engine };
    AmpCapturePanel ampPanel { engine };
    /** The songbook inside the rig runs the song list (PAGE switch, SONG knob, FX D and E's screens) once it holds songs,
        unless the page turner for Songbook Pro on a tablet is switched on. */
    bool bookInCharge() const       { return ! pageTurner.settings().on && chordBook.numCharts() > 0; }
    ChordBook chordBook { ChordBook::defaultFolder(), ChordBook::defaultSettingsFile() };   // the songbook inside the rig: words and chords (docs/songbook.md)
    PageTurner pageTurner;                                  // Songbook Pro's pages and songs from the PAGE switch (docs/page-turner.md); off until switched on
    RemoteApi remoteApi { engine, pedal, songBook };        // the remote screen (docs/remote.md): what a phone or tablet can see and do
    RemoteServer remoteServer { remoteApi };                // off until the Remote screen tab switches it on
    RemotePanel remotePanel { remoteServer };
    BreakMusicPanel breakPanel { engine };
    RecordingPanel recordingPanel { engine };       // after the mixer panel, which reads the mixer's memory
    RecordingsPanel recordingsPanel { engine };     // the recordings on the drive: soundcheck, keep, copy to USB, clear
    TunerStrip tunerStrip { engine };                       // the tuner, in the header beside Copy report
    StrobeTuner strobeTuner { engine };                     // the tuner filling the whole window while it is on
    SwitchScreens switchScreens;                            // the footswitch screens: a tile per switch, sent to the board's controller when switched on
    SwitchScreensPanel switchScreensPanel { switchScreens };
    SpareDrive spareDrive;                                  // the spare drive: reads what linux/spare-drive.sh leaves (docs/spare-drive.md)
    Brightness brightness;                                  // how bright the board's screens are: Day, Night, Saver (docs/brightness.md)
    BoardCheck boardCheck;                                  // the guided check of the plywood test board (docs/bench-test.md, "The board check"); does nothing until its page is open
    LockOverlay lockOverlay { engine.rigLock() };          // the carry lock's screen and clock; the last child, so it covers everything
    juce::TooltipWindow tooltips { this };
    std::unique_ptr<juce::DocumentWindow> songsWindow;      // the Songs tab while it is lifted out; declared after the panel so it goes first

    DeviceChoice reopenChoice;      // what was running before a rescan, to start it again after
    int reopenBufferSize = 0;
    bool firstScan = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace gigrig
