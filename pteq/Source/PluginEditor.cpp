#include "PluginEditor.h"

namespace
{
namespace col
{
// palette of the unit: dark grey-green "hammertone" panel, white silkscreen, black knobs, chrome rack handles,
// red pilot lamp
const juce::Colour panelTop { 0xff4a5452 }, panelBot { 0xff3a4341 }, ear { 0xff333b3a }, divider { 0xff2c3332 };
const juce::Colour silk { 0xffeeede6 }, dim { 0xffc9ccc6 }, hot { 0xfffff0b4 }, knobEdge { 0xff050505 };
const juce::Colour bar { 0xff23292a }, barBtn { 0xff343c3d }, barLine { 0xff151a1a }, lamp { 0xffe0382c };
const juce::Colour specBg { 0xff1a1f1f }, grid { 0xff2b3333 }, input { 0xff8fa8a2 }, output { 0xffe9eef0 }, curve { 0xfff3d98a };
} // namespace col

juce::Font uiFont (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

/** Letter-spaced text (section headers). */
void drawSpaced (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, float spacing, juce::Justification j)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (g.getCurrentFont(), t, 0.0f, 0.0f);
    float total = 0.0f;
    for (int i = 0; i < ga.getNumGlyphs(); ++i)
        total += ga.getGlyph (i).getRight() - ga.getGlyph (i).getLeft() + (i + 1 < ga.getNumGlyphs() ? spacing : 0.0f);
    float x = j.testFlags (juce::Justification::horizontallyCentred) ? r.getCentreX() - total / 2.0f : r.getX();
    const float y = r.getCentreY() + g.getCurrentFont().getAscent() / 2.0f - 1.0f;
    for (int i = 0; i < ga.getNumGlyphs(); ++i)
    {
        const auto& gl = ga.getGlyph (i);
        g.drawSingleLineText (juce::String::charToString (gl.getCharacter()), juce::roundToInt (x), juce::roundToInt (y));
        x += gl.getRight() - gl.getLeft() + spacing;
    }
}

float freqToNorm (double f) { return (float) (std::log (f / 20.0) / std::log (1000.0)); } // 20 Hz … 20 kHz
} // namespace

// ---------------------------------------------------------------- PteqLook
PteqLook::PteqLook()
{
    setColour (juce::TextButton::textColourOffId, col::dim);
    setColour (juce::TextButton::textColourOnId, col::bar);
}

void PteqLook::drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) {}

void PteqLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto fill = on ? col::silk.darker (0.05f) : (over ? col::barBtn.brighter (0.12f) : col::barBtn);
    g.setColour (down ? fill.brighter (0.1f) : fill);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (on ? col::silk : col::barLine);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
}

void PteqLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (b.getToggleState() ? col::bar : col::dim);
    g.setFont (uiFont (12.5f, true));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

void PteqLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    // toggle: a metal slot with a lever + a red "jewel" lamp, label on the right
    const bool on = b.getToggleState();
    const auto r = b.getLocalBounds().toFloat();
    const juce::Rectangle<float> slot (r.getX() + 2.0f, r.getCentreY() - 8.0f, 30.0f, 16.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (slot.translated (0.0f, 1.0f), 8.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d2124), slot.getX(), slot.getY(), juce::Colour (0xff3a4046), slot.getX(), slot.getBottom(), false));
    g.fillRoundedRectangle (slot, 8.0f);
    const float cx = on ? slot.getRight() - 8.0f : slot.getX() + 8.0f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f3f3), cx - 4.0f, slot.getY(), juce::Colour (0xff8d959b), cx + 4.0f, slot.getBottom(), false));
    g.fillEllipse (cx - 6.5f, slot.getCentreY() - 6.5f, 13.0f, 13.0f);
    g.setColour (over ? col::silk : juce::Colour (0xff15191c));
    g.drawEllipse (cx - 6.5f, slot.getCentreY() - 6.5f, 13.0f, 13.0f, 0.8f);
    const juce::Point<float> lc (slot.getRight() + 13.0f, slot.getCentreY()); // lamp
    g.setColour (juce::Colour (0xff20262a));
    g.fillEllipse (juce::Rectangle<float> (15.0f, 15.0f).withCentre (lc));
    if (on)
    {
        g.setColour (col::lamp.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (21.0f, 21.0f).withCentre (lc));
    }
    g.setGradientFill (juce::ColourGradient (on ? col::lamp.brighter (0.6f) : juce::Colour (0xff6b2a26), lc.x - 3.0f, lc.y - 4.0f,
                                             on ? col::lamp.darker (0.2f) : juce::Colour (0xff3a1714), lc.x + 4.0f, lc.y + 5.0f, true));
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (lc));
    g.setColour (col::silk);
    g.setFont (uiFont (13.0f, true));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (56.0f), juce::Justification::centredLeft);
}

