#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "ui/OniriquePresets.h"

//==============================================================================
//  Les presets d'usine : ceux du module MULTIBAND de VOCALBOX (coupures, seuils, gains, ATTACK, RELEASE), plus quelques
//  usages hors voix. Un réglage non cité reprend sa valeur d'usine.
//==============================================================================
namespace solopresets
{
enum Tags { vocals = 1, drums = 2, instruments = 4, mixbus = 8 };

inline juce::StringArray tagNames() { return { "Vocals", "Drums", "Bass & Instruments", "Mix bus" }; }

inline std::vector<onirique::PresetBank::Stock> stockPresets()
{
    using namespace params;
    using V = std::vector<std::pair<juce::String, float>>;
    // x : les 3 coupures, t : les 4 seuils, g : les 4 gains
    auto mb = [] (std::array<float, 3> x, std::array<float, 4> t, std::array<float, 4> g, float atk, float rel, V more = {})
    {
        V v;
        for (int i = 0; i < 3; ++i) v.push_back ({ xover[i], x[(size_t) i] });
        for (int b = 0; b < 4; ++b) { v.push_back ({ thresh[b], t[(size_t) b] }); v.push_back ({ gain[b], g[(size_t) b] }); }
        v.push_back ({ attack, atk }); v.push_back ({ release, rel });
        for (auto& m : more) v.push_back (m);
        return v;
    };
    return {
        { "INIT", 0, {} },
        { "Vocal Smooth", vocals, mb ({ 180, 1500, 6000 }, { -24, -22, -24, -26 }, { 0, 0, 0, 0.5f }, 20, 250) },
        { "Vocal Glue", vocals, mb ({ 200, 2000, 7000 }, { -20, -20, -20, -20 }, { 0, 0, 0, 0 }, 30, 300) },
        { "De-Harsh", vocals, mb ({ 250, 2500, 5500 }, { 0, 0, -28, -18 }, { 0, 0, 0, 0 }, 8, 120) },
        { "Warm Body", vocals, mb ({ 150, 900, 5000 }, { -18, -22, 0, 0 }, { 1, 0.5f, 0, 0 }, 25, 300) },
        { "Air Control", vocals, mb ({ 200, 1500, 8000 }, { 0, 0, -14, -26 }, { 0, 0, 0, 1.5f }, 10, 150) },
        { "Rap Punch", vocals, mb ({ 120, 1200, 5000 }, { -22, -18, -20, -22 }, { 1, 0, 1, 1 }, 12, 140) },
        { "Broadcast", vocals, mb ({ 160, 1600, 6500 }, { -26, -26, -26, -26 }, { 1, 1, 1, 1 }, 15, 220) },
        { "Drum Bus Control", drums, mb ({ 120, 800, 5000 }, { -20, -24, -22, -26 }, { 1, 0, 0.5f, 0.5f }, 10, 150) },
        { "Bass Even", instruments, mb ({ 80, 400, 2500 }, { -22, -20, -18, 0 }, { 0, 0, 0.5f, 0 }, 25, 250) },
        { "Mix Bus Polish", mixbus, mb ({ 150, 1500, 7000 }, { -18, -20, -20, -22 }, { 0.5f, 0, 0, 0.5f }, 30, 350, { { mix, 70 } }) },
    };
}
} // namespace solopresets
