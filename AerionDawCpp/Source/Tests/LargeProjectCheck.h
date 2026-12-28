#pragma once

// AerionBench --large[=<tracks>,<clips per track>,<seconds between clips>]: a big
// session. What opening, saving, editing, scrolling, zooming and undoing cost,
// and the memory it takes.

#include "MemoryCheck.h"
#include "../Views/Timeline.h"
#include "../Views/Mixer.h"
#include "../Views/Browser.h"

namespace LargeProjectCheck
{
    inline double timed (const std::function<void()>& f)
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        f();
        return juce::Time::getMillisecondCounterHiRes() - t;
    }

    inline void say (const juce::String& what, double ms)
    {
        std::cout << "  " << what.paddedRight (' ', 44) << juce::String (ms, 2).paddedLeft (' ', 10) << " ms" << std::endl;
    }

    /** The average and the longest of `times` runs. */
    inline void sayMany (const juce::String& what, int times, const std::function<void (int)>& f)
    {
        double total = 0, most = 0;
        for (int i = 0; i < times; ++i)
        {
            const double ms = timed ([&] { f (i); });
            total += ms;
            most = juce::jmax (most, ms);
        }
        std::cout << "  " << what.paddedRight (' ', 44) << juce::String (total / times, 2).paddedLeft (' ', 10) << " ms   longest "
                  << juce::String (most, 2) << " ms" << std::endl;
    }

    inline void sayMemory (const juce::String& what)
    {
        std::cout << "  " << ("memory: " + what).paddedRight (' ', 44) << juce::String (juce::roundToInt (MemoryCheck::megabytes())).paddedLeft (' ', 10) << " MB" << std::endl;
    }

    inline int run (const juce::String& arg)
    {
        namespace te = tracktion;
        auto numbers = juce::StringArray::fromTokens (arg, ",", {});
        const int tracks = numbers.size() > 0 && numbers[0].getIntValue() > 0 ? numbers[0].getIntValue() : 128;
        const int clips  = numbers.size() > 1 ? juce::jmax (1, numbers[1].getIntValue()) : 40;
        const double gap = numbers.size() > 2 ? juce::jmax (2.0, numbers[2].getDoubleValue()) : 5.0;

        std::cout << "Large project: " << tracks << " tracks, " << tracks * clips << " clips, "
                  << juce::String (clips * gap / 60.0, 1) << " minutes" << std::endl;

        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("aerion_large_check");
        folder.deleteRecursively();
        folder.createDirectory();

        // 40 recordings of 10 s, each used by many clips.
        juce::Array<juce::File> files;
        juce::Random random (1);
        for (int f = 0; f < 40; ++f)
        {
            juce::AudioBuffer<float> sound (2, 441000);
            for (int i = 0; i < sound.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    sound.setSample (c, i, (random.nextFloat() - 0.5f) * (0.1f + 0.8f * (float) ((i / 11025) % 4) / 4.0f));
            const auto file = folder.getChildFile ("recording " + juce::String (f) + ".wav");
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatWriter> w (format.createWriterFor (file.createOutputStream().release(), 44100, 2, 16, {}, 0));
            if (w == nullptr) { std::cout << "FAILED: cannot write " << file.getFullPathName() << std::endl; return 1; }
            w->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
            files.add (file);
        }

        const auto project = folder.getChildFile ("large.aerion");
        {
            AudioEngineManager engine;
            ProjectData data;
            pumpMessages (300);
            auto& edit = engine.getEdit();
            for (int t = 0; t < tracks; ++t)
            {
                auto* track = engine.addAudioTrack();
                for (int c = 0; c < clips; ++c)
                    if (auto clip = track->insertWaveClip ("Clip " + juce::String (c + 1), files[(t * 7 + c) % files.size()],
                            { { te::TimePosition::fromSeconds (c * gap), te::TimePosition::fromSeconds (c * gap + juce::jmin (gap - 0.5, 8.0)) },
                              te::TimeDuration::fromSeconds (random.nextFloat()) }, false))
                        clip->setGainDB (-6.0f);
            }
            for (int c = 0; c < 100; ++c)
                engine.addChord (c * 2.0, c * 2.0 + 2.0, c % 2 ? "Am7" : "F");
            juce::ignoreUnused (edit);
            say ("save", timed ([&] { engine.saveProject (project, &data); }));
        }
        std::cout << "  project file " << juce::File::descriptionOfSizeInBytes (project.getSize()) << std::endl;

        AudioEngineManager engine;
        ProjectData data;
        pumpMessages (1500);
        sayMemory ("empty project");
        say ("open", timed ([&] { engine.loadProject (project, &data); }));
        say ("first sync of the panels' data", timed ([&] { data.syncWithEngine (engine.getEdit()); }));
        pumpMessages (300);
        sayMemory ("opened");

        const int w = 1920, h = 1000;
        Timeline timeline (engine, data);
        timeline.setBounds (0, 0, w, h);
        Mixer mixer (engine, data);
        mixer.setBounds (0, 0, w, 320);
        Browser browser (engine);
        browser.setBounds (0, 0, 300, h);
        juce::Image picture (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
        auto paint = [&] (juce::Component& c) { juce::Graphics g (picture); c.paintEntireComponent (g, false); };

        say ("timeline, first picture", timed ([&] { paint (timeline); }));
        pumpMessagesUntil ([] { return false; }, 2500);   // the waveforms load
        paint (timeline);
        sayMany ("timeline, full picture", 20, [&] (int) { timeline.repaint(); paint (timeline); });
        sayMany ("mixer, full picture", 20, [&] (int) { mixer.repaint(); paint (mixer); });

        std::cout << "  after an edit:" << std::endl;
        sayMany ("  sync of the panels' data", 50, [&] (int) { data.syncWithEngine (engine.getEdit()); });
        sayMany ("  browser", 50, [&] (int) { browser.refresh(); });
        sayMany ("  the change itself, one clip moved", 50, [&] (int i)
        {
            auto* clip = engine.getAudioTracks()[i % tracks]->getClips()[0];
            clip->setStart (clip->getPosition().getStart() + te::TimeDuration::fromSeconds (0.1), false, true);
        });
        sayMany ("  chords looked up", 1000, [&] (int) { engine.getChords(); });
        sayMany ("undo", 1, [&] (int) { engine.getEdit().undo(); });
        sayMany ("save", 3, [&] (int) { engine.saveProject (project, &data); });

        for (int i = 0; i < 3; ++i)
        {
            say ("auto-save, what the window waits for", timed ([&] { engine.autoSave (&data); }));
            say ("  written in the background after", timed ([&] { engine.finishAutoSave (10000); }));
        }

        auto wheel = [&] (float dy, juce::ModifierKeys mods)
        {
            const auto p = timeline.getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, mods, juce::MouseInputSource::defaultPressure,
                                0, 0, 0, 0, &timeline, &timeline, now, p, now, 1, false);
            juce::MouseWheelDetails d {};
            d.deltaY = dy;
            timeline.mouseWheelMove (e, d);
        };
        sayMany ("scroll down, one step with picture", 150, [&] (int) { wheel (-0.25f, {}); paint (timeline); });
        sayMemory ("scrolled through all tracks");
        sayMany ("scroll back, one step with picture", 150, [&] (int) { wheel (0.25f, {}); paint (timeline); });
        sayMany ("zoom, one step with picture", 40, [&] (int i) { wheel (i < 20 ? 0.2f : -0.2f, juce::ModifierKeys::ctrlModifier); paint (timeline); });
        sayMany ("scroll sideways, one step with picture", 150, [&] (int) { wheel (-0.25f, juce::ModifierKeys::shiftModifier); paint (timeline); });
        pumpMessages (500);
        sayMemory ("scrolled and zoomed");

        // A long session: 5,000 edits, each its own undo step.
        const double before = MemoryCheck::megabytes();
        for (int i = 0; i < 5000; ++i)
        {
            auto* clip = engine.getAudioTracks()[i % tracks]->getClips()[(i / tracks) % clips];
            engine.getEdit().getUndoManager().beginNewTransaction();
            if (auto* sound = dynamic_cast<te::AudioClipBase*> (clip))
                sound->setGainDB (-6.0f + (float) (i % 12));
            if (i % 250 == 0) pumpMessages (5);
        }
        std::cout << "  5,000 edits to undo take " << juce::String (MemoryCheck::megabytes() - before, 1) << " MB, "
                  << engine.getEdit().getUndoManager().getNumberOfUnitsTakenUpByStoredCommands() << " units" << std::endl;

        say ("close", timed ([&] { engine.createNewProject(); data.syncWithEngine (engine.getEdit()); timeline.repaint(); paint (timeline); }));
        pumpMessages (500);
        sayMemory ("closed");

        // Opened and closed many times, with its waveforms shown: memory must level off.
        // It rises in steps for the first 30 or so, then stays (watched for 160).
        const int rounds = numbers.size() > 3 ? numbers[3].getIntValue() : 50;
        double early = 0;
        for (int i = 1; i <= rounds; ++i)
        {
            engine.loadProject (project, &data);
            data.syncWithEngine (engine.getEdit());
            timeline.repaint();
            paint (timeline);
            engine.createNewProject();
            data.syncWithEngine (engine.getEdit());
            timeline.repaint();
            paint (timeline);
            pumpMessages (20);
            if (i == rounds * 3 / 5) early = MemoryCheck::megabytes();
            if (i % 10 == 0) sayMemory ("opened and closed " + juce::String (i) + " times");
        }
        const double grown = MemoryCheck::megabytes() - early;
        const bool level = grown < 20.0;
        std::cout << "  grown after the first " << rounds * 3 / 5 << " times: " << juce::String (grown, 1) << " MB: " << (level ? "ok" : "FAILED") << std::endl;
        folder.deleteRecursively();
        return level ? 0 : 2;
    }
}
