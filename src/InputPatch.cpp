#include "InputPatch.h"

#include <atomic>

namespace gigrig::inputs
{

namespace
{
    std::atomic<int> liveLayout { (int) Layout::straight };
    std::atomic<int> liveLoop { -1 };
}

juce::String word (Layout l)
{
    return l == Layout::scarlett ? "scarlett" : "straight";
}

bool fromWord (const juce::String& w, Layout& l)
{
    const auto t = w.trim().toLowerCase();

    if (t == "scarlett")  { l = Layout::scarlett; return true; }
    if (t == "straight")  { l = Layout::straight; return true; }
    return false;
}

bool isScarlett (const juce::String& deviceName)
{
    // On Linux the card is named "Scarlett 18i16 4th Gen"; on Windows its ASIO driver is "Focusrite USB ASIO".
    return deviceName.containsIgnoreCase ("Scarlett") || deviceName.containsIgnoreCase ("Focusrite");
}

Layout layoutFor (const juce::String& deviceName, bool scarlettWanted)
{
    return scarlettWanted && isScarlett (deviceName) ? Layout::scarlett : Layout::straight;
}

void setLive (Layout l)
{
    liveLayout.store ((int) l, std::memory_order_relaxed);
}

Layout live() noexcept
{
    return (Layout) liveLayout.load (std::memory_order_relaxed);
}

int unitOf (Layout l, int r) noexcept
{
    if (l != Layout::scarlett || r < 0 || r >= (int) scarlettRig.size())
        return r;

    for (int u = 0; u < (int) scarlettRig.size(); ++u)
        if (scarlettRig[(size_t) u] == r)
            return u;

    return r;
}

int rigOf (Layout l, int u) noexcept
{
    if (l != Layout::scarlett || u < 0 || u >= (int) scarlettRig.size())
        return u;

    return scarlettRig[(size_t) u];
}

int unitOf (int r) noexcept     { return unitOf (live(), r); }
int rigOf (int u) noexcept      { return rigOf (live(), u); }

int loopbackFirst (const juce::String& n)
{
    if (! n.containsIgnoreCase ("Scarlett"))
        return -1;
    if (n.containsIgnoreCase ("18i16") || n.containsIgnoreCase ("18i20"))
        return 8;
    if (n.containsIgnoreCase ("16i16"))
        return 6;
    return -1;
}

void setLiveLoopback (int first)    { liveLoop.store (first, std::memory_order_relaxed); }
int liveLoopback() noexcept         { return liveLoop.load (std::memory_order_relaxed); }

bool isLoopbackUnit (int u) noexcept
{
    const int first = liveLoopback();
    return first >= 0 && (u == first || u == first + 1);
}

bool isLoopback (int r) noexcept    { return r >= 0 && isLoopbackUnit (unitOf (r)); }

juce::String label (int r, const juce::String& w)
{
    if (r >= 0 && isLoopback (r))
        return "Loop " + juce::String (unitOf (r) - liveLoopback() + 1);
    return r < 0 ? juce::String ("none") : w + " " + juce::String (unitOf (r) + 1);
}

std::vector<int> inUnitOrder (int count)
{
    std::vector<int> order;

    for (int u = 0; u < count; ++u)
        order.push_back (rigOf (u));

    return order;
}

juce::String reportName (int r)
{
    if (r < 0)
        return "none";

    return "socket " + juce::String (r + 1) + (live() != Layout::straight ? " (" + label (r) + ")" : juce::String());
}

juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("input-patch.txt");
}

bool loadScarlettWanted (const juce::File& f)
{
    juce::StringArray lines;
    lines.addLines (f.loadFileAsString());

    for (const auto& line : lines)
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == "scarlett")
            return line.fromFirstOccurrenceOf ("=", false, false).trim() != "straight";

    return true;
}

void saveScarlettWanted (bool wanted, const juce::File& f)
{
    f.getParentDirectory().createDirectory();
    f.replaceWithText ("# Which of the Scarlett's input sockets feeds which of the rig's (src/InputPatch.h).\n"
                       "# scarlett: the Scarlett layout (In 1 electric, In 2 vocal ...) or straight (socket N is socket N).\n"
                       "scarlett=" + juce::String (wanted ? "scarlett" : "straight") + "\n");
}

juce::String reportLine()
{
    const auto l = live();

    if (l == Layout::straight)
        return "Inputs: straight (the interface's socket N is the rig's socket N).";

    juce::String t ("Inputs: Scarlett layout (interface socket -> the rig's socket in songs and acts):");

    for (int u = 0; u < (int) scarlettRig.size(); ++u)
        t << " In " << (u + 1) << "->" << (rigOf (l, u) + 1) << (u + 1 < (int) scarlettRig.size() ? "," : "");

    return t + ". The rest as numbered.";
}

} // namespace gigrig::inputs
