#include "ScoreEditor.h"
#include "NeckView.h"
#include "PracticePanel.h"

// Practising with the Score: speed, loops, the fretboard or keyboard, and scales.
namespace S = Aerion::Score;
namespace te = tracktion;

namespace
{
    constexpr const char* kNeckKey = "score.neck";     // 0 off, 1 fretboard, 2 keyboard
    constexpr const char* kScaleKey = "score.scale";
}

int ScoreEditor::neckMode() const
{
    auto* s = engine.getUserSettings();
    return s != nullptr ? juce::jlimit (0, 2, s->getIntValue (kNeckKey, 0)) : 0;
}

int ScoreEditor::neckHeight() const
{
    return neck != nullptr && getHeight() >= 230 ? juce::jmin (124, getHeight() / 3) : 0;
}

void ScoreEditor::showNeck (int mode)
{
    if (auto* s = engine.getUserSettings()) s->setValue (kNeckKey, mode);
    refreshNeck();
}

/** Makes or takes away the fretboard, as the settings say. */
void ScoreEditor::refreshNeck()
{
    const bool wanted = neckMode() != 0;
    if (wanted != (neck != nullptr))
    {
        neck.reset (wanted ? new NeckView() : nullptr);
        if (neck != nullptr)
        {
            neck->onPick = [this] (int string, int pitch) { pickNote (string, pitch); };
            addAndMakeVisible (*neck);
        }
        resized();
        repaint();
    }
    if (neck == nullptr) return;
    auto* s = engine.getUserSettings();
    neck->setScale (S::RootedScale::fromText (s != nullptr ? s->getValue (kScaleKey) : juce::String()));
    updateNeck (wasPlaying);
}

void ScoreEditor::updateNeck (bool playing)
{
    if (neck == nullptr || ! neck->isVisible() || dirty || ! laidOut) return;
    neck->setStrings (neckMode() == 1 && ! instrument.drums ? open : std::vector<int>());
    std::vector<NeckView::Mark> marks;
    auto add = [&] (const Shown& n) { marks.push_back ({ neck->showsKeyboard() ? -1 : n.string, n.note->getNoteNumber() }); };
    if (playing)
    {
        for (auto& o : onsets) if (o.start <= playhead && playhead < o.end) for (int i : o.notes) add (shown[(size_t) i]);
    }
    else if (const auto chosen = host.scoreSelection(); ! chosen.isEmpty())
    {
        if (chosen.size() <= 64) for (auto& n : shown) if (chosen.contains (n.note)) add (n);
    }
    else if (const auto* o = onsetAt (cursor.at, cursor.voice))
        for (int i : o->notes) add (shown[(size_t) i]);
    neck->setMarks (std::move (marks));
}

/** A click on the fretboard: writes the note at the cursor, or takes away the one that is there. */
void ScoreEditor::pickNote (int string, int pitch)
{
    grabKeyboardFocus();
    update();
    if (string >= 0) { cursor.string = string; cursor.tab = showsTab(); }
    else             cursor.pitch = pitch;
    bool there = false;
    if (const auto* o = onsetAt (cursor.at, cursor.voice))
        for (int i : o->notes) there = there || (shown[(size_t) i].note->getNoteNumber() == pitch && (string < 0 || shown[(size_t) i].string == string));
    enterNote (pitch, string, there);
    update();
    updateNeck (false);
}

/** The selected bars, or the whole clip: where they play, and what to call them. */
std::pair<te::TimeRange, juce::String> ScoreEditor::passage()
{
    update();
    if (host.scoreSelection().size() < 2 || bars.empty()) return { clip.getPosition().time, "Whole clip" };
    const auto [a, z] = chosenBars();
    const auto& first = bars[(size_t) a];
    const auto& last = bars[(size_t) z];
    auto& ts = clip.edit.tempoSequence;
    const auto from = ts.toTime (te::BeatPosition::fromBeats (map->toBeat (first.start)));
    const auto to = ts.toTime (te::BeatPosition::fromBeats (map->toBeat (last.start) + map->beatsFor (last.start, last.length)));
    const auto name = a == z ? "Bar " + juce::String (firstBarNumber + a) : "Bars " + juce::String (firstBarNumber + a) + " to " + juce::String (firstBarNumber + z);
    return { to > from ? te::TimeRange (from, to) : te::TimeRange (from, from), name };
}

juce::String ScoreEditor::startTrainer (S::SpeedTrainer::Plan plan)
{
    const auto where = passage().first;
    if (where.getLength().inSeconds() < 0.2) return "These bars do not follow each other in the song.";
    if (engine.isRecording()) return "Stop recording first.";
    return engine.startSpeedTrainer (plan, where.getStart().inSeconds(), where.getEnd().inSeconds()) ? juce::String() : "No audio device is open.";
}

