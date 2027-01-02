#include "AudioEngine.h"
#include "BridgedPluginWatch.h"
#include "Score/GuitarPro.h"
#include "Score/Performance.h"
#include "Score/Form.h"
#include "Behaviour.h"
#include "PluginListCleanup.h"
#include "PluginLists.h"
#include "AutomationLanes.h"
#include "ScannerProcesses.h"
#include "ProcessExit.h"
#include "ProjectData.h"
#include "Export/MixdownExportJob.h"
#include "Audio/AudioThreads.h"
#include "Audio/OutputTap.h"
#include "Audio/MasterTap.h"
#include "Audio/ClipGainEnvelope.h"
#include "AI/AudioAnalysis.h"
#include "Devices/Device.h"
#include "Devices/Riffs.h"
#include "AI/ClipPitch.h"
#include "UI/ThemeTokens.h"

namespace te = tracktion;

namespace
{
    /** Picks the buffer size in `sizes` closest to `targetSamples`, preferring
        an equal or smaller value when there's a tie. Used by the safe-default
        path; never forces a buffer the device can't actually support. */
    static int chooseBufferNear (const juce::Array<int>& sizes, int targetSamples)
    {
        if (sizes.isEmpty()) return targetSamples;
        if (sizes.contains (targetSamples)) return targetSamples;

        int best = sizes[0];
        for (int s : sizes)
        {
            const auto distBest = std::abs (best - targetSamples);
            const auto distS    = std::abs (s    - targetSamples);
            if (distS < distBest || (distS == distBest && s <= targetSamples && best > targetSamples))
                best = s;
        }
        return best;
    }

    /** Apply *safe* newcomer-friendly defaults: pick a robust, shared backend
        that won't conflict with other apps holding the device, and only nudge
        the buffer size if the current value is unusable. We deliberately do
        NOT touch the sample rate (WASAPI Exclusive locks the rate when set,
        so leaving it alone keeps the full list selectable in the dialog) and
        do NOT auto-pick Exclusive Mode (it collides with browser/system audio
        and causes distortion when another app already owns the device). */
    static void applyBeginnerFriendlyDefaults (te::Engine& engine)
    {
        auto& adm = engine.getDeviceManager().deviceManager;

       #if JUCE_WINDOWS
        // Order: ASIO (best, opt-in via Steinberg SDK) → Windows Audio shared
        // (always works, ~10 ms floor — still much better than DirectSound /
        // Low Latency Mode and never collides with other apps).
        const juce::StringArray prefs { "ASIO", "Windows Audio" };
       #elif JUCE_MAC
        const juce::StringArray prefs { "CoreAudio" };
       #elif JUCE_LINUX
        const juce::StringArray prefs { "JACK", "ALSA" };
       #else
        const juce::StringArray prefs;
       #endif

        juce::String pick;
        for (const auto& pref : prefs)
            for (auto* type : adm.getAvailableDeviceTypes())
                if (type != nullptr && type->getTypeName() == pref)
                {
                    type->scanForDevices();
                    if (! type->getDeviceNames (false).isEmpty()
                        || ! type->getDeviceNames (true).isEmpty())
                    { pick = pref; goto found; }
                }
        found:;

        if (pick.isNotEmpty() && pick != adm.getCurrentAudioDeviceType())
            adm.setCurrentAudioDeviceType (pick, true);

        // Only nudge the buffer when the open device clearly can't deliver a
        // usable interactive value. Don't touch sample rate — let the user / OS
        // pick from the full list the device exposes.
        if (auto* dev = adm.getCurrentAudioDevice())
        {
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            adm.getAudioDeviceSetup (setup);

            const auto sizes = dev->getAvailableBufferSizes();
            const int  cur   = setup.bufferSize;
            if (! sizes.isEmpty() && (cur <= 0 || cur > 1024))
            {
                setup.bufferSize = chooseBufferNear (sizes, 256);
                adm.setAudioDeviceSetup (setup, false);
            }
        }
    }

    /** If the OS / saved settings opened a multi‑thousand‑sample buffer (common with
        WASAPI defaults), interactive MIDI monitoring feels like hundreds of ms of lag.
        Nudge toward a sane size when clearly excessive. */
    static void clampExcessiveAudioBufferSize (te::Engine& engine)
    {
        auto& adm = engine.getDeviceManager().deviceManager;
        auto* dev = adm.getCurrentAudioDevice();
        if (dev == nullptr) return;

        const int current = dev->getCurrentBufferSizeSamples();
        constexpr int kMaxInteractive = 1024;
        constexpr int kClampIfLargerThan = 2048; // above this, monitoring / MIDI feels broken

        if (current <= kClampIfLargerThan) return;

        juce::AudioDeviceManager::AudioDeviceSetup setup;
        adm.getAudioDeviceSetup (setup);

        const auto sizes = dev->getAvailableBufferSizes();
        int chosen = 0;

        if (sizes.isEmpty())
        {
            chosen = juce::jmin (current, kMaxInteractive);
        }
        else
        {
            for (int s : sizes)
                if (s <= kMaxInteractive && (chosen == 0 || s > chosen))
                    chosen = s;

            if (chosen == 0)
                for (int s : sizes)
                    if (s < current && (chosen == 0 || s < chosen))
                        chosen = s;
        }

        if (chosen > 0 && chosen < current)
        {
            setup.bufferSize = chosen;
            adm.setAudioDeviceSetup (setup, true);
        }
    }

    // Runs every call into a hosted plugin through the fault monitor, so a
    // plugin crash is caught instead of taking the app down: processBlock
    // through Patches/tracktion/0001-external-plugin-process-hook.patch,
    // loading and saving or restoring its settings through
    // Patches/tracktion/0002-external-plugin-call-hook.patch.
    class AerionEngineBehaviour : public te::EngineBehaviour
    {
    public:
        /** Tracktion stops at 16 plugins a track and 4 on the master, counting
            the hidden fader and meter, and drops the rest without a word. */
        te::EditLimits getEditLimits() override
        {
            te::EditLimits limits;
            limits.maxPluginsOnTrack = 64;
            limits.maxNumMasterPlugins = 64;
            return limits;
        }

        int getNumberOfCPUsToUseForAudio() override   { return Aerion::numAudioThreads(); }

        PluginFaultMonitor pluginFaults;

        // Audio keeps its pitch while the Score's practice speed is not 100 per cent.
        bool keepPitch = false;
        bool keepPitchWhenSpeedChanges (te::Edit&) override   { return keepPitch; }

        std::atomic<Aerion::KeyboardTouch> touch { Aerion::KeyboardTouch::normal };
        int getIncomingNoteVelocity (int velocity) override   { return Aerion::withTouch (velocity, touch.load (std::memory_order_relaxed)); }

        // Notes with playing techniques from the Score: bends, slides, mutes...
        juce::MidiMessageSequence createPlaybackMidiSequence (const te::MidiList& list, te::MidiClip& clip, te::MidiList::TimeBase base, bool mpe) override
        {
            auto played = Aerion::Score::performClip (list, clip, base, mpe);
            auto sequence = played ? std::move (*played) : te::EngineBehaviour::createPlaybackMidiSequence (list, clip, base, mpe);
            Aerion::Score::swingSequence (sequence, clip, base == te::MidiList::TimeBase::beatsRaw);
            return sequence;
        }

        void processExternalPluginBlock (te::ExternalPlugin& plugin, juce::AudioPluginInstance& instance,
                                         juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                                         bool bypassed) override
        {
            pluginFaults.process (&plugin, plugin.isEnabled(), instance, buffer, midi, bypassed);
        }

        bool callExternalPlugin (te::ExternalPlugin& plugin, ExternalPluginCall kind,
                                 const std::function<void()>& call) override
        {
            using Stage = PluginFaultMonitor::Stage;
            const auto stage = kind == ExternalPluginCall::createInstance ? Stage::loading
                             : kind == ExternalPluginCall::saveState      ? Stage::savingState
                                                                          : Stage::restoringState;
            const auto file = plugin.desc.fileOrIdentifier;
            if (bridgedPlugins.hasEnded (file))
            {
                disconnectEndedPlugins();
                return false;
            }

            const bool ok = pluginFaults.call (&plugin, stage, call);
            if (! ok)
                processOfPluginHasEnded (plugin);
            else if (kind == ExternalPluginCall::createInstance)
            {
                bridgedPlugins.instanceCreated (file);
                if (bridgedPlugins.isWatching (file))
                    watchedPlugins.emplace_back (plugin);
            }
            return ok;
        }

        // Windows plugins on Linux, each in a process of its own.
        BridgedPluginWatch bridgedPlugins;
        std::vector<te::SafeSelectable<te::ExternalPlugin>> watchedPlugins;

        /** Message thread, often: no call may reach a plugin whose process has ended. */
        void disconnectEndedPlugins()
        {
            for (auto& file : bridgedPlugins.takeEnded())
                for (auto& ref : watchedPlugins)
                    if (auto* plugin = ref.get(); plugin != nullptr && BridgedPluginWatch::folderOf (plugin->desc.fileOrIdentifier) == file)
                    {
                        if (auto* instance = plugin->getAudioPluginInstance())
                            instance->disconnectFromPlugin();
                        pluginFaults.markBroken (plugin, PluginFaultMonitor::Stage::processEnded);
                    }

            std::erase_if (watchedPlugins, [] (auto& ref) { return ref.get() == nullptr; });
        }

        /** After a call failed: was it because the process has ended? A process
            that is ending closes its connections a moment before it is gone. */
        bool processOfPluginHasEnded (te::ExternalPlugin& plugin)
        {
            if (! bridgedPlugins.hasEnded (plugin.desc.fileOrIdentifier, 500))
                return false;
            disconnectEndedPlugins();
            return true;
        }

        // A plugin that crashes while being scanned takes down a child process
        // (started in Main.cpp), not the app, and is listed as failed.
        bool canScanPluginsOutOfProcess() override { return true; }

        // The automation recorder that follows each track's automation mode
        // (read / touch / latch / write) and writes into the curve while
        // playing; see Patches/tracktion/0003-automation-write-mode.patch.
        bool enableExperimentalAutomation() override { return true; }

        ControlSurfaces getDesiredControlSurfaces() override
        {
            ControlSurfaces cs;
            cs.mackieMCU       = true;
            cs.mackieC4        = false;
            cs.iconProG2       = false;
            cs.tranzport       = false;
            cs.alphaTrack      = false;
            cs.remoteSL        = false;
            cs.remoteSLCompact = false;
            cs.automap         = false;
            return cs;
        }

        // Tracktion asks for high priority while an Edit plays (2, realtime,
        // only when its useRealtime setting is on), so other programs cannot
        // starve the audio, and for normal priority again when playback stops.
        void setProcessPriority (int level) override
        {
            juce::Process::setPriority (level >= 2 ? juce::Process::RealtimePriority
                                      : level == 1 ? juce::Process::HighPriority
                                                   : juce::Process::NormalPriority);
        }
    };

    AerionEngineBehaviour& behaviourOf (te::Engine& e)     { return static_cast<AerionEngineBehaviour&> (e.getEngineBehaviour()); }
    PluginFaultMonitor& faultMonitorFor (te::Engine& e)    { return behaviourOf (e).pluginFaults; }

    // A window's keys and pads must sound before the song was ever played: until
    // then a new project has no audio running.
    void startAudioFor (te::Plugin& plugin)
    {
        if (! plugin.edit.isRendering())
            plugin.edit.getTransport().ensureContextAllocated();
    }

    // Hosts a tracktion plugin's AudioProcessorEditor inside a JUCE DocumentWindow.
    // Without this, te::UIBehaviour::createPluginWindow returns nothing and
    // showWindowExplicitly() is a silent no-op.
    class AerionPluginEditorContent : public te::Plugin::EditorComponent
    {
    public:
        AerionPluginEditorContent (te::ExternalPlugin& p) : plugin (p)
        {
            if (auto* pi = plugin.getAudioPluginInstance())
            {
                juce::AudioProcessorEditor* created = nullptr;

                if (faultMonitorFor (plugin.engine).call (&plugin, PluginFaultMonitor::Stage::openingEditor,
                                                          [&] { if (! AudioEngineManager::windowIsBlocked (plugin)) created = pi->createEditorIfNeeded(); }))
                {
                    editor.reset (created);

                    if (editor == nullptr)
                        editor = std::make_unique<juce::GenericAudioProcessorEditor> (*pi);

                    addAndMakeVisible (*editor);
                    startAudioFor (plugin);
                }
            }
            resizeToFitEditor (true);
        }

        bool allowWindowResizing() override { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override
        {
            if (editor == nullptr || allowWindowResizing()) return {};
            return editor->getConstrainer();
        }

        void resized() override { if (editor) editor->setBounds (getLocalBounds()); }

        void childBoundsChanged (juce::Component* c) override
        {
            if (c == editor.get()) { plugin.edit.pluginChanged (plugin); resizeToFitEditor(); }
        }

        void resizeToFitEditor (bool force = false)
        {
            if (force || ! allowWindowResizing())
                setSize (juce::jmax (8, editor ? editor->getWidth() : 0),
                         juce::jmax (8, editor ? editor->getHeight() : 0));
        }

        te::ExternalPlugin& plugin;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        float rackScale = 1.0f;   // the scale the insert bar asked of the editor
    };

    class AerionPluginWindow : public juce::DocumentWindow
    {
    public:
        AerionPluginWindow (te::Plugin& p, AudioEngineManager& m)
            : DocumentWindow (p.getName(), Theme::bgBase, DocumentWindow::closeButton, false),
              plugin (p), manager (m)
        {
            setUsingNativeTitleBar (Theme::nativeTitleBars);
            setTitleBarHeight (28);
            setColour (DocumentWindow::textColourId, Theme::textMain);
            getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
            setResizeLimits (100, 50, 4000, 4000);
            recreateEditor();
            centreWithSize (juce::jmax (200, getWidth()), juce::jmax (100, getHeight()));
            // On the desktop only now: on Linux, a window that changes its size
            // as it appears could stay at the first one, a few pixels in a corner.
            addToDesktop();
        }

        ~AerionPluginWindow() override { setEditor (nullptr); }

        void recreateEditor()
        {
            setEditor (nullptr);
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin); ext != nullptr && AudioEngineManager::windowIsBlocked (*ext))
                setEditor (std::make_unique<AerionPluginEditorContent> (*ext));   // plain controls
            else if (auto e = plugin.createEditor())
                setEditor (std::move (e));
            startAudioFor (plugin);
        }

        void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEd)
        {
            setConstrainer (nullptr);
            editor.reset();
            if (newEd != nullptr)
            {
                editor = std::move (newEd);
                setContentNonOwned (editor.get(), true);
            }
            setResizable (editor && editor->allowWindowResizing(), false);
            if (editor && editor->allowWindowResizing())
                setConstrainer (editor->getBoundsConstrainer());
        }

        te::Plugin::EditorComponent* getEditor() const { return editor.get(); }

        void closeButtonPressed() override { plugin.windowState->closeWindowExplicitly(); }

        /** Space and the shortcuts work here too. */
        bool keyPressed (const juce::KeyPress& key) override
        {
            return (manager.onPluginWindowKey && manager.onPluginWindowKey (key)) || DocumentWindow::keyPressed (key);
        }

    private:
        te::Plugin& plugin;
        AudioEngineManager& manager;
        std::unique_ptr<te::Plugin::EditorComponent> editor;
    };

    class AerionUIBehaviour : public te::UIBehaviour
    {
    public:
        explicit AerionUIBehaviour (AudioEngineManager& m) : manager (m) {}

        // Aerion has one Edit open at a time. Tracktion needs it to route MIDI
        // controller input to learnt mappings and to drive control surfaces.
        te::Edit* getCurrentlyFocusedEdit() override            { return manager.getEditIfAny(); }
        te::Edit* getLastFocusedEdit() override                 { return manager.getEditIfAny(); }

        juce::Array<te::Edit*> getAllOpenEdits() override
        {
            if (auto* e = manager.getEditIfAny())
                return { e };

            return {};
        }

        te::SelectionManager* getCurrentlyFocusedSelectionManager() override
        {
            return manager.getEditIfAny() != nullptr ? &manager.getSelectionManager() : nullptr;
        }

        std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& pws) override
        {
            if (auto* ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (&ws->plugin);

                if (ext != nullptr && ext->getAudioPluginInstance() == nullptr)
                    return {};

                // No settings to offer either: an empty window would help nobody.
                if (ext != nullptr && AudioEngineManager::windowIsBlocked (*ext) && ! AudioEngineManager::hasPlainControls (*ext))
                {
                    manager.tellWindowBlocked (*ext);
                    return {};
                }

                // The rack hands over its copy of the editor first.
                manager.notifyPluginWindowOpening (ws->plugin);
                if (ext != nullptr) manager.beforeOpeningEditor (*ext);
                if (ext != nullptr && faultMonitorFor (ext->engine).isBroken (ext)) return {};

                auto w = std::make_unique<AerionPluginWindow> (ws->plugin, manager);
                if (w->getEditor() == nullptr) return {};

                // Its editor crashed while opening; the fault dialog says so.
                if (ext != nullptr && faultMonitorFor (ext->engine).isBroken (ext)) return {};
                w->setVisible (true);
                w->toFront (false);
                if (ext != nullptr && AudioEngineManager::windowIsBlocked (*ext))
                    manager.tellWindowBlocked (*ext);
                return w;
            }
            return {};
        }

    private:
        AudioEngineManager& manager;
    };

}

std::unique_ptr<te::UIBehaviour> AudioEngineManager::makeUIBehaviour (AudioEngineManager& manager)
{
    return std::make_unique<AerionUIBehaviour> (manager);
}

//==============================================================================
// Plugin editors inside the insert rack.
bool AudioEngineManager::hasOwnEditor (te::Plugin& plugin)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin);
    return ext != nullptr && ext->getAudioPluginInstance() != nullptr
        && ! windowIsBlocked (*ext)
        && ext->getAudioPluginInstance()->hasEditor();
}

bool AudioEngineManager::windowIsBlocked (te::ExternalPlugin& plugin)
{
    return BridgedPluginWatch::windowFreezes (plugin.desc.fileOrIdentifier, plugin.desc.manufacturerName);
}

bool AudioEngineManager::hasPlainControls (te::ExternalPlugin& plugin)
{
    if (auto* pi = plugin.getAudioPluginInstance())
        for (auto* p : pi->getParameters())
            if (p->isAutomatable())
                return true;
    return false;
}

void AudioEngineManager::tellWindowBlocked (te::ExternalPlugin& plugin)
{
    const bool controls = hasPlainControls (plugin);

    // With no window at all, a click must always get an answer.
    if (! controls || ! std::exchange (toldWindowBlocked, true))
        listeners.call ([name = plugin.getName(), controls] (Listener& l) { l.pluginWindowBlocked (name, controls); });
}

void AudioEngineManager::fitEmbeddedEditor (juce::Component& embedded, int maxHeight)
{
    auto* content = dynamic_cast<AerionPluginEditorContent*> (&embedded);
    if (content == nullptr || content->editor == nullptr || maxHeight <= 0)
        return;

    auto& ed = *content->editor;

    // A resizable editor takes the bar's height, keeping its shape, within
    // the limits the plugin sets.
    if (ed.isResizable() && ed.getHeight() > 0)
    {
        int h = maxHeight;
        int w = juce::roundToInt (ed.getWidth() * (double) h / (double) ed.getHeight());

        if (auto* c = ed.getConstrainer())
        {
            if (const auto ratio = c->getFixedAspectRatio(); ratio > 0.0)
                w = juce::roundToInt (h * ratio);
            h = juce::jlimit (c->getMinimumHeight(), juce::jmax (c->getMinimumHeight(), c->getMaximumHeight()), h);
            w = juce::jlimit (c->getMinimumWidth(),  juce::jmax (c->getMinimumWidth(),  c->getMaximumWidth()),  w);
        }

        if (ed.getWidth() != w || ed.getHeight() != h)
            ed.setSize (w, h);
    }

    // Every plugin gets the bar's height: one that is still taller or shorter
    // (it cannot resize that far, or not at all) is asked to draw itself at
    // another scale, larger as well as smaller. VST3 plugins support this;
    // the others keep their own size.
    if (content->plugin.isVST3() && ed.getHeight() > 0)
    {
        const float wanted = juce::jlimit (0.35f, 3.0f, content->rackScale * (float) maxHeight / (float) ed.getHeight());
        const bool offBy = std::abs (ed.getHeight() - maxHeight) > juce::jmax (4, maxHeight / 50);

        if (offBy && std::abs (wanted - content->rackScale) > 0.01f)
        {
            content->rackScale = wanted;
            ed.setScaleFactor (wanted);
        }
    }
}

void AudioEngineManager::beforeOpeningEditor (te::ExternalPlugin& plugin)
{
    auto& behaviour = behaviourOf (engine);
    behaviour.disconnectEndedPlugins();

    // Its window is where a bridged Windows plugin is most likely to fail, and if
    // it does while Aerion waits for it, nothing can save the session.
    if (onAutoSaveNeeded != nullptr && behaviour.bridgedPlugins.isWatching (plugin.desc.fileOrIdentifier))
        onAutoSaveNeeded();
}

std::unique_ptr<juce::Component> AudioEngineManager::createEmbeddedEditor (te::Plugin& plugin)
{
    if (! hasOwnEditor (plugin) || hasPluginFaulted (&plugin))
        return {};

    // A plugin has one editor: not while its own window shows it.
    if (plugin.windowState != nullptr && plugin.windowState->isWindowShowing())
        return {};

    beforeOpeningEditor (static_cast<te::ExternalPlugin&> (plugin));
    if (hasPluginFaulted (&plugin))
        return {};

    auto content = std::make_unique<AerionPluginEditorContent> (static_cast<te::ExternalPlugin&> (plugin));
    if (content->editor == nullptr || dynamic_cast<juce::GenericAudioProcessorEditor*> (content->editor.get()) != nullptr)
        return {};

    return content;
}

void AudioEngineManager::setSelectedTracks (const juce::Array<te::Track*>& tracks)
{
    te::SelectableList list;

    for (auto* t : tracks)
        if (t != nullptr)
            list.add (t);

    if (list.isEmpty())
        selectionManager.deselectAll();
    else
        selectionManager.select (list);
}

std::unique_ptr<te::EngineBehaviour> AudioEngineManager::makeEngineBehaviour()
{
    return std::make_unique<AerionEngineBehaviour>();
}

bool AudioEngineManager::handlePluginFault (const void* key, PluginFaultMonitor::Stage stage, const juce::String& reason)
{
    if (edit == nullptr)
        return false;

    for (auto* plugin : te::getAllPlugins (*edit, false))
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);

        if (external == nullptr || static_cast<const void*> (external) != key)
            continue;

        const bool ended = stage == PluginFaultMonitor::Stage::processEnded;
        if (! ended && behaviourOf (engine).processOfPluginHasEnded (*external))
            return false;   // comes again, as that

        const auto name = external->getName();
        juce::Logger::writeToLog ("Plugin fault: " + name
                                  + (ended ? juce::String (": its Windows process has ended; disconnected it.")
                                           : " crashed while " + PluginFaultMonitor::describeStage (stage)
                                               + " (" + reason + "); bypassing it."));
        if (ended && external->windowState != nullptr)
            external->windowState->closeWindowExplicitly();

        external->setEnabled (false);
        edit->pluginChanged (*external);
        broadcastChange();
        listeners.call ([&] (Listener& l) { l.pluginFaulted (name, stage, reason); });
        return true;
    }

    // Not in the current Edit (e.g. a render). It stays skipped.
    return false;
}

bool AudioEngineManager::hasPluginFaulted (te::Plugin* plugin) const
{
    auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);
    return external != nullptr && pluginFaults->hasFaulted (external);
}

juce::String AudioEngineManager::profileName (const juce::String& program)
{
    const auto profile = juce::File::createLegalFileName (juce::SystemStats::getEnvironmentVariable ("AERION_PROFILE", {})).trim();
    return program + (profile.isNotEmpty() ? " " + profile : juce::String());
}

juce::PropertiesFile::Options AudioEngineManager::userSettingsOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName     = profileName ("Aerion DAW");
    options.filenameSuffix      = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    options.folderName          = "AerionDAW";
    // The test programs must not touch the user's settings, nor the mark in them
    // that says Aerion is running and offers to recover after a crash.
    if (juce::JUCEApplicationBase::getInstance() == nullptr)
        options.applicationName = "Aerion DAW tests";
    return options;
}

AudioEngineManager::AudioEngineManager()
{
    const auto ctorStartMs = juce::Time::getMillisecondCounterHiRes();

    pluginFaults = &faultMonitorFor (engine);
    pluginFaults->onFault = [this] (const void* key, PluginFaultMonitor::Stage stage, const juce::String& reason)
    {
        return handlePluginFault (key, stage, reason);
    };

    appProperties.setStorageParameters (userSettingsOptions());

    // Crash detection: check if previous session terminated cleanly
    auto* s = appProperties.getUserSettings();
    bool wasRunning = s ? s->getBoolValue("sessionRunning", false) : false;
    auto recoveryFile = getRecoveryFile();
    hadCrash = wasRunning && recoveryFile.existsAsFile();
    // Mark this session as running
    if (s)
    {
        s->setValue("sessionRunning", true);
        s->saveIfNeeded();
    }

    recentProjects.setMaxNumberOfItems (10);
    recentProjects.restoreFromString (
        appProperties.getUserSettings()->getValue ("recentProjects"));

    macros = Aerion::Macros::load (appProperties.getUserSettings());   // first: the keymap has their keys
    keymap.loadFrom (appProperties.getUserSettings());
    midiLearnWatcher = std::make_unique<MidiLearnWatcher> (*this);
    engine.getPluginManager().createBuiltInType<ClipGainEnvelope::Plugin>();
    Devices::registerFormat (engine.getPluginManager().pluginFormatManager);
    Devices::addTo (engine.getPluginManager().knownPluginList);
    Devices::Device::keyGuide = [this]
    {
        if (! keyGuide || edit == nullptr) return 0;
        const auto key = getKeyAt (getTransportPosition());
        int notes = key.root * 4096;
        for (int n = 0; n < 12; ++n) if (key.contains (n)) notes |= 1 << n;
        return notes;
    };
    keyGuide = appProperties.getUserSettings()->getBoolValue ("keyGuide", false);
    setKeyboardTouch ((Aerion::KeyboardTouch) juce::jlimit (-1, 1, appProperties.getUserSettings()->getIntValue ("keyboardTouch", 0)));
    Devices::Riffs::addToTrack = [this] (juce::AudioProcessor& p, const juce::File& f) { return addMidiToTrackOf (p, f); };

    {
        auto& ecm = engine.getExternalControllerManager();
        ecm.isVisibleOnControlSurface = [] (const te::Track& t)
        {
            return t.isAudioTrack() || t.isFolderTrack();
        };
    }

    // Session/edit first (cheap vs driver init). Opening devices is deferred to the next
    // message so the main window can show and pump events while the OS loads ASIO/WASAPI.
    setupInitialEdit();
    applyDefaultMidiMappings (nullptr);
    edit->getUndoManager().clearUndoHistory();   // setting it up is not an edit to undo
    assignMissingTrackColours();
    markEditSaved();   // the user's default mappings are not an edit
    juce::Logger::writeToLog ("Startup: AudioEngineManager setupInitialEdit completed in "
                              + juce::String (juce::Time::getMillisecondCounterHiRes() - ctorStartMs, 1)
                              + " ms");
    startTimerHz (30);

    juce::MessageManager::callAsync ([this, safe = juce::WeakReference<AudioEngineManager> (this)]
    {
        if (safe == nullptr || closing.load()) return;   // closed before its first message

        const auto deviceStartMs = juce::Time::getMillisecondCounterHiRes();

        // Opening devices can make Tracktion update the Edit's input device state.
        // That is not a user edit, so it must not mark a clean project as changed.
        const bool editWasClean = ! hasUnsavedEdits();

        std::unique_ptr<juce::XmlElement> savedAudioState (appProperties.getUserSettings()->getXmlValue ("audioDeviceState"));
        const bool firstRun = (savedAudioState == nullptr);

        if (savedAudioState != nullptr)
            engine.getDeviceManager().deviceManager.initialise (2, 2, savedAudioState.get(), true);
        else
            engine.getDeviceManager().initialise (2, 2);

        if (closing.load())
        {
            engine.getDeviceManager().closeDevices();
            return;
        }

        if (firstRun)
            applyBeginnerFriendlyDefaults (engine);
        else
            clampExcessiveAudioBufferSize (engine);

        engine.getDeviceManager().enableOutputClipping (true);
        installMasterTap();
        engine.getDeviceManager().deviceManager.addChangeListener (this);
        audioDevicesConnected = true;
        syncControlSurfaceBindings();

        if (editWasClean)
            markEditSaved();
        juce::Logger::writeToLog ("Startup: audio device init completed in "
                                  + juce::String (juce::Time::getMillisecondCounterHiRes() - deviceStartMs, 1)
                                  + " ms");
        broadcastStatusChange();
    });
}

namespace
{
    // The engine whose analysers the master tap feeds (one at a time).
    std::atomic<AudioEngineManager*> masterTapOwner { nullptr };
}

void AudioEngineManager::installMasterTap()
{
    if (masterTap == nullptr)
        masterTap = std::make_unique<Aerion::OutputTap> (loudnessAnalyser, spectrumAnalyser, correlationMeter, &outputPeak);
    masterTapOwner = this;
    Aerion::installMasterTapHook (*masterTap);
}

void AudioEngineManager::removeMasterTap()
{
    auto* self = this;
    if (masterTapOwner.compare_exchange_strong (self, nullptr))
        Aerion::removeMasterTapHook();
}

AudioEngineManager::~AudioEngineManager()
{
    closing.store (true);
    Devices::Riffs::addToTrack = nullptr;
    Devices::Device::keyGuide = nullptr;
    activeMeasurement = nullptr;   // it renders with this engine
    activeWindowUse = nullptr;
    cancelActiveFreezeJobs();

    // Clear crash detection sentinel: this session is terminating cleanly
    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue("sessionRunning", false);
        s->saveIfNeeded();
    }

    // Any in-flight callAsync from the scan thread that wins the WeakReference
    // race must find null callbacks instead of a half-destructed engine.
    onScanProgress = nullptr;
    onScanFinished = nullptr;

    stopTimer();

    if (audioDevicesConnected)
    {
        // The tap refers to the analysers, members destroyed before the engine.
        engine.getDeviceManager().setGlobalOutputAudioProcessor (nullptr);
        engine.getDeviceManager().removeChangeListener (this);
        if (auto state = engine.getDeviceManager().deviceManager.createStateXml())
        {
            appProperties.getUserSettings()->setValue ("audioDeviceState", state.get());
            appProperties.getUserSettings()->saveIfNeeded();
        }
    }

    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue ("recentProjects", recentProjects.toString());
        s->saveIfNeeded();
    }

    // Everything that must be saved is saved. A scan that cannot be stopped in
    // time (a plugin that is slow to load, scanned inside Aerion itself) must not
    // keep Aerion open: the engine cannot be freed while it still runs, and
    // waiting for it would hold up whatever follows, such as an installer.
    if (! stopScanThread (kScanStopWaitMs))
    {
        juce::Logger::writeToLog ("Quit: a plugin scan is still running; ending Aerion without waiting for it");
        if (onForcedQuit)
            onForcedQuit();
        ProcessExit::endNow (0);
    }

    engine.getDeviceManager().closeDevices();
    releaseEditResources();
    pluginFaults->onFault = nullptr;
    activeWindowUse = nullptr;   // it holds a plugin of the project
    edit = nullptr;
    removeMasterTap();   // after the Edit's graph, which holds the tap's nodes
}

void AudioEngineManager::releaseEditResources()
{
    // Meters hold a reference to each track's LevelMeterPlugin. If that is the
    // last reference, the plugin's destructor calls back into its Edit, so
    // these must go while the Edit is still alive, never after it is replaced.
    trainer.stop();
    setPracticeSpeed (100);
    engine.getExternalControllerManager().setCurrentEdit (nullptr, nullptr);
    trackMeters.clear();
    thumbnails.clear();
    paramsInGesture.clear();   // parameters of this Edit
    selectionManager.deselectAll();

    // Faults are keyed by plugin address, which a new Edit may reuse.
    pluginFaults->clear();
}

//==============================================================================
// Moves a plugin already in `list` to just before `next`, or behind the last
// plugin. (PluginList::insertPlugin works out the place before it takes the
// plugin out, so there a plugin moved down lands one place too far.)
// With an undo manager the move is part of the current step. Adding and removing
// plugins always is, so a move that is not would leave Undo looking in the wrong place.
static void movePluginBefore (te::PluginList& list, te::Plugin& plugin, te::Plugin* next, juce::UndoManager* um)
{
    if (&plugin == next)
        return;

    const te::Plugin::Ptr keepAlive (&plugin);
    auto parent = list.state;
    auto state  = plugin.state;
    parent.removeChild (state, um);

    int index = -1;
    if (next != nullptr)
        index = parent.indexOf (next->state);
    else
        for (int i = 0; i < parent.getNumChildren(); ++i)
            if (parent.getChild (i).hasType (te::IDs::PLUGIN))
                index = i + 1;
    parent.addChild (state, index, um);
}

// The track's fader or meter, whichever comes first: insert devices go before it.
static te::Plugin* firstFaderPlugin (te::Track& track)
{
    for (auto* p : track.pluginList)
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr
            || dynamic_cast<te::VCAPlugin*> (p) != nullptr)
            return p;
    return nullptr;
}

// Where Aerion's own EQ, filters and sends start: after an instrument, as they
// would get silence before it.
static int indexAfterInstruments (te::Track& track)
{
    for (int i = track.pluginList.size(); --i >= 0;)
        if (track.pluginList[i]->isSynth())
            return i + 1;
    return 0;
}

bool AudioEngineManager::fixPluginOrder (te::Track* track)
{
    if (track == nullptr)
        return false;
    if (auto* at = dynamic_cast<te::AudioTrack*> (track))
        if (isTrackFrozen (at) || isTrackFreezing (at))
            return false;

    auto& list = track->pluginList;
    auto* um = &edit->getUndoManager();
    bool moved = false;

    if (auto* fader = firstFaderPlugin (*track))
    {
        juce::Array<te::Plugin*> late;
        for (int i = list.indexOf (fader) + 1; i < list.size(); ++i)
            if (isInsertDevice (list[i]) || list[i]->isSynth())
                late.add (list[i]);
        for (auto* p : late)
            movePluginBefore (list, *p, fader, um);
        moved = ! late.isEmpty();
    }

    const int afterInstruments = indexAfterInstruments (*track);
    juce::Array<te::Plugin*> early;
    for (int i = 0; i < afterInstruments; ++i)
        if (auto* p = list[i])
            if (dynamic_cast<te::EqualiserPlugin*> (p) != nullptr || dynamic_cast<te::LowPassPlugin*> (p) != nullptr
                || dynamic_cast<te::AuxSendPlugin*> (p) != nullptr)
                early.add (p);
    auto* next = list[afterInstruments];
    for (auto* p : early)
        movePluginBefore (list, *p, next, um);

    return moved || ! early.isEmpty();
}

static te::EqualiserPlugin* findUtilityEQ (te::Track* track)
{
    if (track != nullptr)
        for (auto* p : track->pluginList)
            if (auto* eq = dynamic_cast<te::EqualiserPlugin*> (p))
                return eq;
    return nullptr;
}

