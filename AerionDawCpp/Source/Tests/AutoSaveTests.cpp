// The copy of the project kept for after a crash: complete, and written again
// only when something changed.

#include <JuceHeader.h>
#include "../AudioEngine.h"
#include "../ProjectData.h"

class AutoSaveTests final : public juce::UnitTest
{
public:
    AutoSaveTests() : juce::UnitTest ("Auto-save", "Aerion") {}

    void runTest() override
    {
        AudioEngineManager engine;
        ProjectData data;
        const auto file = engine.getRecoveryFile();
        const auto old = juce::Time (2020, 1, 1, 0, 0);
        auto save = [&] { engine.autoSave (&data); return engine.finishAutoSave (10000); };

        beginTest ("the copy is the whole project");
        auto* track = engine.addAudioTrack();
        track->setName ("Only in the copy");
        expect (save());
        expect (file.existsAsFile());
        {
            const auto saved = juce::File::createTempFile (".aerion");
            engine.saveProject (saved, &data);
            auto a = juce::parseXML (file), b = juce::parseXML (saved);
            expect (a != nullptr && b != nullptr && a->isEquivalentTo (b.get(), true), "as Save writes it");
            saved.deleteFile();
        }

        beginTest ("nothing is written while nothing changes");
        file.setLastModificationTime (old);
        expect (save());
        expect (file.getLastModificationTime() == old);

        beginTest ("a change is written");
        track->setName ("Changed");
        expect (save());
        expect (file.getLastModificationTime() != old);
        expect (file.loadFileAsString().contains ("Changed"));

        beginTest ("a copy that went missing is written again");
        file.deleteFile();
        expect (save());
        expect (file.existsAsFile());

        beginTest ("it opens again");
        engine.createNewProject();
        engine.loadProject (file, &data);
        bool found = false;
        for (auto* t : engine.getAudioTracks())
            found = found || t->getName() == "Changed";
        expect (found);
        file.deleteFile();
    }
};

static AutoSaveTests autoSaveTests;
