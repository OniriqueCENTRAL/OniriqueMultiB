#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"
#include "ui/Controls.h"
#include "ui/OniriqueBar.h"
#include "ui/SpectrumSmoother.h"
#if SOLO_LICENCE
 #include "License/LicenseOverlay.h"
#endif

//==============================================================================
//  L'écran des 4 bandes, celui du MULTIBAND de VOCALBOX : le spectre de la sortie en fond ; pour chaque bande son niveau,
//  son seuil (glisser dans la bande, de haut en bas), sa réduction en rideau depuis le haut avec sa valeur écrite en grand ;
//  les trois coupures (glisser les poignées blanches). Un clic choisit la bande sans rien changer ; on règle en gardant le
//  bouton enfoncé et en glissant (au-delà de 3 px), et la valeur bouge de l'écart parcouru : rien ne saute au clic.
//  Dessiné dans un repère de 360 de haut (celui de VOCALBOX), mis à l'échelle de la fenêtre.
//==============================================================================
class MultiScreen : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MultiScreen (SoloProcessor& p);
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    // l'analyseur d'ONIRIQUE EQ : FFT de 8192 points, 384 points à l'écran lissés en gaussienne de 1/12 d'octave
    static constexpr int kOrder = 13, kN = 1 << kOrder, kPts = 384;
    float k() const { return (float) getHeight() / 360.0f; }
    float vw() const { return (float) getWidth() / std::max (0.001f, k()); }
    juce::Point<float> toV (juce::Point<float> p) const { return p / k(); }
    float get (const juce::String& id) const { return proc.apvts.getRawParameterValue (id)->load(); }
    juce::RangedAudioParameter& prm (const juce::String& id) const { return *proc.apvts.getParameter (id); }
    int band() const { return juce::roundToInt (get (params::band)); }
    void setBand (int b);
    float X (float f) const { return 20.0f + (vw() - 40.0f) * std::log (f / 20.0f) / std::log (1000.0f); }
    float fOf (float x) const { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - 20.0f) / (vw() - 40.0f))); }
    static float yd (float db) { return 60.0f + (-db) / 60.0f * 270.0f; }
    std::array<float, 5> edges() const { return { 20.0f, X (get (params::xover[0])), X (get (params::xover[1])), X (get (params::xover[2])), vw() - 20.0f }; }
    void updateSpectrum();

    SoloProcessor& proc;
    juce::dsp::FFT fft { kOrder };
    std::vector<float> window = std::vector<float> ((size_t) kN, 0.0f);
    float windowGain = 1.0f;
    std::vector<float> fftData = std::vector<float> ((size_t) (2 * kN), 0.0f);
    onirique::ui::SpectrumSmoother smoother;
    double mapFs = 0.0;
    std::array<float, kPts> spec {};
    float lv[4] { -60.0f, -60.0f, -60.0f, -60.0f }, gr[4] {};
    int dragX = -1, dragB = -1, frame = 0;
    bool moving = false;
    float startX = 0.0f, startThr = 0.0f;
    juce::Point<float> startQ;
    juce::String lastSig;
};

//==============================================================================
//  L'interface : la barre ONIRIQUE (presets, IN, A/B, licence), la façade dans la DA ONIRIQUE (métal sombre brossé,
//  oreilles de rack vissées, liseré braise) : les onglets des bandes et leur SOLO, l'écran des 4 bandes, puis THRESHOLD et
//  GAIN de la bande choisie, ATTACK, RELEASE et OUTPUT ; enfin la bande du bas (OVERSAMPLING, MIX, réduction), comme F76.
//==============================================================================
class SoloEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::AudioProcessorParameter::Listener
{
public:
    explicit SoloEditor (SoloProcessor&);
    ~SoloEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override { processor.undo.beginNewTransaction(); }

    static constexpr int baseWidth = 1180, baseHeight = 640;

private:
    juce::RangedAudioParameter& p (const juce::String& id) { return *processor.apvts.getParameter (id); }
    void renderBackground();
    void paintTitle (juce::Graphics&, juce::Rectangle<float> area) const;
    void timerCallback() override;
    void parameterValueChanged (int, float) override { bandDirty.store (true); }
    void parameterGestureChanged (int, bool) override {}
    void showBand();
    float scale() const { return (float) getWidth() / (float) baseWidth; }

    SoloProcessor& processor;
    ui::FontScope fonts;
    ui::KnobLook knobLook;
    ui::MenuLook menuLook;
    juce::Image background, logo;
    juce::TooltipWindow tooltips { this, 600 };

    ui::Segments bands;
    juce::OwnedArray<ui::Switch> solos;
    juce::OwnedArray<ui::Knob> thresholds, gains;
    ui::Knob attack, release, output;
    MultiScreen screen;
    ui::Segments oversampling;
    ui::Knob mix;
    float grShown = 0.0f;
    int bandShown = -1;
    juce::String lastXover;
    std::atomic<bool> bandDirty { true };

    onirique::nuit::Bar bar;
    bool sizeReady = false;
    int themeSeen = -1;
#if SOLO_LICENCE
    std::unique_ptr<onirique::license::Overlay> licenseOverlay;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloEditor)
};
