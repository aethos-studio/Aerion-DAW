#pragma once
#include <JuceHeader.h>

#include <atomic>
#include <map>

// The Local AI models Aerion knows about (an embedded JSON manifest) and where
// they live on disk. A bundled model ships inside the app and its installer
// (next to the exe in Models/, or in the macOS bundle's Resources/Models), so
// nothing is downloaded at run time. A model that is not bundled would be
// downloaded on demand from a fixed URL and checked against the size and
// SHA-256 in the manifest.
namespace Aerion::AI
{
    struct ModelInfo
    {
        juce::String id;              // stable, e.g. "basic-pitch"
        juce::String name;            // "Basic Pitch"
        juce::String feature;         // what needs it: "Convert to MIDI"
        juce::String version;         // a new version is a new download
        juce::String fileName;        // "nmp.onnx"
        juce::String url;             // download URL; empty for a bundled model
        bool bundled = false;         // ships with Aerion
        juce::String sha256;          // lower-case hex
        juce::int64  size = 0;        // bytes
        juce::String source;          // who made it
        juce::String codeLicence, weightsLicence, licenceUrl;
    };

    // included: a bundled model, present in the app. ready: downloaded.
    enum class ModelStatus { missing, downloading, ready, outdated, included };

    class ModelRegistry : public juce::ChangeBroadcaster
    {
    public:
        /** Reads the embedded manifest. Downloaded models live under `folder`,
            bundled ones under `bundled`. */
        explicit ModelRegistry (juce::File folder = defaultFolder(), juce::File bundled = bundledFolder());

        /** For tests: a manifest of your own. */
        ModelRegistry (const juce::String& manifestJson, juce::File folder, juce::File bundled = {});

        ~ModelRegistry() override;

        /** <user data>/AerionDAW/Models, outside any project. */
        static juce::File defaultFolder();

        /** Where the installer puts bundled models: <exe folder>/Models, or
            Contents/Resources/Models in the macOS app bundle. */
        static juce::File bundledFolder();

        const juce::File& getBundledFolder() const noexcept        { return bundled; }

        /** Parses a manifest. Entries without a SHA-256 or size, or without a
            URL unless bundled, are left out (and named in `error`), so a
            half-written entry can never be downloaded unchecked. */
        static std::vector<ModelInfo> parseManifest (const juce::String& json, juce::String* error = nullptr);

        static juce::String embeddedManifest();

        const std::vector<ModelInfo>& getModels() const noexcept   { return models; }
        const ModelInfo* find (const juce::String& id) const;

        ModelStatus status (const juce::String& id) const;
        bool isReady (const juce::String& id) const
        {
            const auto s = status (id);
            return s == ModelStatus::ready || s == ModelStatus::included;
        }

        /** Where the current version's file is (or will be): the bundled copy
            when it is there, else the downloaded one. */
        juce::File fileFor (const juce::String& id) const;

        /** 0..1 while downloading, -1 if unknown. */
        double downloadProgress (const juce::String& id) const;

        /** The last download's error for this model; empty after a success. */
        juce::String lastError (const juce::String& id) const;

        /** Message thread. Starts a download in the background (each model on its
            own thread, so a download never holds up an AI job). `done` is called
            on the message thread with an empty string on success. */
        void download (const juce::String& id, std::function<void (const juce::String& error)> done = {});

        void cancelDownload (const juce::String& id);

        /** Deletes every downloaded version of the model. False while it
            downloads, and for a model that is included with Aerion. */
        bool remove (const juce::String& id);

        /** Message thread. Runs `then (true)` at once if the model is ready.
            Otherwise asks whether to download it, naming the feature and the
            size, and runs `then` after the download (true) or a refusal or
            failure (false; a failure is reported to the user). A bundled
            model that is missing cannot be downloaded: it says so, and asks
            for Aerion to be reinstalled. */
        void require (const juce::String& id, std::function<void (bool ready)> then);

    private:
        class DownloadThread;

        juce::File versionFolder (const ModelInfo&) const;
        juce::File bundledFile (const ModelInfo&) const;
        void downloadFinished (const juce::String& id, const juce::String& error);

        std::vector<ModelInfo> models;
        juce::File folder, bundled;
        std::map<juce::String, std::unique_ptr<DownloadThread>> downloads;
        std::map<juce::String, juce::String> errors;
        std::map<juce::String, std::vector<std::function<void (const juce::String&)>>> waiters;

        JUCE_DECLARE_WEAK_REFERENCEABLE (ModelRegistry)
        juce::WeakReference<ModelRegistry> self { this };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModelRegistry)
    };

    juce::String describe (ModelStatus);
}
