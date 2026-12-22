#include "StompSound.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace gigrig
{

namespace
{
    constexpr double longestRecordingSeconds = 4.0;     // a kick, not a song: anything longer is cut (and faded) here

    juce::StringPairArray readPairs (const juce::String& text)
    {
        juce::StringPairArray values;
        for (const auto& line : juce::StringArray::fromLines (text))
            if (line.containsChar ('=') && ! line.trimStart().startsWithChar ('#'))
                values.set (line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase(), line.fromFirstOccurrenceOf ("=", false, false).trim());
        return values;
    }

    int voiceFromWord (const juce::String& w)
    {
        for (int v = 0; v < KickPad::numVoices; ++v)
            if (w.equalsIgnoreCase (KickPad::voiceName (v)))
                return v;
        return w.containsOnly ("0123456789") && w.isNotEmpty() ? juce::jlimit (0, KickPad::numVoices - 1, w.getIntValue()) : -1;
    }
}

StompSound::StompSound (KickPad& k, juce::File s, juce::File r, juce::File p)
    : kick (k), settings (std::move (s)), recordingsDir (std::move (r)), presetsDir (std::move (p))
{
}

juce::File StompSound::defaultSettingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("kick-pad.txt");
}

juce::File StompSound::defaultRecordingsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Kick sounds");
}

juce::File StompSound::defaultPresetsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GigRig").getChildFile ("Stomp presets");
}

//==============================================================================
const std::vector<StompSound::Param>& StompSound::params()
{
    using S = stomp::Shaper;
    static const std::vector<Param> list
    {
        { "level",  "Level",  "",   0.0f,   1.0f,   0.8f },
        { "touch",  "Touch",  "",   0.5f,   3.0f,   1.1f },
        { "click",  "Click",  "",   0.0f,   2.0f,   0.86f },
        { "pitch",  "Pitch",  "Hz", 40.0f,  90.0f,  49.0f },
        { "length", "Length", "s",  0.03f,  0.2f,   0.155f },
        { "width",  "Width",  "",   0.0f,   0.5f,   0.2f },
        { "low",    "Low",    "dB", -S::maxDb, S::maxDb, 0.0f },
        { "mid",    "Mid",    "dB", -S::maxDb, S::maxDb, 0.0f },
        { "midhz",  "Freq",   "Hz", S::minMidHz, S::maxMidHz, 350.0f },
        { "high",   "High",   "dB", -S::maxDb, S::maxDb, 0.0f },
        { "punch",  "Punch",  "",   0.0f,   1.0f,   0.0f },
    };
    return list;
}

float StompSound::valueOf (const juce::String& id) const
{
    const auto sh = kick.getShape();
    if (id == "level")  return kick.getLevel();
    if (id == "touch")  return kick.getTouch();
    if (id == "click")  return kick.getClick();
    if (id == "pitch")  return kick.getPitch();
    if (id == "length") return kick.getLength();
    if (id == "width")  return kick.getWidth();
    if (id == "low")    return sh.lowDb;
    if (id == "mid")    return sh.midDb;
    if (id == "midhz")  return sh.midHz;
    if (id == "high")   return sh.highDb;
    if (id == "punch")  return sh.punch;
    return 0.0f;
}

juce::String StompSound::set (const juce::String& id, float value)
{
    const auto it = std::find_if (params().begin(), params().end(), [&] (const Param& p) { return id == p.id; });

    if (it == params().end())
        return "The stomp has no knob called \"" + id + "\".";

    if (! std::isfinite (value))
        return "That is not a number.";

    value = juce::jlimit (it->min, it->max, value);
    auto sh = kick.getShape();

    if (id == "level")       kick.setLevel (value);
    else if (id == "touch")  kick.setTouch (value);
    else if (id == "click")  kick.setClick (value);
    else if (id == "pitch")  kick.setPitch (value);
    else if (id == "length") kick.setLength (value);
    else if (id == "width")  kick.setWidth (value);
    else
    {
        if (id == "low")         sh.lowDb = value;
        else if (id == "mid")    sh.midDb = value;
        else if (id == "midhz")  sh.midHz = value;
        else if (id == "high")   sh.highDb = value;
        else                     sh.punch = value;
        kick.setShape (sh);
    }

    changed (true);
    return {};
}