void ScoreEditor::openPractice()
{
    auto panel = std::make_unique<PracticePanel> (engine, passage().second);
    panel->onStart = [safe = juce::Component::SafePointer<ScoreEditor> (this)] (S::SpeedTrainer::Plan p)
    {
        return safe != nullptr ? safe->startTrainer (p) : juce::String ("The Score was closed.");
    };
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (practiceButtonBounds()), nullptr);
}

std::vector<S::ScaleMatch> ScoreEditor::findScalesHere()
{
    update();
    const auto chosen = host.scoreSelection();
    const bool some = chosen.size() > 2;
    const std::set<te::MidiNote*> set (chosen.begin(), chosen.end());
    std::array<double, 12> weights {};
    te::MidiNote *first = nullptr, *last = nullptr;
    if (! instrument.drums)
        for (auto& n : shown)
        {
            if (n.dead || (some && set.count (n.note) == 0)) continue;
            weights[(size_t) (n.note->getNoteNumber() % 12)] += juce::jmax (0.05, n.note->getLengthBeats().inBeats());
            if (first == nullptr || n.note->getStartBeat() < first->getStartBeat()) first = n.note;
            if (last == nullptr || n.note->getStartBeat() >= last->getStartBeat()) last = n.note;
        }
    return S::findScales (weights, first != nullptr ? first->getNoteNumber() % 12 : -1, last != nullptr ? last->getNoteNumber() % 12 : -1);
}

void ScoreEditor::showScale (S::RootedScale s)
{
    if (auto* st = engine.getUserSettings()) st->setValue (kScaleKey, s.toText());
    if (s.isValid() && neckMode() == 0) showNeck (1);
    else refreshNeck();
}

void ScoreEditor::setKeyTo (S::RootedScale s)
{
    if (! s.isValid() || ! host.canEditScore()) return;
    const int k = S::namedScales()[(size_t) s.scale].key;
    if (k < 0) return;
    update();
    host.beginScoreUndo ("Set Key");
    engine.setKeyAtIndex (engine.getKeyIndexAt (map->toBeat (cursor.at)), AudioEngineManager::ProjectKey::of (s.root, k));
    refresh();
}

void ScoreEditor::openScaleFinder()
{
    auto* st = engine.getUserSettings();
    const auto now = S::RootedScale::fromText (st != nullptr ? st->getValue (kScaleKey) : juce::String());
    auto panel = std::make_unique<ScalePanel> (findScalesHere(), now, host.scoreSelection().size() > 2 ? "the selected notes" : "this clip");
    const juce::Component::SafePointer<ScoreEditor> safe (this);
    panel->onShow = [safe] (S::RootedScale s) { if (safe != nullptr) safe->showScale (s); };
    panel->onSetKey = [safe] (S::RootedScale s) { if (safe != nullptr) safe->setKeyTo (s); };
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (practiceButtonBounds()), nullptr);
}

void ScoreEditor::showPracticeMenu()
{
    const int speed = engine.getPracticeSpeed(), mode = neckMode();
    const bool trains = engine.getSpeedTrainer().isRunning();
    juce::PopupMenu menu, speeds;
    menu.addItem (1, "Speed Trainer...");
    if (trains) menu.addItem (2, "Stop the Speed Trainer");
    for (int s = 100; s >= 25; s -= s > 50 ? 10 : 25) speeds.addItem (100 + s, juce::String (s) + "%", true, s == speed);
    menu.addSubMenu ("Playback Speed", speeds);
    menu.addItem (3, "Loop " + passage().second);
    menu.addSeparator();
    menu.addItem (4, "Fretboard", true, mode == 1);
    menu.addItem (5, "Keyboard", true, mode == 2);
    menu.addItem (6, "Find a Scale...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (practiceButtonBounds())), [safe = juce::Component::SafePointer<ScoreEditor> (this), mode] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& e = safe->engine;
        if (r >= 100)    { e.stopSpeedTrainer(); e.setPracticeSpeed (r - 100); }
        else if (r == 1) safe->openPractice();
        else if (r == 2) { e.stopSpeedTrainer(); e.stop(); }
        else if (r == 3)
        {
            const auto where = safe->passage().first;
            if (where.getLength().inSeconds() < 0.2) return safe->say ("These bars do not follow each other in the song.");
            e.stopSpeedTrainer();
            e.getEdit().getTransport().setLoopRange (where);
            if (! e.isLooping()) e.toggleLoop();
        }
        else if (r == 4) safe->showNeck (mode == 1 ? 0 : 1);
        else if (r == 5) safe->showNeck (mode == 2 ? 0 : 2);
        else if (r == 6) safe->openScaleFinder();
    });
}
