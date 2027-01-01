#pragma once

// AerionBench --live-recording[=<picture.png>]: records two notes and a tone, and
// checks that the Timeline shows them while they are recorded, from where
// recording began and not from an earlier clip.

#include "HostedAudio.h"
#include "../Views/Timeline.h"

namespace LiveRecordingCheck
{
    inline int run (const juce::String& pictureFile)
    {
        namespace te = tracktion;
        constexpr double rate = 48000.0;
        constexpr int block = 480, w = 1200, h = 500;

        AudioEngineManager engine;
        ProjectData data;
        pumpMessages (500);
        auto& dm = engine.getEngine().getDeviceManager();
        auto& hosted = dm.getHostedAudioDeviceInterface();
        te::HostedAudioDeviceInterface::Parameters params;
        params.sampleRate = rate; params.blockSize = block; params.inputChannels = 2; params.outputChannels = 2; params.useMidiDevices = false;
        hosted.initialise (params);
        hosted.prepareToPlay (rate, block);
        dm.dispatchPendingUpdates();
        pumpMessages (300);

        juce::AudioBuffer<float> buffer (2, block);
        juce::MidiBuffer midi;
        double fed = juce::Time::getMillisecondCounterHiRes(), phase = 0.0;
        auto runFor = [&] (double ms)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
            while (juce::Time::getMillisecondCounterHiRes() < end)
            {
                for (; fed < juce::Time::getMillisecondCounterHiRes(); fed += 1000.0 * block / rate)
                {
                    for (int i = 0; i < block; ++i, phase += juce::MathConstants<double>::twoPi * 220.0 / rate)
                        for (int c = 0; c < 2; ++c) buffer.setSample (c, i, 0.7f * (float) std::sin (phase));
                    hosted.processBlock (buffer, midi);
                }
                pumpMessages (2);
            }
        };

        auto* notes = engine.addMidiTrack();
        auto* tone  = engine.addAudioTrack();
        notes->insertMIDIClip ("Earlier", { te::TimePosition(), te::TimePosition::fromSeconds (2.0) }, nullptr);
        engine.playKey (nullptr, 40, 0.5f);      // turns the input on
        engine.releaseKey (40);
        engine.setTrackArmed (notes, true);
        engine.setTrackArmed (tone, true);
        runFor (300);

        Timeline timeline (engine, data);
        timeline.setBounds (0, 0, w, h);
        juce::Image picture (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
        auto paint = [&] { juce::Graphics g (picture); timeline.paintEntireComponent (g, false); };
        engine.setTransportPosition (4.0);
        runFor (100);
        paint();                                 // the earlier clip alone: what the rows look like without a take
        const auto before = picture.createCopy();
        engine.record();
        runFor (400);
        for (int note : { 60, 67 })
        {
            engine.playKey (nullptr, note, 0.8f);
            runFor (500);
            engine.releaseKey (note);
            timeline.repaintRecordingRows();     // as the display clock does
            paint();
            runFor (200);
        }
        timeline.repaintRecordingRows();
        paint();
        if (pictureFile.isNotEmpty())
        {
            auto f = juce::File::getCurrentWorkingDirectory().getChildFile (pictureFile);
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (picture, out);
        }

        const auto take = timeline.readLiveMidiTake (*notes);
        const bool notesKept = take.active && take.notes.size() == 2 && std::abs (take.start - 4.0) < 0.05;
        int changedBefore = 0, white[2] = { 0, 0 };
        const int startX = (int) timeline.timeToX (4.0);
        auto rows = timeline.getVisibleRows();
        for (int r = 0; r < 2; ++r)
            for (int y = timeline.laneTop() + rows[(size_t) r].y + 20; y < timeline.laneTop() + rows[(size_t) r].y + 20 + 30; ++y)
                for (int x = Timeline::kHeaderWidth + 2; x < w - 40; ++x)
                {
                    const auto p = picture.getPixelAt (x, y);
                    if (x < startX - 2) changedBefore += p != before.getPixelAt (x, y);
                    else                white[r] += p.getBrightness() > 0.75f && p.getSaturation() < 0.35f;
                }
        engine.stop();
        runFor (200);

        const bool ok = notesKept && changedBefore == 0 && white[0] > 20 && white[1] > 20;
        std::cout << "live recording: notes " << take.notes.size() << " from " << take.start << " s, drawn " << white[0]
                  << " px; waveform " << white[1] << " px; changed before the take " << changedBefore << " px: "
                  << (ok ? "ok" : "FAILED") << std::endl;
        engine.getEdit().getTransport().freePlaybackContext();
        removeHostedAudio (dm);
        return ok ? 0 : 1;
    }
}
