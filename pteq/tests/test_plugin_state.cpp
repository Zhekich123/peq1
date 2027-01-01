// Plug-in state compatibility (sound backward compatibility): states of past versions from
// tests/states load, parameters match, the sound is unchanged (Render mode for projects without the Quality parameter).
#include <catch2/catch_test_macros.hpp>

#include "../Source/PluginEditor.h"

namespace
{
float raw (PteqAudioProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }

void loadXml (PteqAudioProcessor& p, const juce::XmlElement& xml)
{
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (xml, mb);
    p.setStateInformation (mb.getData(), static_cast<int> (mb.getSize()));
}
} // namespace

TEST_CASE ("plug-in states: past versions, modelVersion, quality mode", "[plugin][states]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    SECTION ("new instance — Live")
    {
        PteqAudioProcessor p;
        CHECK (raw (p, "quality") == 0.0f);
    }

    SECTION ("state v0 (no Quality): knobs as saved, Render mode")
    {
        const auto file = juce::File (PTEQ_STATES_DIR).getChildFile ("v0_lf100_b7.xml");
        REQUIRE (file.existsAsFile());
        const auto xml = juce::XmlDocument::parse (file);
        REQUIRE (xml != nullptr);
        PteqAudioProcessor p;
        loadXml (p, *xml);
        CHECK (raw (p, "lowFreq") == 3.0f);
        CHECK (raw (p, "lfBoost") == 7.0f);
        CHECK (raw (p, "lfAtten") == 1.5f);
        CHECK (raw (p, "highFreq") == 4.0f);
        CHECK (raw (p, "hfBoost") == 4.0f);
        CHECK (raw (p, "hfQ") == 3.0f);
        CHECK (raw (p, "hfAttenFreq") == 2.0f);
        CHECK (raw (p, "hfAtten") == 2.5f);
        CHECK (raw (p, "output") == -2.0f);
        CHECK (raw (p, "quality") == 1.0f); // Render — the previous sound
        CHECK (p.getModelVersion() == 1);    // a project without a version — model 1 (the previous sound)
    }

    SECTION ("damaged values: not a number — the default, out of range — clamped")
    {
        for (const char* bad : { "nan", "-nan", "inf", "-inf", "", "text", "1e300", "-1e300" })
        {
            const auto xml = juce::XmlDocument::parse (juce::File (PTEQ_STATES_DIR).getChildFile ("v14_no_extras.xml"));
            REQUIRE (xml != nullptr);
            for (auto* e : xml->getChildIterator())
                e->setAttribute ("value", bad);
            xml->setAttribute ("modelVersion", bad);
            PteqAudioProcessor p;
            loadXml (p, *xml);
            INFO (bad);
            for (auto* prm : p.getParameters())
                CHECK ((prm->getValue() >= 0.0f && prm->getValue() <= 1.0f));
            CHECK (p.getModelVersion() >= 1);
            CHECK (p.getModelVersion() <= 20);
            p.setPlayConfigDetails (2, 2, 48000.0, 512);
            p.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            bool finite = true;
            for (int k = 0; k < 20; ++k)
            {
                for (int i = 0; i < 512; ++i)
                    buf.setSample (0, i, 0.1f * std::sin (0.05f * (float) i)), buf.setSample (1, i, 0.1f);
                p.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i)
                    finite = finite && std::isfinite (buf.getSample (0, i)) && std::isfinite (buf.getSample (1, i));
            }
            CHECK (finite);
        }
    }

    SECTION ("state v14 (before Mix / Drive / Stereo Mode): new parameters at defaults, version 14")
    {
        const auto xml = juce::XmlDocument::parse (juce::File (PTEQ_STATES_DIR).getChildFile ("v14_no_extras.xml"));
        REQUIRE (xml != nullptr);
        PteqAudioProcessor p;
        loadXml (p, *xml);
        CHECK (p.getModelVersion() == 14);
        CHECK (raw (p, "lfBoost") == 4.0f);
        CHECK (raw (p, "hfBoost") == 3.0f);
        CHECK (raw (p, "quality") == 0.0f);
        CHECK (raw (p, "mix") == 100.0f);      // default — the previous sound
        CHECK (raw (p, "drive") == 0.0f);
        CHECK (raw (p, "stereoMode") == 0.0f); // Stereo
    }

    SECTION ("state v19 with Drive +12 (before the ±24 scale): dB value and version unchanged, re-save identical")
    {
        const auto xml = juce::XmlDocument::parse (juce::File (PTEQ_STATES_DIR).getChildFile ("v19_extras_drive12.xml"));
        REQUIRE (xml != nullptr);
        PteqAudioProcessor p;
        loadXml (p, *xml);
        CHECK (p.getModelVersion() == 19);
        CHECK (raw (p, "drive") == 12.0f);
        CHECK (raw (p, "mix") == 37.5f);
        CHECK (raw (p, "stereoMode") == 2.0f);
        CHECK (raw (p, "lfBoost") == 10.0f);
        CHECK (raw (p, "output") == -3.5f);
        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        const auto out = juce::AudioProcessor::getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
        REQUIRE (out != nullptr);
        CHECK (out->getIntAttribute ("modelVersion") == 19);
        for (auto* c : out->getChildIterator())
            if (c->getStringAttribute ("id") == "drive")
                CHECK (c->getDoubleAttribute ("value") == 12.0);
    }

    SECTION ("new instance — latest model version; a version 1 project stays version 1 when re-saved")
    {
        PteqAudioProcessor a;
        CHECK (a.getModelVersion() == PteqAudioProcessor::kModelVersion);
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
        REQUIRE (xml != nullptr);
        xml->setAttribute ("modelVersion", 1);
        PteqAudioProcessor b;
        loadXml (b, *xml);
        CHECK (b.getModelVersion() == 1);
        juce::MemoryBlock mb2;
        b.getStateInformation (mb2);
        const auto xml2 = juce::AudioProcessor::getXmlFromBinary (mb2.getData(), static_cast<int> (mb2.getSize()));
        REQUIRE (xml2 != nullptr);
        CHECK (xml2->getIntAttribute ("modelVersion") == 1);
    }

    SECTION ("save: modelVersion and Quality; loading back gives the same values")
    {
        PteqAudioProcessor a;
        if (auto* q = a.apvts.getParameter ("lfBoost"))
            q->setValueNotifyingHost (q->convertTo0to1 (6.0f));
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
        REQUIRE (xml != nullptr);
        CHECK (xml->getIntAttribute ("modelVersion") == PteqAudioProcessor::kModelVersion);
        bool hasQuality = false;
        for (auto* c : xml->getChildIterator())
            hasQuality = hasQuality || c->getStringAttribute ("id") == "quality";
        CHECK (hasQuality);
        PteqAudioProcessor b;
        b.setStateInformation (mb.getData(), static_cast<int> (mb.getSize()));
        CHECK (raw (b, "lfBoost") == 6.0f);
        CHECK (raw (b, "quality") == 0.0f); // saved in Live — opens in Live
        CHECK (b.getModelVersion() == PteqAudioProcessor::kModelVersion);
    }
}