// ---------------------------------------------------------------- PteqKnob
PteqKnob::PteqKnob (juce::RangedAudioParameter& p, juce::String l, Kind k, juce::StringArray t, float d)
    : kind (k), ticks (std::move (t)), label (std::move (l)), diameter (d), param (p), attach (p, *this)
{
    setSliderStyle (juce::Slider::RotaryVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    const int steps = juce::jmax (2, p.getNumSteps());
    if (kind == Kind::Selector)
    {
        const float span = juce::jmin (270.0f, 42.0f * (float) (steps - 1)) * juce::MathConstants<float>::pi / 180.0f;
        setRotaryParameters (-span / 2.0f, span / 2.0f, true);
        setMouseDragSensitivity (40 * (steps - 1));
    }
    else
    {
        setRotaryParameters (-2.356194f, 2.356194f, true);
        setMouseDragSensitivity (240);
    }
    setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
    setVelocityBasedMode (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (p.getName (64));
    setPopupMenuEnabled (false);
}

double PteqKnob::snapValue (double v, DragMode m)
{
    // centre detent (Drive, Output): near zero it is exactly 0, i.e. the stock behaviour
    if (kind == Kind::Bipolar && m != notDragging && std::abs (v) < 0.6)
        return 0.0;
    return v;
}

void PteqKnob::paint (juce::Graphics& g)
{
    const juce::Point<float> c ((float) getWidth() / 2.0f, diameter / 2.0f + 26.0f); // room on top for the scale labels
    const auto rp = getRotaryParameters();
    const float a0 = rp.startAngleRadians, a1 = rp.endAngleRadians;
    const float pos = (float) valueToProportionOfLength (getValue());
    const float ang = a0 + pos * (a1 - a0);
    const float R = diameter / 2.0f;

    // scale
    g.setColour (col::silk);
    const int nTicks = kind == Kind::Scale010 ? 11 : kind == Kind::Selector ? ticks.size() : 9;
    for (int i = 0; i < nTicks; ++i)
    {
        const float a = a0 + (a1 - a0) * (float) i / (float) juce::jmax (1, nTicks - 1);
        if (kind == Kind::Scale010) // the 0–10 scale has only numbers and a dot
        {
            g.fillEllipse (juce::Rectangle<float> (2.6f, 2.6f).withCentre (c.getPointOnCircumference (R + 5.0f, a)));
            continue;
        }
        juce::Line<float> ln (c.getPointOnCircumference (R + 3.0f, a), c.getPointOnCircumference (R + 8.0f, a));
        g.drawLine (ln, 1.3f);
    }
    // scale labels
    g.setFont (uiFont (kind == Kind::Selector ? 13.0f : 12.0f));
    juce::StringArray lab = ticks;
    if (lab.isEmpty())
    {
        if (kind == Kind::Scale010)
            lab = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
        else if (kind == Kind::Bipolar)
            lab = { "-12", "", "", "", "0", "", "", "", "+12" };
        else
            lab = { "0", "", "", "", "50", "", "", "", "100" };
    }
    for (int i = 0; i < lab.size(); ++i)
    {
        if (lab[i].isEmpty())
            continue;
        const float a = a0 + (a1 - a0) * (float) i / (float) juce::jmax (1, lab.size() - 1);
        const auto p = c.getPointOnCircumference (R + (kind == Kind::Scale010 ? 14.0f : 17.0f), a);
        const bool sel = kind == Kind::Selector && i == juce::roundToInt (getValue());
        g.setColour (sel ? col::hot : col::silk);
        g.drawText (lab[i], juce::Rectangle<float> (40.0f, 14.0f).withCentre (p), juce::Justification::centred);
    }
    const bool bar = kind == Kind::Selector && ticks.size() > 3; // frequency selectors are a "barrel", ATTEN SEL a "beak"
    const auto rot = juce::AffineTransform::rotation (ang).translated (c);
    if (bar)
    {
        // rectangular "barrel" knob with a white stripe along the axis
        const float w = R * 0.82f, len = R * 1.02f;
        juce::Path p;
        p.addRoundedRectangle (-w / 2.0f, -len, w, 2.0f * len, w * 0.28f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (p, rot.translated (2.0f, 4.0f));
        p.applyTransform (rot);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4b4c4f), c.x - R, c.y - R, juce::Colour (0xff060606), c.x + R * 0.6f, c.y + R, false));
        g.fillPath (p);
        juce::Path hl; // highlight along the side face
        hl.addRoundedRectangle (-w / 2.0f + 1.5f, -len + 2.0f, w * 0.28f, 2.0f * len - 4.0f, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillPath (hl, rot);
        g.setColour (col::silk);
        g.drawLine (juce::Line<float> (c.getPointOnCircumference (len * 0.15f, ang), c.getPointOnCircumference (len - 3.0f, ang)), 2.4f);
    }
    else if (kind == Kind::Selector)
    {
        // "beak": a pointed black pointer with a white line along the axis
        const float body = diameter * 0.62f;
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillEllipse (juce::Rectangle<float> (body, body).withCentre (c.translated (1.5f, 3.0f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3b3e), c.x, c.y - R, juce::Colour (0xff050505), c.x, c.y + R, false));
        g.fillEllipse (juce::Rectangle<float> (body, body).withCentre (c));
        juce::Path p;
        p.startNewSubPath (0.0f, -R - 3.0f);
        p.lineTo (R * 0.40f, -R * 0.05f);
        p.lineTo (R * 0.30f, R * 0.80f);
        p.lineTo (-R * 0.30f, R * 0.80f);
        p.lineTo (-R * 0.40f, -R * 0.05f);
        p.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillPath (p, rot.translated (1.5f, 3.0f));
        p.applyTransform (rot);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4b4f), c.x - R, c.y - R, juce::Colour (0xff070707), c.x + R, c.y + R, false));
        g.fillPath (p);
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.strokePath (p, juce::PathStrokeType (0.8f));
        g.setColour (col::silk);
        g.drawLine (juce::Line<float> (c.getPointOnCircumference (R * 0.05f, ang), c.getPointOnCircumference (R, ang)), 2.2f);
    }
    else
    {
        // fluted black knob: wavy edge (12 lobes), a step and a glossy washer with a white mark
        constexpr int lobes = 12;
        juce::Path fl;
        for (int i = 0; i <= 96; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::twoPi / 96.0f;
            const float rr = R * (0.94f + 0.06f * std::cos ((float) lobes * (a - ang)));
            const auto q = c.getPointOnCircumference (rr, a);
            if (i == 0) fl.startNewSubPath (q); else fl.lineTo (q);
        }
        fl.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (fl, juce::AffineTransform::translation (2.0f, 4.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d3e41), c.x - R * 0.4f, c.y - R, juce::Colour (0xff040404), c.x + R * 0.3f, c.y + R, false));
        g.fillPath (fl);
        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.strokePath (fl, juce::PathStrokeType (1.0f));
        // shadows between the lobes
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        for (int i = 0; i < lobes; ++i)
        {
            const float a = ang + ((float) i + 0.5f) * juce::MathConstants<float>::twoPi / (float) lobes;
            g.drawLine (juce::Line<float> (c.getPointOnCircumference (R * 0.70f, a), c.getPointOnCircumference (R * 0.88f, a)), 1.4f);
        }
        const float capR = R * 0.62f;
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (juce::Rectangle<float> (2.0f * capR + 3.0f, 2.0f * capR + 3.0f).withCentre (c.translated (0.5f, 1.5f)));
        juce::ColourGradient cg (juce::Colour (0xff57585c), c.x - capR * 0.5f, c.y - capR * 0.8f, juce::Colour (0xff09090a), c.x + capR * 0.5f, c.y + capR, true);
        g.setGradientFill (cg);
        g.fillEllipse (juce::Rectangle<float> (2.0f * capR, 2.0f * capR).withCentre (c));
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawEllipse (juce::Rectangle<float> (2.0f * capR, 2.0f * capR).withCentre (c), 0.8f);
        g.setColour (col::silk);
        g.drawLine (juce::Line<float> (c.getPointOnCircumference (capR * 0.35f, ang), c.getPointOnCircumference (R - 2.0f, ang)), 2.6f);
    }
    // label; while hovering or turning — the value
    const bool showVal = hover || isMouseButtonDown();
    const juce::Rectangle<float> lr (0.0f, c.y + R + 17.0f, (float) getWidth(), 18.0f);
    g.setColour (showVal ? col::hot : col::silk);
    g.setFont (uiFont (13.5f, true));
    g.drawText (showVal ? param.getCurrentValueAsText() : label, lr, juce::Justification::centred);
}

