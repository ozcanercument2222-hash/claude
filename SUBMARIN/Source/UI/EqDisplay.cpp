#include "UI/EqDisplay.h"
#include "UI/Widgets.h"
#include "Parameters.h"

#include <cmath>

namespace sbm::ui
{
namespace
{
    constexpr float kLogMin = 1.30103f;           // log10 (20)
    constexpr float kLogMax = 4.30103f;           // log10 (20000)
    constexpr float kColumn = 2.0f;               // analyzer resolution, px
    constexpr float kAnalyzerTopDb = 0.0f, kAnalyzerBottomDb = -90.0f;
    constexpr float kAnalyzerTopY = 58.0f;
    constexpr float kFallDbPerFrame = 1.2f;       // 36 dB/s at 30 Hz
    constexpr float kSlopeDbPerOct = 4.5f;

    const char* const kShapeNames[] = { "Low Shelf", "Bell", "Bell", "Bell", "High Shelf" };
}

float EqDisplay::xForFreq (float hz)
{
    const float t = (std::log10 (std::max (1.0f, hz)) - kLogMin) / (kLogMax - kLogMin);
    return kPlotLeft + t * (kPlotRight - kPlotLeft);
}

float EqDisplay::freqForX (float x)
{
    const float t = (x - kPlotLeft) / (kPlotRight - kPlotLeft);
    return std::pow (10.0f, kLogMin + t * (kLogMax - kLogMin));
}

//==============================================================================
/** The static layer (panel, grid, labels), cached as an image. */
class EqDisplay::Grid final : public juce::Component
{
public:
    Grid()
    {
        setInterceptsMouseClicks (false, false);
        setBufferedToImage (true);
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float r = 9.0f;
        juce::ColourGradient bg (col::displayTop, 0.0f, 0.0f, col::displayBot, 0.0f, b.getBottom(), false);
        bg.addColour (0.55, juce::Colour (0xff020a1f));
        g.setGradientFill (bg);
        g.fillRoundedRectangle (b, r);
        // a soft blue haze along the bottom, as in the mockup
        juce::ColourGradient haze (col::accentDeep.withAlpha (0.20f), b.getCentreX(), b.getBottom() + 40.0f,
                                   col::accentDeep.withAlpha (0.0f), b.getCentreX(), b.getBottom() - 170.0f, true);
        g.setGradientFill (haze);
        g.fillRoundedRectangle (b, r);

        // grid
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (juce::Rectangle<int> ((int) kPlotLeft, (int) kPlotTop, (int) (kPlotRight - kPlotLeft) + 1, (int) (kPlotBottom - kPlotTop)));
        for (float decade : { 10.0f, 100.0f, 1000.0f, 10000.0f })
            for (int m = 1; m <= 9; ++m)
            {
                const float f = decade * (float) m;
                if (f < 20.0f || f > 20000.0f)
                    continue;
                // decades strongest, the labelled steps (2, 5) normal, the rest barely there, as in the mockup
                const bool major = m == 1, labelled = m == 2 || m == 5;
                g.setColour (major ? col::gridMajor : (labelled ? col::gridFaint : col::gridFaint.withMultipliedAlpha (0.45f)));
                g.fillRect (juce::Rectangle<float> (std::round (xForFreq (f)), kPlotTop, 1.0f, kPlotBottom - kPlotTop));
            }
        for (float db : { -12.0f, -6.0f, 6.0f, 12.0f })
        {
            g.setColour (col::gridFaint);
            g.fillRect (juce::Rectangle<float> (kPlotLeft, std::round (yForDb (db)), kPlotRight - kPlotLeft, 1.0f));
        }
        g.setColour (col::zeroLine);
        g.fillRect (juce::Rectangle<float> (kPlotLeft, std::round (yForDb (0.0f)), kPlotRight - kPlotLeft, 1.0f));
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        // labels: frequency along the bottom, EQ gain on the right
        const std::pair<float, const char*> freqs[] = { { 20.0f, "20 Hz" }, { 50.0f, "50 Hz" }, { 100.0f, "100 Hz" }, { 200.0f, "200 Hz" },
                                                        { 500.0f, "500 Hz" }, { 1000.0f, "1 kHz" }, { 2000.0f, "2 kHz" },
                                                        { 5000.0f, "5 kHz" }, { 10000.0f, "10 kHz" }, { 20000.0f, "20 kHz" } };
        g.setFont (font (11.5f));
        g.setColour (col::textSoft);
        for (const auto& [f, text] : freqs)
        {
            const float x = xForFreq (f);
            auto area = juce::Rectangle<float> (x - 40.0f, kFreqLabelY - 8.0f, 80.0f, 16.0f);
            auto just = juce::Justification::centred;
            if (f <= 20.0f)
            {
                area = area.withX (x - 2.0f);
                just = juce::Justification::centredLeft;
            }
            else if (f >= 20000.0f)
            {
                area = area.withRightX (x + 6.0f);
                just = juce::Justification::centredRight;
            }
            g.drawText (text, area, just, false);
        }
        g.setFont (font (12.0f));
        for (int db : { 12, 6, 0, -6, -12 })
        {
            const auto text = db > 0 ? "+" + juce::String (db) : (db < 0 ? juce::String::charToString (0x2212) + juce::String (-db) : juce::String ("0"));
            g.drawText (text, juce::Rectangle<float> (b.getRight() - 52.0f, yForDb ((float) db) - 8.0f, 40.0f, 16.0f),
                        juce::Justification::centredRight, false);
        }
        g.setColour (col::edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 9.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        g.drawLine (12.0f, 1.0f, b.getRight() - 12.0f, 1.0f, 1.0f);
    }
};

//==============================================================================
EqDisplay::EqDisplay (juce::AudioProcessorValueTreeState& s, SoundManager& sm, dsp::AnalyzerFifo& f)
    : state (s), sounds (sm), fifo (f), grid (std::make_unique<Grid>())
{
    addAndMakeVisible (*grid);
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        bands[(size_t) b].freq = state.getParameter (ids::bandFreq (b).getParamID());
        bands[(size_t) b].gain = state.getParameter (ids::bandGain (b).getParamID());
        bands[(size_t) b].q = state.getParameter (ids::bandQ (b).getParamID());
    }
    place = state.getParameter (ids::eqPlace.getParamID());
    lastValues.fill (-1.0e9f);
    setTitle ("EQ");
}

EqDisplay::~EqDisplay()
{
    fifo.active.store (false);
}

void EqDisplay::resized()
{
    grid->setBounds (getLocalBounds());
    levels.assign ((size_t) ((kPlotRight - kPlotLeft) / kColumn) + 2, kAnalyzerBottomDb - 30.0f);
    curveDirty = true;
}

float EqDisplay::bandFreq (int b) const { auto* p = bands[(size_t) b].freq; return p->convertFrom0to1 (p->getValue()); }
float EqDisplay::bandGain (int b) const { auto* p = bands[(size_t) b].gain; return p->convertFrom0to1 (p->getValue()); }
float EqDisplay::bandQ (int b) const    { auto* p = bands[(size_t) b].q; return p->convertFrom0to1 (p->getValue()); }

juce::Point<float> EqDisplay::nodePos (int b) const
{
    return { xForFreq (bandFreq (b)), yForDb (bandGain (b)) };
}

int EqDisplay::nodeAt (juce::Point<float> pos) const
{
    int best = -1;
    float bestDist = 13.0f;
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        const float d = nodePos (b).getDistanceFrom (pos);
        if (d < bestDist)
        {
            bestDist = d;
            best = b;
        }
    }
    return best;
}

