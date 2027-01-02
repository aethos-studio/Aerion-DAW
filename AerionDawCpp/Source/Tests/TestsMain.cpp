#include <JuceHeader.h>
#include "../ProcessExit.h"
#include <iostream>
#if JUCE_MSVC
 #include <crtdbg.h>
#endif
#include "../ProjectData.h"
#include "../Keymap.h"
#include "../UI/GraphicsEngine.h"
#include "../UI/UiScale.h"
#include "../UI/Dialogs.h"
#include "../CrashReporter.h"
#include "../Export/ExportFileName.h"
#include "../UserManual.h"
#include "../Updates/UpdateChecker.h"
#include "../Updates/Downloader.h"
#include "../AI/ModelRegistry.h"
#include "../AI/ClipAnalysis.h"
#include "../AI/ClipToMidi.h"
#include "../AI/ClipStems.h"
#include "../AI/SongBreakdown.h"
#include "../Score/GuitarPro.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
#endif

//==============================================================================
// Aerion smoke tests (Milestone 5).
//
// First-pass coverage: ProjectData tree round-trip and AerionKeymap
// serialisation/conflict logic. Run headless via the AerionTests console
// target (ctest), so nothing here may open windows or audio devices.

class ProjectDataTests final : public juce::UnitTest
{
public:
    ProjectDataTests() : juce::UnitTest ("ProjectData", "Aerion") {}

    void runTest() override
    {
        beginTest ("constructor seeds project defaults");
        {
            ProjectData pd;
            auto& tree = pd.getProjectTree();
            expect (tree.hasType (IDs::Project));
            expect (tree.getChildWithName (IDs::Tracks).isValid());
            expect (tree.getChildWithName (IDs::AuxTracks).isValid());
            expect ((bool) tree.getProperty (IDs::snapEnabled));
            expectEquals ((double) tree.getProperty (IDs::snapInterval), 1.0);
            expect ((bool) tree.getProperty (IDs::autoCrossfadeEnabled));
            expectEquals ((int) tree.getProperty (IDs::autoCrossfadeMaxMs), 120);
        }

        beginTest ("XML round-trip preserves the full tree");
        {
            ProjectData pd;
            pd.createMockData();
            const auto& original = pd.getProjectTree();

            const auto xmlText = original.toXmlString();
            expect (xmlText.isNotEmpty());

            const auto xml = juce::XmlDocument::parse (xmlText);
            expect (xml != nullptr, "round-trip XML must parse");

            const auto reloaded = juce::ValueTree::fromXml (*xml);
            expect (reloaded.isValid());
            expect (reloaded.isEquivalentTo (original),
                    "reloaded tree must be equivalent to the original");
        }

        beginTest ("getTrackTree resolves tracks by id");
        {
            ProjectData pd;
            pd.createMockData();

            auto lead = pd.getTrackTree (1);
            expect (lead.isValid());
            expectEquals (lead.getProperty (IDs::name).toString(),
                          juce::String ("Lead Vocal"));

            auto drumBus = pd.getTrackTree (juce::String ("4"));
            expect (drumBus.isValid());
            expectEquals (drumBus.getProperty (IDs::type).toString(),
                          juce::String ("folder"));

            expect (! pd.getTrackTree (999).isValid(),
                    "unknown id must return an invalid tree");
        }

        beginTest ("track properties survive the round-trip");
        {
            ProjectData pd;
            pd.createMockData();

            const auto xml = juce::XmlDocument::parse (pd.getProjectTree().toXmlString());
            const auto reloaded = juce::ValueTree::fromXml (*xml);

            auto tracks = reloaded.getChildWithName (IDs::Tracks);
            expectEquals (tracks.getNumChildren(), 4);

            auto t1 = tracks.getChild (0);
            expectEquals ((float) t1.getProperty (IDs::level), 75.0f);
            expect (t1.getChildWithName (IDs::Regions).getNumChildren() == 2);
            expect (t1.getChildWithName (IDs::Inserts).getNumChildren() == 2);
            expect (t1.getChildWithName (IDs::Sends).getNumChildren() == 1);
        }
    }
};

//==============================================================================
class KeymapTests final : public juce::UnitTest
{
public:
    KeymapTests() : juce::UnitTest ("AerionKeymap", "Aerion") {}

