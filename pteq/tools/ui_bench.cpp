// pteq — smoothness of the editor in a real window: audio runs in real time, a knob is turned as a user would, and the time
// between painted frames, the evenness of the spectrum and the time the mouse events take are printed for each stage.
// usage: pteq_ui_bench [block=512] [harm=1] [png=FILE: steady tones, a picture of the window after 4 s, nothing else]
#include <CoreFoundation/CoreFoundation.h>
#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include <sys/resource.h>
#include <atomic>
#include <cmath>
#include <functional>
#include <random>
#include <thread>

namespace
{
double cpuMs() { rusage r; getrusage (RUSAGE_SELF, &r); return 1000.0 * (double) (r.ru_utime.tv_sec + r.ru_stime.tv_sec) + 0.001 * (double) (r.ru_utime.tv_usec + r.ru_stime.tv_usec); }
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

struct Mark final : juce::Component
{
    std::function<void()> f;
    Mark() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override { if (f) f(); }
};

template <class T> T* find (juce::Component* c)
{
    if (auto* d = dynamic_cast<T*> (c)) return d;
    for (auto* ch : c->getChildren())
        if (auto* d = find<T> (ch)) return d;
    return nullptr;
}
}

int main (int argc, char** argv)
{
    int block = 512, harm = 1;
    juce::String png;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        const auto k = a.upToFirstOccurrenceOf ("=", false, false), v = a.fromFirstOccurrenceOf ("=", false, false);
        if (k == "block") block = v.getIntValue();
        if (k == "harm") harm = v.getIntValue();
        if (k == "png") png = v;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    PteqAudioProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, block);
    proc.prepareToPlay (48000.0, block);
    proc.apvts.state.setProperty ("showHarmonics", harm != 0, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    std::vector<double> at;
    Mark top;
    top.f = [&] { at.push_back (nowMs()); };
    auto* spec = find<SpectrumView> (ed.get());
    juce::DocumentWindow win ("ui bench", juce::Colours::black, 0);
    win.setUsingNativeTitleBar (true);
    win.setContentNonOwned (ed.get(), true);
    top.setBounds (spec->getLocalBounds());
    spec->addAndMakeVisible (top);
    win.setTopLeftPosition (60, 60);
    win.setVisible (true);

    std::atomic<bool> stop { false };
    std::atomic<double> worstBlock { 0.0 };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        std::mt19937 rng (3);
        std::normal_distribution<float> nd (0.0f, 1.0f);
        float lp = 0;
        juce::int64 n = 0;
        const double t0 = nowMs();
        while (! stop.load())
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                lp += 0.05f * (nd (rng) - lp);
                float x = (0.4f * lp + 0.02f * nd (rng)) * (0.6f + 0.4f * (float) std::sin (5.0 * (double) n / 48000.0));
                if (png.isNotEmpty())
                {
                    x = 0.0f;
                    for (int h = 0; h < 40; ++h)
                        x += 0.02f * (float) std::sin (6.283185307179586 * std::round (30.0 * std::pow (1.18, h) / 5.859375) * 5.859375 / 48000.0 * (double) n + h * h);
                }
                buf.setSample (0, i, x); buf.setSample (1, i, x);
            }
            const double a = nowMs();
            proc.processBlock (buf, midi);
            worstBlock = std::max (worstBlock.load(), nowMs() - a);
            while (! stop.load() && nowMs() - t0 < 1000.0 * (double) n / 48000.0) juce::Thread::sleep (1);
        }
    });

    auto stage = [&] (const char* name, double ms, std::function<void (double)> step) {
        at.clear();
        worstBlock = 0.0;
        const double t0 = nowMs(), cpu0 = cpuMs();
        double nextStep = t0, stall = 0;
        while (nowMs() - t0 < ms)
        {
            if (step && nowMs() >= nextStep) { step ((nowMs() - t0) / ms); nextStep = nowMs() + 8.0; }
            const double a = nowMs();
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001, true);
            stall = std::max (stall, nowMs() - a);
        }
        const double cpu = 100.0 * (cpuMs() - cpu0) / (nowMs() - t0);
        std::vector<double> gap;
        for (size_t i = 1; i < at.size(); ++i) gap.push_back (at[i] - at[i - 1]);
        std::sort (gap.begin(), gap.end());
        if (gap.empty()) { std::printf ("%-26s no frames\n", name); return; }
        int late = 0;
        for (double g : gap) late += g > 25.0;
        std::printf ("%-26s %5.1f frames/s   gap median %5.1f  p95 %5.1f  max %6.1f ms, late %3d   longest stall %5.1f ms   audio block max %4.2f ms   CPU %4.0f %%\n",
                     name, 1000.0 * (double) gap.size() / (at.back() - at.front()), gap[gap.size() / 2], gap[gap.size() * 95 / 100], gap.back(), late,
                     stall, worstBlock.load(), cpu);
        std::fflush (stdout);
    };
    auto turn = [&] (const char* id, double x, double turns) {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost ((float) (0.5 - 0.5 * std::cos (6.283185 * turns * x)));
    };
    if (png.isNotEmpty())
    {
        for (auto [id, v] : { std::pair<const char*, float> { "lfBoost", 0.6f }, { "hfBoost", 0.5f }, { "hfAtten", 0.3f }, { "drive", 0.7f } })
            proc.apvts.getParameter (id)->setValueNotifyingHost (v);
        stage ("before the picture", 4000, {});
        juce::File f (png);
        f.deleteFile();
        juce::FileOutputStream o (f);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), o);
    }
    else
    {
    stage ("opening", 1500, {});
    stage ("still", 3000, {});
    stage ("turning LOW BOOST", 4000, [&] (double x) { turn ("lfBoost", x, 3.0); });
    stage ("turning HIGH BOOST", 4000, [&] (double x) { turn ("hfBoost", x, 3.0); });
    stage ("turning DRIVE", 4000, [&] (double x) { turn ("drive", x, 3.0); });
    stage ("turning OUTPUT", 4000, [&] (double x) { turn ("output", x, 3.0); });
    stage ("after", 2000, {});
    }
    stop = true;
    audio.join();
    win.setVisible (false);
    win.clearContentComponent();
    ed.reset();
    return 0;
}
