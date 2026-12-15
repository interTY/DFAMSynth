#pragma once

#include <JuceHeader.h>
#include <cmath>

// LFO SYNC: the RATE knob picks a note value. The rate parameter keeps its
// meaning (cycles per beat) and snaps to the nearest division, measured on a
// log scale so slow and fast values are treated alike.
namespace LfoDivisions
{
    struct Division { const char* name; float cyclesPerBeat; };

    inline constexpr Division table[] = {
        { "2 bars", 0.125f }, { "1 bar", 0.25f }, { "1/2.", 1.0f / 3.0f }, { "1/2", 0.5f }, { "1/4.", 2.0f / 3.0f },
        { "1/2T", 0.75f }, { "1/4", 1.0f }, { "1/8.", 4.0f / 3.0f }, { "1/4T", 1.5f }, { "1/8", 2.0f },
        { "1/16.", 8.0f / 3.0f }, { "1/8T", 3.0f }, { "1/16", 4.0f }, { "1/16T", 6.0f }, { "1/32", 8.0f },
    };
    inline constexpr int count = (int) (sizeof (table) / sizeof (table[0]));

    inline int nearest (float rate)
    {
        const float l = std::log (std::max (rate, 1.0e-4f));
        int best = 0;
        for (int i = 1; i < count; ++i)
            if (std::abs (std::log (table[i].cyclesPerBeat) - l) < std::abs (std::log (table[best].cyclesPerBeat) - l))
                best = i;
        return best;
    }

    inline float quantize (float rate)          { return table[nearest (rate)].cyclesPerBeat; }
    inline juce::String name (float rate)       { return table[nearest (rate)].name; }

    // "1/8", "1/8T", "1/8 t", "1 BAR" ... ; false if the text is no division
    inline bool parse (const juce::String& text, float& cyclesPerBeat)
    {
        const auto t = text.removeCharacters (" ").toLowerCase();
        for (auto& d : table)
            if (t == juce::String (d.name).removeCharacters (" ").toLowerCase())
            {
                cyclesPerBeat = d.cyclesPerBeat;
                return true;
            }
        return false;
    }
}
