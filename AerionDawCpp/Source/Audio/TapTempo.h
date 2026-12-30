#pragma once
#include <JuceHeader.h>

/** Works out a tempo from someone tapping along: the average of the last taps.
    Two seconds without a tap start it afresh. */
class TapTempo
{
public:
    static constexpr int kNeeded = 3;            // one stray tap or two must not change the song
    static constexpr double kPauseMs = 2000.0;   // 30 BPM is the slowest it can hear

    /** One tap at `ms`; the tempo so far, or 0 while there are too few taps. */
    double tap (double ms)
    {
        if (! taps.empty() && (ms - taps.back() > kPauseMs || ms <= taps.back()))
            taps.clear();
        taps.push_back (ms);
        if (taps.size() > 9)
            taps.erase (taps.begin());
        if ((int) taps.size() < kNeeded)
            return 0.0;
        const double bpm = 60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front());
        return juce::jlimit (30.0, 300.0, std::round (bpm * 10.0) / 10.0);
    }

    /** How many taps count so far. */
    int count() const noexcept   { return (int) taps.size(); }

private:
    std::vector<double> taps;
};
