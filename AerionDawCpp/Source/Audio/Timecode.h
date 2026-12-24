#pragma once

// SMPTE timecode: frame rates, drop-frame counting, formatting and parsing.
// Pure functions, no engine state, so they can be tested on their own.
//
// A timecode value is held as a frame count from 00:00:00:00. Display goes
// through frames, never through seconds, so labels do not pick up rounding
// on the way.
//
// Drop-frame (29.97 DF) keeps the labels close to clock time: frame
// numbers 00 and 01 are skipped at the start of every minute, except
// minutes 00, 10, 20, 30, 40 and 50. An hour of labels is then 107892
// frames, which at 30000/1001 frames a second is 3599.9964 s: the labels
// run 3.6 ms an hour ahead of the clock, as drop-frame does everywhere.

#include <juce_core/juce_core.h>
#include <optional>

namespace Aerion::Timecode
{
    enum class Rate { fps23976 = 0, fps24, fps25, fps2997df, fps30 };
    constexpr int kNumRates = 5;

    inline Rate rateFromInt (int v) noexcept
    {
        return (v >= 0 && v < kNumRates) ? (Rate) v : Rate::fps25;
    }

    /** Frames counted per labelled second: 24, 24, 25, 30, 30. */
    inline int nominalFps (Rate r) noexcept
    {
        switch (r)
        {
            case Rate::fps23976:
            case Rate::fps24:     return 24;
            case Rate::fps25:     return 25;
            case Rate::fps2997df:
            case Rate::fps30:     return 30;
        }
        return 25;
    }

    /** Frames per second of clock time. */
    inline double realFps (Rate r) noexcept
    {
        switch (r)
        {
            case Rate::fps23976:  return 24000.0 / 1001.0;
            case Rate::fps24:     return 24.0;
            case Rate::fps25:     return 25.0;
            case Rate::fps2997df: return 30000.0 / 1001.0;
            case Rate::fps30:     return 30.0;
        }
        return 25.0;
    }

    inline bool isDropFrame (Rate r) noexcept   { return r == Rate::fps2997df; }

    /** MIDI Timecode goes out through Tracktion's generator, which counts
        whole frames per second of clock time: exact at 24, 25 and 30 only. */
    inline bool canSendMtc (Rate r) noexcept
    {
        return r == Rate::fps24 || r == Rate::fps25 || r == Rate::fps30;
    }

    inline juce::String rateName (Rate r)
    {
        switch (r)
        {
            case Rate::fps23976:  return "23.976 fps";
            case Rate::fps24:     return "24 fps";
            case Rate::fps25:     return "25 fps";
            case Rate::fps2997df: return "29.97 fps drop-frame";
            case Rate::fps30:     return "30 fps";
        }
        return {};
    }

    /** Short form for captions: "23.976", "24", "25", "29.97 DF", "30". */
    inline juce::String rateShortName (Rate r)
    {
        switch (r)
        {
            case Rate::fps23976:  return "23.976";
            case Rate::fps24:     return "24";
            case Rate::fps25:     return "25";
            case Rate::fps2997df: return "29.97 DF";
            case Rate::fps30:     return "30";
        }
        return {};
    }

    struct Parts
    {
        int hours = 0, minutes = 0, seconds = 0, frames = 0;

        bool operator== (const Parts& o) const noexcept
        {
            return hours == o.hours && minutes == o.minutes && seconds == o.seconds && frames == o.frames;
        }
        bool operator!= (const Parts& o) const noexcept { return ! operator== (o); }
    };

    constexpr juce::int64 kDfFramesPer10Min = 17982;   // 10 * 60 * 30 - 9 * 2
    constexpr juce::int64 kDfFramesPerMin   = 1798;    // 60 * 30 - 2

    /** Frames in 24 hours of labels: where the count wraps. */
    inline juce::int64 framesPerDay (Rate r) noexcept
    {
        return isDropFrame (r) ? kDfFramesPer10Min * 6 * 24
                               : (juce::int64) nominalFps (r) * 3600 * 24;
    }