juce::String EqDisplay::bandText (int b) const
{
    return formatFreq (bandFreq (b)) + "   " + formatDb (bandGain (b)) + "   Q " + formatQ (bandQ (b));
}

//==============================================================================
void EqDisplay::refresh (double sampleRate, bool analyzerOn)
{
    // curve: rebuilt only when a band (or the sample rate) changed
    std::array<float, dsp::kNumBands * 3 + 1> v {};
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        v[(size_t) (b * 3)] = bands[(size_t) b].freq->getValue();
        v[(size_t) (b * 3 + 1)] = bands[(size_t) b].gain->getValue();
        v[(size_t) (b * 3 + 2)] = bands[(size_t) b].q->getValue();
    }
    v.back() = place->getValue();
    bool changed = curveDirty || v != lastValues || ! juce::exactlyEqual (sampleRate, curveRate);
    if (changed)
    {
        lastValues = v;
        curveRate = sampleRate;
        rebuildCurve();
    }

    if (analyzerOn != analyzerVisible)
    {
        analyzerVisible = analyzerOn;
        fifo.active.store (analyzerOn);
        if (! analyzerOn)
        {
            fifo.clear();
            hasSpectrum = false;
        }
        changed = true;
    }
    if (analyzerOn)
    {
        updateAnalyzer (sampleRate);
        changed = true;
    }
    if (changed)
        repaint();
}