static te::EqualiserPlugin* getOrCreateUtilityEQ (te::Track* track, te::Edit& edit)
{
    if (auto* eq = findUtilityEQ (track))
        return eq;

    // Front of the list, after an instrument (it would otherwise filter silence).
    if (auto* audioTrack = dynamic_cast<te::AudioTrack*> (track))
    {
        auto p = edit.getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {});
        if (p != nullptr)
        {
            track->pluginList.insertPlugin (p, indexAfterInstruments (*track), nullptr);
            return dynamic_cast<te::EqualiserPlugin*> (p.get());
        }
    }
    
    return nullptr;
}

// The track's high- and low-pass filters: Tracktion's 12 dB/octave filter,
// one of each, marked so they are told apart from a filter the user adds.
// At 20 Hz (HPF) or 20 kHz (LPF) a filter is off and costs nothing.
// (They used to move the EQ's shelves, which do nothing at 0 dB gain.)
static const juce::Identifier kTrackFilterRole ("aerionTrackFilter");
static constexpr float kHpfOffHz = 20.5f, kLpfOffHz = 19990.0f;

static te::LowPassPlugin* findTrackFilter (te::Track* track, bool highPass)
{
    if (track == nullptr)
        return nullptr;

    for (auto* p : track->pluginList)
        if (auto* f = dynamic_cast<te::LowPassPlugin*> (p))
            if (f->state.getProperty (kTrackFilterRole).toString() == (highPass ? "hpf" : "lpf"))
                return f;
    return nullptr;
}

static te::LowPassPlugin* getOrCreateTrackFilter (te::Track* track, te::Edit& edit, bool highPass)
{
    if (auto* f = findTrackFilter (track, highPass))
        return f;

    if (dynamic_cast<te::AudioTrack*> (track) == nullptr)
        return nullptr;

    auto p = edit.getPluginCache().createNewPlugin (te::LowPassPlugin::xmlTypeName, {});
    auto* f = dynamic_cast<te::LowPassPlugin*> (p.get());
    if (f == nullptr)
        return nullptr;

    f->state.setProperty (kTrackFilterRole, highPass ? "hpf" : "lpf", nullptr);
    f->mode = highPass ? "highpass" : "lowpass";

    // At the front, after an instrument; the high-pass before the low-pass.
    int index = indexAfterInstruments (*track);
    if (! highPass && findTrackFilter (track, true) != nullptr)
        index = track->pluginList.indexOf (findTrackFilter (track, true)) + 1;

    track->pluginList.insertPlugin (p, index, nullptr);
    return f;
}

static float getTrackFilterFreq (te::Track* track, bool highPass)
{
    if (auto* f = findTrackFilter (track, highPass); f != nullptr && f->isEnabled())
        return f->frequencyValue.get();
    return highPass ? 20.0f : 20000.0f;
}

static void setTrackFilterFreq (te::Track* track, te::Edit& edit, bool highPass, float freq)
{
    const bool off = highPass ? freq <= kHpfOffHz : freq >= kLpfOffHz;

    if (off)
    {
        if (auto* f = findTrackFilter (track, highPass))
            f->setEnabled (false);
        return;
    }

    if (auto* f = getOrCreateTrackFilter (track, edit, highPass))
    {
        f->frequency->setParameter (freq, juce::sendNotification);
        f->setEnabled (true);
    }
}

float AudioEngineManager::getTrackHPF (te::Track* track)
{
    return getTrackFilterFreq (track, true);
}

void AudioEngineManager::setTrackHPF (te::Track* track, float freq)
{
    if (edit != nullptr)
        setTrackFilterFreq (track, *edit, true, freq);
}

float AudioEngineManager::getTrackLPF (te::Track* track)
{
    return getTrackFilterFreq (track, false);
}

void AudioEngineManager::setTrackLPF (te::Track* track, float freq)
{
    if (edit != nullptr)
        setTrackFilterFreq (track, *edit, false, freq);
}

bool AudioEngineManager::getTrackPhase (te::Track* track)
{
    // Only looks: the Inspector asks on each paint, and adding the EQ here made
    // selecting a track an edit, which came back after every undo.
    if (auto* eq = findUtilityEQ (track))
        return eq->phaseInvert.get();
    return false;
}

void AudioEngineManager::setTrackPhase (te::Track* track, bool phaseInverted)
{
    if (auto* eq = phaseInverted ? getOrCreateUtilityEQ (track, *edit) : findUtilityEQ (track))
        eq->phaseInvert = phaseInverted;
}

bool AudioEngineManager::getTrackMono (te::Track* track)
{
    if (track == nullptr) return false;
    // Use a custom property on the track's state ValueTree for now.
    // In a real implementation, this would toggle a mono-summing plugin.
    return track->state.getProperty ("isMono", false);
}

void AudioEngineManager::setTrackMono (te::Track* track, bool mono)
{
    if (track == nullptr) return;
    track->state.setProperty ("isMono", mono, nullptr);
    broadcastChange();
    
    // Logic to insert/remove a mono plugin could go here.
}

void AudioEngineManager::addSendToNewBus (te::Track* track)
{
    if (track == nullptr) return;
    
    // 1. Create a new audio track for the bus
    auto busTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (busTrack == nullptr) return;
    
    // Find an unused bus number
    juce::Array<int> usedBusNumbers;
    for (auto* t : te::getAllTracks (*edit))
        for (auto* p : t->pluginList)
            if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p))
                usedBusNumbers.addIfNotAlreadyThere (send->getBusNumber());

    int busNum = 0;
    while (usedBusNumbers.contains (busNum))
        ++busNum;

    busTrack->setName (te::AuxSendPlugin::getDefaultBusName (busNum));

    // 2. Add AuxReturn to the new track
    auto retPlug = edit->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {});
    if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (retPlug.get()))
    {
        ret->busNumber = busNum;
        busTrack->pluginList.insertPlugin (retPlug, 0, nullptr);
    }

    // 3. Add AuxSend to the source track
    auto sendPlug = edit->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
    if (auto* send = dynamic_cast<te::AuxSendPlugin*> (sendPlug.get()))
    {
        send->busNumber = busNum;
        send->setGainDb (-6.0f);
        track->pluginList.insertPlugin (sendPlug, indexAfterInstruments (*track), nullptr);
    }
}

void AudioEngineManager::setAuxSendLevelDb (te::AuxSendPlugin* plugin, float db)
{
    if (plugin != nullptr)
        plugin->setGainDb (db);
}

float AudioEngineManager::getAuxSendLevelDb (te::AuxSendPlugin* plugin)
{
    if (plugin != nullptr)
        return plugin->getGainDb();
    return -100.0f;
}

void AudioEngineManager::saveMixSnapshot (const juce::String& name)
{
    auto snapshots = edit->state.getOrCreateChildWithName (IDs::MixSnapshots, nullptr);
    juce::ValueTree snapshot (IDs::Snapshot);
    snapshots.appendChild (snapshot, nullptr);
    snapshot.setProperty (IDs::name, name, nullptr);

    for (auto* t : te::getAudioTracks (*edit))
    {
        juce::ValueTree trackData (IDs::Data);
        snapshot.appendChild (trackData, nullptr);
        trackData.setProperty (IDs::id, t->itemID.toString(), nullptr);
        trackData.setProperty (IDs::level, getTrackVolumeDb (t), nullptr);
        trackData.setProperty (IDs::pan, getTrackPan (t), nullptr);
        trackData.setProperty (IDs::mute, t->isMuted (false), nullptr);
        trackData.setProperty (IDs::solo, t->isSolo (false), nullptr);
    }
}

void AudioEngineManager::recallMixSnapshot (const juce::String& name)
{
    auto snapshots = edit->state.getChildWithName (IDs::MixSnapshots);
    if (! snapshots.isValid()) return;
    
    auto snapshot = snapshots.getChildWithProperty (IDs::name, name);
    if (! snapshot.isValid()) return;
    
    for (int i = 0; i < snapshot.getNumChildren(); ++i)
    {
        auto data = snapshot.getChild (i);
        if (auto* t = te::findTrackForID (*edit, te::EditItemID::fromString (data.getProperty (IDs::id).toString())))
        {
            setTrackVolumeDb (t, (float) data.getProperty (IDs::level));
            setTrackPan (t, (float) data.getProperty (IDs::pan));
            t->setMute (data.getProperty (IDs::mute));
            t->setSolo (data.getProperty (IDs::solo));
        }
    }
}

juce::StringArray AudioEngineManager::getMixSnapshotNames()
{
    juce::StringArray names;
    auto snapshots = edit->state.getChildWithName (IDs::MixSnapshots);
    for (int i = 0; i < snapshots.getNumChildren(); ++i)
        names.add (snapshots.getChild (i).getProperty (IDs::name).toString());
    return names;
}

int AudioEngineManager::getPluginNumPrograms (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* pi = ext->getAudioPluginInstance())
            return pi->getNumPrograms();
    return 0;
}

juce::String AudioEngineManager::getPluginProgramName (te::Plugin* plugin, int index)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* pi = ext->getAudioPluginInstance())
            return pi->getProgramName (index);
    return {};
}

void AudioEngineManager::setPluginProgram (te::Plugin* plugin, int index)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* pi = ext->getAudioPluginInstance())
        {
            pi->setCurrentProgram (index);
            plugin->edit.pluginChanged (*plugin);
        }
}

bool AudioEngineManager::hasAudioDevice() const   { return engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr; }

void AudioEngineManager::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // An interface that was plugged in, or switched on, after Aerion started.
    // Tried once for every change in what is connected.
    if (auto& adm = engine.getDeviceManager().deviceManager; adm.getCurrentAudioDevice() == nullptr)
    {
        juce::StringArray there;
        for (auto* type : adm.getAvailableDeviceTypes())
            for (bool inputs : { false, true })
                there.addArray (type->getDeviceNames (inputs));
        if (const auto now = there.joinIntoString ("|"); std::exchange (devicesTried, now) != now && ! there.isEmpty())
        {
            std::unique_ptr<juce::XmlElement> saved (appProperties.getUserSettings()->getXmlValue ("audioDeviceState"));
            const auto error = adm.initialise (2, 2, saved.get(), true);
            juce::Logger::writeToLog ("Audio devices changed: " + (hasAudioDevice() ? "opened " + adm.getCurrentAudioDevice()->getName() : "none opened. " + error));
            broadcastStatusChange();
        }
        if (! hasAudioDevice())
            return;   // the settings keep the device the user chose
    }

    if (auto state = engine.getDeviceManager().deviceManager.createStateXml())
    {
        appProperties.getUserSettings()->setValue ("audioDeviceState", state.get());
        appProperties.getUserSettings()->saveIfNeeded();
    }
}

void AudioEngineManager::setupInitialEdit()
{
    if (edit != nullptr && editListener != nullptr)
        edit->removeListener (editListener.get());

    activeWindowUse = nullptr;
    edit = te::Edit::createSingleTrackEdit (engine);

    attachEditListenerToCurrentEdit();

    // Set a default recording directory
    auto recDir = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Recordings");
    recDir.createDirectory();
    engine.getPropertyStorage().setDefaultLoadSaveDirectory ("recordings", recDir);

    edit->getTransport().setLoopRange (te::TimeRange (te::TimePosition::fromSeconds (0.0),
                                                       te::TimeDuration::fromSeconds (4.0)));
    edit->getTransport().looping = false;

    // Start with an empty session  -  remove the track that createSingleTrackEdit added.
    for (auto* t : te::getAudioTracks (*edit))
        edit->deleteTrack (t);

    // Use Tracktion's built-in click track; start disabled.
    edit->clickTrackEnabled = false;

    // Ensure master track is clean
    if (auto master = edit->getMasterTrack())
    {
        for (int i = master->pluginList.size(); --i >= 0;)
            master->pluginList.getPlugins()[i]->deleteFromParent();

        // Default master bus at 0.0 dB (Tracktion often starts lower).
        setTrackVolumeDb (master, 0.0f);
    }
}

//==============================================================================
// Timecode helpers

namespace
{
    const juce::Identifier kTimecodeRateID  ("aerionTimecodeRate");
    const juce::Identifier kTimecodeStartID ("aerionTimecodeStart");

    constexpr const char* kMtcOutKey    = "sync.mtcOutput";
    constexpr const char* kMtcInKey     = "sync.mtcInput";
    constexpr const char* kFollowMtcKey = "sync.followMtc";

    /** The nearest valid label at `rate`: fields clamped, a skipped
        drop-frame label moved on to frame 02. */
    Aerion::Timecode::Parts sanitiseStart (Aerion::Timecode::Parts p, Aerion::Timecode::Rate rate)
    {
        using namespace Aerion::Timecode;
        p.hours   = juce::jlimit (0, 23, p.hours);
        p.minutes = juce::jlimit (0, 59, p.minutes);
        p.seconds = juce::jlimit (0, 59, p.seconds);
        p.frames  = juce::jlimit (0, nominalFps (rate) - 1, p.frames);
        if (! isValid (p, rate))
            p.frames = 2;
        return p;
    }

    std::shared_ptr<te::MidiInputDevice> findPhysicalMidiInput (te::Engine& engine, const juce::String& name)
    {
        if (name.isEmpty())
            return {};

        for (auto& d : engine.getDeviceManager().getMidiInDevices())
            if (dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()) != nullptr && d->getName() == name)
                return d;

        return {};
    }

    te::MidiOutputDevice* findMidiOutput (te::Engine& engine, const juce::String& name)
    {
        if (name.isEmpty())
            return nullptr;

        auto& dm = engine.getDeviceManager();
        for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
            if (auto* mo = dm.getMidiOutDevice (i); mo != nullptr && mo->getName() == name)
                return mo;

        return nullptr;
    }

    /** Re-applies the settings to Tracktion when an undo or redo changes them. */
    struct TimecodeStateListener : public juce::ValueTree::Listener
    {
        TimecodeStateListener (juce::ValueTree s, std::function<void()> f)
            : state (std::move (s)), changed (std::move (f))
        {
            state.addListener (this);
        }

        ~TimecodeStateListener() override   { state.removeListener (this); }

        void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier& id) override
        {
            if (t == state && (id == kTimecodeRateID || id == kTimecodeStartID))
                changed();
            if (t == state && id == IDs::scoreFeel)
                feelChanged();
        }

        juce::ValueTree state;
        std::function<void()> changed, feelChanged = [] {};
    };
}

void AudioEngineManager::attachEditListenerToCurrentEdit()
{
    if (edit == nullptr)
        return;

    if (editListener == nullptr)
        editListener = std::make_unique<EditListener> (*this);

    edit->addListener (editListener.get());

    // Writing is switched per track by its automation mode (Read writes
    // nothing), so Tracktion's global write switch stays on.
    edit->getAutomationRecordManager().setReadingAutomation (true);
    edit->getAutomationRecordManager().setWritingAutomation (true);
    syncControlSurfaceBindings();
    applyClickOutputToEdit();

    timecodeStateListener = std::make_unique<TimecodeStateListener> (edit->state, [this] { applySyncToEdit(); });
    static_cast<TimecodeStateListener*> (timecodeStateListener.get())->feelChanged = [this] { edit->restartPlayback(); broadcastChange(); };   // notes are played at other times now
    applySyncToEdit();
}

namespace
{
    constexpr const char* kMackieEnabledKey  = "controlSurfaces.mackieEnabled";
    constexpr const char* kMackieXtCountKey  = "controlSurfaces.mackieXtCount";

    juce::String mackieUnitInKey (int unitIndex)  { return "controlSurfaces.mackieUnit." + juce::String (unitIndex) + ".in"; }
    juce::String mackieUnitOutKey (int unitIndex) { return "controlSurfaces.mackieUnit." + juce::String (unitIndex) + ".out"; }

    juce::Array<te::ExternalController*> collectMackieControllers (te::ExternalControllerManager& ecm)
    {
        juce::Array<te::ExternalController*> out;
        for (auto* c : ecm.getControllers())
        {
            if (c == nullptr)
                continue;
            const auto name = c->getName();
            if (name == AudioEngineManager::kMackieMcuName
                || name.startsWith (juce::String (AudioEngineManager::kMackieMcuName) + " XT #"))
                out.add (c);
        }
        return out;
    }
}

void AudioEngineManager::syncControlSurfaceBindings()
{
    auto& ecm = engine.getExternalControllerManager();
    auto* settings = appProperties.getUserSettings();
    const bool enabled = settings != nullptr && settings->getBoolValue (kMackieEnabledKey, false);
    const int xtCount  = settings != nullptr ? juce::jlimit (0, kMaxMackieExtenders, settings->getIntValue (kMackieXtCountKey, 0)) : 0;

    if (ecm.getXTCount (kMackieMcuName) != xtCount)
        ecm.setXTCount (kMackieMcuName, xtCount);

    const auto units = collectMackieControllers (ecm);
    for (int i = 0; i < units.size(); ++i)
    {
        auto* ctrl = units[i];
        const juce::String inPort  = (enabled && settings != nullptr) ? settings->getValue (mackieUnitInKey (i))  : juce::String();
        const juce::String outPort = (enabled && settings != nullptr) ? settings->getValue (mackieUnitOutKey (i)) : juce::String();

        if (ctrl->getInputDeviceName (0) != inPort)
            ctrl->setMidiInputDevice (0, inPort);
        if (ctrl->getOutputDeviceName (0) != outPort)
            ctrl->setBackChannelDevice (0, outPort);
    }

    ecm.midiInOutDevicesChanged();

    if (enabled && edit != nullptr)
    {
        ecm.setCurrentEdit (edit.get(), &selectionManager);
        for (auto* ctrl : units)
        {
            ctrl->currentEditChanged (edit.get());
            ctrl->currentSelectionManagerChanged (&selectionManager);
        }
    }
    else
    {
        ecm.setCurrentEdit (nullptr, nullptr);
        for (auto* ctrl : units)
        {
            ctrl->currentEditChanged (nullptr);
            ctrl->currentSelectionManagerChanged (nullptr);
        }
    }

    engine.getPropertyStorage().flushSettingsToDisk();
}

bool AudioEngineManager::isMackieControlEnabled() const
{
    if (auto* s = appProperties.getUserSettings())
        return s->getBoolValue (kMackieEnabledKey, false);
    return false;
}

void AudioEngineManager::setMackieControlEnabled (bool enabled)
{
    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue (kMackieEnabledKey, enabled);
        s->saveIfNeeded();
    }
    syncControlSurfaceBindings();
    broadcastStatusChange();
}

int AudioEngineManager::getMackieExtenderCount() const
{
    if (auto* s = appProperties.getUserSettings())
        return juce::jlimit (0, kMaxMackieExtenders, s->getIntValue (kMackieXtCountKey, 0));
    return 0;
}

void AudioEngineManager::setMackieExtenderCount (int numExtenders)
{
    numExtenders = juce::jlimit (0, kMaxMackieExtenders, numExtenders);
    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue (kMackieXtCountKey, numExtenders);
        s->saveIfNeeded();
    }
    syncControlSurfaceBindings();
    broadcastStatusChange();
}

juce::Array<AudioEngineManager::ControlSurfaceUnit> AudioEngineManager::getMackieControlUnits() const
{
    juce::Array<ControlSurfaceUnit> result;
    auto& ecm = const_cast<AudioEngineManager*> (this)->engine.getExternalControllerManager();
    auto* settings = const_cast<AudioEngineManager*> (this)->appProperties.getUserSettings();
    const auto units = collectMackieControllers (ecm);
    const auto inPorts  = getControlSurfaceMidiInputs();
    const auto outPorts = getControlSurfaceMidiOutputs();

    for (int i = 0; i < units.size(); ++i)
    {
        ControlSurfaceUnit u;
        u.name       = units[i]->getName();
        u.midiInput  = settings != nullptr ? settings->getValue (mackieUnitInKey (i))  : units[i]->getInputDeviceName (0);
        u.midiOutput = settings != nullptr ? settings->getValue (mackieUnitOutKey (i)) : units[i]->getOutputDeviceName (0);
        u.inputConnected  = u.midiInput.isNotEmpty()  && inPorts.contains (u.midiInput);
        u.outputConnected = u.midiOutput.isNotEmpty() && outPorts.contains (u.midiOutput);
        result.add (std::move (u));
    }

    return result;
}

void AudioEngineManager::setMackieUnitMidiInput (int unitIndex, const juce::String& portName)
{
    if (unitIndex < 0 || unitIndex > kMaxMackieExtenders)
        return;

    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue (mackieUnitInKey (unitIndex), portName);
        s->saveIfNeeded();
    }
    syncControlSurfaceBindings();
    broadcastStatusChange();
}

void AudioEngineManager::setMackieUnitMidiOutput (int unitIndex, const juce::String& portName)
{
    if (unitIndex < 0 || unitIndex > kMaxMackieExtenders)
        return;

    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue (mackieUnitOutKey (unitIndex), portName);
        s->saveIfNeeded();
    }
    syncControlSurfaceBindings();
    broadcastStatusChange();
}

juce::StringArray AudioEngineManager::getControlSurfaceMidiInputs() const
{
    if (auto* ctrl = getMackieController (0))
    {
        auto ports = ctrl->getMidiInputPorts();
        if (! ports.isEmpty())
            return ports;
    }

    juce::StringArray names;
    for (const auto& info : juce::MidiInput::getAvailableDevices())
        if (info.name.isNotEmpty())
            names.addIfNotAlreadyThere (info.name);
    return names;
}

juce::StringArray AudioEngineManager::getControlSurfaceMidiOutputs() const
{
    if (auto* ctrl = getMackieController (0))
    {
        auto ports = ctrl->getMidiOutputPorts();
        if (! ports.isEmpty())
            return ports;
    }

    juce::StringArray names;
    for (const auto& info : juce::MidiOutput::getAvailableDevices())
        if (info.name.isNotEmpty())
            names.addIfNotAlreadyThere (info.name);
    return names;
}

te::ExternalController* AudioEngineManager::getMackieController (int unitIndex) const
{
    auto& ecm = const_cast<AudioEngineManager*> (this)->engine.getExternalControllerManager();
    const auto units = collectMackieControllers (ecm);
    return juce::isPositiveAndBelow (unitIndex, units.size()) ? units[unitIndex] : nullptr;
}

te::Track* AudioEngineManager::findTrackById (const juce::String& id) const
{
    if (edit == nullptr || id.isEmpty())
        return nullptr;

    for (auto* track : te::getAllTracks (*edit))
        if (track != nullptr && track->itemID.toString() == id)
            return track;

    return nullptr;
}

juce::Array<te::AudioTrack*> AudioEngineManager::getAudioTracks()
{
    return te::getAudioTracks (*edit);
}

juce::Array<te::Track*> AudioEngineManager::getTopLevelTracks()
{
    // Only return user-visible tracks. Tracktion's meta-tracks
    // (Tempo / Chord / Marker / Arranger / Master) are filtered out.
    juce::Array<te::Track*> result;
    for (auto* t : te::getTopLevelTracks (*edit))
        if (dynamic_cast<te::AudioTrack*>(t) != nullptr || dynamic_cast<te::FolderTrack*>(t) != nullptr)
            result.add (t);
    return result;
}

juce::Array<te::Track*> AudioEngineManager::getMixerTracks()
{
    juce::Array<te::Track*> result;
    auto top = getTopLevelTracks();
    
    std::function<void(te::Track*)> addRecursive = [&](te::Track* t) {
        result.add (t);
        if (auto* f = dynamic_cast<te::FolderTrack*> (t))
            for (auto* child : f->getAllAudioSubTracks (false))
                addRecursive (child);
    };
    
    for (auto* t : top)
        addRecursive (t);
        
    return result;
}

juce::Colour AudioEngineManager::getTrackColour (te::Track* track) const
{
    if (track == nullptr)
        return Theme::textMuted;
    if (edit != nullptr && track == edit->getMasterTrack())
        return Theme::masterColour;

    const auto own = track->getColour();
    return own.isTransparent() ? Theme::trackPalette[0].colour : own.withAlpha (1.0f);
}

void AudioEngineManager::setTrackColour (const juce::Array<te::Track*>& tracks, juce::Colour colour, bool newUndoStep)
{
    if (edit == nullptr || tracks.isEmpty())
        return;

    if (newUndoStep)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Track Colour");
    for (auto* t : tracks)
        if (t != nullptr && t != edit->getMasterTrack())
            t->setColour (colour.withAlpha (1.0f));
}

void AudioEngineManager::assignMissingTrackColours()
{
    if (edit == nullptr)
        return;

    // Folders differ from each other and from the default colour.
    int uses[Theme::numTrackColours] = {};
    const auto tracks = getMixerTracks();   // top to bottom, a folder before what is in it

    for (auto* t : tracks)
        if (dynamic_cast<te::FolderTrack*> (t) != nullptr)
            for (int i = 1; i < Theme::numTrackColours; ++i)
                if (Theme::trackPalette[i].colour == t->getColour())
                    ++uses[i];

    auto following = Theme::trackPalette[0].colour;   // what a track takes here

    for (auto* t : tracks)
    {
        auto* folder = dynamic_cast<te::FolderTrack*> (t);
        auto* parent = t->getParentFolderTrack();

        if (t->getColour().isTransparent())
        {
            auto colour = parent != nullptr ? getTrackColour (parent) : following;
            if (folder != nullptr)
            {
                const auto pick = std::min_element (std::begin (uses) + 1, std::end (uses));
                ++*pick;
                colour = Theme::trackPalette[std::distance (std::begin (uses), pick)].colour;
            }
            t->state.setProperty (te::IDs::colour, juce::VariantConverter<juce::Colour>::toVar (colour), nullptr);
        }

        if (folder != nullptr && parent == nullptr)
            following = getTrackColour (folder);
    }
}

void AudioEngineManager::syncFolderRouting()
{
    // Ensure all tracks inside a folder are routed to that folder if it's a submix.
    for (auto* t : te::getAllTracks (*edit))
    {
        if (auto* f = dynamic_cast<te::FolderTrack*> (t))
        {
            if (f->isSubmixFolder())
            {
                for (auto* child : f->getAllAudioSubTracks (false))
                {
                    (void) child;
                    // Tracktion handles routing automatically for submix folders.
                }
            }
        }
    }
}

bool AudioEngineManager::isFolderSubmix (te::FolderTrack* folder) const
{
    return folder != nullptr && folder->isSubmixFolder();
}

void AudioEngineManager::setFolderSubmix (te::FolderTrack* folder, bool asSubmix)
{
    if (folder == nullptr || edit == nullptr)
        return;

    if (asSubmix)
    {
        if (! folder->isSubmixFolder())
        {
            // Default organisational folder uses VCA-only plugins; submix needs Volume+Meter.
            for (int i = folder->pluginList.size(); --i >= 0;)
            {
                if (auto* p = folder->pluginList[i])
                    if (dynamic_cast<te::VCAPlugin*> (p) != nullptr)
                        p->deleteFromParent();
            }

            if (folder->getVolumePlugin() == nullptr)
                if (auto p = edit->getPluginCache().createNewPlugin (te::VolumeAndPanPlugin::xmlTypeName, {}))
                    folder->pluginList.insertPlugin (p, 0, nullptr);

            if (folder->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>() == nullptr)
                if (auto p = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}))
                    folder->pluginList.insertPlugin (p, -1, nullptr);
        }
    }
    else
    {
        if (folder->isSubmixFolder())
        {
            juce::Array<te::Plugin*> toRemove;
            for (auto* p : folder->pluginList)
            {
                if (dynamic_cast<te::VCAPlugin*> (p) != nullptr) continue;
                if (dynamic_cast<te::TextPlugin*> (p) != nullptr) continue;
                toRemove.add (p);
            }

            for (auto* p : toRemove)
                p->deleteFromParent();

            if (folder->pluginList.findFirstPluginOfType<te::VCAPlugin>() == nullptr)
                if (auto p = edit->getPluginCache().createNewPlugin (te::VCAPlugin::xmlTypeName, {}))
                    folder->pluginList.insertPlugin (p, -1, nullptr);
        }
    }

    syncFolderRouting();
    broadcastChange();
}

float AudioEngineManager::getTrackPeak (te::Track* track)
{
    if (track == nullptr) return -100.0f;

    // The master has no meter plugin: it reads the device output (after the
    // master inserts and fader), the same signal the loudness meter measures.
    float latest = -100.0f;
    const bool isMaster = edit != nullptr && track == edit->getMasterTrack();

    // Find this track's LevelMeterPlugin, lazily creating one if absent.
    // The plugin's getLevelCache() is unused  -  Tracktion never writes to it.
    // Live levels arrive via measurer.processBuffer() into registered clients.
    te::LevelMeterPlugin* meterPlugin = nullptr;
    if (! isMaster)
    {
        for (auto* p : track->pluginList)
            if (auto* m = dynamic_cast<te::LevelMeterPlugin*> (p))
            {
                meterPlugin = m;
                break;
            }

        if (meterPlugin == nullptr) return -100.0f;
    }

    const auto key = track->itemID;
    auto it = trackMeters.find (key);
    if (it == trackMeters.end())
        it = trackMeters.emplace (key, std::make_unique<TrackMeter>()).first;

    auto& tm = *it->second;
    if (isMaster)
    {
        latest = juce::Decibels::gainToDecibels (outputPeak.getAndReset(), -100.0f);
    }
    else if (tm.plugin.get() != meterPlugin)
    {
        // Move the Client onto the new measurer. We deliberately keep the
        // previous plugin alive via the Plugin::Ptr above so that removing
        // the client from the old measurer here is always safe.
        if (tm.plugin != nullptr)
            tm.plugin->measurer.removeClient (tm.client);

        tm.plugin = meterPlugin;
        tm.client.reset();
        meterPlugin->measurer.addClient (tm.client);
    }

    if (! isMaster)
    {
        auto l = tm.client.getAndClearAudioLevel (0).dB;
        auto r = tm.client.getAndClearAudioLevel (1).dB;
        latest = juce::jmax (l, r);
    }

    // Track absolute maximum for peak hold readout
    tm.maxPeakDb = juce::jmax (tm.maxPeakDb, latest);

    // Decay the displayed peak at 48 dB/s with a 50 ms hold  -  same shape
    // FourOscPlugin uses for its built-in meter, so the visual feels right.
    auto now = juce::Time::getApproximateMillisecondCounter();
    int  elapsedMs = (int) (now - tm.lastUpdateMs);
    float decayed  = tm.lastPeakDb - 48.0f * (juce::jmax (0, elapsedMs - 50) / 1000.0f);

    if (latest > decayed)
    {
        tm.lastPeakDb   = latest;
        tm.lastUpdateMs = now;
    }
    else
    {
        tm.lastPeakDb = decayed;
    }

    return juce::jlimit (-100.0f, 0.0f, tm.lastPeakDb);
}

te::AudioTrack* AudioEngineManager::addAudioTrack()
{
    auto t = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (auto* at = t.get())
    {
        // Ensure every new track has a level meter plugin for UI feedback.
        if (at->getLevelMeterPlugin() == nullptr)
        {
            auto p = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {});
            at->pluginList.insertPlugin (p, 0, nullptr);
        }
        applyDefaultMidiMappings (at);
    }
    broadcastChange();
    return t.get();
}

te::AudioTrack* AudioEngineManager::addMidiTrack()
{
    auto t = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
    if (auto* at = t.get())
    {
        // Mark as MIDI track for recording purposes
        at->state.setProperty(IDs::isMidiTrack, true, nullptr);

        // No instrument: the user adds one (built-in or third-party). The
        // meter is there so the track's level shows once they do.
        if (at->getLevelMeterPlugin() == nullptr)
            at->pluginList.insertPlugin (edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}),
                                         at->pluginList.size(), nullptr);
        applyDefaultMidiMappings (at);
    }
    broadcastChange();
    return t.get();
}

bool AudioEngineManager::isMidiFile (const juce::File& file)
{
    return file.hasFileExtension ("mid;midi;smf") || Aerion::GuitarPro::isScoreFile (file);
}

bool AudioEngineManager::canReadAudioFile (const juce::File& file)
{
    if (! file.existsAsFile() || isMidiFile (file))
        return false;
    te::AudioFile af (engine, file);
    return af.isValid() && af.getLength() > 0.0;
}

bool AudioEngineManager::addMidiToTrackOf (juce::AudioProcessor& processor, const juce::File& file)
{
    if (edit == nullptr)
        return false;
    for (auto* p : te::getAllPlugins (*edit, false))
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (p);
        if (external == nullptr || external->getAudioPluginInstance() != &processor)
            continue;
        auto* track = dynamic_cast<te::AudioTrack*> (external->getOwnerTrack());
        if (track == nullptr || ! track->state.getProperty (IDs::isMidiTrack, false) || isTrackFrozen (track) || isTrackFreezing (track))
            return false;

        auto& tempo = edit->tempoSequence;
        auto bar = tempo.toBarsAndBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, getTransportPosition()) + 1.0e-4));
        bar.beats = {};
        auto start = tempo.toTime (bar);
        auto clips = track->getClips();
        std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        for (auto* c : clips)   // behind what is there
            if (c->getPosition().getStart() <= start + te::TimeDuration::fromSeconds (1.0e-3) && c->getPosition().getEnd() > start + te::TimeDuration::fromSeconds (1.0e-3))
                start = c->getPosition().getEnd();
        return importMidiFile (file, track, start.inSeconds()) != nullptr;
    }
    return false;
}

te::MidiClip* AudioEngineManager::importMidiFile (const juce::File& file, te::AudioTrack* target, double startTimeSecs)
{
    if (edit == nullptr || ! file.existsAsFile())
        return nullptr;

    if (Aerion::GuitarPro::isScoreFile (file))
    {
        juce::String problem;
        auto* clip = Aerion::GuitarPro::import (*this, file, startTimeSecs, problem);
        if (clip == nullptr)
            juce::Logger::writeToLog ("Score import: " + problem);
        return clip;
    }

    juce::OwnedArray<te::MidiList> lists;
    juce::Array<te::BeatPosition> tempoBeats;
    juce::Array<double> bpms;
    juce::Array<int> numerators, denominators;
    te::BeatDuration songLength;
    if (! te::MidiList::readSeparateTracksFromFile (file, lists, tempoBeats, bpms, numerators, denominators, songLength, false))
        return nullptr;

    // Only the file's tracks that have notes; a tempo-only track is skipped.
    juce::Array<te::MidiList*> withNotes;
    te::BeatPosition lastEnd;
    for (auto* list : lists)
        if (! list->getNotes().isEmpty())
        {
            withNotes.add (list);
            for (auto* n : list->getNotes())
                lastEnd = juce::jmax (lastEnd, n->getEndBeat());
        }
    if (withNotes.isEmpty())
        return nullptr;

    // As long as the file, or to the end of its last note, in whole bars of 4.
    auto lengthBeats = juce::jmax (songLength.inBeats(), lastEnd.inBeats());
    lengthBeats = juce::jmax (4.0, std::ceil (lengthBeats / 4.0 - 1.0e-6) * 4.0);

    auto& tempo = edit->tempoSequence;
    const auto start = te::TimePosition::fromSeconds (juce::jmax (0.0, startTimeSecs));
    const auto end = tempo.toTime (tempo.toBeats (start) + te::BeatDuration::fromBeats (lengthBeats));

    auto* um = &edit->getUndoManager();
    Aerion::UndoStep::begin (*um, "Import MIDI File");

    auto canTake = [this] (te::AudioTrack* t)
    {
        return t != nullptr && t->state.getProperty (IDs::isMidiTrack, false)
               && ! isTrackFrozen (t) && ! isTrackFreezing (t);
    };

    te::MidiClip* first = nullptr;
    te::Track* previous = target;
    for (int i = 0; i < withNotes.size(); ++i)
    {
        auto* list = withNotes[i];
        const auto trackName = list->getImportedMidiTrackName().isNotEmpty() ? list->getImportedMidiTrackName()
                                                                              : file.getFileNameWithoutExtension();
        te::AudioTrack* track = nullptr;
        if (i == 0 && canTake (target))
        {
            track = target;
        }
        else
        {
            auto t = previous != nullptr ? edit->insertNewAudioTrack (te::TrackInsertPoint (*previous, false), nullptr)
                                         : edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);
            track = t.get();
            if (track == nullptr)
                continue;
            track->state.setProperty (IDs::isMidiTrack, true, nullptr);
            if (track->getLevelMeterPlugin() == nullptr)
                track->pluginList.insertPlugin (edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}),
                                                track->pluginList.size(), nullptr);
            applyDefaultMidiMappings (track);
            track->setName (withNotes.size() == 1 ? file.getFileNameWithoutExtension() : trackName);
        }
        previous = track;

        const auto clipName = withNotes.size() == 1 ? file.getFileNameWithoutExtension() : trackName;
        if (auto clip = track->insertMIDIClip (clipName, { start, end }, nullptr))
        {
            clip->getSequence().copyFrom (*list, um);
            if (first == nullptr)
                first = clip.get();
        }

        // A pattern from Beats & Riffs brings the instrument it is written for.
        if (const auto device = Devices::Riffs::instrumentFor (file); device.isNotEmpty() && track != target)
            for (auto& info : Devices::all())
                if (device == info.id)
                    addPluginToTrack (track, PluginChoice { Devices::describe (info),
                                                            Devices::Riffs::presetFor (device, file.getParentDirectory().getFileName()) });
    }

    broadcastChange();
    return first;
}

