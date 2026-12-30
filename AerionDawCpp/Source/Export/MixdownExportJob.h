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
    /** Only these clips, as they sound before the track's plugins, fader, mute and
        output. Needs the Edit copy. Before start(). */
    void renderOnly (const juce::Array<tracktion::EditItemID>& clips);
    void cancel();
    void waitForCancel();
    bool isRunning() const;
    /** True once the render thread has delivered its result (also after a
        cancel), or if it never started; destroying the job then does not wait. */
    bool hasFinished() const   { return renderThread == nullptr || ! renderThread->isThreadRunning(); }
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

    /** Runs the render. te::EditRenderer does the same on a std::thread, but its
        cancel can hang: the render hands work to the message thread and waits
        for it, for ever if the message thread is waiting for the render to end.
        On a juce::Thread that wait is given up once the thread is told to exit. */
    struct RenderThread : public juce::Thread
    {
        using Finished = std::function<void (const juce::String& error)>;

        RenderThread (const tracktion::Renderer::Parameters&, Finished);
        ~RenderThread() override;   // on the message thread; ends the render and waits for it
        void run() override;

        std::atomic<float> progress { 0.0f };
        std::atomic<bool> cancelled { false };

    private:
        std::unique_ptr<tracktion::Edit::ScopedRenderStatus> renderStatus;
        std::unique_ptr<tracktion::Renderer::RenderTask> task;
        Finished finished;
    };
    std::unique_ptr<RenderThread> renderThread;

    juce::ListenerList<Listener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixdownExportJob)
    JUCE_DECLARE_WEAK_REFERENCEABLE (MixdownExportJob)
};