void EqDisplay::rebuildCurve()
{
    curveDirty = false;
    const double fs = curveRate > 0.0 ? curveRate : 48000.0;
    std::array<dsp::Biquad, dsp::kNumBands> coeffs;
    for (int b = 0; b < dsp::kNumBands; ++b)
        coeffs[(size_t) b] = dsp::Biquad::design (dsp::bandShape (b), bandFreq (b), bandGain (b), bandQ (b), fs);

    curve.clear();
    for (float x = kPlotLeft; x <= kPlotRight + 0.01f; x += 1.0f)
    {
        const double f = freqForX (x);
        double db = 0.0;
        for (const auto& c : coeffs)
            db += c.magnitudeDb (f, fs);
        const float y = juce::jlimit (kPlotTop - 6.0f, kPlotBottom + 6.0f, yForDb ((float) db));
        if (x <= kPlotLeft)
            curve.startNewSubPath (x, y);
        else
            curve.lineTo (x, y);
    }
    curveFill = curve;
    curveFill.lineTo (kPlotRight, kZeroY);
    curveFill.lineTo (kPlotLeft, kZeroY);
    curveFill.closeSubPath();
}

void EqDisplay::updateAnalyzer (double sampleRate)
{
    const double fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int order = 12 + (fs > 60000.0 ? 1 : 0) + (fs > 120000.0 ? 1 : 0);
    if (order != fftOrder)
    {
        fftOrder = order;
        fftSize = 1 << order;
        fft = std::make_unique<juce::dsp::FFT> (order);
        history.assign ((size_t) fftSize, 0.0f);
        fftData.assign ((size_t) fftSize * 2, 0.0f);
        window.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) fftSize);
        historyWrite = 0;
    }

    // newest samples into the history ring
    float block[2048];
    int received = 0;
    for (;;)
    {
        const int n = fifo.pull (block, 2048);
        if (n <= 0)
            break;
        received += n;
        for (int i = 0; i < n; ++i)
        {
            history[(size_t) historyWrite] = block[i];
            historyWrite = (historyWrite + 1) % fftSize;
        }
    }

    std::vector<float> fresh (levels.size(), kAnalyzerBottomDb - 30.0f);
    if (received > 0)
    {
        for (int i = 0; i < fftSize; ++i)
            fftData[(size_t) i] = history[(size_t) ((historyWrite + i) % fftSize)] * window[(size_t) i];
        std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform (fftData.data(), true);

        const float binHz = (float) (fs / fftSize);
        const float norm = 4.0f / (float) fftSize;            // a full-scale sine reads 0 dB
        const int maxBin = fftSize / 2 - 1;
        const auto binDb = [&] (float bin)
        {
            const int k = juce::jlimit (1, maxBin - 1, (int) bin);
            const float frac = juce::jlimit (0.0f, 1.0f, bin - (float) k);
            const float m = fftData[(size_t) k] + frac * (fftData[(size_t) k + 1] - fftData[(size_t) k]);
            return 20.0f * std::log10 (std::max (1.0e-9f, m * norm));
        };
        for (size_t c = 0; c < fresh.size(); ++c)
        {
            const float x = kPlotLeft + kColumn * (float) c;
            const float f0 = freqForX (x - kColumn * 0.5f), f1 = freqForX (x + kColumn * 0.5f);
            const float b0 = f0 / binHz, b1 = f1 / binHz;
            float db;
            if (b1 - b0 < 1.0f)
                db = binDb (0.5f * (b0 + b1));
            else
            {
                float m = 0.0f;
                for (int k = std::max (1, (int) b0); k <= std::min (maxBin, (int) std::ceil (b1)); ++k)
                    m = std::max (m, fftData[(size_t) k]);
                db = 20.0f * std::log10 (std::max (1.0e-9f, m * norm));
            }
            const float fc = std::sqrt (f0 * f1);
            fresh[c] = db + kSlopeDbPerOct * std::log2 (std::max (1.0f, fc) / 1000.0f);
        }
    }

    bool any = false;
    for (size_t c = 0; c < levels.size(); ++c)
    {
        levels[c] = std::max (fresh[c], levels[c] - kFallDbPerFrame);
        any = any || levels[c] > kAnalyzerBottomDb;
    }
    hasSpectrum = any;
    if (! any)
        return;

    // light smoothing across columns, then the path
    std::vector<float> smooth (levels.size());
    for (size_t c = 0; c < levels.size(); ++c)
    {
        const float l = levels[c > 0 ? c - 1 : c], r = levels[c + 1 < levels.size() ? c + 1 : c];
        smooth[c] = 0.25f * l + 0.5f * levels[c] + 0.25f * r;
    }
    const auto yFor = [] (float db)
    {
        const float t = (db - kAnalyzerBottomDb) / (kAnalyzerTopDb - kAnalyzerBottomDb);
        return juce::jlimit (kAnalyzerTopY, kPlotBottom, kPlotBottom - t * (kPlotBottom - kAnalyzerTopY));
    };
    spectrum.clear();
    spectrum.startNewSubPath (kPlotLeft, kPlotBottom);
    for (size_t c = 0; c < smooth.size(); ++c)
        spectrum.lineTo (std::min (kPlotRight, kPlotLeft + kColumn * (float) c), yFor (smooth[c]));
    spectrum.lineTo (kPlotRight, kPlotBottom);
    spectrum.closeSubPath();
}