    void runTest() override
    {
        beginTest ("defaults bind every rebindable action");
        {
            AerionKeymap km;
            for (auto& a : AerionActionCatalog::actions())
                // An empty default is deliberate (Detect Tempo, Detect Key): the
                // user binds it in Keyboard Shortcuts if they want one.
                if (a.rebindable && a.defaultKey.isNotEmpty())
                    expect (km.get (a.id).isValid(),
                            "missing default binding for " + a.id);
        }

        beginTest ("matches() honours default bindings, case-insensitively");
        {
            AerionKeymap km;
            const auto ctrlS = juce::KeyPress::createFromDescription ("command + S");
            expect (km.matches ("file.save", ctrlS));
            expect (! km.matches ("file.open", ctrlS));

            // 'q' vs 'Q' must hit the same binding (sameKey normalisation).
            expect (km.matches ("pianoRoll.quantize",
                                juce::KeyPress::createFromDescription ("Q")));
            expect (km.matches ("pianoRoll.quantize",
                                juce::KeyPress::createFromDescription ("q")));
        }

        beginTest ("conflict detection finds duplicate bindings");
        {
            AerionKeymap km;
            const auto ctrlS = juce::KeyPress::createFromDescription ("command + S");

            auto before = km.conflicts (ctrlS, "file.save");
            expect (before.isEmpty(), "default keymap must have no conflicts on command+S");

            km.set ("track.mute", ctrlS);
            auto after = km.conflicts (ctrlS, "track.mute");
            expect (after.contains ("file.save"),
                    "rebinding track.mute to command+S must conflict with file.save");
        }

        beginTest ("export / import round-trip preserves custom bindings");
        {
            AerionKeymap km;
            const auto custom = juce::KeyPress::createFromDescription ("ctrl + shift + P");
            km.set ("transport.playStop", custom);

            auto file = juce::File::createTempFile (".aerionkeys");
            expect (km.exportToFile (file), "export must succeed");

            AerionKeymap restored;
            expect (restored.importFromFile (file), "import must succeed");
            expect (restored.matches ("transport.playStop", custom),
                    "custom binding must survive the round-trip");
            expect (restored.matches ("file.save",
                                      juce::KeyPress::createFromDescription ("command + S")),
                    "untouched bindings must stay at defaults");

            file.deleteFile();
        }

        beginTest ("defaults use Command, which is Ctrl on Windows and Cmd on macOS");
        {
            AerionKeymap km;
            for (auto* id : { "file.new", "file.open", "file.save", "edit.undo", "edit.redo", "transport.record",
                              "pianoRoll.selectAll", "pianoRoll.copy", "pianoRoll.cut", "pianoRoll.paste" })
                expect (km.get (id).getModifiers().isCommandDown(), juce::String (id) + " must use Command");

            const auto deleteKey = km.get ("clip.delete").getKeyCode();
           #if JUCE_MAC
            expectEquals (deleteKey, juce::KeyPress::backspaceKey);   // the key labelled Delete on a Mac
           #else
            expectEquals (deleteKey, juce::KeyPress::deleteKey);
           #endif
        }

        beginTest ("menus show keys the platform's way");
        {
            AerionKeymap km;
           #if JUCE_MAC
            expect (km.menuHint ("edit.redo").contains (juce::String::fromUTF8 (u8"⌘")), km.menuHint ("edit.redo"));
           #else
            expectEquals (km.menuHint ("edit.redo"),          juce::String ("\tCtrl+Shift+Z"));
            expectEquals (km.menuHint ("transport.playStop"), juce::String ("\tSpace"));
            expectEquals (km.menuHint ("transport.goToStart"), juce::String ("\tHome"));
           #endif
            expectEquals (km.menuHint ("no.such.action"), juce::String());
        }

        beginTest ("a keymap saved before version 2 moves to the Mac defaults on macOS");
        {
            AerionAction save, del;
            for (auto& a : AerionActionCatalog::actions())
            {
                if (a.id == "file.save")   save = a;
                if (a.id == "clip.delete") del  = a;
            }

            // The old forward-Delete default becomes the Mac Delete key...
            expectEquals (AerionKeymap::keyFromSaved (del, "delete", 1, true).getKeyCode(),
                          juce::KeyPress::backspaceKey);
            // ...but not on Windows, not from a version 2 keymap, and not a key the user chose.
            expectEquals (AerionKeymap::keyFromSaved (del, "delete", 1, false).getKeyCode(), juce::KeyPress::deleteKey);
            expectEquals (AerionKeymap::keyFromSaved (del, "delete", 2, true).getKeyCode(),  juce::KeyPress::deleteKey);
            expect (AerionKeymap::keyFromSaved (save, "F2", 1, true) == juce::KeyPress::createFromDescription ("F2"));
            expect (AerionKeymap::keyFromSaved (save, "ctrl + S", 1, true).getModifiers().isCommandDown());

            AerionKeymap km;
            expectEquals (km.toXml()->getIntAttribute ("version"), AerionKeymap::kFormatVersion);
        }

        beginTest ("no keymap or preset binds one key to two actions, on either platform");
        {
            juce::StringArray catalogIds;
            for (auto& a : AerionActionCatalog::actions())
                catalogIds.add (a.id);

            for (auto& preset : AerionKeymapPreset::all())
            {
                for (auto& b : preset.bindings)
                {
                    expect (catalogIds.contains (b.id), juce::String (preset.id) + " names unknown action " + b.id);
                    if (juce::String (b.key).isNotEmpty())
                        expect (juce::KeyPress::createFromDescription (b.key).isValid(),
                                juce::String (preset.id) + ": " + b.key + " does not parse");
                }

                for (bool mac : { false, true })
                {
                    AerionKeymap km;
                    km.applyPreset (preset.id, mac);
                    expectEquals (km.getPresetId(), juce::String (preset.id));
                    for (auto& a : AerionActionCatalog::actions())
                        if (a.rebindable && km.get (a.id).isValid())
                            expect (km.conflicts (km.get (a.id), a.id).isEmpty(),
                                    juce::String (preset.id) + (mac ? " (Mac): " : ": ") + a.id + " shares "
                                        + km.get (a.id).getTextDescription() + " with "
                                        + km.conflicts (km.get (a.id), a.id).joinIntoString (", "));
                }
            }
        }

        beginTest ("a preset sets its keys and frees the Aerion defaults it takes");
        {
            AerionKeymap km;
            km.applyPreset ("cubase", false);
            expect (km.matches ("view.zoomIn",      juce::KeyPress::createFromDescription ("H")));
            expect (km.matches ("clip.split",       juce::KeyPress::createFromDescription ("alt + X")));
            expect (km.matches ("transport.record", juce::KeyPress (juce::KeyPress::numberPadMultiply)));
            expect (km.matches ("file.save",        juce::KeyPress::createFromDescription ("command + S")),
                    "actions a preset leaves out keep Aerion's keys");
            expect (! km.get ("tool.comp").isValid(), "a preset can leave an action unassigned");

            // differsFromPreset compares with this platform's keys, so apply them here
            // (above, the Windows keys were applied on every platform).
            km.applyPreset ("cubase");
            expect (! km.differsFromPreset(), "a preset just applied has no changes");

            // Logic records with R, so Aerion's R for record arm goes.
            km.applyPreset ("logic", false);
            expect (km.matches ("transport.record", juce::KeyPress::createFromDescription ("R")));
            expect (! km.get ("track.arm").isValid());

            // Ableton's redo differs per platform.
            km.applyPreset ("ableton", false);
            expect (km.matches ("edit.redo", juce::KeyPress::createFromDescription ("command + Y")));
            km.applyPreset ("ableton", true);
            expect (km.matches ("edit.redo", juce::KeyPress::createFromDescription ("command + shift + Z")));

            km.applyPreset ("no-such-preset", false);
            expectEquals (km.getPresetId(), juce::String ("aerion"));
        }

        beginTest ("the preset and keys changed by hand survive saving");
        {
            AerionKeymap km;
            km.applyPreset ("protools");
            const auto custom = juce::KeyPress::createFromDescription ("ctrl + shift + P");
            km.set ("transport.playStop", custom);
            expect (km.differsFromPreset());

            auto file = juce::File::createTempFile (".aerionkeys");
            expect (km.exportToFile (file));
            AerionKeymap restored;
            expect (restored.importFromFile (file));
            expectEquals (restored.getPresetId(), juce::String ("protools"));
            expect (restored.matches ("transport.playStop", custom));
            expect (restored.matches ("view.zoomIn", juce::KeyPress::createFromDescription ("command + ]")));
            expect (restored.differsFromPreset());
            file.deleteFile();
        }

        beginTest ("a keymap saved before presets gets the new actions without clashes");
        {
            // As 0.5.3 saved it: no preset, no new actions, and the user had
            // put Follow Playback on L, which is now Aerion's Loop key.
            auto file = juce::File::createTempFile (".aerionkeys");
            file.replaceWithText ("<keymap version=\"2\">"
                                  "<binding id=\"transport.follow\" key=\"L\"/>"
                                  "<binding id=\"file.save\" key=\"command + S\"/>"
                                  "</keymap>");
            AerionKeymap km;
            expect (km.importFromFile (file));
            expectEquals (km.getPresetId(), juce::String ("aerion"));
            expect (km.matches ("transport.follow", juce::KeyPress::createFromDescription ("L")));
            expect (! km.get ("transport.loop").isValid(), "Loop must not also take L");
            expect (km.matches ("view.zoomIn", juce::KeyPress::createFromDescription ("H")), "other new actions get defaults");
            file.deleteFile();
        }

        beginTest ("import rejects files without a keymap root");
        {
            auto file = juce::File::createTempFile (".aerionkeys");
            file.replaceWithText ("<notakeymap/>");

            AerionKeymap km;
            expect (! km.importFromFile (file));

            file.deleteFile();
        }
    }
};

