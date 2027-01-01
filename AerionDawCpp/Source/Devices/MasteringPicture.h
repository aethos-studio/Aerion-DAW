#pragma once
#include "Pictures.h"
#include "Mastering.h"

namespace Devices
{
/** Stormcrest's picture: how the song differs from what it is measured against,
    before and after, how loud it is, and the buttons that listen to it. */
class MasteringPicture final : public Picture, public juce::FileDragAndDropTarget
{
public:
    MasteringPicture (Mastering& m, juce::Colour t) : Picture (m, t, true), master (m), spectrum (m)
    {
        setTitle ("Your song against the style");
        listen.setTooltip ("Play the loudest part of the song, then press this. It takes 20 seconds; press it again to stop sooner.");
        listen.onClick = [this] { if (master.getPhase() == Mastering::Phase::listening) master.stopListening(); else master.startListening(); };
        song.setTooltip ("Choose a finished song you like, to match yours to it. You can also drop the file here.");
        song.onClick = [this] { choose(); };
        original.setTooltip ("Hear the song without Stormcrest. Not saved, and never in an export.");
        original.onClick = [this] { master.hearOriginal = original.getToggleState(); };
        same.setTooltip ("Turns the finished song down to the loudness of the original, for a fair comparison. Not saved, and never in an export.");
        same.onClick = [this] { master.sameLoudness = same.getToggleState(); };
        for (auto* b : { &original, &same }) b->setClickingTogglesState (true);
        original.setToggleState (master.hearOriginal, juce::dontSendNotification);
        same.setToggleState (master.sameLoudness, juce::dontSendNotification);
        for (auto* b : { &listen, &song, &original, &same }) { b->setTitle (b->getButtonText()); addAndMakeVisible (*b); }
    }

    void resized() override
    {
        auto row = getLocalBounds().reduced (12, 10).removeFromBottom (30);
        listen.setBounds (row.removeFromLeft (150)); row.removeFromLeft (8);
        song.setBounds (row.removeFromLeft (150));
        same.setBounds (row.removeFromRight (130)); row.removeFromRight (8);
        original.setBounds (row.removeFromRight (110));
    }

    bool isInterestedInFileDrag (const juce::StringArray& f) override   { return isSoundFile (f); }
    void filesDropped (const juce::StringArray& f, int, int) override   { take (juce::File (f[0])); }

private:
    static constexpr int kSideW = 196, kFootH = 48;

