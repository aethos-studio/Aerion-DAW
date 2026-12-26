#pragma once
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>

class MixdownExportJob
{
public:
    struct Result
    {
        bool ok = false;
        juce::String error;
        juce::File outputFile;
    };

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void exportProgress (float progress01) = 0;
        virtual void exportFinished (const Result&) = 0;
    };

    MixdownExportJob (tracktion::Engine& engine,
                      tracktion::Edit& editToRender,
                      const juce::File& destination,
                      tracktion::TimeRange rangeToRender,
                      double sampleRate,
                      int numChannels,
                      int tailMs,
                      int trackIndex = -1,
                      bool useEditCopy = true);

    ~MixdownExportJob();

    void start();
    /** 32-bit float samples in a WAV file, which keep levels above 0 dB. Before start(). */
    void useFloatSamples()   { cachedParams.bitDepth = 32; }
    void cancel();
    void waitForCancel();
    bool isRunning() const;
    /** True once the render thread has delivered its result (also after a
        cancel), or if it never started; destroying the job then does not wait. */
    bool hasFinished() const   { return renderHandle == nullptr || finishedFlag->load(); }
    float getProgress() const;
    juce::String getInitError() const { return initError; }
    bool isValid() const { return initError.isEmpty() && paramsReady; }

    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

private:
    tracktion::Engine& engine;
    juce::File destFile;
    juce::String initError;
    int trackIndex { -1 };

    tracktion::Renderer::Parameters cachedParams;
    bool paramsReady = false;

    std::unique_ptr<tracktion::Edit> renderEditCopy;
    std::shared_ptr<tracktion::EditRenderer::Handle> renderHandle;
    std::shared_ptr<std::atomic<bool>> finishedFlag = std::make_shared<std::atomic<bool>> (false);

    juce::ListenerList<Listener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixdownExportJob)
    JUCE_DECLARE_WEAK_REFERENCEABLE (MixdownExportJob)
};
