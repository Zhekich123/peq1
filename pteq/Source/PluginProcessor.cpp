#include <cmath>

#include "PluginProcessor.h"

#include "PluginEditor.h"

namespace
{
using APF = juce::AudioParameterFloat;
using APC = juce::AudioParameterChoice;
using APB = juce::AudioParameterBool;

juce::NormalisableRange<float> knobRange() { return { 0.0f, 10.0f, 0.01f }; }

juce::AudioParameterFloatAttributes knobAttrs()
{
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return juce::String (v, 2); });
}

juce::AudioParameterBoolAttributes boolAttrs (const char* on, const char* off)
{
    return juce::AudioParameterBoolAttributes().withStringFromValueFunction (
        [on, off] (bool b, int) { return juce::String (b ? on : off); });
}
} // namespace

// Drive: −12…+24 dB, 0 exactly in the middle of the travel (centre detent = stock behaviour): left half −12…0, right half 0…+24
static juce::NormalisableRange<float> driveRange()
{
    constexpr float lo = (float) pteq::Processor::kDriveMinDb, hi = (float) pteq::Processor::kDriveMaxDb;
    juce::NormalisableRange<float> r (
        lo, hi,
        [] (float, float, float t) { return t < 0.5f ? lo * (1.0f - 2.0f * t) : hi * (2.0f * t - 1.0f); },
        [] (float, float, float v) { return v < 0.0f ? 0.5f * (1.0f - v / lo) : 0.5f + 0.5f * v / hi; },
        [] (float, float, float v) { return juce::jlimit (lo, hi, std::round (v * 10.0f) / 10.0f); });
    return r;
}

juce::AudioProcessorValueTreeState::ParameterLayout PteqAudioProcessor::createLayout()
{
    // Names match the labels on the unit's panel — the measurement grid carries over to the clone without conversion.
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<APC> (juce::ParameterID { "lowFreq", 1 }, "Low Freq",
                                  juce::StringArray { "20 Hz", "30 Hz", "60 Hz", "100 Hz" }, 1));
    l.add (std::make_unique<APF> (juce::ParameterID { "lfBoost", 1 }, "LF Boost", knobRange(), 0.0f, knobAttrs()));
    l.add (std::make_unique<APF> (juce::ParameterID { "lfAtten", 1 }, "LF Atten", knobRange(), 0.0f, knobAttrs()));
    l.add (std::make_unique<APC> (juce::ParameterID { "highFreq", 1 }, "High Freq",
                                  juce::StringArray { "3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz" }, 3));
    l.add (std::make_unique<APF> (juce::ParameterID { "hfBoost", 1 }, "HF Boost", knobRange(), 0.0f, knobAttrs()));
    l.add (std::make_unique<APF> (juce::ParameterID { "hfQ", 1 }, "HF Q", knobRange(), 5.0f, knobAttrs()));
    l.add (std::make_unique<APC> (juce::ParameterID { "hfAttenFreq", 1 }, "HF Atten Freq",
                                  juce::StringArray { "5 kHz", "10 kHz", "20 kHz" }, 1));
    l.add (std::make_unique<APF> (juce::ParameterID { "hfAtten", 1 }, "HF Atten", knobRange(), 0.0f, knobAttrs()));
    l.add (std::make_unique<APB> (juce::ParameterID { "enable", 1 }, "Enable", true, boolAttrs ("In", "Out")));
    l.add (std::make_unique<APF> (juce::ParameterID { "output", 1 }, "Output", juce::NormalisableRange<float> { -12.0f, 12.0f, 0.1f }, 0.0f,
                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                      [] (float v, int) { return juce::String (v, 1) + " dB"; })));
    l.add (std::make_unique<APB> (juce::ParameterID { "power", 1 }, "Power", true, boolAttrs ("On", "Off")));
    l.add (std::make_unique<APB> (juce::ParameterID { "bypass", 1 }, "Master Bypass", false, boolAttrs ("On", "Off")));
    // quality mode (new parameter): Live is the default for new instances; old projects do not have it —
    // setStateInformation sets Render (the previous sound). Not automatable: changing it requires re-preparation.
    l.add (std::make_unique<APC> (juce::ParameterID { "quality", 1 }, "Quality", juce::StringArray { "Live", "Render" }, 0,
                                  juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    // extra features (the reference does not have them): new IDs, the default values give the previous sound byte for byte;
    // old projects do not have them — they stay at their defaults
    l.add (std::make_unique<APF> (juce::ParameterID { "mix", 1 }, "Mix", juce::NormalisableRange<float> { 0.0f, 100.0f, 0.1f }, 100.0f,
                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                      [] (float v, int) { return juce::String (v, 0) + " %"; })));
    l.add (std::make_unique<APF> (juce::ParameterID { "drive", 1 }, "Drive",
                                  driveRange(), 0.0f,
                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) {
                                      return std::abs (v) < 0.05f ? juce::String ("0.0 dB") : juce::String (v, 1) + " dB";
                                  })));
    l.add (std::make_unique<APC> (juce::ParameterID { "stereoMode", 1 }, "Stereo Mode",
                                  juce::StringArray { "Stereo", "Mid", "Side", "Left", "Right" }, 0));
    return l;
}

