#include "PluginEditor.h"
#include "OniriqueWindowSize.h"
#include "BinaryData.h"

namespace
{
const juce::String pluginName = SOLO_NAME;
using R = juce::Rectangle<float>;
juce::String fr (const char* s) { return juce::String::fromUTF8 (s); }
const juce::Colour& cEmber = onirique::look::ember;
const juce::Colour& cPink = onirique::look::emberPink;
const juce::Colour cBone { 0xfff4ecec };

namespace layout
{
const R face { 20, 70, 1140, 470 };      // la façade
const R strip { 20, 552, 1140, 72 };     // la bande du bas
const R tabs { 84, 88, 420, 32 }, soloR { 516, 88, 104, 32 }, xoverR { 640, 88, 456, 32 };
const R screenR { 84, 132, 1012, 252 };
const float knobY = 461.0f;
const float knobX[5] { 185.0f, 388.0f, 590.0f, 792.0f, 995.0f };
}

juce::String hzText (float v) { return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }

// courbe lisse (Catmull-Rom) à travers les points de l'écran, comme l'analyseur d'ONIRIQUE EQ
juce::Path smoothPath (const std::vector<juce::Point<float>>& pt)
{
    juce::Path p;
    const int n = (int) pt.size();
    if (n == 0) return p;
    p.preallocateSpace (n * 7 + 8);
    p.startNewSubPath (pt.front());
    for (int i = 0; i < n - 1; ++i)
    {
        const auto& p0 = pt[(size_t) std::max (0, i - 1)];
        const auto& p1 = pt[(size_t) i];
        const auto& p2 = pt[(size_t) i + 1];
        const auto& p3 = pt[(size_t) std::min (n - 1, i + 2)];
        p.cubicTo (p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
    }
    return p;
}

void dashed (juce::Graphics& g, const juce::Path& path, float thick, float on, float off)
{
    juce::Path d;
    const float dashes[] { on, off };
    juce::PathStrokeType (thick).createDashedStroke (d, path, dashes, 2);
    g.fillPath (d);
}
} // namespace

//==============================================================================
MultiScreen::MultiScreen (SoloProcessor& p) : proc (p)
{
    spec.fill (-140.0f);
    // fenêtre de Hann ; un sinus d'amplitude A lit 20 log10 A (dBFS)
    double sum = 0.0;
    for (int i = 0; i < kN; ++i)
    {
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (kN - 1));
        sum += window[(size_t) i];
    }
    windowGain = (float) (2.0 / sum);
    setTooltip (fr ("Glisse les poignées blanches pour déplacer les coupures. Dans une bande, monte ou descends pour régler son seuil "
                    "(Maj : réglage fin). Un clic choisit la bande."));
}

void MultiScreen::setBand (int b)
{
    auto& bp = prm (params::band);
    bp.setValueNotifyingHost (bp.convertTo0to1 ((float) b));
}