    /** The frame that is playing `seconds` of clock time after 00:00:00:00. */
    inline juce::int64 framesFromSeconds (double seconds, Rate r) noexcept
    {
        // The small allowance keeps a time computed from a frame on that frame.
        return (juce::int64) std::floor (seconds * realFps (r) + 1.0e-6);
    }

    /** Clock time at the start of frame `frames`. */
    inline double secondsFromFrames (juce::int64 frames, Rate r) noexcept
    {
        return (double) frames / realFps (r);
    }

    inline bool isValid (const Parts& p, Rate r) noexcept
    {
        if (p.hours < 0 || p.hours > 23 || p.minutes < 0 || p.minutes > 59
            || p.seconds < 0 || p.seconds > 59 || p.frames < 0 || p.frames >= nominalFps (r))
            return false;

        // Drop-frame labels skip ;00 and ;01 at the start of most minutes.
        if (isDropFrame (r) && p.seconds == 0 && p.frames < 2 && p.minutes % 10 != 0)
            return false;

        return true;
    }

    /** The frame count of a valid label. */
    inline juce::int64 framesFromParts (const Parts& p, Rate r) noexcept
    {
        const juce::int64 fps = nominalFps (r);
        juce::int64 f = ((juce::int64) p.hours * 3600 + (juce::int64) p.minutes * 60 + p.seconds) * fps + p.frames;

        if (isDropFrame (r))
        {
            const juce::int64 totalMinutes = (juce::int64) p.hours * 60 + p.minutes;
            f -= 2 * (totalMinutes - totalMinutes / 10);
        }

        return f;
    }

    /** The label of frame `frames`, wrapping every 24 hours (and before 0). */
    inline Parts partsFromFrames (juce::int64 frames, Rate r) noexcept
    {
        const auto day = framesPerDay (r);
        frames %= day;
        if (frames < 0)
            frames += day;

        if (isDropFrame (r))
        {
            const auto tens = frames / kDfFramesPer10Min;
            const auto rest = frames % kDfFramesPer10Min;
            frames += 18 * tens + (rest > 1 ? 2 * ((rest - 2) / kDfFramesPerMin) : 0);
        }

        const juce::int64 fps = nominalFps (r);
        Parts p;
        p.frames  = (int) (frames % fps);
        p.seconds = (int) ((frames / fps) % 60);
        p.minutes = (int) ((frames / (fps * 60)) % 60);
        p.hours   = (int) ((frames / (fps * 3600)) % 24);
        return p;
    }

    /** "01:00:00:00"; drop-frame marks its frames with ';': "01:00:00;00". */
    inline juce::String format (const Parts& p, Rate r)
    {
        return juce::String::formatted (isDropFrame (r) ? "%02d:%02d:%02d;%02d" : "%02d:%02d:%02d:%02d",
                                        p.hours, p.minutes, p.seconds, p.frames);
    }

    inline juce::String format (juce::int64 frames, Rate r)
    {
        return format (partsFromFrames (frames, r), r);
    }

    /** Reads "HH:MM:SS:FF" with ':', ';', '.' or ',' between the fields, or
        eight digits with none ("01000000"). Fewer fields fill from the
        right: "10:00" is ten seconds. Empty when it is not a valid label at
        this rate, such as frame 30 at 25 fps or a skipped drop-frame label. */
    inline std::optional<Parts> parse (const juce::String& text, Rate r)
    {
        auto t = text.trim();
        if (t.isEmpty())
            return std::nullopt;

        juce::StringArray fields;
        if (t.containsOnly ("0123456789") && t.length() == 8)
        {
            for (int i = 0; i < 8; i += 2)
                fields.add (t.substring (i, i + 2));
        }
        else
        {
            fields.addTokens (t, ":;.,", {});
            fields.trim();
        }

        if (fields.isEmpty() || fields.size() > 4)
            return std::nullopt;

        for (auto& f : fields)
            if (f.isEmpty() || ! f.containsOnly ("0123456789") || f.length() > 2)
                return std::nullopt;

        while (fields.size() < 4)
            fields.insert (0, "0");

        Parts p { fields[0].getIntValue(), fields[1].getIntValue(), fields[2].getIntValue(), fields[3].getIntValue() };
        if (! isValid (p, r))
            return std::nullopt;

        return p;
    }
}
