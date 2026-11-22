#pragma once
// Talks to REAPER through its VST3 extension so the plugin can read the melody
// straight out of a MIDI item. In other hosts this simply does nothing.

#include <juce_core/juce_core.h>
#include "ChordEngine.h"

namespace Steinberg { class FUnknown; }

class ReaperBridge
{
public:
    ReaperBridge() = default;
    ~ReaperBridge();

    void setHostContext (Steinberg::FUnknown* hostContext);
    bool isReaper() const noexcept { return host != nullptr; }

    // Notes of the selected MIDI item (or, if none is selected, the first MIDI
    // item on the track this plugin sits on). Times are beats from item start.
    bool getMelodyItem (cd::Melody& out, juce::String& error) const;

private:
    void* host = nullptr;   // reaper::IReaperHostApplication*
    JUCE_DECLARE_NON_COPYABLE (ReaperBridge)
};