juce::String StompSound::pickVoice (int voice)
{
    if (voice < 0 || voice >= KickPad::numVoices)
        return "There is no such stomp sound.";

    float p, l, c, w;
    KickPad::voiceStart (voice, p, l, c, w);
    kick.setVoice (voice);
    kick.setPitch (p);
    kick.setLength (l);
    kick.setClick (c);
    kick.setWidth (w);
    kick.setSample ({}, 48000.0, {});
    changed (true);
    return {};
}

juce::String StompSound::chooseRecording (const juce::String& fileName)
{
    if (fileName.isEmpty())
    {
        kick.setSample ({}, 48000.0, {});
        changed (true);
        return {};
    }

    // A name only, never a path: the page sends names from recordings().
    if (fileName.containsAnyOf ("/\\") || fileName.contains ("..") || ! recordingsDir.getChildFile (fileName).existsAsFile())
    {
        kick.setSample ({}, 48000.0, {});
        changed (true);
        return "\"" + fileName + "\" is not in the Kick sounds folder, so the built-in kick is playing.";
    }

    // The recording already playing, unchanged on the disk: nothing to do. Every song load with a stomp line (or a Default
    // sounds one) comes through here, and taking the same recording again would stop a kick that is still sounding,
    // often the one Tom stomped on the first beat of the next song (22 Dec 2026).
    const auto modified = recordingsDir.getChildFile (fileName).getLastModificationTime();

    if (kick.sampleName() == fileName && modified == loadedModified)
    {
        changed (true);
        return {};
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (recordingsDir.getChildFile (fileName)));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        kick.setSample ({}, 48000.0, {});
        changed (true);
        return "\"" + fileName + "\" could not be read as a sound file, so the built-in kick is playing.";
    }

    const auto length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (longestRecordingSeconds * reader->sampleRate));
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, length);
    reader->read (&buffer, 0, length, 0, true, true);

    // Both sides of a stereo file are added into one: a kick has no left and right here.
    std::vector<float> mono ((size_t) length, 0.0f);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < length; ++i)
            mono[(size_t) i] += buffer.getSample (ch, i) / (float) buffer.getNumChannels();

    // The last 5 ms fade out, so a recording that was cut short does not end on a tick.
    const auto fade = juce::jmin (length, (int) (0.005 * reader->sampleRate));

    for (int i = 0; i < fade; ++i)
        mono[(size_t) (length - 1 - i)] *= (float) i / (float) fade;

    kick.setSample (std::move (mono), reader->sampleRate, fileName);
    loadedModified = modified;
    changed (true);
    return {};
}

juce::StringArray StompSound::recordings() const
{
    juce::StringArray found;
    for (const auto& f : recordingsDir.findChildFiles (juce::File::findFiles, false, "*.wav;*.WAV;*.aif;*.aiff;*.flac"))
        found.addIfNotAlreadyThere (f.getFileName());
    found.sortNatural();
    return found;
}

//==============================================================================
// Presets: one text file each, "key = value" lines. The words are on Tom's disk: never rename, only add.

juce::String StompSound::presetText() const
{
    juce::String t;
    t << "# A stomp sound for the Gig Rig (docs/kick-pad.md, \"The Stomp page\").\n";
    t << "sound = " << KickPad::voiceName (kick.getVoice()) << "\n";
    if (kick.sampleName().isNotEmpty())
        t << "recording = " << kick.sampleName() << "\n";
    for (const auto& p : params())
        t << p.id << " = " << juce::String (valueOf (p.id), 3) << "\n";
    return t;
}