te::AudioTrack* AudioEngineManager::createMidiTrackFromNotes (te::Track& source, te::TimeRange range,
                                                              const juce::String& name, const std::vector<ConvertedNote>& notes)
{
    if (edit == nullptr || range.getLength() <= te::TimeDuration())
        return nullptr;

    auto* um = &edit->getUndoManager();
    Aerion::UndoStep::begin (*um, "Convert to MIDI");

    auto t = edit->insertNewAudioTrack (te::TrackInsertPoint (source, false), nullptr);
    auto* at = t.get();
    if (at == nullptr)
        return nullptr;

    // Set up as addMidiTrack does.
    at->state.setProperty (IDs::isMidiTrack, true, nullptr);
    if (at->getLevelMeterPlugin() == nullptr)
        at->pluginList.insertPlugin (edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}),
                                     at->pluginList.size(), nullptr);
    applyDefaultMidiMappings (at);
    at->setName (name);

    if (auto clip = at->insertMIDIClip (name, range, nullptr))
    {
        auto& tempo = edit->tempoSequence;
        auto& seq = clip->getSequence();
        const auto startBeat = tempo.toBeats (range.getStart());
        auto beatsAt = [&] (double secs)
        {
            return te::BeatPosition() + (tempo.toBeats (range.getStart() + te::TimeDuration::fromSeconds (secs)) - startBeat);
        };

        for (const auto& n : notes)
        {
            const auto from = beatsAt (n.start);
            const auto to   = beatsAt (n.start + n.length);
            if (to <= from)
                continue;
            seq.addNote (juce::jlimit (0, 127, n.pitch), from, to - from,
                         juce::jlimit (1, 127, n.velocity), 0, um);
            for (const auto& [secs, value] : n.pitchWheel)
                seq.addControllerEvent (beatsAt (secs), te::MidiControllerEvent::pitchWheelType,
                                        juce::jlimit (0, 16383, value), um);
        }
    }

    broadcastChange();
    return at;
}

te::FolderTrack* AudioEngineManager::insertStemsForClip (te::WaveAudioClip& clip, const juce::StringArray& names,
                                                        const juce::Array<juce::File>& files)
{
    auto* source = clip.getTrack();
    if (edit == nullptr || source == nullptr || names.isEmpty() || names.size() != files.size())
        return nullptr;
    for (auto& f : files)
        if (! f.existsAsFile())
            return nullptr;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Separate Stems");

    auto folder = edit->insertNewFolderTrack (te::TrackInsertPoint (*source, false), nullptr, false);
    if (folder == nullptr)
        return nullptr;
    setFolderSubmix (folder.get(), false);
    folder->setName (clip.getName() + " Stems");

    te::Track* previous = nullptr;
    for (int i = 0; i < names.size(); ++i)
    {
        auto t = edit->insertNewAudioTrack (te::TrackInsertPoint (folder.get(), previous), nullptr);
        auto* at = t.get();
        if (at == nullptr)
            continue;
        if (at->getLevelMeterPlugin() == nullptr)
            at->pluginList.insertPlugin (edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}),
                                         0, nullptr);
        applyDefaultMidiMappings (at);
        at->setName (names[i]);

        // A copy of the clip, so the stem plays the way the clip plays its file.
        auto state = clip.state.createCopy();
        te::EditItemID::remapIDs (state, nullptr, *edit);
        state.setProperty (te::IDs::name, clip.getName() + " " + names[i], nullptr);
        Aerion::AI::ClipPitch::forget (state);   // they are in the stems already
        if (auto* copy = dynamic_cast<te::WaveAudioClip*> (at->insertClipWithState (state)))
        {
            copy->getSourceFileReference().setToDirectFileReference (files[i], false);
            copy->setMuted (false);
            copy->setGroup ({});
        }
        previous = at;
    }

    clip.setMuted (true);
    broadcastChange();
    return folder.get();
}

int AudioEngineManager::writeChordMarkers (te::TimeRange range, const std::vector<ChordMarker>& chords, bool snapToBeats)
{
    if (edit == nullptr || chords.empty())
        return 0;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Detect Chords");
    edit->ensureMarkerTrack();
    auto* mt = edit->getMarkerTrack();
    if (mt == nullptr)
        return 0;

    // Earlier chord markers that start in the range go; the user's own stay.
    const auto existing = mt->getClips();   // a copy: removing changes the track's list
    for (auto* c : existing)
        if (auto* marker = dynamic_cast<te::MarkerClip*> (c))
            if ((bool) marker->state.getProperty (IDs::chordMarker, false)
                && range.containsInclusive (marker->getPosition().getStart()))
                marker->removeFromParent();

    auto& tempo = edit->tempoSequence;
    auto snap = [&] (double secs)
    {
        if (! snapToBeats)
            return secs;
        const auto beats = tempo.toBeats (te::TimePosition::fromSeconds (secs)).inBeats();
        const double nearest = std::round (beats);
        return std::abs (beats - nearest) <= 0.25 ? tempo.toTime (te::BeatPosition::fromBeats (nearest)).inSeconds() : secs;
    };

    int written = 0;
    for (const auto& chord : chords)
    {
        const double a = juce::jmax (range.getStart().inSeconds(), snap (chord.start));
        const double b = juce::jmin (range.getEnd().inSeconds(), snap (chord.end));
        if (b - a < 0.01)
            continue;
        auto clip = mt->insertNewClip (te::TrackItem::Type::marker, chord.name,
                                       { te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) }, nullptr);
        if (clip != nullptr)
        {
            clip->state.setProperty (IDs::chordMarker, true, &um);
            ++written;
        }
    }
    broadcastChange();
    return written;
}

int AudioEngineManager::quantizeMidiClips (const juce::Array<te::Clip*>& clips, double stepBeats, const Aerion::Grid::Feel& feel)
{
    if (edit == nullptr || stepBeats <= 0.0)
        return 0;

    auto& um = edit->getUndoManager();
    int count = 0;
    for (auto* clip : clips)
    {
        auto* midi = dynamic_cast<te::MidiClip*> (clip);
        if (midi == nullptr || midi->getSequence().getNumNotes() == 0)
            continue;
        if (count == 0)
            Aerion::UndoStep::begin (um, "Quantize Notes");

        // Notes are placed from the clip's content start, which need not be on
        // the grid: snap where they play in the song.
        const double origin = midi->getContentStartBeat().inBeats();
        const juce::Array<te::MidiNote*> notes (midi->getSequence().getNotes());   // a copy: moving re-sorts the list
        for (auto* n : notes)
        {
            double start = Aerion::Grid::quantized (origin + n->getStartBeat().inBeats(), stepBeats, feel) - origin;
            while (start < 0.0)
                start += stepBeats;
            n->setStartAndLength (te::BeatPosition::fromBeats (start), n->getLengthBeats(), &um);
            ++count;
        }
    }
    if (count > 0)
        broadcastChange();
    return count;
}

void AudioEngineManager::humanizeNotes (te::MidiClip& clip, const juce::Array<te::MidiNote*>& notes, const Aerion::Grid::Looseness& most, juce::Random& random)
{
    auto& um = edit->getUndoManager();
    auto& ts = edit->tempoSequence;
    const double origin = clip.getContentStartBeat().inBeats();
    for (auto* n : notes)
    {
        const auto inSong = te::BeatPosition::fromBeats (origin + n->getStartBeat().inBeats());
        const double beatsPerSecond = ts.getBeatsPerSecondAt (ts.toTime (inSong));
        const double move = Aerion::Grid::drift (random) * most.milliseconds * 0.001 * beatsPerSecond;
        const int velocity = juce::roundToInt (Aerion::Grid::drift (random) * most.velocity);
        n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, n->getStartBeat().inBeats() + move)), n->getLengthBeats(), &um);
        n->setVelocity (juce::jlimit (1, 127, n->getVelocity() + velocity), &um);
    }
}

int AudioEngineManager::humanizeMidiClips (const juce::Array<te::Clip*>& clips, const Aerion::Grid::Looseness& most)
{
    if (edit == nullptr)
        return 0;

    juce::Random random;
    int count = 0;
    for (auto* clip : clips)
        if (auto* midi = dynamic_cast<te::MidiClip*> (clip); midi != nullptr && midi->getSequence().getNumNotes() > 0)
        {
            if (count == 0)
                Aerion::UndoStep::begin (edit->getUndoManager(), "Humanize Notes");
            const juce::Array<te::MidiNote*> notes (midi->getSequence().getNotes());   // a copy: moving re-sorts the list
            humanizeNotes (*midi, notes, most, random);
            count += notes.size();
        }
    if (count > 0)
        broadcastChange();
    return count;
}

void AudioEngineManager::rippleShift (te::ClipTrack& track, te::TimePosition from, double beats, const juce::Array<te::Clip*>& except)
{
    if (edit == nullptr || std::abs (beats) < 1.0e-6)
        return;

    auto& ts = edit->tempoSequence;
    juce::Array<te::Clip*> later;
    te::TimeRange span;
    for (auto* c : track.getClips())
    {
        const auto pos = c->getPosition();
        if (except.contains (c) || pos.getStart().inSeconds() < from.inSeconds() - 0.001)
            continue;
        span = later.isEmpty() ? pos.time : span.getUnionWith (pos.time);
        later.add (c);
    }
    if (later.isEmpty())
        return;

    auto moved = [&] (te::TimePosition t)
    {
        return ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, ts.toBeats (t).inBeats() + beats)));
    };
    const auto offset = moved (span.getStart()) - span.getStart();

    for (auto* c : later)
        c->setStart (moved (c->getPosition().getStart()), false, true);
    if (isAutomationFollowingClips())
        moveClipAutomation (track, span, track, offset);
}

void AudioEngineManager::rippleDelete (const juce::Array<te::Clip*>& clips)
{
    if (edit == nullptr)
        return;

    std::map<te::ClipTrack*, std::vector<te::TimeRange>> gaps;
    for (auto* c : clips)
        if (auto* track = c->getClipTrack())
            gaps[track].push_back (c->getPosition().time);
    for (auto* c : clips)
        c->removeFromParent();

    for (auto& [track, ranges] : gaps)
    {
        std::sort (ranges.begin(), ranges.end(), [] (auto& a, auto& b) { return a.getStart() < b.getStart(); });
        std::vector<te::TimeRange> merged;
        for (auto& r : ranges)
        {
            if (! merged.empty() && r.getStart() <= merged.back().getEnd())
                merged.back() = merged.back().getUnionWith (r);
            else
                merged.push_back (r);
        }

        // From the last gap to the first, so the earlier ones stay where they are.
        for (auto it = merged.rbegin(); it != merged.rend(); ++it)
        {
            const bool stillPlays = std::any_of (track->getClips().begin(), track->getClips().end(), [&] (auto* c)
            {
                const auto p = c->getPosition();
                return p.getStart().inSeconds() < it->getEnd().inSeconds() - 0.001
                    && p.getEnd().inSeconds() > it->getStart().inSeconds() + 0.001;
            });
            if (! stillPlays)
                rippleShift (*track, it->getEnd(), edit->tempoSequence.toBeats (it->getStart()).inBeats()
                                                     - edit->tempoSequence.toBeats (it->getEnd()).inBeats());
        }
    }
    broadcastChange();
}

std::vector<te::MarkerClip*> AudioEngineManager::getChords() const
{
    std::vector<te::MarkerClip*> chords;
    if (edit != nullptr)
        if (auto* mt = edit->getMarkerTrack())
            for (auto* c : mt->getClips())
                if (auto* marker = dynamic_cast<te::MarkerClip*> (c))
                    if ((bool) marker->state.getProperty (IDs::chordMarker, false))
                        chords.push_back (marker);
    std::sort (chords.begin(), chords.end(), [] (auto* a, auto* b)
               { return a->getPosition().getStart() < b->getPosition().getStart(); });
    return chords;
}

te::MarkerClip* AudioEngineManager::findChord (te::EditItemID id) const
{
    for (auto* chord : getChords())
        if (chord->itemID == id)
            return chord;
    return nullptr;
}

te::MarkerClip* AudioEngineManager::addChord (double start, double end, const juce::String& name)
{
    if (edit == nullptr)
        return nullptr;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Add Chord");
    edit->ensureMarkerTrack();
    auto* mt = edit->getMarkerTrack();
    if (mt == nullptr)
        return nullptr;

    start = juce::jmax (0.0, start);
    for (auto* other : getChords())
    {
        const double a = other->getPosition().getStart().inSeconds(), b = other->getPosition().getEnd().inSeconds();
        if (a > start + 0.001)
            end = juce::jmin (end, a);
        else if (b > start && a < start - 0.001)
            other->setEnd (te::TimePosition::fromSeconds (start), false);
    }
    if (end - start < 0.01)
        return nullptr;

    auto clip = mt->insertNewClip (te::TrackItem::Type::marker, name,
                                   { te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (end) }, nullptr);
    if (clip != nullptr)
        clip->state.setProperty (IDs::chordMarker, true, &um);
    broadcastChange();
    return dynamic_cast<te::MarkerClip*> (clip);
}

void AudioEngineManager::renameChord (te::MarkerClip& chord, const juce::String& name)
{
    if (name.trim().isEmpty() || name.trim() == chord.getName())
        return;
    Aerion::UndoStep::begin (edit->getUndoManager(), "Rename Chord");
    chord.setName (name.trim());
    broadcastChange();
}

void AudioEngineManager::deleteChord (te::MarkerClip& chord)
{
    Aerion::UndoStep::begin (edit->getUndoManager(), "Delete Chord");
    chord.removeFromParent();
    broadcastChange();
}

void AudioEngineManager::clearChords()
{
    const auto chords = getChords();
    if (chords.empty())
        return;
    Aerion::UndoStep::begin (edit->getUndoManager(), "Clear Chords");
    for (auto* chord : chords)
        chord->removeFromParent();
    broadcastChange();
}

void AudioEngineManager::setChordStart (te::MarkerClip& chord, double start)
{
    constexpr double kShortest = 0.05;
    const auto pos = chord.getPosition();
    te::MarkerClip* previous = nullptr;
    for (auto* other : getChords())
        if (other != &chord && other->getPosition().getStart() < pos.getStart())
            previous = other;

    double low = 0.0;
    bool touching = false;
    if (previous != nullptr)
    {
        const double gap = (pos.getStart() - previous->getPosition().getEnd()).inSeconds();
        touching = gap < 0.01;
        low = touching ? previous->getPosition().getStart().inSeconds() + kShortest
                       : previous->getPosition().getEnd().inSeconds();
    }
    const double high = pos.getEnd().inSeconds() - kShortest;
    if (high <= low)
        return;

    const auto t = te::TimePosition::fromSeconds (juce::jlimit (low, high, start));
    if (t == pos.getStart())
        return;
    chord.setStart (t, false, false);
    if (touching)
        previous->setEnd (t, false);
}

void AudioEngineManager::deleteChords (const std::vector<te::EditItemID>& ids)
{
    if (edit == nullptr || ids.empty())
        return;
    Aerion::UndoStep::begin (edit->getUndoManager(), ids.size() == 1 ? "Delete Chord" : "Delete Chords");
    for (auto id : ids)
        if (auto* chord = findChord (id))
            chord->removeFromParent();
    broadcastChange();
}

std::vector<AudioEngineManager::ChordInBeats> AudioEngineManager::getChordsInBeats (const std::vector<te::EditItemID>& ids) const
{
    std::vector<ChordInBeats> out;
    for (auto* chord : getChords())
        if (std::find (ids.begin(), ids.end(), chord->itemID) != ids.end())
        {
            const auto pos = chord->getPosition();
            const double a = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
            out.push_back ({ a, edit->tempoSequence.toBeats (pos.getEnd()).inBeats() - a, chord->getName() });
        }
    return out;
}

std::vector<te::EditItemID> AudioEngineManager::placeChords (const std::vector<ChordInBeats>& chords, const juce::String& undoName,
                                                             const std::vector<te::EditItemID>& replacing)
{
    std::vector<te::EditItemID> placed;
    if (edit == nullptr || chords.empty())
        return placed;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, undoName);
    edit->ensureMarkerTrack();
    auto* mt = edit->getMarkerTrack();
    if (mt == nullptr)
        return placed;
    for (auto id : replacing)
        if (auto* chord = findChord (id))
            chord->removeFromParent();

    auto timeOf = [this] (double beat) { return edit->tempoSequence.toTime (te::BeatPosition::fromBeats (beat)); };
    auto insert = [&] (const juce::String& name, te::TimeRange range)
    {
        auto clip = mt->insertNewClip (te::TrackItem::Type::marker, name, range, nullptr);
        if (clip != nullptr)
            clip->state.setProperty (IDs::chordMarker, true, &um);
        return clip;
    };

    constexpr auto hair = te::TimeDuration::fromSeconds (0.001);
    for (const auto& c : chords)
    {
        const auto start = timeOf (juce::jmax (0.0, c.beat)), end = timeOf (c.beat + c.length);
        if (end - start < hair)
            continue;
        for (auto* other : getChords())
        {
            const auto pos = other->getPosition();
            if (pos.getEnd() <= start + hair || pos.getStart() >= end - hair)
                continue;
            const bool before = pos.getStart() < start - hair, after = pos.getEnd() > end + hair;
            if (before && after)
                insert (other->getName(), { end, pos.getEnd() });
            if (before)      other->setEnd (start, false);
            else if (after)  other->setStart (end, false, false);
            else             other->removeFromParent();
        }
        if (auto clip = insert (c.name, { start, end }))
            placed.push_back (clip->itemID);
    }
    broadcastChange();
    return placed;
}

void AudioEngineManager::transposeChords (const std::vector<te::EditItemID>& ids, int semitones)
{
    namespace A = Aerion::AI::Analysis;
    if (edit == nullptr || ids.empty() || semitones == 0)
        return;
    Aerion::UndoStep::begin (edit->getUndoManager(), "Transpose Chords");
    auto moved = [semitones] (int note) { return ((note + semitones) % 12 + 12) % 12; };
    for (auto id : ids)
        if (auto* marker = findChord (id))
            if (auto chord = A::parseChord (marker->getName()); chord && chord->isChord())
            {
                chord->root = moved (chord->root);
                if (chord->bass >= 0)
                    chord->bass = moved (chord->bass);
                marker->setName (A::chordName (*chord));
            }
    broadcastChange();
}

te::MidiClip* AudioEngineManager::chordsToMidi (const std::vector<te::EditItemID>& ids, te::AudioTrack* track)
{
    namespace A = Aerion::AI::Analysis;
    std::vector<std::pair<ChordInBeats, std::vector<int>>> toWrite;
    for (const auto& c : getChordsInBeats (ids))
        if (const auto chord = A::parseChord (c.name); chord && chord->isChord())
            toWrite.push_back ({ c, A::chordNotes (*chord) });
    if (toWrite.empty())
        return nullptr;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Chords to MIDI");
    if (track == nullptr)
    {
        const Aerion::UndoStep::Hold hold;
        track = addMidiTrack();
        if (track == nullptr)
            return nullptr;
        track->setName ("Chords");
    }
    auto& tempo = edit->tempoSequence;
    const double first = toWrite.front().first.beat, last = toWrite.back().first.beat + toWrite.back().first.length;
    const te::TimeRange range (tempo.toTime (te::BeatPosition::fromBeats (first)), tempo.toTime (te::BeatPosition::fromBeats (last)));
    // An empty clip where the chords go (a new MIDI track has one) would lie hidden under them.
    for (auto* c : juce::Array<te::Clip*> (track->getClips()))
        if (auto* old = dynamic_cast<te::MidiClip*> (c); old != nullptr && range.contains (old->getPosition().time) && old->getSequence().isEmpty())
            old->removeFromParent();
    auto clip = track->insertMIDIClip ("Chords", range, nullptr);
    if (clip == nullptr)
        return nullptr;
    for (const auto& [c, notes] : toWrite)
        for (int note : notes)
            clip->getSequence().addNote (note, te::BeatPosition::fromBeats (c.beat - first), te::BeatDuration::fromBeats (c.length), 90, 0, &um);
    broadcastChange();
    return clip.get();
}

std::vector<int> AudioEngineManager::playChord (const juce::String& name, te::AudioTrack* track)
{
    namespace A = Aerion::AI::Analysis;
    const auto chord = A::parseChord (name);
    if (edit == nullptr || ! chord || ! chord->isChord())
        return {};
    if (track == nullptr)
        for (auto* t : te::getAudioTracks (*edit))
            if ((bool) t->state.getProperty (IDs::isMidiTrack, false))
            {
                track = t;
                break;
            }
    if (track == nullptr)
        return {};

    const auto notes = A::chordNotes (*chord);
    for (int note : notes)
        track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, note, 0.7f), te::MPESourceID());
    juce::Timer::callAfterDelay (900, [target = te::SafeSelectable<te::AudioTrack> (track), notes]
    {
        if (auto* t = target.get())
            for (int note : notes)
                t->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, note), te::MPESourceID());
    });
    return notes;
}

te::FolderTrack* AudioEngineManager::addFolderTrack()
{
    auto f = edit->insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr, false);
    if (f != nullptr)
        // Tracktion may insert Volume/Meter by default, which makes isSubmixFolder() true immediately.
        // Force organisational (VCA-style) folder until the user chooses Convert to Submix.
        setFolderSubmix (f.get(), false);
    assignMissingTrackColours();
    return f.get();
}

te::FolderTrack* AudioEngineManager::groupTracks (const juce::Array<te::Track*>& tracks)
{
    if (tracks.isEmpty())
        return nullptr;

    auto folder = edit->insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr, false);
    if (folder == nullptr)
        return nullptr;

    te::Track* last = nullptr;
    for (auto* t : getMixerTracks())   // in the order they had
        if (tracks.contains (t) && t != folder.get())
        {
            edit->moveTrack (t, te::TrackInsertPoint (folder.get(), last));
            last = t;
        }

    setFolderSubmix (folder.get(), false);
    assignMissingTrackColours();
    return folder.get();
}

void AudioEngineManager::deleteTrack (te::Track* t)
{
    deleteTracks ({ t });
}

void AudioEngineManager::deleteTracks (const juce::Array<te::Track*>& tracks)
{
    if (edit == nullptr)
        return;

    auto isInside = [] (te::Track* t, const juce::Array<te::Track*>& list)
    {
        for (te::Track* p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            if (list.contains (p))
                return true;
        return false;
    };

    // All that goes: the given tracks and everything in their folders. Held, as
    // deleting a folder deletes the tracks in it.
    juce::Array<te::Track::Ptr> roots, doomed;
    juce::Array<te::Track*> staying;
    for (auto* t : te::getAllTracks (*edit))
    {
        const bool given = tracks.contains (t) && t != edit->getMasterTrack();
        const bool inside = isInside (t, tracks);
        if (given && ! inside)  roots.add (t);
        if (given || inside)    doomed.add (t);
        else                    staying.add (t);
    }
    if (roots.isEmpty())
        return;

    Aerion::UndoStep::begin (edit->getUndoManager(), roots.size() > 1 ? "Delete Tracks" : "Delete Track");

    juce::Array<int> deletedBuses;
    for (auto& t : doomed)
        for (auto* p : t->pluginList)
        {
            if (p->windowState != nullptr)
                p->windowState->closeWindowExplicitly();
            if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                deletedBuses.addIfNotAlreadyThere (ret->busNumber.get());
        }

    for (auto& t : roots)
        edit->deleteTrack (t.get());

    // Sends to a bus that is gone would play into nothing, and would feed the
    // next bus that is given the same number.
    for (auto* t : staying)
        for (auto* p : t->pluginList)
            if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                deletedBuses.removeAllInstancesOf (ret->busNumber.get());

    for (auto* t : staying)
        for (auto* p : t->pluginList.getPlugins())
            if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p))
                if (deletedBuses.contains (send->getBusNumber()))
                    send->deleteFromParent();

    for (auto& t : doomed)
    {
        const auto id = t->itemID.toString();
        armedTracks.remove (id);
        inputDeviceMap.remove (id);
        midiInputDeviceMap.remove (id);
        monitorModeMap.remove (id);
        freezingTracks.remove (id);
        trackMeters.erase (t->itemID);
    }
    broadcastChange();
}

void AudioEngineManager::moveTrackAfter (te::Track* t, te::Track* preceding, te::FolderTrack* folder)
{
    moveTracksAfter ({ t }, preceding, folder);
}

void AudioEngineManager::moveTracksAfter (const juce::Array<te::Track*>& tracks, te::Track* preceding, te::FolderTrack* folder)
{
    juce::Array<te::Track*> moving;
    for (auto* t : getMixerTracks())   // top to bottom
    {
        bool inMovedFolder = false;
        for (te::Track* p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            inMovedFolder |= tracks.contains (p);
        if (tracks.contains (t) && ! inMovedFolder)
            moving.add (t);
    }
    for (te::Track* p = folder; p != nullptr; p = p->getParentFolderTrack())
        if (moving.contains (p))
            return;   // a folder does not go into itself

    juce::Array<te::Track*> before;
    if (folder == nullptr) before = getTopLevelTracks();
    else                   for (auto* t : folder->getAllAudioSubTracks (false)) before.add (t);

    // Dropped next to one of themselves: after the nearest track that stays.
    for (int i = before.indexOf (preceding); preceding != nullptr && moving.contains (preceding);)
        preceding = --i >= 0 ? before[i] : nullptr;

    auto after = before;
    after.removeValuesIn (moving);
    for (int i = 0, at = after.indexOf (preceding) + 1; i < moving.size(); ++i)
        after.insert (at + i, moving[i]);
    if (moving.isEmpty() || after == before)
        return;

    Aerion::UndoStep::begin (edit->getUndoManager(), moving.size() == 1 ? "Move Track" : "Move Tracks");
    for (auto* t : moving)
    {
        edit->moveTrack (t, te::TrackInsertPoint (folder, preceding));
        preceding = t;
    }
    broadcastChange();
}

namespace
{
    static te::InputDevice::MonitorMode toTeMonitorMode (AudioEngineManager::MonitorMode m)
    {
        switch (m)
        {
            case AudioEngineManager::MonitorMode::On:  return te::InputDevice::MonitorMode::on;
            case AudioEngineManager::MonitorMode::Off: return te::InputDevice::MonitorMode::off;
            case AudioEngineManager::MonitorMode::Auto:
            default:                                   return te::InputDevice::MonitorMode::automatic;
        }
    }

    static bool isMidiInputType (te::InputDevice::DeviceType type)
    {
        return type == te::InputDevice::physicalMidiDevice
            || type == te::InputDevice::virtualMidiDevice;
    }
}

void AudioEngineManager::setTrackArmed (te::Track* t, bool enabled)
{
    if (t == nullptr) return;
    armedTracks.set (t->itemID.toString(), enabled);

    if (enabled)
    {
        // Check if this is a MIDI-only track
        bool isMidiTrack = (bool) t->state.getProperty(IDs::isMidiTrack, false);

        // For MIDI tracks, enable MIDI input devices but not wave devices
        if (isMidiTrack)
        {
            // Ensure the playback context exists  -  this creates InputDeviceInstances.
            edit->getTransport().ensureContextAllocated();

            const int preferredMidiIdx = getTrackMidiInputDeviceIdx (t);

            int midiIdx = 0;
            for (auto* in : edit->getAllInputDevices())
            {
                const auto devType = in->getInputDevice().getDeviceType();
                if (isMidiInputType (devType))
                {
                    if (preferredMidiIdx < 0 || midiIdx == preferredMidiIdx)
                    {
                        [[maybe_unused]] auto res = in->setTarget (t->itemID, true, &edit->getUndoManager(), 0);
                        in->setRecordingEnabled (t->itemID, true);
                    }
                    ++midiIdx;
                }
            }
        }
        else
        {
            // For audio tracks, enable wave input devices
            // Enable all physical wave inputs so they appear as InputDeviceInstances.
            auto& dm = engine.getDeviceManager();
            for (int i = 0; i < dm.getNumWaveInDevices(); ++i)
                if (auto* wip = dm.getWaveInDevice (i))
                    wip->setEnabled (true);

            // Ensure the playback context exists  -  this creates InputDeviceInstances.
            edit->getTransport().ensureContextAllocated();

            // Target each wave input to this track and enable recording.
            // If the track has a preferred device index, route only that device; otherwise route all.
            const int preferredWaveIdx = getTrackInputDeviceIdx (t);
            const int preferredMidiIdx = getTrackMidiInputDeviceIdx (t);

            int waveIdx = 0, midiIdx = 0;
            for (auto* in : edit->getAllInputDevices())
            {
                const auto devType = in->getInputDevice().getDeviceType();

                if (devType == te::InputDevice::waveDevice)
                {
                    if (preferredWaveIdx < 0 || waveIdx == preferredWaveIdx)
                    {
                        [[maybe_unused]] auto res = in->setTarget (t->itemID, true, &edit->getUndoManager(), 0);
                        in->setRecordingEnabled (t->itemID, true);
                    }
                    ++waveIdx;
                }
                else if (isMidiInputType (devType))
                {
                    // An input has one track. Unless it was chosen here, leave it to an armed MIDI track.
                    bool taken = false;
                    for (auto id : in->getTargets())
                        if (auto* other = te::findTrackForID (*edit, id))
                            taken = taken || (other != t && isTrackArmed (other) && (bool) other->state.getProperty (IDs::isMidiTrack, false));

                    if (preferredMidiIdx < 0 ? ! taken : midiIdx == preferredMidiIdx)
                    {
                        [[maybe_unused]] auto res = in->setTarget (t->itemID, true, &edit->getUndoManager(), 0);
                        in->setRecordingEnabled (t->itemID, true);
                    }
                    ++midiIdx;
                }
            }
        }

        // Apply the per-track monitoring override (default = Auto). Note that
        // monitor mode lives on the InputDevice itself, so a "last-armed-track
        // wins" rule applies when several armed tracks share an input - which
        // matches every other Tracktion-based DAW.
        const auto teMode = toTeMonitorMode (getTrackMonitorMode (t));
        const int preferredMidiIdx2 = getTrackMidiInputDeviceIdx (t);
        const int preferredWaveIdx2 = getTrackInputDeviceIdx (t);
        int waveIdx2 = 0, midiIdx2 = 0;
        for (auto* in : edit->getAllInputDevices())
        {
            const auto devType = in->getInputDevice().getDeviceType();

            if (devType == te::InputDevice::waveDevice)
            {
                if (!isMidiTrack && (preferredWaveIdx2 < 0 || waveIdx2 == preferredWaveIdx2))
                    in->getInputDevice().setMonitorMode (teMode);
                ++waveIdx2;
            }
            else if (isMidiInputType (devType))
            {
                if (preferredMidiIdx2 < 0 || midiIdx2 == preferredMidiIdx2)
                    in->getInputDevice().setMonitorMode (teMode);
                ++midiIdx2;
            }
        }
    }
    else
    {
        for (auto* in : edit->getAllInputDevices())
        {
            in->setRecordingEnabled (t->itemID, false);
            const auto devType = in->getInputDevice().getDeviceType();
            if (devType == te::InputDevice::waveDevice || isMidiInputType (devType))
                in->getInputDevice().setMonitorMode (te::InputDevice::MonitorMode::off);
        }
    }

    broadcastChange();
}

bool AudioEngineManager::isTrackArmed (te::Track* t) const
{
    if (t == nullptr) return false;
    return armedTracks[t->itemID.toString()];
}

float AudioEngineManager::getTrackMaxPeak (te::Track* track)
{
    if (track == nullptr) return -100.0f;
    auto it = trackMeters.find (track->itemID);
    if (it != trackMeters.end())
        return it->second->maxPeakDb;
    return -100.0f;
}

void AudioEngineManager::clearTrackMaxPeak (te::Track* track)
{
    if (track == nullptr) return;
    auto it = trackMeters.find (track->itemID);
    if (it != trackMeters.end())
        it->second->maxPeakDb = -100.0f;
}

te::Plugin* AudioEngineManager::getPluginFor (juce::ValueTree& v)
{
    if (edit)
    {
        for (auto* t : te::getAllTracks (*edit))
        {
            for (auto* p : t->pluginList.getPlugins())
                if (p->state == v)
                    return p;
        }
        // Also check master track plugins.
        if (auto master = edit->getMasterTrack())
        {
            for (auto* p : master->pluginList.getPlugins())
                if (p->state == v)
                    return p;
        }
    }
    return nullptr;
}

void AudioEngineManager::toggleTrackMute (te::Track* t)
{
    if (t == nullptr) return;
    bool newState = ! t->isMuted (false);
    t->setMute (newState);

    if (auto* f = dynamic_cast<te::FolderTrack*> (t))
        for (auto* child : f->getAllAudioSubTracks (true))
            child->setMute (newState);

    broadcastChange();
}

void AudioEngineManager::removePlugin (te::Plugin* plugin)
{
    if (plugin != nullptr)
    {
        if (auto* ownerTrack = plugin->getOwnerTrack())
            if (auto* at = dynamic_cast<te::AudioTrack*> (ownerTrack))
                if (isTrackFrozen (at) || isTrackFreezing (at))
                    return;
    }

    if (plugin != nullptr)
    {
        Aerion::UndoStep::begin (edit->getUndoManager(), "Remove Plugin");
        plugin->deleteFromParent();
        broadcastChange();
    }
}

bool AudioEngineManager::isExternalPluginBypassed (te::Plugin* plugin) const
{
    return plugin != nullptr && ! plugin->isEnabled();
}

juce::Array<te::AudioTrack*> AudioEngineManager::getSidechainSourceCandidates (te::Plugin& plugin)
{
    juce::Array<te::AudioTrack*> out;
    for (auto* at : te::getAudioTracks (plugin.edit))
        if (at != plugin.getOwnerTrack())
            out.add (at);
    return out;
}

void AudioEngineManager::setPluginSidechainSource (te::Plugin& plugin, te::AudioTrack* source)
{
    if (source == nullptr)
    {
        plugin.setSidechainSourceID ({});
        return;
    }

    plugin.setSidechainSourceID (source->itemID);

    // Without wires the plugin gets its default routing and ignores the source:
    // main input to channels 1-2, sidechain to the plugin's extra inputs.
    if (plugin.getNumWires() == 0)
        plugin.guessSidechainRouting();
}

void AudioEngineManager::setPluginBypassed (te::Plugin* plugin, bool bypassed)
{
    if (plugin == nullptr)
        return;

    if (auto* ownerTrack = plugin->getOwnerTrack())
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (ownerTrack))
        {
            if (isTrackFrozen (at) || isTrackFreezing (at))
                return;
        }
    }

    plugin->setEnabled (! bypassed);

    if (! bypassed)
        plugin->setProcessingEnabled (true);

    edit->pluginChanged (*plugin);
    broadcastChange();
}

