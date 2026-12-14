#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace gigrig
{

/** Gives an item of a choice box a new name and keeps what is chosen (14 Dec 2026).

    JUCE's ComboBox::changeItemText renames the item but not the words the box shows, and
    getSelectedId() only answers while those two agree: after renaming the chosen item it says 0,
    "nothing chosen". The looper's socket boxes are renamed when the Scarlett's input layout goes
    live (In 1 for socket 8 ...), and the next pushOptions then read 0 and told the looper its
    vocal, acoustic, bass and electric were on no socket: those tracks recorded silence on build 469.
    This puts the choice back, quietly (no onChange), so the box shows the new name and still
    answers with the same id. Use it for every rename of an item in a box that may be chosen. */
inline void renameItemKeepingChoice (juce::ComboBox& box, int itemId, const juce::String& text)
{
    const int chosen = (int) box.getSelectedIdAsValue().getValue();
    box.changeItemText (itemId, text);

    if (chosen != 0)
        box.setSelectedId (chosen, juce::dontSendNotification);
}

}
