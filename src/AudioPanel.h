#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AudioEngine.h"
#include "ReconnectWatch.h"
#include "Style.h"

namespace gigrig
{

/** The "Latency and audio test" tab (stage 1): choose the device and buffer
    size, measure the round trip, play through, and check each return. */
class AudioPanel final : public juce::Component,
                         private juce::Timer
{
public:
    explicit AudioPanel (AudioEngine&);
    ~AudioPanel() override;

    void resized() override;

    /** Refills the device list. If nothing is running and openCQ is true,
        starts the CQ when it is there. */
    void refreshDevices (bool openCQ);

    /** Starts a device and brings every control in line with it (sampleRate 0 = keep the last one asked for).
        Remembers the device, rate and buffer, so the next start (on Linux, after a reboot) opens the same way. */
    void openDevice (const DeviceChoice& choice, int bufferSize, double sampleRate = 0.0);

    /** Before the device is closed on purpose (the device check's scan), so the reconnect
        watch does not take it for the mixer going away. Opening a device starts it again. */
    void pauseReconnect()                       { if (! reconnect.isLost()) reconnect.arm (false); }
    /** The device the watch is trying to get back, if any. */
    DeviceChoice lostDevice() const             { return reconnect.isLost() ? lostChoice : DeviceChoice(); }

private:
    void timerCallback() override;
    int startLooksLeft = 0;         // timer ticks left of looking for the interface after a start (the rig only)
    bool keepLooking = false;       // nothing was there at the start: keep looking until an interface is open
    void syncToEngine();
    void updateVerdict();
    void updateDropoutLine();
    void updateGlitchLine();
    void setControlsEnabled();
    /** Names the test boxes for the interface in use: the CQ's channels, or the board's sockets (Out 1, IEM 1 L) on any other (17 Dec 2026). */
    void relabelForDevice();
    int labelledFor = -1;           // 1 = named for the CQ, 0 = for any other interface

    AudioEngine& engine;
    juce::Array<DeviceChoice> choices;

    juce::Label deviceLabel, rateLabel, bufferLabel, pingLabel, playLabel, toneLabel, dropoutLabel, glitchLabel, inputsLabel, returnsLabel;
    juce::ComboBox deviceBox, rateBox, bufferBox, pingBox, playBox;
    juce::TextButton panelButton { "Driver settings" }, measureButton { "Measure latency" },
                     sweepButton { "Measure every size, 8 to 256" }, resetButton { "Reset count" }, glitchButton { "Glitch check" };
    juce::OwnedArray<juce::TextButton> toneButtons;
    juce::TextButton rateButton;                                    // the emergency rate switch: 96 kHz / 64 <-> 48 kHz / 32 (12 Dec 2026)
    juce::ToggleButton layoutButton { "Scarlett inputs" };          // the input layout (src/InputPatch.h, 12 Dec 2026)
    juce::ToggleButton awakeButton { "Keep the processor awake" }, oneCoreButton { "Sound work on one core" };   // Linux: two things to try against slow blocks (9 Dec 2026)
    juce::Label speedLabel;
    StatusRow verdict;
    MeterStrip inputMeters { numMeteredInputs, 1 }, returnMeters { numReturns, 1 };
    juce::TextEditor resultsView;

    juce::String shownResults;
    bool wasMeasuring = false;
    ReconnectWatch reconnect;
    DeviceChoice lostChoice;
    int lostBuffer = 0;
    double lostRate = 0.0;
    juce::String reconnectNote;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioPanel)
};

} // namespace gigrig