void AudioEngineManager::moveInsertDevice (te::Track* track, te::Plugin* plugin, int newExternalIndex)
{
    if (track == nullptr || plugin == nullptr)
        return;

    if (auto* at = dynamic_cast<te::AudioTrack*> (track))
    {
        if (isTrackFrozen (at) || isTrackFreezing (at))
            return;
    }

    auto externals = getInsertDevices (track);

    const int currentExternalIndex = externals.indexOf (plugin);
    if (currentExternalIndex < 0)
        return;

    newExternalIndex = juce::jlimit (0, externals.size() - 1, newExternalIndex);
    if (newExternalIndex == currentExternalIndex)
        return;

    externals.remove (currentExternalIndex);
    externals.insert (newExternalIndex, plugin);

    Aerion::UndoStep::begin (edit->getUndoManager(), "Move Plugin");

    // Last in the list still means before the fader.
    const int following = newExternalIndex + 1;
    movePluginBefore (track->pluginList, *plugin, following < externals.size() ? externals[following]
                                                                               : firstFaderPlugin (*track),
                      &edit->getUndoManager());
    fixPluginOrder (track);
    broadcastChange();
}

bool AudioEngineManager::canCopyPluginTo (te::Plugin& plugin, te::Track& track)
{
    if (! isInsertDevice (&plugin))
        return false;
    if (auto* at = dynamic_cast<te::AudioTrack*> (&track))
        return ! isTrackFrozen (at) && ! isTrackFreezing (at);
    return ! plugin.isSynth() && (track.isMasterTrack() || track.isFolderTrack());   // nothing plays an instrument there
}

te::Plugin::Ptr AudioEngineManager::copyPluginTo (te::Plugin& plugin, te::Track& track)
{
    if (edit == nullptr || ! canCopyPluginTo (plugin, track))
        return {};

    edit->flushPluginStateIfNeeded (plugin);
    auto xml = plugin.state.createXml();
    if (xml == nullptr)
        return {};
    te::EditItemID::remapIDs (*xml, *edit);
    auto state = juce::ValueTree::fromXml (*xml);

    // The settings come along; what belongs to the place in the song does not.
    for (int i = state.getNumChildren(); --i >= 0;)
        if (state.getChild (i).hasType (te::IDs::AUTOMATIONCURVE))
            state.removeChild (i, nullptr);
    if (te::EditItemID::fromProperty (state, te::IDs::sidechainSourceID) == track.itemID)
        state.removeProperty (te::IDs::sidechainSourceID, nullptr);

    Aerion::UndoStep::begin (edit->getUndoManager(), "Copy Plugin");
    auto* fader = firstFaderPlugin (track);
    auto copy = track.pluginList.insertPlugin (state, fader != nullptr ? track.pluginList.indexOf (fader) : track.pluginList.size());
    if (copy != nullptr)
        fixPluginOrder (&track);
    broadcastChange();
    return copy;
}

// A parameter with an automation curve follows that curve on every audio block,
// stopped or playing, so a fader or pan move would snap straight back. The move
// overrides the curve instead (it is bypassed, and stays in the project) until
// the user re-enables automation. With a single point Tracktion moves that point.
// While playing in Touch, Latch or Write, the move is recorded into the curve
// instead, which must then be on.
static bool isWritingAutomationFor (te::AutomatableParameter& p)
{
    auto& edit = p.getEdit();
    return edit.getTransport().isPlaying()
        && edit.getAutomationRecordManager().isWritingAutomation()
        && te::getAutomationMode (p) != te::AutomationMode::read;
}

static void overrideAutomationForManualMove (te::AutomatableParameter& p)
{
    auto& curve = p.getCurve();

    if (isWritingAutomationFor (p))
    {
        if (curve.bypass.get())
            curve.bypass = false;
        return;
    }

    if (curve.getNumPoints() > 1 && ! curve.bypass.get())
        curve.bypass = true;
}

static bool isAutomationOverridden (te::AutomatableParameter* p)
{
    return p != nullptr && p->getCurve().getNumPoints() > 1 && p->getCurve().bypass.get();
}

void AudioEngineManager::setTrackPan (te::Track* track, float pan)
{
    if (auto* p = getAutomationParam (track, AutomationParamKind::Pan))
    {
        overrideAutomationForManualMove (*p);
        p->setParameter (juce::jlimit (-1.0f, 1.0f, pan), juce::sendNotification);
    }
}

bool AudioEngineManager::isTrackAutomationOverridden (te::Track* track)
{
    return isAutomationOverridden (getAutomationParam (track, AutomationParamKind::Volume))
        || isAutomationOverridden (getAutomationParam (track, AutomationParamKind::Pan));
}

void AudioEngineManager::reenableTrackAutomation (te::Track* track)
{
    if (edit == nullptr)
        return;

    const auto position = edit->getTransport().getPosition();

    for (auto kind : { AutomationParamKind::Volume, AutomationParamKind::Pan })
    {
        if (auto* p = getAutomationParam (track, kind); isAutomationOverridden (p))
        {
            p->getCurve().bypass = false;
            p->updateToFollowCurve (position);
        }
    }

    broadcastChange();
}

float AudioEngineManager::getTrackPan (te::Track* track)
{
    if (auto* p = getAutomationParam (track, AutomationParamKind::Pan))
        return p->getCurrentValue();
    return 0.0f;
}

te::AutomatableParameter* AudioEngineManager::getAutomationParam (te::Track* track, AutomationParamKind kind)
{
    if (track == nullptr) return nullptr;

    te::VolumeAndPanPlugin::Ptr vp;
    if (auto* a = dynamic_cast<te::AudioTrack*> (track))
        vp = a->getVolumePlugin();
    else if (auto* f = dynamic_cast<te::FolderTrack*> (track))
        vp = f->getVolumePlugin();
    else if (track->isMasterTrack())
        vp = edit->getMasterVolumePlugin();

    if (vp != nullptr)
        return (kind == AutomationParamKind::Volume) ? vp->volParam.get() : vp->panParam.get();

    return nullptr;
}

juce::String AudioEngineManager::getAutomationParamKey (te::Track* track, te::AutomatableParameter* param)
{
    if (track == nullptr || param == nullptr)
        return {};

    if (param == getAutomationParam (track, AutomationParamKind::Volume)) return kVolumeParamKey;
    if (param == getAutomationParam (track, AutomationParamKind::Pan))    return kPanParamKey;

    if (auto* plugin = param->getPlugin())
        return plugin->itemID.toString() + "/" + param->paramID;

    return {};
}

te::AutomatableParameter* AudioEngineManager::findAutomationParam (te::Track* track, const juce::String& key)
{
    if (track == nullptr || key.isEmpty())
        return nullptr;

    if (key == kVolumeParamKey) return getAutomationParam (track, AutomationParamKind::Volume);
    if (key == kPanParamKey)    return getAutomationParam (track, AutomationParamKind::Pan);

    const auto pluginID = te::EditItemID::fromString (key.upToFirstOccurrenceOf ("/", false, false));
    const auto paramID  = key.fromFirstOccurrenceOf ("/", false, false);

    for (auto* plugin : track->pluginList)
        if (plugin->itemID == pluginID)
            return plugin->getAutomatableParameterByID (paramID).get();

    return nullptr;
}

juce::String AudioEngineManager::getAutomationParamName (te::Track* track, const juce::String& key)
{
    if (key == kVolumeParamKey) return "Volume";
    if (key == kPanParamKey)    return "Pan";

    if (auto* p = findAutomationParam (track, key))
    {
        if (auto* plugin = p->getPlugin())
            return plugin->getName() + ": " + p->getParameterName();
        return p->getParameterName();
    }

    return {};
}

juce::Array<AudioEngineManager::AutomationParamGroup> AudioEngineManager::getAutomationParamGroups (te::Track* track)
{
    juce::Array<AutomationParamGroup> groups;
    if (track == nullptr)
        return groups;

    auto* volume = getAutomationParam (track, AutomationParamKind::Volume);
    auto* pan    = getAutomationParam (track, AutomationParamKind::Pan);

    AutomationParamGroup mixer;
    if (volume != nullptr) mixer.params.add (volume);
    if (pan != nullptr)    mixer.params.add (pan);
    if (! mixer.params.isEmpty())
        groups.add (mixer);

    for (auto* plugin : track->pluginList)
    {
        if (dynamic_cast<te::LevelMeterPlugin*> (plugin) != nullptr)
            continue;
        if (volume != nullptr && plugin == volume->getPlugin())
            continue;

        AutomationParamGroup g;
        g.name = plugin->getName();
        g.params = plugin->getAutomatableParameters();
        if (! g.params.isEmpty())
            groups.add (g);
    }

    return groups;
}

//==============================================================================
// Insert rack knobs. The chosen parameter IDs live on the plugin's own state,
// one per knob ("" = default fill), so they are saved and copied with it.
namespace
{
    const juce::Identifier kRackParamsId ("aerionRackParams");

    juce::StringArray rackSlotIds (const te::Plugin& plugin)
    {
        juce::StringArray ids;
        ids.addTokens (plugin.state[kRackParamsId].toString(), "\n", {});
        ids.removeRange (AudioEngineManager::kRackKnobCount, ids.size());
        while (ids.size() < AudioEngineManager::kRackKnobCount)
            ids.add ({});
        return ids;
    }
}

juce::Array<te::AutomatableParameter*> AudioEngineManager::getRackCandidateParameters (te::Plugin& plugin)
{
    juce::Array<te::AutomatableParameter*> params;
    for (auto* p : plugin.getAutomatableParameters())
        if (p != nullptr && ! p->getParameterName().startsWithIgnoreCase ("MIDI CC"))
            params.add (p);
    return params;
}

juce::Array<te::AutomatableParameter*> AudioEngineManager::getRackParameters (te::Plugin& plugin)
{
    const auto candidates = getRackCandidateParameters (plugin);
    const auto ids = rackSlotIds (plugin);

    auto findById = [&candidates] (const juce::String& id) -> te::AutomatableParameter*
    {
        for (auto* p : candidates)
            if (p->paramID == id)
                return p;
        return nullptr;
    };

    std::array<te::AutomatableParameter*, kRackKnobCount> slots {};
    for (int i = 0; i < kRackKnobCount; ++i)
        if (ids[i].isNotEmpty())
            slots[(size_t) i] = findById (ids[i]);

    // Knobs with no choice (or whose parameter is gone) take the plugin's
    // first parameters not already shown, in order.
    int next = 0;
    for (auto& slot : slots)
    {
        if (slot != nullptr)
            continue;

        while (next < candidates.size() && std::find (slots.begin(), slots.end(), candidates[next]) != slots.end())
            ++next;

        if (next < candidates.size())
            slot = candidates[next++];
    }

    juce::Array<te::AutomatableParameter*> result;
    for (auto* p : slots)
        if (p != nullptr)
            result.add (p);
    return result;
}

void AudioEngineManager::setRackParameter (te::Plugin& plugin, int slot, te::AutomatableParameter* param)
{
    if (! juce::isPositiveAndBelow (slot, kRackKnobCount))
        return;

    auto ids = rackSlotIds (plugin);

    // A parameter shows on one knob only: picking it here clears it elsewhere.
    if (param != nullptr)
        for (auto& id : ids)
            if (id == param->paramID)
                id = {};

    // Pin the other knobs to what they show now, so the default fill does not
    // shift them around when this knob changes.
    const auto shown = getRackParameters (plugin);
    for (int i = 0; i < shown.size(); ++i)
        if (ids[i].isEmpty() && (param == nullptr || shown[i] != param))
            ids.set (i, shown[i]->paramID);

    ids.set (slot, param != nullptr ? param->paramID : juce::String());

    bool any = false;
    for (auto& id : ids)
        any = any || id.isNotEmpty();

    if (any)
        plugin.state.setProperty (kRackParamsId, ids.joinIntoString ("\n"), nullptr);
    else
        plugin.state.removeProperty (kRackParamsId, nullptr);
}

void AudioEngineManager::resetRackParameters (te::Plugin& plugin)
{
    plugin.state.removeProperty (kRackParamsId, nullptr);
}

void AudioEngineManager::setTrackAutomationMode (te::Track* track, te::AutomationMode mode)
{
    if (track == nullptr || track->automationMode.get() == mode)
        return;

    // Read during playback stops writing at once, on this track only. Other
    // modes take effect from the next pass.
    if (mode == te::AutomationMode::read && isPlaying())
        for (auto* p : edit->getAllAutomatableParams (true))
            if (p->getTrack() == track || (p->getTrack() == nullptr && track == edit->getMasterTrack()))
                edit->getAutomationRecordManager().punchOut (*p, false);

    track->automationMode = mode;
    broadcastChange();

    if (mode == te::AutomationMode::write && isPlaying())
        startWriteModePasses();
}

te::AutomationMode AudioEngineManager::getTrackAutomationMode (te::Track* track) const
{
    return track != nullptr ? track->automationMode.get() : te::AutomationMode::read;
}

juce::String AudioEngineManager::automationModeName (te::AutomationMode mode)
{
    switch (mode)
    {
        case te::AutomationMode::read:  return "Read";
        case te::AutomationMode::touch: return "Touch";
        case te::AutomationMode::latch: return "Latch";
        case te::AutomationMode::write: return "Write";
    }
    return {};
}

void AudioEngineManager::beginTrackParamGesture (te::Track* track, AutomationParamKind kind)
{
    if (auto* p = getAutomationParam (track, kind); p != nullptr && ! paramsInGesture.contains (p))
    {
        paramsInGesture.add (p);
        p->parameterChangeGestureBegin();
    }
}

void AudioEngineManager::endTrackParamGesture (te::Track* track, AutomationParamKind kind)
{
    if (auto* p = getAutomationParam (track, kind); p != nullptr && paramsInGesture.contains (p))
    {
        paramsInGesture.removeObject (p);
        p->parameterChangeGestureEnd();
    }
}

void AudioEngineManager::startWriteModePasses()
{
    if (edit == nullptr)
        return;

    for (auto* t : te::getAllTracks (*edit))
    {
        if (t->automationMode.get() != te::AutomationMode::write)
            continue;

        for (auto& lane : AutomationLanes::get (*t))
            if (auto* p = findAutomationParam (t, lane.param))
            {
                if (p->getCurve().bypass.get())
                    p->getCurve().bypass = false;
                p->startWritingAutomation();
            }
    }
}

float AudioEngineManager::automationLanePosition (te::AutomatableParameter& param, float value)
{
    if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (param.getPlugin()))
    {
        if (&param == vp->volParam.get())
        {
            // Tracktion's slider-position formula (natural log), as the lane draws it.
            const float db = value > 0.0f ? 20.0f * std::log (value) + 6.0f : -100.0f;
            return getFaderPosFromDb (db);
        }
        if (&param == vp->panParam.get())
            return (juce::jlimit (-1.0f, 1.0f, value) + 1.0f) * 0.5f;
    }

    const auto& range = param.valueRange;
    return range.convertTo0to1 (juce::jlimit (range.start, range.end, value));
}

int AudioEngineManager::thinAutomation (te::AutomatableParameter& param, float tolerance)
{
    auto& curve = param.getCurve();
    const int n = curve.getNumPoints();
    if (n < 3)
        return 0;

    // Step changes of a discrete parameter must stay exact.
    if (param.isDiscrete())
        tolerance = 1.0e-6f;

    std::vector<double> times ((size_t) n);
    std::vector<float>  pos ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        times[(size_t) i] = curve.getPointTime (i).inSeconds();
        pos[(size_t) i]   = automationLanePosition (param, curve.getPointValue (i));
    }

    // Ramer-Douglas-Peucker on the lane's scale: keep the point farthest
    // (vertically) from the line between two kept points while that is more
    // than the tolerance.
    std::vector<bool> keep ((size_t) n, false);
    keep.front() = keep.back() = true;
    std::vector<std::pair<int, int>> spans { { 0, n - 1 } };

    while (! spans.empty())
    {
        const auto [a, b] = spans.back();
        spans.pop_back();

        float farthest = 0.0f;
        int index = -1;

        for (int k = a + 1; k < b; ++k)
        {
            const double ta = times[(size_t) a], tb = times[(size_t) b];
            const float  va = pos[(size_t) a],   vb = pos[(size_t) b], vk = pos[(size_t) k];
            float d;

            if (tb - ta < 1.0e-9)   // a step: points between its two values add nothing
                d = (vk - va) * (vk - vb) <= 0.0f ? 0.0f : juce::jmin (std::abs (vk - va), std::abs (vk - vb));
            else
                d = std::abs (va + (float) ((times[(size_t) k] - ta) / (tb - ta)) * (vb - va) - vk);

            if (d > farthest)
            {
                farthest = d;
                index = k;
            }
        }

        if (index >= 0 && farthest > tolerance)
        {
            keep[(size_t) index] = true;
            spans.push_back ({ a, index });
            spans.push_back ({ index, b });
        }
    }

    Aerion::UndoStep::begin (edit->getUndoManager(), "Thin Automation");
    int removed = 0;
    for (int i = n - 2; i >= 1; --i)
        if (! keep[(size_t) i])
        {
            curve.removePoint (i);
            ++removed;
        }

    if (removed > 0)
        broadcastChange();
    return removed;
}

void AudioEngineManager::clearAutomation (te::AutomatableParameter& param)
{
    if (param.getCurve().getNumPoints() == 0)
        return;

    Aerion::UndoStep::begin (edit->getUndoManager(), "Clear Automation");
    param.getCurve().clear();
    param.getCurve().bypass = false;
    broadcastChange();
}

bool AudioEngineManager::isAutomationFollowingClips()
{
    return appProperties.getUserSettings()->getBoolValue (kAutomationFollowsClipsKey, true);
}

void AudioEngineManager::setAutomationFollowsClips (bool shouldFollow)
{
    appProperties.getUserSettings()->setValue (kAutomationFollowsClipsKey, shouldFollow);
    appProperties.getUserSettings()->saveIfNeeded();
}

void AudioEngineManager::moveClipAutomation (te::Track& from, te::TimeRange range,
                                             te::Track& to, te::TimeDuration offset)
{
    if (offset == te::TimeDuration() && &from == &to)
        return;

    te::TrackAutomationSection section;
    section.position = range;
    section.src = &from;
    section.dst = &to;
    te::moveAutomation ({ section }, offset, false);
}

juce::StringArray AudioEngineManager::getAutomatedParamKeys (te::Track* track)
{
    juce::StringArray keys;
    for (auto& g : getAutomationParamGroups (track))
        for (auto* p : g.params)
            if (p->getCurve().getNumPoints() > 0)
                keys.add (getAutomationParamKey (track, p));
    return keys;
}

void AudioEngineManager::setTrackVolumeDb (te::Track* track, float db)
{
    if (track == nullptr) return;
    db = juce::jlimit (kMinVolumeDb, kMaxVolumeDb, db);

    if (auto* vp = getAutomationParam (track, AutomationParamKind::Volume))
    {
        ensureVolumeRange (track);
        overrideAutomationForManualMove (*vp);
        // Tracktion's native fader-position formula: pos = exp((dB - 6) / 20)
        float nativeVal = std::exp ((db - 6.0f) / 20.0f);
        vp->setParameter (nativeVal, juce::sendNotification);
    }
}

float AudioEngineManager::getTrackVolumeDb (te::Track* track)
{
    if (track == nullptr) return 0.0f;

    if (auto* vp = getAutomationParam (track, AutomationParamKind::Volume))
    {
        // Tracktion's native inverse: dB = 20 * ln(pos) + 6
        float nativeVal = vp->getCurrentValue();
        return (nativeVal > 0.0f) ? (20.0f * std::log (nativeVal)) + 6.0f : -100.0f;
    }

    return 0.0f;
}

//==============================================================================
AudioEngineManager::MidiLearnWatcher::MidiLearnWatcher (AudioEngineManager& m)
    : te::MidiLearnState::Listener (m.engine.getMidiLearnState()), owner (m)
{
}

void AudioEngineManager::MidiLearnWatcher::midiLearnStatusChanged (bool)
{
    if (owner.onMidiLearnChanged)
        owner.onMidiLearnChanged();
}

void AudioEngineManager::MidiLearnWatcher::midiLearnAssignmentChanged (te::MidiLearnState::ChangeType type)
{
    // One controller per learn: stop once it is mapped. Deferred, because this
    // runs inside the mapping code's own notification.
    owner.storeMidiMappings();

    if (type == te::MidiLearnState::added)
        juce::MessageManager::callAsync ([safe = juce::WeakReference<AudioEngineManager> (&owner)]
        {
            if (safe != nullptr)
                safe->setMidiLearnActive (false);
        });

    owner.broadcastChange();
    if (owner.onMidiLearnChanged)
        owner.onMidiLearnChanged();
}

void AudioEngineManager::setMidiLearnActive (bool shouldBeActive)
{
    if (! shouldBeActive && edit != nullptr)
        edit->getParameterChangeHandler().getPendingParam (true);

    engine.getMidiLearnState().setActive (shouldBeActive);
}

bool AudioEngineManager::isMidiLearnActive()
{
    return engine.getMidiLearnState().isActive();
}

void AudioEngineManager::learnParameter (te::AutomatableParameter& param)
{
    setMidiLearnActive (true);
    // Marks the parameter as the one waiting for a controller, as a touch would.
    param.getEdit().getParameterChangeHandler().parameterChanged (param, false);
}

juce::String AudioEngineManager::getMidiMappingText (te::AutomatableParameter* param)
{
    int channel = -1, controllerID = -1;
    if (param == nullptr || edit == nullptr
         || ! edit->getParameterControlMappings().getParameterMapping (*param, channel, controllerID))
        return {};

    return midiControllerText (controllerID, channel);
}

void AudioEngineManager::storeMidiMappings()
{
    // The mappings object keeps its own list; the Edit (and so the saved
    // project) only has them once written back. Done on each change rather
    // than on save, because writing them changes the Edit.
    if (edit != nullptr)
        edit->getParameterControlMappings().saveToEdit();
}

juce::Array<AudioEngineManager::MidiMappingRow> AudioEngineManager::getMidiMappings()
{
    juce::Array<MidiMappingRow> rows;
    if (edit == nullptr)
        return rows;

    auto& mappings = edit->getParameterControlMappings();
    for (int i = 0; i < mappings.getNumControllerIDs(); ++i)
    {
        const auto m = mappings.getMappingForRow (i);
        rows.add ({ midiControllerText (m.controllerID, m.channelID),
                    m.parameter != nullptr ? m.parameter->getFullName() : juce::String ("(no parameter)") });
    }
    return rows;
}

void AudioEngineManager::removeMidiMapping (int row)
{
    if (edit == nullptr || ! juce::isPositiveAndBelow (row, edit->getParameterControlMappings().getNumControllerIDs()))
        return;

    edit->getParameterControlMappings().removeMapping (row);
    storeMidiMappings();
    broadcastChange();
    if (onMidiLearnChanged)
        onMidiLearnChanged();
}

juce::String AudioEngineManager::defaultMappingTargetFor (te::AutomatableParameter* param)
{
    using Kind = AutomationParamKind;
    if (param == nullptr || edit == nullptr)
        return {};

    if (auto* master = getMasterTrack())
    {
        if (param == getAutomationParam (master, Kind::Volume)) return "master:volume";
        if (param == getAutomationParam (master, Kind::Pan))    return "master:pan";
    }

    auto tracks = te::getAudioTracks (*edit);
    for (int i = 0; i < tracks.size(); ++i)
    {
        if (param == getAutomationParam (tracks[i], Kind::Volume)) return "track:" + juce::String (i + 1) + ":volume";
        if (param == getAutomationParam (tracks[i], Kind::Pan))    return "track:" + juce::String (i + 1) + ":pan";
    }

    return {};
}

te::AutomatableParameter* AudioEngineManager::parameterForDefaultTarget (const juce::String& target)
{
    using Kind = AutomationParamKind;
    if (edit == nullptr)
        return nullptr;

    const auto parts = juce::StringArray::fromTokens (target, ":", "");
    const auto kind = parts[parts.size() - 1] == "pan" ? Kind::Pan : Kind::Volume;

    if (parts.size() == 2 && parts[0] == "master")
        return getAutomationParam (getMasterTrack(), kind);

    if (parts.size() == 3 && parts[0] == "track")
    {
        auto tracks = te::getAudioTracks (*edit);
        const int index = parts[1].getIntValue() - 1;
        if (juce::isPositiveAndBelow (index, tracks.size()))
            return getAutomationParam (tracks[index], kind);
    }

    return nullptr;
}

AudioEngineManager::DefaultMappingResult AudioEngineManager::saveMidiMappingsAsDefault()
{
    DefaultMappingResult result;
    if (edit == nullptr)
        return result;

    juce::XmlElement defaults ("MidiDefaults");
    auto& mappings = edit->getParameterControlMappings();

    for (int i = 0; i < mappings.getNumControllerIDs(); ++i)
    {
        const auto m = mappings.getMappingForRow (i);
        const auto target = defaultMappingTargetFor (m.parameter);

        if (target.isEmpty() || m.controllerID <= 0)
        {
            ++result.skipped;
            continue;
        }

        auto* e = defaults.createNewChildElement ("MAP");
        e->setAttribute ("controller", m.controllerID);
        e->setAttribute ("channel", m.channelID);
        e->setAttribute ("target", target);
        ++result.saved;
    }

    if (auto* s = getUserSettings())
    {
        s->setValue (kDefaultMidiMappingsKey, &defaults);
        s->saveIfNeeded();
    }

    return result;
}

void AudioEngineManager::clearDefaultMidiMappings()
{
    if (auto* s = getUserSettings())
    {
        s->removeValue (kDefaultMidiMappingsKey);
        s->saveIfNeeded();
    }
}

int AudioEngineManager::getNumDefaultMidiMappings()
{
    if (auto* s = getUserSettings())
        if (auto xml = s->getXmlValue (kDefaultMidiMappingsKey))
            return xml->getNumChildElements();

    return 0;
}

void AudioEngineManager::applyDefaultMidiMappings (te::Track* track)
{
    auto* s = getUserSettings();
    if (edit == nullptr || s == nullptr)
        return;

    auto defaults = s->getXmlValue (kDefaultMidiMappingsKey);
    if (defaults == nullptr || defaults->getNumChildElements() == 0)
        return;

    // Which targets belong to this track: "master:" or "track:<n>:".
    juce::String prefix = "master:";
    if (track != nullptr && ! track->isMasterTrack())
    {
        const int index = te::getAudioTracks (*edit).indexOf (dynamic_cast<te::AudioTrack*> (track));
        if (index < 0)
            return;
        prefix = "track:" + juce::String (index + 1) + ":";
    }

    // Mappings are added through the Edit's state, the form Tracktion loads
    // them from; write back the current ones first so none are lost.
    auto& mappings = edit->getParameterControlMappings();
    mappings.saveToEdit();
    auto state = edit->state.getOrCreateChildWithName (te::IDs::CONTROLLERMAPPINGS, nullptr);
    bool added = false;

    for (auto* e : defaults->getChildIterator())
    {
        const auto target = e->getStringAttribute ("target");
        if (! target.startsWith (prefix))
            continue;

        auto* param = parameterForDefaultTarget (target);
        const int controller = e->getIntAttribute ("controller");
        const int channel    = e->getIntAttribute ("channel");
        if (param == nullptr || controller <= 0 || mappings.isParameterMapped (*param))
            continue;

        bool controllerInUse = false;
        for (const auto& map : state)
            controllerInUse = controllerInUse || ((int) map[te::IDs::id] == controller && (int) map[te::IDs::channel] == channel);
        if (controllerInUse)
            continue;

        state.appendChild (te::createValueTree (te::IDs::MAP,
                                                te::IDs::id, controller,
                                                te::IDs::channel, channel,
                                                te::IDs::param, param->getFullName(),
                                                te::IDs::pluginID, param->getOwnerID().toString()), nullptr);
        added = true;
    }

    if (added)
    {
        mappings.loadFromEdit();
        if (onMidiLearnChanged)
            onMidiLearnChanged();
    }
}

juce::String AudioEngineManager::midiControllerText (int controllerID, int channel)
{
    // Tracktion's controller IDs: 0x10000 + CC number, 0x20000 NRPN, 0x30000 RPN, 0x40000 pressure.
    juce::String what;
    if (controllerID >= 0x40000)      what = "Pressure";
    else if (controllerID >= 0x30000) what = "RPN " + juce::String (controllerID & 0x7fff);
    else if (controllerID >= 0x20000) what = "NRPN " + juce::String (controllerID & 0x7fff);
    else if (controllerID >= 0x10000) what = "CC " + juce::String (controllerID & 0x7f);
    else                              return {};

    return what + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 Ch ")) + juce::String (channel);
}

void AudioEngineManager::clearMidiMapping (te::AutomatableParameter* param)
{
    if (param == nullptr || edit == nullptr)
        return;

    if (edit->getParameterControlMappings().removeParameterMapping (*param))
    {
        storeMidiMappings();
        broadcastChange();
        if (onMidiLearnChanged)
            onMidiLearnChanged();
    }
}

void AudioEngineManager::ensureVolumeRange (te::Track* track)
{
    if (track == nullptr) return;

    if (auto* vp = getAutomationParam (track, AutomationParamKind::Volume))
        extendVolumeRange (*vp);
}

void AudioEngineManager::extendVolumeRange (te::AutomatableParameter& volume)
{
    // Tracktion defaults to 0..1 (= 0..+6 dB). Extend upper bound to kMaxVolumeDb.
    const float nativeMax = std::exp ((kMaxVolumeDb - 6.0f) / 20.0f);
    if (volume.valueRange.end < nativeMax)
    {
        const float currentVal = volume.getCurrentValue();
        const_cast<juce::NormalisableRange<float>&> (volume.valueRange).end = nativeMax;
        volume.setParameter (currentVal, juce::sendNotification);
    }
}

std::unique_ptr<te::Edit> AudioEngineManager::loadEdit (te::Engine& engine, const juce::ValueTree& state, te::Edit::EditRole role)
{
    // Tracktion makes each fader with its own range and cuts the saved level to
    // it, in the state as well: levels above +6 dB are noted first.
    std::map<juce::String, float> loud;
    float loudMaster = 0.0f;
    std::function<void (const juce::ValueTree&)> note = [&] (const juce::ValueTree& v)
    {
        if (v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == te::VolumeAndPanPlugin::xmlTypeName && (float) v[te::IDs::volume] > 1.0f)
        {
            if (v.getParent().hasType (te::IDs::MASTERVOLUME))
                loudMaster = v[te::IDs::volume];
            else
                loud[v[te::IDs::id].toString()] = v[te::IDs::volume];
        }
        for (const auto& child : v)
            note (child);
    };
    note (state);

    auto e = te::loadEditFromState (engine, state, role);
    if (e == nullptr)
        return e;

    auto restore = [] (te::VolumeAndPanPlugin& fader, float level)
    {
        extendVolumeRange (*fader.volParam);
        if (level > 1.0f)
            fader.volParam->setParameter (level, juce::sendNotification);
    };
    for (auto* track : te::getAllTracks (*e))
        for (auto* fader : track->pluginList.getPluginsOfType<te::VolumeAndPanPlugin>())
        {
            const auto level = loud.find (fader->itemID.toString());
            restore (*fader, level != loud.end() ? level->second : 0.0f);
        }
    if (auto master = e->getMasterVolumePlugin())
        restore (*master, loudMaster);
    return e;
}

bool AudioEngineManager::isTrackSwitchOn (TrackSwitch s, te::Track& t) const
{
    return s == TrackSwitch::mute ? t.isMuted (false) : s == TrackSwitch::solo ? t.isSolo (false) : isTrackArmed (&t);
}

void AudioEngineManager::toggleTracks (TrackSwitch s, te::Track* first, const juce::Array<te::Track*>& tracks)
{
    if (first == nullptr) return;
    const bool on = ! isTrackSwitchOn (s, *first);

    auto all = tracks;
    all.removeFirstMatchingValue (first);
    all.insert (0, first);
    for (auto* t : all)
    {
        // Read again each time: a folder takes the tracks in it along.
        if (t == nullptr || isTrackSwitchOn (s, *t) == on)
            continue;
        if (s == TrackSwitch::mute)       toggleTrackMute (t);
        else if (s == TrackSwitch::solo)  toggleTrackSolo (t);
        else if (t == first || dynamic_cast<te::AudioTrack*> (t) != nullptr)   // folders have nothing to record
            setTrackArmed (t, on);
    }
}

void AudioEngineManager::toggleTrackSolo (te::Track* t)
{
    if (t == nullptr) return;
    bool newState = ! t->isSolo (false);
    t->setSolo (newState);

    if (auto* f = dynamic_cast<te::FolderTrack*> (t))
        for (auto* child : f->getAllAudioSubTracks (true))
            child->setSolo (newState);

    broadcastChange();
}

bool AudioEngineManager::isLiveTrack (const te::Track* track) const
{
    if (edit == nullptr || track == nullptr)
        return false;
    if (track == edit->getMasterTrack())
        return true;
    for (auto* t : te::getAllTracks (*edit))
        if (t == track)
            return true;
    return false;
}

double AudioEngineManager::getTempoAtPosition (double seconds)
{
    if (edit == nullptr) return 120.0;
    return edit->tempoSequence.getBpmAt (te::TimePosition::fromSeconds (seconds));
}

juce::String AudioEngineManager::getTimeSigAtPosition (double seconds)
{
    if (edit == nullptr) return "4/4";
    auto& ts = edit->tempoSequence.getTimeSigAt (te::TimePosition::fromSeconds (seconds));
    return juce::String::formatted ("%d/%d", (int) ts.numerator, (int) ts.denominator);
}

/** Two places in the song closer than this are the same one. */
static constexpr double kSameBeat = 1.0e-4;

bool AudioEngineManager::isAnyTrackSoloed() const
{
    if (edit != nullptr)
        for (auto* t : te::getAllTracks (*edit))
            if (t->isSolo (false)) return true;
    return false;
}

bool AudioEngineManager::isAnyTrackMuted() const
{
    if (edit != nullptr)
        for (auto* t : te::getAllTracks (*edit))
            if (t->isMuted (false)) return true;
    return false;
}

void AudioEngineManager::clearAllSolos()
{
    if (edit == nullptr) return;
    for (auto* t : te::getAllTracks (*edit))
        if (t->isSolo (false)) t->setSolo (false);
    broadcastChange();
}

void AudioEngineManager::clearAllMutes()
{
    if (edit == nullptr) return;
    for (auto* t : te::getAllTracks (*edit))
        if (t->isMuted (false)) t->setMute (false);
    broadcastChange();
}

