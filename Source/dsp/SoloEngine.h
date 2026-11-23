#pragma once

#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include "MultibandOpto.h"

namespace solo
{
struct Params
{
    std::array<float, 3> xover { 200.0f, 1500.0f, 6000.0f };
    std::array<float, 4> thresh { -20.0f, -20.0f, -20.0f, -20.0f }, gain {};
    std::array<bool, 4> solo {};
    float attack = 15.0f, release = 200.0f, output = 0.0f;
    float mix = 1.0f;
    bool bypass = false;
};

/*  Le moteur : le MULTIBAND de VOCALBOX (MultibandOpto.h, sans changement, et sa sortie OUTPUT comme dans le module), dans
    le même suréchantillonnage que VOCALBOX (demi-bande FIR équiondulation, 0,05 de transition au premier étage, 0,20 aux
    suivants, -110 dB ; latence non entière complétée au rythme suréchantillonné pour tomber sur un nombre entier
    d'échantillons de l'hôte).
    MIX : le son direct passe par une ligne de retard de la même latence, puis se mélange : en phase à toutes les valeurs.
    BYPASS : fondu de 20 ms vers le son direct retardé (la latence reste la même, rien ne saute dans le DAW).
    Pour l'interface : niveau et réduction de chaque bande (ceux du moteur), et la sortie en mono dans un anneau (spectre). */
class Engine
{
public:
    static constexpr int kChunk = 512, kTap = 8192;

    void prepare (double sampleRate, int oversamplingOrder, int channels)
    {
        fs = sampleRate;
        numCh = juce::jlimit (1, 2, channels);
        order = juce::jlimit (0, 3, oversamplingOrder);
        factor = 1 << order;
        os = std::make_unique<juce::dsp::Oversampling<float>> ((size_t) numCh);
        if (order == 0) os->addDummyOversamplingStage();
        for (int st = 0; st < order; ++st)
            os->addOversamplingStage (juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple,
                                      st == 0 ? 0.05f : 0.20f, -110.0f, st == 0 ? 0.05f : 0.20f, -110.0f);
        os->setUsingIntegerLatency (false);
        os->initProcessing ((size_t) kChunk);
        const int latOS = juce::roundToInt (os->getLatencyInSamples() * factor);
        pad = (factor - latOS % factor) % factor;
        latency = (latOS + pad) / factor;
        for (auto& d : padLine) d.assign ((size_t) std::max (1, pad), 0.0f);   // retard de pad échantillons exactement
        padPos = 0;
        mb.prepare (fs * factor);
        first = true;
        outGain.reset (fs * factor, 0.03); outGain.setCurrentAndTargetValue (1.0f);
        dry.setSize (2, kChunk);
        for (auto& d : dryLine) d.assign ((size_t) (latency + kChunk + 1), 0.0f);
        dryPos = 0;
        mixS.reset (fs, 0.03); mixS.setCurrentAndTargetValue (1.0f);
        byS.reset (fs, 0.02); byS.setCurrentAndTargetValue (0.0f);
        tap.fill (0.0f);
        tapWrite.store (0);
    }

    int getLatency() const noexcept { return latency; }
    double getSampleRate() const noexcept { return fs; }
    const onirique::MultibandOpto::Meter& getMeter() const noexcept { return mb.getMeter(); }
    /** la plus forte réduction des quatre bandes (dB, positive) */
    float getReductionDb() const noexcept
    {
        float m = 0.0f;
        for (auto& r : mb.getMeter().grDb) m = std::max (m, std::abs (r.load (std::memory_order_relaxed)));
        return m;
    }
    /** les n derniers échantillons de la sortie (mono), du plus ancien au plus récent */
    void readTap (float* dest, int n) const noexcept
    {
        const int w = tapWrite.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) dest[i] = tap[(size_t) ((w - n + i) & (kTap - 1))];
    }

    void process (juce::AudioBuffer<float>& buffer, const Params& p)
    {
        onirique::MultibandOpto::Params q;
        q.x1 = p.xover[0]; q.x2 = p.xover[1]; q.x3 = p.xover[2];
        q.thr = p.thresh; q.gain = p.gain;
        q.attackMs = p.attack; q.releaseMs = p.release;
        mb.setParams (q, first);
        mb.setSolo (p.solo, first);
        const float og = onirique::dbToGain (juce::jlimit (-12.0f, 12.0f, p.output));
        if (first) outGain.setCurrentAndTargetValue (og); else outGain.setTargetValue (og);
        first = false;
        mixS.setTargetValue (juce::jlimit (0.0f, 1.0f, p.mix));
        byS.setTargetValue (p.bypass ? 1.0f : 0.0f);
        const int total = buffer.getNumSamples(), ch = std::min (numCh, buffer.getNumChannels());
        for (int start = 0; start < total; start += kChunk)
        {
            const int n = std::min (kChunk, total - start);
            float* data[2] { buffer.getWritePointer (0, start), ch > 1 ? buffer.getWritePointer (1, start) : nullptr };
            for (int c = 0; c < ch; ++c) dry.copyFrom (c, 0, data[c], n);
            // le multibande, au rythme suréchantillonné, puis sa sortie (OUTPUT), comme dans le module de VOCALBOX
            juce::dsp::AudioBlock<float> block (data, (size_t) ch, (size_t) n);
            auto up = os->processSamplesUp (block);
            const int nUp = (int) up.getNumSamples();
            float* upData[2] { up.getChannelPointer (0), ch > 1 ? up.getChannelPointer (1) : nullptr };
            mb.process (upData, ch, nUp);
            for (int i = 0; i < nUp; ++i) { const float g = outGain.getNextValue(); for (int c = 0; c < ch; ++c) upData[c][i] *= g; }
            // la latence non entière complétée (pad échantillons au rythme suréchantillonné)
            if (pad > 0)
                for (int i = 0; i < nUp; ++i)
                {
                    for (int c = 0; c < ch; ++c)
                    {
                        auto& line = padLine[(size_t) c];
                        const float x = upData[c][i];
                        upData[c][i] = line[(size_t) padPos];
                        line[(size_t) padPos] = x;
                    }
                    padPos = (padPos + 1) % pad;
                }
            os->processSamplesDown (block);
            // le son direct retardé, le MIX et le BYPASS
            const int L = (int) dryLine[0].size();
            int w = tapWrite.load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
            {
                const float m = mixS.getNextValue(), by = byS.getNextValue();
                float mono = 0.0f;
                for (int c = 0; c < ch; ++c)
                {
                    auto& line = dryLine[(size_t) c];
                    line[(size_t) dryPos] = dry.getSample (c, i);
                    const float d = line[(size_t) ((dryPos - latency + L) % L)];
                    float y = d + m * (data[c][i] - d);
                    y = y + by * (d - y);
                    data[c][i] = y;
                    mono += y;
                }
                tap[(size_t) (w & (kTap - 1))] = mono / (float) ch;
                ++w;
                dryPos = (dryPos + 1) % L;
            }
            tapWrite.store (w, std::memory_order_release);
        }
    }

private:
    onirique::MultibandOpto mb;
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
    double fs = 48000.0;
    int numCh = 2, order = 1, factor = 2, pad = 0, latency = 0, padPos = 0, dryPos = 0;
    bool first = true;
    std::array<std::vector<float>, 2> padLine, dryLine;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outGain { 1.0f };
    juce::SmoothedValue<float> mixS { 1.0f }, byS { 0.0f };
    std::array<float, kTap> tap {};
    std::atomic<int> tapWrite { 0 };
};
} // namespace solo
