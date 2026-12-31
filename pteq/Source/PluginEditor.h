#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "AnalyzerReader.h"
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

/** What the window shows besides the sound: the EQ response and the harmonics at the current knob positions. Both are measured on
    separate copies of the model, which takes 10-20 ms each, so it is done on a thread of its own and the drawing never waits. */
class ModelMeter final : private juce::Thread
{
public:
    struct Job
    {
        pteq::Settings settings;
        double mix = 1.0, drive = 0.0;
        float level = 0.0f; // level of the tone for the harmonics, dBFS
        bool harmonics = true;
    };
    struct Harmonics
    {
        std::array<float, 6> db {}; // H2…H7, dBc
        float thd = -200.0f, level = 0.0f;
    };
    static constexpr int kPoints = 400;

    ModelMeter();
    ~ModelMeter() override;
    void start();
    void stop();
    /** The newest knob positions (a job that has not been started yet is replaced). */
    void ask (const Job&);
    /** The finished results, if new: true when something was taken. */
    bool take (std::vector<float>& curveDb, bool& curveNew, Harmonics& harm, bool& harmNew);
    static double freqOf (int point) { return 20.0 * std::pow (1000.0, (double) point / (kPoints - 1)); }

private:
    void run() override;
    std::vector<float> measureCurve (const Job&);
    Harmonics measureHarmonics (const Job&);

    juce::CriticalSection lock; // between the window and this thread only, held for a copy
    Job wanted;
    bool asked = false;
    std::vector<float> curve;
    Harmonics harm;
    bool curveReady = false, harmReady = false;
    // used by the thread only
    static constexpr int kCurveOrder = 15;
    pteq::Processor curveProc, harmProc;
    juce::dsp::FFT curveFft { kCurveOrder };
};

/** Spectrum analyzer of the input and output and the EQ response curve at the current knob positions. Everything moves in step
    with the screen; data from the audio thread comes through a lock-free ring buffer. */
class SpectrumView final : public juce::Component
{
public:
    explicit SpectrumView (PteqAudioProcessor&);
    ~SpectrumView() override;
    void paint (juce::Graphics&) override;
    void setActive (bool on);
    void setHarmonicsShown (bool on) { harmShown = on; repaint(); }

private:
    void onFrame (double timestamp);
    void askModel();
    void updateSpectrum (double seconds);
    void buildColumns();
    float xOf (double f) const;
    static constexpr int kOrder = 13, kN = 1 << kOrder;

    PteqAudioProcessor& proc;
    juce::dsp::FFT fft { kOrder };
    std::vector<float> win, buf;
    std::array<std::vector<float>, 2> specDb; // smoothed spectrum, dBFS per bin
    std::vector<float> power;                 // the same as power, while a frame is prepared
    std::array<std::vector<float>, 2> lineDb; // what is drawn: a value every 3 px
    struct Column // one point of the line: a few bins read by interpolation (low frequencies) or a weighted sum of bins
    {
        float x = 0.0f, t = 0.0f, gain = 0.0f; // gain: from the weighted sum to the band power
        int first = 0, count = 0, weight = 0;  // count 0: interpolation at first + t
    };
    std::vector<Column> columns;
    std::vector<float> weights;
    double columnsRate = 0.0;
    int columnsWidth = 0;
    AnalyzerReader reader;
    double silence = 0.0; // seconds without new sound

    ModelMeter meter;
    ModelMeter::Job asked;
    bool askedAny = false;
    double sinceHarm = 1.0;                   // seconds since the harmonics were last asked for
    std::vector<float> curveDb, curveTarget;  // EQ response per point: drawn (moves smoothly) and measured
    ModelMeter::Harmonics harm;
    bool harmValid = false;
    bool harmShown = true;
    float inLevel = -100.0f;         // current input level (peak of a sine of the same power, dBFS)
    double rate = 48000.0;
    double lastFrame = 0.0;
    std::unique_ptr<juce::VBlankAttachment> vblank; // last: stops first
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