//==============================================================================
// Choice logic only: applying an engine needs a window, which this runner must
// not open. `AerionBench --verify` checks that windows actually switch.
class GraphicsEngineTests final : public juce::UnitTest
{
public:
    GraphicsEngineTests() : juce::UnitTest ("GraphicsEngine", "Aerion") {}

    void runTest() override
    {
        using namespace GraphicsEngine;

        beginTest ("stored setting maps to a choice, unknown values fall back to Auto");
        {
            expect (choiceFromInt (0) == Choice::automatic);
            expect (choiceFromInt (1) == Choice::hardware);
            expect (choiceFromInt (2) == Choice::software);
            expect (choiceFromInt (7) == Choice::automatic);
            expect (choiceFromInt (-1) == Choice::automatic);
        }

        beginTest ("explicit choices are honoured, Auto follows display size");
        {
            expect (wantsSoftware (Choice::software));
            expect (! wantsSoftware (Choice::hardware));
            expect (wantsSoftware (Choice::automatic) == (largestDisplayPixels() <= kHardwareAutoPixels));
        }
    }
};

//==============================================================================
// Builds each question dialog the way JUCE does (the default look-and-feel's
// createAlertWindow) and checks what each labelled button returns, so a
// reordered button can never again save when the user asked to cancel.
class DialogTests final : public juce::UnitTest
{
public:
    DialogTests() : juce::UnitTest ("Dialogs", "Aerion") {}

