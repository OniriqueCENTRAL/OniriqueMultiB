// Banc du moteur d'ONIRIQUE MULTI-B : MIX à 0 et BYPASS rendent le son direct exactement retardé de la latence (aucune
// coloration, en phase) ; seuils hauts, le multibande ne change pas le niveau (la somme des bandes est plate) ; un seuil bas
// compresse sa bande ; SOLO ne laisse passer que sa bande ; chaque suréchantillonnage reste stable.
#include <juce_dsp/juce_dsp.h>
#include <cstdio>
#include "dsp/SoloEngine.h"

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("  %s  %s\n", ok ? "ok  " : "ÉCHEC", what); if (! ok) ++fails; }

juce::AudioBuffer<float> voice (double fs, int n)
{
    juce::AudioBuffer<float> b (2, n);
    juce::Random rnd (7);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs;
        const float env = 0.25f + 0.75f * (float) (0.5 + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 1.3 * t));
        const float s = env * (0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * t)
                             + 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 700.0 * t)
                             + 0.15f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 3000.0 * t) + 0.02f * (rnd.nextFloat() - 0.5f));
        b.setSample (0, i, s); b.setSample (1, i, 0.9f * s);
    }
    return b;
}
double rmsDb (const juce::AudioBuffer<float>& b, int from, int to)
{
    double e = 0.0; int k = 0;
    for (int c = 0; c < b.getNumChannels(); ++c) for (int i = from; i < to; ++i, ++k) e += (double) b.getSample (c, i) * b.getSample (c, i);
    return 10.0 * std::log10 (e / std::max (1, k) + 1e-20);
}
bool finite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (c, i))) return false;
    return true;
}
} // namespace

int main()
{
    const double fs = 48000.0;
    const int n = (int) fs * 2;
    const auto in = voice (fs, n);
    for (int order = 0; order <= 3; ++order)
    {
        std::printf ("suréchantillonnage x%d\n", 1 << order);
        char t[160];
        // MIX à 0, puis BYPASS : le son direct, retardé de la latence, à l'échantillon près (après les fondus de 30 / 20 ms)
        for (int mode = 0; mode < 2; ++mode)
        {
            solo::Engine z; z.prepare (fs, order, 2);
            solo::Params p; p.thresh = { -50.0f, -50.0f, -50.0f, -50.0f };
            if (mode == 0) p.mix = 0.0f; else p.bypass = true;
            auto b = in; z.process (b, p);
            const int lat = z.getLatency();
            double err = 0.0;
            for (int i = (int) (0.05 * fs) + lat; i < n; ++i)
                for (int c = 0; c < 2; ++c) err = std::max (err, (double) std::abs (b.getSample (c, i) - in.getSample (c, i - lat)));
            std::snprintf (t, sizeof t, "%s : son direct retardé de %d échantillons (écart max %.2e)", mode == 0 ? "MIX 0" : "BYPASS", lat, err);
            check (err < 1.0e-6, t);
        }
        // seuils à 0 dB : rien ne compresse, la somme des bandes garde le niveau
        {
            solo::Engine z; z.prepare (fs, order, 2);
            solo::Params p; p.thresh = { 0.0f, 0.0f, 0.0f, 0.0f };
            auto b = in; z.process (b, p);
            const int lat = z.getLatency();
            const double d = rmsDb (b, (int) (0.2 * fs) + lat, n) - rmsDb (in, (int) (0.2 * fs), n - lat);
            std::snprintf (t, sizeof t, "seuils à 0 dB : niveau inchangé (%.2f dB), réduction %.2f dB", d, z.getReductionDb());
            check (std::abs (d) < 0.2 && z.getReductionDb() < 0.1f && finite (b), t);
        }
        // un seuil bas sur LO-MID : sa bande est compressée, la sortie baisse
        {
            solo::Engine z; z.prepare (fs, order, 2);
            solo::Params p; p.thresh = { 0.0f, -45.0f, 0.0f, 0.0f };
            auto b = in; z.process (b, p);
            const float grLoMid = std::abs (z.getMeter().grDb[1].load()), grLow = std::abs (z.getMeter().grDb[0].load());
            const double d = rmsDb (b, (int) (0.5 * fs), n) - rmsDb (in, (int) (0.5 * fs), n);
            std::snprintf (t, sizeof t, "LO-MID à -45 dB : réduction %.1f dB (LOW %.1f dB), sortie %.1f dB", grLoMid, grLow, d);
            check (grLoMid > 3.0f && grLow < 0.1f && d < -1.0 && finite (b), t);
        }
        // SOLO sur HIGH : presque plus rien des graves
        {
            solo::Engine z; z.prepare (fs, order, 2);
            solo::Params p; p.thresh = { 0.0f, 0.0f, 0.0f, 0.0f }; p.solo = { false, false, false, true };
            auto b = in; z.process (b, p);
            const double d = rmsDb (b, (int) (0.3 * fs), n) - rmsDb (in, (int) (0.3 * fs), n);
            std::snprintf (t, sizeof t, "SOLO HIGH : %.1f dB sous l'original (seul le 3 kHz passe)", -d);
            check (d < -6.0 && finite (b), t);
        }
    }
    std::printf (fails == 0 ? "TOUT EST BON\n" : "DES ÉCHECS\n");
    return fails == 0 ? 0 : 1;
}