double AudioEngineManager::findMarker (double from, bool forwards) const
{
    double found = -1.0;
    if (edit != nullptr)
        if (auto* mt = edit->getMarkerTrack())
            for (auto* c : mt->getClips())
                if (dynamic_cast<te::MarkerClip*> (c) != nullptr && ! (bool) c->state.getProperty (IDs::chordMarker, false))
                {
                    const double at = c->getPosition().getStart().inSeconds();
                    if (forwards ? at > from + 0.001 && (found < 0.0 || at < found)
                                 : at < from - 0.001 && at > found)
                        found = at;
                }
    return found;
}

double AudioEngineManager::tapTempo (double ms)
{
    const double bpm = tapper.tap (ms);
    if (bpm > 0.0 && edit != nullptr)
    {
        if (tapper.count() == TapTempo::kNeeded)   // the taps after it refine the same step
            Aerion::UndoStep::begin (edit->getUndoManager(), "Tap Tempo");
        setTempo (bpm);
    }
    return bpm;
}

void AudioEngineManager::setTempo (double bpm)
{
    if (edit == nullptr) return;
    auto& ts = edit->tempoSequence;
    ts.getTempoAt (te::TimePosition()).setBpm (bpm);
    broadcastChange();
}

void AudioEngineManager::applyDetectedTempo (double bpm)
{
    if (edit == nullptr || bpm <= 0.0)
        return;
    Aerion::UndoStep::begin (edit->getUndoManager(), "Set Tempo from Clip");
    setTempo (juce::jlimit (20.0, 999.0, bpm));
}

void AudioEngineManager::setTimeSig (int numerator, int denominator)
{
    if (edit == nullptr) return;
    auto& ts = edit->tempoSequence;
    ts.getTimeSigAt (te::TimePosition()).setStringTimeSig (juce::String::formatted ("%d/%d",
                                                                                    juce::jlimit (1, 32, numerator),
                                                                                    juce::jlimit (1, 32, denominator)));
    broadcastChange();
}

int AudioEngineManager::getNumTimeSigs() const
{
    return edit != nullptr ? edit->tempoSequence.getNumTimeSigs() : 0;
}

double AudioEngineManager::getTimeSigStartBeat (int index) const
{
    if (edit == nullptr || index < 0 || index >= edit->tempoSequence.getNumTimeSigs())
        return 0.0;

    if (auto* timeSig = edit->tempoSequence.getTimeSig (index))
        return timeSig->getStartBeat().inBeats();

    return 0.0;
}

juce::String AudioEngineManager::getTimeSigAtIndex (int index) const
{
    if (edit == nullptr || index < 0 || index >= edit->tempoSequence.getNumTimeSigs())
        return "4/4";

    if (auto* timeSig = edit->tempoSequence.getTimeSig (index))
        return timeSig->getStringTimeSig();

    return "4/4";
}

void AudioEngineManager::setTimeSigAtBeat (double beat, int numerator, int denominator)
{
    if (edit == nullptr)
        return;

    numerator = juce::jlimit (1, 32, numerator);
    denominator = juce::jlimit (1, 32, denominator);

    auto& ts = edit->tempoSequence;
    const auto targetBeat = tracktion::BeatPosition::fromBeats (juce::jmax (0.0, beat));
    auto& existing = ts.getTimeSigAt (targetBeat);

    tracktion::TimeSigSetting* target = &existing;
    if (std::abs (existing.getStartBeat().inBeats() - targetBeat.inBeats()) > 0.0001)
        target = ts.insertTimeSig (targetBeat).get();

    if (target != nullptr)
    {
        target->setStringTimeSig (juce::String::formatted ("%d/%d", numerator, denominator));
        broadcastChange();
    }
}

void AudioEngineManager::setTimeSigAtPosition (double seconds, int numerator, int denominator)
{
    if (edit == nullptr)
        return;

    auto& ts = edit->tempoSequence;
    auto barsAndBeats = ts.toBarsAndBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, seconds)));
    barsAndBeats.beats = tracktion::BeatDuration();
    const auto beat = ts.toBeats (ts.toTime (barsAndBeats));
    setTimeSigAtBeat (beat.inBeats(), numerator, denominator);
}

void AudioEngineManager::removeTimeSigAtIndex (int index)
{
    if (edit == nullptr || index <= 0 || index >= edit->tempoSequence.getNumTimeSigs())
        return;

    edit->tempoSequence.removeTimeSig (index);
    broadcastChange();
}

void AudioEngineManager::moveTimeSigAtIndexToBeat (int index, double beat)
{
    if (edit == nullptr || index <= 0 || index >= edit->tempoSequence.getNumTimeSigs())
        return;

    if (auto* timeSig = edit->tempoSequence.getTimeSig (index))
    {
        const auto delta = tracktion::BeatDuration::fromBeats (juce::jmax (0.0, beat) - timeSig->getStartBeat().inBeats());
        edit->tempoSequence.moveTimeSigStart (index, delta, true);
        broadcastChange();
    }
}

int AudioEngineManager::getNumTempos() const
{
    return edit != nullptr ? edit->tempoSequence.getNumTempos() : 0;
}

double AudioEngineManager::getTempoStartBeat (int index) const
{
    if (edit == nullptr || index < 0 || index >= edit->tempoSequence.getNumTempos())
        return 0.0;

    if (auto* tempo = edit->tempoSequence.getTempo (index))
        return tempo->getStartBeat().inBeats();

    return 0.0;
}

double AudioEngineManager::getTempoBpm (int index) const
{
    if (edit == nullptr || index < 0 || index >= edit->tempoSequence.getNumTempos())
        return 120.0;

    if (auto* tempo = edit->tempoSequence.getTempo (index))
        return tempo->getBpm();

    return 120.0;
}

void AudioEngineManager::insertTempoAtBeat (double beat, double bpm)
{
    if (edit == nullptr)
        return;

    auto& ts = edit->tempoSequence;
    bpm = juce::jlimit (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, bpm);
    te::EditTimecodeRemapperSnapshot snap;
    snap.savePreChangeState (*edit);
    ts.insertTempo (te::BeatPosition::fromBeats (juce::jmax (0.0, beat)), bpm, 0.0f);
    snap.remapEdit (*edit);
    broadcastChange();
}

void AudioEngineManager::removeTempoAtIndex (int index)
{
    if (edit == nullptr || index <= 0 || index >= edit->tempoSequence.getNumTempos())
        return;

    auto& ts = edit->tempoSequence;
    te::EditTimecodeRemapperSnapshot snap;
    snap.savePreChangeState (*edit);
    // A tempo that was held must not turn into a glide to the next point.
    if (auto* before = ts.getTempo (index - 1); index + 1 < ts.getNumTempos() && ! isTempoGradual (index + 1))
        before->set (before->getStartBeat(), before->getBpm(), 1.0f, false);
    ts.removeTempo (index, false);
    snap.remapEdit (*edit);
    broadcastChange();
}

bool AudioEngineManager::isTempoGradual (int index) const
{
    if (edit == nullptr || index <= 0 || index >= edit->tempoSequence.getNumTempos())
        return false;
    return std::abs (edit->tempoSequence.getTempo (index - 1)->getCurve()) < 1.0f;
}

void AudioEngineManager::setTempoChange (double beat, double bpm, bool gradual)
{
    if (edit == nullptr)
        return;

    auto& ts = edit->tempoSequence;
    bpm = juce::jlimit (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, bpm);
    int at = ts.getNumTempos() - 1;
    while (at > 0 && getTempoStartBeat (at) > beat + kSameBeat)
        --at;

    te::EditTimecodeRemapperSnapshot snap;
    snap.savePreChangeState (*edit);
    if (at == 0 && beat < kSameBeat)
    {
        auto* first = ts.getTempo (0);
        first->set (first->getStartBeat(), bpm, first->getCurve(), false);
    }
    else
    {
        const bool exists = std::abs (getTempoStartBeat (at) - beat) < kSameBeat;
        auto* before = ts.getTempo (exists ? at - 1 : at);
        const float onward = at + 1 < ts.getNumTempos() ? ts.getTempo (at)->getCurve() : 1.0f;
        before->set (before->getStartBeat(), before->getBpm(), gradual ? 0.0f : 1.0f, false);
        if (exists)
            ts.getTempo (at)->set (ts.getTempo (at)->getStartBeat(), bpm, ts.getTempo (at)->getCurve(), false);
        else
            ts.insertTempo (te::BeatPosition::fromBeats (beat), bpm, onward);
    }
    snap.remapEdit (*edit);
    broadcastChange();
}

void AudioEngineManager::setTempoBpmAtIndex (int index, double bpm)
{
    if (edit == nullptr || index < 0 || index >= edit->tempoSequence.getNumTempos())
        return;

    if (auto* tempo = edit->tempoSequence.getTempo (index))
    {
        tempo->setBpm (juce::jlimit (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, bpm));
        broadcastChange();
    }
}

void AudioEngineManager::moveTempoAtIndexToBeat (int index, double beat)
{
    if (edit == nullptr || index <= 0 || index >= edit->tempoSequence.getNumTempos())
        return;

    if (auto* tempo = edit->tempoSequence.getTempo (index))
    {
        tempo->setStartBeat (te::BeatPosition::fromBeats (juce::jmax (0.0, beat)));
        broadcastChange();
    }
}

bool AudioEngineManager::isMetronomeEnabled() const
{
    if (edit == nullptr) return false;
    return edit->clickTrackEnabled.get();
}

void AudioEngineManager::setMetronomeEnabled (bool enabled)
{
    if (edit == nullptr) return;
    if ((bool) edit->clickTrackEnabled == enabled) return;
    edit->clickTrackEnabled = enabled;
    broadcastChange();
}

void AudioEngineManager::toggleMetronome()
{
    setMetronomeEnabled (! isMetronomeEnabled());
}

float AudioEngineManager::getMetronomeVolumeDb() const
{
    if (edit == nullptr) return 0.0f;
    // Read clickTrackGain directly  -  getClickTrackVolume() clamps to 1.0 (0 dB).
    float gain = edit->clickTrackGain.get();
    return (gain > 0.0f) ? 20.0f * std::log10 (gain) : -60.0f;
}

void AudioEngineManager::setMetronomeVolumeDb (float db)
{
    if (edit == nullptr) return;
    // Write clickTrackGain directly  -  setClickTrackVolume() clamps to 1.0 (0 dB).
    static constexpr float kMaxGain = 31.623f; // +30 dB
    float gain = juce::jlimit (0.0f, kMaxGain, std::pow (10.0f, db / 20.0f));
    edit->clickTrackGain = gain;
    broadcastChange();
}

juce::String AudioEngineManager::getBarsBeatsString (double seconds)
{
    if (edit == nullptr) return "0001.01.01.00";
    auto bb = edit->tempoSequence.toBarsAndBeats (te::TimePosition::fromSeconds (seconds));
    
    // Bars and beats are 0-indexed in the struct, but traditionally displayed 1-indexed.
    int bar  = bb.bars + 1;
    int beat = (int)bb.beats.inBeats() + 1;
    
    // Calculate sub-beats (16th notes) and ticks. 
    // Assuming 480 ticks per quarter note (Tracktion default).
    double fractionalBeats = bb.beats.inBeats() - (int)bb.beats.inBeats();
    int sub  = (int)(fractionalBeats * 4.0) + 1;
    int tick = (int)(std::fmod (fractionalBeats * 4.0, 1.0) * 120.0); // 120 ticks per 16th

    return juce::String::formatted ("%04d.%02d.%02d.%02d", bar, beat, sub, tick);
}

juce::File AudioEngineManager::getRecordingFolder() const
{
    return juce::File::getCurrentWorkingDirectory();
}

double AudioEngineManager::getRecordTimeRemainingSeconds()
{
    const auto bytesFree = getRecordingFolder().getBytesFreeOnVolume();
    const double sampleRate = getBufferInfo().sampleRate;
    if (bytesFree <= 0 || sampleRate <= 0.0)
        return -1.0;

    int armed = 0;
    for (juce::HashMap<juce::String, bool>::Iterator it (armedTracks); it.next();)
        armed += it.getValue() ? 1 : 0;

    constexpr double bytesPerFrame = 2 /* channels */ * 3.0 /* 24-bit */;
    return (double) bytesFree / (sampleRate * bytesPerFrame * juce::jmax (1, armed));
}

namespace
{
    namespace Scales = Aerion::Scales;

    Scales::Key readKey (const te::PitchSetting& p)
    {
        const int added = Scales::find (p.state[IDs::aerionScale].toString());
        return Scales::Key::of (p.getPitch(), added >= 0 ? added : Scales::fromEngine (p.getScale()));
    }

    void writeKey (te::PitchSetting& p, Scales::Key key, juce::UndoManager& um)
    {
        const auto& scale = Scales::all[key.scale];
        p.setPitch (60 + key.root);
        p.setScaleID (scale.engineScale);
        if (scale.added)  p.state.setProperty (IDs::aerionScale, scale.id, &um);
        else              p.state.removeProperty (IDs::aerionScale, &um);
    }

}

std::vector<AudioEngineManager::KeyChange> AudioEngineManager::getKeyChanges() const
{
    std::vector<KeyChange> out;
    if (edit != nullptr)
        for (auto* p : edit->pitchSequence.getPitches())
            out.push_back ({ out.empty() ? 0.0 : p->getStartBeatNumber().inBeats(), readKey (*p) });
    if (out.empty())
        out.push_back ({});
    return out;
}

int AudioEngineManager::getKeyIndexAt (double beat) const
{
    const auto keys = getKeyChanges();
    int i = (int) keys.size() - 1;
    while (i > 0 && keys[(size_t) i].beat > beat + kSameBeat)
        --i;
    return i;
}

AudioEngineManager::ProjectKey AudioEngineManager::getKeyAt (double seconds) const
{
    if (edit == nullptr)
        return {};
    return getKeyChanges()[(size_t) getKeyIndexAt (edit->tempoSequence.toBeats (te::TimePosition::fromSeconds (seconds)).inBeats())].key;
}

void AudioEngineManager::setKeyAtIndex (int index, ProjectKey key)
{
    if (edit == nullptr)
        return;
    if (auto* p = edit->pitchSequence.getPitch (index); p != nullptr && ! (readKey (*p) == key))
    {
        auto& um = edit->getUndoManager();
        Aerion::UndoStep::begin (um, "Set Key");
        writeKey (*p, key, um);
        broadcastChange();
    }
}

void AudioEngineManager::addKeyChange (double beat, ProjectKey key)
{
    if (edit == nullptr)
        return;
    if (beat < kSameBeat)
        return setKeyAtIndex (0, key);
    if (const int i = getKeyIndexAt (beat); i > 0 && std::abs (getKeyChanges()[(size_t) i].beat - beat) < kSameBeat)
        return setKeyAtIndex (i, key);
    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Add Key Change");
    writeKey (*edit->pitchSequence.insertPitch (te::BeatPosition::fromBeats (beat), 60 + key.root), key, um);
    broadcastChange();
}

void AudioEngineManager::removeKeyChange (int index)
{
    if (edit == nullptr || index <= 0)
        return;
    if (auto* p = edit->pitchSequence.getPitch (index))
    {
        Aerion::UndoStep::begin (edit->getUndoManager(), "Remove Key Change");
        p->removeFromEdit();
        broadcastChange();
    }
}

void AudioEngineManager::moveKeyChange (int index, double beat)
{
    const auto keys = getKeyChanges();
    if (edit == nullptr || index <= 0 || index >= (int) keys.size())
        return;
    const double low = keys[(size_t) index - 1].beat + kSameBeat * 2;
    if (beat <= low || (index + 1 < (int) keys.size() && beat >= keys[(size_t) index + 1].beat - kSameBeat * 2))
        return;
    edit->pitchSequence.getPitch (index)->setStartBeat (te::BeatPosition::fromBeats (beat));
    broadcastChange();
}

void AudioEngineManager::setKeyForRange (double start, double end, ProjectKey key)
{
    if (edit == nullptr || end <= start)
        return;
    auto& seq = edit->pitchSequence;
    const auto beatOf = [this] (double t) { return edit->tempoSequence.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, t))).inBeats(); };
    const double a = beatOf (start), b = beatOf (end);
    const auto after = getKeyChanges()[(size_t) getKeyIndexAt (b)].key;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Set Key for Clip");
    for (int i = seq.getNumPitches(); --i > 0;)
        if (const double at = seq.getPitch (i)->getStartBeatNumber().inBeats(); at > a - kSameBeat && at < b + kSameBeat)
            seq.getPitch (i)->removeFromEdit();
    auto change = [&] (double beat, ProjectKey to)
    {
        const int i = getKeyIndexAt (beat);
        if (beat < kSameBeat)
            writeKey (*seq.getPitch (0), to, um);
        else if (! (getKeyChanges()[(size_t) i].key == to))
            writeKey (*seq.insertPitch (te::BeatPosition::fromBeats (beat), 60 + to.root), to, um);
    };
    change (a, key);
    change (b, after);
    broadcastChange();
}

AudioEngineManager::ProjectKey AudioEngineManager::getProjectKey() const
{
    return getKeyChanges().front().key;
}

void AudioEngineManager::setProjectKey (ProjectKey key)
{
    setKeyAtIndex (0, key);
}

juce::String AudioEngineManager::getKeyName (ProjectKey key)
{
    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    const juce::String root (names[juce::jlimit (0, 11, key.root)]);
    return key.scale == 0 ? root : key.scale == 1 ? root + "m" : root + " " + Scales::all[key.scale].name;
}

juce::String AudioEngineManager::getShortKeyName (ProjectKey key)
{
    return getKeyName ({ key.root, false }) + Scales::all[key.scale].shortName;
}

bool AudioEngineManager::isDrumTrack (te::Track* track)
{
    if (track != nullptr)
        for (auto* p : track->pluginList)
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p); external != nullptr && external->isSynth()
                && external->getName().containsIgnoreCase ("drum"))
                return true;
    return false;
}

//==============================================================================
// Timecode and MIDI Timecode (helpers above attachEditListenerToCurrentEdit)

AudioEngineManager::TimecodeSettings AudioEngineManager::getTimecodeSettings() const
{
    TimecodeSettings s;
    if (edit == nullptr)
        return s;

    using namespace Aerion::Timecode;
    s.rate = rateFromInt (edit->state.getProperty (kTimecodeRateID, (int) Rate::fps25));

    // Stored with ':' and read leniently, so a start kept from another rate
    // (frame 29 at 25 fps) still gives the nearest label.
    juce::StringArray f;
    f.addTokens (edit->state.getProperty (kTimecodeStartID, "00:00:00:00").toString(), ":;", {});
    if (f.size() == 4)
        s.start = sanitiseStart ({ f[0].getIntValue(), f[1].getIntValue(), f[2].getIntValue(), f[3].getIntValue() }, s.rate);

    return s;
}

void AudioEngineManager::setTimecodeSettings (TimecodeSettings s)
{
    if (edit == nullptr)
        return;

    s.start = sanitiseStart (s.start, s.rate);
    if (s == getTimecodeSettings())
        return;

    auto& um = edit->getUndoManager();
    Aerion::UndoStep::begin (um, "Set Timecode");
    edit->state.setProperty (kTimecodeRateID, (int) s.rate, &um);
    edit->state.setProperty (kTimecodeStartID,
                             juce::String::formatted ("%02d:%02d:%02d:%02d", s.start.hours, s.start.minutes,
                                                      s.start.seconds, s.start.frames), &um);
    // The state listener has applied it to Tracktion.
    broadcastChange();
}

juce::String AudioEngineManager::formatTimecode (double seconds) const
{
    using namespace Aerion::Timecode;
    const auto s = getTimecodeSettings();
    return format (framesFromSeconds (juce::jmax (0.0, seconds), s.rate) + framesFromParts (s.start, s.rate), s.rate);
}

std::optional<double> AudioEngineManager::parseTimecode (const juce::String& text) const
{
    using namespace Aerion::Timecode;
    const auto s = getTimecodeSettings();
    const auto p = parse (text, s.rate);
    if (! p)
        return std::nullopt;

    const auto frames = framesFromParts (*p, s.rate) - framesFromParts (s.start, s.rate);
    if (frames < 0)
        return std::nullopt;

    return secondsFromFrames (frames, s.rate);
}

juce::StringArray AudioEngineManager::getMidiOutputPortNames() const
{
    juce::StringArray names;
    auto& dm = engine.getDeviceManager();
    for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
        if (auto* mo = dm.getMidiOutDevice (i); mo != nullptr && mo->getName().isNotEmpty())
            names.addIfNotAlreadyThere (mo->getName());
    return names;
}

juce::StringArray AudioEngineManager::getMidiInputPortNames() const
{
    juce::StringArray names;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()) != nullptr && d->getName().isNotEmpty())
            names.addIfNotAlreadyThere (d->getName());
    return names;
}

juce::String AudioEngineManager::getMtcOutputPort() const
{
    auto* s = const_cast<AudioEngineManager*> (this)->getUserSettings();
    return s != nullptr ? s->getValue (kMtcOutKey) : juce::String();
}

void AudioEngineManager::setMtcOutputPort (const juce::String& port)
{
    if (auto* s = getUserSettings())
        s->setValue (kMtcOutKey, port);
    applySyncToEdit();
}

juce::String AudioEngineManager::getMtcInputPort() const
{
    auto* s = const_cast<AudioEngineManager*> (this)->getUserSettings();
    return s != nullptr ? s->getValue (kMtcInKey) : juce::String();
}

void AudioEngineManager::setMtcInputPort (const juce::String& port)
{
    if (auto* s = getUserSettings())
        s->setValue (kMtcInKey, port);
    applySyncToEdit();
}

bool AudioEngineManager::isFollowingMtc() const
{
    auto* s = const_cast<AudioEngineManager*> (this)->getUserSettings();
    return s != nullptr && s->getBoolValue (kFollowMtcKey, false);
}

void AudioEngineManager::setFollowMtc (bool shouldFollow)
{
    if (auto* s = getUserSettings())
        s->setValue (kFollowMtcKey, shouldFollow);
    applySyncToEdit();
}

bool AudioEngineManager::isSendingMtc() const
{
    auto* mo = findMidiOutput (const_cast<te::Engine&> (engine), getMtcOutputPort());
    return mo != nullptr && mo->isEnabled() && mo->isSendingTimecode()
        && Aerion::Timecode::canSendMtc (getTimecodeSettings().rate);
}

bool AudioEngineManager::isChasingMtc() const
{
    auto in = findPhysicalMidiInput (const_cast<te::Engine&> (engine), getMtcInputPort());
    return in != nullptr && in->isEnabled() && isFollowingMtc()
        && edit != nullptr && edit->isTimecodeSyncEnabled();
}

void AudioEngineManager::applySyncToEdit()
{
    if (edit == nullptr)
        return;

    using namespace Aerion::Timecode;
    const auto tc = getTimecodeSettings();

    // Everything below is written without the undo manager, so it does not
    // mark the project unsaved (Tracktion marks it from undoable changes).
    // Running inside an undoable timecode change, it must not reset the
    // saved status either: that change's mark is still on its way.
    const int fps = nominalFps (tc.rate);
    const auto type = fps == 24 ? te::TimecodeType::fps24
                    : fps == 25 ? te::TimecodeType::fps25
                                : te::TimecodeType::fps30;
    if (edit->getTimecodeFormat().type != type)
        edit->setTimecodeFormat (te::TimecodeDisplayFormat (type));

    // The MTC generator adds the offset to project time; the reader takes it off.
    edit->setTimecodeOffset (te::TimeDuration::fromSeconds (secondsFromFrames (framesFromParts (tc.start, tc.rate), tc.rate)));

    // MTC out: only on the chosen port, and only at a rate Tracktion's
    // generator sends exactly. The flag is kept per port by Tracktion.
    const auto outPort = getMtcOutputPort();
    auto& dm = engine.getDeviceManager();
    for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
    {
        if (auto* mo = dm.getMidiOutDevice (i))
        {
            const bool want = outPort.isNotEmpty() && mo->getName() == outPort && canSendMtc (tc.rate);
            if (want && ! mo->isEnabled())
                mo->setEnabled (true);
            if (mo->isSendingTimecode() != want)
                mo->flipSendingTimecode();
        }
    }

    // MTC in. Edit::updateMidiTimecodeDevices, which Tracktion also runs at
    // every play start, matches the source by device *name*, while
    // Edit::setCurrentMidiTimecodeSource stores the device ID, so the reader
    // would never switch on. The name goes straight into the property.
    const auto inPort = getMtcInputPort();
    auto in = findPhysicalMidiInput (engine, inPort);
    const bool chase = isFollowingMtc() && in != nullptr;
    if (chase && ! in->isEnabled())
        in->setEnabled (true);

    auto transportState = edit->state.getOrCreateChildWithName (te::IDs::TRANSPORT, nullptr);
    transportState.setProperty (te::IDs::midiTimecodeSourceDevice, chase ? inPort : juce::String(), nullptr);
    transportState.setProperty (te::IDs::midiTimecodeEnabled, chase, nullptr);
    edit->updateMidiTimecodeDevices();
}

void AudioEngineManager::stop()
{
    const bool wasRunning = isPlaying() || isRecording();
    edit->getTransport().stop (false, false);
    if (wasRunning && Aerion::Behaviour::is ("stop", "return"))
        setTransportPosition (playStartedAt);
}

void AudioEngineManager::addImportFades (tracktion::WaveAudioClip& clip)
{
    const auto fade = te::TimeDuration::fromSeconds (Aerion::Behaviour::get ("fade.import").getDoubleValue() / 1000.0);
    if (fade.inSeconds() <= 0.0 || clip.getPosition().getLength() < fade + fade) return;
    clip.setFadeIn (fade);
    clip.setFadeOut (fade);
}

void AudioEngineManager::importAudioFile (const juce::File& file)
{
    if (isMidiFile (file))
    {
        importMidiFile (file, nullptr, 0.0);
        return;
    }
    if (! canReadAudioFile (file)) return;

    auto* track = addAudioTrack();
    if (track != nullptr)
    {
        track->setName (file.getFileNameWithoutExtension());
        te::AudioFile af (engine, file);
        auto len = af.getLength();
        
        if (auto clip = track->insertWaveClip (file.getFileNameWithoutExtension(), file,
                                               { { te::TimePosition::fromSeconds (0.0), te::TimeDuration::fromSeconds (len) }, te::TimeDuration::fromSeconds (0.0) },
                                               false))
            addImportFades (*clip);
        broadcastChange();
    }
}

tracktion::WaveAudioClip* AudioEngineManager::insertAudioClipOnTrack (
    tracktion::AudioTrack* track, const juce::File& file, double startTimeSecs)
{
    if (track == nullptr || ! file.existsAsFile()) return nullptr;
    if (isTrackFrozen (track) || isTrackFreezing (track)) return nullptr;

    te::AudioFile af (engine, file);
    double len = af.getLength();
    if (! af.isValid() || len <= 0.0)
        return nullptr;   // not audio Aerion can read: no empty clip

    auto clip = track->insertWaveClip (
        file.getFileNameWithoutExtension(), file,
        { { te::TimePosition::fromSeconds (startTimeSecs),
            te::TimeDuration::fromSeconds (len) },
          te::TimeDuration::fromSeconds (0.0) },
        false);

    auto* waveClip = dynamic_cast<tracktion::WaveAudioClip*> (clip.get());
    if (waveClip != nullptr)
    {
        addImportFades (*waveClip);
        broadcastChange();
    }
    return waveClip;
}

tracktion::AudioTrack* AudioEngineManager::importAudioFileAtPosition (
    const juce::File& file, double startTimeSecs)
{
    if (! canReadAudioFile (file)) return nullptr;

    auto* track = addAudioTrack();
    if (track != nullptr)
        track->setName (file.getFileNameWithoutExtension());

    insertAudioClipOnTrack (track, file, startTimeSecs);
    return track;
}

void AudioEngineManager::saveProject (const juce::File& file, class ProjectData* projectData)
{
    if (edit == nullptr) return;

    // Copies that waited for the project to have a folder of its own.
    if (const auto waiting = getUnsavedMediaFolder(); waiting.isDirectory())
        copyMediaInto (getMediaFolderFor (file), [&] (const juce::File& f) { return f.isAChildOf (waiting); });

    auto root = createProjectXml (projectData);

    // Append the EDIT block
    if (auto editXml = edit->state.createXml())
        root->addChildElement (editXml.release());

    root->writeTo (file);
}

std::unique_ptr<juce::XmlElement> AudioEngineManager::createProjectXml (ProjectData* projectData)
{

    // Plugins only write their current settings into the Edit on a flush.
    edit->flushState();

    auto root = std::make_unique<juce::XmlElement> ("AerionProject");
    root->setAttribute ("version", 1);
    root->setAttribute ("id", projectId);

    // Serialize runtime state
    auto runtimeState = std::make_unique<juce::XmlElement> ("RuntimeState");

    auto armedTracksElem = std::make_unique<juce::XmlElement> ("ArmedTracks");
    for (auto it = armedTracks.begin(); it != armedTracks.end(); ++it)
    {
        if (*it)
        {
            auto trackElem = std::make_unique<juce::XmlElement> ("Track");
            trackElem->setAttribute ("id", it.getKey());
            armedTracksElem->addChildElement (trackElem.release());
        }
    }
    runtimeState->addChildElement (armedTracksElem.release());

    auto inputDevicesElem = std::make_unique<juce::XmlElement> ("InputDevices");
    for (auto it = inputDeviceMap.begin(); it != inputDeviceMap.end(); ++it)
    {
        auto trackElem = std::make_unique<juce::XmlElement> ("Track");
        trackElem->setAttribute ("id", it.getKey());
        trackElem->setAttribute ("waveDeviceIdx", *it);
        inputDevicesElem->addChildElement (trackElem.release());
    }
    runtimeState->addChildElement (inputDevicesElem.release());

    auto midiInputDevicesElem = std::make_unique<juce::XmlElement> ("MidiInputDevices");
    for (auto it = midiInputDeviceMap.begin(); it != midiInputDeviceMap.end(); ++it)
    {
        auto trackElem = std::make_unique<juce::XmlElement> ("Track");
        trackElem->setAttribute ("id", it.getKey());
        trackElem->setAttribute ("midiDeviceIdx", *it);
        midiInputDevicesElem->addChildElement (trackElem.release());
    }
    runtimeState->addChildElement (midiInputDevicesElem.release());

    auto monitorModesElem = std::make_unique<juce::XmlElement> ("MonitorModes");
    for (auto it = monitorModeMap.begin(); it != monitorModeMap.end(); ++it)
    {
        auto trackElem = std::make_unique<juce::XmlElement> ("Track");
        trackElem->setAttribute ("id", it.getKey());
        trackElem->setAttribute ("mode", *it);
        monitorModesElem->addChildElement (trackElem.release());
    }
    runtimeState->addChildElement (monitorModesElem.release());

    auto punchElem = std::make_unique<juce::XmlElement> ("PunchEnabled");
    punchElem->setAttribute ("value", punchEnabled ? 1 : 0);
    runtimeState->addChildElement (punchElem.release());

    root->addChildElement (runtimeState.release());

    // Serialize project settings
    if (projectData != nullptr)
    {
        auto settings = std::make_unique<juce::XmlElement>("ProjectSettings");
        settings->setAttribute("snapEnabled",  (int) projectData->getProjectTree()
            .getProperty(IDs::snapEnabled,  true));
        settings->setAttribute("snapInterval", (double) projectData->getProjectTree()
            .getProperty(IDs::snapInterval, 1.0));
        settings->setAttribute("snapAdaptive", (int) (bool) projectData->getProjectTree()
            .getProperty(IDs::snapAdaptive, false));
        settings->setAttribute("quantizeInterval", (double) projectData->getProjectTree()
            .getProperty(IDs::quantizeInterval, 0.0));
        for (auto& id : { IDs::quantizeStrength, IDs::quantizeSwing, IDs::humanizeAmount })
            settings->setAttribute (id, (int) projectData->getProjectTree().getProperty (id));
        root->addChildElement(settings.release());
    }

    return root;
}

juce::File AudioEngineManager::getTemplatesFolder()
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Templates");
}

juce::Array<juce::File> AudioEngineManager::getProjectTemplates()
{
    auto files = getTemplatesFolder().findChildFiles (juce::File::findFiles, false, "*.aerion");
    files.sort();
    return files;
}

juce::File AudioEngineManager::saveProjectAsTemplate (const juce::String& name, ProjectData* projectData, bool includeClips)
{
    const auto safeName = juce::File::createLegalFileName (name.trim());
    if (safeName.isEmpty() || ! getTemplatesFolder().createDirectory())
        return {};

    const auto file = getTemplatesFolder().getChildFile (safeName + ".aerion");
    saveProject (file, projectData);

    if (! includeClips)
    {
        if (auto xml = juce::XmlDocument::parse (file))
        {
            stripClipsFromXml (*xml);
            xml->writeTo (file);
        }
    }

    return file;
}

void AudioEngineManager::stripClipsFromXml (juce::XmlElement& e)
{
    static const juce::StringArray clipTags { "AUDIOCLIP", "MIDICLIP", "STEPCLIP", "EDITCLIP",
                                              "CHORDCLIP", "ARRANGERCLIP", "CONTAINERCLIP" };

    for (int i = e.getNumChildElements(); --i >= 0;)
    {
        auto* child = e.getChildElement (i);
        if (clipTags.contains (child->getTagName()))
            e.removeChildElement (child, true);
        else
            stripClipsFromXml (*child);
    }
}

juce::File AudioEngineManager::getTrackTemplatesFolder()
{
    return getTemplatesFolder().getChildFile ("Tracks");
}

juce::Array<juce::File> AudioEngineManager::getTrackTemplates()
{
    auto files = getTrackTemplatesFolder().findChildFiles (juce::File::findFiles, false, "*" + juce::String (kTrackTemplateExtension));
    files.sort();
    return files;
}

juce::File AudioEngineManager::saveTrackAsTemplate (te::Track* track, const juce::String& name, bool includeClips)
{
    const auto safeName = juce::File::createLegalFileName (name.trim());
    if (track == nullptr || track->isMasterTrack() || safeName.isEmpty()
         || ! getTrackTemplatesFolder().createDirectory())
        return {};

    edit->flushState();

    auto trackXml = track->state.createXml();
    if (trackXml == nullptr)
        return {};

    if (! includeClips)
        stripClipsFromXml (*trackXml);

    // A sidechain source outside the template would point at a track the
    // project it is inserted into does not have.
    juce::StringArray ownIDs;
    std::function<void (const juce::XmlElement&)> collectIDs = [&] (const juce::XmlElement& e)
    {
        if (e.hasTagName (te::IDs::TRACK.toString()) || e.hasTagName (te::IDs::FOLDERTRACK.toString()))
            ownIDs.add (e.getStringAttribute (te::IDs::id));
        for (auto* child : e.getChildIterator())
            collectIDs (*child);
    };
    collectIDs (*trackXml);

    std::function<void (juce::XmlElement&)> dropOutsideSidechains = [&] (juce::XmlElement& e)
    {
        const auto source = e.getStringAttribute (te::IDs::sidechainSourceID);
        if (source.isNotEmpty() && ! ownIDs.contains (source))
            e.removeAttribute (te::IDs::sidechainSourceID);
        for (auto* child : e.getChildIterator())
            dropOutsideSidechains (*child);
    };
    dropOutsideSidechains (*trackXml);

    juce::XmlElement root ("AerionTrackTemplate");
    root.setAttribute ("version", 1);
    root.addChildElement (trackXml.release());

    const auto file = getTrackTemplatesFolder().getChildFile (safeName + kTrackTemplateExtension);
    return root.writeTo (file) ? file : juce::File();
}

/** Points automation lane keys ("<plugin ID>/<param ID>") at the plugins'
    new IDs, in a track and its sub-tracks. */
