#include "ModelRegistry.h"
#include "../Updates/Downloader.h"
#include "../UI/Dialogs.h"

namespace Aerion::AI
{
    //==============================================================================
    class ModelRegistry::DownloadThread final : public juce::Thread
    {
    public:
        DownloadThread (ModelRegistry& r, ModelInfo m, juce::File t)
            : juce::Thread ("Aerion model download"), ref (r.self), model (std::move (m)), target (std::move (t)) {}

        void run() override
        {
            Downloads::Request request;
            request.url = model.url;
            request.size = model.size;
            request.sha256 = model.sha256;
            request.what = "model";
            request.host = juce::URL (model.url).getDomain();
            request.extraHeaders = "User-Agent: Aerion-DAW";

            juce::uint32 lastNotify = 0;
            auto error = Downloads::download (request, target, [this, &lastNotify] (double p)
            {
                progress.store (p);
                const auto now = juce::Time::getMillisecondCounter();
                if (now - lastNotify > 100)
                {
                    lastNotify = now;
                    if (auto* r = ref.get())
                        r->sendChangeMessage();   // thread-safe, posts to the message thread
                }
                return ! threadShouldExit();
            });

            juce::MessageManager::callAsync ([ref = ref, id = model.id, error]
            {
                if (auto* r = ref.get())
                    r->downloadFinished (id, error);
            });
        }

        std::atomic<double> progress { 0.0 };

    private:
        juce::WeakReference<ModelRegistry> ref;
        const ModelInfo model;
        const juce::File target;
    };

    //==============================================================================
    static juce::String notIncludedMessage (const ModelInfo& m)
    {
        return m.feature + " needs the " + m.name + " model, which comes with Local AI. Local AI is "
               "not installed: run the Aerion DAW installer again (Reinstall) and tick Local AI.";
    }

    juce::String describe (ModelStatus s)
    {
        switch (s)
        {
            case ModelStatus::missing:     return "Not downloaded";
            case ModelStatus::downloading: return "Downloading";
            case ModelStatus::ready:       return "Ready";
            case ModelStatus::outdated:    return "Update available";
            case ModelStatus::included:    return "Included";
        }
        return {};
    }

