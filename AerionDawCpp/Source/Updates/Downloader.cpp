#include "Downloader.h"

namespace Downloads
{
    juce::String download (const Request& request, const juce::File& target,
                           const std::function<bool (double)>& onProgress)
    {
        const auto part = target.getSiblingFile (target.getFileName() + ".part");

        if (! target.getParentDirectory().createDirectory()
            || (part.exists() && ! part.deleteFile()))
            return "Could not write to " + target.getParentDirectory().getFullPathName() + ".";

        int status = 0;
        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                 .withExtraHeaders (request.extraHeaders)
                                 .withConnectionTimeoutMs (15000)
                                 .withStatusCode (&status);

        auto stream = juce::URL (request.url).createInputStream (options);

        if (stream == nullptr)
            return "Could not reach " + request.host + ". Check the internet connection and try again.";

        if (status != 200 && ! juce::URL (request.url).isLocalFile())   // file:// has no HTTP status (tests)
            return juce::String (request.host).substring (0, 1).toUpperCase() + request.host.substring (1)
                   + " answered with HTTP " + juce::String (status) + ".";

        bool cancelled = false;
        {
            juce::FileOutputStream out (part);
            if (out.failedToOpen())
                return "Could not write " + part.getFullPathName() + ".";

            const auto total = request.size > 0 ? request.size : stream->getTotalLength();
            constexpr int chunk = 64 * 1024;
            juce::HeapBlock<char> buffer (chunk);
            juce::int64 done = 0;

            for (;;)
            {
                const auto n = stream->read (buffer.get(), chunk);
                if (n <= 0)
                    break;   // finished or dropped; verify() checks the size

                if (! out.write (buffer.get(), (size_t) n))
                    return "Could not write " + part.getFullPathName() + ".";

                done += n;
                if (onProgress != nullptr && ! onProgress (total > 0 ? (double) done / (double) total : -1.0))
                {
                    cancelled = true;
                    break;
                }
            }

            out.flush();
            if (out.getStatus().failed())
                return "Could not write " + part.getFullPathName() + ": " + out.getStatus().getErrorMessage();
        }

        if (cancelled)
        {
            part.deleteFile();
            return cancelledMessage();
        }

        if (auto problem = verify (part, request); problem.isNotEmpty())
        {
            part.deleteFile();
            return problem;
        }

        if ((target.exists() && ! target.deleteFile()) || ! part.moveFileTo (target))
        {
            part.deleteFile();
            return "Could not write " + target.getFullPathName() + ".";
        }
        return {};
    }

    juce::String verify (const juce::File& file, const Request& request)
    {
        if (! file.existsAsFile())
            return "The " + request.what + " was not saved.";

        if (request.size > 0 && file.getSize() != request.size)
            return "The download is incomplete (" + juce::File::descriptionOfSizeInBytes (file.getSize())
                 + " of " + juce::File::descriptionOfSizeInBytes (request.size) + "). Try again.";

        if (request.sha256.isNotEmpty() && juce::SHA256 (file).toHexString() != request.sha256.toLowerCase())
            return "The " + request.what + " does not match its checksum, so it may be damaged. Try again.";

        return {};
    }
}