// ---------------------------------------------------------------- SegmentedChoice
SegmentedChoice::SegmentedChoice (juce::RangedAudioParameter& p, juce::StringArray names)
    : param (p), attach (p, [this] (float v) {
          const int i = juce::roundToInt (v);
          for (int k = 0; k < buttons.size(); ++k)
              buttons[k]->setToggleState (k == i, juce::dontSendNotification);
      })
{
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i]));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { attach.setValueAsCompleteGesture ((float) i); };
        b->setMouseCursor (juce::MouseCursor::PointingHandCursor);
        addAndMakeVisible (b);
    }
    attach.sendInitialUpdate();
}

void SegmentedChoice::resized()
{
    const int n = buttons.size();
    const float w = (float) getWidth() / (float) n;
    for (int i = 0; i < n; ++i)
        buttons[i]->setBounds (juce::roundToInt (i * w), 0, juce::roundToInt ((i + 1) * w) - juce::roundToInt (i * w) - 2, getHeight());
}

// ---------------------------------------------------------------- ModelMeter
ModelMeter::ModelMeter() : juce::Thread ("Kern-PEQ1 curve")
{
    // 48 kHz, Live mode (the curve matches Render to hundredths of a dB)
    curveProc.setMinInternalRate (96000.0);
    curveProc.prepare (48000.0, 1024);
    harmProc.setMinInternalRate (96000.0);
    harmProc.prepare (48000.0, 960);
}

ModelMeter::~ModelMeter() { stop(); }

void ModelMeter::start() { startThread (juce::Thread::Priority::low); }

void ModelMeter::stop() { stopThread (2000); }

void ModelMeter::ask (const Job& j)
{
    {
        const juce::ScopedLock sl (lock);
        wanted = j;
        asked = true;
    }
    notify();
}

bool ModelMeter::take (std::vector<float>& curveDb, bool& curveNew, Harmonics& h, bool& harmNew)
{
    const juce::ScopedLock sl (lock);
    curveNew = curveReady;
    harmNew = harmReady;
    if (curveReady)
        curveDb = curve;
    if (harmReady)
        h = harm;
    curveReady = harmReady = false;
    return curveNew || harmNew;
}

void ModelMeter::run()
{
    const juce::ScopedNoDenormals noDenormals;
    Job lastCurve, lastHarm;
    bool curveKnown = false, harmKnown = false;
    while (! threadShouldExit())
    {
        Job j;
        bool have;
        {
            const juce::ScopedLock sl (lock);
            j = wanted;
            have = asked;
            asked = false;
        }
        if (! have)
        {
            wait (-1);
            continue;
        }
        if (! curveKnown || ! (j.settings == lastCurve.settings) || j.mix != lastCurve.mix)
        {
            auto c = measureCurve (j);
            const juce::ScopedLock sl (lock);
            curve.swap (c);
            curveReady = curveKnown = true;
            lastCurve = j;
        }
        if (threadShouldExit())
            break;
        if (j.harmonics && (! harmKnown || ! (j.settings == lastHarm.settings) || j.mix != lastHarm.mix || j.drive != lastHarm.drive || j.level != lastHarm.level))
        {
            const auto h = measureHarmonics (j);
            const juce::ScopedLock sl (lock);
            harm = h;
            harmReady = harmKnown = true;
            lastHarm = j;
        }
    }
}

std::vector<float> ModelMeter::measureCurve (const Job& j)
{
    // impulse response of the model (low level — the linear part, like the EQ curve), then FFT
    constexpr int n = 1 << kCurveOrder;
    pteq::Processor::Extras e;
    e.mix = j.mix;
    curveProc.setSettings (j.settings);
    curveProc.setExtras (e);
    curveProc.reset();
    std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f), spec ((size_t) (2 * n), 0.0f);
    constexpr float amp = 1.0e-4f;
    l[0] = r[0] = amp;
    for (int i = 0; i < n; i += 1024)
    {
        float* ch[2] = { l.data() + i, r.data() + i };
        curveProc.process (ch, 2, 1024);
    }
    for (int i = 0; i < n; ++i)
        spec[(size_t) i] = l[(size_t) i] / amp;
    curveFft.performFrequencyOnlyForwardTransform (spec.data(), true);
    std::vector<float> out ((size_t) kPoints);
    for (int i = 0; i < kPoints; ++i)
    {
        const double bin = freqOf (i) * n / 48000.0;
        const int b0 = (int) bin;
        const double t = bin - b0;
        const double m = spec[(size_t) b0] * (1.0 - t) + spec[(size_t) b0 + 1] * t;
        out[(size_t) i] = (float) (20.0 * std::log10 (std::max (m, 1.0e-9)));
    }
    return out;
}

