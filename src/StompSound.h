#pragma once

#include "KickPad.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

namespace gigrig
{

/*  The stomp box's sound, kept and recalled (Tom, 21 Dec 2026; docs/kick-pad.md, "The Stomp page").

    The kick made inside the rig (KickPad) has its knobs, a choice of built-in sounds or a recording of Tom's own, and the
    Stomp page's EQ and Punch. This keeps them: the settings file (kick-pad.txt, every key the Kick pad tab ever wrote,
    and the new ones), the Stomp presets (Documents/GigRig/Stomp presets, one text file each) and the song's choice
    ("stomp = preset name" in a song file, else in Default sounds; neither = the sound stays as it is).

    No screen, no sound: the message thread only. The Kick pad tab and the page's Stomp screen (orders stomp.*) both
    come through here, so the two always agree. The words in the files are on Tom's disk: never rename, only add. */
class StompSound
{
public:
    StompSound (KickPad&, juce::File settingsFile, juce::File recordingsFolder, juce::File presetsFolder);

    static juce::File defaultSettingsFile();        // the app's settings folder, kick-pad.txt
    static juce::File defaultRecordingsFolder();    // Documents/GigRig/Kick sounds
    static juce::File defaultPresetsFolder();       // Documents/GigRig/Stomp presets

    const juce::File& recordingsFolder() const noexcept  { return recordingsDir; }

    void loadSettings();
    void saveSettings() const;

    /** One of the page's knobs: its id, short label, unit, range and where it starts (two quick taps go back there). */
    struct Param { const char* id; const char* label; const char* unit; float min, max, def; };
    static const std::vector<Param>& params();
    float valueOf (const juce::String& id) const;

    /** A knob moved (an id from params()). Empty answer = done, else why not. Saves the settings. */
    juce::String set (const juce::String& id, float value);

    /** A built-in sound (KickPad::voiceName): its own Pitch, Length, Click and Width come with it; a recording stops. */
    juce::String pickVoice (int voice);

    /** A recording of Tom's own from the Kick sounds folder plays in place of the built-in kick ("" = the built-in one).
        Empty answer = done, else why not (and the built-in kick plays). */
    juce::String chooseRecording (const juce::String& fileName);
    juce::StringArray recordings() const;

    juce::StringArray presets() const;
    juce::String savePreset (const juce::String& name);
    juce::String loadPreset (const juce::String& name);
    juce::String presetInUse() const                { return preset; }
    bool edited() const noexcept                    { return changedSince; }    // a knob moved since the preset was loaded or saved

    /** A song was loaded: its "stomp =" line, else the Default sounds' (empty = neither has one, and nothing changes).
        Empty answer = fine, else a problem for the song's notes. Never writes the song. */
    juce::String forSong (const juce::String& presetName);

    std::function<void()> onChange;     // something changed here (the Kick pad tab follows)

private:
    juce::String readPresetText (const juce::String& text, bool takeRecording);
    juce::String presetText() const;
    void changed (bool knobMoved);

    KickPad& kick;
    juce::File settings, recordingsDir, presetsDir;
    juce::String preset;
    juce::Time loadedModified;      // when the recording playing now was last changed on the disk, as it was read
    bool changedSince = false;
};

} // namespace gigrig
