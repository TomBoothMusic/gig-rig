#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "DeviceReport.h"
#include "MidiMonitor.h"
#include "Style.h"

namespace gigrig
{

/** The "Device check" tab (stage 0): what was found, the full device list, and live MIDI. */
class DeviceCheckPanel final : public juce::Component,
                               private juce::Timer
{
public:
    DeviceCheckPanel();
    ~DeviceCheckPanel() override;

    void resized() override;

    /** Rescans audio and MIDI devices a moment from now. */
    void requestScan();

    /** The device report as text, ready to paste into a message. */
    juce::String reportText() const     { return text; }

    /** Called just before a scan: anything holding an audio device open must let go of it,
        because ASIO drivers only allow one user at a time. */
    std::function<void()> onBeforeScan;

    /** Called when a scan has finished. */
    std::function<void (const DeviceReport&)> onScanned;

    /** Called after each scan with the names of the MIDI inputs now being listened to. */
    std::function<void (const juce::StringArray&)> onMidiOpened;

    /** Opens every MIDI input afresh, with no scan of the audio devices: for a MIDI device plugged in after
        the app opened (the page turner). */
    void listenAgain();

    /** The MIDI listener, so the pedal can be given what arrives. */
    MidiMonitor& midi() noexcept        { return midiMonitor; }

private:
    void timerCallback() override;
    void runScan();
    void appendMidiLines (const juce::StringArray& lines);

    juce::Label reportHeading, midiHeading;
    StatusRow mixerRow, looperRow;
    juce::TextButton scanButton { "Scan again" };
    juce::TextEditor reportView, midiView;

    MidiMonitor midiMonitor;
    juce::String text;
    int scanCountdown = 0;      // timer ticks until a requested scan runs
    int midiLineCount = 0;
    juce::StringArray inputsOpened, inputsLookedAt;     // the MIDI inputs at the last open, and at the last look
    int untilLook = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeviceCheckPanel)
};

} // namespace gigrig