ModelMeter::Harmonics ModelMeter::measureHarmonics (const Job& j)
{
    pteq::Processor::Extras e;
    e.mix = j.mix;
    e.driveDb = j.drive;
    harmProc.setSettings (j.settings);
    harmProc.setExtras (e);
    harmProc.reset();
    // 0.4 s of a 100 Hz tone (settling of the window and envelopes), analysis over the last 10 periods (exactly 4800 samples)
    constexpr int blk = 960, nb = 20, P = 480, nA = 10 * P;
    std::vector<float> l ((size_t) blk), r ((size_t) blk), tail ((size_t) nA);
    const double a = std::pow (10.0, j.level / 20.0), w = 2.0 * juce::MathConstants<double>::pi * 100.0 / 48000.0;
    for (int b = 0; b < nb; ++b)
    {
        for (int i = 0; i < blk; ++i)
            l[(size_t) i] = r[(size_t) i] = (float) (a * std::sin (w * (b * blk + i)));
        float* ch[2] = { l.data(), r.data() };
        harmProc.process (ch, 2, blk);
        const int off = b * blk - (nb * blk - nA);
        for (int i = 0; i < blk; ++i)
            if (off + i >= 0)
                tail[(size_t) (off + i)] = l[(size_t) i];
    }
    auto amp = [&] (int k) {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < nA; ++i)
            re += tail[(size_t) i] * std::cos (w * k * i), im += tail[(size_t) i] * std::sin (w * k * i);
        return std::sqrt (re * re + im * im) * 2.0 / nA;
    };
    Harmonics h;
    h.level = j.level;
    const double h1 = std::max (amp (1), 1.0e-12);
    double sum = 0.0;
    for (int k = 2; k <= 7; ++k)
    {
        const double hk = amp (k);
        sum += hk * hk;
        h.db[(size_t) k - 2] = (float) (20.0 * std::log10 (std::max (hk / h1, 1.0e-9)));
    }
    h.thd = (float) (10.0 * std::log10 (std::max (sum / (h1 * h1), 1.0e-18)));
    return h;
}

// ---------------------------------------------------------------- SpectrumView
SpectrumView::SpectrumView (PteqAudioProcessor& p) : proc (p)
{
    win.resize ((size_t) kN);
    for (int i = 0; i < kN; ++i)
        win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) kN);
    buf.assign ((size_t) (2 * kN), 0.0f);
    power.assign ((size_t) (kN / 2 + 1), 0.0f);
    for (auto& s : specDb)
        s.assign ((size_t) (kN / 2 + 1), -140.0f);
    setOpaque (true);
}

SpectrumView::~SpectrumView() { setActive (false); }

void SpectrumView::setActive (bool on)
{
    proc.setAnalyzerActive (on);
    if (on == (vblank != nullptr))
        return;
    if (on)
    {
        reader = {};
        lastFrame = 0.0;
        askedAny = false;
        meter.start();
        vblank = std::make_unique<juce::VBlankAttachment> (this, [this] (double t) { onFrame (t); });
    }
    else
    {
        vblank.reset();
        meter.stop();
    }
}

float SpectrumView::xOf (double f) const { return 44.0f + freqToNorm (f) * ((float) getWidth() - 88.0f); }

void SpectrumView::askModel()
{
    ModelMeter::Job j;
    j.settings = proc.currentSettings();
    j.mix = proc.apvts.getRawParameterValue ("mix")->load() / 100.0;
    j.drive = proc.apvts.getRawParameterValue ("drive")->load();
    // the tone level follows the input (1 dB steps), limits −24…+12 dBFS; without input — 0 dBFS
    j.level = inLevel > -60.0f ? juce::jlimit (-24.0f, 12.0f, std::round (inLevel)) : 0.0f;
    const bool curve = ! askedAny || ! (j.settings == asked.settings) || j.mix != asked.mix;
    const bool harmonics = harmShown && (! harmValid || curve || j.drive != asked.drive || j.level != asked.level || ! asked.harmonics);
    // harmonics — at most 10 times a second and only when the knobs or the level change
    j.harmonics = harmonics && sinceHarm >= 0.1;
    if (! curve && ! j.harmonics)
        return;
    if (j.harmonics)
        sinceHarm = 0.0;
    asked = j;
    askedAny = true;
    meter.ask (j);
}

void SpectrumView::onFrame (double t)
{
    double dt = t - lastFrame;
    if (lastFrame > 0.0 && dt < 0.0005) return;         // the same refresh reported twice
    if (lastFrame <= 0.0 || dt > 0.25) dt = 1.0 / 60.0; // the first one, or the window was away
    lastFrame = t;
    sinceHarm += dt;
    updateSpectrum (dt);
    askModel();
    bool curveNew = false, harmNew = false;
    meter.take (curveTarget, curveNew, harm, harmNew);
    harmValid = harmValid || harmNew;
    if (curveDb.size() != curveTarget.size())
        curveDb = curveTarget;
    const float k = (float) (1.0 - std::exp (-dt / 0.02)); // the curve glides from one measurement to the next
    for (size_t i = 0; i < curveDb.size(); ++i)
    {
        const float d = curveTarget[i] - curveDb[i];
        curveDb[i] = std::abs (d) < 0.005f ? curveTarget[i] : curveDb[i] + k * d;
    }
    repaint();
}

