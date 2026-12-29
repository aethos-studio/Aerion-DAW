#pragma once
#include "../Devices/Device.h"
#include "../Devices/Recordings.h"
#include "MessagePump.h"

/** AerionBench --suite-plugins=<folder>[,<folder for pictures>]: the VST3 versions of the suite,
    loaded as any host does, next to the ones inside Aerion: the same settings, the same sound,
    a state that comes back, and a window. */
namespace SuitePluginCheck
{
    inline juce::AudioBuffer<float> play (juce::AudioProcessor& p, bool instrument)
    {
        constexpr int length = 96000, block = 512;
        p.setNonRealtime (true);
        p.setRateAndBufferSizeDetails (48000, block);
        p.prepareToPlay (48000, block);
        juce::AudioBuffer<float> out (2, length); out.clear();
        for (int at = 0; at < length; at += block)
        {
            const int n = juce::jmin (block, length - at);
            juce::AudioBuffer<float> b (juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), n); b.clear();
            juce::MidiBuffer m;
            if (instrument) { if (at == 0) for (int k : { 48, 55 }) m.addEvent (juce::MidiMessage::noteOn (1, k, 0.8f), 0); }
            else for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) b.setSample (c, i, 0.4f * std::sin (0.0288f * (float) (at + i)) * ((at + i) % 24000 < 6000 ? 1.0f : 0.05f));
            p.processBlock (b, m);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, at, b, c, 0, n);
        }
        p.releaseResources();
        return out;
    }

    inline int run (const juce::File& folder, const juce::File& pictures)
    {
        juce::VST3PluginFormat format;
        int failures = 0;
        for (auto& info : Devices::all())
        {
            juce::StringArray wrong;
            auto expect = [&] (bool ok, const juce::String& what) { if (! ok) wrong.add (what); };
            juce::OwnedArray<juce::PluginDescription> found;
            const auto file = folder.getChildFile (juce::String (info.name) + ".vst3");
            format.findAllTypesForFile (found, file.getFullPathName());
            juce::String detail;
            if (found.size() != 1) wrong.add ("not found");
            else
            {
                auto& d = *found[0];
                expect (d.name == info.name && d.isInstrument == info.instrument && d.manufacturerName == "Aethos Studio", "described as " + d.name + ", " + d.manufacturerName + (d.isInstrument ? ", instrument" : ", effect"));
                juce::String error;
                auto plugin = format.createInstanceFromDescription (d, 48000, 512, error);
                auto own = Devices::create (info.id);
                if (plugin == nullptr) wrong.add ("does not load: " + error);
                else
                {
                    int missing = 0;
                    std::map<juce::String, juce::AudioProcessorParameter*> theirs;
                    for (auto* p : plugin->getParameters()) theirs[p->getName (100)] = p;
                    for (auto* p : own->getParameters()) missing += theirs.count (p->getName (100)) == 0 ? 1 : 0;
                    expect (missing == 0, juce::String (missing) + " settings are missing");

                    for (auto* p : own->getParameters())   // both the same, and not as they were
                        if (auto* c = dynamic_cast<juce::AudioParameterFloat*> (p); c != nullptr && theirs.count (c->getName (100)) != 0 && ! c->paramID.contains ("gain") && ! c->paramID.contains ("tune"))
                        {
                            const float v = juce::jlimit (0.0f, 1.0f, p->getDefaultValue() * 0.9f + 0.03f);
                            p->setValueNotifyingHost (v); theirs[c->getName (100)]->setValueNotifyingHost (v);
                        }
                    pumpMessages (30);
                    const auto a = play (*own, info.instrument), b = play (*plugin, info.instrument);
                    const float x = Devices::gainToDb (a.getRMSLevel (0, 0, 96000)), y = Devices::gainToDb (b.getRMSLevel (0, 0, 96000));
                    detail << juce::String (x, 1) << " and " << juce::String (y, 1) << " dB";
                    expect (std::abs (x - y) < 0.6f, "sounds different");
                    expect (juce::String (info.id) == "tuner" || juce::String (info.id) == "sampler" || y > -60, "silent");   // a sampler with no file loaded is silent

                    juce::MemoryBlock state; plugin->getStateInformation (state);
                    auto again = format.createInstanceFromDescription (d, 48000, 512, error);
                    if (again != nullptr)
                    {
                        again->setStateInformation (state.getData(), (int) state.getSize());
                        pumpMessages (30);
                        juce::StringArray off; auto& p = plugin->getParameters(); auto& q = again->getParameters();
                        for (int i = 0; i < juce::jmin (p.size(), q.size()); ++i)
                            if (std::abs (p[i]->getValue() - q[i]->getValue()) > 0.002f && p[i]->getCurrentValueAsText() != q[i]->getCurrentValueAsText())   // whole numbers come back rounded
                                off.add (p[i]->getName (100) + " " + p[i]->getCurrentValueAsText() + " / " + q[i]->getCurrentValueAsText());
                        expect (off.isEmpty() && p.size() == q.size(), "settings do not come back: " + off.joinIntoString (", "));
                        if (std::unique_ptr<juce::AudioProcessorEditor> e { again->createEditorIfNeeded() })
                        {
                            detail << ", window " << e->getWidth() << " x " << e->getHeight();
                            expect (e->getWidth() > 300 && e->getHeight() > 200, "window size");
                        }
                        else wrong.add ("no window");
                    }
                    else wrong.add ("does not load twice");
                }
            }
            failures += wrong.isEmpty() ? 0 : 1;
            std::cout << "  " << juce::String (info.name).paddedRight (' ', 14) << (wrong.isEmpty() ? "ok  " : "FAILED  ") << detail << (wrong.isEmpty() ? "" : "  " + wrong.joinIntoString ("; ")) << std::endl;
        }
        juce::ignoreUnused (pictures);
        std::cout << failures << " failed" << std::endl;
        return failures;
    }
}
