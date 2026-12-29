#include "DriveUpload.h"

namespace gigrig::drive
{

juce::String busyWord (const Doing& d)
{
    if (d.recording)    return "recording";
    if (d.soundcheck)   return "soundcheck";
    if (d.master)       return "master";
    if (d.tune)         return "tune";
    if (d.clientCopy)   return "client copy";
    if (d.gig)          return "gig mode";
    return "none";
}

juce::String busyText (const juce::String& word, juce::int64 secondsNow)
{
    return "# The Gig Rig app writes this for linux/drive-upload.sh: nothing is uploaded unless busy is none.\n"
           "busy: " + word + "\nat: " + juce::String (secondsNow) + "\n";
}

juce::File BusyFile::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("rig-busy.txt");
}

bool BusyFile::update (const juce::String& word, juce::int64 secondsNow)
{
    if (file == juce::File() || (word == last && secondsNow - lastAt < 60))
        return false;

    file.getParentDirectory().createDirectory();

    // Written whole and then moved into place, so the script never reads half a file.
    const auto temp = file.getSiblingFile (file.getFileName() + ".new");

    if (! temp.replaceWithText (busyText (word, secondsNow), false, false, "\n") || ! temp.moveFileTo (file))
        return false;

    last = word;
    lastAt = secondsNow;
    return true;
}

juce::String reportText (const juce::File& stateFile)
{
    if (! stateFile.existsAsFile())
        return "DRIVE UPLOAD: not set up (docs/drive-upload.md)\n";

    juce::StringArray lines;
    lines.addLines (stateFile.loadFileAsString());
    juce::String t = "DRIVE UPLOAD:";

    for (const auto& l : lines)
        if (l.isNotEmpty() && ! l.startsWithChar ('#'))
            t << " " << l.trim() << (l.trim().endsWithChar ('.') ? "" : ";");

    return t + "\n";
}

juce::String reportTextHere()
{
    return reportText (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("gigrig/drive-upload/state.txt"));
}

} // namespace gigrig::drive