    static std::unique_ptr<juce::AlertWindow> build (const juce::MessageBoxOptions& o)
    {
        return std::unique_ptr<juce::AlertWindow> (juce::LookAndFeel::getDefaultLookAndFeel()
            .createAlertWindow (o.getTitle(), o.getMessage(), o.getButtonText (0), o.getButtonText (1),
                                o.getButtonText (2), o.getIconType(), o.getNumButtons(), nullptr));
    }

    static int resultOf (juce::AlertWindow& w, const juce::String& label)
    {
        for (int i = 0; i < w.getNumButtons(); ++i)
            if (w.getButton (i)->getButtonText() == label)
                return w.getButton (i)->getCommandID();

        return -1;
    }

    void runTest() override
    {
        using namespace Dialogs;

        beginTest ("save-changes buttons give the choice they are labelled with");
        {
            auto w = build (saveChangesOptions ("Quit", "Save?", "Save & Quit", "Discard & Quit"));
            expectEquals (w->getNumButtons(), 3);
            expect (saveChoiceFromResult (resultOf (*w, "Save & Quit")) == SaveChoice::save);
            expect (saveChoiceFromResult (resultOf (*w, "Discard & Quit")) == SaveChoice::discard);
            expect (saveChoiceFromResult (resultOf (*w, "Cancel")) == SaveChoice::cancel);
            expect (saveChoiceFromResult (0) == SaveChoice::cancel, "Escape must cancel");
        }

        beginTest ("confirm buttons give the answer they are labelled with");
        {
            auto w = build (confirmOptions ("Crash Recovery", "Restore?", "Restore", "Discard"));
            expectEquals (w->getNumButtons(), 2);
            expect (confirmedFromResult (resultOf (*w, "Restore")));
            expect (! confirmedFromResult (resultOf (*w, "Discard")));
            expect (! confirmedFromResult (0), "Escape must decline");
        }
    }
};

class ExportFileTests final : public juce::UnitTest
{
public:
    ExportFileTests() : juce::UnitTest ("Export file names", "Aerion") {}

    void runTest() override
    {
        const auto folder = juce::File::createTempFile ("exports");

        beginTest ("any song name gives a file that can be written");
        expect (folder.createDirectory().wasOk());
        for (auto* name : { "*Intro2*_0.000s-120.000s", "AC/DC: Who? <live> \"x\" | y\\z", "..", "", "***", "~song", "Ends with a dot.", "Caf\xc3\xa9 \xe2\x99\xaa" })
        {
            const auto file = exportFileFor (folder, juce::String::fromUTF8 (name), ".wav");
            expect (file.getParentDirectory() == folder && file.hasFileExtension ("wav"), file.getFullPathName());
            expect (file.replaceWithText ("x") && file.existsAsFile(), file.getFullPathName());
        }

        beginTest ("dots in the name stay, the extension is not doubled, an earlier export is kept");
        expectEquals (exportFileFor (folder, "Intro_0.000s-120.000s_2026-12-29_01-02-03", ".wav").getFileName(), juce::String ("Intro_0.000s-120.000s_2026-12-29_01-02-03.wav"));
        const auto first = exportFileFor (folder, "Mix.WAV", ".wav");
        expectEquals (first.getFileName(), juce::String ("Mix.wav"));
        expect (first.replaceWithText ("first"));
        const auto second = exportFileFor (folder, "Mix", ".wav");
        expect (second != first && ! second.exists(), second.getFileName());

        folder.deleteRecursively();
    }
};

static ExportFileTests exportFileTests;

class UiScaleTests final : public juce::UnitTest
{
public:
    UiScaleTests() : juce::UnitTest ("UiScale", "Aerion") {}