void SpectrumView::updateSpectrum (double seconds)
{
    const double r = proc.getPreparedRate();
    rate = r > 0.0 ? r : 48000.0;
    if (columnsWidth != getWidth() || columnsRate != rate)
        buildColumns();
    const bool fresh = reader.advance (proc.analyzerWritten(), rate, seconds);
    silence = fresh ? 0.0 : silence + seconds;
    const double steps = 30.0 * seconds; // the ballistics are given per 1/30 s
    const float up = (float) (1.0 - std::pow (0.4, steps)), down = (float) (1.0 - std::pow (0.75, steps)), slowest = (float) (0.4 * steps);
    for (int k = 0; k < 2; ++k)
    {
        auto& s = specDb[(size_t) k];
        if (! fresh)
        {
            if (silence > 0.2) // audio stopped — fades out smoothly; a single gap between blocks is not a stop
                for (auto& v : s)
                    v = juce::jmax (-140.0f, v - (float) (2.0 * steps));
        }
        else
        {
            proc.readAnalyzer (k, buf.data(), kN, reader.end);
            if (k == 0)
            {
                double e = 0.0;
                for (int i = kN / 2; i < kN; ++i)
                    e += (double) buf[(size_t) i] * buf[(size_t) i];
                inLevel = (float) (10.0 * std::log10 (std::max (e / (kN / 2) * 2.0, 1.0e-20))); // peak of a sine of the same power
            }
            juce::FloatVectorOperations::multiply (buf.data(), win.data(), kN);
            std::fill (buf.begin() + kN, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            const float norm = 4.0f / (float) kN; // a sine of amplitude 1 (Hann window) = 0 dBFS
            for (int i = 0; i <= kN / 2; ++i)
            {
                const float db = 20.0f * std::log10 (juce::jmax (1.0e-9f, buf[(size_t) i] * norm));
                float& v = s[(size_t) i];
                // ballistics: fast up but not instant (~50 ms), smooth down (~12 dB/s) — no flicker or sharp peaks
                v = db > v ? v + up * (db - v) : juce::jmax (db, v + down * (db - v), v - slowest);
            }
        }
        // the line: power is smoothed in frequency with a Gaussian window (buildColumns), then with the neighbours
        for (size_t i = 0; i < power.size(); ++i)
            power[i] = std::exp (0.23025851f * s[i]);
        auto& line = lineDb[(size_t) k];
        line.resize (columns.size());
        for (size_t c = 0; c < columns.size(); ++c)
        {
            const auto& col = columns[c];
            if (col.count == 0) // low frequencies: few bins — smooth interpolation between bins
            {
                const auto i = (size_t) col.first;
                const float t = col.t, a0 = s[i - 1], a1 = s[i], a2 = s[i + 1], a3 = s[i + 2];
                line[c] = a1 + 0.5f * t * (a2 - a0 + t * (2.0f * a0 - 5.0f * a1 + 4.0f * a2 - a3 + t * (3.0f * (a1 - a2) + a3 - a0)));
            }
            else
            {
                float pw = 0.0f;
                for (int i = 0; i < col.count; ++i)
                    pw += weights[(size_t) (col.weight + i)] * power[(size_t) (col.first + i)];
                line[c] = 10.0f * std::log10 (std::max (pw * col.gain, 1.0e-14f));
            }
        }
        for (int pass = 0; pass < 2; ++pass) // light smoothing with neighbours (1-2-1)
        {
            float before = line.empty() ? 0.0f : line[0];
            for (size_t i = 1; i + 1 < line.size(); ++i)
            {
                const float here = line[i];
                line[i] = 0.25f * before + 0.5f * here + 0.25f * line[i + 1];
                before = here;
            }
        }
    }
}

// The points of the drawn spectrum, every 3 px. Power is smoothed in frequency with a Gaussian window (σ = 1/12 octave, ±1/4 octave).
// Normalisation is the sum of weights in Hann noise bandwidths (1.5 bins): a sine reads in dBFS, pink noise as a flat line.
void SpectrumView::buildColumns()
{
    columnsWidth = getWidth();
    columnsRate = rate;
    columns.clear();
    weights.clear();
    const float left = 44.0f, right = (float) getWidth() - 44.0f;
    const double sig = 1.0 / 12.0;
    for (float x = left; x <= right + 0.01f; x += 3.0f)
    {
        const double fc = 20.0 * std::pow (1000.0, (x - left) / (right - left));
        const double b0 = fc * std::pow (2.0, -3.0 * sig) * kN / rate, b1 = fc * std::pow (2.0, 3.0 * sig) * kN / rate;
        Column c;
        c.x = x;
        if (b1 - b0 < 3.0)
        {
            const double bc = fc * kN / rate;
            c.first = juce::jlimit (1, kN / 2 - 2, (int) bc);
            c.t = (float) (bc - c.first);
        }
        else
        {
            c.first = (int) std::ceil (b0);
            c.weight = (int) weights.size();
            double ws = 0.0;
            for (int i = c.first; i <= juce::jmin (kN / 2, (int) b1); ++i)
            {
                const double d = std::log2 (std::max (i, 1) * rate / kN / fc) / sig, w = std::exp (-0.5 * d * d);
                weights.push_back ((float) w);
                ws += w;
                ++c.count;
            }
            // ws / (bandwidth in bins) turns the weighted sum into band power; 1.5 is the Hann noise bandwidth
            const double band = std::sqrt (2.0 * juce::MathConstants<double>::pi) * sig * std::log (2.0) * fc * kN / rate;
            c.gain = (float) (band / 1.5 / std::max (ws, 1.0e-30));
        }
        columns.push_back (c);
    }
}

void SpectrumView::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.fillAll (col::specBg);
    const float left = 44.0f, right = b.getWidth() - 44.0f, top = 10.0f, bot = b.getHeight() - 22.0f;
    const float h = bot - top;
    auto yEq = [&] (float db) { return top + h * (0.5f - db / 52.0f); };           // EQ curve: ±26 dB (scale ±24)
    auto ySp = [&] (float db) { return top + h * (-db / 96.0f); };                 // spectrum: 0 … −96 dBFS
    // grid
    g.setFont (uiFont (11.0f));
    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
    {
        const float x = std::round (xOf (f)) + 0.5f;
        g.setColour (col::grid);
        g.drawVerticalLine ((int) x, top, bot);
        g.setColour (col::dim);
        const juce::String t = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
        g.drawText (t, juce::Rectangle<float> (40.0f, 16.0f).withCentre ({ x, bot + 11.0f }), juce::Justification::centred);
    }
    for (int db = -24; db <= 24; db += 6)
    {
        const float y = std::round (yEq ((float) db)) + 0.5f;
        g.setColour (db == 0 ? col::grid.brighter (0.35f) : col::grid);
        g.drawHorizontalLine ((int) y, left, right);
        g.setColour (col::curve.withAlpha (0.85f));
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (0.0f, y - 8.0f, left - 6.0f, 16.0f),
                    juce::Justification::centredRight);
    }
    g.setColour (col::dim.withAlpha (0.8f));
    for (int db = 0; db >= -96; db -= 24)
        g.drawText (juce::String (db), juce::Rectangle<float> (right + 6.0f, ySp ((float) db) - 8.0f, 40.0f, 16.0f),
                    juce::Justification::centredLeft);

    // spectra: input — filled, output — a line. The points (updateSpectrum) are joined with Bézier curves (Catmull–Rom) — no sharp corners.
    auto specPath = [&] (const std::vector<float>& line, bool closed) {
        std::vector<juce::Point<float>> pts;
        pts.reserve (line.size());
        for (size_t i = 0; i < line.size(); ++i)
            pts.push_back ({ columns[i].x, line[i] });
        if (pts.empty())
            return juce::Path();
        for (auto& pt : pts)
            pt.y = juce::jlimit (top, bot, ySp (pt.y));
        juce::Path p;
        if (closed)
            p.startNewSubPath (pts.front().x, bot), p.lineTo (pts.front());
        else
            p.startNewSubPath (pts.front());
        for (size_t i = 0; i + 1 < pts.size(); ++i)
        {
            const auto p0 = pts[i == 0 ? 0 : i - 1], p1 = pts[i], p2 = pts[i + 1], p3 = pts[std::min (i + 2, pts.size() - 1)];
            auto c1 = p1 + (p2 - p0) / 6.0f, c2 = p2 - (p3 - p1) / 6.0f;
            c1.y = juce::jlimit (top, bot, c1.y);
            c2.y = juce::jlimit (top, bot, c2.y);
            p.cubicTo (c1, c2, p2);
        }
        if (closed)
            p.lineTo (pts.back().x, bot), p.closeSubPath();
        return p;
    };
    g.setColour (col::input.withAlpha (0.22f));
    g.fillPath (specPath (lineDb[0], true));
    g.setColour (col::output.withAlpha (0.75f));
    g.strokePath (specPath (lineDb[1], false), juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // EQ response curve
    if (! curveDb.empty())
    {
        juce::Path c, fill;
        for (size_t i = 0; i < curveDb.size(); ++i)
        {
            const float x = xOf (ModelMeter::freqOf ((int) i)), y = juce::jlimit (top, bot, yEq (curveDb[i]));
            if (i == 0)
                c.startNewSubPath (x, y), fill.startNewSubPath (x, yEq (0.0f)), fill.lineTo (x, y);
            else
                c.lineTo (x, y), fill.lineTo (x, y);
        }
        fill.lineTo (xOf (ModelMeter::freqOf (ModelMeter::kPoints - 1)), yEq (0.0f));
        fill.closeSubPath();
        g.setColour (col::curve.withAlpha (0.12f));
        g.fillPath (fill);
        g.setColour (col::curve);
        g.strokePath (c, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // harmonics of a 100 Hz tone at the input level (current knobs and Drive): bars H2…H7, dBc, scale −120…−20
    if (harmValid && harmShown)
    {
        const juce::Rectangle<float> box (0.5f * (left + right) - 115.0f, top + 2.0f, 230.0f, 74.0f); // top centre: the curve is always low here
        g.setColour (col::specBg.withAlpha (0.80f));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (col::grid.brighter (0.2f));
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setFont (uiFont (10.5f, true));
        g.setColour (col::dim);
        g.drawText ("HARMONICS  100 Hz  " + juce::String (harm.level, 0) + " dBFS", box.withHeight (16.0f).reduced (8.0f, 0.0f).translated (0.0f, 3.0f),
                    juce::Justification::centredLeft);
        g.setColour (col::curve);
        g.drawText ("THD " + juce::String (harm.thd, 1) + " dB", box.withHeight (16.0f).reduced (8.0f, 0.0f).translated (0.0f, 3.0f),
                    juce::Justification::centredRight);
        const float bx = box.getX() + 12.0f, bw = 28.0f, gap = 8.0f, by0 = box.getBottom() - 16.0f, bh = box.getHeight() - 40.0f;
        g.setFont (uiFont (10.0f));
        for (int k = 0; k < 6; ++k)
        {
            const float v = juce::jlimit (-120.0f, -20.0f, harm.db[(size_t) k]);
            const float hgt = bh * (v + 120.0f) / 100.0f; // scale −120…−20 dBc
            const float x = bx + (float) k * (bw + gap);
            g.setColour (col::grid);
            g.fillRect (x, by0 - bh, bw, bh);
            g.setColour (col::curve.withAlpha (k % 2 == 0 ? 0.95f : 0.7f)); // even / odd at different brightness
            g.fillRect (x, by0 - hgt, bw, hgt);
            g.setColour (col::dim);
            g.drawText ("H" + juce::String (k + 2), juce::Rectangle<float> (x, by0 + 1.0f, bw, 13.0f), juce::Justification::centred);
            g.setColour (col::silk.withAlpha (0.9f));
            g.drawText (juce::String (juce::roundToInt (harm.db[(size_t) k])), juce::Rectangle<float> (x - 4.0f, by0 - bh - 1.0f, bw + 8.0f, 12.0f),
                        juce::Justification::centred);
        }
    }
    // legend
    g.setFont (uiFont (11.5f, true));
    g.setColour (col::input.withAlpha (0.9f));
    g.drawText ("INPUT", juce::Rectangle<float> (left + 8.0f, top + 2.0f, 60.0f, 14.0f), juce::Justification::centredLeft);
    g.setColour (col::output);
    g.drawText ("OUTPUT", juce::Rectangle<float> (left + 62.0f, top + 2.0f, 70.0f, 14.0f), juce::Justification::centredLeft);
    g.setColour (col::curve);
    g.drawText ("EQ CURVE", juce::Rectangle<float> (left + 128.0f, top + 2.0f, 90.0f, 14.0f), juce::Justification::centredLeft);
}

// ---------------------------------------------------------------- PteqEditor
PteqEditor::PteqEditor (PteqAudioProcessor& p) : AudioProcessorEditor (p), proc (p), spectrum (p)
{
    setLookAndFeel (&look);
    auto param = [&p] (const char* id) -> juce::RangedAudioParameter& { return *dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter (id)); };
    using K = PteqKnob::Kind;
    struct Def
    {
        const char* id;
        const char* label;
        K kind;
        juce::StringArray ticks;
        float d, cx, cy;
    };
    const Def defs[] = {
        // main controls in the unit's order: top row LOW BOOST, LOW ATTEN, HIGH BOOST, HIGH ATTEN, ATTEN SEL;
        // bottom row LOW FREQ, BANDWIDTH, HIGH FREQ, OUTPUT. Drive and Mix (the unit has none) — a separate column on the right
        { "lfBoost", "LOW BOOST", K::Scale010, {}, 66.0f, 266.0f, 100.0f },
        { "lfAtten", "LOW ATTEN", K::Scale010, {}, 66.0f, 395.0f, 100.0f },
        { "hfBoost", "HIGH BOOST", K::Scale010, {}, 66.0f, 546.0f, 100.0f },
        { "hfAtten", "HIGH ATTEN", K::Scale010, {}, 66.0f, 675.0f, 100.0f },
        { "hfAttenFreq", "ATTEN SEL", K::Selector, { "5k", "10k", "20k" }, 48.0f, 790.0f, 100.0f },
        { "lowFreq", "LOW FREQ", K::Selector, { "20", "30", "60", "100" }, 50.0f, 326.0f, 226.0f },
        { "hfQ", "BANDWIDTH", K::Scale010, {}, 62.0f, 463.0f, 226.0f },
        { "highFreq", "HIGH FREQ", K::Selector, { "3k", "4k", "5k", "8k", "10k", "12k", "16k" }, 50.0f, 615.0f, 226.0f },
        { "output", "OUTPUT", K::Bipolar, {}, 48.0f, 790.0f, 226.0f },
        { "drive", "DRIVE", K::Bipolar, { "-12", "", "-6", "", "0", "", "+12", "", "+24" }, 44.0f, 882.0f, 100.0f },
        { "mix", "MIX", K::Percent, {}, 44.0f, 882.0f, 226.0f },
    };
    for (const auto& d : defs)
    {
        auto k = std::make_unique<PteqKnob> (param (d.id), d.label, d.kind, d.ticks, d.d);
        const float R = d.d / 2.0f;
        const int w = juce::roundToInt (d.d + 52.0f); // neighbouring knobs sit close, as on the unit — the frames do not overlap
        k->setBounds (juce::roundToInt (d.cx - w / 2.0f), juce::roundToInt (d.cy - R - 26.0f), w, juce::roundToInt (2.0f * R + 26.0f + 17.0f + 18.0f));
        panel.addAndMakeVisible (*k);
        knobs.push_back (std::move (k));
    }
    eqIn = std::make_unique<juce::ToggleButton> ("EQ IN");
    power = std::make_unique<juce::ToggleButton> ("POWER");
    eqInAttach = std::make_unique<juce::ButtonParameterAttachment> (*dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter ("enable")), *eqIn);
    powerAttach = std::make_unique<juce::ButtonParameterAttachment> (*dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter ("power")), *power);
    for (auto* b : { eqIn.get(), power.get() })
    {
        b->setMouseCursor (juce::MouseCursor::PointingHandCursor);
        panel.addAndMakeVisible (b);
    }
    eqIn->setBounds (52, 196, 112, 26);
    power->setBounds (52, 236, 112, 26);

    stereo = std::make_unique<SegmentedChoice> (param ("stereoMode"), juce::StringArray { "STEREO", "MID", "SIDE", "LEFT", "RIGHT" });
    addAndMakeVisible (*stereo);
    stereo->setBounds (12, 4, 330, 26);
    addAndMakeVisible (panel);

    specButton.setClickingTogglesState (false);
    specButton.onClick = [this] { setAnalyzerShown (! analyzerShown); };
    specButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (specButton);
    specButton.setBounds (kW - 104, 4, 92, 26);
    harmButton.setClickingTogglesState (false);
    harmButton.onClick = [this] { setHarmonicsShown (! harmButton.getToggleState()); };
    harmButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (harmButton);
    harmButton.setBounds (kW - 214, 4, 102, 26);

    addChildComponent (spectrum);
    setResizable (false, false);
    setHarmonicsShown ((bool) proc.apvts.state.getProperty ("showHarmonics", true));
    setAnalyzerShown ((bool) proc.apvts.state.getProperty ("showAnalyzer", true));
}