static void remapAutomationLaneKeys (juce::XmlElement& xml, const te::EditItemID::IDMap& remapped)
{
    if (xml.hasTagName (AutomationLanes::kLane.toString()))
    {
        const auto key = xml.getStringAttribute (AutomationLanes::kParam.toString());
        if (key.contains ("/"))
        {
            const auto oldID = te::EditItemID::fromString (key.upToFirstOccurrenceOf ("/", false, false));
            if (auto it = remapped.find (oldID); it != remapped.end())
                xml.setAttribute (AutomationLanes::kParam.toString(),
                                  it->second.toString() + "/" + key.fromFirstOccurrenceOf ("/", false, false));
        }
    }

    for (auto* child : xml.getChildIterator())
        remapAutomationLaneKeys (*child, remapped);
}

te::Track* AudioEngineManager::insertTrackTemplate (const juce::File& file, te::Track* after)
{
    auto xml = juce::XmlDocument::parse (file);
    if (edit == nullptr || xml == nullptr || ! xml->hasTagName ("AerionTrackTemplate"))
        return nullptr;

    auto* trackXml = xml->getFirstChildElement();
    if (trackXml == nullptr)
        return nullptr;

    // New IDs for the track, its sub-tracks, plugins and clips; references
    // between them (sidechain sources) follow. So do automation lanes, whose
    // keys name a plugin by its ID.
    te::EditItemID::IDMap remapped;
    te::EditItemID::remapIDs (*trackXml, *edit, &remapped);
    remapAutomationLaneKeys (*trackXml, remapped);

    auto state = juce::ValueTree::fromXml (*trackXml);
    if (! state.isValid())
        return nullptr;

    const auto insertPoint = (after == nullptr || after->isMasterTrack())
                               ? te::TrackInsertPoint::getEndOfTracks (*edit)
                               : te::TrackInsertPoint (after->getParentTrack(), after);
    auto newTrack = edit->insertTrack (insertPoint, state, nullptr);

    for (auto* track : te::getAllTracks (*edit))
        fixPluginOrder (track);   // a template saved before v0.5.6
    syncFolderRouting();
    broadcastChange();
    return newTrack.get();
}

/** "Lead" becomes "Lead 2", "Lead 2" becomes "Lead 3": the next free one. */
static juce::String nextTrackName (te::Edit& edit, const juce::String& name)
{
    const auto number = name.fromLastOccurrenceOf (" ", false, false);
    const bool counted = name.containsChar (' ') && number.isNotEmpty() && number.length() < 5 && number.containsOnly ("0123456789");
    const auto stem = counted ? name.upToLastOccurrenceOf (" ", false, false) : name;
    juce::StringArray used;
    for (auto* t : te::getAllTracks (edit))
        used.add (t->getName());
    int n = counted ? number.getIntValue() + 1 : 2;
    while (used.contains (stem + " " + juce::String (n)))
        ++n;
    return stem + " " + juce::String (n);
}

bool AudioEngineManager::canDuplicateTrack (te::Track* track) const
{
    if (edit == nullptr || track == nullptr || track->isMasterTrack())
        return false;
    // A frozen track holds a rendered file in place of its clips.
    auto isFrozen = [this] (te::Track* t) { return isTrackFrozen (dynamic_cast<te::AudioTrack*> (t)) || isTrackFreezing (t); };
    if (isFrozen (track))
        return false;
    for (auto* sub : track->getAllSubTracks (true))
        if (isFrozen (sub))
            return false;
    return true;
}

juce::Array<te::Track*> AudioEngineManager::duplicateTracks (const juce::Array<te::Track*>& tracks)
{
    juce::Array<te::Track*> originals, copies;
    if (edit == nullptr)
        return copies;
    for (auto* t : te::getAllTracks (*edit))
    {
        bool inside = false;   // its folder brings it along
        for (te::Track* f = t->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
            inside = inside || tracks.contains (f);
        if (tracks.contains (t) && ! inside && canDuplicateTrack (t))
            originals.add (t);
    }
    if (originals.isEmpty())
        return copies;

    edit->flushState();
    Aerion::UndoStep::begin (edit->getUndoManager(), originals.size() > 1 ? "Duplicate Tracks" : "Duplicate Track");
    for (auto* track : originals)
    {
        auto xml = track->state.createXml();
        if (xml == nullptr)
            continue;
        te::EditItemID::IDMap remapped;
        te::EditItemID::remapIDs (*xml, *edit, &remapped);
        remapAutomationLaneKeys (*xml, remapped);
        const auto name = nextTrackName (*edit, track->getName());
        if (auto copy = edit->insertTrack (te::TrackInsertPoint (track->getParentTrack(), track), juce::ValueTree::fromXml (*xml), nullptr))
        {
            copy->setName (name);
            copies.add (copy.get());
        }
    }
    syncFolderRouting();
    broadcastChange();
    return copies;
}

void AudioEngineManager::loadProject (const juce::File& file, class ProjectData* projectData)
{
    if (!file.existsAsFile()) return;

    const auto loadStartMs = juce::Time::getMillisecondCounterHiRes();

    if (auto xml = juce::XmlDocument::parse (file))
    {
        juce::XmlElement* editXml = nullptr;

        // Detect format: new wrapper vs legacy
        if (xml->getTagName() == "AerionProject")
        {
            // New format with RuntimeState
            if (auto* runtimeElem = xml->getChildByName ("RuntimeState"))
                restoreRuntimeStateFromXml (*runtimeElem);
            else
            {
                armedTracks.clear();
                inputDeviceMap.clear();
                midiInputDeviceMap.clear();
                monitorModeMap.clear();
                punchEnabled = false;
            }

            editXml = xml->getChildByName ("EDIT");
        }
        else
        {
            // Legacy format: root is the EDIT
            armedTracks.clear();
            inputDeviceMap.clear();
            midiInputDeviceMap.clear();
            monitorModeMap.clear();
            punchEnabled = false;
            editXml = xml.get();
        }

        if (editXml == nullptr) return;

        cancelActiveFreezeJobs();

        if (edit != nullptr && editListener != nullptr)
            edit->removeListener (editListener.get());

        auto vt = juce::ValueTree::fromXml (*editXml);
        releaseEditResources();
        activeWindowUse = nullptr;
        edit = loadEdit (engine, vt, te::Edit::forEditing);
        ++editGeneration;
        projectId = xml->getStringAttribute ("id");
        projectIdSaved = xml->getTagName() == "AerionProject" && projectId.length() == 32 && projectId.containsOnly ("0123456789abcdef");
        if (! projectIdSaved)
            projectId = juce::Uuid().toString();
        attachEditListenerToCurrentEdit();

        freezingTracks.clear();
        syncFolderRouting();

        for (auto* track : te::getAudioTracks (*edit))
        {
            const bool isMidiTrack = (bool) track->state.getProperty(IDs::isMidiTrack, false);
            if (! isMidiTrack
                && dynamic_cast<te::FolderTrack*> (track) == nullptr
                && track->getLevelMeterPlugin() == nullptr)
            {
                if (auto p = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}))
                    track->pluginList.insertPlugin (p, 0, nullptr);
            }
        }

        int reordered = 0;
        for (auto* track : te::getAllTracks (*edit))
            reordered += fixPluginOrder (track) ? 1 : 0;
        if (reordered > 0)
            juce::Logger::writeToLog ("Project: moved plugins before the fader on " + juce::String (reordered) + " track(s)");

        applyRestoredRuntimeStateToEdit();

        // Collect missing audio files
        juce::StringArray missingFiles;
        for (auto* track : te::getAudioTracks (*edit))
        {
            for (auto* clip : track->getClips())
            {
                if (auto* waveClip = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    auto srcFile = waveClip->getSourceFileReference().getFile();
                    if (Aerion::AI::ClipPitch::recordingOf (*waveClip).existsAsFile())
                        continue;   // at most the sound of its pitch edits is missing, which is made again
                    if (!srcFile.existsAsFile() && srcFile.getFullPathName().isNotEmpty())
                    {
                        if (!missingFiles.contains (srcFile.getFullPathName()))
                            missingFiles.add (srcFile.getFullPathName());
                    }
                }
            }
        }

        broadcastStatusChange();
        edit->getUndoManager().clearUndoHistory();   // the repairs above are not edits to undo

        // Restore snap settings from <ProjectSettings> if present
        if (projectData != nullptr && xml->getTagName() == "AerionProject")
        {
            if (auto* settingsElem = xml->getChildByName("ProjectSettings"))
            {
                projectData->getProjectTree().setProperty(
                    IDs::snapEnabled,  settingsElem->getBoolAttribute("snapEnabled",  true),  nullptr);
                projectData->getProjectTree().setProperty(
                    IDs::snapInterval, settingsElem->getDoubleAttribute("snapInterval", 1.0), nullptr);
                projectData->getProjectTree().setProperty(
                    IDs::snapAdaptive, settingsElem->getBoolAttribute("snapAdaptive", false), nullptr);
                projectData->getProjectTree().setProperty(
                    IDs::quantizeInterval, settingsElem->getDoubleAttribute("quantizeInterval", 0.0), nullptr);
                for (auto [id, usual] : { std::pair { IDs::quantizeStrength, 100 }, { IDs::quantizeSwing, 50 }, { IDs::humanizeAmount, 1 } })
                    projectData->getProjectTree().setProperty (id, settingsElem->getIntAttribute (id, usual), nullptr);
            }
        }

        // Show non-blocking alert for missing files
        if (!missingFiles.isEmpty())
        {
            juce::MessageManager::callAsync ([missingFiles]
            {
                juce::String message = "The following audio files could not be found:\n\n";
                for (const auto& filePath : missingFiles)
                    message += filePath + "\n";
                message += "\nProject loaded, but these clips are silent.";

                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                       "Missing Audio Files", message);
            });
        }

        juce::Logger::writeToLog ("Project: loaded " + file.getFileName()
                                  + " in " + juce::String (juce::Time::getMillisecondCounterHiRes() - loadStartMs, 1)
                                  + " ms");
    }
}

void AudioEngineManager::restoreRuntimeStateFromXml (const juce::XmlElement& runtimeXml)
{
    armedTracks.clear();
    inputDeviceMap.clear();
    midiInputDeviceMap.clear();
    monitorModeMap.clear();
    punchEnabled = false;

    // Restore armed tracks
    if (auto* armedElem = runtimeXml.getChildByName ("ArmedTracks"))
    {
        forEachXmlChildElement (*armedElem, trackElem)
        {
            if (trackElem->hasTagName ("Track"))
            {
                if (auto id = trackElem->getStringAttribute ("id"); id.isNotEmpty())
                    armedTracks.set (id, true);
            }
        }
    }

    // Restore input devices
    if (auto* inputElem = runtimeXml.getChildByName ("InputDevices"))
    {
        forEachXmlChildElement (*inputElem, trackElem)
        {
            if (trackElem->hasTagName ("Track"))
            {
                if (auto id = trackElem->getStringAttribute ("id"); id.isNotEmpty())
                {
                    int waveDeviceIdx = trackElem->getIntAttribute ("waveDeviceIdx", -1);
                    if (waveDeviceIdx >= 0)
                        inputDeviceMap.set (id, waveDeviceIdx);
                }
            }
        }
    }

    // Restore MIDI input devices
    if (auto* midiElem = runtimeXml.getChildByName ("MidiInputDevices"))
    {
        forEachXmlChildElement (*midiElem, trackElem)
        {
            if (trackElem->hasTagName ("Track"))
            {
                if (auto id = trackElem->getStringAttribute ("id"); id.isNotEmpty())
                {
                    int midiDeviceIdx = trackElem->getIntAttribute ("midiDeviceIdx", -1);
                    if (midiDeviceIdx >= -1)  // -1 means "all"
                        midiInputDeviceMap.set (id, midiDeviceIdx);
                }
            }
        }
    }

    // Restore monitor modes
    if (auto* monitorElem = runtimeXml.getChildByName ("MonitorModes"))
    {
        forEachXmlChildElement (*monitorElem, trackElem)
        {
            if (trackElem->hasTagName ("Track"))
            {
                if (auto id = trackElem->getStringAttribute ("id"); id.isNotEmpty())
                {
                    int mode = trackElem->getIntAttribute ("mode", (int) MonitorMode::Auto);
                    monitorModeMap.set (id, mode);
                }
            }
        }
    }

    // Restore punch enabled
    if (auto* punchElem = runtimeXml.getChildByName ("PunchEnabled"))
        punchEnabled = punchElem->getIntAttribute ("value", 0) != 0;
}

void AudioEngineManager::applyRestoredRuntimeStateToEdit()
{
    if (edit == nullptr)
        return;

    for (auto* track : te::getAllTracks (*edit))
    {
        if (track == nullptr)
            continue;

        const auto id = track->itemID.toString();

        if (inputDeviceMap.contains (id))
            track->state.setProperty (IDs::trackInputDeviceIdx, inputDeviceMap[id], nullptr);
        else if (track->state.hasProperty (IDs::trackInputDeviceIdx))
            inputDeviceMap.set (id, (int) track->state.getProperty (IDs::trackInputDeviceIdx, -1));

        if (midiInputDeviceMap.contains (id))
            track->state.setProperty (IDs::midiInputDevice, midiInputDeviceMap[id], nullptr);
        else if (track->state.hasProperty (IDs::midiInputDevice))
            midiInputDeviceMap.set (id, (int) track->state.getProperty (IDs::midiInputDevice, -1));

        if (monitorModeMap.contains (id))
        {
            auto mode = static_cast<MonitorMode> (monitorModeMap[id]);
            if (mode != MonitorMode::Auto && mode != MonitorMode::On && mode != MonitorMode::Off)
            {
                mode = MonitorMode::Auto;
                monitorModeMap.set (id, static_cast<int> (mode));
            }

            track->state.setProperty (IDs::monitorMode, static_cast<int> (mode), nullptr);
        }
        else if (track->state.hasProperty (IDs::monitorMode))
        {
            auto mode = static_cast<MonitorMode> ((int) track->state.getProperty (IDs::monitorMode,
                                                                                  static_cast<int> (MonitorMode::Auto)));
            if (mode != MonitorMode::Auto && mode != MonitorMode::On && mode != MonitorMode::Off)
                mode = MonitorMode::Auto;

            monitorModeMap.set (id, static_cast<int> (mode));
            track->state.setProperty (IDs::monitorMode, static_cast<int> (mode), nullptr);
        }

        if (armedTracks.contains (id) && armedTracks[id])
            setTrackArmed (track, true);
    }
}

float AudioEngineManager::measureClipPeak (te::WaveAudioClip& clip)
{
    const auto file = clip.getOriginalFile();
    std::unique_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFor (engine, file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return -1.0f;

    // The used source range, in original-file seconds. A reversed clip's offset
    // counts from the end of the source.
    // A looping clip may play any part of the source, so it uses all of it.
    const double sourceLen = (double) reader->lengthInSamples / reader->sampleRate;
    double span  = clip.getPosition().getLength().inSeconds() * clip.getSpeedRatio();
    double start = clip.getPosition().getOffset().inSeconds() * clip.getSpeedRatio();
    if (clip.getIsReversed())
        start = sourceLen - start - span;
    if (clip.isLooping())
    {
        start = 0.0;
        span  = sourceLen;
    }

    const auto startSample = (juce::int64) (juce::jlimit (0.0, sourceLen, start) * reader->sampleRate);
    const auto numSamples  = juce::jmin (reader->lengthInSamples - startSample, (juce::int64) (span * reader->sampleRate));

    if (numSamples <= 0)
        return -1.0f;

    const int numChannels = (int) reader->numChannels;
    std::vector<juce::Range<float>> levels ((size_t) numChannels);
    reader->readMaxLevels (startSample, numSamples, levels.data(), numChannels);

    float peak = 0.0f;
    for (auto& r : levels)
        peak = juce::jmax (peak, std::abs (r.getStart()), std::abs (r.getEnd()));
    return peak;
}

bool AudioEngineManager::normaliseClip (te::WaveAudioClip& clip)
{
    const float peak = measureClipPeak (clip);
    if (peak <= 0.0f)
        return false;

    clip.setGainDB (kNormaliseTargetDb - juce::Decibels::gainToDecibels (peak));
    return true;
}

void AudioEngineManager::syncClipTimeStretchMode (te::AudioClipBase& clip)
{
    const bool needsStretch = clip.getAutoTempo()
                           || clip.getAutoPitch()
                           || clip.getWarpTime()
                           || std::abs (clip.getPitchChange()) > 1.0e-4f
                           || std::abs (clip.getSpeedRatio() - 1.0) > 1.0e-4;

    if (needsStretch)
    {
        const auto cur = clip.getTimeStretchMode();
        if (cur != te::TimeStretcher::soundtouchNormal && cur != te::TimeStretcher::soundtouchBetter)
            clip.setTimeStretchMode (te::TimeStretcher::soundtouchBetter);
    }
    else if (clip.getTimeStretchMode() != te::TimeStretcher::disabled)
    {
        clip.setTimeStretchMode (te::TimeStretcher::disabled);
    }
}

void AudioEngineManager::matchClipToProjectTempo (te::WaveAudioClip& clip, double sourceBpm)
{
    const double srcSecs = clip.getSourceLength().inSeconds();
    if (edit == nullptr || sourceBpm <= 0.0 || srcSecs <= 0.0)
        return;

    Aerion::UndoStep::begin (edit->getUndoManager(), "Match Loop to Project Tempo");

    const auto start = clip.getPosition().getStart();
    const bool wholeFile = std::abs (clip.getPosition().getLength().inSeconds() - srcSecs) < 0.01
                            && clip.getPosition().getOffset().inSeconds() < 0.001;
    const double beats = srcSecs * sourceBpm / 60.0;

    auto li = clip.getLoopInfo();
    if (li.getNumerator() <= 0 || li.getDenominator() <= 0)
    {
        const auto& sig = clip.edit.tempoSequence.getTimeSigAt (start);
        li.setNumerator (sig.numerator);
        li.setDenominator (sig.denominator);
    }
    li.setNumBeats (beats);
    clip.setLoopInfo (li);
    clip.setSpeedRatio (1.0);
    clip.setAutoTempo (true);
    syncClipTimeStretchMode (clip);

    if (wholeFile)
    {
        auto& ts = clip.edit.tempoSequence;
        const auto end = ts.toTime (ts.toBeats (start) + te::BeatDuration::fromBeats (beats));
        clip.setLength (end - start, true);
    }
    broadcastChange();
}

void AudioEngineManager::setClipAutoTempo (te::WaveAudioClip& clip, bool followTempo)
{
    if (clip.getAutoTempo() == followTempo)
        return;

    if (followTempo && knownClipTempo != nullptr)
        if (const double fileBpm = knownClipTempo (clip); fileBpm > 0.0)
        {
            matchClipToProjectTempo (clip, fileBpm);
            broadcastChange();
            return;
        }

    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), followTempo ? "Enable Follow Tempo" : "Disable Follow Tempo");

    if (followTempo)
    {
        const double srcSecs = clip.getSourceLength().inSeconds();
        const double bpmNow  = clip.edit.tempoSequence.getTempoAt (clip.getPosition().getStart()).getBpm();
        const double curSpeed = juce::jmax (0.01, clip.getSpeedRatio());
        if (srcSecs > 0.0 && bpmNow > 0.0)
        {
            auto li = clip.getLoopInfo();
            if (li.getNumerator() <= 0 || li.getDenominator() <= 0)
            {
                const auto& sig = clip.edit.tempoSequence.getTimeSigAt (clip.getPosition().getStart());
                li.setNumerator (sig.numerator);
                li.setDenominator (sig.denominator);
            }
            li.setNumBeats ((srcSecs / curSpeed) * (bpmNow / 60.0));
            clip.setLoopInfo (li);
        }
        if (std::abs (curSpeed - 1.0) > 1.0e-5)
            clip.setSpeedRatio (1.0);
    }

    clip.setAutoTempo (followTempo);
    syncClipTimeStretchMode (clip);
    broadcastChange();
}

void AudioEngineManager::setClipSpeedRatio (te::WaveAudioClip& clip, double speedRatio)
{
    speedRatio = juce::jlimit (kMinClipSpeedRatio, kMaxClipSpeedRatio, speedRatio);
    if (clip.getAutoTempo() || std::abs (clip.getSpeedRatio() - speedRatio) < 1.0e-5)
        return;

    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Change Clip Speed");

    const double oldSpeed = juce::jmax (0.01, clip.getSpeedRatio());
    const double factor   = oldSpeed / speedRatio;
    const auto pos        = clip.getPosition();

    clip.setPosition (pos.rescaled (pos.getStart(), factor));
    clip.setSpeedRatio (speedRatio);
    syncClipTimeStretchMode (clip);
    broadcastChange();
}

void AudioEngineManager::setClipPitchSemitones (te::WaveAudioClip& clip, float semitones)
{
    semitones = juce::jlimit (kMinClipPitchSemitones, kMaxClipPitchSemitones, semitones);
    if (std::abs (clip.getPitchChange() - semitones) < 1.0e-4f)
        return;

    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Change Clip Pitch");

    if (clip.getAutoPitch())
        clip.setAutoPitch (false);

    clip.setPitchChange (semitones);
    syncClipTimeStretchMode (clip);
    broadcastChange();
}

void AudioEngineManager::setClipWarpEnabled (te::WaveAudioClip& clip, bool enabled)
{
    if (clip.getWarpTime() == enabled)
        return;

    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), enabled ? "Enable Audio Warp" : "Disable Audio Warp");

    if (enabled && clip.getIsReversed())
        clip.setIsReversed (false);

    clip.setWarpTime (enabled);
    if (enabled)
        (void) clip.getWarpTimeManager();

    syncClipTimeStretchMode (clip);
    broadcastChange();
}

int AudioEngineManager::insertClipWarpMarker (te::WaveAudioClip& clip, double sourceTimeSecs, double warpTimeSecs)
{
    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Add Warp Marker");

    if (! clip.getWarpTime())
    {
        if (clip.getIsReversed())
            clip.setIsReversed (false);
        clip.setWarpTime (true);
        syncClipTimeStretchMode (clip);
    }

    const int index = clip.getWarpTimeManager().insertMarker (
        te::WarpMarker (te::TimePosition::fromSeconds (juce::jmax (0.0, sourceTimeSecs)),
                        te::TimePosition::fromSeconds (juce::jmax (0.0, warpTimeSecs))));
    broadcastChange();
    return index;
}

