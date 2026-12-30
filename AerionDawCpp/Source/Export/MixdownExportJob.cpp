#include "MixdownExportJob.h"
#include "../AudioEngine.h"

namespace te = tracktion;

static te::Renderer::Parameters makeParamsForMixdown (te::Engine& engine,
                                                     te::Edit& edit,
                                                     const juce::File& dest,
                                                     te::TimeRange range,
                                                     double sampleRate,
                                                     int channels,
                                                     int tailMs,
                                                     int trackIndex = -1)
{
    juce::Logger::writeToLog ("makeParamsForMixdown: range=" + juce::String (range.getStart().inSeconds())
                             + "-" + juce::String (range.getEnd().inSeconds())
                             + " sr=" + juce::String (sampleRate)
                             + " ch=" + juce::String (channels)
                             + " tail=" + juce::String (tailMs));

    te::Renderer::Parameters p (engine);
    p.edit = &edit;
    p.destFile = dest;

    // Source: master mix or single track
    p.category = te::ProjectItem::Category::none;
    p.createMidiFile = false;

    if (trackIndex >= 0)
    {
        // Render only the specified track
        auto allTracks = te::getAllTracks (edit);
        if (trackIndex < allTracks.size())
        {
            juce::BigInteger bits;
            bits.setBit (trackIndex);
            p.tracksToDo = bits;
            p.separateTracks = false;
            p.useMasterPlugins = false;
            juce::Logger::writeToLog ("makeParamsForMixdown: rendering track index " + juce::String (trackIndex) + " only");
        }
        else
        {
            // Fallback to all tracks if index is out of range
            p.tracksToDo = te::toBitSet (te::getAllTracks (edit));
            p.separateTracks = false;
            p.useMasterPlugins = true;
            juce::Logger::writeToLog ("makeParamsForMixdown: trackIndex out of range, falling back to master mix");
        }
    }
    else
    {
        // CRITICAL FIX 1: Set tracksToDo to all tracks. Without this, RenderPass::initialise()
        // checks tracksToDo.countNumberOfSetBits() > 0 and silently skips rendering if zero bits are set.
        p.tracksToDo = te::toBitSet (te::getAllTracks (edit));
        p.separateTracks = false;
        p.useMasterPlugins = true;
        juce::Logger::writeToLog ("makeParamsForMixdown: tracksToDo set to master mix");
    }

    // CRITICAL FIX 2: Disable checkNodesForAudio to prevent silent failure when render graph
    // reports no audio nodes. This check was causing renders to appear to finish without error
    // but with no output file.
    p.checkNodesForAudio = false;
    juce::Logger::writeToLog ("makeParamsForMixdown: checkNodesForAudio disabled");

    // Re-enable plugins (were disabled as workaround for EditRenderJob pooling crashes).
    // With EditRenderer::render(), each render job is independent and thread-safe.
    p.usePlugins = true;
    juce::Logger::writeToLog ("makeParamsForMixdown: plugins enabled");

    // Bounds
    p.time = range;
    if (tailMs > 0)
    {
        auto tailSecs = tailMs / 1000.0;
        p.endAllowance = te::TimeDuration::fromSeconds (tailSecs);
        juce::Logger::writeToLog ("makeParamsForMixdown: endAllowance set to " + juce::String (tailSecs) + "s");
    }

    // Format / quality
    p.sampleRateForAudio = sampleRate > 0 ? sampleRate : 44100.0;
    p.bitDepth = 24;
    p.mustRenderInMono = (juce::jlimit (1, 2, channels) == 1);

    // Use the extension to choose the format.
    p.audioFormat = engine.getAudioFileFormatManager().getFormatFromFileName (dest);
    if (p.audioFormat == nullptr)
    {
        juce::Logger::writeToLog ("makeParamsForMixdown: format not found, using WAV");
        p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    }

    juce::Logger::writeToLog ("makeParamsForMixdown: complete, audioFormat=" + juce::String ((int64_t) p.audioFormat));

    return p;
}

MixdownExportJob::MixdownExportJob (te::Engine& e,
                                    te::Edit& editToRender,
                                    const juce::File& destination,
                                    te::TimeRange rangeToRender,
                                    double sampleRate,
                                    int numChannels,
                                    int tailMs,
                                    int trackIdx,
                                    bool useEditCopy)
    : engine (e),
      destFile (destination),
      trackIndex (trackIdx),
      cachedParams (e)
{
    juce::Logger::writeToLog ("MixdownExportJob: ctor entry, useEditCopy=" + juce::String ((int) useEditCopy));

    te::Edit* editPtr = &editToRender;

    if (useEditCopy)
    {
        // Create an Edit copy for thread-safe rendering. The live UI Edit can be
        // mutated by the UI thread, causing crashes when rendering on a background thread.
        // Snapshot state and render a dedicated EditRole::forRendering copy instead.
        juce::Logger::writeToLog ("MixdownExportJob: creating Edit copy for rendering");
        try
        {
            juce::Logger::writeToLog ("MixdownExportJob: about to createXml");
            editToRender.flushState();
            if (auto xml = editToRender.state.createXml())
            {
                juce::Logger::writeToLog ("MixdownExportJob: XML created, loading edit from state");
                auto vt = juce::ValueTree::fromXml (*xml);
                renderEditCopy = AudioEngineManager::loadEdit (engine, vt, te::Edit::forRendering);
                if (renderEditCopy != nullptr)
                {
                    editPtr = renderEditCopy.get();
                    juce::Logger::writeToLog ("MixdownExportJob: Edit copy created successfully");
                }
                else
                {
                    juce::Logger::writeToLog ("MixdownExportJob: loadEditFromState returned nullptr");
                }
            }
            else
            {
                juce::Logger::writeToLog ("MixdownExportJob: editToRender.state.createXml() returned nullptr");
            }
        }
        catch (const std::exception& ex)
        {
            juce::Logger::writeToLog ("MixdownExportJob: std::exception while creating Edit copy: " + juce::String (ex.what()));
        }
        catch (...)
        {
            juce::Logger::writeToLog ("MixdownExportJob: unknown exception while creating Edit copy");
        }

        if (editPtr == &editToRender)
        {
            initError = "Failed to create an Edit copy for offline rendering.";
            juce::Logger::writeToLog ("MixdownExportJob: Edit copy failed, error=" + initError);
            return;
        }
    }

    juce::Logger::writeToLog ("MixdownExportJob: about to create render params");
    cachedParams = makeParamsForMixdown (engine, *editPtr, destFile, rangeToRender, sampleRate, numChannels, tailMs, trackIndex);
    paramsReady = true;

    juce::Logger::writeToLog ("MixdownExportJob: ctor complete, ready to render");
}