    void take (const juce::File& f)
    {
        master.setReference (f);
        setOnce ("style", (float) Master::reference);
    }
    void choose()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a song to match", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, safe = juce::Component::SafePointer<juce::Component> (this)] (const juce::FileChooser& c)
                              { if (safe != nullptr && c.getResult() != juce::File()) take (c.getResult()); });
    }

    bool isBusy() override   { return master.getPhase() != Mastering::Phase::idle; }
    void tick() override
    {
        spectrum.update();
        meter.update (master.loudnessOut, true);
        if (const int s = index ("style"); s != std::exchange (lastStyle, s) && master.getSong().known && lastSeen && master.isLoudnessAutomatic())
            master.setUsualLoudness();   // each style has its own
        lastSeen = true;
        const auto phase = master.getPhase();
        listen.setButtonText (phase == Mastering::Phase::listening ? "Stop" : phase == Mastering::Phase::thinking ? "Working..." : master.getSong().known ? "Listen Again" : "Listen");
        listen.setEnabled (phase != Mastering::Phase::thinking);
    }

    juce::String status() const
    {
        const auto phase = master.getPhase();
        if (phase == Mastering::Phase::thinking)  return "Working out the settings...";
        if (phase == Mastering::Phase::listening) return master.getProgress() > 0 ? "Listening..." : "Waiting for sound: play the loudest part of your song.";
        if (const auto e = master.getError(); e.isNotEmpty()) return e;
        if (index ("style") == Master::reference && master.getReferenceName().isEmpty()) return "Choose a song to match with Match a Song, or drop its file here.";
        if (! master.getSong().known) return "Play the loudest part of your song and press Listen.";
        return index ("style") == Master::reference ? "The dashed line is the song you chose, the grey one your song, the bright one your song now."
                                                    : "Most songs of the style lie in the light band. The grey line is your song, the bright one your song now.";
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> r) override
    {
        auto side = r.removeFromRight ((float) kSideW);
        r.removeFromBottom ((float) kFootH);
        const float middle = r.getCentreY() + 8;
        auto x = [&] (float hz) { return Spectrum::xFor (hz, r.getWidth()); };
        auto y = [&] (float db) { return middle - juce::jlimit (-13.0f, 13.0f, db) * (r.getHeight() - 60) / 26.0f; };

        Spectrum::grid (g, r);
        area (g, spectrum.path (r), r.getBottom(), 0, r.getRight(), Theme::textMuted.withAlpha (0.3f), 0.18f);
        for (float db : { -12.0f, -6.0f, 6.0f, 12.0f })
        {
            g.setColour (Theme::border.withAlpha (0.4f)); g.drawHorizontalLine (juce::roundToInt (y (db)), 0, r.getRight());
            g.setColour (Theme::textMuted.withAlpha (0.8f)); g.setFont (uiFont (8.0f));
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db) + " dB", juce::Rectangle<float> (r.getRight() - 46, y (db) + 1, 40, 11), juce::Justification::right);
        }
        const float dashes[] = { 6, 5 };
        const auto song_ = master.getSong();
        const auto target = master.getTarget();
        if (target.known && target.spread[5] > 0)   // where most songs of the style lie
        {
            juce::Path range;
            for (int px = 0; px <= (int) r.getWidth(); px += 6)
            {
                const float up = y (between (target.spread, Spectrum::hzAt ((float) px, r.getWidth())));
                if (px == 0) range.startNewSubPath (0, up); else range.lineTo ((float) px, up);
            }
            for (int px = (int) r.getWidth(); px >= 0; px -= 6) range.lineTo ((float) px, y (-between (target.spread, Spectrum::hzAt ((float) px, r.getWidth()))));
            range.closeSubPath();
            g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillPath (range);
        }
        g.setColour (juce::Colours::white.withAlpha (0.55f)); g.drawDashedLine ({ 0, y (0), r.getRight(), y (0) }, dashes, 2, 1.2f);

        if (song_.known && target.known)
        {
            const auto plan = master.getPlan();
            auto gains = plan.tone;
            for (auto& v : gains) v *= get ("tone") * 0.01f;
            juce::Path was, is;
            for (int px = 0; px <= (int) r.getWidth(); px += 3)
            {
                const float hz = Spectrum::hzAt ((float) px, r.getWidth());
                const float before = between (song_.tone, hz) - between (target.tone, hz);
                const float after = before + Master::toneResponse (gains, hz, juce::jmax (8000.0, device.getSampleRate()));
                if (px == 0) { was.startNewSubPath (0, y (before)); is.startNewSubPath (0, y (after)); }
                else         { was.lineTo ((float) px, y (before)); is.lineTo ((float) px, y (after)); }
            }
            g.setColour (Theme::textMuted); g.strokePath (was, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
            auto filled = is; filled.lineTo (r.getRight(), y (0)); filled.lineTo (0, y (0)); filled.closeSubPath();
            g.setColour (tint.withAlpha (0.16f)); g.fillPath (filled);
            g.setColour (tint.brighter (0.2f)); g.strokePath (is, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (master.getPhase() == Mastering::Phase::listening)
        {
            const auto bar = juce::Rectangle<float> (0, 0, juce::jmin (320.0f, r.getWidth() - 60), 8).withCentre ({ r.getCentreX(), middle });
            g.setColour (Theme::bgBase); g.fillRoundedRectangle (bar.expanded (2), 6);
            g.setColour (tint); g.fillRoundedRectangle (bar.withWidth (juce::jmax (8.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, master.getProgress()))), 4);
        }

        // Level.
        g.setColour (Theme::bgPanel.withAlpha (0.75f)); g.fillRect (side.withTrimmedBottom ((float) kFootH));
        g.setColour (Theme::border); g.drawVerticalLine ((int) side.getX(), 0, side.getBottom() - (float) kFootH);
        side = side.reduced (14, 10);
        auto line = [&] (const juce::String& name, const juce::String& value, float size, juce::Colour c)
        {
            g.setColour (Theme::textMuted); g.setFont (uiFont (9.0f)); g.drawText (name, side.removeFromTop (13), juce::Justification::left);
            g.setColour (c); g.setFont (uiFont (size, true)); g.drawFittedText (value, side.removeFromTop (size * 1.55f).toNearestInt(), juce::Justification::left, 1, 0.7f);
            side.removeFromTop (4);
        };
        const float now = meter.getReadings().shortTerm;
        line ("Loudness now", std::isfinite (now) && now > -69 ? juce::String (now, 1) + " LUFS" : "-", 18.0f, Theme::textMain);
        const float less = device.gainReductionDb.load (std::memory_order_relaxed);
        line ("Peaks turned down by", juce::String (less < 0.05f ? 0.0f : less, 1) + " dB", 13.0f, less > 6 ? Theme::meterYellow : Theme::textMain);
        const int s = index ("style");
        const auto names = Master::styleNames();
        if (s == Master::reference && target.known) line ("Matched to " + juce::String (target.lufs, 1) + " LUFS", master.getReferenceName(), 11.0f, tint.brighter (0.2f));
        else if (song_.known)                       line (s == Master::automatic ? "Sounds most like" : "Matched to", s == Master::automatic ? master.getGuessText() : names[s], 13.0f, tint.brighter (0.2f));
        if (s != Master::reference && song_.known) line ("Finished songs like it", juce::String (juce::roundToInt (target.lufs)) + " LUFS", 11.0f, Theme::textMuted);
        if (song_.known) line ("Your song was", juce::String (song_.lufs, 1) + " LUFS", 11.0f, Theme::textMuted);

        hint (g, status());
    }

    /** Between the octaves in a straight line. */
    static float between (const std::array<float, Master::kTone>& v, float hz)
    {
        const float at = juce::jlimit (0.0f, (float) Master::kTone - 1.001f, std::log2 (hz / 1000.0f) + 5.0f);
        const auto i = (size_t) at;
        return v[i] + (at - (float) i) * (v[i + 1] - v[i]);
    }

    Mastering& master;
    Spectrum spectrum;
    Aerion::LoudnessMeter meter;
    juce::TextButton listen { "Listen" }, song { "Match a Song..." }, original { "Original" }, same { "Same Loudness" };
    std::unique_ptr<juce::FileChooser> chooser;
    int lastStyle = -1;
    bool lastSeen = false;
};
}