double AudioEngineManager::moveClipWarpMarker (te::WaveAudioClip& clip, int markerIndex,
                                               double newWarpTimeSecs, bool startTransaction)
{
    if (startTransaction && edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Move Warp Marker");

    const auto moved = clip.getWarpTimeManager().moveMarker (
        markerIndex, te::TimePosition::fromSeconds (juce::jmax (0.0, newWarpTimeSecs)));

    if (startTransaction)
        broadcastChange();

    return moved.inSeconds();
}

void AudioEngineManager::removeClipWarpMarker (te::WaveAudioClip& clip, int markerIndex)
{
    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Remove Warp Marker");

    clip.getWarpTimeManager().removeMarker (markerIndex);
    broadcastChange();
}

void AudioEngineManager::resetClipWarpMarkers (te::WaveAudioClip& clip)
{
    if (edit != nullptr)
        Aerion::UndoStep::begin (edit->getUndoManager(), "Reset Warp Markers");

    clip.getWarpTimeManager().removeAllMarkers();
    broadcastChange();
}

namespace
{
    bool isClipOnFrozenOrFreezingTrack (const AudioEngineManager& engine, const te::Clip* clip)
    {
        if (clip == nullptr)
            return true;

        auto* track = clip->getTrack();
        if (track == nullptr || engine.isTrackFreezing (track))
            return true;

        if (auto* at = dynamic_cast<te::AudioTrack*> (track))
            if (engine.isTrackFrozen (at))
                return true;

        return false;
    }

    te::AutomatableParameter* findMatchingDestParam (te::Track& dstTrack,
                                                     const juce::String& pluginName,
                                                     int pluginOccurrence,
                                                     const juce::String& paramID,
                                                     int paramIndex)
    {
        te::AutomatableParameter* firstMatch = nullptr;
        int occ = 0;

        for (auto* plugin : dstTrack.getAllPlugins())
        {
            if (plugin == nullptr || plugin->getName() != pluginName)
                continue;

            te::AutomatableParameter::Ptr param;
            if (paramID.isNotEmpty())
                param = plugin->getAutomatableParameterByID (paramID);
            if (param == nullptr && paramIndex >= 0 && paramIndex < plugin->getNumAutomatableParameters())
                param = plugin->getAutomatableParameter (paramIndex);

            if (param != nullptr)
            {
                if (occ == pluginOccurrence)
                    return param.get();
                if (firstMatch == nullptr)
                    firstMatch = param.get();
            }
            ++occ;
        }

        return firstMatch;
    }

    void clearAutomationRegionOnTrack (te::Track& track, te::TimeRange sectionTime)
    {
        constexpr auto tolerance = te::TimeDuration::fromSeconds (0.0001);

        for (auto* element : track.getAllAutomatableEditItems())
        {
            if (element == nullptr)
                continue;

            for (int k = 0; k < element->getNumAutomatableParameters(); ++k)
            {
                auto param = element->getAutomatableParameter (k);
                if (param == nullptr || param->getCurve().getNumPoints() == 0)
                    continue;

                auto& curve = param->getCurve();
                const float startValue = curve.getValueAt (sectionTime.getStart() - tolerance);
                const float endValue   = curve.getValueAt (sectionTime.getEnd()   + tolerance);
                const int idx = curve.indexBefore (sectionTime.getEnd() + tolerance);
                const float endCurve = idx < 0 ? 0.0f : curve.getPointCurve (idx);

                curve.removePointsInRegion (sectionTime.expanded (tolerance));

                if (std::abs (startValue - endValue) < 0.0001f)
                {
                    curve.addPoint (sectionTime.getStart(), startValue, 0.0f);
                    curve.addPoint (sectionTime.getEnd(),   endValue,   endCurve);
                }
                else if (startValue > endValue)
                {
                    curve.addPoint (sectionTime.getStart(), startValue, 0.0f);
                    curve.addPoint (sectionTime.getStart(), endValue,   0.0f);
                    curve.addPoint (sectionTime.getEnd(),   endValue,   endCurve);
                }
                else
                {
                    curve.addPoint (sectionTime.getStart(), startValue, 0.0f);
                    curve.addPoint (sectionTime.getEnd(),   startValue, 0.0f);
                    curve.addPoint (sectionTime.getEnd(),   endValue,   endCurve);
                }

                curve.removeRedundantPoints (sectionTime.expanded (tolerance));
            }
        }
    }
}

bool AudioEngineManager::copyClips (const juce::Array<te::Clip*>& clips)
{
    if (edit == nullptr)
        return false;

    const auto clipTracks = te::getClipTracks (*edit);
    juce::Array<te::Clip*> valid;
    for (auto* c : clips)
        if (c != nullptr && c->getClipTrack() != nullptr && clipTracks.contains (c->getClipTrack()) && ! valid.contains (c))
            valid.add (c);

    if (valid.isEmpty())
        return false;

    std::sort (valid.begin(), valid.end(), [&clipTracks] (te::Clip* a, te::Clip* b)
    {
        const int ta = clipTracks.indexOf (a->getClipTrack());
        const int tb = clipTracks.indexOf (b->getClipTrack());
        if (ta != tb)
            return ta < tb;
        const auto sa = a->getPosition().getStart();
        const auto sb = b->getPosition().getStart();
        if (sa != sb)
            return sa < sb;
        return a->itemID.getRawID() < b->itemID.getRawID();
    });

    int firstTrackIndex = clipTracks.size();
    double earliestStart = std::numeric_limits<double>::max();
    for (auto* c : valid)
    {
        firstTrackIndex = juce::jmin (firstTrackIndex, clipTracks.indexOf (c->getClipTrack()));
        earliestStart   = juce::jmin (earliestStart,   c->getPosition().getStart().inSeconds());
    }

    std::vector<CopiedClipEntry> entries;
    entries.reserve ((size_t) valid.size());

    constexpr auto margin = te::TimeDuration::fromSeconds (0.0001);

    for (auto* c : valid)
    {
        c->flushStateToValueTree();

        CopiedClipEntry entry;
        entry.state             = c->state.createCopy();
        entry.trackOffset       = clipTracks.indexOf (c->getClipTrack()) - firstTrackIndex;
        const auto pos          = c->getPosition();
        entry.relativeStartSecs = juce::jmax (0.0, pos.getStart().inSeconds() - earliestStart);
        entry.lengthSecs        = pos.getLength().inSeconds();
        entry.offsetSecs        = pos.getOffset().inSeconds();

        if (auto* track = c->getTrack())
        {
            std::map<juce::String, int> occurrences;
            const auto start = pos.getStart();
            const auto end   = pos.getEnd();

            for (auto* plugin : track->getAllPlugins())
            {
                if (plugin == nullptr)
                    continue;

                const int occ = occurrences[plugin->getName()]++;
                for (int k = 0; k < plugin->getNumAutomatableParameters(); ++k)
                {
                    auto param = plugin->getAutomatableParameter (k);
                    if (param == nullptr || param->getCurve().getNumPoints() == 0)
                        continue;

                    const auto& srcCurve = param->getCurve();
                    CopiedAutomationCurve ac;
                    ac.pluginName       = plugin->getName();
                    ac.pluginOccurrence = occ;
                    ac.paramID          = param->paramID;
                    ac.paramIndex       = k;
                    ac.valueRange       = srcCurve.getValueLimits();

                    const int idxStart = srcCurve.indexBefore (start - margin);
                    const int idxEnd   = srcCurve.indexBefore (end   + margin);
                    ac.startCurve = idxStart < 0 ? 0.0f : srcCurve.getPointCurve (idxStart);
                    ac.endCurve   = idxEnd   < 0 ? 0.0f : srcCurve.getPointCurve (idxEnd);
                    ac.startValue = srcCurve.getValueAt (start - margin);
                    ac.endValue   = srcCurve.getValueAt (end   + margin);

                    for (int i = 0; i < srcCurve.getNumPoints(); ++i)
                    {
                        const auto pt = srcCurve.getPoint (i);
                        if (pt.time >= start - margin && pt.time <= end + margin)
                        {
                            const double relSecs = juce::jlimit (0.0, entry.lengthSecs, (pt.time - start).inSeconds());
                            ac.points.push_back ({ te::TimePosition::fromSeconds (relSecs), pt.value, pt.curve });
                        }
                    }

                    entry.automation.push_back (std::move (ac));
                }
            }
        }

        entries.push_back (std::move (entry));
    }

    clipClipboard = std::move (entries);
    return true;
}

bool AudioEngineManager::cutClips (const juce::Array<te::Clip*>& clips)
{
    if (edit == nullptr)
        return false;

    juce::Array<te::Clip*> editable;
    for (auto* c : clips)
        if (c != nullptr && ! isClipOnFrozenOrFreezingTrack (*this, c) && ! editable.contains (c))
            editable.add (c);

    if (! copyClips (editable))
        return false;

    Aerion::UndoStep::begin (edit->getUndoManager(), "Cut Clips");

    if (isAutomationFollowingClips())
        for (auto* c : editable)
            if (auto* t = c->getTrack())
                clearAutomationRegionOnTrack (*t, c->getPosition().time);

    for (auto* c : editable)
        c->removeFromParent();

    broadcastChange();
    return true;
}

juce::Array<te::Clip*> AudioEngineManager::pasteClips (te::Track* startTrack, double startTimeSecs)
{
    juce::Array<te::Clip*> pasted;
    if (edit == nullptr || clipClipboard.empty())
        return pasted;

    startTimeSecs = juce::jmax (0.0, startTimeSecs);

    auto resolveStartClipTrackIndex = [&] () -> int
    {
        const auto clipTracks = te::getClipTracks (*edit);
        if (clipTracks.isEmpty())
            return -1;

        if (auto* ct = dynamic_cast<te::ClipTrack*> (startTrack))
        {
            const int idx = clipTracks.indexOf (ct);
            if (idx >= 0)
                return idx;
        }

        if (startTrack != nullptr)
        {
            const auto all = te::getAllTracks (*edit);
            const int pos = all.indexOf (startTrack);
            for (int i = juce::jmax (0, pos); i < all.size(); ++i)
                if (auto* ct = dynamic_cast<te::ClipTrack*> (all[i]))
                {
                    const int idx = clipTracks.indexOf (ct);
                    if (idx >= 0)
                        return idx;
                }
        }

        return 0;
    };

    // Refuse to paste onto a frozen/freezing single target track before starting a transaction.
    {
        const auto existingTracks = te::getClipTracks (*edit);
        const int baseIdx = resolveStartClipTrackIndex();
        bool anyEditableDest = existingTracks.isEmpty();

        for (const auto& entry : clipClipboard)
        {
            const int dstIdx = juce::jmax (0, baseIdx) + entry.trackOffset;
            if (dstIdx >= existingTracks.size())
            {
                anyEditableDest = true;
                break;
            }

            auto* dst = existingTracks[dstIdx];
            auto* at  = dynamic_cast<te::AudioTrack*> (dst);
            if ((at == nullptr || ! isTrackFrozen (at)) && ! isTrackFreezing (dst))
            {
                anyEditableDest = true;
                break;
            }
        }

        if (! anyEditableDest)
            return pasted;
    }

    Aerion::UndoStep::begin (edit->getUndoManager(), "Paste Clips");

    auto clipTracks = te::getClipTracks (*edit);
    if (clipTracks.isEmpty())
    {
        edit->ensureNumberOfAudioTracks (1);
        clipTracks = te::getClipTracks (*edit);
    }

    const int startTrackIndex = juce::jmax (0, resolveStartClipTrackIndex());
    int maxRequiredIndex = startTrackIndex;
    for (const auto& entry : clipClipboard)
        maxRequiredIndex = juce::jmax (maxRequiredIndex, startTrackIndex + entry.trackOffset);

    while (clipTracks.size() <= maxRequiredIndex)
    {
        const int before = clipTracks.size();
        edit->ensureNumberOfAudioTracks (clipTracks.size() + 1);
        clipTracks = te::getClipTracks (*edit);
        if (clipTracks.size() <= before)
            break;
    }

    std::map<te::EditItemID, te::EditItemID> remappedIDs;
    std::map<te::EditItemID, te::EditItemID> remappedGroups;
    const bool followAutomation = isAutomationFollowingClips();
    constexpr auto margin = te::TimeDuration::fromSeconds (0.0001);

    for (const auto& entry : clipClipboard)
    {
        const int dstIdx = startTrackIndex + entry.trackOffset;
        if (dstIdx < 0 || dstIdx >= clipTracks.size())
            continue;

        auto* dstTrack = clipTracks[dstIdx];
        if (dstTrack == nullptr || isTrackFreezing (dstTrack))
            continue;
        if (auto* at = dynamic_cast<te::AudioTrack*> (dstTrack); at != nullptr && isTrackFrozen (at))
            continue;

        auto newState = entry.state.createCopy();
        te::EditItemID::remapIDs (newState, nullptr, *edit, &remappedIDs);

        const double clipStartSecs = startTimeSecs + entry.relativeStartSecs;
        newState.setProperty (te::IDs::start,  clipStartSecs,    nullptr);
        newState.setProperty (te::IDs::length, entry.lengthSecs, nullptr);
        newState.setProperty (te::IDs::offset, entry.offsetSecs, nullptr);
        newState.removeProperty (te::IDs::bpm, nullptr);
        newState.removeProperty (te::IDs::key, nullptr);

        auto* newClip = dstTrack->insertClipWithState (newState);
        if (newClip == nullptr)
            continue;

        if (newClip->isGrouped())
        {
            const auto oldGroup = newClip->getGroupID();
            auto [it, inserted] = remappedGroups.try_emplace (oldGroup, te::EditItemID());
            if (inserted)
                it->second = edit->createNewItemID();
            newClip->setGroup (it->second);
        }

        pasted.add (newClip);

        if (followAutomation && ! entry.automation.empty() && entry.lengthSecs > 0.0)
        {
            const auto newStart = te::TimePosition::fromSeconds (clipStartSecs);
            const auto newEnd   = te::TimePosition::fromSeconds (clipStartSecs + entry.lengthSecs);
            const te::TimeRange totalWithMargin (newStart - margin, newEnd + margin);
            const te::TimeRange startWithMargin (newStart - margin, newStart + margin);
            const te::TimeRange endWithMargin   (newEnd   - margin, newEnd + margin);

            for (const auto& ac : entry.automation)
            {
                auto* dstParam = findMatchingDestParam (*dstTrack, ac.pluginName, ac.pluginOccurrence,
                                                        ac.paramID, ac.paramIndex);
                if (dstParam == nullptr)
                    continue;

                auto& dstCurve = dstParam->getCurve();
                const auto dstRange = dstCurve.getValueLimits();
                const auto mapVal = [&] (float v) -> float
                {
                    if (dstRange != ac.valueRange && ! ac.valueRange.isEmpty() && ! dstRange.isEmpty())
                    {
                        const float norm = (v - ac.valueRange.getStart()) / ac.valueRange.getLength();
                        return dstRange.getStart() + dstRange.getLength() * juce::jlimit (0.0f, 1.0f, norm);
                    }
                    return v;
                };

                const float dstStartVal = dstCurve.getValueAt (newStart - margin);
                const float dstEndVal   = dstCurve.getValueAt (newEnd   + margin);

                dstCurve.removePointsInRegion (totalWithMargin);

                for (const auto& pt : ac.points)
                    dstCurve.addPoint (newStart + te::TimeDuration::fromSeconds (pt.time.inSeconds()),
                                       mapVal (pt.value), pt.curve);

                const auto startPoints = dstCurve.getPointsInRegion (startWithMargin);
                const auto endPoints   = dstCurve.getPointsInRegion (endWithMargin);

                dstCurve.removePointsInRegion (startWithMargin);
                dstCurve.removePointsInRegion (endWithMargin);

                dstCurve.addPoint (newStart, dstStartVal, ac.startCurve);
                dstCurve.addPoint (newStart, mapVal (ac.startValue), ac.startCurve);
                for (const auto& pt : startPoints)
                    dstCurve.addPoint (newStart, pt.value, pt.curve);

                for (const auto& pt : endPoints)
                    dstCurve.addPoint (newEnd, pt.value, pt.curve);
                dstCurve.addPoint (newEnd, mapVal (ac.endValue), ac.endCurve);
                dstCurve.addPoint (newEnd, dstEndVal, ac.endCurve);

                dstCurve.removeRedundantPoints (totalWithMargin);
            }
        }
    }

    if (! pasted.isEmpty())
        broadcastChange();

    return pasted;
}

juce::Array<te::Clip*> AudioEngineManager::copyClipsInPlace (const juce::Array<te::Clip*>& clips)
{
    juce::Array<te::Clip*> copies;
    for (auto* c : clips)
    {
        c->flushStateToValueTree();
        copies.add (te::duplicateClip (*c).get());
    }
    return copies;
}

void AudioEngineManager::copyClipAutomation (te::Track& from, te::TimeRange range, te::Track& to, te::TimeDuration offset)
{
    te::TrackAutomationSection section;
    section.position = range;
    section.src = &from;
    section.dst = &to;
    te::moveAutomation ({ section }, offset, true);
}

juce::Array<te::Clip*> AudioEngineManager::duplicateClips (const juce::Array<te::Clip*>& clips)
{
    juce::Array<te::Clip*> created;
    if (edit == nullptr)
        return created;

    const auto clipTracks = te::getClipTracks (*edit);
    juce::Array<te::Clip*> valid;
    for (auto* c : clips)
        if (c != nullptr && ! isClipOnFrozenOrFreezingTrack (*this, c) && ! valid.contains (c))
            valid.add (c);

    if (valid.isEmpty())
        return created;

    std::sort (valid.begin(), valid.end(), [&clipTracks] (te::Clip* a, te::Clip* b)
    {
        const int ta = clipTracks.indexOf (a->getClipTrack());
        const int tb = clipTracks.indexOf (b->getClipTrack());
        if (ta != tb)
            return ta < tb;
        return a->getPosition().getStart() < b->getPosition().getStart();
    });

    auto minStart = valid.getFirst()->getPosition().getStart();
    auto maxEnd   = valid.getFirst()->getPosition().getEnd();
    for (auto* c : valid)
    {
        minStart = std::min (minStart, c->getPosition().getStart());
        maxEnd   = std::max (maxEnd,   c->getPosition().getEnd());
    }

    const auto span = maxEnd - minStart;
    if (span <= te::TimeDuration())
        return created;

    Aerion::UndoStep::begin (edit->getUndoManager(), "Duplicate Clips");

    juce::Array<te::TrackAutomationSection> autoSections;
    if (isAutomationFollowingClips())
    {
        for (auto* c : valid)
        {
            te::TrackAutomationSection s (*c);
            s.dst = c->getTrack();
            autoSections.add (s);
        }
    }

    for (auto* c : valid)
    {
        c->flushStateToValueTree();
        if (auto dup = te::duplicateClip (*c))
        {
            dup->setStart (c->getPosition().getStart() + span, false, true);
            created.add (dup.get());
        }
    }

    if (! autoSections.isEmpty() && ! created.isEmpty())
        te::moveAutomation (autoSections, span, true);

    if (! created.isEmpty())
        broadcastChange();

    return created;
}

//== Joining clips and capturing MIDI ==========================================
te::MidiClip* AudioEngineManager::mergeMidi (const juce::Array<te::MidiClip*>& clips)
{
    if (clips.isEmpty() || clips.getFirst()->getClipTrack() == nullptr)
        return nullptr;
    if (clips.size() == 1)
        return clips.getFirst();

    auto* track = clips.getFirst()->getClipTrack();
    auto first = clips;
    te::TrackItem::sortByTime (first);
    const auto colour = first.getFirst()->getColour();

    std::set<te::EditItemID> before;
    for (auto* c : track->getClips())
        before.insert (c->itemID);
    if (te::mergeMidiClips (clips, nullptr).failed())
        return nullptr;
    for (auto* c : track->getClips())
        if (before.count (c->itemID) == 0)
            if (auto* midi = dynamic_cast<te::MidiClip*> (c))
            {
                midi->setColour (colour);
                return midi;
            }
    return nullptr;
}

struct AudioEngineManager::ClipJoin : public MixdownExportJob::Listener,
                                      public std::enable_shared_from_this<AudioEngineManager::ClipJoin>
{
    struct Part { te::EditItemID id; juce::String looks; };
    struct Group
    {
        te::EditItemID track;
        bool audio = false;
        std::vector<Part> parts;
        te::TimeRange range;
        juce::String name;
        juce::Colour colour;
        double sampleRate = 44100.0;
        int channels = 2;
        juce::File file;
    };

    explicit ClipJoin (AudioEngineManager& o) : owner (&o) {}
    ~ClipJoin() override
    {
        if (job != nullptr)
            job->removeListener (this);
        job.reset();   // waits for it, so that it no longer writes the file
        if (! used)
            for (auto& g : groups)
                if (g.file != juce::File())
                    g.file.deleteFile();
    }

    /** Changes when an edit makes the clip sound different. */
    static juce::String looksOf (te::Clip& c)
    {
        const auto p = c.getPosition();
        juce::String s;
        s << p.getStart().inSeconds() << "/" << p.getEnd().inSeconds() << "/" << p.getOffset().inSeconds()
          << "/" << (c.isMuted() ? 1 : 0) << "/" << (c.getTrack() != nullptr ? c.getTrack()->itemID.toString() : juce::String());
        if (auto* w = dynamic_cast<te::WaveAudioClip*> (&c))
            s << "/" << w->getGainDB() << "/" << w->getPan() << "/" << w->getPitchChange() << "/" << w->getSpeedRatio() << "/" << (w->getIsReversed() ? 1 : 0)
              << "/" << w->getFadeIn().inSeconds() << "/" << w->getFadeOut().inSeconds() << "/" << w->getSourceFileReference().getFile().getFullPathName();
        return s;
    }

    void exportProgress (float) override {}
    void exportFinished (const MixdownExportJob::Result& result) override
    {
        juce::MessageManager::callAsync ([weak = weak_from_this(), result]
        {
            auto self = weak.lock();
            if (self == nullptr || self->owner == nullptr || self->owner->joining != self)
                return;
            self->job->removeListener (self.get());
            self->job.reset();
            if (! result.ok)
                self->problem = "The clips could not be joined: " + result.error;
            ++self->next;
            if (result.ok) self->owner->renderNextJoin();
            else           self->owner->finishJoin();
        });
    }

    juce::WeakReference<AudioEngineManager> owner;
    std::vector<Group> groups;
    size_t next = 0;
    std::unique_ptr<MixdownExportJob> job;
    std::function<void (const juce::Array<te::Clip*>&, const juce::String&)> done;
    juce::String problem;
    bool used = false;
};

static std::vector<juce::Array<te::Clip*>> joinableGroups (AudioEngineManager& engine, const juce::Array<te::Clip*>& clips)
{
    std::vector<juce::Array<te::Clip*>> groups;
    for (auto* c : clips)
    {
        const bool audio = dynamic_cast<te::WaveAudioClip*> (c) != nullptr;
        if (c == nullptr || c->isMuted() || c->getClipTrack() == nullptr || (! audio && dynamic_cast<te::MidiClip*> (c) == nullptr)
             || isClipOnFrozenOrFreezingTrack (engine, c))
            continue;
        auto it = std::find_if (groups.begin(), groups.end(), [&] (auto& g)
        {
            return g[0]->getClipTrack() == c->getClipTrack() && (dynamic_cast<te::WaveAudioClip*> (g[0]) != nullptr) == audio;
        });
        if (it == groups.end())   groups.push_back ({ c });
        else                      it->addIfNotAlreadyThere (c);
    }
    std::erase_if (groups, [] (auto& g) { return g.size() < 2; });
    for (auto& g : groups)
        te::TrackItem::sortByTime (g);
    return groups;
}

bool AudioEngineManager::canJoinClips (const juce::Array<te::Clip*>& clips)
{
    return edit != nullptr && joining == nullptr && ! joinableGroups (*this, clips).empty();
}

void AudioEngineManager::joinClips (const juce::Array<te::Clip*>& clips, const juce::File& folder,
                                    std::function<void (const juce::Array<te::Clip*>&, const juce::String&)> done)
{
    if (! canJoinClips (clips))
        return;

    auto join = std::make_shared<ClipJoin> (*this);
    join->done = std::move (done);
    for (auto& found : joinableGroups (*this, clips))
    {
        ClipJoin::Group g;
        auto* first = found.getFirst();
        g.track = first->getClipTrack()->itemID;
        g.audio = dynamic_cast<te::WaveAudioClip*> (first) != nullptr;
        g.name = first->getName();
        g.colour = first->getColour();
        g.range = first->getPosition().time;
        bool mono = true;
        for (auto* c : found)
        {
            g.parts.push_back ({ c->itemID, ClipJoin::looksOf (*c) });
            g.range = g.range.getUnionWith (c->getPosition().time);
            if (auto* w = dynamic_cast<te::WaveAudioClip*> (c))
            {
                const te::AudioFile source (engine, w->getOriginalFile());
                mono = mono && source.getNumChannels() == 1 && w->getPan() == 0.0f;
                g.sampleRate = juce::jmax (g.sampleRate, source.getSampleRate());
            }
        }
        g.channels = mono ? 1 : 2;
        if (g.audio)
        {
            if (soundIsUpdating && soundIsUpdating())
            {
                join->done ({}, "Aerion is still making the sound of your last pitch edits. Try again in a moment, so that the joined clip has them.");
                return;
            }
            if (! folder.createDirectory())
            {
                join->done ({}, "Aerion could not make the folder " + folder.getFullPathName() + ".");
                return;
            }
            const auto name = juce::File::createLegalFileName (g.name).trim();
            g.file = folder.getNonexistentChildFile ((name.isEmpty() ? juce::String ("Clip") : name) + " joined", ".wav", true);
            for (auto& other : join->groups)
                if (other.file == g.file)
                    g.file = folder.getChildFile (g.file.getFileNameWithoutExtension() + " " + juce::Uuid().toString().substring (0, 6) + ".wav");
        }
        join->groups.push_back (std::move (g));
    }

    joining = std::move (join);
    renderNextJoin();
}

void AudioEngineManager::renderNextJoin()
{
    auto& join = *joining;
    while (join.next < join.groups.size() && ! join.groups[join.next].audio)
        ++join.next;
    if (join.next >= join.groups.size())
        return finishJoin();

    auto& g = join.groups[join.next];
    auto* track = te::findTrackForID (*edit, g.track);
    join.job = std::make_unique<MixdownExportJob> (engine, *edit, g.file, g.range, g.sampleRate, g.channels, 0,
                                                   track != nullptr ? te::getAllTracks (*edit).indexOf (track) : -1);
    if (track == nullptr || ! join.job->isValid())
    {
        join.problem = "The clips could not be joined: " + (track == nullptr ? juce::String ("the track is gone.") : join.job->getInitError());
        join.job.reset();
        return finishJoin();
    }
    juce::Array<te::EditItemID> ids;
    for (auto& p : g.parts)
        ids.add (p.id);
    join.job->renderOnly (ids);
    join.job->useFloatSamples();
    join.job->addListener (&join);
    join.job->start();
}

void AudioEngineManager::finishJoin()
{
    const auto join = std::exchange (joining, nullptr);

    // Someone may have edited the clips meanwhile.
    for (auto& g : join->groups)
        for (auto& p : g.parts)
            if (auto* c = te::findClipForID (*edit, p.id); join->problem.isEmpty() && (c == nullptr || ClipJoin::looksOf (*c) != p.looks))
                join->problem = "The clips were changed while Aerion joined them, so they are left as they are. Join them again.";
    for (auto& g : join->groups)
        if (g.audio && join->problem.isEmpty() && ! te::AudioFile (engine, g.file).isValid())
            join->problem = "Aerion could not write " + g.file.getFullPathName() + ".";

    juce::Array<te::Clip*> made;
    if (join->problem.isEmpty())
    {
        Aerion::UndoStep::begin (edit->getUndoManager(), "Join Clips");
        const Aerion::UndoStep::Hold oneStep;
        for (auto& g : join->groups)
        {
            auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, g.track));
            juce::Array<te::Clip*> old;
            juce::Array<te::MidiClip*> midi;
            for (auto& p : g.parts)
            {
                old.add (te::findClipForID (*edit, p.id));
                if (auto* m = dynamic_cast<te::MidiClip*> (old.getLast()))
                    midi.add (m);
            }
            if (! g.audio)
            {
                if (auto* m = mergeMidi (midi))
                    made.add (m);
            }
            else if (auto* w = track != nullptr ? insertAudioClipOnTrack (track, g.file, g.range.getStart().inSeconds()) : nullptr)
            {
                w->setName (g.name);
                w->setColour (g.colour);
                w->setLength (juce::jmin (w->getPosition().getLength(), g.range.getLength()), true);
                w->setFadeIn ({});    // the file has the clips' own fades
                w->setFadeOut ({});
                for (auto* c : old)
                    c->removeFromParent();
                made.add (w);
                join->used = true;
            }
        }
        if (made.isEmpty())
            join->problem = "The clips could not be joined.";
        broadcastChange();
    }

    if (join->done)
        join->done (made, join->problem);
}

std::shared_ptr<te::MidiInputDevice> AudioEngineManager::findAllMidiInput() const
{
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (auto* v = dynamic_cast<te::VirtualMidiInputDevice*> (d.get()); v != nullptr && v->useAllInputs)
            return d;
    return {};
}

void AudioEngineManager::playKey (te::Track* selected, int note, float velocity)
{
    if (edit == nullptr || heldKeys.contains (note))
        return;

    edit->getTransport().ensureContextAllocated();
    const auto input = findAllMidiInput();   // Tracktion's own, always there: no track's choice of input moves
    bool heard = false;
    if (input != nullptr)
    {
        if (! input->isEnabled())
            input->setEnabled (true);
        for (auto* in : edit->getAllInputDevices())
            if (&in->getInputDevice() == input.get())
                for (auto id : in->getTargets())
                    heard = heard || in->isRecordingEnabled (id);
        input->handleIncomingMidiMessage (juce::MidiMessage::noteOn (1, note, velocity), te::MPESourceID());
    }
    auto* track = heard ? nullptr : dynamic_cast<te::AudioTrack*> (selected);
    if (track != nullptr)
        track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, note, velocity), te::MPESourceID());
    heldKeys.emplace (note, te::SafeSelectable<te::AudioTrack> (track));
}

std::bitset<128> AudioEngineManager::getPlayedNotes() const
{
    std::bitset<128> notes;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (auto* in = dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()); in != nullptr && in->isEnabled())
            for (int n = 0; n < 128; ++n)
                if (in->keyboardState.isNoteOnForChannels (0xffff, n)) notes.set ((size_t) n);
    for (auto& [note, track] : heldKeys)
        if (juce::isPositiveAndBelow (note, 128)) notes.set ((size_t) note);
    return notes;
}

void AudioEngineManager::setKeyboardTouch (Aerion::KeyboardTouch touch)
{
    static_cast<AerionEngineBehaviour&> (engine.getEngineBehaviour()).touch = touch;
    if (auto* s = appProperties.getUserSettings()) s->setValue ("keyboardTouch", (int) touch);
}

Aerion::KeyboardTouch AudioEngineManager::getKeyboardTouch() const
{
    return static_cast<AerionEngineBehaviour&> (engine.getEngineBehaviour()).touch;
}

void AudioEngineManager::setKeyGuide (bool on)
{
    keyGuide = on;
    if (auto* s = appProperties.getUserSettings()) s->setValue ("keyGuide", on);
}

void AudioEngineManager::releaseKey (int note)
{
    const auto held = heldKeys.find (note);
    if (held == heldKeys.end())
        return;
    auto* track = held->second.get();
    heldKeys.erase (held);
    if (const auto input = findAllMidiInput())
        input->handleIncomingMidiMessage (juce::MidiMessage::noteOff (1, note), te::MPESourceID());
    if (track != nullptr)
        track->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, note), te::MPESourceID());
}

juce::String AudioEngineManager::captureMidi (te::Track* preferred, juce::Array<te::Clip*>& captured)
{
    captured.clear();
    if (edit == nullptr)
        return {};
    if (isRecording())
        return "Aerion is recording, so your notes are being kept already.";

    auto usable = [this] (te::Track* t)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (t);
        return at != nullptr && ! isTrackFrozen (at) && ! isTrackFreezing (at) ? at : nullptr;
    };
    te::AudioTrack* track = isTrackArmed (preferred) ? usable (preferred) : nullptr;
    for (const bool midiOnly : { true, false })
        for (auto* t : te::getAudioTracks (*edit))
            if (track == nullptr && isTrackArmed (t) && (! midiOnly || (bool) t->state.getProperty (IDs::isMidiTrack, false)))
                track = usable (t);
    if (track == nullptr)
        track = usable (preferred);
    if (track == nullptr)
        return "Select the track that the notes should go to. It must not be frozen.";

    auto& transport = edit->getTransport();
    transport.ensureContextAllocated();
    const bool playing = isPlaying();
    // Stopped: from the transport. Without an audio device the playback itself stays at 0.
    const double playhead = playing ? getTransportPosition() : transport.getPosition().inSeconds();
    const auto sincePlaying = juce::Time::getMillisecondCounter() - lastPlayingAt;
    const bool justPlayed = lastPlayingAt != 0 && sincePlaying < 19000;   // Tracktion looks back 20 s

    Aerion::UndoStep::begin (edit->getUndoManager(), "Capture MIDI");
    const Aerion::UndoStep::Hold oneStep;

    juce::Array<te::MidiClip*> clips;
    const int preferredInput = getTrackMidiInputDeviceIdx (track);
    int index = -1;
    for (auto* in : edit->getAllInputDevices())
    {
        if (! isMidiInputType (in->getInputDevice().getDeviceType()))
            continue;
        ++index;
        if (preferredInput >= 0 && index != preferredInput)
            continue;

        // An input gives its notes to the tracks it feeds: for a moment, that is this one.
        std::vector<std::pair<te::EditItemID, bool>> fed;
        for (auto id : in->getTargets())
            fed.push_back ({ id, in->isRecordingEnabled (id) });
        const bool move = fed.size() != 1 || fed[0].first != track->itemID;
        if (move && ! in->setTarget (track->itemID, true, nullptr))
            continue;

        te::InputDevice::setRetrospectiveLock (engine, { in }, true);
        for (auto* c : in->applyRetrospectiveRecord (false))
            if (auto* m = dynamic_cast<te::MidiClip*> (c))
                clips.add (m);
        te::InputDevice::setRetrospectiveLock (engine, { in }, false);

        if (move)
        {
            [[maybe_unused]] auto gone = in->removeTarget (track->itemID, nullptr);
            for (auto& [id, enabled] : fed)
            {
                [[maybe_unused]] auto back = in->setTarget (id, false, nullptr);
                in->setRecordingEnabled (id, enabled);
            }
        }
    }

    // Nothing but a pedal or a wheel is no take; the same notes through two inputs are one.
    auto notesOf = [] (te::MidiClip& m)
    {
        juce::Array<std::pair<int, double>> notes;
        for (auto* n : m.getSequence().getNotes())
            notes.add ({ n->getNoteNumber(), n->getEditStartTime (m).inSeconds() });
        return notes;
    };
    for (int i = clips.size(); --i >= 0;)
    {
        const auto mine = notesOf (*clips[i]);
        bool drop = mine.isEmpty();
        for (int k = 0; k < i && ! drop; ++k)
        {
            const auto other = notesOf (*clips[k]);
            drop = other.size() == mine.size();
            for (int n = 0; n < mine.size() && drop; ++n)
                drop = mine[n].first == other[n].first && std::abs (mine[n].second - other[n].second) < 0.03;
        }
        if (drop)
            clips.removeAndReturn (i)->removeFromParent();
    }
    if (clips.isEmpty())
        return "No notes were played in the last 30 seconds.";

    auto* clip = mergeMidi (clips);
    if (clip == nullptr)
        return "The notes could not be turned into a clip.";

    double first = 1.0e10, last = 0.0;
    for (auto* n : clip->getSequence().getNotes())
    {
        first = juce::jmin (first, n->getEditStartTime (*clip).inSeconds());
        last  = juce::jmax (last,  n->getEditEndTime (*clip).inSeconds());
    }
    auto at = [] (double seconds) { return te::TimePosition::fromSeconds (seconds); };
    if (! playing && (! justPlayed || first >= lastPlayingPosition))
    {
        clip->setStart (at (first), true, false);
        clip->setStart (at (playhead), false, true);
        last += playhead - first;
    }
    // To the end of the beat in which the last note ends.
    auto& tempo = edit->tempoSequence;
    const auto end = tempo.toTime (te::BeatPosition::fromBeats (std::ceil (tempo.toBeats (at (last)).inBeats() - 1.0e-3)));
    clip->setEnd (juce::jmax (end, clip->getPosition().getStart() + te::TimeDuration::fromSeconds (0.05)), true);

    lastPlayingAt = 0;
    captured.add (clip);
    broadcastChange();
    return {};
}

void AudioEngineManager::forgetThumbnail (const te::Clip& clip)   { thumbnails.erase (clip.itemID.getRawID()); }

te::SmartThumbnail& AudioEngineManager::getThumbnailForClip (te::WaveAudioClip& clip, juce::Component& comp)
{
    auto it = thumbnails.find (clip.itemID.getRawID());
    if (it != thumbnails.end())
        return *it->second;

    // Always the original file: a reversed clip plays a rendered copy, and the
    // Timeline mirrors the original instead (it exists before the render does).
    auto thumb = std::make_unique<te::SmartThumbnail> (engine, te::AudioFile (engine, clip.getOriginalFile()), comp, edit.get());
    auto& ref = *thumb;
    thumbnails[clip.itemID.getRawID()] = std::move (thumb);
    return ref;
}

bool AudioEngineManager::isTrackFrozen (te::AudioTrack* track) const
{
    if (track == nullptr) return false;
    return (bool) track->state.getProperty(IDs::frozen, false);
}

bool AudioEngineManager::isTrackFreezing (te::Track* track) const
{
    if (track == nullptr)
        return false;

    const auto id = track->itemID.toString();
    return freezingTracks.contains (id) && freezingTracks[id];
}

struct FreezeListener : public MixdownExportJob::Listener {
    juce::WeakReference<AudioEngineManager> owner;
    juce::String        trackId;
    juce::ValueTree     preFreeze;
    juce::File          destFile;
    double              insertAt;
    uint64_t            generation;

    FreezeListener(AudioEngineManager* o, juce::String id, juce::ValueTree state, juce::File f, double at, uint64_t gen)
        : owner(o), trackId(std::move(id)), preFreeze(std::move(state)), destFile(f), insertAt(at), generation(gen) {}

    void exportProgress(float) override {}

    void exportFinished(const MixdownExportJob::Result& result) override {
        auto ownerRef = owner;
        auto id = trackId;
        auto state = preFreeze;
        auto file = destFile;
        auto at = insertAt;
        auto gen = generation;

        juce::MessageManager::callAsync([ownerRef, id, state, file, at, gen, result]() mutable {
            if (ownerRef == nullptr)
                return;

            auto active = ownerRef->activeFreezeJobs.find (id);
            if (active == ownerRef->activeFreezeJobs.end() || ownerRef->editGeneration != gen)
                return;

            if (auto listener = ownerRef->activeFreezeListeners.find (id);
                listener != ownerRef->activeFreezeListeners.end())
            {
                active->second->removeListener (listener->second);
                delete listener->second;
                ownerRef->activeFreezeListeners.erase (listener);
            }

            ownerRef->activeFreezeJobs.erase (active);
            ownerRef->freezingTracks.remove (id);

            if (! result.ok)
            {
                ownerRef->broadcastStatusChange();
                return;
            }

            auto* track = dynamic_cast<te::AudioTrack*> (ownerRef->findTrackById (id));
            if (track == nullptr)
            {
                ownerRef->broadcastStatusChange();
                return;
            }

            auto oldPreFreeze = track->state.getChildWithName(IDs::preFreeze);
            if (oldPreFreeze.isValid())
                track->state.removeChild(oldPreFreeze, nullptr);
            track->state.addChild(state, -1, nullptr);

            auto clips = track->getClips();
            for (auto* c : clips)
                c->removeFromParent();

            ownerRef->insertAudioClipOnTrack(track, result.outputFile, at);

            for (auto* p : track->getAllPlugins())
                if (dynamic_cast<te::ExternalPlugin*>(p))
                    p->setEnabled(false);

            track->state.setProperty(IDs::frozen, true, nullptr);
            track->state.setProperty(IDs::freezeFile, file.getFullPathName(), nullptr);
            ownerRef->broadcastChange();
        });
    }
};

void AudioEngineManager::freezeTrack (te::AudioTrack* track)
{
    if (track == nullptr || isTrackFrozen(track)) return;
    if (soundIsUpdating && soundIsUpdating())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Freeze Track",
            "Aerion is still making the sound of your last pitch edits. Try again in a moment, so that the frozen track has them.");
        return;
    }

    const auto trackId = track->itemID.toString();
    if (freezingTracks.contains (trackId) && freezingTracks[trackId])
        return;

    auto clips = track->getClips();
    if (clips.isEmpty()) return;

    // Calculate time range encompassing all clips
    auto totalRange = track->getTotalRange();
    double rangeStart = totalRange.getStart().inSeconds();
    double rangeEnd = totalRange.getEnd().inSeconds();

    if (rangeEnd <= rangeStart) return;

    // Serialize pre-freeze clip state. The clip ValueTree is the source of truth
    // (trim, offset, fades, MIDI notes). Numeric fields remain so snapshots
    // written before that copy existed can still be restored.
    juce::ValueTree preFreeze(IDs::preFreeze);
    for (auto* clip : clips) {
        juce::ValueTree cs("ClipState");
        cs.appendChild (clip->state.createCopy(), nullptr);

        if (auto* wc = dynamic_cast<te::WaveAudioClip*>(clip)) {
            cs.setProperty("file", wc->getSourceFileReference().getFile().getFullPathName(), nullptr);
            cs.setProperty(IDs::preFreezeClipType, "audio", nullptr);
            cs.setProperty("offset", wc->getPosition().getOffset().inSeconds(), nullptr);
            cs.setProperty("fadeIn", wc->getFadeIn().inSeconds(), nullptr);
            cs.setProperty("fadeOut", wc->getFadeOut().inSeconds(), nullptr);
        } else if (dynamic_cast<te::MidiClip*>(clip) != nullptr) {
            cs.setProperty(IDs::preFreezeClipType, "midi", nullptr);
        }
        cs.setProperty("startBeat", clip->getStartBeat().inBeats(), nullptr);
        cs.setProperty("endBeat", clip->getEndBeat().inBeats(), nullptr);
        preFreeze.addChild(cs, -1, nullptr);
    }

    // Build destination WAV path
    auto freezeDir = engine.getPropertyStorage().getAppPrefsFolder().getChildFile("Recovery");
    if (!freezeDir.createDirectory().wasOk()) return;

    auto destFile = freezeDir.getChildFile("freeze_" + track->itemID.toString() + ".wav");

    // Kick off async render via MixdownExportJob
    int trackIdx = te::getAllTracks(*edit).indexOf(track);
    auto range = te::TimeRange(te::TimePosition::fromSeconds(rangeStart),
                               te::TimePosition::fromSeconds(rangeEnd));

    auto job = std::make_shared<MixdownExportJob>(
        engine, *edit, destFile, range,
        44100.0, 2, 500 /*tailMs*/, trackIdx);

    if (!job->isValid()) return;

    freezingTracks.set (trackId, true);
    broadcastChange();

    auto* listener = new FreezeListener(this, trackId, preFreeze, destFile, rangeStart, editGeneration);
    job->addListener(listener);
    activeFreezeJobs[trackId] = job;
    activeFreezeListeners[trackId] = listener;
    job->start();
}

namespace
{
    juce::ValueTree savedClipStateFrom (const juce::ValueTree& clipSnapshot)
    {
        for (int i = 0; i < clipSnapshot.getNumChildren(); ++i)
        {
            auto child = clipSnapshot.getChild (i);
            if (te::Clip::isClipState (child))
                return child;
        }

        return {};
    }

    void restorePreFreezeClip (AudioEngineManager& owner, te::AudioTrack& track, const juce::ValueTree& cs)
    {
        const double startBeat = cs.getProperty ("startBeat", 0.0);
        const double endBeat   = cs.getProperty ("endBeat", startBeat);
        auto& ts = owner.getEdit().tempoSequence;
        const auto startTime = ts.beatsToTime (te::BeatPosition::fromBeats (startBeat));
        const auto endTime   = ts.beatsToTime (te::BeatPosition::fromBeats (endBeat));

        // A detached copy: insertClipWithState rejects a node that already has a parent.
        if (auto saved = savedClipStateFrom (cs); saved.isValid())
        {
            if (auto* restored = track.insertClipWithState (saved.createCopy()))
            {
                // Musical position comes from the snapshot. keepLength retains the
                // trimmed duration; preserveSync left false so the source offset stays.
                restored->setStart (startTime, false, true);
                return;
            }
        }

        const auto clipType = cs.getProperty (IDs::preFreezeClipType, "audio").toString();
        if (clipType == "midi")
            return;

        const auto file = juce::File (cs.getProperty ("file").toString());
        if (! file.existsAsFile())
            return;

        auto* restored = owner.insertAudioClipOnTrack (&track, file, startTime.inSeconds());
        if (restored == nullptr)
            return;

        const double lengthSecs = juce::jmax (0.01, (endTime - startTime).inSeconds());
        restored->setLength (te::TimeDuration::fromSeconds (lengthSecs), true);

        if (cs.hasProperty ("offset"))
            restored->setOffset (te::TimeDuration::fromSeconds ((double) cs.getProperty ("offset")));

        if (auto* wave = dynamic_cast<te::WaveAudioClip*> (restored))
        {
            if (cs.hasProperty ("fadeIn"))
                wave->setFadeIn (te::TimeDuration::fromSeconds ((double) cs.getProperty ("fadeIn")));
            if (cs.hasProperty ("fadeOut"))
                wave->setFadeOut (te::TimeDuration::fromSeconds ((double) cs.getProperty ("fadeOut")));
        }
    }
}

void AudioEngineManager::unfreezeTrack (te::AudioTrack* track)
{
    if (track == nullptr || !isTrackFrozen(track)) return;

    auto preFreeze = track->state.getChildWithName(IDs::preFreeze);
    if (!preFreeze.isValid()) return;

    // Remove the frozen WAV clip
    auto clips = track->getClips();
    for (auto* c : clips)
        c->removeFromParent();

    // The public insert path rejects frozen tracks; unfreeze is the controlled
    // transition back to editable source clips.
    track->state.setProperty(IDs::frozen, false, nullptr);
    fixPluginOrder (track);   // loading left it as it was frozen

    // Re-insert original clips from preFreeze state
    for (int i = 0; i < preFreeze.getNumChildren(); ++i)
        restorePreFreezeClip (*this, *track, preFreeze.getChild (i));

    // Re-enable ExternalPlugins
    for (auto* p : track->getAllPlugins())
        if (dynamic_cast<te::ExternalPlugin*>(p))
            p->setEnabled(true);

    // Delete the freeze WAV file
    juce::File freezeFile(track->state.getProperty(IDs::freezeFile).toString());
    if (freezeFile.existsAsFile())
        freezeFile.deleteFile();

    // Clear frozen state
    track->state.setProperty(IDs::freezeFile, "", nullptr);
    track->state.removeChild(preFreeze, nullptr);

    broadcastChange();
}

void AudioEngineManager::createNewProject()
{
    cancelActiveFreezeJobs();
    releaseEditResources();
    setupInitialEdit();
    applyDefaultMidiMappings (nullptr);
    ++editGeneration;
    projectId = juce::Uuid().toString();
    projectIdSaved = false;
    armedTracks.clear();
    inputDeviceMap.clear();
    midiInputDeviceMap.clear();
    monitorModeMap.clear();
    punchEnabled = false;
    syncFolderRouting();
    broadcastStatusChange();
    edit->getUndoManager().clearUndoHistory();   // setting it up is not an edit to undo
}

void AudioEngineManager::cancelActiveFreezeJobs()
{
    for (auto& jobEntry : activeFreezeJobs)
    {
        if (auto listener = activeFreezeListeners.find (jobEntry.first);
            listener != activeFreezeListeners.end())
        {
            if (jobEntry.second != nullptr)
                jobEntry.second->removeListener (listener->second);
            delete listener->second;
        }
    }

    activeFreezeListeners.clear();
    activeFreezeJobs.clear();
    freezingTracks.clear();
    joining.reset();
}

bool AudioEngineManager::hasCrashRecovery() const
{
    return hadCrash;
}

