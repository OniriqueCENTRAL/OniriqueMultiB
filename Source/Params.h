#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

//==============================================================================
//  Les réglages d'ONIRIQUE MULTI-B. Plages, courbes et valeurs d'usine : celles du module MULTIBAND de VOCALBOX (le même
//  moteur, le même son), plus le MIX et l'OVERSAMPLING de la bande du bas (comme F76 et L2A).
//==============================================================================
namespace params
{
inline const juce::String xover[3] { "xover1", "xover2", "xover3" };
inline const juce::String thresh[4] { "thresh1", "thresh2", "thresh3", "thresh4" };
inline const juce::String gain[4] { "gain1", "gain2", "gain3", "gain4" };
inline const juce::String solo[4] { "solo1", "solo2", "solo3", "solo4" };
inline const juce::String attack = "attack", release = "release", output = "output";
inline const juce::String band = "band", oversampling = "oversampling", mix = "mix", bypass = "bypass";

inline const juce::StringArray bandNames { "LOW", "LO-MID", "HI-MID", "HIGH" };

inline juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using namespace juce;
    using Attr = AudioParameterFloatAttributes;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto dbText = [] (float v, int) { v = std::round (v * 10.0f) / 10.0f + 0.0f; return String (v > 0.0f ? "+" : "") + String (v, 1) + " dB"; };
    auto pct = [] (float v, int) { return String (roundToInt (v)) + " %"; };
    auto hz = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
    auto ms = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " s" : String (v, v < 10.0f ? 1 : 0) + " ms"; };

    struct X { float lo, hi, centre, def; const char* name; };
    const X xs[3] { { 40.0f, 1000.0f, 200.0f, 200.0f, "Low / Lo-Mid" },
                    { 300.0f, 8000.0f, 1500.0f, 1500.0f, "Lo-Mid / Hi-Mid" },
                    { 1500.0f, 16000.0f, 6000.0f, 6000.0f, "Hi-Mid / High" } };
    for (int i = 0; i < 3; ++i)
    {
        NormalisableRange<float> r (xs[i].lo, xs[i].hi, 1.0f);
        r.setSkewForCentre (xs[i].centre);
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { xover[i], 1 }, xs[i].name, r, xs[i].def,
                                                            Attr().withLabel ("Hz").withStringFromValueFunction (hz)));
    }
    const char* names[4] { "Low", "Lo-Mid", "Hi-Mid", "High" };
    for (int b = 0; b < 4; ++b)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { thresh[b], 1 }, String (names[b]) + " Threshold",
            NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -20.0f, Attr().withLabel ("dB").withStringFromValueFunction (dbText)));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { gain[b], 1 }, String (names[b]) + " Gain",
            NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, Attr().withLabel ("dB").withStringFromValueFunction (dbText)));
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { solo[b], 1 }, String (names[b]) + " Solo", false,
                                                           AudioParameterBoolAttributes().withAutomatable (false)));
    }
    NormalisableRange<float> atk (1.0f, 200.0f, 0.1f), rel (20.0f, 2000.0f, 1.0f);
    atk.setSkewForCentre (20.0f);
    rel.setSkewForCentre (250.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { attack, 1 }, "Attack", atk, 15.0f, Attr().withLabel ("ms").withStringFromValueFunction (ms)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { release, 1 }, "Release", rel, 200.0f, Attr().withLabel ("ms").withStringFromValueFunction (ms)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { output, 1 }, "Output", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                                        Attr().withLabel ("dB").withStringFromValueFunction (dbText)));
    // la bande affichée (un choix de l'interface, pas du son)
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { band, 1 }, "Band", bandNames, 1,
                                                         AudioParameterChoiceAttributes().withAutomatable (false)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { oversampling, 1 }, "Oversampling", StringArray { "OFF", "2x", "4x", "8x" }, 1,
                                                         AudioParameterChoiceAttributes().withAutomatable (false)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { mix, 1 }, "Mix", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                                                        Attr().withLabel ("%").withStringFromValueFunction (pct)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { bypass, 1 }, "Bypass", false));
    return { p.begin(), p.end() };
}

/** Les réglages de session (ce qu'on écoute, ce qu'on regarde, la latence) : un preset les laisse. */
inline juce::StringArray notStored() { return { bypass, band, oversampling, solo[0], solo[1], solo[2], solo[3] }; }
} // namespace params