void PteqEditor::setHarmonicsShown (bool on)
{
    proc.apvts.state.setProperty ("showHarmonics", on, nullptr);
    harmButton.setToggleState (on, juce::dontSendNotification);
    spectrum.setHarmonicsShown (on); // hidden — the harmonics model is not computed
}

PteqEditor::~PteqEditor()
{
    spectrum.setActive (false);
    setLookAndFeel (nullptr);
}

void PteqEditor::setAnalyzerShown (bool on)
{
    analyzerShown = on;
    proc.apvts.state.setProperty ("showAnalyzer", on, nullptr);
    specButton.setToggleState (on, juce::dontSendNotification);
    spectrum.setVisible (on);
    harmButton.setEnabled (on);
    spectrum.setActive (on); // analyzer window closed — the audio thread writes nothing
    setSize (kW, kBarH + (on ? kSpecH : 0) + kPanelH);
}

void PteqEditor::parentHierarchyChanged()
{
   #if JUCE_WINDOWS
    // CLAP: the wrapper scales the editor by its transform, and the native window follows the display scale on its own, so
    // the picture would be scaled twice and cut off. The window stays 1:1 (VST3 sets its wrapper type, CLAP leaves none).
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Undefined)
        if (auto* top = getTopLevelComponent(); top != this)
            if (auto* peer = top->getPeer())
            {
                peer->setCustomPlatformScaleFactor (1.0);
                peer->setBounds (top->getBounds(), false);
            }
   #endif
}