//==============================================================================
void EqDisplay::paintOverChildren (juce::Graphics& g)
{
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (juce::Rectangle<int> ((int) kPlotLeft, (int) kPlotTop - 6, (int) (kPlotRight - kPlotLeft) + 1, (int) (kPlotBottom - kPlotTop) + 6));

        // analyzer
        if (analyzerVisible && hasSpectrum)
        {
            juce::ColourGradient fill (juce::Colour (0xff0b55e8).withAlpha (0.55f), 0.0f, kAnalyzerTopY,
                                       juce::Colour (0xff04205a).withAlpha (0.20f), 0.0f, kPlotBottom, false);
            g.setGradientFill (fill);
            g.fillPath (spectrum);
            g.setColour (juce::Colour (0xff2a7dff).withAlpha (0.55f));
            g.strokePath (spectrum, juce::PathStrokeType (1.0f));
        }

        // EQ curve: a faint fill to the 0 dB line, then the glowing line
        const bool off = juce::roundToInt (place->convertFrom0to1 (place->getValue())) == 2;
        const float alpha = off ? 0.35f : 1.0f;
        g.setColour (col::accent.withAlpha (0.10f * alpha));
        g.fillPath (curveFill);
        strokeWithGlow (g, curve, 2.4f, col::accentHot.withAlpha (alpha), col::accent, off ? 0.3f : 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f * alpha));
        g.strokePath (curve, juce::PathStrokeType (0.8f));
    }

    // nodes
    const bool off = juce::roundToInt (place->convertFrom0to1 (place->getValue())) == 2;
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        const auto p = nodePos (b);
        const bool hot = b == hoverNode || b == dragNode;
        const float r = hot ? 8.0f : 6.8f;
        const float a = off ? 0.45f : 1.0f;
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (col::accent.withAlpha (0.10f * (float) (4 - k) * a));
            g.fillEllipse (juce::Rectangle<float> (2.0f * (r + 2.2f * (float) k), 2.0f * (r + 2.2f * (float) k)).withCentre (p));
        }
        g.setColour (juce::Colour (0xff0a6cf5).withAlpha (a));
        g.fillEllipse (juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (p));
        g.setColour (col::nodeRing.withAlpha (a));
        g.drawEllipse (juce::Rectangle<float> (2.0f * r - 2.0f, 2.0f * r - 2.0f).withCentre (p), 2.0f);
    }

    // the values of the node under the mouse
    const int shown = dragNode >= 0 ? dragNode : hoverNode;
    if (shown >= 0)
    {
        const auto p = nodePos (shown);
        const auto text = bandText (shown);
        const auto f = font (12.5f);
        const float w = juce::GlyphArrangement::getStringWidth (f, text) + 20.0f;
        auto tag = juce::Rectangle<float> (w, 24.0f).withCentre ({ p.x, p.y - 26.0f });
        if (tag.getY() < 4.0f)
            tag = tag.withY (p.y + 16.0f);
        tag = tag.withX (juce::jlimit (kPlotLeft, kPlotRight - w, tag.getX()));
        g.setColour (juce::Colour (0xf0050c1e));
        g.fillRoundedRectangle (tag, 6.0f);
        g.setColour (col::wellEdge.brighter (0.3f));
        g.drawRoundedRectangle (tag.reduced (0.5f), 6.0f, 1.0f);
        g.setFont (f);
        g.setColour (col::text);
        g.drawText (text, tag, juce::Justification::centred, false);
        g.setFont (font (11.0f));
        g.setColour (col::textDim);
        g.drawText (kShapeNames[shown], tag.translated (0.0f, -17.0f).withHeight (14.0f), juce::Justification::centred, false);
    }
}

