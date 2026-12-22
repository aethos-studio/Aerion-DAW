#pragma once
#include <JuceHeader.h>
#include "Job.h"

#ifndef AERION_LOCAL_AI
 #define AERION_LOCAL_AI 0   // set by aerion_use_local_ai() in CMakeLists.txt
#endif

#if AERION_LOCAL_AI
 // ORT_API_MANUAL_INIT is defined for the whole target (CMakeLists.txt,
 // aerion_use_local_ai): Aerion does not link ONNX Runtime but loads it.
 #include <onnxruntime_cxx_api.h>
#endif

// ONNX Runtime (MIT), loaded at run time. Nothing of it is loaded until the
// first call to OnnxRuntime::load(), which an AI job makes on the worker thread.
namespace Aerion::AI
{
    struct RuntimeStatus
    {
        bool         available = false;
        juce::String version;     // the loaded library's version, e.g. "1.32.0"
        juce::String error;       // why it is not available
        juce::File   library;     // where it was looked for
    };

    class OnnxRuntime
    {
    public:
        /** Whether this build has Local AI at all (AERION_ENABLE_LOCAL_AI). */
        static constexpr bool isCompiledIn() noexcept   { return AERION_LOCAL_AI != 0; }

        /** Where the library is expected: next to the executable on Windows,
            in the bundle's Frameworks folder on macOS. The environment variable
            AERION_ONNXRUNTIME overrides it (a full path, for development). */
        static juce::File expectedLibrary();

        /** Loads the library and sets up the C++ API, the first time; later calls
            return the same result. Thread-safe. Can take a few hundred ms. */
        static const RuntimeStatus& load();

        /** True once load() succeeded. Does not load anything. */
        static bool isLoaded() noexcept;

       #if AERION_LOCAL_AI
        /** The process-wide environment (logging to Aerion's log). load() first. */
        static Ort::Env& env();
       #endif
    };

   #if AERION_LOCAL_AI
    /** One model, loaded for inference on the CPU. Create and use it on the
        worker thread; it is not shared between threads. */
    class OnnxSession
    {
    public:
        /** Throws Ort::Exception (or std::runtime_error if the runtime is not
            available) when the model cannot be loaded. */
        explicit OnnxSession (const juce::File& modelFile, int intraOpThreads = defaultThreadCount());

        Ort::Session& get() noexcept   { return *session; }

        std::vector<std::string> inputNames() const;
        std::vector<std::string> outputNames() const;

        /** Runs the model. A cancel through `progress` (if given) ends the call
            early, which ONNX Runtime reports as an exception; callers check
            progress.shouldCancel() when they catch it. */
        std::vector<Ort::Value> run (const std::vector<const char*>& inputNames,
                                     std::vector<Ort::Value>& inputs,
                                     const std::vector<const char*>& outputNames,
                                     Progress* progress = nullptr);

        /** Physical cores minus two (at least one), so playback keeps headroom
            while a model runs. */
        static int defaultThreadCount();

    private:
        std::unique_ptr<Ort::Session> session;
    };
   #endif
}
