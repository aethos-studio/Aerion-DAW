#include "OnnxRuntime.h"

#include <mutex>

namespace Aerion::AI
{
    juce::File OnnxRuntime::expectedLibrary()
    {
        auto overridePath = juce::SystemStats::getEnvironmentVariable ("AERION_ONNXRUNTIME", {});
        if (overridePath.isNotEmpty() && juce::File::isAbsolutePath (overridePath))
            return juce::File (overridePath);

        auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
       #if JUCE_WINDOWS
        return exe.getSiblingFile ("onnxruntime.dll");
       #elif JUCE_MAC
        // Inside a bundle: <app>/Contents/MacOS/<exe> -> <app>/Contents/Frameworks.
        auto contents = exe.getParentDirectory().getParentDirectory();
        if (contents.getFileName() == "Contents")
            return contents.getChildFile ("Frameworks/libonnxruntime.dylib");
        return exe.getSiblingFile ("libonnxruntime.dylib");   // console tools (tests)
       #else
        return exe.getSiblingFile ("libonnxruntime.so");
       #endif
    }

   #if AERION_LOCAL_AI
    namespace
    {
        std::once_flag loadOnce;
        RuntimeStatus status;
        std::atomic<bool> loaded { false };
        // Both are made once and deliberately never destroyed. At process exit
        // ONNX Runtime's own statics are torn down first; destroying the Env
        // after that touches a dead mutex and aborts ("mutex lock failed" on
        // macOS). The OS frees everything at exit anyway.
        juce::DynamicLibrary* library = nullptr;
        Ort::Env* environment = nullptr;

        void ORT_API_CALL logToAerion (void*, OrtLoggingLevel severity, const char* category,
                                      const char*, const char*, const char* message)
        {
            if (severity < ORT_LOGGING_LEVEL_WARNING)
                return;
            juce::Logger::writeToLog (juce::String ("ONNX Runtime ") + (category != nullptr ? category : "")
                                      + ": " + juce::String::fromUTF8 (message != nullptr ? message : ""));
        }

        void loadNow()
        {
            status.library = OnnxRuntime::expectedLibrary();

           #if JUCE_MAC && ! JUCE_ARM
            status.error = "Local AI needs a Mac with Apple silicon.";
            return;
           #endif

            if (! status.library.existsAsFile())
            {
                status.error = "The ONNX Runtime library is missing (" + status.library.getFullPathName() + ").";
                return;
            }

            // Full path: on Windows a plain "onnxruntime.dll" could find the older
            // copy Windows ML puts in System32.
            library = new juce::DynamicLibrary();
            if (! library->open (status.library.getFullPathName()))
            {
                status.error = "The ONNX Runtime library could not be loaded (" + status.library.getFullPathName() + ").";
                return;
            }

            using GetApiBase = const OrtApiBase* (ORT_API_CALL*) ();
            auto getApiBase = reinterpret_cast<GetApiBase> (library->getFunction ("OrtGetApiBase"));
            const OrtApiBase* base = getApiBase != nullptr ? getApiBase() : nullptr;
            if (base == nullptr)
            {
                status.error = "The ONNX Runtime library has no OrtGetApiBase.";
                return;
            }

            status.version = base->GetVersionString != nullptr ? juce::String (base->GetVersionString()) : juce::String();
            const OrtApi* api = base->GetApi (ORT_API_VERSION);
            if (api == nullptr)
            {
                status.error = "ONNX Runtime " + status.version + " is older than this build of Aerion needs ("
                               + juce::String (AERION_ORT_VERSION) + ").";
                return;
            }

            Ort::InitApi (api);

            try
            {
                environment = new Ort::Env (ORT_LOGGING_LEVEL_WARNING, "Aerion", logToAerion, nullptr);
            }
            catch (const std::exception& e)
            {
                status.error = "ONNX Runtime could not start: " + juce::String (e.what());
                return;
            }

            status.available = true;
            loaded.store (true);
            juce::Logger::writeToLog ("Local AI: ONNX Runtime " + status.version + " loaded from "
                                      + status.library.getFullPathName());
        }
    }

    const RuntimeStatus& OnnxRuntime::load()
    {
        std::call_once (loadOnce, []
        {
            loadNow();
            if (! status.available)
                juce::Logger::writeToLog ("Local AI: " + status.error);
        });
        return status;
    }

    bool OnnxRuntime::isLoaded() noexcept   { return loaded.load(); }

    Ort::Env& OnnxRuntime::env()
    {
        jassert (isLoaded());
        return *environment;
    }