    void runTest() override
    {
        using namespace UiScale;

        beginTest ("Auto grows the UI on tall displays");
        expectEquals (autoPercentFor ({ 1920, 1080 }), 100);
        expectEquals (autoPercentFor ({ 2560, 1440 }), 125);
        expectEquals (autoPercentFor ({ 3440, 1440 }), 125);
        expectEquals (autoPercentFor ({ 3840, 2160 }), 150);
        // 4K at 150 % Windows scaling is already 2560 x 1440 in OS-scaled pixels.
        expectEquals (autoPercentFor ({ 2560, 1440 }), 125);
        expectEquals (autoPercentFor ({ 1366, 768 }),  100);

        beginTest ("Auto keeps room for the layout on narrow displays");
        // Tall but narrow (a portrait 1440p display): 1440 / 1.25 < 1280.
        expectEquals (autoPercentFor ({ 1440, 2560 }), 100);
        expectEquals (autoPercentFor ({ 1700, 2160 }), 125);

        beginTest ("explicit sizes are clamped to the supported range");
        expectEquals (percentFor (150), 150);
        expectEquals (percentFor (50),  kMinPercent);
        expectEquals (percentFor (400), kMaxPercent);
    }
};

class UserManualTests final : public juce::UnitTest
{
public:
    UserManualTests() : juce::UnitTest ("UserManual", "Aerion") {}

    void runTest() override
    {
        const juce::TemporaryFile temp (".html");
        const auto file = temp.getFile();

        beginTest ("the built-in manual is written out whole");
        expect (UserManual::install (file));
        expect (file.loadFileAsString().contains ("<title>Aerion DAW Manual</title>"));
        const auto size = file.getSize();
        expect (size > 100000);

        beginTest ("the manual names those whose work is in Aerion");
        for (auto* who : { "id=\"credits\"", "Raw Material Software", "Tracktion Software", "Olli Parviainen", "Steinberg", "Microsoft", "Spotify", "Meta Platforms",
                           "Steven Atkinson", "Eigen", "Niels Lohmann", "Karoryfer Samples", "Versilian Studios", "Cinzel", "Claude" })
            expect (file.loadFileAsString().contains (who), juce::String (who) + " is not in the credits");

        beginTest ("a changed or damaged copy is replaced");
        file.replaceWithText ("old manual");
        expect (UserManual::install (file));
        expectEquals (file.getSize(), size);
    }
};

static UserManualTests userManualTests;
static DialogTests dialogTests;
static UiScaleTests uiScaleTests;
static ProjectDataTests projectDataTests;
static KeymapTests keymapTests;
static GraphicsEngineTests graphicsEngineTests;

class ConsoleUnitTestRunner final : public juce::UnitTestRunner
{
public:
    void logMessage (const juce::String& message) override
    {
        std::cout << message << std::endl;
    }
};

/** AerionTests --exit-stuck <now|after>: the child process of ProcessExitTests.
    A normal exit of it never finishes. */
static int exitStuck (const juce::String& how)
{
    std::atexit ([] { for (;;) juce::Thread::sleep (1000); });

    if (how == "now")
        ProcessExit::endNow (7);

    ProcessExit::endAfter (300);
    for (;;)
        juce::Thread::sleep (1000);
}

// The CrashReporter test runs this app as "--crash-into <reports folder> <log file>":
// install the crash handler, then crash.
static int crashInto (const juce::File& reportsFolder, const juce::File& logFile)
{
    CrashReporter::install (reportsFolder, logFile);

    // Stands for the open session: closing it in order would remove what a crash must keep.
    struct Session
    {
        juce::File mark;
        ~Session() { mark.replaceWithText ("closed in order"); }
    } session { reportsFolder.getSiblingFile ("closed.txt") };

    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;
    return 0;
}

// "--check-updates <version>": asks GitHub as a build of that version would,
// then downloads and checks the installer it is offered. Needs the network,
// so it is a manual check, not part of the test run.
/** AerionTests --download-model <id>: downloads one Local AI model into the
    real models folder through the same request and checks the app uses, so the
    model tests can run against it. Exit code 0 on success. */
static int downloadModel (const juce::String& id)
{
    Aerion::AI::ModelRegistry registry;
    const auto* m = registry.find (id);
    if (m == nullptr)
    {
        std::cout << "Unknown model: " << id << std::endl;
        return 2;
    }

    if (m->url.isEmpty())
    {
        std::cout << id << " ships with Aerion and has no download URL. "
                  << (registry.isReady (id) ? "Found: " + registry.fileFor (id).getFullPathName()
                                            : juce::String ("Not in this build.")) << std::endl;
        return registry.isReady (id) ? 0 : 1;
    }

    Downloads::Request r;
    r.url = m->url;
    r.size = m->size;
    r.sha256 = m->sha256;
    r.what = "model";
    r.host = juce::URL (m->url).getDomain();
    r.extraHeaders = "User-Agent: Aerion-DAW";

    const auto target = registry.fileFor (id);
    const auto error = Downloads::download (r, target, {});
    std::cout << (error.isEmpty() ? "Downloaded and verified: " + target.getFullPathName() : error) << std::endl;
    return error.isEmpty() ? 0 : 1;
}

