#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

/** Look and feel: everything is drawn as vectors (JUCE paths) — sharp at any display scale (Retina ×2 and above). */
class PteqLook final : public juce::LookAndFeel_V4
{
public:
    PteqLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
};

/** A knob or frequency selector bound to a parameter; it draws its own label and value. */
class PteqKnob final : public juce::Slider
{
public:
    enum class Kind { Scale010, Selector, Bipolar, Percent };
    PteqKnob (juce::RangedAudioParameter& p, juce::String label, Kind k, juce::StringArray tickLabels = {}, float diameter = 64.0f);
    void paint (juce::Graphics&) override;
    double snapValue (double v, DragMode) override;
    void mouseEnter (const juce::MouseEvent& e) override { hover = true; Slider::mouseEnter (e); repaint(); }
    void mouseExit (const juce::MouseEvent& e) override { hover = false; Slider::mouseExit (e); repaint(); }

    const Kind kind;
    const juce::StringArray ticks;
    const juce::String label;
    const float diameter;

private:
    juce::RangedAudioParameter& param;
    juce::SliderParameterAttachment attach;
    bool hover = false;
};

/** A row of segment buttons for a choice parameter (stereo mode, quality). */
class SegmentedChoice final : public juce::Component
{
public:
    SegmentedChoice (juce::RangedAudioParameter& p, juce::StringArray names);
    void resized() override;

private:
    juce::RangedAudioParameter& param;
    juce::OwnedArray<juce::TextButton> buttons;
    juce::ParameterAttachment attach;
};

/** Spectrum analyzer of the input and output and the EQ response curve at the current knob positions.
    The spectrum is computed on the UI thread (timer); data from the audio thread comes through a lock-free ring buffer. */
class SpectrumView final : public juce::Component, private juce::Timer
{
public:
    explicit SpectrumView (PteqAudioProcessor&);
    ~SpectrumView() override;
    void paint (juce::Graphics&) override;
    void setActive (bool on);
    void setHarmonicsShown (bool on) { harmShown = on; repaint(); }

private:
    void timerCallback() override;
    void updateCurve();
    float xOf (double f) const;
    static constexpr int kOrder = 13, kN = 1 << kOrder;

    PteqAudioProcessor& proc;
    juce::dsp::FFT fft { kOrder };
    std::vector<float> win, buf;
    std::array<std::vector<float>, 2> specDb; // smoothed spectrum, dBFS per bin
    std::vector<float> curveDb;               // EQ response per screen point (logarithmic axis)
    std::vector<double> curveF;
    void updateHarmonics();
    pteq::Processor curveProc; // a separate model for the curve (a low-level impulse — the linear part)
    // harmonics: a 100 Hz tone at the input level through a separate copy of the model (current knobs, Drive, Mix) — on the UI thread
    pteq::Processor harmProc;
    pteq::Settings harmSettings;
    double harmDrive = -100.0, harmMix = -1.0;
    float harmLevel = -100.0f;       // tone level (peak, dBFS) at which the harmonics were computed
    float inLevel = -100.0f;         // current input level (peak of a sine of the same power, dBFS)
    std::array<float, 6> harmDb {};  // H2…H7, dBc
    float harmThd = -200.0f;
    bool harmValid = false;
    bool harmShown = true;
    int harmTick = 0;
    pteq::Settings curveSettings;
    double curveMix = -1.0;
    bool curveValid = false;
    double rate = 48000.0;
    int lastWrite = -1;
};

/** Front panel of the unit (background, lettering, rack ears); the controls are its child components. */
class PteqPanel final : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

class PteqEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PteqEditor (PteqAudioProcessor&);
    ~PteqEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

    // the panel has the reference window size; on top — the mode strip and the analyzer (user decision 11.12)
    static constexpr int kW = 950, kPanelH = 300, kSpecH = 260, kBarH = 34;
    void paintMark (juce::Graphics& g, float centreX, float centreY); // Kernlab mark in the top strip

private:
    void setAnalyzerShown (bool on);
    void setHarmonicsShown (bool on);

    PteqAudioProcessor& proc;
    PteqLook look;
    std::vector<std::unique_ptr<PteqKnob>> knobs;
    std::unique_ptr<juce::ToggleButton> eqIn, power;
    std::unique_ptr<juce::ButtonParameterAttachment> eqInAttach, powerAttach;
    PteqPanel panel;
    std::unique_ptr<SegmentedChoice> stereo; // the quality mode is not shown in the window: always Live (user decision 11.12)
    juce::TextButton specButton { "SPECTRUM" };
    juce::TextButton harmButton { "HARMONICS" };
    SpectrumView spectrum;
    bool analyzerShown = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PteqEditor)
};