void PteqEditor::resized()
{
    spectrum.setBounds (0, kBarH, kW, kSpecH);
    panel.setBounds (0, getHeight() - kPanelH, kW, kPanelH);
}

void PteqEditor::paint (juce::Graphics& g)
{
    // mode strip above the analyzer
    g.setColour (col::bar);
    g.fillRect (0, 0, kW, kBarH);
    g.setColour (col::barLine);
    g.drawHorizontalLine (kBarH - 1, 0.0f, (float) kW);
    paintMark (g, 0.5f * kW, 0.5f * kBarH);
}

void PteqEditor::paintMark (juce::Graphics& g, float centreX, float cy)
{
    // Kernlab mark (the same as in the other Kernlab plug-ins): a diamond with a lit core, then a spaced wordmark, centred at centreX
    const float R = 7.5f, r = 2.6f;
    const juce::Colour c0 (0xff2addbf), c1 (0xff1a99f4);
    const auto f = juce::Font (juce::FontOptions (10.5f, juce::Font::bold)).withExtraKerningFactor (0.24f);
    const auto fl = f.withStyle (juce::Font::plain);
    const float wK = juce::GlyphArrangement::getStringWidth (f, "KERN"), wL = juce::GlyphArrangement::getStringWidth (fl, "LAB");
    const float total = 2.0f * R + 8.0f + wK + 1.0f + wL;
    const float cx = centreX - 0.5f * total + R;
    auto diamond = [] (float x, float y, float h) {
        juce::Path d;
        d.startNewSubPath (x, y - h); d.lineTo (x + h, y); d.lineTo (x, y + h); d.lineTo (x - h, y); d.closeSubPath();
        return d;
    };
    const juce::ColourGradient grad (c0, cx - R, cy - R, c1, cx + R, cy + R, false);
    g.setGradientFill (grad);
    g.setOpacity (0.10f);
    g.fillPath (diamond (cx, cy, R));
    g.setOpacity (1.0f);
    g.setGradientFill (grad);
    g.strokePath (diamond (cx, cy, R), juce::PathStrokeType (1.1f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
    g.setColour (c0.interpolatedWith (c1, 0.5f).withAlpha (0.22f));
    g.fillPath (diamond (cx, cy, r + 2.2f));
    g.setGradientFill (grad);
    g.fillPath (diamond (cx, cy, r));
    const float x0 = cx + R + 8.0f, top = cy - 0.5f * kBarH;
    g.setFont (f);
    g.setColour (juce::Colours::white.withAlpha (0.88f));
    g.drawText ("KERN", juce::Rectangle<float> (x0, top, wK + 4.0f, (float) kBarH), juce::Justification::centredLeft);
    g.setFont (fl);
    g.setColour (juce::Colours::white.withAlpha (0.46f));
    g.drawText ("LAB", juce::Rectangle<float> (x0 + wK + 1.0f, top, wL + 4.0f, (float) kBarH), juce::Justification::centredLeft);
}

void PteqPanel::paint (juce::Graphics& g)
{
    const float W = (float) getWidth(), PH = (float) getHeight();
    // painted panel: vertical gradient + a light "hammertone" texture (deterministic, vector)
    g.setGradientFill (juce::ColourGradient (col::panelTop, 0.0f, 0.0f, col::panelBot, 0.0f, PH, false));
    g.fillAll();
    const auto clip = g.getClipBounds().toFloat().expanded (1.0f);
    juce::Random rnd (7);
    for (int i = 0; i < 2200; ++i)
    {
        g.setColour ((i & 1 ? juce::Colours::white : juce::Colours::black).withAlpha (0.03f));
        const float d = 1.5f + rnd.nextFloat() * 3.0f;
        const float x = rnd.nextFloat() * W, y = rnd.nextFloat() * PH;
        if (clip.intersects (juce::Rectangle<float> (x, y, d, d))) // a turned knob redraws only its own piece of the panel
            g.fillEllipse (x, y, d, d);
    }
    // darkening towards the edges (worn paint)
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, W / 2.0f, PH / 2.0f, juce::Colours::black.withAlpha (0.38f), 0.0f, 0.0f, true));
    g.fillAll();
    // chrome rack handles on the sides and screws
    for (float x0 : { 0.0f, W - 12.0f })
    {
        for (float y : { 70.0f, PH - 70.0f })
        {
            const juce::Rectangle<float> h (x0, y - 11.0f, 12.0f, 22.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRoundedRectangle (h.translated (x0 == 0.0f ? 1.0f : -1.0f, 2.0f), 4.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd9dcdc), h.getX(), h.getY(), juce::Colour (0xff5b6060), h.getX(), h.getBottom(), false));
            g.fillRoundedRectangle (h, 4.0f);
            g.setColour (juce::Colour (0xff1b1f1f));
            g.fillRoundedRectangle (h.reduced (3.0f, 6.0f), 2.0f);
        }
    }
    for (auto sp : { juce::Point<float> (30.0f, 30.0f), juce::Point<float> (W - 24.0f, 24.0f), juce::Point<float> (30.0f, PH - 30.0f), juce::Point<float> (W - 24.0f, PH - 20.0f) })
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (sp.translated (0.5f, 1.5f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc9cccb), sp.x - 4.0f, sp.y - 5.0f, juce::Colour (0xff5d6262), sp.x + 4.0f, sp.y + 5.0f, false));
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (sp));
        g.setColour (juce::Colour (0xff2a2e2e));
        g.drawLine (juce::Line<float> (sp.translated (-4.5f, 2.0f), sp.translated (4.5f, -2.0f)), 1.6f);
    }
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine (0, 0.0f, W);
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.drawHorizontalLine ((int) PH - 1, 0.0f, W);

    // the name (our own) in white silkscreen, on the left, like the unit's nameplate
    g.setColour (col::silk);
    g.setFont (uiFont (12.0f, true));
    g.setColour (col::dim);
    drawSpaced (g, "KERN", { 40.0f, 66.0f, 160.0f, 16.0f }, 4.0f, juce::Justification::centred);
    g.setColour (col::silk);
    g.setFont (uiFont (25.0f, true));
    drawSpaced (g, "PEQ-1", { 40.0f, 84.0f, 160.0f, 30.0f }, 1.5f, juce::Justification::centred);
    g.setFont (uiFont (10.5f, true));
    g.setColour (col::dim);
    drawSpaced (g, "TUBE PROGRAM", { 40.0f, 118.0f, 160.0f, 14.0f }, 2.0f, juce::Justification::centred);
    drawSpaced (g, "EQUALIZER", { 40.0f, 134.0f, 160.0f, 14.0f }, 2.0f, juce::Justification::centred);
    // group labels and a thin divider for the extra controls column
    g.setColour (col::dim);
    g.setFont (uiFont (10.5f, true));
    drawSpaced (g, "LOW FREQUENCY", { 266.0f, 14.0f, 129.0f, 14.0f }, 2.0f, juce::Justification::centred);
    drawSpaced (g, "HIGH FREQUENCY", { 546.0f, 14.0f, 129.0f, 14.0f }, 2.0f, juce::Justification::centred);
    drawSpaced (g, "TUBE", { 842.0f, 14.0f, 80.0f, 14.0f }, 2.0f, juce::Justification::centred);
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.drawVerticalLine (842, 20.0f, PH - 20.0f);
}