/** AerionTests --analyse <audio file>: tempo and key as Analyse > Detect Tempo /
    Detect Key would report them, without the cache. Exit code 0 on success. */
static int analyseFile (const juce::File& file)
{
    using namespace Aerion::AI;
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getNonexistentChildFile ("AerionAnalyse", {});
    AnalysisCache cache (scratch);
    Progress progress;
    ClipAnalysisResult tempo, key, chords;
    ClipAnalysis::analyseAudioFile (file, ClipAnalysisKind::tempo,  0.0f, cache, progress, tempo);
    ClipAnalysis::analyseAudioFile (file, ClipAnalysisKind::key,    0.0f, cache, progress, key);
    ClipAnalysis::analyseAudioFile (file, ClipAnalysisKind::chords, 0.0f, cache, progress, chords);
    scratch.deleteRecursively();

    std::cout << file.getFileName() << std::endl;
    if (tempo.error.isNotEmpty())
        std::cout << "  tempo: " << tempo.error << std::endl;
    else
        std::cout << "  tempo: " << tempo.tempo.bpm << " BPM" << (tempo.tempo.sure ? "" : " (unsure)") << std::endl;
    if (key.error.isNotEmpty())
        std::cout << "  key:   " << key.error << std::endl;
    else
        std::cout << "  key:   " << Analysis::keyName (key.key.root, key.key.minor)
                  << " (score " << juce::String (key.key.score, 3) << "; next "
                  << Analysis::keyName (key.key.altRoot, key.key.altMinor) << " " << juce::String (key.key.altScore, 3)
                  << (key.key.isRelativeAmbiguous() ? ", shown as an alternative" : "") << ")" << std::endl;
    if (chords.error.isNotEmpty())
        std::cout << "  chords: " << chords.error << std::endl;
    else
    {
        std::cout << "  chords:";
        for (const auto& c : chords.chords)
            std::cout << " " << Analysis::chordName (c) << "@" << juce::String (c.start, 2);
        std::cout << std::endl;
    }
    return tempo.error.isEmpty() && key.error.isEmpty() ? 0 : 1;
}

/** AerionTests --separate <audio file>: runs Separate Stems as the app does
    (ClipStems::separateFile, into a scratch cache) and reports the time and the
    process's peak memory, to check what a separation costs. */
static int separateFileForMemory (const juce::File& file)
{
    using namespace Aerion::AI;
    ModelRegistry registry;
    const auto* model = registry.find ("htdemucs");
    if (model == nullptr || ! registry.isReady (model->id))
    {
        std::cout << "The htdemucs model is not installed." << std::endl;
        return 2;
    }
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getNonexistentChildFile ("AerionSeparate", {});
    AnalysisCache cache (scratch);
    Progress progress;
    StemResult result;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    ClipStems::separateFile (file, registry.fileFor (model->id), model->version, cache, progress, result);
    const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    scratch.deleteRecursively();

    std::cout << file.getFileName() << ": " << (result.error.isNotEmpty() ? result.error : juce::String (result.files.size()) + " stems")
              << " in " << juce::String (seconds, 1) << " s" << std::endl;
   #if JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS pmc {};
    pmc.cb = sizeof (pmc);
    if (K32GetProcessMemoryInfo (GetCurrentProcess(), &pmc, sizeof (pmc)))
        std::cout << "  peak working set " << (pmc.PeakWorkingSetSize >> 20) << " MB, peak committed "
                  << (pmc.PeakPagefileUsage >> 20) << " MB" << std::endl;
   #endif
    return result.error.isEmpty() ? 0 : 1;
}

/** AerionTests --convert-midi <audio file> [<activations.bin>]: the notes Convert
    to MIDI finds with its default settings, as "pitch start end velocity" lines
    (seconds in the file). Saves the model's output when a second path is given. */
static int convertFileToMidi (const juce::File& file, const juce::File& dump)
{
    using namespace Aerion::AI;
    ModelRegistry registry;
    if (! registry.isReady ("basic-pitch"))
    {
        std::cout << "Basic Pitch is not downloaded (Audio > Local AI Models...)." << std::endl;
        return 1;
    }
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getNonexistentChildFile ("AerionConvert", {});
    AnalysisCache cache (scratch);
    Progress progress;
    MidiConversion result;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    ClipToMidi::convertFile (file, registry.fileFor ("basic-pitch"), registry.find ("basic-pitch")->version,
                             cache, progress, result);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
    scratch.deleteRecursively();
    if (result.error.isNotEmpty() || result.activations == nullptr)
    {
        std::cout << result.error << std::endl;
        return 1;
    }
    if (dump != juce::File())
        result.activations->save (dump);

    const auto notes = BasicPitch::extractNotes (*result.activations, {});
    std::cout << file.getFileName() << ": " << notes.size() << " notes, "
              << result.activations->numFrames << " frames, " << juce::roundToInt (ms) << " ms" << std::endl;
    for (const auto& n : notes)
        std::cout << n.pitch << " " << juce::String (n.start, 4) << " " << juce::String (n.end, 4)
                  << " " << n.velocity() << std::endl;
    return 0;
}

