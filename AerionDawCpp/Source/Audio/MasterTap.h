#pragma once

#include <JuceHeader.h>
#include "OutputTap.h"
#include <tracktion_engine/playback/graph/tracktion_TracktionEngineNode.h>
#include <tracktion_engine/playback/graph/tracktion_PluginNode.h>
#include <tracktion_engine/playback/graph/tracktion_FadeInOutNode.h>
#include <tracktion_engine/playback/graph/tracktion_ModifierNode.h>
#include <tracktion_engine/playback/graph/tracktion_EditNodeBuilder.h>

// The metronome is its own bus. Tracktion adds the click to the output device
// after the master inserts and fader, so the inserts never hear it, but
// anything reading the device output (the master meter, loudness, spectrum and
// phase correlation) did. This node sits on the master chain just before the
// click is summed in, through EditNodeBuilder::insertOptionalLastStageNode, and
// feeds the analysers from there: they now measure the master bus only.

namespace Aerion
{

class MasterTapNode final : public tracktion::graph::Node
{
public:
    MasterTapNode (std::unique_ptr<tracktion::graph::Node> inputNode, OutputTap& outputTap)
        : input (std::move (inputNode)), tap (outputTap)
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::no, tracktion::graph::AllocateAudioBuffer::no });
    }

    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        if (props.nodeID != 0)
            tracktion::hash_combine (props.nodeID, static_cast<size_t> (0x4165726d54617031ull)); // "AerMTap1"
        return props;
    }

    std::vector<tracktion::graph::Node*> getDirectInputNodes() override   { return { input.get() }; }
    bool isReadyToProcess() override                                     { return input->hasProcessed(); }

    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo& info) override
    {
        tap.prepareIfRateChanged (info.sampleRate);
    }

    void process (ProcessContext& pc) override
    {
        auto source = input->getProcessedOutput();
        setAudioOutput (input.get(), source.audio);
        if (input->numOutputNodes == 1)
            pc.buffers.midi.swapWith (source.midi);
        else
            pc.buffers.midi.copyFrom (source.midi);

        const int channels = (int) juce::jmin (2u, source.audio.getNumChannels());
        const int frames = (int) source.audio.getNumFrames();
        if (channels <= 0 || frames <= 0)
            return;
        const float* pointers[2] = { source.audio.getChannel (0).data.data,
                                     source.audio.getChannel ((choc::buffer::ChannelCount) (channels - 1)).data.data };
        tap.measure (pointers, channels, frames);
    }

    /** True for the master chain of the main output: Tracktion ends it with the
        master plugin list (whose last plugin is the master volume), wrapped at
        most in modifier and fade nodes. Other output devices end in a plain sum. */
    static bool isMasterChain (tracktion::graph::Node* node)
    {
        for (int depth = 0; node != nullptr && depth < 8; ++depth)
        {
            if (dynamic_cast<tracktion::engine::PluginNode*> (node) != nullptr)
                return true;
            const bool wrapper = dynamic_cast<tracktion::engine::FadeInOutNode*> (node) != nullptr
                              || dynamic_cast<tracktion::engine::ModifierNode*> (node) != nullptr;
            if (! wrapper)
                return false;
            auto inputs = node->getDirectInputNodes();
            node = inputs.empty() ? nullptr : inputs.front();
        }
        return false;
    }

private:
    std::unique_ptr<tracktion::graph::Node> input;
    OutputTap& tap;
};

/** Puts a MasterTapNode feeding `tap` on the main output's master chain of
    every playback graph built from now on. */
inline void installMasterTapHook (OutputTap& tap)
{
    auto* t = &tap;
    tracktion::engine::EditNodeBuilder::insertOptionalLastStageNode = [t] (std::unique_ptr<tracktion::graph::Node> input)
        -> std::unique_ptr<tracktion::graph::Node>
    {
        // Only the main output's master chain; other output devices pass by.
        if (input == nullptr || ! MasterTapNode::isMasterChain (input.get()))
            return input;
        return std::make_unique<MasterTapNode> (std::move (input), *t);
    };
}

inline void removeMasterTapHook()
{
    tracktion::engine::EditNodeBuilder::insertOptionalLastStageNode
        = [] (std::unique_ptr<tracktion::graph::Node> input) { return input; };
}

} // namespace Aerion
