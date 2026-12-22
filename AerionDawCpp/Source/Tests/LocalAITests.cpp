#include <JuceHeader.h>
#include "../AI/InferenceService.h"
#include "../AI/OnnxRuntime.h"

// Local AI (Milestone 7): the job service and the ONNX Runtime loader.
// The console runner never pumps the message loop, so Job::finished() is not
// called here; the tests read each job's state instead.

namespace
{
    using namespace Aerion::AI;

    bool waitFor (std::function<bool()> condition, int timeoutMs)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (! condition())
        {
            if (juce::Time::getMillisecondCounter() >= end)
                return false;
            juce::Thread::sleep (5);
        }
        return true;
    }

    /** A job that runs until cancelled (or for at most `maxMs`). */
    Job::Ptr spinningJob (std::atomic<bool>& started, bool cancelWithProject = true, int maxMs = 5000)
    {
        return Job::create ("spin", [&started, maxMs] (Progress& p)
        {
            started = true;
            const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) maxMs;
            while (! p.shouldCancel() && juce::Time::getMillisecondCounter() < end)
                juce::Thread::sleep (2);
            return juce::Result::ok();
        }, {}, cancelWithProject);
    }

    //==========================================================================
    // A minimal protobuf writer, enough for a one-node ONNX model.
    struct Proto
    {
        juce::MemoryOutputStream out;

        void varint (juce::uint64 v)
        {
            while (v >= 0x80) { out.writeByte ((char) ((v & 0x7f) | 0x80)); v >>= 7; }
            out.writeByte ((char) v);
        }
        Proto& integer (int field, juce::uint64 v)            { varint ((juce::uint64) (field << 3)); varint (v); return *this; }
        Proto& bytes (int field, const void* d, size_t n)    { varint ((juce::uint64) ((field << 3) | 2)); varint (n); out.write (d, n); return *this; }
        Proto& string (int field, const char* s)             { return bytes (field, s, std::strlen (s)); }
        Proto& message (int field, const Proto& m)           { return bytes (field, m.out.getData(), m.out.getDataSize()); }
        Proto& message (int field, const juce::MemoryBlock& m) { return bytes (field, m.getData(), m.getSize()); }
    };

    /** ONNX: y = Identity (x), both float[3]. */
    juce::MemoryBlock identityModel()
    {
        auto valueInfo = [] (const char* name)
        {
            Proto dim;    dim.integer (1, 3);                       // Dimension.dim_value
            Proto shape;  shape.message (1, dim);                   // TensorShapeProto.dim
            Proto tensor; tensor.integer (1, 1).message (2, shape); // elem_type FLOAT, shape
            Proto type;   type.message (1, tensor);                 // TypeProto.tensor_type
            Proto info;   info.string (1, name).message (2, type);  // ValueInfoProto
            return info.out.getMemoryBlock();
        };

        Proto node;  node.string (1, "x").string (2, "y").string (3, "id").string (4, "Identity");
        Proto graph; graph.message (1, node).string (2, "g").message (11, valueInfo ("x")).message (12, valueInfo ("y"));
        Proto opset; opset.string (1, "").integer (2, 13);
        Proto model; model.integer (1, 8).message (8, opset).message (7, graph);   // ir_version 8
        return model.out.getMemoryBlock();
    }
}

class LocalAITests final : public juce::UnitTest
{
public:
    LocalAITests() : juce::UnitTest ("Local AI", "Aerion") {}

