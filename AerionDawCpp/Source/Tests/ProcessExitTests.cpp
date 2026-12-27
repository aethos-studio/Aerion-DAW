// Aerion's process always ends (ProcessExit.h). Each case runs in a child
// process, "AerionTests --exit-stuck <now|after>", whose normal exit would hang.

#include <JuceHeader.h>

class ProcessExitTests final : public juce::UnitTest
{
public:
    ProcessExitTests() : juce::UnitTest ("Process exit", "Aerion") {}

    void runTest() override
    {
        beginTest ("the process ends although something waits forever at exit");
        expect (childEnds ("now"));

        beginTest ("the process ends although closing down hangs");
        expect (childEnds ("after"));
    }

private:
    static bool childEnds (const juce::String& how)
    {
        juce::ChildProcess child;
        const juce::StringArray command { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                                          "--exit-stuck", how };
        if (! child.start (command, 0))
            return false;
        const bool ended = child.waitForProcessToFinish (10000);
        if (! ended)
            child.kill();
        return ended && child.getExitCode() == (how == "now" ? 7u : 0u);
    }
};

static ProcessExitTests processExitTests;