//==============================================================================
void EqDisplay::mouseMove (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n != hoverNode)
    {
        hoverNode = n;
        setMouseCursor (n >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void EqDisplay::mouseExit (const juce::MouseEvent&)
{
    if (hoverNode >= 0 && dragNode < 0)
    {
        hoverNode = -1;
        repaint();
    }
}

void EqDisplay::mouseDown (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n < 0)
        return;
    if (e.mods.isPopupMenu())
    {
        showBandMenu (n);
        return;
    }
    sounds.checkpoint();
    dragNode = n;
    dragStart = e.position;
    dragFreq0 = bandFreq (n);
    dragGain0 = bandGain (n);
    bands[(size_t) n].freq->beginChangeGesture();
    bands[(size_t) n].gain->beginChangeGesture();
    repaint();
}

void EqDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragNode < 0)
        return;
    const float scale = e.mods.isShiftDown() ? 0.15f : 1.0f;
    const auto d = (e.position - dragStart) * scale;
    const float x = xForFreq (dragFreq0) + d.x;
    const float f = juce::jlimit (kMinFreq, kMaxFreq, freqForX (x));
    const float gdb = juce::jlimit (-kBandGainRange, kBandGainRange, dragGain0 - d.y / kPxPerDb);
    auto& bp = bands[(size_t) dragNode];
    bp.freq->setValueNotifyingHost (bp.freq->convertTo0to1 (f));
    bp.gain->setValueNotifyingHost (bp.gain->convertTo0to1 (gdb));
    repaint();
}

void EqDisplay::mouseUp (const juce::MouseEvent&)
{
    if (dragNode < 0)
        return;
    bands[(size_t) dragNode].freq->endChangeGesture();
    bands[(size_t) dragNode].gain->endChangeGesture();
    dragNode = -1;
    repaint();
}

void EqDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n >= 0)
        resetBand (n);
}

void EqDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int n = nodeAt (e.position);
    if (n < 0)
        return;
    const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    if (std::abs (d) < 1.0e-4f)
        return;
    sounds.checkpoint ("eqQ" + juce::String (n));
    const float q = juce::jlimit (kMinQ, kMaxQ, bandQ (n) * std::pow (2.0f, d * (w.isReversed ? -0.6f : 0.6f)));
    setParameter (*bands[(size_t) n].q, q);
    repaint();
}

void EqDisplay::resetBand (int b)
{
    sounds.checkpoint();
    setParameter (*bands[(size_t) b].freq, kBandFreq[b]);
    setParameter (*bands[(size_t) b].gain, 0.0f);
    setParameter (*bands[(size_t) b].q, kBandQ[b]);
    repaint();
}

void EqDisplay::resetEq()
{
    sounds.checkpoint();
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        setParameter (*bands[(size_t) b].freq, kBandFreq[b]);
        setParameter (*bands[(size_t) b].gain, 0.0f);
        setParameter (*bands[(size_t) b].q, kBandQ[b]);
    }
    repaint();
}

void EqDisplay::showBandMenu (int b)
{
    juce::PopupMenu menu, qMenu;
    menu.addSectionHeader (juce::String ("Band ") + juce::String (b + 1) + " (" + kShapeNames[b] + "): " + bandText (b));
    juce::Component::SafePointer<EqDisplay> self (this);
    const auto enter = [self, b] (juce::RangedAudioParameter* p)
    {
        return [self, p]
        {
            if (self != nullptr)
            {
                const auto node = self->nodePos (0);
                juce::ignoreUnused (node);
                editParameterText (*self, *p, juce::Rectangle<int> (0, 0, self->getWidth(), 60).withCentre (self->getLocalBounds().getCentre()), self->sounds);
            }
        };
    };
    menu.addItem ("Enter frequency...", enter (bands[(size_t) b].freq));
    menu.addItem ("Enter gain...", enter (bands[(size_t) b].gain));
    menu.addItem ("Enter Q...", enter (bands[(size_t) b].q));
    for (float q : { 0.5f, 0.71f, 1.0f, 2.0f, 4.0f })
        qMenu.addItem ("Q " + formatQ (q), true, std::abs (bandQ (b) - q) < 0.005f, [self, b, q]
        {
            if (self != nullptr)
            {
                self->sounds.checkpoint();
                setParameter (*self->bands[(size_t) b].q, q);
            }
        });
    menu.addSubMenu ("Width (Q)", qMenu);
    menu.addSeparator();
    menu.addItem ("Reset band", [self, b] { if (self != nullptr) self->resetBand (b); });
    menu.addItem ("Reset EQ (flat)", [self] { if (self != nullptr) self->resetEq(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (
        localAreaToGlobal (juce::Rectangle<float> (16.0f, 16.0f).withCentre (nodePos (b)).toNearestInt())));
}
}