void MultiScreen::updateSpectrum()
{
    // le spectre de la sortie, lu comme dans ONIRIQUE EQ : chaque point est une moyenne gaussienne de 1/12 d'octave des
    // bins voisins (pas de plateaux dans les graves), montée vive, retombée douce
    const double fs = proc.sampleRate() > 0.0 ? proc.sampleRate() : 48000.0;
    if (std::abs (fs - mapFs) > 0.5) { mapFs = fs; smoother.build (fs, kN, kPts); }
    proc.readOutput (fftData.data(), kN);
    for (int i = 0; i < kN; ++i) fftData[(size_t) i] *= window[(size_t) i];
    std::fill (fftData.begin() + kN, fftData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (fftData.data(), true);
    for (int k = 0; k <= kN / 2; ++k)
    {
        const float a = fftData[(size_t) k] * windowGain;
        fftData[(size_t) k] = a * a;                // puissance
    }
    std::array<float, kPts> level;
    smoother.apply (fftData.data(), level);
    for (int i = 0; i < kPts; ++i)
    {
        const float db = level[(size_t) i];
        auto& s = spec[(size_t) i];
        s += (db > s ? 0.70f : 0.13f) * (db - s);
    }
}

void MultiScreen::tick()
{
    float change = 0.0f;
    const auto& meter = proc.getMeter();
    for (int b = 0; b < 4; ++b)
    {
        const float l = meter.levelDb[(size_t) b].load(), r = std::abs (meter.grDb[(size_t) b].load());
        const float dl = 0.3f * (l - lv[b]), dg = (r > gr[b] ? 0.5f : 0.12f) * (r - gr[b]);
        lv[b] += dl; gr[b] += dg;
        change = std::max (change, std::max (std::abs (dl), std::abs (dg)));
    }
    if (++frame % 2 == 0) { updateSpectrum(); change = 1.0f; }
    juce::String sig;
    for (int i = 0; i < 3; ++i) sig << get (params::xover[i]) << "|";
    for (int b = 0; b < 4; ++b) sig << get (params::thresh[b]) << get (params::solo[b]);
    sig << band();
    if (change > 0.02f || sig != lastSig || dragX >= 0 || dragB >= 0) repaint();
    lastSig = sig;
}

void MultiScreen::mouseDown (const juce::MouseEvent& e)
{
    const auto q = toV (e.position);
    dragX = -1; dragB = -1; moving = false;
    const auto xs = edges();
    for (int i = 0; i < 3; ++i) if (std::abs (q.x - xs[(size_t) i + 1]) < 14.0f) dragX = i;
    if (dragX < 0)
        for (int b = 0; b < 4; ++b)
            if (q.x >= xs[(size_t) b] && q.x < xs[(size_t) b + 1]) { dragB = b; if (b != band()) setBand (b); }
    startX = dragX >= 0 ? xs[(size_t) dragX + 1] : 0.0f;
    startThr = dragB >= 0 ? get (params::thresh[dragB]) : 0.0f;
    startQ = q;
}

void MultiScreen::mouseDrag (const juce::MouseEvent& e)
{
    if (dragX < 0 && dragB < 0) return;
    const auto q = toV (e.position);
    auto& p = dragX >= 0 ? prm (params::xover[dragX]) : prm (params::thresh[dragB]);
    if (! moving)
    {
        if (e.getDistanceFromDragStart() < 3) return;
        moving = true;
        p.beginChangeGesture();
    }
    if (dragX >= 0)
    {
        float f = fOf (startX + (q.x - startQ.x));
        if (dragX > 0) f = std::max (f, get (params::xover[dragX - 1]) * 1.3f);
        if (dragX < 2) f = std::min (f, get (params::xover[dragX + 1]) / 1.3f);
        p.setValueNotifyingHost (p.convertTo0to1 (f));
    }
    else
    {
        const float fine = e.mods.isShiftDown() ? 0.25f : 1.0f;
        p.setValueNotifyingHost (p.convertTo0to1 (juce::jlimit (-60.0f, 0.0f, startThr - (q.y - startQ.y) / 270.0f * 60.0f * fine)));
    }
}

void MultiScreen::mouseUp (const juce::MouseEvent&)
{
    if (moving) (dragX >= 0 ? prm (params::xover[dragX]) : prm (params::thresh[dragB])).endChangeGesture();
    dragX = dragB = -1;
    moving = false;
}

void MultiScreen::mouseMove (const juce::MouseEvent& e)
{
    const auto q = toV (e.position);
    const auto xs = edges();
    bool onX = false;
    for (int i = 0; i < 3; ++i) onX = onX || std::abs (q.x - xs[(size_t) i + 1]) < 14.0f;
    setMouseCursor (onX ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void MultiScreen::paint (juce::Graphics& g)
{
    const float u = k(), W = vw();
    // le fond de l'écran (verre sombre), arrondi
    const auto all = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0b0809));
    g.fillRoundedRectangle (all, 12.0f * u);
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (all, 12.0f * u);
    g.reduceClipRegion (clip);
    g.addTransform (juce::AffineTransform::scale (u));

    // le spectre de la sortie
    {
        std::vector<juce::Point<float>> sp;
        sp.reserve ((size_t) kPts);
        for (int i = 0; i < kPts; ++i)
            sp.push_back ({ X (20.0f * std::pow (1000.0f, (float) i / (float) (kPts - 1))),
                            juce::jlimit (60.0f, 330.0f, 70.0f + (-20.0f - spec[(size_t) i]) / 80.0f * 260.0f) });
        auto surface = smoothPath (sp);
        surface.lineTo (sp.back().x, 330.0f);
        surface.lineTo (sp.front().x, 330.0f);
        surface.closeSubPath();
        g.setGradientFill (juce::ColourGradient (cEmber.withAlpha (0.55f), 0.0f, 60.0f, cEmber.withAlpha (0.02f), 0.0f, 330.0f, false));
        g.fillPath (surface);
    }

    const auto xs = edges();
    const int sel = band();
    int solo = -1;
    for (int b = 0; b < 4; ++b) if (get (params::solo[b]) > 0.5f) solo = b;
    for (int b = 0; b < 4; ++b)
    {
        const float x = xs[(size_t) b], w = xs[(size_t) b + 1] - x;
        const bool on = b == sel;
        g.setColour (on ? cEmber.withAlpha (0.08f) : (solo >= 0 && solo != b ? juce::Colours::black.withAlpha (0.35f) : juce::Colours::white.withAlpha (0.012f)));
        g.fillRect (R (x, 0.0f, w, 360.0f));
        // le rideau de réduction : 10 par dB depuis le haut, bord net braise
        const float gh = std::min (240.0f, gr[b] * 10.0f);
        if (gh > 0.5f)
        {
            g.setGradientFill (juce::ColourGradient (cEmber.withAlpha (0.65f), 0.0f, 50.0f, cEmber.withAlpha (0.12f), 0.0f, 50.0f + gh, false));
            g.fillRect (R (x + 2.0f, 50.0f, w - 4.0f, gh));
            g.setColour (cEmber);
            g.fillRect (R (x + 2.0f, 50.0f + gh - 2.0f, w - 4.0f, 2.0f));
        }
        // la réduction de la bande, en grand, et son nom
        g.setColour (gr[b] > 0.1f ? juce::Colours::white : juce::Colour (0xff7d6a6e));
        g.setFont (ui::font (ui::Face::display, 20.0f, 0.04f));
        g.drawText ((gr[b] >= 0.05f ? fr ("−") : juce::String()) + juce::String (gr[b] >= 0.05f ? gr[b] : 0.0f, 1) + " dB", R (x, 56.0f, w, 28.0f), juce::Justification::centred, false);
        g.setColour (on ? cBone : juce::Colour (0xffa8939a));
        g.setFont (ui::font (ui::Face::mono, 11.0f, 0.12f));
        g.drawText (params::bandNames[b], R (x, 312.0f, w, 18.0f), juce::Justification::centred, false);
        // le niveau de la bande
        const float ly = yd (juce::jlimit (-60.0f, 0.0f, lv[b]));
        g.setColour (juce::Colour (244, 236, 236).withAlpha (0.75f));
        g.fillRoundedRectangle (R (x + w * 0.5f - 11.0f, ly, 22.0f, std::max (0.0f, 306.0f - ly)), 5.0f);
        // le seuil
        const float ty = yd (get (params::thresh[b]));
        juce::Path tl; tl.startNewSubPath (x + 4.0f, ty); tl.lineTo (x + w - 4.0f, ty);
        g.setColour (cPink);
        if (on) g.strokePath (tl, juce::PathStrokeType (2.5f)); else dashed (g, tl, 2.5f, 6.0f, 6.0f);
        const auto dot = R (16.0f, 16.0f).withCentre ({ x + w - 22.0f, ty });
        g.setColour (cEmber);
        g.fillEllipse (dot);
        g.setColour (juce::Colours::white);
        g.drawEllipse (dot, 2.0f);
    }
    // les coupures : un trait et sa poignée blanche
    for (int i = 1; i <= 3; ++i)
    {
        const float x = xs[(size_t) i];
        g.setColour (cBone.withAlpha (0.6f));
        g.drawLine (x, 0.0f, x, 360.0f, 2.0f);
        const auto pill = R (14.0f, 32.0f).withCentre ({ x, 180.0f });
        g.setColour (cBone.withAlpha (0.35f));
        g.fillRoundedRectangle (pill.expanded (4.0f), 9.0f);
        g.setColour (cBone);
        g.fillRoundedRectangle (pill, 7.0f);
    }
    juce::ignoreUnused (W);
}

//==============================================================================
SoloEditor::SoloEditor (SoloProcessor& proc)
    : AudioProcessorEditor (proc), processor (proc),
      bands (p (params::band), params::bandNames),
      attack (p (params::attack), "ATTACK", knobLook), release (p (params::release), "RELEASE", knobLook),
      output (p (params::output), "OUTPUT", knobLook, true),
      screen (proc),
      oversampling (p (params::oversampling), { "OFF", "2x", "4x", "8x" }),
      mix (p (params::mix), "MIX", knobLook),
      bar (proc.presets, proc.apvts, "MULTI-B", {}, baseWidth, baseWidth)
{
    onirique::look::load();
    setLookAndFeel (&menuLook);
    bar.onThemeChanged = [this]
    {
        renderBackground();
        std::function<void (juce::Component&)> all = [&all] (juce::Component& k) { k.repaint(); for (auto* ch : k.getChildren()) all (*ch); };
        all (*this);
    };
    {
        int size = 0;
        if (const char* data = BinaryData::getNamedResource ("logo_png", size))
            logo = juce::ImageFileFormat::loadFrom (data, (size_t) size);
    }
    for (int b = 0; b < 4; ++b)
    {
        auto* s = solos.add (new ui::Switch (p (params::solo[b]), "SOLO"));
        s->setTooltip (fr ("SOLO : n'entendre que cette bande, pour la régler à l'oreille."));
        addChildComponent (s);
        auto* t = thresholds.add (new ui::Knob (p (params::thresh[b]), "THRESHOLD", knobLook));
        t->setTip (fr ("THRESHOLD : au-dessus de ce niveau, la bande est compressée (douce, optique). Tu peux aussi monter ou descendre la ligne dans l'écran."));
        addChildComponent (t);
        auto* gk = gains.add (new ui::Knob (p (params::gain[b]), "GAIN", knobLook, true));
        gk->setTip (fr ("GAIN : le niveau de la bande après compression (rattrapage, ou égalisation dynamique)."));
        addChildComponent (gk);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*> { &bands, &attack, &release, &output, &screen, &oversampling, &mix })
        addAndMakeVisible (c);
    bands.setTooltip (fr ("La bande dont tu règles THRESHOLD, GAIN et SOLO. Un clic dans l'écran la choisit aussi."));
    attack.setTip (fr ("ATTACK : la vitesse à laquelle la compression prend, pour les quatre bandes (les graves un peu plus lentes, les aigus un peu plus rapides)."));
    release.setTip (fr ("RELEASE : la vitesse à laquelle elle relâche ; une phrase longtemps compressée relâche plus doucement, comme une cellule optique."));
    output.setTip (fr ("OUTPUT : le niveau de sortie."));
    oversampling.setTooltip (fr ("OVERSAMPLING : le multibande tourne 2, 4 ou 8 fois plus vite. La latence est déclarée au DAW."));
    mix.setTip (fr ("MIX : le son direct mêlé au son compressé (compression parallèle), en phase à toutes les valeurs."));
    p (params::band).addListener (this);

    addAndMakeVisible (bar);
    bar.setBrand (300, [this] (juce::Graphics& g, juce::Rectangle<float> area) { paintTitle (g, area); });
    addMouseListener (this, true);

#if SOLO_LICENCE
    licenseOverlay = std::make_unique<onirique::license::Overlay> (pluginName, processor.license);
    addAndMakeVisible (*licenseOverlay);
   #if ONIRIQUE_UI_TEST
    if (juce::SystemStats::getEnvironmentVariable ("ONIRIQUE_UI_TEST", {}).contains ("nolicense"))
        licenseOverlay->setVisible (false);
   #endif
#endif

    auto heightFor = [] (int w) { return juce::roundToInt ((float) w * (float) baseHeight / (float) baseWidth); };
    const int minW = juce::roundToInt (baseWidth * 0.6f), maxW = baseWidth * 2;
    const auto size = onirique::window::openingSize (processor.apvts.state, pluginName, { baseWidth, heightFor (baseWidth) },
                                                     { minW, heightFor (minW) }, { maxW, heightFor (maxW) });
    setResizable (true, true);
    setResizeLimits (minW, heightFor (minW), maxW, heightFor (maxW));
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
    setSize (size.x, heightFor (size.x));
    sizeReady = true;
    onirique::window::remember (processor.apvts.state, getWidth(), getHeight());
    showBand();
    startTimerHz (60);

    if (auto* png = std::getenv ("ONIRIQUE_UI_PNG"))
    {
        const juce::String path (png);
        juce::Component::SafePointer<SoloEditor> safe (this);
        juce::Timer::callAfterDelay (2500, [safe, path]
        {
            if (safe == nullptr) return;
            juce::Image img (juce::Image::ARGB, safe->getWidth() * 2, safe->getHeight() * 2, true, juce::SoftwareImageType());
            { juce::Graphics g (img); g.addTransform (juce::AffineTransform::scale (2.0f)); safe->paintEntireComponent (g, true); }
            juce::File f (path); f.deleteFile();
            if (auto os = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (img, *os);
        });
    }
}

SoloEditor::~SoloEditor()
{
    stopTimer();
    p (params::band).removeListener (this);
    juce::PopupMenu::dismissAllActiveMenus();
    removeMouseListener (this);
    setLookAndFeel (nullptr);
    onirique::window::rememberOnThisComputer (pluginName, getWidth(), getHeight());
}

// la bande choisie : ses THRESHOLD, GAIN et SOLO à l'écran, ceux des autres cachés
void SoloEditor::showBand()
{
    const int b = juce::jlimit (0, 3, juce::roundToInt (p (params::band).convertFrom0to1 (p (params::band).getValue())));
    if (b == bandShown) return;
    bandShown = b;
    for (int i = 0; i < 4; ++i)
    {
        solos[i]->setVisible (i == b);
        thresholds[i]->setVisible (i == b);
        gains[i]->setVisible (i == b);
    }
    repaint (layout::face.transformedBy (juce::AffineTransform::scale (scale())).toNearestInt());
}

void SoloEditor::timerCallback()
{
    if (onirique::look::changedSince (themeSeen) && bar.onThemeChanged) bar.onThemeChanged();
    if (bandDirty.exchange (false)) showBand();
    screen.tick();
    // la réduction écrite dans la bande du bas (la plus forte des quatre bandes)
    const float gr = std::abs (processor.getReductionDb());
    if (std::abs (gr - grShown) > 0.05f) { grShown += 0.35f * (gr - grShown); repaint (juce::Rectangle<float> (layout::strip.getRight() - 260, layout::strip.getY(), 260, layout::strip.getHeight())
                                                                                     .transformedBy (juce::AffineTransform::scale (scale())).toNearestInt()); }
    // les coupures écrites au-dessus de l'écran
    juce::String xs;
    for (int i = 0; i < 3; ++i) xs << processor.apvts.getRawParameterValue (params::xover[i])->load() << "|";
    if (xs != lastXover) { lastXover = xs; repaint (layout::xoverR.transformedBy (juce::AffineTransform::scale (scale())).toNearestInt()); }
}

//==============================================================================
void SoloEditor::resized()
{
    const float s = scale();
    auto place = [s] (juce::Component& c, R r) { c.setBounds (R (r.getX() * s, r.getY() * s, r.getWidth() * s, r.getHeight() * s).toNearestInt()); };
    auto knob = [&] (ui::Knob& k, juce::Point<float> c, juce::Point<float> sz) { place (k, R (sz.x, sz.y).withCentre (c)); k.setScale (s); };

    place (bands, layout::tabs); bands.setScale (s);
    for (auto* so : solos) { place (*so, layout::soloR); so->setScale (s); }
    place (screen, layout::screenR);
    const juce::Point<float> ks { 150, 148 };
    for (auto* t : thresholds) knob (*t, { layout::knobX[0], layout::knobY }, ks);
    for (auto* gk : gains) knob (*gk, { layout::knobX[1], layout::knobY }, ks);
    knob (attack, { layout::knobX[2], layout::knobY }, ks);
    knob (release, { layout::knobX[3], layout::knobY }, ks);
    knob (output, { layout::knobX[4], layout::knobY }, ks);
    // la bande du bas : OVERSAMPLING, MIX ; la réduction à droite (dessinée)
    place (oversampling, R (layout::strip.getX() + 170, layout::strip.getCentreY() - 15, 260, 30)); oversampling.setScale (s);
    knob (mix, { layout::strip.getX() + 620, layout::strip.getCentreY() - 2 }, { 150, 66 });

#if SOLO_LICENCE
    const int pillW = licenseOverlay != nullptr ? licenseOverlay->pillWidth() : 0;
#else
    const int pillW = 0;
#endif
    bar.setPillWidth (pillW);
    bar.place (s, getLocalBounds());
#if SOLO_LICENCE
    if (licenseOverlay != nullptr)
        licenseOverlay->fit (getLocalBounds(), s, bar.getPillArea(), juce::Justification::centredRight);
#endif
    renderBackground();
    if (sizeReady) onirique::window::remember (processor.apvts.state, getWidth(), getHeight());
}

void SoloEditor::renderBackground()
{
    const float k = juce::jmax (1.0f, (float) juce::Component::getApproximateScaleFactorForComponent (this));
    background = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * k)),
                              juce::jmax (1, juce::roundToInt ((float) getHeight() * k)), true);
    juce::Graphics g (background);
    g.drawImageAt (onirique::da::backdrop (background.getWidth(), background.getHeight(), scale() * k), 0, 0);
    g.addTransform (juce::AffineTransform::scale (scale() * k));
    using namespace ui;

    // ---- la façade : métal sombre brossé, liseré braise, oreilles de rack vissées (comme F76)
    const auto f = layout::face;
    onirique::da::softGlowRect (g, f, 18.0f, juce::Colours::black.withAlpha (0.6f), 26.0f, 10.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff221b1d), 0.0f, f.getY(), juce::Colour (0xff0f0b0c), 0.0f, f.getBottom(), false));
    g.fillRoundedRectangle (f, 18.0f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path round; round.addRoundedRectangle (f, 18.0f);   // les stries suivent l'arrondi de la façade
        g.reduceClipRegion (round);
        juce::Random rnd (4004);
        for (float y = f.getY() + 1.5f; y < f.getBottom(); y += 2.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.008f + 0.016f * rnd.nextFloat()));
            g.drawHorizontalLine (juce::roundToInt (y), f.getX(), f.getRight());
        }
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.05f), 0.0f, f.getY(), juce::Colours::white.withAlpha (0.0f), 0.0f, f.getY() + 90.0f, false));
        g.fillRect (f.withHeight (90.0f));
    }
    g.setColour (accent.withAlpha (0.45f));
    g.drawRoundedRectangle (f.reduced (0.5f), 18.0f, 1.2f);
    for (const auto& ear : { R (f.getX(), f.getY(), 44, f.getHeight()), R (f.getRight() - 44, f.getY(), 44, f.getHeight()) })
    {
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.fillRoundedRectangle (ear.reduced (6, 10), 10.0f);
        for (float yy : { ear.getY() + 34.0f, ear.getBottom() - 34.0f })
        {
            const auto sc = R (16, 16).withCentre ({ ear.getCentreX(), yy });
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff57494d), sc.getX(), sc.getY(), juce::Colour (0xff181314), sc.getRight(), sc.getBottom(), false));
            g.fillEllipse (sc);
            g.setColour (juce::Colours::black.withAlpha (0.65f));
            g.drawLine (sc.getX() + 4, sc.getCentreY() - 2, sc.getRight() - 4, sc.getCentreY() + 2, 1.6f);
        }
    }
    // le cadre de l'écran
    {
        const auto sr = layout::screenR;
        onirique::da::softGlowRect (g, sr, 12.0f, juce::Colours::black.withAlpha (0.55f), 14.0f, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawRoundedRectangle (sr.expanded (1.5f), 13.0f, 1.0f);
    }
    // les séparations des potards
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    for (int i = 0; i < 4; ++i)
    {
        const float x = (layout::knobX[i] + layout::knobX[i + 1]) * 0.5f;
        g.fillRect (x, layout::knobY - 62.0f, 1.0f, 124.0f);
    }

    // ---- la bande du bas (verre) : OVERSAMPLING, MIX ; la réduction (dessinée en direct)
    onirique::da::glass (g, layout::strip, 16.0f, 1.0f);
    text (g, "OVERSAMPLING", R (layout::strip.getX() + 24, layout::strip.getY(), 140, layout::strip.getHeight()), font (Face::display, 10.0f, 0.16f), bone,
          juce::Justification::centredLeft);
}