juce::File AudioEngineManager::getRecoveryFile() const
{
    return engine.getPropertyStorage().getAppPrefsFolder()
                .getChildFile("Recovery")
                .getChildFile("autosave.aerion");
}

void AudioEngineManager::autoSave (ProjectData* pd)
{
    if (edit == nullptr || autoSaver.getNumJobs() > 0)   // the one before is still being written
        return;

    // Only the copy is made here. Turning it into text and writing it takes far
    // longer, and has a thread of its own.
    std::shared_ptr<juce::XmlElement> root = createProjectXml (pd);
    autoSaver.addJob ([this, root, state = edit->state.createCopy(), file = getRecoveryFile()]
    {
        if (auto editXml = state.createXml())
            root->addChildElement (editXml.release());

        const auto text = root->toString();
        const auto hash = text.hashCode64();
        if (hash == autoSavedHash && file.existsAsFile())
            return;

        // Through a file beside it, so the last good copy survives a crash while writing.
        file.getParentDirectory().createDirectory();
        if (file.replaceWithText (text))
            autoSavedHash = hash;
        else
            juce::Logger::writeToLog ("Auto-save: could not write " + file.getFullPathName());
    });
}

bool AudioEngineManager::finishAutoSave (int waitMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) waitMs;
    while (autoSaver.getNumJobs() > 0 && juce::Time::getMillisecondCounter() < until)
        juce::Thread::sleep (2);
    return autoSaver.getNumJobs() == 0;
}

int AudioEngineManager::getAutoSaveIntervalMins() const
{
    // Use const_cast since getUserSettings() is non-const but we only read from it
    auto* s = const_cast<AudioEngineManager*>(this)->appProperties.getUserSettings();
    return s ? s->getIntValue("autoSaveIntervalMins", 5) : 5;
}

void AudioEngineManager::setAutoSaveIntervalMins (int mins)
{
    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue("autoSaveIntervalMins", mins);
        s->saveIfNeeded();
    }
}

juce::File AudioEngineManager::getMediaFolderFor (const juce::File& projectFile)
{
    return projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Files");
}

juce::File AudioEngineManager::getUnsavedMediaFolder() const
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Imported");
}

void AudioEngineManager::tidyUnsavedMedia (const juce::File& folder)
{
    // Saving a project copies what it uses out of here, so only a session that
    // was never saved can still need a file, and its recovery copy is recent.
    const auto old = juce::Time::getCurrentTime() - juce::RelativeTime::days (30);
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false))
        if (f.getCreationTime() < old)
            f.deleteFile();
}

juce::StringArray AudioEngineManager::copyMediaInto (const juce::File& folder, const std::function<bool (const juce::File&)>& wanted)
{
    juce::StringArray skipped;
    std::map<juce::String, juce::File> copies;   // a file used twice is copied once

    // The copy, or no file when there is none.
    auto copyOf = [&] (const juce::File& source)
    {
        auto& copy = copies[source.getFullPathName()];
        if (copy == juce::File() && source.existsAsFile() && folder.createDirectory().wasOk())
        {
            // Never over a file that is there: it may be another sound with the same name.
            const auto target = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);
            if (source.copyFileTo (target))
            {
               #if JUCE_LINUX   // JUCE's copy is as new as now there, and what was made from the file would be made again
                target.setLastModificationTime (source.getLastModificationTime());
               #endif
                copy = target;
            }
            else                            target.deleteFile();
        }
        if (copy == juce::File())
            skipped.addIfNotAlreadyThere (source.getFullPathName());
        return copy;
    };

    for (auto* track : te::getAudioTracks (*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
            {
                const auto source = wave->getSourceFileReference().getFile();

                // The recording under pitch edits, or they could not be changed any more.
                if (const auto recording = Aerion::AI::ClipPitch::recordingOf (*wave);
                    recording != source && recording.existsAsFile() && wanted (recording))
                    if (const auto copy = copyOf (recording); copy != juce::File())
                        Aerion::AI::ClipPitch::setRecording (*wave, copy);

                if (source != juce::File() && wanted (source))
                    if (const auto copy = copyOf (source); copy != juce::File())
                        wave->getSourceFileReference().setToDirectFileReference (copy, false);
            }

    // The sounds in Aerion's own plugins: samples, drum pads, a cabinet.
    for (auto* plugin : te::getAllPlugins (*edit, true))
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (plugin);
        auto* device = external != nullptr ? dynamic_cast<Devices::Device*> (external->getAudioPluginInstance()) : nullptr;
        for (int slot = 0; device != nullptr && slot < device->getNumMediaSlots(); ++slot)
            if (const auto source = device->getMediaFile (slot); source != juce::File() && wanted (source))
                if (const auto copy = copyOf (source); copy != juce::File())
                    device->setMediaFile (copy, slot);
    }
    return skipped;
}

juce::StringArray AudioEngineManager::collectAndSave (const juce::File& projectFile, class ProjectData* projectData)
{
    juce::StringArray skipped;
    if (edit == nullptr || !projectFile.hasFileExtension ("aerion")) return skipped;

    // Create "<ProjectName> Files/" folder beside the .aerion file
    const auto mediaFolder = getMediaFolderFor (projectFile);
    if (!mediaFolder.createDirectory().wasOk())
        return skipped;

    skipped = copyMediaInto (mediaFolder, [&] (const juce::File& f) { return f.getParentDirectory() != mediaFolder; });

    // Save the project with updated paths
    saveProject (projectFile, projectData);
    thumbnails.clear();
    broadcastStatusChange();

    return skipped;
}

void AudioEngineManager::clearRecentProjects()
{
    recentProjects = juce::RecentlyOpenedFilesList();
    if (auto* s = appProperties.getUserSettings())
    {
        s->setValue ("recentProjects", juce::String());
        s->saveIfNeeded();
    }
}

bool AudioEngineManager::hasUnsavedEdits() const
{
    return edit != nullptr && edit->hasChangedSinceSaved();
}

void AudioEngineManager::markEditSaved()
{
    // resetChangedStatus() flushes pending undo notifications first, so edits
    // made just before this call cannot re-mark the Edit afterwards.
    if (edit != nullptr)
        edit->resetChangedStatus();
}

void AudioEngineManager::broadcastStatusChange()
{
    listeners.call ([] (Listener& l) { l.engineStatusChanged(); });
}

void AudioEngineManager::broadcastChange()
{
    assignMissingTrackColours();   // whatever just added tracks
    listeners.call ([] (Listener& l) { l.editStateChanged(); });
}

void AudioEngineManager::notifyScanFinished (bool finishedNormally)
{
    scanInFlight.store (false);

    if (finishedNormally)
        if (auto* s = appProperties.getUserSettings())
        {
            s->setValue ("pluginScanCompleted", true);
            s->saveIfNeeded();
        }

    broadcastStatusChange();

    if (onScanFinished)
        onScanFinished();
}

bool AudioEngineManager::shouldRunStartupScan()
{
    auto cacheFile = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Plugins.xml");
    if (! cacheFile.existsAsFile())
        return true; // First run.

    // On by default: the scan runs in the background and only loads plugin
    // files that are new or changed since the last scan, so it doesn't slow startup.
    if (auto* settings = appProperties.getUserSettings())
        return settings->getBoolValue ("pluginScanOnStartup", true);

    return true;
}

bool AudioEngineManager::stopScanThread (int waitMs)
{
    if (scanThread == nullptr)
        return true;

    // A scan that waits on its scanner child process sees this within about
    // 10 ms (Tracktion's CustomScanner polls shouldExit()).
    scanThread->signalThreadShouldExit();

    if (! scanThread->stopThread (waitMs))
    {
        // Still busy, perhaps waiting for a scanner child that is stuck in a
        // plugin: end the child, which also lets the thread stop.
        juce::Logger::writeToLog ("Plugin scan: still running after " + juce::String (waitMs)
                                  + " ms; ending the scanner process");
        ScannerProcesses::endChildren();

        if (! scanThread->stopThread (kScanStopAfterKillMs))
            return false;   // not destroyed: its destructor would wait for it
    }

    scanThread.reset();
    return true;
}


namespace
{
   #if JUCE_WINDOWS
    /** Program Files folders from env (avoids trusting huge default search trees). */
    static juce::File windowsProgramFilesNative()
    {
        auto s64 = juce::SystemStats::getEnvironmentVariable ("ProgramW6432", {});
        if (! s64.isEmpty()) return juce::File (s64);
        return juce::File (juce::SystemStats::getEnvironmentVariable ("ProgramFiles", {}));
    }

    static juce::File windowsProgramFilesX86()
    {
        return juce::File (juce::SystemStats::getEnvironmentVariable ("ProgramFiles(x86)", {}));
    }

    static void addExistingDirPath (juce::FileSearchPath& out, const juce::File& dir)
    {
        if (dir.isDirectory())
            out.add (dir);
    }

    static juce::String trimPathSeparators (juce::String s)
    {
        while (s.endsWithChar ('\\') || s.endsWithChar ('/'))
            s = s.dropLastCharacters (1);
        return s.trimEnd();
    }

    static bool mentionsTypicalWindowsPluginSubtree (const juce::String& full)
    {
        return full.containsIgnoreCase ("VST3") || full.containsIgnoreCase ("VST")
               || full.containsIgnoreCase ("VstPlugins") || full.containsIgnoreCase ("CLAP")
               || full.containsIgnoreCase ("LV2") || full.containsIgnoreCase ("Plug-Ins")
               || full.containsIgnoreCase ("PlugIns");
    }

    /** JUCE/VST installers sometimes register huge search roots; recursive+VST probing is then enormous. */
    static bool windowsSearchRootLikelyTooBroad (const juce::File& dir)
    {
        if (! dir.isDirectory())
            return true;

        auto full = trimPathSeparators (dir.getFullPathName());
        if (full.isEmpty())
            return true;

        // Bare drive roots — never crawl from here recursively.
        {
            auto s = trimPathSeparators (dir.getFullPathName());
            if (s.length() >= 2 && s[1] == ':')
            {
                auto rest = trimPathSeparators (s.substring (2).replaceCharacter ('/', '\\'));
                if (rest.isEmpty())
                    return true;
            }
        }

        const auto pf64 = windowsProgramFilesNative();
        const auto pf86 = windowsProgramFilesX86();

        auto sameDir = [](const juce::File& a, const juce::File& b)
        {
            return a.exists() && b.exists()
                   && trimPathSeparators (a.getFullPathName()).equalsIgnoreCase (
                       trimPathSeparators (b.getFullPathName()));
        };

        if (pf64.exists() && sameDir (dir, pf64)) return true;
        if (pf86.exists() && sameDir (dir, pf86)) return true;

        if (pf64.exists() && dir.isAChildOf (pf64))
            return ! mentionsTypicalWindowsPluginSubtree (full);

        if (pf86.exists() && dir.isAChildOf (pf86))
            return ! mentionsTypicalWindowsPluginSubtree (full);

        if (full.endsWithIgnoreCase ("\\Users"))
            return true;

        return false;
    }

    /** For VST2/VST3 we only crawl standard installer locations plus any user-local VST3 folder Windows uses now. */
    static juce::FileSearchPath windowsStandardHostFormatPaths (const juce::String& formatName)
    {
        juce::FileSearchPath path;

        const auto pf64 = windowsProgramFilesNative();
        const auto pf86 = windowsProgramFilesX86();

        auto addPfChild = [&](const juce::String& leaf)
        {
            if (pf64.exists()) addExistingDirPath (path, pf64.getChildFile (leaf));
            if (pf86.exists()) addExistingDirPath (path, pf86.getChildFile (leaf));
        };

        if (formatName == "VST3")
        {
            addPfChild ("Common Files/VST3");

            if (auto local = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {}); local.isNotEmpty())
                addExistingDirPath (path, juce::File (local).getChildFile ("Programs/Common/VST3"));

            addExistingDirPath (path,
                                juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                    .getChildFile ("Programs/Common/VST3"));

            // Legacy hard-coded fallbacks still seen in broken installers.
            addExistingDirPath (path, juce::File ("C:\\Program Files\\Common Files\\VST3"));
            addExistingDirPath (path, juce::File ("C:\\Program Files (x86)\\Common Files\\VST3"));
        }

        if (formatName == "VST")
        {
            addPfChild ("VSTPlugins");
            addPfChild ("Steinberg/VstPlugins");
            addExistingDirPath (path, juce::File ("C:\\VSTPlugins"));
            addExistingDirPath (path, juce::File ("D:\\VSTPlugins"));
            addExistingDirPath (path, juce::File ("C:\\Program Files\\VSTPlugins"));
            addExistingDirPath (path, juce::File ("C:\\Program Files\\Steinberg\\VstPlugins"));
            addExistingDirPath (path, juce::File ("C:\\Program Files (x86)\\VSTPlugins"));
            addExistingDirPath (path, juce::File ("C:\\Program Files (x86)\\Steinberg\\VstPlugins"));
        }

        if (formatName == "CLAP")
            addPfChild ("Common Files/CLAP");

        if (formatName == "LV2")
            addPfChild ("Common Files/LV2");

        return path;
    }

    static juce::FileSearchPath sanitizedWindowsFallbackPaths (juce::FileSearchPath raw)
    {
        juce::FileSearchPath out;
        for (int pi = 0; pi < raw.getNumPaths(); ++pi)
        {
            auto d = raw[pi];

            juce::String full = trimPathSeparators (d.getFullPathName());

            auto pf64_norm = trimPathSeparators (windowsProgramFilesNative().getFullPathName());
            auto pf86_norm = trimPathSeparators (windowsProgramFilesX86().getFullPathName());

            if (full.equalsIgnoreCase (pf64_norm) || full.equalsIgnoreCase (pf86_norm))
                continue;

            if (windowsSearchRootLikelyTooBroad (d))
                continue;

            addExistingDirPath (out, d);
        }

        return out;
    }

   #endif // JUCE_WINDOWS

    struct PluginScanThread : public juce::Thread
    {
        PluginScanThread (AudioEngineManager& m, juce::File f)
            : Thread ("PluginScanner"), owner (m), weakOwner (&m), cache (f) {}

        void run() override
        {
            const auto scanStartMs = juce::Time::getMillisecondCounterHiRes();
            auto& fm   = owner.getEngine().getPluginManager().pluginFormatManager;
            auto& list = owner.getEngine().getPluginManager().knownPluginList;

            constexpr int scanProgressThrottleMs = 140;
            int64 lastProgressMs = juce::Time::currentTimeMillis() - scanProgressThrottleMs;

            for (int fi = 0; fi < fm.getNumFormats(); ++fi)
            {
                if (threadShouldExit()) break;

                auto* format = fm.getFormat (fi);
                if (format == nullptr || format->getName() == Devices::kFormatName) continue;   // ours are built in

                const auto formatName = format->getName();
                juce::FileSearchPath path;

               #if JUCE_WINDOWS
                // Known host formats live in predictable folders — avoid blindly merging JUCE's defaults
                // (those can recurse over entire PF / roaming trees on some setups).
                if (formatName == "VST3" || formatName == "VST" || formatName == "LV2"
                    || formatName == "CLAP")
                    path = windowsStandardHostFormatPaths (formatName);

                if (path.getNumPaths() == 0)
                    path = sanitizedWindowsFallbackPaths (format->getDefaultLocationsToSearch());
               #else
                path = format->getDefaultLocationsToSearch();
               #endif

                // Its note of the plugin being tried has a file of its own: the
                // scanner takes every line in it for a plugin that crashed.
                juce::PluginDirectoryScanner scanner (list, *format, {}, /*recursive=*/ true, cache.getSiblingFile ("PluginBeingScanned.txt"));

                // The Aetheris Suite's VST3 versions are for other programs: Aerion
                // has these plugins built in, and would list them twice.
                path.removeRedundantPaths();
                auto files = format->searchPathsForPlugins (path, true, false);
                for (int i = files.size(); --i >= 0;)
                    if (juce::File::isAbsolutePath (files[i]) && juce::File (files[i]).getParentDirectory().getFileName() == "Aetheris Suite")
                        files.remove (i);
                scanner.setFilesOrIdentifiersToScan (files);
                juce::String pluginName;

                while (! threadShouldExit() && scanner.scanNextFile (true, pluginName))
                {
                    for (auto& failed : scanner.getFailedFiles())
                    {
                        if (failedFiles.contains (failed))
                            continue;

                        failedFiles.add (failed);
                        juce::Logger::writeToLog ("Plugin scan: skipped " + failed
                                                  + " (it crashed or failed to load in the scanner)");
                    }

                    const auto nowMs = juce::Time::currentTimeMillis();

                    if (nowMs - lastProgressMs < scanProgressThrottleMs && pluginName.isNotEmpty())
                        continue;

                    lastProgressMs = nowMs;

                    juce::WeakReference<AudioEngineManager> weak = weakOwner;
                    auto nameCopy = pluginName;

                    juce::MessageManager::callAsync ([weak, nameCopy]()
                    {
                        if (auto* o = weak.get())
                            if (o->onScanProgress != nullptr && nameCopy.isNotEmpty())
                                o->onScanProgress (nameCopy);
                    });
                }
            }

            const bool finishedNormally = ! threadShouldExit();

            if (finishedNormally)
            {
                if (auto xml = list.createXml())
                    xml->writeTo (cache);
            }

            juce::WeakReference<AudioEngineManager> weak = weakOwner;
            const auto elapsedMs = juce::Time::getMillisecondCounterHiRes() - scanStartMs;
            juce::MessageManager::callAsync ([weak, finishedNormally]
            {
                if (auto* o = weak.get())
                    o->notifyScanFinished (finishedNormally);
            });
            juce::Logger::writeToLog ("Startup: plugin scan "
                                      + juce::String (finishedNormally ? "finished" : "cancelled")
                                      + " in " + juce::String (elapsedMs, 1) + " ms, "
                                      + juce::String (failedFiles.size()) + " plugin file(s) skipped");
        }

        juce::StringArray failedFiles;
        AudioEngineManager& owner;
        juce::WeakReference<AudioEngineManager> weakOwner;
        juce::File cache;
    };
}

void AudioEngineManager::scanPlugins()
{
    if (scanInFlight.exchange (true))
        return; // Already scanning.

    const auto scanSetupStartMs = juce::Time::getMillisecondCounterHiRes();
    auto& list = engine.getPluginManager().knownPluginList;
    auto cacheFile = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Plugins.xml");

    if (cacheFile.existsAsFile())
        if (auto xml = juce::XmlDocument::parse (cacheFile))
            list.recreateFromXml (*xml);
    if (const int lines = PluginListCleanup::run (list); lines > 0)
    {
        juce::Logger::writeToLog ("Plugin list: removed " + juce::String (lines) + " entries that were not plugins");
        if (auto xml = list.createXml())
            xml->writeTo (cacheFile);
    }
    Devices::addTo (list);   // the file may be from before Aerion had plugins of its own

    auto& fm = engine.getPluginManager().pluginFormatManager;
    if (fm.getNumFormats() == 0)
        fm.addDefaultFormats();

    if (fm.getNumFormats() == 0)
    {
        scanInFlight.store (false);
        if (onScanFinished) onScanFinished();
        return;
    }

    if (! stopScanThread (kScanStopWaitMs))
    {
        juce::Logger::writeToLog ("Plugin scan: the previous scan is still running; not starting another");
        return;   // scanInFlight stays set: that scan is still in flight
    }

    auto t = std::make_unique<PluginScanThread> (*this, cacheFile);
    scanThread = std::unique_ptr<juce::Thread> (t.release());
    scanThread->startThread();
    juce::Logger::writeToLog ("Startup: plugin scan setup completed in "
                              + juce::String (juce::Time::getMillisecondCounterHiRes() - scanSetupStartMs, 1)
                              + " ms");
}

void AudioEngineManager::deletePluginFromBrowserList (const juce::PluginDescription& desc)
{
    // Avoid racing the background scan thread which is mutating the same list.
    if (isScanningPlugins() || Devices::isDevice (desc))
        return;

    auto& list = engine.getPluginManager().knownPluginList;
    list.removeType (desc);

    auto cacheFile = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Plugins.xml");
    if (auto xml = list.createXml())
        xml->writeTo (cacheFile);

    broadcastStatusChange();
}

tracktion::Plugin::Ptr AudioEngineManager::addPluginToTrack (te::Track* track, const juce::PluginDescription& desc)
{
    if (track == nullptr) return {};

    if (auto* at = dynamic_cast<te::AudioTrack*> (track))
        if (isTrackFrozen (at) || isTrackFreezing (at))
            return {};

    // pluginList lives on the base Track, so this works for audio, folder and master tracks.
    auto p = edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc);
    if (p != nullptr)
    {
        Aerion::UndoStep::begin (edit->getUndoManager(), "Add Plugin");
        auto* fader = firstFaderPlugin (*track);
        track->pluginList.insertPlugin (p, fader != nullptr ? track->pluginList.indexOf (fader) : track->pluginList.size(), nullptr);
        if (track->pluginList.indexOf (p.get()) < 0)
            return {};   // the track is full
        fixPluginOrder (track);   // the EQ and sends, if this is an instrument
        p->setEnabled (true);
        p->setProcessingEnabled (true);
        rememberRecentPlugin (desc);
        // Every view showing this track (Inspector, Mixer, Timeline) refreshes,
        // not just the one the plugin was dropped on.
        broadcastChange();
        return p;
    }
    return {};
}

void AudioEngineManager::rememberRecentPlugin (const juce::PluginDescription& desc)
{
    if (auto* settings = getUserSettings())
        PluginLists::addRecent (*settings, desc);
}

bool AudioEngineManager::isInsertDevice (te::Plugin* plugin)
{
    return dynamic_cast<te::ExternalPlugin*> (plugin) != nullptr;
}

juce::Array<te::Plugin*> AudioEngineManager::getInsertDevices (te::Track* track)
{
    juce::Array<te::Plugin*> devices;

    if (track != nullptr)
        for (auto* p : track->pluginList)
            if (isInsertDevice (p))
                devices.add (p);

    return devices;
}

juce::String AudioEngineManager::PluginChoice::toDragText() const
{
    return "PLUGIN:" + device.createIdentifierString() + (preset.isNotEmpty() ? "\n" + preset : juce::String());
}

std::optional<AudioEngineManager::PluginChoice> AudioEngineManager::findDevice (const juce::String& dragText)
{
    if (! dragText.startsWith ("PLUGIN:"))
        return std::nullopt;

    const auto text = dragText.fromFirstOccurrenceOf ("PLUGIN:", false, false);
    const auto identifier = text.upToFirstOccurrenceOf ("\n", false, false);
    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.createIdentifierString() == identifier)
            return PluginChoice { d, text.fromFirstOccurrenceOf ("\n", false, false) };

    return std::nullopt;
}

tracktion::Plugin::Ptr AudioEngineManager::addPluginToTrack (te::Track* track, const PluginChoice& choice)
{
    auto p = addPluginToTrack (track, choice.device);
    if (choice.preset.isNotEmpty())
        if (auto* external = dynamic_cast<te::ExternalPlugin*> (p.get()))
            if (auto* instance = external->getAudioPluginInstance())
                for (int k = 0; k < instance->getNumPrograms(); ++k)
                    if (instance->getProgramName (k) == choice.preset)
                    {
                        instance->setCurrentProgram (k);
                        break;
                    }
    return p;
}

//==============================================================================
// Milestone 3  -  Recording & Monitoring
//==============================================================================

void AudioEngineManager::resetLoudness()
{
    loudnessAnalyser.requestReset();
    loudnessMeter.resetIntegrated();
    spectrumAnalyser.reset();
    correlationMeter.reset();
}

void AudioEngineManager::timerCallback()
{
    behaviourOf (engine).disconnectEndedPlugins();

    if (edit != nullptr)
    {
        loudnessMeter.update (loudnessAnalyser, isPlaying());
        spectrumAnalyser.update();
        correlationMeter.update();

        const bool playing = isPlaying();
        updatePractice();
        if (playing && ! wasPlayingForAutomation)
            startWriteModePasses();
        wasPlayingForAutomation = playing;
        if (playing)
        {
            lastPlayingAt = juce::Time::getMillisecondCounter();
            lastPlayingPosition = getTransportPosition();
        }
    }

    if (!punchEnabled || !isRecording()) return;

    auto& t = edit->getTransport();
    if (!t.looping) return;

    double pos     = getTransportPosition();
    double loopEnd = t.getLoopRange().getEnd().inSeconds();
    if (pos >= loopEnd)
        stop();
}

//== Practising ================================================================
void AudioEngineManager::setPracticeSpeed (int percent)
{
    percent = juce::jlimit (25, 150, percent);
    if (edit != nullptr && percent != 100 && isRecording()) return;
    const bool changes = percent != practiceSpeed;
    practiceSpeed = percent;
    auto& behaviour = static_cast<AerionEngineBehaviour&> (engine.getEngineBehaviour());
    if (behaviour.keepPitch != (percent != 100))
    {
        behaviour.keepPitch = percent != 100;
        if (edit != nullptr) edit->restartPlayback();      // audio clips are read another way now
    }
    if (changes) applyPracticeSpeed();
}

void AudioEngineManager::applyPracticeSpeed()
{
    if (edit != nullptr)
        if (auto* context = edit->getTransport().getCurrentPlaybackContext())
            context->setTempoAdjustment (practiceSpeed / 100.0 - 1.0);
}

bool AudioEngineManager::startSpeedTrainer (Aerion::Score::SpeedTrainer::Plan plan, double from, double to)
{
    if (edit == nullptr || to <= from || isRecording() || refusedWithoutDevice()) return false;
    stopSpeedTrainer();
    auto& transport = edit->getTransport();
    if (isPlaying()) transport.stop (false, false);
    beforeTrainer = { practiceSpeed, isLooping(), transport.getLoopRange(), { te::TimePosition::fromSeconds (from), te::TimePosition::fromSeconds (to) },
                      juce::Time::getMillisecondCounterHiRes(), false };
    transport.setLoopRange (beforeTrainer.passage);
    if (! isLooping()) toggleLoop();
    trainer.start (plan);
    setPracticeSpeed (trainer.getSpeed());
    setTransportPosition (from);
    play();
    return true;
}

void AudioEngineManager::stopSpeedTrainer()
{
    if (! trainer.isRunning()) return;
    trainer.stop();
    if (edit == nullptr) return;
    auto& transport = edit->getTransport();
    // A loop the user has moved since is theirs.
    const auto now = transport.getLoopRange();
    if (std::abs ((now.getStart() - beforeTrainer.passage.getStart()).inSeconds()) < 0.01 && std::abs ((now.getEnd() - beforeTrainer.passage.getEnd()).inSeconds()) < 0.01)
    {
        transport.setLoopRange (beforeTrainer.loop);
        if (isLooping() != beforeTrainer.looping) toggleLoop();
    }
    setPracticeSpeed (beforeTrainer.speed);
}

void AudioEngineManager::updatePractice()
{
    if (practiceSpeed != 100 && isRecording())             // begun from a controller, past record()
    {
        stopSpeedTrainer();
        setPracticeSpeed (100);
    }
    if (trainer.isRunning())
    {
        const bool playing = isPlaying();
        beforeTrainer.played = beforeTrainer.played || playing;
        if (! playing)
        {
            if (beforeTrainer.played || juce::Time::getMillisecondCounterHiRes() - beforeTrainer.startedAt > 3000.0) stopSpeedTrainer();
        }
        else if (const auto loop = edit->getTransport().getLoopRange(); isLooping() && trainer.update (getTransportPosition(), loop.getStart().inSeconds(), loop.getEnd().inSeconds()))
            setPracticeSpeed (trainer.getSpeed());
    }
    if (practiceSpeed != 100) applyPracticeSpeed();        // the playback context may be a new one
}

void AudioEngineManager::setMetronomeAccentEnabled (bool on)
{
    if ((bool) edit->clickTrackEmphasiseBars == on) return;
    edit->clickTrackEmphasiseBars = on;
    broadcastChange();
}

bool AudioEngineManager::isMetronomeAccentEnabled() const
{
    return edit->clickTrackEmphasiseBars;
}

void AudioEngineManager::setMetronomeRecordingOnly (bool on)
{
    if (edit == nullptr || (bool) edit->clickTrackRecordingOnly == on) return;
    edit->clickTrackRecordingOnly = on;
    broadcastChange();
}

bool AudioEngineManager::isMetronomeRecordingOnly() const
{
    return edit != nullptr && edit->clickTrackRecordingOnly.get();
}

namespace
{
    constexpr const char* kClickOutputKey = "metronome.clickOutput";
}

juce::StringArray AudioEngineManager::getClickOutputChoices() const
{
    juce::StringArray names;
    auto& dm = engine.getDeviceManager();
    auto* main = dm.getDefaultWaveOutDevice();

    for (int i = 0; i < dm.getNumWaveOutDevices(); ++i)
        if (auto* out = dm.getWaveOutDevice (i); out != nullptr && out != main && out->isEnabled())
            names.addIfNotAlreadyThere (out->getName());

    return names;
}

juce::String AudioEngineManager::getClickOutput() const
{
    return clickOutputName;
}

void AudioEngineManager::setClickOutput (const juce::String& outputName)
{
    clickOutputLoaded = true;

    if (outputName == clickOutputName)
        return;

    clickOutputName = outputName;

    if (auto* s = getUserSettings())
        s->setValue (kClickOutputKey, outputName);

    applyClickOutputToEdit();
    broadcastChange();
}

void AudioEngineManager::applyClickOutputToEdit()
{
    if (! clickOutputLoaded)
    {
        if (auto* s = getUserSettings())
            clickOutputName = s->getValue (kClickOutputKey);
        clickOutputLoaded = true;
    }

    if (edit == nullptr)
        return;

    // A pair that is turned off or gone plays the click on the main output.
    const auto target = getClickOutputChoices().contains (clickOutputName)
                          ? clickOutputName
                          : te::DeviceManager::getDefaultAudioOutDeviceName (false);

    if (edit->getClickTrackDevice() == target)
        return;

    // A device setting, not an edit of the song: it must not mark the project unsaved.
    const bool hadChanges = edit->hasChangedSinceSaved();
    edit->setClickTrackOutput (target);
    if (! hadChanges)
        edit->resetChangedStatus();
}

void AudioEngineManager::setCountInMode (int bars)
{
    using CI = te::Edit::CountIn;
    const auto oldMode = edit->getCountInMode();
    edit->setCountInMode (bars == 1 ? CI::oneBar : bars == 2 ? CI::twoBar : CI::none);
    if (edit->getCountInMode() != oldMode)
        broadcastChange();
}

int AudioEngineManager::getCountInBars() const
{
    using CI = te::Edit::CountIn;
    switch (edit->getCountInMode())
    {
        case CI::oneBar: return 1;
        case CI::twoBar: return 2;
        default:         return 0;
    }
}

void AudioEngineManager::setPunchEnabled (bool on)
{
    if (punchEnabled == on) return;
    punchEnabled = on;
    broadcastChange();
}

void AudioEngineManager::setLatencyCompensationEnabled (bool on)
{
    if (edit->isLatencyCompensationEnabled() == on) return;
    edit->setLatencyCompensationEnabled (on);
    broadcastChange();
}

bool AudioEngineManager::isLatencyCompensationEnabled() const
{
    return edit->isLatencyCompensationEnabled();
}

juce::StringArray AudioEngineManager::getInputDeviceNames() const
{
    juce::StringArray names;
    auto& dm = engine.getDeviceManager();
    for (int i = 0; i < dm.getNumWaveInDevices(); ++i)
        if (auto* d = dm.getWaveInDevice (i))
            names.add (d->getName());
    return names;
}

void AudioEngineManager::setTrackInputDevice (te::Track* track, int waveDeviceIdx)
{
    if (track == nullptr) return;
    inputDeviceMap.set (track->itemID.toString(), waveDeviceIdx);
    track->state.setProperty (IDs::trackInputDeviceIdx, waveDeviceIdx, nullptr);

    // If currently armed, re-arm with the new device selection.
    if (isTrackArmed (track))
        setTrackArmed (track, true);
    else
        broadcastChange();
}

int AudioEngineManager::getTrackInputDeviceIdx (te::Track* track) const
{
    if (track == nullptr) return -1;
    auto key = track->itemID.toString();
    if (inputDeviceMap.contains (key))
        return inputDeviceMap[key];

    return (int) track->state.getProperty (IDs::trackInputDeviceIdx, -1);
}

juce::StringArray AudioEngineManager::getMidiInputDeviceNames() const
{
    juce::StringArray names;
    auto& dm = engine.getDeviceManager();
    for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
        if (auto d = dm.getMidiInDevice (i))
            names.add (d->getName());
    return names;
}

void AudioEngineManager::setTrackMidiInputDevice (te::Track* track, int midiDeviceIdx)
{
    if (track == nullptr) return;
    midiInputDeviceMap.set (track->itemID.toString(), midiDeviceIdx);
    track->state.setProperty (IDs::midiInputDevice, midiDeviceIdx, nullptr);

    // If currently armed, re-arm with the new MIDI device selection.
    if (isTrackArmed (track))
        setTrackArmed (track, true);
    else
        broadcastChange();
}

int AudioEngineManager::getTrackMidiInputDeviceIdx (te::Track* track) const
{
    if (track == nullptr) return -1;
    auto key = track->itemID.toString();
    if (midiInputDeviceMap.contains (key))
        return midiInputDeviceMap[key];

    return (int) track->state.getProperty (IDs::midiInputDevice, -1);
}

void AudioEngineManager::setTrackMonitorMode (te::Track* track, MonitorMode mode)
{
    if (track == nullptr) return;
    monitorModeMap.set (track->itemID.toString(), static_cast<int> (mode));
    track->state.setProperty (IDs::monitorMode, static_cast<int> (mode), nullptr);

    // If the track is currently armed, push the new mode through immediately
    // so the user hears the change without having to disarm/re-arm.
    if (isTrackArmed (track))
        setTrackArmed (track, true);
    else
        broadcastChange();
}

AudioEngineManager::MonitorMode AudioEngineManager::getTrackMonitorMode (te::Track* track) const
{
    if (track == nullptr) return MonitorMode::Auto;
    auto key = track->itemID.toString();
    const auto rawMode = monitorModeMap.contains (key)
        ? monitorModeMap[key]
        : (int) track->state.getProperty (IDs::monitorMode, static_cast<int> (MonitorMode::Auto));

    auto mode = static_cast<MonitorMode> (rawMode);
    if (mode != MonitorMode::Auto && mode != MonitorMode::On && mode != MonitorMode::Off)
        return MonitorMode::Auto;

    return mode;
}

AudioEngineManager::BufferInfo AudioEngineManager::getBufferInfo() const
{
    auto& dm = engine.getDeviceManager();
    BufferInfo bi;
    bi.sampleRate = dm.getSampleRate();
    bi.blockSize  = dm.getBlockSize();
    bi.cpuUsage   = dm.getCpuUsage();
    bi.oneBlockMs = dm.getBlockSizeMs();
    bi.driverIoMs = dm.getRecordAdjustmentMs();
    bi.hasDevice  = hasAudioDevice();
    return bi;
}

void AudioEngineManager::applyRecommendedAudioDefaults()
{
    // True "reset" so we recover from any sticky state (e.g. WASAPI Exclusive
    // having locked the sample rate). Wipe the persisted device XML, ask
    // JUCE to re-pick its system defaults, then apply our safe overlay.
    auto& adm = engine.getDeviceManager().deviceManager;

    appProperties.getUserSettings()->removeValue ("audioDeviceState");
    appProperties.getUserSettings()->saveIfNeeded();

    adm.initialiseWithDefaultDevices (2, 2);

    applyBeginnerFriendlyDefaults (engine);
}
