#pragma once
#include <JuceHeader.h>
#include <functional>

class AudioEngineManager;

// What the assistant can do in the open project.
namespace Aerion::Assistant
{
    struct Tool
    {
        juce::String name, title, description;
        juce::var schema;        // JSON Schema of the arguments
        bool readOnly = false;
    };
    const juce::Array<Tool>& tools();
    const Tool* findTool (const juce::String& name);

    struct ToolResult
    {
        juce::String text;
        bool isError = false;
        juce::MemoryBlock picture {};   // a JPEG for the model to look at, if any
    };

    /** The position (0 to 1) at which a parameter shows the wanted value, found
        by asking it what it shows: plugins seldom read text back reliably. */
    struct ValueSearch
    {
        bool matches = false;
        float position = 0;
        juce::String closest, lowest, highest;   // what it shows there and at its ends
    };
    ValueSearch findParameterValue (const std::function<juce::String (float position)>& show, const juce::String& wanted);

    using Reply = std::function<void (ToolResult)>;
    /** Asks the user; the answer is true for yes. */
    using Confirm = std::function<void (const juce::String& title, const juce::String& message,
                                        const juce::String& confirmText, std::function<void (bool)>)>;

    /** What break_down_song calls: a breakdown of the recording in an audio clip
        (AI/SongBreakdown.h), or why there is none. The main window sets it;
        without it the tool says that it is not available. */
    using SongListener = std::function<void (const tracktion::EditItemID& clip, std::function<void (const juce::var& found, const juce::String& error)>)>;
    void setSongListener (SongListener);

    /** Runs one tool on the open project. Message thread. `done` is called once,
        later when the user is asked first. */
    void runTool (AudioEngineManager&, const juce::String& name, const juce::var& arguments,
                  const Confirm& confirm, Reply done);
}
