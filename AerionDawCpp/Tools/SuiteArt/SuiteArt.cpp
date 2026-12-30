// Renders the pictures of the Aetheris Suite into Resources/Suite.
// Built with -DAERION_BUILD_SUITE_ART=ON; run only when the pictures change.
//   AerionSuiteArt --out=<folder> [--only=metal|land|land:winter-loch|folk|folk:fiddle] [--samples=400] [--scale=1]
#include <juce_gui_basics/juce_gui_basics.h>
#include "Tracer.h"
#include "Kit.h"
#include "Gear.h"
#include <iostream>

namespace Art
{
void save (const juce::Image& im, const juce::File& f)
{
    f.deleteFile(); juce::FileOutputStream o (f);
    if (f.hasFileExtension ("jpg")) { juce::JPEGImageFormat j; j.setQuality (0.9f); j.writeImageToStream (im, o); }
    else { juce::PNGImageFormat p; p.writeImageToStream (im, o); }
}
}
#include "Lands.h"
#include "Folk.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ArgumentList args (argc, argv);
    const juce::File out (args.getValueForOption ("--out")); out.createDirectory();
    const auto only = args.getValueForOption ("--only");
    const int samples = args.containsOption ("--samples") ? args.getValueForOption ("--samples").getIntValue() : 400;
    const float scale = args.containsOption ("--scale") ? args.getValueForOption ("--scale").getFloatValue() : 1.0f;
    for (const char* name : { "rock", "metal", "amp", "bass", "guitar", "acoustic", "knob" })
        if (only.isEmpty() || only.contains (name))
        {
            const auto start = juce::Time::getMillisecondCounter();
            const juce::String n (name);
            if (n == "amp") Art::renderAmp (out, samples, scale);
            else if (n == "bass") Art::renderBass (out, samples, scale);
            else if (n == "guitar") Art::renderGuitar (out, samples, scale);
            else if (n == "acoustic") Art::renderAcoustic (out, samples, scale);
            else if (n == "knob") Art::renderKnob (out, samples, scale);
            else Art::renderKit (n, out, samples, scale);
            std::cout << name << " " << (juce::Time::getMillisecondCounter() - start) / 1000 << " s\n";
        }
    if (only.isEmpty() || only.contains ("land"))   // --only=land: all of them; --only=land:winter-loch: one
        Art::renderLands (out, only.fromFirstOccurrenceOf (":", false, false), std::max (1, samples / 25), scale);
    if (only.isEmpty() || only.startsWith ("folk"))
        Art::renderFolk (out, only.fromFirstOccurrenceOf (":", false, false), samples, scale);
    return 0;
}