void SoloEditor::paintTitle (juce::Graphics& g, juce::Rectangle<float> area) const
{
    using namespace ui;
    const float cy = 25.0f;
    float x = area.getX();
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    if (logo.isValid()) g.drawImage (logo, R (x, cy - 13, 28, 26), juce::RectanglePlacement::centred);
    x += 38;
    text (g, "ONIRIQUE", R (x, cy - 16, 120, 14), font (Face::display, 11.0f, 0.14f), bone.withAlpha (0.75f), juce::Justification::centredLeft);
    const juce::String name = "MULTI-B";
    text (g, name, R (x - 1, cy - 4, 160, 22), font (Face::display, 20.0f, 0.1f), accent, juce::Justification::centredLeft);
    const float w = juce::GlyphArrangement::getStringWidth (font (Face::display, 20.0f, 0.1f), name);
    text (g, "4-BAND OPTICAL", R (x + w + 10, cy + 1, 160, 14), font (Face::body, 8.5f, 0.14f), dim, juce::Justification::centredLeft);
}

void SoloEditor::paint (juce::Graphics& g)
{
    if (background.isValid()) g.drawImage (background, getLocalBounds().toFloat());
    else g.fillAll (ui::ink);
    using namespace ui;
    g.addTransform (juce::AffineTransform::scale (scale()));
    // les coupures, au-dessus de l'écran à droite
    {
        juce::String t;
        for (int i = 0; i < 3; ++i) t << (i > 0 ? "  /  " : "") << hzText (processor.apvts.getRawParameterValue (params::xover[i])->load());
        text (g, fr ("COUPURES  ") + t, layout::xoverR, font (Face::mono, 10.5f, 0.06f), haze, juce::Justification::centredRight);
    }
    // la réduction de gain, à droite de la bande du bas
    const auto st = layout::strip;
    const R box (st.getRight() - 250, st.getY() + 14, 226, st.getHeight() - 28);
    text (g, fr ("RÉDUCTION"), box.withHeight (16), font (Face::display, 10.0f, 0.16f), bone, juce::Justification::centredLeft);
    text (g, (grShown > 0.05f ? "-" : "") + juce::String (grShown, 1) + " dB", box.withHeight (16), font (Face::mono, 12.0f), bone, juce::Justification::centredRight);
    const R track (box.getX(), box.getBottom() - 10, box.getWidth(), 8);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRoundedRectangle (track, 4.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (track.withWidth (std::max (8.0f, track.getWidth() * juce::jlimit (0.0f, 1.0f, grShown / 20.0f))), 4.0f);
}
