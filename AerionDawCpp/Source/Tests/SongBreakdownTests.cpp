// Break Down Song: where parts play, where the arrangement changes, which names
// are given, that a breakdown survives the cache, and (when the models are
// there) a real one of a short synthesized recording.

#include <JuceHeader.h>
#include "../AI/SongBreakdown.h"
#include "../AI/ModelRegistry.h"

class SongBreakdownTests final : public juce::UnitTest
{
public:
    SongBreakdownTests() : juce::UnitTest ("Break Down Song", "Aerion") {}

    void runTest() override
    {
        using namespace Aerion::AI;
        using namespace Aerion::AI::Listening;

        auto levelled = [] (std::initializer_list<std::pair<int, float>> parts)
        {
            std::vector<float> out;
            for (auto [seconds, db] : parts)
                out.insert (out.end(), (size_t) seconds, db);
            return out;
        };
        auto windows = [] (int n, std::initializer_list<std::pair<int, float>> classes)
        {
            Scores s;
            for (int i = 0; i < n; ++i)
            {
                auto& w = s.windows.emplace_back();
                w.fill (0.01f);
                for (auto [index, score] : classes)
                    w[(size_t) index] = score;
                s.times.push_back ({ i * hop, i * hop + window });
            }
            return s;
        };

        beginTest ("a part plays where it is heard, not where others leak into it");
        {
            const auto plays = playing (levelled ({ { 16, -70.0f }, { 20, -20.0f }, { 2, -60.0f }, { 20, -22.0f }, { 10, -90.0f } }), -14.0f);
            expectEquals ((int) plays.size(), 1, "a short rest does not split it");
            expectEquals (plays[0].getStart(), 16.0);
            expectEquals (plays[0].getEnd(), 58.0);
            expect (playing (levelled ({ { 60, -52.0f } }), -14.0f).empty(), "only leakage");
            expect (playing (levelled ({ { 60, -100.0f } }), -100.0f).empty(), "silence");
        }

        beginTest ("the sections begin where parts come and go");
        {
            const juce::StringArray names { "Drums", "Bass", "Other", "Vocals" };
            const std::vector<std::vector<float>> levels { levelled ({ { 16, -90.0f }, { 48, -18.0f } }), levelled ({ { 16, -90.0f }, { 48, -20.0f } }),
                                                           levelled ({ { 64, -20.0f } }),                 levelled ({ { 40, -90.0f }, { 24, -16.0f } }) };
            std::vector<std::vector<Seconds>> plays;
            for (auto& l : levels)
                plays.push_back (playing (l, -12.0f));
            const auto found = sections (names, levels, plays, levelled ({ { 16, -20.0f }, { 24, -14.0f }, { 24, -12.0f } }));
            expectEquals ((int) found.size(), 3);
            if (found.size() == 3)
            {
                expectWithinAbsoluteError (found[1].time.getStart(), 16.0, 1.0);
                expectWithinAbsoluteError (found[2].time.getStart(), 40.0, 1.0);
                expectEquals (found[0].parts.joinIntoString (","), juce::String ("Other"));
                expectEquals (found[2].parts.joinIntoString (","), juce::String ("Drums,Bass,Other,Vocals"));
                expect (found[0].loudnessDb < found[2].loudnessDb);
                expectEquals (found[2].time.getEnd(), 64.0, "the whole recording is covered");
            }
            expect (sections (names, levels, plays, {}).empty());
            expectEquals ((int) sections (names, { {}, {}, {}, {} }, { {}, {}, {}, {} }, levelled ({ { 3, -20.0f } })).size(), 1, "a very short file");
        }

        beginTest ("instruments are named from what a part can hold, the exact name before the general one");
        {
            const auto guitar = identify (windows (6, { { 140, 0.6f }, { 141, 0.55f }, { 162, 0.9f }, { 199, 0.05f } }), Kind::other);
            expectEquals ((int) guitar.size(), 1);
            expect (! guitar.empty() && guitar[0].name == "Electric guitar" && guitar[0].certainty() == "clearly");
            expect (! guitar.empty() && guitar[0].when.size() == 1 && guitar[0].when[0].getEnd() == 35.0);

            const auto some = identify (windows (6, { { 140, 0.3f } }), Kind::other);
            expect (some.size() == 1 && some[0].name == "Guitar" && some[0].certainty() == "probably");
            expect (identify (windows (6, { { 158, 0.3f } }), Kind::bass)[0].name == "Synth bass");
            expect (identify ({}, Kind::drums).empty());

            const auto cut = identify (windows (6, { { 153, 0.6f }, { 160, 0.2f } }), Kind::other, { { 12.0, 20.0 } });
            expect (cut.size() == 1 && cut[0].name == "Piano", "a weak relative is left out");
            expect (cut.size() == 1 && cut[0].when.size() == 1 && cut[0].when[0] == Seconds (12.0, 20.0), "only while the part plays");

            auto late = windows (20, {});
            for (size_t i = 15; i < 20; ++i)
                late.windows[i][191] = 0.8f;
            const auto violin = identify (late, Kind::other);
            expect (violin.size() == 1 && violin[0].when.size() == 1 && violin[0].when[0].getStart() == 77.5, "one that comes in late");
        }

        beginTest ("a breakdown survives the cache, and its times follow the clip");
        {
            SongBreakdown b;
            b.length = 60.0;
            b.bpm = 92.0;
            b.key = { 9, true, 0.8f, 0, false, 0.5f };
            b.mix.silent = false;
            b.mix.lufs = -9.5;
            for (auto* n : { "Drums", "Bass", "Other", "Vocals" })
                b.parts.push_back ({ n, { { 10.0, 50.0 } }, { { "Something", 0.3f, { { 10.0, 20.0 } } } }, b.mix });
            b.parts[3].plays.clear();
            b.sections.push_back ({ { 0.0, 60.0 }, { "Drums", "Bass" }, 0.0 });

            auto back = SongBreakdown::fromVar (juce::JSON::parse (juce::JSON::toString (b.toVar())));
            expect (back.has_value());
            if (! back)
                return;
            expectEquals (back->toText(), b.toText());
            expect (b.toText().contains ("92 BPM") && b.toText().contains ("A minor") && b.toText().contains ("Not heard in this song."));
            expect (! SongBreakdown::fromVar ({}) && ! SongBreakdown::fromVar (juce::JSON::parse ("{\"version\":1,\"parts\":[]}")));

            back->timing.clipStart = 100.0;    // the clip plays from 20 s in the file
            back->timing.clipLength = 20.0;
            back->timing.offset = 20.0;
            back->timing.sourceLength = 60.0;
            const auto seen = back->forAssistant();
            expectEquals ((double) seen["parts"][0]["plays_seconds"][0][0], 100.0);
            expectEquals ((double) seen["parts"][0]["plays_seconds"][0][1], 120.0);
            expectEquals (seen["parts"][0]["instruments"][0]["seconds"].size(), 0, "that was before the clip begins");
        }

        beginTest ("a whole recording, if the models are there");
        {
            ModelRegistry registry;
            if (! registry.isReady ("htdemucs") || ! registry.isReady ("efficientat") || ! OnnxRuntime::expectedLibrary().existsAsFile())
            {
                logMessage ("The models are not there; skipped.");
                return;
            }
            const juce::TemporaryFile temp;
            const auto root = temp.getFile();
            root.createDirectory();
            const auto file = root.getChildFile ("Song.wav");
            {
                constexpr double rate = 44100.0;
                juce::AudioBuffer<float> audio (2, (int) (24.0 * rate));
                juce::Random random (3);
                for (int i = 0; i < audio.getNumSamples(); ++i)
                {
                    const double t = i / rate, beat = std::fmod (t, 0.5);
                    float v = 0.0f;
                    for (double hz : { 220.0, 261.6, 329.6 })
                        v += (float) (0.08 * std::sin (juce::MathConstants<double>::twoPi * hz * t));
                    if (t >= 12.0)
                        v += (float) (0.7 * std::exp (-beat * 25.0) * std::sin (juce::MathConstants<double>::twoPi * 60.0 * beat))
                           + 0.3f * (random.nextFloat() - 0.5f) * (float) std::exp (-std::fmod (t, 0.25) * 60.0);
                    audio.setSample (0, i, v);
                    audio.setSample (1, i, v);
                }
                std::unique_ptr<juce::OutputStream> out (file.createOutputStream());
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (out.get(), rate, 2, 24, {}, 0));
                out.release();
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }
            const SongListener::Models models { registry.fileFor ("htdemucs"), registry.find ("htdemucs")->version, registry.fileFor ("efficientat") };
            AnalysisCache cache (root.getChildFile ("cache"));
            Progress progress;
            SongBreakdown b;
            b.clipName = "My clip";
            SongListener::breakDown (file, models, cache, progress, b);
            expect (b.error.isEmpty(), b.error);
            expect (b.parts.size() == 4 && ! b.parts[0].plays.empty());
            if (b.parts.size() == 4 && ! b.parts[0].plays.empty())
                expectWithinAbsoluteError (b.parts[0].plays[0].getStart(), 12.0, 1.5, "the drums come in halfway");
            expect (! b.fromCache);
            const auto text = b.toText();
            SongListener::breakDown (file, models, cache, progress, b);
            expect (b.fromCache && b.toText() == text && b.clipName == "My clip", "the second time it is known");
            root.deleteRecursively();
        }
    }
};

static SongBreakdownTests songBreakdownTests;