/** AerionTests --separate-stems <audio file> <output folder>: separates the file
    as Separate Stems does and copies the four stems into the folder, with the
    time it took and peak memory. */
static int separateFileStems (const juce::File& file, const juce::File& outFolder)
{
    using namespace Aerion::AI;
    ModelRegistry registry;
    if (! registry.isReady ("htdemucs"))
    {
        std::cout << "HTDemucs is not downloaded (Audio > Local AI Models...)." << std::endl;
        return 1;
    }
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getNonexistentChildFile ("AerionStems", {});
    AnalysisCache cache (scratch);
    Progress progress;
    StemResult result;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    ClipStems::separateFile (file, registry.fileFor ("htdemucs"), registry.find ("htdemucs")->version,
                             cache, progress, result);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
    if (result.error.isNotEmpty())
    {
        std::cout << result.error << std::endl;
        scratch.deleteRecursively();
        return 1;
    }
    outFolder.createDirectory();
    for (auto& f : result.files)
        f.copyFileTo (outFolder.getChildFile (f.getFileName()));
    scratch.deleteRecursively();
    std::cout << file.getFileName() << ": " << result.files.size() << " stems in "
              << juce::String (ms / 1000.0, 1) << " s -> " << outFolder.getFullPathName() << std::endl;
    return 0;
}

static int checkUpdatesAs (const juce::String& versionText)
{
    const auto version = Updates::Version::parse (versionText);
    if (! version.has_value())
    {
        std::cout << "Not a version: " << versionText << std::endl;
        return 1;
    }

    const auto result = Updates::checkForUpdate (*version, true);
    if (result.error.isNotEmpty())
    {
        std::cout << "Check failed: " << result.error << std::endl;
        return 1;
    }

    if (! result.update.has_value())
    {
        std::cout << version->toString() << " is up to date." << std::endl;
        return 0;
    }

    const auto& update = *result.update;
    const auto method = Updates::chooseInstallMethod (Updates::currentPlatform(), update, Updates::currentInstallation());
    const auto& asset = Updates::assetFor (update, method);
    std::cout << "Offered " << update.version.toString() << " (" << update.tag << "): " << asset.name
              << ", " << asset.size << " bytes, sha256 " << asset.sha256 << std::endl;

    const juce::TemporaryFile temp (asset.name);
    const auto error = Updates::download (asset, temp.getFile(), [] (double) { return true; });
    std::cout << (error.isEmpty() ? juce::String ("Downloaded and verified.") : "Download failed: " + error) << std::endl;
    return error.isEmpty() ? 0 : 1;
}

/** What Break Down Song finds in a file, for comparing by ear. */
static int breakDownFile (const juce::File& file)
{
    using namespace Aerion::AI;
    ModelRegistry registry;
    const juce::TemporaryFile cacheFolder;
    AnalysisCache cache (cacheFolder.getFile());
    Progress progress;
    SongBreakdown b;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    juce::String stage;                          // what each step took
    double since = start;
    progress.onChange = [&]
    {
        const auto now = progress.getText();
        if (now == stage) return;
        const auto t = juce::Time::getMillisecondCounterHiRes();
        if (stage.isNotEmpty()) std::cout << juce::String ((t - since) / 1000.0, 2).paddedLeft (' ', 7) << " s  " << stage << std::endl;
        stage = now;
        since = t;
    };
    try
    {
        SongListener::breakDown (file, { registry.fileFor ("htdemucs"), registry.find ("htdemucs")->version, registry.fileFor ("efficientat") }, cache, progress, b);
    }
    catch (const std::exception& e) { b.error = e.what(); }
    cacheFolder.getFile().deleteRecursively();
    std::cout << (b.error.isEmpty() ? b.toText() : "No breakdown: " + b.error) << "\n"
              << juce::String ((juce::Time::getMillisecondCounterHiRes() - start) / 1000.0, 1) << " s" << std::endl;
    return b.error.isEmpty() ? 0 : 1;
}