    void runTest() override
    {
        beginTest ("no worker thread until the first job, and none after it goes idle");
        {
            InferenceService service;
            service.setIdleTimeoutMs (100);
            expect (! service.isWorkerRunning());

            std::atomic<int> runs { 0 };
            auto job = service.submit (Job::create ("count", [&] (Progress& p)
            {
                p.set (0.5, "halfway");
                ++runs;
                return juce::Result::ok();
            }));
            expect (service.waitUntilIdle (5000));
            expectEquals (runs.load(), 1);
            expect (job->getState() == Job::State::succeeded);
            expect (waitFor ([&] { return ! service.isWorkerRunning(); }, 3000), "the worker should end when idle");

            // A new job after the worker ended starts it again.
            auto again = service.submit (Job::create ("again", [] (Progress&) { return juce::Result::ok(); }));
            expect (service.waitUntilIdle (5000));
            expect (again->getState() == Job::State::succeeded);
        }

        beginTest ("jobs run one at a time, in order");
        {
            InferenceService service;
            juce::StringArray order;
            std::mutex m;
            std::atomic<int> concurrent { 0 }, maxConcurrent { 0 };
            for (int i = 0; i < 5; ++i)
                service.submit (Job::create ("job " + juce::String (i), [&, i] (Progress&)
                {
                    maxConcurrent = juce::jmax (maxConcurrent.load(), ++concurrent);
                    juce::Thread::sleep (5);
                    { std::scoped_lock sl (m); order.add (juce::String (i)); }
                    --concurrent;
                    return juce::Result::ok();
                }));
            expect (service.waitUntilIdle (5000));
            expectEquals (order.joinIntoString (","), juce::String ("0,1,2,3,4"));
            expectEquals (maxConcurrent.load(), 1);
        }

        beginTest ("cancel: running and queued jobs end as cancelled; a queued one never runs");
        {
            InferenceService service;
            std::atomic<bool> started { false }, queuedRan { false };
            auto running = service.submit (spinningJob (started));
            auto queued  = service.submit (Job::create ("queued", [&] (Progress&) { queuedRan = true; return juce::Result::ok(); }));
            expect (waitFor ([&] { return started.load(); }, 3000));
            queued->cancel();
            running->cancel();
            expect (service.waitUntilIdle (5000));
            expect (running->getState() == Job::State::cancelled);
            expect (queued->getState() == Job::State::cancelled);
            expect (! queuedRan.load());
        }

        beginTest ("a failing or throwing job is reported as failed");
        {
            InferenceService service;
            auto failing  = service.submit (Job::create ("fail",  [] (Progress&) { return juce::Result::fail ("no model"); }));
            auto throwing = service.submit (Job::create ("throw", [] (Progress&) -> juce::Result { throw std::runtime_error ("boom"); }));
            expect (service.waitUntilIdle (5000));
            expect (failing->getState() == Job::State::failed);
            expect (throwing->getState() == Job::State::failed);
        }

        beginTest ("another project cancels project jobs, not downloads");
        {
            InferenceService service;
            std::atomic<bool> s1 { false }, s2 { false };
            auto download = service.submit (spinningJob (s1, false, 300));
            auto analysis = service.submit (spinningJob (s2, true));
            expect (waitFor ([&] { return s1.load(); }, 3000));
            service.projectChanged();
            expect (service.waitUntilIdle (5000));
            expect (download->getState() == Job::State::succeeded, "a download goes on after a project change");
            expect (analysis->getState() == Job::State::cancelled);
        }

        beginTest ("destroying the service with work in flight returns promptly");
        {
            std::atomic<bool> started { false };
            const auto t0 = juce::Time::getMillisecondCounter();
            {
                InferenceService service;
                service.submit (spinningJob (started));
                service.submit (spinningJob (started));
                waitFor ([&] { return started.load(); }, 3000);
            }
            expect (juce::Time::getMillisecondCounter() - t0 < 4000);
        }

        beginTest ("progress cancel hook runs on cancel, and at once if already cancelled");
        {
            Progress p;
            int calls = 0;
            p.setCancelHook ([&] { ++calls; });
            p.cancel();
            expectEquals (calls, 1);
            p.setCancelHook (nullptr);
            p.setCancelHook ([&] { ++calls; });
            expectEquals (calls, 2);
        }

        beginTest ("ONNX Runtime loads and runs a model");
        {
            if (! OnnxRuntime::isCompiledIn())
            {
                logMessage ("Local AI is not compiled in; skipped.");
            }
            else if (! OnnxRuntime::expectedLibrary().existsAsFile())
            {
                logMessage ("No ONNX Runtime at " + OnnxRuntime::expectedLibrary().getFullPathName() + "; skipped.");
            }
            else
            {
                const auto& rt = OnnxRuntime::load();
                expect (rt.available, rt.error);
               #if AERION_LOCAL_AI
                expectEquals (rt.version, juce::String (AERION_ORT_VERSION));

                juce::TemporaryFile model (".onnx");
                expect (model.getFile().replaceWithData (identityModel().getData(), identityModel().getSize()));

                try
                {
                    OnnxSession session (model.getFile(), 1);
                    expect (session.inputNames() == std::vector<std::string> { "x" });
                    expect (session.outputNames() == std::vector<std::string> { "y" });

                    std::array<float, 3> data { 1.0f, -2.5f, 3.25f };
                    std::array<int64_t, 1> shape { 3 };
                    auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
                    std::vector<Ort::Value> inputs;
                    inputs.push_back (Ort::Value::CreateTensor<float> (memory, data.data(), data.size(), shape.data(), shape.size()));

                    Progress progress;
                    auto outputs = session.run ({ "x" }, inputs, { "y" }, &progress);
                    expectEquals ((int) outputs.size(), 1);
                    const float* y = outputs[0].GetTensorData<float>();
                    for (size_t i = 0; i < data.size(); ++i)
                        expectEquals (y[i], data[i]);
                }
                catch (const std::exception& e)
                {
                    expect (false, juce::String ("ONNX Runtime error: ") + e.what());
                }
               #endif
            }
        }
    }
};

static LocalAITests localAITests;
