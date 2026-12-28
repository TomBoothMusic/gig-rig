#pragma once

// THE LIST OF EFFECTS. Adding an effect = its folder under src/effects/<id>/, one line in
// Registry.cpp, its .cpp files in CMakeLists.txt. See docs/effects.md.

#include "Effect.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gigrig::fx
{

/** Called by an effect's own checks: (passed, what was checked). */
using Check = std::function<void (bool, const std::string&)>;

struct EffectType
{
    std::string id;             // stable: presets and songs use it, never rename
    std::string name;           // shown on screen
    std::string group;          // "Drive", "Bass"...
    std::string description;    // one plain sentence for the screen
    std::function<std::unique_ptr<Effect>()> make;
    std::function<void (const Check&)> extraChecks;     // the effect's own self-test checks, may be empty
    /** "Reverb" or "Delay": this effect can be picked for one of the mixer's effect slots, and this is the heading it is listed
        under there (Tom, 28 Dec 2026: the slots are general, any reverb or delay in any of them). Empty = not offered in a slot.
        "Kept" = no longer offered, but a slot may still hold it, so an act or a song saved with it there loads as it was
        (the spring reverb, Tom, 28 Dec 2026: the mixer's list is studio gear only, stomp boxes and the amp's spring stay in the
        effects chains). To take an effect off the mixer's list change its word to "Kept": never to nothing.
        It is all a new reverb or delay needs to be on the mixer's list: the mixer (mixerFxChoices) and the page (the state's
        types, "slot") both read it here. Such an effect must give only its wet sound with "mix" at 100 (a check, part mixer). */
    std::string mixerSlot;
    /** True = no longer offered when an effect is added to a chain (Tom, 28 Dec 2026: the old digital delay pedal, "won't be needed
        now that we have the new delays"). It is still made, still on this list and still takes an order that names it, so a chain,
        a preset or a song saved with it loads and sounds as it did; only the page's Add list leaves it out (the state's "retired"). */
    bool retired = false;
};

const std::vector<EffectType>& effectTypes();
/** The mixer's own blocks (EQ, compressor, notches, limiter, line delay, wet filter): found by
    findEffectType and makeEffect, checked like every effect, but not offered on the Effects tab. */
const std::vector<EffectType>& mixerEffectTypes();
const EffectType* findEffectType (const std::string& id);
std::unique_ptr<Effect> makeEffect (const std::string& id);

} // namespace gigrig::fx
