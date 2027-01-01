#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "pteq_processor.h"

class PteqAudioProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    PteqAudioProcessor();
    ~PteqAudioProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Kern-PEQ1"; } // the state tag stays "peq1" (saved projects)
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    pteq::Settings readSettings() const noexcept;

    /** Message thread: quality mode change (the audio thread calls nothing — real-time rules). */
    void timerCallback() override;
    /** Internal rate of the quality mode: 0 — Live (96 kHz), 1 — Render (>= 352.8 kHz). */
    static double minRateFor (int quality) noexcept;

public:
    /** The latest sound model version (sound backward compatibility): new instances get it;
        a project opens with its saved version (without one — 1) and is saved again with it. */
    static constexpr int kModelVersion = 20; // 20 — iteration 254 (term 253 from the output flux before the coupling, with the clipping DC, as in the simulator); 19 — iterations 247 + 253 (even-part z^6 ×0.9; LF H2 with clipping phase from the output flux); 18 — iteration 245 (z^6 term of the flux powers ×1.15); 17 — iteration 244 (cathode charge threshold ×0.8); 16 — iterations 232–236 (continuous clipping gate for the window expansion and flags); 15 — iterations 219c + 204 (odd part of the curve at large flux only on hits; clipping window dynamics); 14 — iteration 188 (clipping window expansion threshold ×1.06); 13 — iteration 185 (pure H2 from the LF part of the output after the limiter); 6 — candidate (iteration 95), not given out; 7 — iteration 109 (z^6, based on 5); 8 — iteration 110 (piecewise even part of the tube); 9 — iterations 128 + 136 (1 Hz HPF of the even part, z^6 ×2); 10 — iteration 140 (saturation of the clipping window expansion); 11 — iteration 150 (input stage: odd addition above a threshold); 12 — iterations 164–166 (z^6 ×0.9, "flux × clipping" ×0.8)
    int getModelVersion() const noexcept { return modelVersion.load(); }
    double getPreparedRate() const noexcept { return preparedRate; }
    pteq::Settings currentSettings() const noexcept { return readSettings(); }

    /** Spectrum analyzer: while the window is open, the audio thread writes the mono sum of the input (0) and the output (1) into rings. */
    static constexpr uint32_t kAnRing = 1u << 16;
    void setAnalyzerActive (bool on) noexcept { analyzerOn.store (on); }
    /** Samples written so far (the input is written first, so a sample counted here is in both rings). */
    uint32_t analyzerWritten() const noexcept { return anWrite[1].load (std::memory_order_acquire); }
    /** The n samples up to `end` (n <= kAnRing / 2). */
    void readAnalyzer (int which, float* dst, int n, uint32_t end) const noexcept;

private:
    std::atomic<int> modelVersion { kModelVersion };

    pteq::Processor dsp;
    std::atomic<float>* pQuality = nullptr;
    std::atomic<int> preparedQuality { -1 };
    double preparedRate = 0.0;
    int preparedBlock = 0;
    std::atomic<float>* pLowFreq = nullptr;
    std::atomic<float>* pLfBoost = nullptr;
    std::atomic<float>* pLfAtten = nullptr;
    std::atomic<float>* pHighFreq = nullptr;
    std::atomic<float>* pHfBoost = nullptr;
    std::atomic<float>* pHfQ = nullptr;
    std::atomic<float>* pHfAttenFreq = nullptr;
    std::atomic<float>* pHfAtten = nullptr;
    std::atomic<float>* pEnable = nullptr;
    std::atomic<float>* pOutput = nullptr;
    std::atomic<float>* pPower = nullptr;
    std::atomic<float>* pBypass = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pDrive = nullptr;
    std::atomic<float>* pStereoMode = nullptr;
    void pushAnalyzer (const juce::AudioBuffer<float>& b, int which) noexcept;
    std::atomic<bool> analyzerOn { false };
    std::array<std::vector<float>, 2> anRing { std::vector<float> (kAnRing), std::vector<float> (kAnRing) }; // sized once, here
    std::array<std::atomic<uint32_t>, 2> anWrite {};
    juce::AudioParameterBool* bypassParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PteqAudioProcessor)
};