TEST_CASE ("window snapshot (×2, like Retina) to PNG — for checking the UI by eye", "[.snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    PteqAudioProcessor p;
    if (auto* q = p.apvts.getParameter ("lfBoost")) q->setValueNotifyingHost (q->convertTo0to1 (6.0f));
    if (auto* q = p.apvts.getParameter ("lowFreq")) q->setValueNotifyingHost (q->convertTo0to1 (2.0f));
    const bool worst = juce::SystemStats::getEnvironmentVariable ("PTEQ_SNAPSHOT_WORST", "").isNotEmpty();
    if (auto* q = p.apvts.getParameter ("hfBoost")) q->setValueNotifyingHost (q->convertTo0to1 (worst ? 10.0f : 4.0f));
    if (worst)
    {
        if (auto* q = p.apvts.getParameter ("hfQ")) q->setValueNotifyingHost (q->convertTo0to1 (0.0f));
        if (auto* q = p.apvts.getParameter ("lfBoost")) q->setValueNotifyingHost (q->convertTo0to1 (10.0f));
    }
    if (auto* q = p.apvts.getParameter ("hfAtten")) q->setValueNotifyingHost (q->convertTo0to1 (3.0f));
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    // a little pink noise through the plug-in so the analyzer has something to show
    juce::Random rnd (1);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer m;
    float b0 = 0, b1 = 0, b2 = 0;
    for (int k = 0; k < 120; ++k)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float w = rnd.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
            const float t = (float) (k * 512 + i) / 48000.0f, tw = 2.0f * juce::MathConstants<float>::pi * t;
            // pink noise + tones (peaks, like real material)
            const float v = 0.03f * (b0 + b1 + b2 + w * 0.1848f) + 0.2f * std::sin (tw * 220.0f) + 0.12f * std::sin (tw * 466.0f)
                            + 0.06f * std::sin (tw * 1800.0f) + 0.03f * std::sin (tw * 2350.0f);
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        p.processBlock (b, m);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    const auto out = juce::File (juce::SystemStats::getEnvironmentVariable ("PTEQ_SNAPSHOT", "/tmp/pteq_ui.png"));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    CHECK (img.getWidth() == 2 * PteqEditor::kW);
}
