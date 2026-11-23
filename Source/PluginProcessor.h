#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "Presets.h"
#include "dsp/SoloEngine.h"
#if SOLO_LICENCE
 #include "License/LicenseGuard.h"
#endif

#define SOLO_NAME "ONIRIQUE MULTI-B"
#define SOLO_SLUG "onirique-multi-b"

//==============================================================================
//  ONIRIQUE MULTI-B : le processeur. Mono ou stéréo. La latence déclarée est celle du suréchantillonnage en service ; quand
//  OVERSAMPLING change, le moteur est refait sur le fil des messages (audio suspendu le temps du changement) et la nouvelle
//  latence est déclarée au DAW.
//==============================================================================
class SoloProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SoloProcessor();
    ~SoloProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter (params::bypass); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return SOLO_NAME; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // pour l'interface
    float getReductionDb() const noexcept { return engine.getReductionDb(); }
    const onirique::MultibandOpto::Meter& getMeter() const noexcept { return engine.getMeter(); }
    void readOutput (float* dest, int n) const noexcept { engine.readTap (dest, n); }
    double sampleRate() const noexcept { return rate > 0.0 ? rate : 48000.0; }

    juce::UndoManager undo { 30000, 60 };
    juce::AudioProcessorValueTreeState apvts;
    onirique::PresetBank presets { apvts, "MULTI-B", solopresets::stockPresets(), solopresets::tagNames(), params::notStored() };
#if SOLO_LICENCE
    onirique::license::Guard license { SOLO_SLUG };
#endif

private:
    void process (juce::AudioBuffer<float>&, bool bypassed);
    void timerCallback() override;
    solo::Params read() const;
    void configure();

    solo::Engine engine;
    double rate = 0.0;
    int osOrder = -1;
    std::atomic<bool> ready { false };
    std::atomic<float> *pMix = nullptr, *pBypass = nullptr, *pOs = nullptr, *pAtk = nullptr, *pRel = nullptr, *pOut = nullptr;
    std::atomic<float> *pX[3] {}, *pThr[4] {}, *pGain[4] {}, *pSolo[4] {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloProcessor)
};