juce::String StompSound::readPresetText (const juce::String& text, bool takeRecording)
{
    const auto v = readPairs (text);
    juce::String problem;

    if (const int voice = voiceFromWord (v["sound"]); voice >= 0)
        kick.setVoice (voice);

    // Knobs the file names; any it leaves out go back to where they start, so a preset always sounds the same.
    auto sh = kick.getShape();
    for (const auto& p : params())
    {
        const auto value = juce::jlimit (p.min, p.max, v.containsKey (p.id) ? v[p.id].getFloatValue() : p.def);
        const juce::String id (p.id);
        if (id == "level")       kick.setLevel (value);
        else if (id == "touch")  kick.setTouch (value);
        else if (id == "click")  kick.setClick (value);
        else if (id == "pitch")  kick.setPitch (value);
        else if (id == "length") kick.setLength (value);
        else if (id == "width")  kick.setWidth (value);
        else if (id == "low")    sh.lowDb = value;
        else if (id == "mid")    sh.midDb = value;
        else if (id == "midhz")  sh.midHz = value;
        else if (id == "high")   sh.highDb = value;
        else if (id == "punch")  sh.punch = value;
    }
    kick.setShape (sh);

    if (takeRecording)
    {
        if (v["recording"].isNotEmpty())
            problem = chooseRecording (v["recording"]);
        else if (kick.sampleName().isNotEmpty())
            kick.setSample ({}, 48000.0, {});
    }

    return problem;
}

juce::StringArray StompSound::presets() const
{
    juce::StringArray names;
    for (const auto& f : presetsDir.findChildFiles (juce::File::findFiles, false, "*.txt"))
        names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

juce::String StompSound::savePreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim()).substring (0, 60).trim();

    if (clean.isEmpty())
        return "Give the stomp preset a name.";

    presetsDir.createDirectory();

    if (! presetsDir.getChildFile (clean + ".txt").replaceWithText (presetText()))
        return "Could not write the preset in " + presetsDir.getFullPathName();

    preset = clean;
    changedSince = false;
    kick.setStompLabel (preset);
    saveSettings();
    if (onChange != nullptr) onChange();
    return {};
}

juce::String StompSound::loadPreset (const juce::String& name)
{
    const auto file = presetsDir.getChildFile (juce::File::createLegalFileName (name.trim()) + ".txt");

    if (name.trim().isEmpty() || ! file.existsAsFile())
        return "There is no stomp preset called \"" + name + "\".";

    const auto problem = readPresetText (file.loadFileAsString(), true);
    preset = file.getFileNameWithoutExtension();
    changedSince = false;
    kick.setStompLabel (preset);
    saveSettings();
    if (onChange != nullptr) onChange();
    return problem;
}

juce::String StompSound::forSong (const juce::String& presetName)
{
    if (presetName.trim().isEmpty())
        return {};

    if (const auto why = loadPreset (presetName); why.isNotEmpty())
        return "Stomp: " + why;

    return {};
}

void StompSound::changed (bool knobMoved)
{
    if (knobMoved)
        changedSince = true;
    saveSettings();
    if (onChange != nullptr) onChange();
}

//==============================================================================
// kick-pad.txt: every key the Kick pad tab wrote (on Tom's disk: never rename), then the Stomp page's.

