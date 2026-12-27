#pragma once
#include "Device.h"

/** What Aerion's own plugins are for and what each control does. The one source
    for the "?" page and the tooltips in their windows, and for the plugins
    chapter of the user manual (AerionBench --devices writes it). */
namespace Devices
{
struct Help
{
    struct Line { const char* title; const char* text; };
    const char* what;                 // one or two sentences
    std::vector<const char*> steps;   // how to start
    std::vector<Line> recipes;        // for a kind of music or a job
    std::vector<Line> controls;       // id (or "*suffix" for a group), what it does
};

const Help& helpFor (const juce::String& deviceId);
/** What one control does. */
juce::String helpFor (const juce::String& deviceId, const juce::String& parameterId);
}