/** What Aerion reads in each Guitar Pro file of a folder, for comparing by eye. */
static int readGuitarProFiles (const juce::File& folder)
{
    int bad = 0;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.gp3;*.gp4;*.gp5;*.gpx;*.gp"))
    {
        juce::MemoryBlock data;
        f.loadFileAsData (data);
        juce::String problem;
        const auto song = Aerion::GuitarPro::read (data, problem);
        std::cout << f.getFileName() << ": ";
        if (! song) { ++bad; std::cout << "NOT READ: " << problem << std::endl; continue; }
        std::cout << "\"" << song->title << "\", " << song->bars.size() << " bars, " << song->order().size() << " played, " << song->tempos.front().bpm << " BPM, " << song->unread << " bytes left" << std::endl;
        std::cout << "    form " << song->form().toText() << ", feel " << (song->bars.empty() ? 0 : song->bars[0].feel) << ", lyrics on " << song->lyricTrack << ":";
        for (auto& l : song->lyrics) std::cout << " [" << l.bar << "] " << l.text.replaceCharacters ("\r\n", "  ").substring (0, 60);
        std::cout << std::endl;
        for (auto& t : song->tracks)
        {
            juce::StringArray chords;
            for (auto& bar : t.bars) for (auto& v : bar) for (auto& beat : v)
                if (beat.chord.isNotEmpty()) { auto c = beat.chord; for (int f : beat.frets) c << " " << (f < 0 ? juce::String ("x") : juce::String (f)); chords.addIfNotAlreadyThere (c); }
            if (! chords.isEmpty()) std::cout << "    chords: " << chords.joinIntoString (" | ") << std::endl;
            int notes = 0, overfull = 0;
            for (size_t b = 0; b < t.bars.size(); ++b)
                for (auto& v : t.bars[b])
                    for (auto& beat : v) { notes += (int) beat.notes.size(); overfull += beat.start + beat.length > song->bars[b].length() + 1.0e-6 ? 1 : 0; }
            std::cout << "    " << t.name << ": " << t.strings.size() << " strings, capo " << t.capo << ", program " << t.program << (t.drums ? ", drums, " : ", ")
                      << notes << " notes, " << overfull << " beats past their bar" << std::endl;
            std::map<juce::String, int> techniques;
            for (auto& bar : t.bars) for (auto& v : bar) for (auto& beat : v) for (auto& n : beat.notes) if (const auto text = n.technique.toText(); text.isNotEmpty()) ++techniques[text];
            for (auto& [text, count] : techniques) std::cout << "        " << count << " x " << text << std::endl;
        }
    }
    return bad;
}

int main (int argc, char* argv[])
{
   #if JUCE_MSVC
    // A failed assert is printed and ends the run. Its message box waits for a click that never comes in CI.
    _set_error_mode (_OUT_TO_STDERR);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    for (int kind : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT })
    {
        _CrtSetReportMode (kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile (kind, _CRTDBG_FILE_STDERR);
    }
   #endif

    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc == 4 && juce::String (argv[1]) == "--crash-into")
        return crashInto (juce::File (juce::String::fromUTF8 (argv[2])), juce::File (juce::String::fromUTF8 (argv[3])));

    if (argc == 3 && juce::String (argv[1]) == "--exit-stuck")
        return exitStuck (argv[2]);

    if (argc == 3 && juce::String (argv[1]) == "--download-model")
        return downloadModel (juce::String::fromUTF8 (argv[2]));

    if (argc == 3 && juce::String (argv[1]) == "--separate")
        return separateFileForMemory (juce::File (juce::String::fromUTF8 (argv[2])));

    if (argc == 3 && juce::String (argv[1]) == "--analyse")
        return analyseFile (juce::File (juce::String::fromUTF8 (argv[2])));

    if (argc == 4 && juce::String (argv[1]) == "--separate-stems")
        return separateFileStems (juce::File (juce::String::fromUTF8 (argv[2])),
                                  juce::File (juce::String::fromUTF8 (argv[3])));
    if ((argc == 3 || argc == 4) && juce::String (argv[1]) == "--convert-midi")
        return convertFileToMidi (juce::File (juce::String::fromUTF8 (argv[2])),
                                  argc == 4 ? juce::File (juce::String::fromUTF8 (argv[3])) : juce::File());

    if (argc == 3 && juce::String (argv[1]) == "--break-down")
        return breakDownFile (juce::File (juce::String::fromUTF8 (argv[2])));

    if (argc == 3 && juce::String (argv[1]) == "--read-guitar-pro")
        return readGuitarProFiles (juce::File (juce::String::fromUTF8 (argv[2])));

    if (argc == 3 && juce::String (argv[1]) == "--check-updates")
        return checkUpdatesAs (juce::String::fromUTF8 (argv[2]));

    ConsoleUnitTestRunner runner;
    runner.setAssertOnFailure (false);

    // "--only <name>...": these tests, one after the other, e.g. AerionTests --only "Metronome bus".
    if (argc >= 3 && juce::String (argv[1]) == "--only")
    {
        juce::Array<juce::UnitTest*> chosen;
        for (int i = 2; i < argc; ++i)
        {
            const int before = chosen.size();
            for (auto* t : juce::UnitTest::getTestsInCategory ("Aerion"))
                if (t->getName() == juce::String::fromUTF8 (argv[i]))
                    chosen.add (t);
            if (chosen.size() == before)
            {
                std::cout << "No test is called " << argv[i] << std::endl;
                return 1;
            }
        }
        runner.runTests (chosen);
    }
    else
    {
        runner.runTestsInCategory ("Aerion");
    }

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "All Aerion smoke tests passed."
                                : "Aerion smoke tests FAILED.")
              << std::endl;
    return failures == 0 ? 0 : 1;
}