void StompSound::loadSettings()
{
    const auto values = readPairs (settings.loadFileAsString());
    const auto has = [&] (const char* k) { return values.containsKey (juce::String (k).toLowerCase()); };
    const auto get = [&] (const char* k) { return values[juce::String (k).toLowerCase()]; };

    if (has ("on"))      kick.setOn (get ("on").getIntValue() != 0);
    if (has ("level"))   kick.setLevel (get ("level").getFloatValue());
    if (has ("touch"))   kick.setTouch (get ("touch").getFloatValue());
    if (has ("click"))   kick.setClick (get ("click").getFloatValue());
    if (has ("pitch"))   kick.setPitch (get ("pitch").getFloatValue());
    if (has ("length"))  kick.setLength (get ("length").getFloatValue());
    if (has ("width"))   kick.setWidth (get ("width").getFloatValue());
    if (has ("returns")) kick.setReturnPair (get ("returns").getIntValue());
    if (has ("socket"))  kick.setSocket (get ("socket").getIntValue());
    if (has ("piezoSocket")) kick.setPiezoSocket (get ("piezoSocket").getIntValue());
    if (has ("piezoFrom"))   kick.setPiezoThresholdDb (get ("piezoFrom").getFloatValue());
    if (has ("piezoFull"))   kick.setPiezoFullDb (get ("piezoFull").getFloatValue());
    if (has ("boardPad"))    kick.setBoardPadOn (get ("boardPad").getIntValue() != 0);
    if (has ("boardFrom"))   kick.setBoardThreshold (get ("boardFrom").getIntValue());
    if (has ("boardFull"))   kick.setBoardFull (get ("boardFull").getIntValue());

    if (get ("pad").isNotEmpty())
        kick.setPad (get ("pad"), has ("note") ? get ("note").getIntValue() : -1);

    // The Stomp page (21 Dec 2026): a file from before it has none of these, and the kick is Classic and unshaped, as it was.
    kick.setVoice (has ("voice") ? juce::jmax (0, voiceFromWord (get ("voice"))) : 0);
    kick.setShape ({ get ("eqLow").getFloatValue(), get ("eqMid").getFloatValue(), has ("eqMidHz") ? get ("eqMidHz").getFloatValue() : 350.0f,
                     get ("eqHigh").getFloatValue(), get ("punch").getFloatValue() });
    preset = get ("stompPreset");
    changedSince = get ("stompEdited").getIntValue() != 0;
    kick.setStompLabel (preset);

    if (get ("sound").isNotEmpty() && recordingsDir.getChildFile (get ("sound")).existsAsFile())
    {
        const auto keepEdited = changedSince;
        chooseRecording (get ("sound"));
        changedSince = keepEdited;
    }
}

void StompSound::saveSettings() const
{
    juce::StringArray lines;
    lines.add ("on=" + juce::String (kick.isOn() ? 1 : 0));
    lines.add ("level=" + juce::String (kick.getLevel(), 3));
    lines.add ("touch=" + juce::String (kick.getTouch(), 3));
    lines.add ("click=" + juce::String (kick.getClick(), 3));
    lines.add ("pitch=" + juce::String (kick.getPitch(), 1));
    lines.add ("length=" + juce::String (kick.getLength(), 3));
    lines.add ("width=" + juce::String (kick.getWidth(), 3));
    lines.add ("returns=" + juce::String (kick.getReturnPair()));
    lines.add ("socket=" + juce::String (kick.getSocket()));
    lines.add ("piezoSocket=" + juce::String (kick.getPiezoSocket()));
    lines.add ("piezoFrom=" + juce::String (kick.getPiezoThresholdDb(), 0));
    lines.add ("piezoFull=" + juce::String (kick.getPiezoFullDb(), 0));
    lines.add ("boardPad=" + juce::String (kick.isBoardPadOn() ? 1 : 0));
    lines.add ("boardFrom=" + juce::String (kick.getBoardThreshold()));
    lines.add ("boardFull=" + juce::String (kick.getBoardFull()));
    lines.add ("sound=" + kick.sampleName());

    // A pad found by its name is found again next time; only a learned one is written down.
    if (const auto note = kick.padNote(); note >= 0)
    {
        lines.add ("pad=" + kick.padDevice());
        lines.add ("note=" + juce::String (note));
    }

    const auto sh = kick.getShape();
    lines.add ("voice=" + juce::String (KickPad::voiceName (kick.getVoice())));
    lines.add ("eqLow=" + juce::String (sh.lowDb, 1));
    lines.add ("eqMid=" + juce::String (sh.midDb, 1));
    lines.add ("eqMidHz=" + juce::String (sh.midHz, 0));
    lines.add ("eqHigh=" + juce::String (sh.highDb, 1));
    lines.add ("punch=" + juce::String (sh.punch, 2));
    lines.add ("stompPreset=" + preset);
    lines.add ("stompEdited=" + juce::String (changedSince ? 1 : 0));

    settings.getParentDirectory().createDirectory();
    settings.replaceWithText (lines.joinIntoString ("\n") + "\n");
}

} // namespace gigrig