void MixdownExportJob::renderOnly (const juce::Array<te::EditItemID>& clips)
{
    if (renderEditCopy == nullptr)
        return;

    for (auto* t : te::getAllTracks (*renderEditCopy))
    {
        for (int i = t->pluginList.size(); --i >= 0;)
            t->pluginList[i]->removeFromParent();
        t->setMute (false);
        t->setSolo (false);
        t->setSoloIsolate (false);
        if (auto* at = dynamic_cast<te::AudioTrack*> (t))
            at->getOutput().setOutputToDefaultDevice (false);
    }
    for (auto id : clips)
        if (auto* c = te::findClipForID (*renderEditCopy, id))
            cachedParams.allowedClips.add (c);
}

MixdownExportJob::~MixdownExportJob()
{
    // Cancel and join the render thread before destroying renderEditCopy.
    // The order is important: renderThread must be destroyed before renderEditCopy.
    renderThread.reset();
}

MixdownExportJob::RenderThread::RenderThread (const te::Renderer::Parameters& params, Finished f)
    : juce::Thread ("Aerion render"),
      renderStatus (std::make_unique<te::Edit::ScopedRenderStatus> (*params.edit, false)),   // must not reallocate: released off the message thread
      task (te::render_utils::createRenderTask (params, {}, &progress, nullptr)),
      finished (std::move (f))
{
}

MixdownExportJob::RenderThread::~RenderThread()
{
    // Only here is the thread told to exit: the message thread is in this call,
    // so it cannot be running what the render has just stopped waiting for.
    cancelled = true;
    stopThread (-1);
    task.reset();   // what an interrupted render leaves is freed on this thread
}

void MixdownExportJob::RenderThread::run()
{
    while (! cancelled && task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}

    const auto error = cancelled ? juce::String ("Cancelled") : task->errorMessage;

    // Closes the file before anyone is told. Needs the message thread, so not
    // when that one is waiting for this to end.
    if (! threadShouldExit())
        task.reset();
    renderStatus.reset();
    finished (error);
}

void MixdownExportJob::start()
{
    juce::Logger::writeToLog ("MixdownExportJob::start() called");
    if (!paramsReady || renderThread != nullptr)
    {
        juce::Logger::writeToLog ("MixdownExportJob::start() - not ready or already started");
        return;
    }

    juce::WeakReference<MixdownExportJob> weakThis (this);

    renderThread = std::make_unique<RenderThread> (
        cachedParams,
        [weakThis, file = cachedParams.destFile] (const juce::String& error)
        {
            juce::MessageManager::callAsync ([weakThis, file, error]
            {
                auto* self = weakThis.get();
                if (self == nullptr)
                    return;

                Result r;
                r.outputFile = file;
                if (error.isEmpty())
                {
                    r.ok = file.existsAsFile();
                    if (!r.ok)
                        r.error = "Output file missing after render";
                    juce::Logger::writeToLog ("MixdownExportJob::jobFinished - render succeeded, file exists");
                }
                else
                {
                    r.error = error;
                    juce::Logger::writeToLog ("MixdownExportJob::jobFinished - render failed: " + r.error);
                }

                juce::Logger::writeToLog ("MixdownExportJob::jobFinished - notifying listeners, ok=" + juce::String ((int) r.ok));

                self->listeners.call ([&] (Listener& l)
                {
                    l.exportProgress (1.0f);
                    l.exportFinished (r);
                });

                juce::Logger::writeToLog ("MixdownExportJob::jobFinished - complete");
            });
        });

    renderThread->startThread();
    juce::Logger::writeToLog ("MixdownExportJob::start() - render started");
}

void MixdownExportJob::cancel()
{
    juce::Logger::writeToLog ("MixdownExportJob: cancel() called");
    if (renderThread)
        renderThread->cancelled = true;
}

void MixdownExportJob::waitForCancel()
{
    juce::Logger::writeToLog ("MixdownExportJob: waitForCancel() begin");
    renderThread.reset();   // waits for the thread
    juce::Logger::writeToLog ("MixdownExportJob: waitForCancel() end");
}

bool MixdownExportJob::isRunning() const
{
    return renderThread != nullptr && renderThread->progress < 1.0f;
}

float MixdownExportJob::getProgress() const
{
    if (renderThread)
        return renderThread->progress;
    return 0.0f;
}