    //==============================================================================
    int OnnxSession::defaultThreadCount()
    {
        // One per physical core: the threads run below normal priority (see
        // below), so audio and the UI still come first, and more than the
        // physical cores is no faster (8 cores: 6 threads 2.6 s a stem segment,
        // 8 threads 2.3 s, 12 or 16 threads 2.4-2.5 s). Small machines keep one
        // core free.
        const int cores = juce::SystemStats::getNumPhysicalCpus();
        return juce::jmax (1, cores > 4 ? cores : cores - 1);
    }

    namespace
    {
        /** ONNX Runtime's worker threads, made by Aerion so they run at low
            priority: a model run never takes CPU from the audio or the UI. */
        struct PoolThread final : public juce::Thread
        {
            PoolThread (OrtThreadWorkerFn f, void* p) : juce::Thread ("Aerion Local AI pool"), fn (f), param (p) {}
            void run() override   { fn (param); }
            OrtThreadWorkerFn fn;
            void* param;
        };

        OrtCustomThreadHandle createPoolThread (void*, OrtThreadWorkerFn fn, void* param)
        {
            auto* t = new PoolThread (fn, param);
            if (! t->startThread (juce::Thread::Priority::low))
            {
                delete t;
                return nullptr;
            }
            return reinterpret_cast<OrtCustomThreadHandle> (t);
        }

        void joinPoolThread (OrtCustomThreadHandle handle)
        {
            auto* t = reinterpret_cast<PoolThread*> (const_cast<OrtCustomHandleType*> (handle));
            if (t == nullptr)
                return;
            t->waitForThreadToExit (-1);   // ONNX Runtime has told it to finish
            delete t;
        }
    }

    OnnxSession::OnnxSession (const juce::File& modelFile, int intraOpThreads)
    {
        const auto& rt = OnnxRuntime::load();
        if (! rt.available)
            throw std::runtime_error (rt.error.toStdString());

        Ort::SessionOptions options;
        options.SetIntraOpNumThreads (juce::jmax (1, intraOpThreads));
        options.SetInterOpNumThreads (1);
        // Waiting pool threads sleep instead of spinning: as fast for these
        // models, and about a quarter less CPU (HTDemucs, 6 threads: 15.7 s of
        // CPU a segment spinning, 12.0 s not).
        options.AddConfigEntry ("session.intra_op.allow_spinning", "0");
        options.SetCustomCreateThreadFn (createPoolThread);
        options.SetCustomJoinThreadFn (joinPoolThread);
        options.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);
        // The CPU arena and memory-pattern planning keep every buffer a run has
        // ever needed. Without them HTDemucs peaks at about half the memory
        // (4.8 GB -> 2.4 GB for one segment) and runs as fast (LOCAL_AI_SPIKE.md).
        options.DisableCpuMemArena();
        options.DisableMemPattern();

       #if JUCE_WINDOWS
        session = std::make_unique<Ort::Session> (OnnxRuntime::env(), modelFile.getFullPathName().toWideCharPointer(), options);
       #else
        session = std::make_unique<Ort::Session> (OnnxRuntime::env(), modelFile.getFullPathName().toRawUTF8(), options);
       #endif
    }

    std::vector<std::string> OnnxSession::inputNames() const
    {
        Ort::AllocatorWithDefaultOptions allocator;
        std::vector<std::string> names;
        for (size_t i = 0; i < session->GetInputCount(); ++i)
            names.emplace_back (session->GetInputNameAllocated (i, allocator).get());
        return names;
    }

    std::vector<std::string> OnnxSession::outputNames() const
    {
        Ort::AllocatorWithDefaultOptions allocator;
        std::vector<std::string> names;
        for (size_t i = 0; i < session->GetOutputCount(); ++i)
            names.emplace_back (session->GetOutputNameAllocated (i, allocator).get());
        return names;
    }

    std::vector<Ort::Value> OnnxSession::run (const std::vector<const char*>& inNames,
                                              std::vector<Ort::Value>& inputs,
                                              const std::vector<const char*>& outNames,
                                              Progress* progress)
    {
        jassert (inNames.size() == inputs.size());
        Ort::RunOptions runOptions;

        if (progress != nullptr)
            progress->setCancelHook ([&runOptions] { runOptions.SetTerminate(); });

        struct ClearHook
        {
            Progress* p;
            ~ClearHook() { if (p != nullptr) p->setCancelHook (nullptr); }
        } clearHook { progress };

        return session->Run (runOptions, inNames.data(), inputs.data(), inputs.size(),
                             outNames.data(), outNames.size());
    }

   #else   // ! AERION_LOCAL_AI

    const RuntimeStatus& OnnxRuntime::load()
    {
        static const RuntimeStatus off { false, {}, "This build of Aerion has no Local AI.", {} };
        return off;
    }

    bool OnnxRuntime::isLoaded() noexcept   { return false; }

   #endif
}
