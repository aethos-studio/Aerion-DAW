#pragma once
#include <JuceHeader.h>

#include <functional>

// Downloading a file and checking it against a known size and SHA-256.
// Shared by the updater (Updates::download) and the Local AI Model Manager.
namespace Downloads
{
    struct Request
    {
        juce::String url;
        juce::int64  size = 0;      // expected size in bytes; 0 if unknown
        juce::String sha256;        // lower-case hex; empty to skip the check
        juce::String extraHeaders;  // HTTP headers, "\r\n" separated
        juce::String what = "file"; // for messages: "update", "model"
        juce::String host = "the server";   // for messages: "GitHub"
    };

    /** Downloads `request.url` to `target`, calling onProgress with 0..1 (or -1
        when the size is unknown); onProgress returning false cancels. The data
        goes to "<target>.part" and is renamed to `target` only after verify()
        passed, so an unfinished or damaged download never sits at `target`.
        Blocks; call it off the message thread. Returns an empty string on
        success, otherwise what went wrong. */
    juce::String download (const Request& request, const juce::File& target,
                           const std::function<bool (double)>& onProgress);

    /** Empty if the file has the size and SHA-256 the request names, otherwise
        what does not match. */
    juce::String verify (const juce::File& file, const Request& request);

    /** The message download() returns when onProgress cancelled it. */
    inline juce::String cancelledMessage()   { return "The download was cancelled."; }
}