    juce::File ModelRegistry::defaultFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AerionDAW")
                   .getChildFile ("Models");
    }

    juce::File ModelRegistry::bundledFolder()
    {
       #if JUCE_MAC
        return juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                   .getChildFile ("Contents").getChildFile ("Resources").getChildFile ("Models");
       #else
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                   .getParentDirectory().getChildFile ("Models");
       #endif
    }

    juce::String ModelRegistry::embeddedManifest()
    {
        return juce::String::fromUTF8 (BinaryData::models_json, BinaryData::models_jsonSize);
    }

    std::vector<ModelInfo> ModelRegistry::parseManifest (const juce::String& json, juce::String* error)
    {
        std::vector<ModelInfo> result;
        juce::StringArray problems;

        const auto root = juce::JSON::parse (json);
        const auto* list = root.getProperty ("models", {}).getArray();
        if (list == nullptr)
        {
            if (error != nullptr)
                *error = "The model list could not be read.";
            return result;
        }

        for (const auto& v : *list)
        {
            ModelInfo m;
            m.id             = v.getProperty ("id", {}).toString().trim();
            m.name           = v.getProperty ("name", m.id).toString();
            m.feature        = v.getProperty ("feature", {}).toString();
            m.version        = v.getProperty ("version", "1").toString();
            m.fileName       = v.getProperty ("file", {}).toString();
            m.url            = v.getProperty ("url", {}).toString();
            m.bundled        = (bool) v.getProperty ("bundled", false);
            m.sha256         = v.getProperty ("sha256", {}).toString().trim().toLowerCase();
            m.size           = (juce::int64) v.getProperty ("size", 0);
            m.source         = v.getProperty ("source", {}).toString();
            m.codeLicence    = v.getProperty ("codeLicence", {}).toString();
            m.weightsLicence = v.getProperty ("weightsLicence", {}).toString();
            m.licenceUrl     = v.getProperty ("licenceUrl", {}).toString();

            // A file name with a path in it could write outside the models folder.
            const bool safeName = m.fileName.isNotEmpty() && ! m.fileName.containsAnyOf ("/\\:") && m.fileName != ".."
                               && m.id.isNotEmpty() && ! m.id.containsAnyOf ("/\\:.")
                               && ! m.version.containsAnyOf ("/\\:") && m.version != "..";
            const bool fetchable = m.url.startsWith ("https://") || (m.bundled && m.url.isEmpty());
            const bool checked  = fetchable && m.sha256.length() == 64
                               && m.sha256.containsOnly ("0123456789abcdef") && m.size > 0;

            if (safeName && checked)
                result.push_back (std::move (m));
            else
                problems.add (m.id.isNotEmpty() ? m.id : juce::String ("(no id)"));
        }

        if (error != nullptr)
            *error = problems.isEmpty() ? juce::String()
                                        : "Left out, incomplete: " + problems.joinIntoString (", ");
        return result;
    }

    //==============================================================================
    ModelRegistry::ModelRegistry (juce::File f, juce::File b)
        : ModelRegistry (embeddedManifest(), std::move (f), std::move (b)) {}

    ModelRegistry::ModelRegistry (const juce::String& manifestJson, juce::File f, juce::File b)
        : folder (std::move (f)), bundled (std::move (b))
    {
        juce::String error;
        models = parseManifest (manifestJson, &error);
        if (error.isNotEmpty())
            juce::Logger::writeToLog ("Local AI models: " + error);
    }

    ModelRegistry::~ModelRegistry()
    {
        for (auto& [id, t] : downloads)
            t->signalThreadShouldExit();
        for (auto& [id, t] : downloads)
            t->stopThread (5000);
        masterReference.clear();
    }

    const ModelInfo* ModelRegistry::find (const juce::String& id) const
    {
        for (auto& m : models)
            if (m.id == id)
                return &m;
        return nullptr;
    }

    juce::File ModelRegistry::versionFolder (const ModelInfo& m) const
    {
        return folder.getChildFile (m.id).getChildFile (m.version);
    }

    juce::File ModelRegistry::bundledFile (const ModelInfo& m) const
    {
        if (! m.bundled || bundled == juce::File())
            return {};
        return bundled.getChildFile (m.id).getChildFile (m.version).getChildFile (m.fileName);
    }

    juce::File ModelRegistry::fileFor (const juce::String& id) const
    {
        if (auto* m = find (id))
        {
            const auto b = bundledFile (*m);
            if (b != juce::File() && b.existsAsFile() && b.getSize() == m->size)
                return b;
            return versionFolder (*m).getChildFile (m->fileName);
        }
        return {};
    }

    ModelStatus ModelRegistry::status (const juce::String& id) const
    {
        const auto* m = find (id);
        if (m == nullptr)
            return ModelStatus::missing;

        if (const auto b = bundledFile (*m); b != juce::File() && b.existsAsFile() && b.getSize() == m->size)
            return ModelStatus::included;

        if (downloads.count (id) > 0)
            return ModelStatus::downloading;

        // The SHA-256 is checked when the file is downloaded; here only the
        // size, which is cheap and catches a truncated or replaced file.
        const auto file = fileFor (id);
        if (file.existsAsFile() && file.getSize() == m->size)
            return ModelStatus::ready;

        for (const auto& dir : folder.getChildFile (id).findChildFiles (juce::File::findDirectories, false))
            if (dir.getFileName() != m->version && ! dir.findChildFiles (juce::File::findFiles, false).isEmpty())
                return ModelStatus::outdated;

        return ModelStatus::missing;
    }

    double ModelRegistry::downloadProgress (const juce::String& id) const
    {
        auto it = downloads.find (id);
        return it != downloads.end() ? it->second->progress.load() : 0.0;
    }

    juce::String ModelRegistry::lastError (const juce::String& id) const
    {
        auto it = errors.find (id);
        return it != errors.end() ? it->second : juce::String();
    }

    void ModelRegistry::download (const juce::String& id, std::function<void (const juce::String&)> done)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        const auto* m = find (id);
        if (m == nullptr)
        {
            if (done) done ("Aerion does not know the model \"" + id + "\".");
            return;
        }

        if (done)
            waiters[id].push_back (std::move (done));

        if (downloads.count (id) > 0)
            return;

        if (m->url.isEmpty())
        {
            downloadFinished (id, notIncludedMessage (*m));
            return;
        }

        errors.erase (id);
        auto thread = std::make_unique<DownloadThread> (*this, *m, fileFor (id));
        thread->startThread (juce::Thread::Priority::low);
        downloads[id] = std::move (thread);
        sendChangeMessage();
    }

    void ModelRegistry::cancelDownload (const juce::String& id)
    {
        if (auto it = downloads.find (id); it != downloads.end())
            it->second->signalThreadShouldExit();
    }

    void ModelRegistry::downloadFinished (const juce::String& id, const juce::String& error)
    {
        if (auto it = downloads.find (id); it != downloads.end())
        {
            it->second->stopThread (2000);   // it has returned already
            downloads.erase (it);
        }

        if (error.isEmpty())
        {
            errors.erase (id);
            // Older versions are not needed any more.
            if (auto* m = find (id))
                for (const auto& dir : folder.getChildFile (id).findChildFiles (juce::File::findDirectories, false))
                    if (dir.getFileName() != m->version)
                        dir.deleteRecursively();
            juce::Logger::writeToLog ("Local AI: model " + id + " downloaded");
        }
        else
        {
            if (error != Downloads::cancelledMessage())
                errors[id] = error;
            juce::Logger::writeToLog ("Local AI: model " + id + ": " + error);
        }

        auto callbacks = std::move (waiters[id]);
        waiters.erase (id);
        sendChangeMessage();

        for (auto& cb : callbacks)
            cb (error);
    }

    bool ModelRegistry::remove (const juce::String& id)
    {
        if (downloads.count (id) > 0 || find (id) == nullptr || status (id) == ModelStatus::included)
            return false;
        errors.erase (id);
        const bool ok = ! folder.getChildFile (id).exists() || folder.getChildFile (id).deleteRecursively();
        sendChangeMessage();
        return ok;
    }

    void ModelRegistry::require (const juce::String& id, std::function<void (bool)> then)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        const auto* m = find (id);
        if (m == nullptr)
        {
            if (then) then (false);
            return;
        }

        if (isReady (id))
        {
            if (then) then (true);
            return;
        }

        auto startDownload = [ref = self, id, then]
        {
            if (auto* r = ref.get())
                r->download (id, [id, then] (const juce::String& error)
                {
                    if (error.isNotEmpty() && error != Downloads::cancelledMessage())
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                                "Model download failed", error);
                    if (then) then (error.isEmpty());
                });
        };

        if (m->url.isEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    m->feature + " is not available", notIncludedMessage (*m));
            if (then) then (false);
            return;
        }

        if (status (id) == ModelStatus::downloading)
        {
            startDownload();   // joins the running download
            return;
        }

        const auto size = juce::File::descriptionOfSizeInBytes (m->size);
        Dialogs::confirm (m->feature + " needs a model",
                          m->feature + " uses the " + m->name + " model (" + size + ", "
                              + m->weightsLicence + "). It is downloaded once and runs on this computer; "
                              "your audio is not sent anywhere.\n\nDownload it now?",
                          "Download (" + size + ")", "Not now",
                          [startDownload, then] (bool yes)
                          {
                              if (yes) startDownload();
                              else if (then) then (false);
                          });
    }
}
