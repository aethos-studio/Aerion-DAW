// SMPTE timecode maths (Audio/Timecode.h): every rate round-trips, and
// 29.97 drop-frame skips exactly the labels it should.

#include <JuceHeader.h>
#include "../Audio/Timecode.h"

class TimecodeTests final : public juce::UnitTest
{
public:
    TimecodeTests() : juce::UnitTest ("Timecode", "Aerion") {}

    void runTest() override
    {
        using namespace Aerion::Timecode;

        beginTest ("every frame of a day round-trips through its label, at every rate");
        {
            for (int ri = 0; ri < kNumRates; ++ri)
            {
                const auto r = (Rate) ri;
                const auto day = framesPerDay (r);
                int failures = 0;

                // Every frame of the first 11 minutes (the drop-frame pattern
                // repeats every 10), then a sparse walk over the whole day.
                auto check = [&] (juce::int64 f)
                {
                    const auto p = partsFromFrames (f, r);
                    if (! isValid (p, r) || framesFromParts (p, r) != f)
                        ++failures;
                    const auto parsed = parse (format (p, r), r);
                    if (! parsed || *parsed != p)
                        ++failures;
                };

                for (juce::int64 f = 0; f < (juce::int64) nominalFps (r) * 60 * 11; ++f)
                    check (f);
                for (juce::int64 f = 0; f < day; f += 997)
                    check (f);
                check (day - 1);

                expectEquals (failures, 0, rateName (r));
            }
        }

        beginTest ("29.97 DF skips ;00 and ;01 at most minutes, never at tens");
        {
            const auto df = Rate::fps2997df;

            // 00:00:59;29 is followed by 00:01:00;02.
            expect (partsFromFrames (1799, df) == Parts { 0, 0, 59, 29 });
            expect (partsFromFrames (1800, df) == Parts { 0, 1, 0, 2 });
            // 00:09:59;29 is followed by 00:10:00;00: no drop at minute 10.
            const auto at10 = framesFromParts ({ 0, 10, 0, 0 }, df);
            expectEquals (at10, (juce::int64) 17982);
            expect (partsFromFrames (at10 - 1, df) == Parts { 0, 9, 59, 29 });

            expect (! isValid ({ 0, 1, 0, 0 }, df));
            expect (! isValid ({ 0, 1, 0, 1 }, df));
            expect (isValid ({ 0, 1, 0, 2 }, df));
            expect (isValid ({ 0, 10, 0, 0 }, df));
            expect (isValid ({ 0, 1, 1, 0 }, df), "only second 00 drops");
            expect (! parse ("00:01:00;00", df).has_value());

            // An hour of labels is 107892 frames, 3.6 ms short of an hour.
            const auto hour = framesFromParts ({ 1, 0, 0, 0 }, df);
            expectEquals (hour, (juce::int64) 107892);
            expectWithinAbsoluteError (secondsFromFrames (hour, df), 107892.0 * 1001.0 / 30000.0, 1.0e-9);
            expectWithinAbsoluteError (secondsFromFrames (hour, df), 3600.0, 0.004);
            expectEquals (format (hour, df), juce::String ("01:00:00;00"));
        }

        beginTest ("non-drop rates count straight; 23.976 runs slower than the clock");
        {
            expectEquals (format (framesFromSeconds (3723.5, Rate::fps25), Rate::fps25), juce::String ("01:02:03:12"));
            expectEquals (format (framesFromSeconds (1.0, Rate::fps30), Rate::fps30), juce::String ("00:00:01:00"));
            // 24000/1001: one labelled hour takes 3603.6 s.
            const auto hour = framesFromParts ({ 1, 0, 0, 0 }, Rate::fps23976);
            expectWithinAbsoluteError (secondsFromFrames (hour, Rate::fps23976), 3603.6, 1.0e-9);
            // A frame's own start time stays on that frame.
            for (int ri = 0; ri < kNumRates; ++ri)
                for (juce::int64 f : { 0LL, 1LL, 1799LL, 1800LL, 107891LL, 107892LL })
                    expectEquals (framesFromSeconds (secondsFromFrames (f, (Rate) ri), (Rate) ri), f);
        }

        beginTest ("labels wrap at 24 hours, and before 0");
        {
            for (int ri = 0; ri < kNumRates; ++ri)
            {
                const auto r = (Rate) ri;
                expect (partsFromFrames (framesPerDay (r), r) == Parts {});
                expect (partsFromFrames (-1, r) == Parts { 23, 59, 59, nominalFps (r) - 1 });
            }
        }

        beginTest ("parsing accepts the usual ways of typing a label");
        {
            const auto r = Rate::fps25;
            expect (*parse ("01:00:00:00", r) == Parts { 1, 0, 0, 0 });
            expect (*parse ("01000000", r)    == Parts { 1, 0, 0, 0 });
            expect (*parse ("1.2.3.4", r)     == Parts { 1, 2, 3, 4 });
            expect (*parse ("10:00", r)       == Parts { 0, 0, 10, 0 }, "fewer fields fill from the right");
            expect (*parse (" 00:00:01;05 ", r) == Parts { 0, 0, 1, 5 });
            expect (! parse ("00:00:00:25", r).has_value(), "frame 25 does not exist at 25 fps");
            expect (! parse ("24:00:00:00", r).has_value());
            expect (! parse ("00:60:00:00", r).has_value());
            expect (! parse ("1:2:3:4:5", r).has_value());
            expect (! parse ("ab:cd", r).has_value());
            expect (! parse ("", r).has_value());
        }

        beginTest ("MTC goes out only at rates Tracktion's generator sends exactly");
        {
            expect (canSendMtc (Rate::fps24) && canSendMtc (Rate::fps25) && canSendMtc (Rate::fps30));
            expect (! canSendMtc (Rate::fps23976) && ! canSendMtc (Rate::fps2997df));
        }
    }
};

static TimecodeTests timecodeTests;