PteqAudioProcessor::PteqAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "peq1", createLayout())
{
    pLowFreq = apvts.getRawParameterValue ("lowFreq");
    pLfBoost = apvts.getRawParameterValue ("lfBoost");
    pLfAtten = apvts.getRawParameterValue ("lfAtten");
    pHighFreq = apvts.getRawParameterValue ("highFreq");
    pHfBoost = apvts.getRawParameterValue ("hfBoost");
    pHfQ = apvts.getRawParameterValue ("hfQ");
    pHfAttenFreq = apvts.getRawParameterValue ("hfAttenFreq");
    pHfAtten = apvts.getRawParameterValue ("hfAtten");
    pEnable = apvts.getRawParameterValue ("enable");
    pOutput = apvts.getRawParameterValue ("output");
    pPower = apvts.getRawParameterValue ("power");
    pBypass = apvts.getRawParameterValue ("bypass");
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    pQuality = apvts.getRawParameterValue ("quality");
    pMix = apvts.getRawParameterValue ("mix");
    pDrive = apvts.getRawParameterValue ("drive");
    pStereoMode = apvts.getRawParameterValue ("stereoMode");
    startTimer (100); // check for a quality mode change
}

double PteqAudioProcessor::minRateFor (int quality) noexcept
{
    return quality == 0 ? 96000.0 : pteq::Processor::kMinInternalRate;
}

bool PteqAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void PteqAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int q = static_cast<int> (pQuality->load());
    dsp.setMinInternalRate (minRateFor (q));
    dsp.prepare (sampleRate, juce::jmax (1, samplesPerBlock));
    preparedRate = sampleRate;
    preparedBlock = juce::jmax (1, samplesPerBlock);
    preparedQuality.store (q);
    setLatencySamples (dsp.latencySamples());
}

void PteqAudioProcessor::timerCallback()
{
    // quality mode change: re-preparation off the audio thread, processing is suspended meanwhile
    if (preparedRate <= 0.0 || static_cast<int> (pQuality->load()) == preparedQuality.load())
        return;
    suspendProcessing (true);
    prepareToPlay (preparedRate, preparedBlock);
    suspendProcessing (false);
}

pteq::Settings PteqAudioProcessor::readSettings() const noexcept
{
    pteq::Settings s;
    s.lowFreq = static_cast<int> (pLowFreq->load());
    s.highFreq = static_cast<int> (pHighFreq->load());
    s.hfAttenFreq = static_cast<int> (pHfAttenFreq->load());
    s.lfBoost = pLfBoost->load() / 10.0;
    s.lfAtten = pLfAtten->load() / 10.0;
    s.hfBoost = pHfBoost->load() / 10.0;
    s.hfQ = pHfQ->load() / 10.0;
    s.hfAtten = pHfAtten->load() / 10.0;
    s.enable = pEnable->load() > 0.5f;
    s.power = pPower->load() > 0.5f;
    s.outputDb = pOutput->load();
    s.modelVersion = modelVersion.load();
    return s;
}

void PteqAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    dsp.setSettings (readSettings());
    dsp.setBypassed (pBypass->load() > 0.5f);
    pteq::Processor::Extras e;
    e.mix = pMix->load() / 100.0;
    e.driveDb = pDrive->load();
    e.mode = static_cast<pteq::Processor::StereoMode> (juce::jlimit (0, 4, static_cast<int> (pStereoMode->load())));
    dsp.setExtras (e);
    const int nc = buffer.getNumChannels(), ns = buffer.getNumSamples();
    // a non-finite sample from upstream is silence here too: the analyzer sees the input before the model does
    for (int c = 0; c < nc; ++c)
        for (auto *x = buffer.getWritePointer (c), *e = x + ns; x != e; ++x)
            if (! std::isfinite (*x))
                *x = 0.0f;
    const bool analyzer = analyzerOn.load (std::memory_order_relaxed); // read once: both rings always hold the same moments
    if (analyzer)
        pushAnalyzer (buffer, 0);
    dsp.process (buffer.getArrayOfWritePointers(), nc, ns);
    if (analyzer)
        pushAnalyzer (buffer, 1);
}

void PteqAudioProcessor::pushAnalyzer (const juce::AudioBuffer<float>& b, int which) noexcept
{
    // mono sum of the channels into the ring (one writer — the audio thread, one reader — the UI); no locks or allocations
    auto& ring = anRing[(size_t) which];
    auto& wpos = anWrite[(size_t) which];
    const int nc = b.getNumChannels(), ns = b.getNumSamples();
    const float k = nc > 1 ? 0.5f : 1.0f;
    uint32_t w = wpos.load (std::memory_order_relaxed);
    for (int i = 0; i < ns; ++i)
    {
        float v = b.getSample (0, i);
        if (nc > 1)
            v += b.getSample (1, i);
        ring[w & (kAnRing - 1)] = v * k;
        ++w;
    }
    wpos.store (w, std::memory_order_release);
}

void PteqAudioProcessor::readAnalyzer (int which, float* dst, int n, uint32_t end) const noexcept
{
    const auto& ring = anRing[(size_t) which];
    for (int i = 0; i < n; ++i)
        dst[i] = ring[(end - (uint32_t) n + (uint32_t) i) & (kAnRing - 1)];
}

juce::AudioProcessorEditor* PteqAudioProcessor::createEditor()
{
    return new PteqEditor (*this);
}

void PteqAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("modelVersion", modelVersion.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void PteqAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            // a damaged or hand-edited state: a value that is not a number takes the default, one out of range is clamped
            // (the parameter itself would pass NaN through)
            auto finiteOr = [] (const juce::var& v, double def) {
                if (v.isString() && ! v.toString().containsAnyOf ("0123456789"))
                    return def;
                const double d = (double) v;
                return std::isfinite (d) ? d : def;
            };
            for (auto child : tree)
                if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (child.getProperty ("id").toString())))
                {
                    const auto& r = prm->getNormalisableRange();
                    const double def = r.convertFrom0to1 (prm->getDefaultValue()), v = finiteOr (child.getProperty ("value"), def);
                    if (const double in = juce::jlimit ((double) r.start, (double) r.end, v); in != (double) child.getProperty ("value"))
                        child.setProperty ("value", in, nullptr);
                }
            // a project without a quality mode was saved before it existed — keep the previous sound (Render)
            bool hasQuality = false;
            for (const auto& child : tree)
                if (child.getProperty ("id").toString() == "quality")
                    hasQuality = true;
            // the project's sound model version: without one — 1 (the project was saved before versions existed)
            modelVersion.store (static_cast<int> (juce::jlimit (1.0, (double) kModelVersion, finiteOr (tree.getProperty ("modelVersion", 1), 1.0))));
            apvts.replaceState (tree);
            if (! hasQuality)
                if (auto* p = apvts.getParameter ("quality"))
                    p->setValueNotifyingHost (p->convertTo0to1 (1.0f));
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PteqAudioProcessor();
}
