#include "ScoreEditor.h"
#include "NeckView.h"
#include "../UI/CachedLayer.h"
#include <BinaryData.h>

namespace S = Aerion::Score;
namespace te = tracktion;
using S::kQuarter;

//== Bravura ===================================================================
// The signs of written music, by their numbers in the SMuFL standard. A staff
// space is 1; the origin is where a sign sits on its line.
namespace
{
    namespace Sign
    {
        constexpr juce::juce_wchar trebleClef = 0xe050, treble8 = 0xe052, bassClef = 0xe062, bass8 = 0xe064, drumClef = 0xe069, digit = 0xe080,
            wholeHead = 0xe0a2, halfHead = 0xe0a3, blackHead = 0xe0a4, crossWhole = 0xe0a7, crossHalf = 0xe0a8, cross = 0xe0a9, circledCross = 0xe0b3,
            diamondHalf = 0xe0d9, diamond = 0xe0db, triangleHalf = 0xe0bd, triangle = 0xe0be, flagUp = 0xe240, flagDown = 0xe241,
            flat = 0xe260, natural = 0xe261, sharp = 0xe262, doubleSharp = 0xe263, doubleFlat = 0xe264, wholeRest = 0xe4e3, dot = 0xe1e7,
            tupletDigit = 0xe880, tempoQuarter = 0xeca5, noteWhole = 0xe1d2, noteHalf = 0xe1d3, noteQuarter = 0xe1d5;
    }

    const juce::Path& outlineOf (juce::juce_wchar sign)
    {
        static const auto face = juce::Typeface::createSystemTypefaceFor (BinaryData::Bravura_otf, (size_t) BinaryData::Bravura_otfSize);
        static std::map<juce::juce_wchar, juce::Path> paths;
        auto raw = [] (juce::juce_wchar c)
        {
            juce::Path p;
            if (face != nullptr)
                if (const auto g = face->getNominalGlyphForCodepoint (c))
                    face->getOutlineForGlyph (juce::TypefaceMetricsKind::portable, (int) *g, p);
            return p;
        };
        // How the outline is scaled differs between systems; the note head is 1.18 spaces wide in the font.
        static const float scale = [&] { const auto w = raw (Sign::blackHead).getBounds().getWidth(); return w > 0.0f ? 1.18f / w : 1.0f; }();
        auto it = paths.find (sign);
        if (it == paths.end())
        {
            auto p = raw (sign);
            p.applyTransform (juce::AffineTransform::scale (scale));
            it = paths.emplace (sign, std::move (p)).first;
        }
        return it->second;
    }

    constexpr float kHeadHalf = 0.59f, kStem = 3.5f;

    juce::juce_wchar headSign (S::Head h, int value)
    {
        switch (h)
        {
            case S::Head::cross:        return value == 0 ? Sign::crossWhole : value == 1 ? Sign::crossHalf : Sign::cross;
            case S::Head::circledCross: return Sign::circledCross;
            case S::Head::diamond:      return value <= 1 ? Sign::diamondHalf : Sign::diamond;
            case S::Head::triangle:     return value <= 1 ? Sign::triangleHalf : Sign::triangle;
            case S::Head::normal:       break;
        }
        return value == 0 ? Sign::wholeHead : value == 1 ? Sign::halfHead : Sign::blackHead;
    }

    constexpr const char* kZoomKey = "score.zoom";
}

//== The toolbar's buttons =====================================================
class ScoreEditor::ToolButton final : public juce::Button
{
public:
    ToolButton (const juce::String& name, const juce::String& tip, juce::juce_wchar s = 0) : juce::Button (name), sign (s)
    {
        setTooltip (tip);
        setTitle (tip.upToFirstOccurrenceOf ("  ", false, false));
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }
    void setText (const juce::String& t)   { if (t != text) { text = t; repaint(); } }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();
        g.setColour (on ? Theme::active.withAlpha (0.8f) : Theme::surface.brighter (down ? 0.15f : over ? 0.08f : 0.0f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (on ? Theme::active : Theme::border);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        g.setColour ((on ? Theme::textOn (Theme::active) : Theme::textMain).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f));
        if (sign != 0)
        {
            const auto& p = outlineOf (sign);
            const auto b = p.getBounds();
            const float scale = juce::jmin (4.4f, (r.getHeight() - 5.0f) / juce::jmax (1.0f, b.getHeight()));
            g.fillPath (p, juce::AffineTransform::translation (-b.getCentreX(), -b.getCentreY()).scaled (scale).translated (r.getCentreX(), r.getCentreY()));
        }
        else
        {
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawFittedText (text.isNotEmpty() ? text : getName(), getLocalBounds().reduced (5, 0), juce::Justification::centred, 1);
        }
    }

private:
    juce::juce_wchar sign;
    juce::String text;
};

//==============================================================================
struct ScoreEditor::Watch final : private juce::ValueTree::Listener
{
    Watch (juce::ValueTree t, std::function<void()> f) : tree (std::move (t)), changed (std::move (f))   { tree.addListener (this); }
    ~Watch() override   { tree.removeListener (this); }
    bool stale = true;
    juce::ValueTree tree;

private:
    void note()   { stale = true; changed(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override   { note(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { note(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { note(); }
    std::function<void()> changed;
};
std::optional<ScoreEditor::Arrival> ScoreEditor::arriving;

ScoreEditor::ScoreEditor (ScoreHost& h, te::MidiClip& c, AudioEngineManager& e)
    : host (h), clip (c), engine (e)
{
    if (auto* t = clip.getTrack()) trackState = t->state;
    watched = trackState;
    if (arriving && arriving->clip == clip.itemID) arrival = arriving;
    arriving.reset();
    watched.addListener (this);             // the clip and its notes are part of the track
    if (auto* s = engine.getUserSettings()) zoom = juce::jlimit (0.6f, 2.5f, (float) s->getDoubleValue (kZoomKey, 1.0));
    space = 7.0f * zoom;

    static constexpr const char* names[] { "Whole", "Half", "Quarter", "Eighth", "Sixteenth", "Thirty-second", "Sixty-fourth" };
    for (int i = 0; i < 7; ++i)
    {
        values.push_back (std::make_unique<ToolButton> (names[i], juce::String (names[i]) + " note  (+ longer, - shorter)",
                                                        i == 0 ? Sign::noteWhole : i == 1 ? Sign::noteHalf : (juce::juce_wchar) (Sign::noteQuarter + 2 * (i - 2))));
        values.back()->onClick = [this, i] { setValue (i, inputDots, inputTriplet); };
        addAndMakeVisible (*values.back());
    }
    auto add = [this] (std::unique_ptr<ToolButton>& b, const char* name, const char* tip, std::function<void()> f)
    {
        b = std::make_unique<ToolButton> (name, tip);
        b->onClick = std::move (f);
        addAndMakeVisible (*b);
    };
    dotButton = std::make_unique<ToolButton> ("Dot", "Dotted: half as long again  (.)", Sign::dot);
    dotButton->onClick = [this] { setValue (inputValue, inputDots == 0 ? 1 : 0, false); };
    addAndMakeVisible (*dotButton);
    add (tripletButton, "3", "Triplet: three in the time of two  (/)", [this] { setValue (inputValue, 0, ! inputTriplet); });
    add (voice1, "1", "First voice  (Ctrl+1)", [this] { setVoice (0); });
    add (voice2, "2", "Second voice, for a bass under a melody  (Ctrl+2)", [this] { setVoice (1); });
    add (instrumentButton, "TUNING", "What the track plays: a guitar or bass and its tuning, drums, or notation only", [this] { showInstrumentMenu(); });
    add (viewButton, "VIEW", "Tablature, notation or both, the clef, and how played notes are written", [this] { showViewMenu(); });

    add (techniqueButton, "TECHNIQUES", "Bends, slides, mutes, harmonics and the other ways to play the selected notes", [this] { showTechniqueMenu (false); });
    add (songButton, "SONG", "Repeats, endings and jumps, sections, triplet feel, lyrics and chords", [this] { showSongMenu(); });
    add (fileButton, "FILE", "Print the score, or save it as PDF, MusicXML, ASCII tab or MIDI", [this] { showFileMenu(); });
    add (practiceButton, "PRACTICE", "Slower playback, the speed trainer, a fretboard or keyboard, and scales", [this] { showPracticeMenu(); });

    scroll.setAutoHide (false);
    scroll.addListener (this);
    addAndMakeVisible (scroll);

    setWantsKeyboardFocus (true);
    setOpaque (true);
    auto* layer = new CachedLayer (*this);
    layer->setUnderlay ([] { return Theme::bgPanel; });
    layer->paintOverlay = [this] (juce::Graphics& g) { paintPlayhead (g); };
    setCachedComponentImage (layer);
    refreshNeck();
}

ScoreEditor::~ScoreEditor()
{
    watched.removeListener (this);
}

void ScoreEditor::refresh()
{
    dirty = true;
    repaint();
}

//== Settings that live on the track ===========================================
void ScoreEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&)   { refresh(); }
void ScoreEditor::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&)               { refresh(); }
void ScoreEditor::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int)
{
    if (drag == Drag::notes) { drag = Drag::none; originals.clear(); }   // the notes held may be gone
    refresh();
}

void ScoreEditor::setTrackProperty (const juce::Identifier& id, const juce::var& value, const juce::String& undoName)
{
    if (! host.canEditScore()) return;
    host.beginScoreUndo (undoName);
    auto* um = &clip.edit.getUndoManager();
    if (value.isVoid()) trackState.removeProperty (id, um);
    else                trackState.setProperty (id, value, um);
    engine.notifyEditContentChanged();
    cursorPlaced = false;
    refresh();
}

void ScoreEditor::setZoom (float z)
{
    zoom = juce::jlimit (0.6f, 2.5f, z);
    space = 7.0f * zoom;
    if (auto* s = engine.getUserSettings()) s->setValue (kZoomKey, (double) zoom);
    laidOut = false;
    repaint();
}

void ScoreEditor::showInstrumentMenu()
{
    update();
    juce::PopupMenu menu, guitars, basses, others, capo;
    const auto& list = S::tunings();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const juce::String name (list[(size_t) i].name);
        auto& to = list[(size_t) i].bass ? basses : name.contains ("Guitar") || name.contains ("String:") ? guitars : others;
        to.addItem (100 + i, name.startsWith ("Guitar: ") || name.startsWith ("Bass: ") ? name.fromFirstOccurrenceOf (": ", false, false) : name,
                    true, instrument.strings == list[(size_t) i].strings);
    }
    menu.addSectionHeader (instrument.drums ? juce::String ("Drums") : instrument.strings.empty() ? juce::String ("No tablature") : S::tuningText (instrument.strings));
    menu.addSubMenu ("Guitar", guitars);
    menu.addSubMenu ("Bass", basses);
    menu.addSubMenu ("Other", others);
    menu.addItem (1, "Custom Tuning...");
    menu.addItem (2, "Drums", true, instrument.drums);
    menu.addItem (3, "Notation Only", true, instrument.strings.empty() && ! instrument.drums);
    menu.addItem (4, "From the Track's Instrument", true, ! instrument.chosen);
    menu.addSeparator();
    for (int i = 0; i <= 12; ++i) capo.addItem (200 + i, i == 0 ? "No Capo" : "Fret " + juce::String (i), true, instrument.capo == i);
    menu.addSubMenu ("Capo", capo, ! instrument.strings.empty());
    menu.addItem (5, host.scoreSelection().isEmpty() ? "Choose All Strings Again" : "Choose Strings of Selected Notes Again", ! instrument.strings.empty() && host.canEditScore());

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*instrumentButton), [safe = juce::Component::SafePointer<ScoreEditor> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto text = [] (const std::vector<int>& strings) { juce::StringArray n; for (int s : strings) n.add (juce::String (s)); return n.joinIntoString (" "); };
        if (r >= 200)      safe->setTrackProperty (IDs::scoreCapo, r == 200 ? juce::var() : juce::var (r - 200), "Set Capo");
        else if (r >= 100) safe->setTrackProperty (IDs::scoreTuning, text (S::tunings()[(size_t) (r - 100)].strings), "Set Tuning");
        else if (r == 1)   safe->askForTuning();
        else if (r == 2)   safe->setTrackProperty (IDs::scoreTuning, "drums", "Set Tuning");
        else if (r == 3)   safe->setTrackProperty (IDs::scoreTuning, "none", "Set Tuning");
        else if (r == 4)   safe->setTrackProperty (IDs::scoreTuning, {}, "Set Tuning");
        else if (r == 5)
        {
            safe->host.beginScoreUndo ("Choose Strings");
            const auto chosen = safe->host.scoreSelection();
            for (auto* n : chosen.isEmpty() ? safe->clip.getSequence().getNotes() : chosen)
                n->state.removeProperty (IDs::scoreString, &safe->clip.edit.getUndoManager());
            safe->changed();
        }
    });
}

void ScoreEditor::askForTuning()
{
    auto* alert = new juce::AlertWindow ("Custom Tuning", "The open strings from the lowest to the highest, for example E2 A2 D3 G3 B3 E4.\nMiddle C is C4. Up to 12 strings.",
                                         juce::MessageBoxIconType::NoIcon);
    alert->addTextEditor ("strings", S::tuningText (instrument.strings));
    alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ScoreEditor> (this), alert] (int r)
    {
        const std::unique_ptr<juce::AlertWindow> owned (alert);
        if (safe == nullptr || r == 0) return;
        const auto strings = S::parseTuning (alert->getTextEditorContents ("strings"));
        if (strings.empty()) return safe->say ("This tuning could not be read, so nothing was changed.");
        juce::StringArray n;
        for (int s : strings) n.add (juce::String (s));
        safe->setTrackProperty (IDs::scoreTuning, n.joinIntoString (" "), "Set Tuning");
    }), false);
}

void ScoreEditor::showViewMenu()
{
    update();
    juce::PopupMenu menu, clef, finest;
    const auto shownClef = trackState[IDs::scoreClef].toString();
    const int f = trackState.getProperty (IDs::scoreFinest, 4);
    const bool strings = ! instrument.strings.empty();
    menu.addItem (1, "Notation and Tablature", strings, strings && view == View::both);
    menu.addItem (2, "Tablature", strings, strings && view == View::tab);
    menu.addItem (3, "Notation", strings, ! strings || view == View::staff);
    menu.addSeparator();
    clef.addItem (10, "By the Notes", true, shownClef.isEmpty());
    clef.addItem (11, "Treble", true, shownClef == "treble");
    clef.addItem (12, "Bass", true, shownClef == "bass");
    clef.addItem (13, "Both (Piano)", true, shownClef == "grand");
    menu.addSubMenu ("Clef", clef, ! instrument.drums);
    menu.addSeparator();
    menu.addSectionHeader ("Played notes are written as");
    for (int i = 0; i < 4; ++i) finest.addItem (20 + i, juce::StringArray { "1/4", "1/8", "1/16", "1/32" }[i], true, f == 1 << i);
    menu.addSubMenu ("Finest Value", finest);
    menu.addItem (30, "Triplets", true, trackState.getProperty (IDs::scoreTriplets, true));
    menu.addSeparator();
    menu.addItem (31, "Dynamics (p, mf, f)", ! instrument.drums, trackState.getProperty (IDs::scoreDynamics, false));
    menu.addItem (32, "Chord Diagrams", strings, showsDiagrams());
    menu.addSeparator();
    menu.addItem (33, "All Tracks", true, allTracks);
    menu.addItem (34, "Show Repeated Bars Once", true, setting ("score.fold", true));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*viewButton), [safe = juce::Component::SafePointer<ScoreEditor> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r <= 3)       safe->setTrackProperty (IDs::scoreView, r == 1 ? juce::var() : juce::var (r == 2 ? "tab" : "staff"), "Score View");
        else if (r <= 13) safe->setTrackProperty (IDs::scoreClef, r == 10 ? juce::var() : juce::var (r == 11 ? "treble" : r == 12 ? "bass" : "grand"), "Set Clef");
        else if (r < 30)  safe->setTrackProperty (IDs::scoreFinest, 1 << (r - 20), "Finest Value");
        else if (r == 31) safe->setTrackProperty (IDs::scoreDynamics, ! (bool) safe->trackState.getProperty (IDs::scoreDynamics, false), "Show Dynamics");
        else if (r == 32) safe->setTrackProperty (IDs::scoreDiagrams, ! safe->showsDiagrams(), "Show Chord Diagrams");
        else if (r == 33) safe->setAllTracks (! safe->allTracks);
        else if (r == 34)
        {
            if (auto* st = safe->engine.getUserSettings()) st->setValue ("score.fold", ! safe->setting ("score.fold", true));
            safe->cursorPlaced = false;
            safe->refresh();
        }
        else              safe->setTrackProperty (IDs::scoreTriplets, ! (bool) safe->trackState.getProperty (IDs::scoreTriplets, true), "Write Triplets");
    });
}

//== Writing the music =========================================================
ScoreEditor::Clef ScoreEditor::clefFor (const std::vector<int>& notes) const
{
    if (instrument.drums) return Clef::drums;
    const auto chosen = trackState[IDs::scoreClef].toString();
    if (! instrument.strings.empty())
    {
        const int low = *std::min_element (instrument.strings.begin(), instrument.strings.end());
        const bool bass = chosen.isEmpty() ? low < 30 && *std::max_element (instrument.strings.begin(), instrument.strings.end()) < 50 : chosen == "bass";
        if (low > 52) return bass ? Clef::bass : Clef::treble;
        return bass ? Clef::bass8 : Clef::treble8;   // written an octave above what sounds
    }
    if (chosen == "bass") return Clef::bass;
    if (chosen == "treble" || notes.empty()) return Clef::treble;
    double sum = 0;
    for (int n : notes) sum += shown[(size_t) n].note->getNoteNumber();
    return sum / (double) notes.size() < 57.0 ? Clef::bass : Clef::treble;
}

void ScoreEditor::update()
{
    if (dirty) collect();
    if (! laidOut) layOut();
}

void ScoreEditor::collect()
{
    dirty = false;
    laidOut = false;
    if (auto* t = clip.getTrack(); t != nullptr && t->state != watched)   // moved to another track
    {
        watched.removeListener (this);
        trackState = watched = t->state;
        watched.addListener (this);
    }
    collectSong();

    instrument = S::Instrument::of (clip.getTrack());
    name = clip.getTrack() != nullptr ? clip.getTrack()->getName() : juce::String();
    open = instrument.openPitches();
    const auto v = trackState[IDs::scoreView].toString();
    view = v == "tab" ? View::tab : v == "staff" ? View::staff : View::both;
    if (! cursorPlaced)
    {
        cursorPlaced = true;
        if (cursor.at < clipStart || cursor.at > clipEnd) cursor.at = clipStart;
        cursor.tab = showsTab();
        cursor.string = juce::jlimit (0, juce::jmax (0, (int) open.size() - 1), open.size() > 1 ? (int) open.size() - 1 : 0);
        cursor.pitch = instrument.drums ? 38 : 60;
    }
    if (! showsTab()) cursor.tab = false;
    else if (! showsStaff()) cursor.tab = true;
    cursor.string = juce::jlimit (0, juce::jmax (0, (int) open.size() - 1), cursor.string);

    std::vector<te::MidiClip*> clips { &clip };
    if (auto* t = allTracks ? clip.getClipTrack() : nullptr)
        for (auto* c : t->getClips())
            if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m != &clip) clips.push_back (m);
    collectPart (clips);
    collectOthers();
    if (drag != Drag::notes) passes = passTexts();

    instrumentButton->setText (instrument.drums ? juce::String ("DRUMS") : [this]() -> juce::String
    {
        if (instrument.strings.empty()) return "NO TAB";
        for (auto& t : S::tunings())
            if (t.strings == instrument.strings) return juce::String (t.name).fromLastOccurrenceOf (": ", false, false) + (instrument.capo > 0 ? ", capo " + juce::String (instrument.capo) : juce::String());
        return "Custom Tuning";
    }());
    for (int i = 0; i < (int) values.size(); ++i) values[(size_t) i]->setToggleState (i == inputValue, juce::dontSendNotification);
    dotButton->setToggleState (inputDots > 0, juce::dontSendNotification);
    tripletButton->setToggleState (inputTriplet, juce::dontSendNotification);
    voice1->setToggleState (cursor.voice == 0, juce::dontSendNotification);
    voice2->setToggleState (cursor.voice == 1, juce::dontSendNotification);
}

/** The bars, and what stands over them. */
void ScoreEditor::collectSong()
{
    auto& edit = clip.edit;
    auto& ts = edit.tempoSequence;
    allTracks = setting ("score.allTracks", false);
    const double from = ts.toBeats (clip.getPosition().getStart()).inBeats(), to = ts.toBeats (clip.getPosition().getEnd()).inBeats();
    map = std::make_unique<S::SongMap> (edit, setting ("score.fold", true));
    // A clip that holds only part of what is repeated is shown as it is played.
    if (map->isFolded() && ! allTracks && (from > map->playedFrom() + 1.0e-3 || to < map->playedTo() - 1.0e-3)) map = std::make_unique<S::SongMap> (edit, false);

    double end = to;
    if (allTracks)
        for (auto* t : te::getAudioTracks (edit))
            for (auto* c : t->getClips())
                if (dynamic_cast<te::MidiClip*> (c) != nullptr) end = juce::jmax (end, ts.toBeats (c->getPosition().getEnd()).inBeats());

    clipStart = map->toTicks (from);
    clipEnd = map->endTicks (to);
    if (map->isFolded() && allTracks && to < map->playedTo() - 1.0e-3)   // the bars it plays first
    {
        bool any = false;
        for (auto& b : map->bars (0, map->endTicks (map->playedTo())))
            if (const double t = map->toBeat (b.start), z = t + map->beatsFor (b.start, b.length); z > from + 1.0e-3 && t < to - 1.0e-3)
            {
                if (! any) clipStart = juce::jmax (b.start, t < from ? map->toTicks (from) : b.start);
                clipEnd = z > to + 1.0e-3 ? map->toTicks (to) : b.end();
                any = true;
            }
        if (! any) clipStart = clipEnd = map->toTicks (from);
    }
    bars = map->bars (allTracks ? 0 : clipStart + 8, juce::jmax ((allTracks ? map->endTicks (end) : clipEnd) - 8, juce::jlimit (clipStart, juce::jmax (clipStart, clipEnd), cursor.at) + 1, cursorPlaced ? cursor.at + 1 : (Ticks) 0), &firstBarNumber);
    formBars.clear();
    for (auto& b : bars) formBars.push_back (map->formBarAt (b.start));

    // The key signatures: the clip's own key, or the song's.
    const auto own = allTracks ? std::optional<Aerion::Scales::Key>() : Aerion::Scales::Key::fromText (clip.state[IDs::clipKey].toString());
    if (own)
        for (auto& b : bars) b.fifths = S::fifthsFor (own->root, Aerion::Scales::all[own->scale].notes, own->minor);
    else
    {
        const auto keys = engine.getKeyChanges();
        for (auto& b : bars)
        {
            const double at = map->toBeat (b.start);
            for (auto& k : keys)
                if (k.beat <= at + 1.0e-3 && k.key.scale != 12)
                    b.fifths = S::fifthsFor (k.key.root, Aerion::Scales::all[k.key.scale].notes, k.key.minor);
        }
    }

    chordNames.clear(); sections.clear(); tempos.clear(); feels.clear();
    if (bars.empty()) return;
    const Ticks first = bars.front().start, last = bars.back().end();
    auto beatOf = [&] (te::TimePosition t) { return ts.toBeats (t).inBeats(); };
    const auto guitar = S::Instrument::of (clip.getTrack());
    const auto strings = guitar.openPitches();
    for (auto* c : engine.getChords())
    {
        const double a = beatOf (c->getPosition().getStart()), z = beatOf (c->getPosition().getEnd());
        if (map->passAt (a) > 0) continue;
        const auto at = map->toTicks (a);
        if (map->isFolded() ? at < first || at >= last : map->toTicks (z) <= first || at >= last) continue;
        ChordName n { juce::jmax (at, first), c->getName(), {} };
        if (strings.size() > 2 && showsDiagrams())
        {
            const auto chord = Aerion::AI::Analysis::parseChord (n.name);
            n.shape = S::ChordFrets::fromText (c->state[IDs::scoreShape].toString());
            bool fits = n.shape.frets.size() == strings.size();
            if (fits && chord && chord->isChord())       // drawn for another tuning
            {
                int inChord = 0, all = 0;
                const auto notes = Aerion::AI::Analysis::chordShape (chord->quality);
                for (int p : n.shape.pitches (guitar.strings)) if (p >= 0) { ++all; inChord += (notes.required | notes.optional) >> ((p - chord->root + 120) % 12) & 1; }
                fits = inChord * 2 >= all;
            }
            if (! fits)
            {
                n.shape = {};
                if (chord)
                    if (const auto shapes = S::findShapes (*chord, guitar.strings, 1); ! shapes.empty()) n.shape = shapes.front();
            }
        }
        chordNames.push_back (std::move (n));
    }
    if (auto* mt = edit.getMarkerTrack())
        for (auto* c : mt->getClips())
            if (dynamic_cast<te::MarkerClip*> (c) != nullptr && ! (bool) c->state.getProperty (IDs::chordMarker, false))
                if (const double b = beatOf (c->getPosition().getStart()); map->passAt (b) == 0)
                    if (const auto at = map->toTicks (b); at >= first - 8 && at < last) sections.push_back ({ juce::jmax (first, at), c->getName() });
    auto now = [&] (double beat) { return map->toBeat (first) >= beat; };
    juce::String startTempo, startFeel;
    for (int i = 0; i < engine.getNumTempos(); ++i)
    {
        const double b = engine.getTempoStartBeat (i);
        const auto text = juce::String (juce::roundToInt (engine.getTempoBpm (i)));
        if (i == 0 || now (b)) startTempo = text;
        else if (map->passAt (b) == 0 && map->toTicks (b) < last) tempos.push_back ({ map->toTicks (b), text });
    }
    tempos.insert (tempos.begin(), { first, startTempo });
    auto feelText = [] (int kind) { return juce::String (kind == 8 ? "Triplet feel 1/8" : kind == 16 ? "Triplet feel 1/16" : "Straight"); };
    for (auto& f : S::feelsOf (edit))
        if (now (f.beat)) startFeel = f.kind != 0 ? feelText (f.kind) : juce::String();
        else if (map->passAt (f.beat) == 0 && map->toTicks (f.beat) < last) feels.push_back ({ map->toTicks (f.beat), feelText (f.kind) });
    if (startFeel.isNotEmpty()) feels.insert (feels.begin(), { first, startFeel });
}

/** The other tracks with MIDI clips, in the project's order. */
void ScoreEditor::collectOthers()
{
    std::vector<std::unique_ptr<Other>> now;
    myPlace = 0;
    if (allTracks)
    {
        const bool sameSong = songBefore.size() == bars.size() && foldBefore == map->isFolded()
                           && std::equal (bars.begin(), bars.end(), songBefore.begin(), [] (auto& a, auto& b) { return a.start == b.start && a.length == b.length && a.fifths == b.fifths; });
        for (auto* t : te::getAudioTracks (clip.edit))
        {
            if (t == clip.getTrack()) { myPlace = (int) now.size(); continue; }
            std::vector<te::MidiClip*> clips;
            for (auto* c : t->getClips()) if (auto* m = dynamic_cast<te::MidiClip*> (c)) clips.push_back (m);
            if (clips.empty()) continue;
            std::unique_ptr<Other> o;
            for (auto& x : others) if (x != nullptr && x->part.trackState == t->state) o = std::move (x);
            if (o == nullptr)
            {
                o = std::make_unique<Other>();
                o->part.trackState = t->state;
                o->watch = std::make_unique<Watch> (t->state, [this] { refresh(); });
            }
            if (o->watch->stale || ! sameSong)
            {
                o->watch->stale = false;
                std::swap (static_cast<ScorePart&> (*this), o->part);
                track = t;
                name = t->getName();
                instrument = S::Instrument::of (t);
                open = instrument.openPitches();
                const auto v = trackState[IDs::scoreView].toString();
                view = v == "tab" ? View::tab : v == "staff" ? View::staff : View::both;
                collectPart (clips);
                std::swap (static_cast<ScorePart&> (*this), o->part);
            }
            now.push_back (std::move (o));
        }
        songBefore = bars;
        foldBefore = map->isFolded();
    }
    others = std::move (now);
}

void ScoreEditor::collectPart (const std::vector<te::MidiClip*>& clips)
{
    auto& ts = clip.edit.tempoSequence;
    // The notes that can be heard: those inside their clip.
    shown.clear();
    lyrics.clear();
    std::vector<S::Note> notes;
    std::vector<int> fixed;
    std::set<std::pair<Ticks, int>> taken;
    std::vector<std::tuple<Ticks, int, juce::String>> words;
    const int strings = (int) open.size();
    for (auto* c : clips)
    {
        const double origin = c->getContentStartBeat().inBeats(), first = ts.toBeats (c->getPosition().getStart()).inBeats(), last = ts.toBeats (c->getPosition().getEnd()).inBeats();
        for (auto* n : c->getSequence().getNotes())
        {
            const double from = origin + n->getStartBeat().inBeats();
            if (from < first - 4.0e-4 || from >= last - 4.0e-4) continue;
            const int pass = map->passAt (from);
            if (const auto word = n->state[IDs::scoreLyric].toString(); word.isNotEmpty()) words.push_back ({ map->toTicks (from), pass, word });
            if (pass > 0) continue;
            const double start = map->toTicksExact (from) / (double) kQuarter, end = map->endOf (from, from + n->getLengthBeats().inBeats()) / (double) kQuarter;
            Shown sh;
            sh.note = n;
            sh.dead = n->state.getProperty (IDs::scoreDead, false);
            sh.technique = S::Technique::fromText (n->state[IDs::scoreTechnique].toString());
            sh.mine = c == &clip;
            shown.push_back (std::move (sh));
            notes.push_back ({ start, end - start, n->getNoteNumber(), n->state.hasProperty (IDs::scoreVoice) ? juce::jlimit (0, 1, (int) n->state[IDs::scoreVoice]) : -1 });
            int string = strings - (int) n->state.getProperty (IDs::scoreString, strings + 1);
            if (string < 0 || string >= strings || ! juce::isPositiveAndBelow (n->getNoteNumber() - open[(size_t) string], 37)
                || ! taken.insert ({ S::toTicks (start) / (kQuarter / 32), string }).second)
                string = -1;
            fixed.push_back (string);
        }
    }
    if (strings > 0)
    {
        const auto chosen = S::assignStrings (notes, fixed, open);
        for (size_t i = 0; i < shown.size(); ++i) shown[i].string = chosen[i];
    }

    // One staff, or two for a piano part that is both high and low.
    staves.clear();
    std::vector<int> all (shown.size());
    std::iota (all.begin(), all.end(), 0);
    const auto chosenClef = trackState[IDs::scoreClef].toString();
    bool grand = chosenClef == "grand";
    if (chosenClef.isEmpty())
    {
        int high = 0, low = 0;
        for (auto& n : notes) { high += n.pitch >= 62; low += n.pitch <= 52; }
        grand = instrument.piano || (high * 6 > (int) notes.size() && low * 6 > (int) notes.size());
    }
    if (grand && ! instrument.drums && strings == 0)
    {
        staves.resize (2);
        staves[1].clef = Clef::bass;
        for (int i : all) staves[notes[(size_t) i].pitch >= 60 ? 0u : 1u].notes.push_back (i);
    }
    else
    {
        staves.resize (1);
        staves[0].clef = clefFor (all);
        staves[0].notes = all;
    }

    S::Options o;
    o.finest = juce::jlimit (1, 8, (int) trackState.getProperty (IDs::scoreFinest, 4));
    o.triplets = trackState.getProperty (IDs::scoreTriplets, true);
    o.drums = instrument.drums;
    onsets.clear();
    for (auto& staff : staves)
    {
        std::vector<S::Note> mine;
        for (int i : staff.notes) mine.push_back (notes[(size_t) i]);
        staff.bars = S::write (mine, bars, o);
        for (int voice = 0; voice < 2; ++voice)
        {
            Onset* last = nullptr;
            for (auto& bar : staff.bars)
                for (auto& s : bar.voices[(size_t) voice].symbols)
                {
                    if (s.isRest()) { last = nullptr; continue; }
                    if (s.tiedBack && last != nullptr) { last->end = s.end(); continue; }
                    onsets.push_back ({ s.start, s.end(), voice, {} });
                    last = &onsets.back();
                    for (int i : s.notes) last->notes.push_back (staff.notes[(size_t) i]);
                }
        }
    }
    std::stable_sort (onsets.begin(), onsets.end(), [] (auto& a, auto& b) { return a.start != b.start ? a.start < b.start : a.voice < b.voice; });
    for (size_t i = 1; i < onsets.size();)     // both hands at once
        if (onsets[i].start == onsets[i - 1].start && onsets[i].voice == onsets[i - 1].voice)
        {
            auto& a = onsets[i - 1];
            a.end = juce::jmax (a.end, onsets[i].end);
            a.notes.insert (a.notes.end(), onsets[i].notes.begin(), onsets[i].notes.end());
            onsets.erase (onsets.begin() + (int) i);
        }
        else ++i;

    graces.clear();
    std::vector<S::Played> sequence;
    for (size_t i = 0; i < shown.size(); ++i)
    {
        S::Played p;
        p.start = notes[i].start; p.end = notes[i].start + notes[i].length; p.pitch = notes[i].pitch;
        p.string = shown[i].string; p.voice = juce::jmax (0, notes[i].voice);
        sequence.push_back (std::move (p));
    }
    const auto next = S::followers (sequence);
    for (size_t i = 0; i < shown.size(); ++i) shown[i].next = next[i];
    for (auto& o : onsets)
        for (int i : o.notes)
        {
            shown[(size_t) i].written = o.start;
            if (shown[(size_t) i].technique.grace) graces.insert (o.start);
        }
    findLoudness();
    findPedals (clips);
    for (auto& [at, pass, word] : words)
    {
        Ticks place = at, best = kQuarter / 4;
        for (auto& o : onsets) if (o.voice == 0 && std::abs (o.start - at) < best) { best = std::abs (o.start - at); place = o.start; }
        auto& lines = lyrics[place];
        while (lines.size() <= pass) lines.add ({});
        lines.set (pass, word);
    }
}

//== Laying out ================================================================
float ScoreEditor::widthOf (int bar, const Column& all, std::vector<std::pair<Ticks, float>>& columns) const
{
    const auto& b = bars[(size_t) bar];
    std::vector<Ticks> at { b.start };
    at.insert (at.end(), all.times[(size_t) bar].begin(), all.times[(size_t) bar].end());
    std::sort (at.begin(), at.end());
    at.erase (std::unique (at.begin(), at.end()), at.end());

    float x = space * 2.2f;
    for (size_t i = 0; i < at.size(); ++i)
    {
        if (all.graces.count (at[i]) > 0) x += space * 1.8f;
        columns.push_back ({ at[i], x });
        const Ticks to = i + 1 < at.size() ? at[i + 1] : b.end();
        const float quarters = (float) S::toBeats (to - at[i]);
        float w = space * juce::jmax (all.staff ? 2.7f : 2.4f, 5.6f + 1.9f * std::log2 (juce::jmax (0.05f, quarters)));
        if (auto word = all.words.find (at[i]); word != all.words.end()) w = juce::jmax (w, word->second);
        x += w;
    }
    return juce::jmax (x, space * 9.0f);
}

const S::FormBar* ScoreEditor::formBarOf (int bar) const
{
    const int i = formBars[(size_t) bar];
    return i >= 0 && map->getForm() ? &map->getForm()->bars[(size_t) i] : nullptr;
}

void ScoreEditor::layOut()
{
    laidOut = true;
    boxes.assign (bars.size(), {});
    rows.clear();
    Column all;
    all.times.resize (bars.size());
    bool grand = false, keys = false;
    int barsOf = 0;
    const auto wordFont = Theme::uiSize (space * 1.35f);
    eachPart ([&] (int)
    {
        systems.clear();
        grand = grand || staves.size() > 1;
        all.staff = all.staff || showsStaff();
        keys = keys || (showsStaff() && ! instrument.drums);
        all.graces.insert (graces.begin(), graces.end());
        for (auto& staff : staves)
            for (size_t b = 0; b < staff.bars.size() && b < bars.size(); ++b)
                for (auto& v : staff.bars[b].voices)
                    for (auto& s : v.symbols)
                        if (! s.wholeBar && ! s.hidden) all.times[b].push_back (s.start);
        for (auto& [at, lines] : lyrics)
            for (auto& word : lines)
                all.words[at] = juce::jmax (all.words[at], juce::GlyphArrangement::getStringWidth (wordFont, word) + space * 0.9f);
        ++barsOf;
    });
    if (bars.empty()) return;
    if (showsDiagrams()) for (auto& c : chordNames) if (! c.shape.isEmpty()) all.words[c.at] = juce::jmax (all.words[c.at], space * 6.4f);

    const float left = (paperWidth > 0.0f ? 2.0f : 16.0f) + (grand || barsOf > 1 ? space : 0.0f), right = paperWidth > 0.0f ? paperWidth - 2.0f : (float) scoreArea().getWidth() - 14.0f;
    auto keyWidth = [&] (int bar) { return keys ? std::abs (bars[(size_t) bar].fifths) * space * 1.0f + (bars[(size_t) bar].fifths != 0 ? space * 0.6f : 0.0f) : 0.0f; };
    auto meterNew = [&] (int bar) { return bar == 0 || bars[(size_t) bar].numerator != bars[(size_t) bar - 1].numerator || bars[(size_t) bar].denominator != bars[(size_t) bar - 1].denominator; };
    auto opens = [&] (int bar) { const auto* f = formBarOf (bar); return f != nullptr && f->opens; };
    const float clefWidth = space * 4.0f;

    std::vector<float> widths;
    for (int i = 0; i < (int) bars.size(); ++i)
    {
        widths.push_back (widthOf (i, all, boxes[(size_t) i].columns));
        if (const auto* f = formBarOf (i); f != nullptr && f->repeats > 0) widths.back() += space;
    }

    float y = space * 1.5f;
    for (int first = 0; first < (int) bars.size();)
    {
        System line;
        line.first = line.last = first;
        auto before = [&] (int bar)            // signs in front of a bar's notes
        {
            const bool start = bar == first;
            float w = start ? clefWidth + keyWidth (bar) : 0.0f;
            if (! start && bars[(size_t) bar].fifths != bars[(size_t) bar - 1].fifths) w += juce::jmax (keyWidth (bar), keyWidth (bar - 1));
            if (meterNew (bar)) w += space * 3.0f;
            if (opens (bar)) w += space * 1.5f;
            return w;
        };
        float used = before (first) + widths[(size_t) first], signs = before (first);
        for (int next = first + 1; next < (int) bars.size(); ++next)
        {
            const float w = before (next) + widths[(size_t) next];
            if (used + w > right - left) break;
            used += w;
            signs += before (next);
            line.last = next;
        }
        const float room = right - left - signs, natural = used - signs;
        const bool full = line.last + 1 < (int) bars.size() || natural > room * 0.72f;
        const float stretch = full ? room / natural : 1.0f;

        float x = left;
        for (int b = line.first; b <= line.last; ++b)
        {
            auto& box = boxes[(size_t) b];
            const float lead = before (b);
            box.x = x;
            box.width = lead + widths[(size_t) b] * stretch;
            box.showsMeter = meterNew (b);
            box.showsKey = b == first || bars[(size_t) b].fifths != bars[(size_t) b - 1].fifths;
            for (auto& c : box.columns) c.second = x + lead + c.second * juce::jmin (stretch, 1.6f) + (c.second - space * 2.2f) * juce::jmax (0.0f, stretch - 1.6f);
            x += box.width;
        }

        // What stands over the line, from the top.
        const Ticks from = bars[(size_t) line.first].start, to = bars[(size_t) line.last].end();
        auto has = [&] (auto& list) { return std::any_of (list.begin(), list.end(), [&] (auto& m) { return m.at >= from && m.at < to; }); };
        bool endings = false, signsHere = false;
        for (int b = line.first; b <= line.last; ++b)
            if (const auto* f = formBarOf (b))
            {
                endings = endings || f->endings != 0 || f->repeats > 1;
                const auto& form = *map->getForm();
                const int i = formBars[(size_t) b];
                for (int s : form.signs) signsHere = signsHere || s == i;
                for (int j : form.jumps) signsHere = signsHere || j == i;
            }
        float head = 0.0f;
        if (has (sections) || has (tempos) || has (feels) || signsHere) { line.marksY = head; head += space * 2.5f; }
        if (showsDiagrams() && std::any_of (chordNames.begin(), chordNames.end(), [&] (auto& c) { return c.at >= from && c.at < to && ! c.shape.isEmpty(); }))
        {
            line.chordY = head; head += space * 1.8f;
            line.diagramY = head; head += space * 6.2f;
        }
        else if (has (chordNames)) { line.chordY = head; head += space * 2.0f; }
        if (endings) { line.endingY = head; head += space * 1.9f; }
        line.numberY = head;

        line.lineTop = y;
        eachPart ([&] (int k)
        {
            System s = line;
            s.y = y;
            layOutSystem (s, k == 0 ? head : space * 0.2f);
            rows.push_back ({ y, y + s.height, k });
            y += s.height;
            systems.push_back (std::move (s));
        });
        eachPart ([&] (int) { systems.back().lineBottom = y; });
        if (! others.empty()) y += space * 2.0f;
        first = line.last + 1;
    }
    if (paperWidth > 0.0f) { laidOut = false; return; }
    contentHeight = y + space * 2.0f;
    scroll.setRangeLimits (0.0, juce::jmax ((double) contentHeight, (double) scoreArea().getHeight()), juce::dontSendNotification);
    scroll.setCurrentRange (scroll.getCurrentRangeStart(), scoreArea().getHeight(), juce::dontSendNotification);
    scroll.setVisible (contentHeight > (float) scoreArea().getHeight());
}

void ScoreEditor::layOutSystem (System& sys, float extraTop)
{
    float y = extraTop + space * 2.0f;          // bar numbers and chords
    if (! others.empty())                       // the part's name, clear of its notes
    {
        sys.nameY = extraTop > space ? y : extraTop;   // the first part has the header above it
        y = sys.nameY + space * 2.0f;
    }
    for (int k = 0; k < (int) staves.size() && showsStaff(); ++k)
    {
        auto& staff = staves[(size_t) k];
        const int bottom = staff.bottomStep(), top = bottom + 8;
        int highest = top + 2, lowest = bottom - 2;
        for (int b = sys.first; b <= sys.last; ++b)
        {
            auto& written = staff.bars[(size_t) b];
            const bool two = std::any_of (written.voices[1].symbols.begin(), written.voices[1].symbols.end(), [] (auto& s) { return ! s.isRest(); });
            const auto& columns = boxes[(size_t) b].columns;
            std::map<int, int> alters;            // by step, in this bar
            std::vector<std::pair<Ticks, Item>> items;
            for (int voice = 0; voice < 2; ++voice)
                for (auto& s : written.voices[(size_t) voice].symbols)
                {
                    if (s.hidden) continue;
                    Item it;
                    it.staff = k; it.voice = voice; it.bar = b; it.symbol = &s;
                    auto c = std::lower_bound (columns.begin(), columns.end(), s.start, [] (auto& a, Ticks t) { return a.first < t; });
                    it.x = s.wholeBar ? (columns.front().second + boxes[(size_t) b].x + boxes[(size_t) b].width) * 0.5f - space : c != columns.end() ? c->second : columns.back().second;
                    int middle = 0;
                    for (int i : s.notes)
                    {
                        Head h;
                        h.note = staff.notes[(size_t) i];
                        const int pitch = shown[(size_t) h.note].note->getNoteNumber();
                        if (staff.clef == Clef::drums)
                        {
                            const auto sign = S::drumSign (pitch);
                            h.step = sign.step;
                            h.shape = sign.head;
                        }
                        else
                        {
                            const auto spelt = S::spell (pitch + staff.shift(), bars[(size_t) b].fifths);
                            h.step = spelt.step;
                            h.accidental = spelt.alter;   // decided below
                        }
                        if (shown[(size_t) h.note].dead) h.shape = S::Head::cross;
                        else if (shown[(size_t) h.note].technique.harmonic != S::Harmonic::none) h.shape = S::Head::diamond;
                        it.heads.push_back (h);
                    }
                    std::sort (it.heads.begin(), it.heads.end(), [] (auto& a, auto& z) { return a.step < z.step; });
                    if (! it.heads.empty())
                    {
                        middle = it.heads.front().step + it.heads.back().step;
                        it.up = two ? voice == 0 : middle < (bottom + 4) * 2;
                        highest = juce::jmax (highest, it.heads.back().step + (it.up ? 7 : 0));
                        lowest  = juce::jmin (lowest, it.heads.front().step - (it.up ? 0 : 7));
                        if (it.up && std::any_of (it.heads.begin(), it.heads.end(), [&] (auto& h) { return shown[(size_t) h.note].technique.accent != 0; }))
                            lowest = juce::jmin (lowest, it.heads.front().step - 4);      // the accent stands under it
                    }
                    items.push_back ({ s.start, std::move (it) });
                }
            std::stable_sort (items.begin(), items.end(), [] (auto& a, auto& z) { return a.first < z.first; });

            // Accidentals hold to the end of the bar.
            for (auto& [when, it] : items)
            {
                juce::ignoreUnused (when);
                std::vector<int> columnsUsed;     // the lowest step in each column of accidentals
                for (auto h = it.heads.rbegin(); h != it.heads.rend(); ++h)
                {
                    if (staff.clef == Clef::drums) { h->accidental = 9; continue; }
                    const auto known = alters.find (h->step);
                    const int before = known != alters.end() ? known->second : S::alterInKey (h->step, bars[(size_t) b].fifths);
                    const int now = h->accidental;
                    if (it.symbol->tiedBack || now == before) { h->accidental = 9; continue; }
                    alters[h->step] = now;
                    size_t col = 0;
                    while (col < columnsUsed.size() && columnsUsed[col] - h->step < 6) ++col;
                    if (col == columnsUsed.size()) columnsUsed.push_back (h->step); else columnsUsed[col] = h->step;
                    h->accidentalX = -1.75f - 1.05f * (float) col;
                }
                // Neighbours cannot stand on the same side of the stem.
                if (it.up) { for (size_t i = 1; i < it.heads.size(); ++i) if (it.heads[i].step - it.heads[i - 1].step <= 1 && it.heads[i - 1].dx == 0.0f) it.heads[i].dx = 1.08f; }
                else for (size_t i = it.heads.size(); i-- > 1;) if (it.heads[i].step - it.heads[i - 1].step <= 1 && it.heads[i].dx == 0.0f) it.heads[i - 1].dx = -1.08f;
                sys.items.push_back (std::move (it));
            }
        }
        const float above = (float) (juce::jmin (highest, top + 14) - top) * space * 0.5f, below = (float) (bottom - juce::jmax (lowest, bottom - 14)) * space * 0.5f;
        y += above;
        sys.staffTop.push_back (y);
        y += space * 4.0f + below + space * 1.0f;
    }
    bool bends = false;
    sys.rows = techniqueRows (sys, bends);
    sys.rowTop = y;
    y += (float) sys.rows.size() * kRowSpaces * space;
    if (showsTab())
    {
        if (bends) y += space * 1.9f;
        if (! showsStaff())                     // the rhythm is written under the tab
        {
            for (int b = sys.first; b <= sys.last; ++b)
                for (int voice = 0; voice < 2; ++voice)
                    for (auto& s : staves[0].bars[(size_t) b].voices[(size_t) voice].symbols)
                    {
                        if (s.hidden) continue;
                        Item it;
                        it.voice = voice; it.bar = b; it.symbol = &s;
                        const auto& columns = boxes[(size_t) b].columns;
                        auto c = std::lower_bound (columns.begin(), columns.end(), s.start, [] (auto& a, Ticks t) { return a.first < t; });
                        it.x = s.wholeBar ? (columns.front().second + boxes[(size_t) b].x + boxes[(size_t) b].width) * 0.5f - space : c != columns.end() ? c->second : columns.back().second;
                        for (int i : s.notes) { Head h; h.note = staves[0].notes[(size_t) i]; it.heads.push_back (h); }
                        it.up = voice == 1;
                        sys.items.push_back (std::move (it));
                    }
            y += space;
        }
        sys.tabTop = y + space * 0.8f;
        y = sys.tabTop + stringGap() * (float) (open.size() - 1) + space * (showsStaff() ? 1.0f : 5.0f);
    }
    sys.bottom = showsTab() ? sys.tabTop + stringGap() * (float) (open.size() - 1) : sys.staffTop.back() + space * 4.0f;
    for (auto& [at, lines] : lyrics)
        if (at >= bars[(size_t) sys.first].start && at < bars[(size_t) sys.last].end()) sys.verses = juce::jmax (sys.verses, lines.size());
    sys.lyricTop = y + (showsTab() ? space * 0.3f : 0.0f);
    if (sys.verses > 0) y = sys.lyricTop + (float) sys.verses * space * 1.9f;
    sys.height = y + space * 1.5f;

    // The ends of the stems; those under a beam meet its line.
    if (! showsStaff()) return;
    std::map<std::tuple<int, int, int, int>, std::vector<Item*>> groups;
    for (auto& it : sys.items)
    {
        if (it.heads.empty()) continue;
        const float reach = space * (kStem + 0.6f * (float) juce::jmax (0, it.symbol->beams() - 2));
        const float middle = sys.staffTop[(size_t) it.staff] + space * 2.0f;
        const float tip = it.up ? stepY (sys, it.staff, it.heads.back().step) - sys.y - reach : stepY (sys, it.staff, it.heads.front().step) - sys.y + reach;
        it.tip = it.up ? juce::jmin (tip, middle) : juce::jmax (tip, middle);
        if (it.symbol->beam >= 0) groups[{ it.staff, it.bar, it.voice, it.symbol->beam }].push_back (&it);
    }
    for (auto& [key, group] : groups)
    {
        const bool two = std::any_of (staves[(size_t) std::get<0> (key)].bars[(size_t) std::get<1> (key)].voices[1].symbols.begin(),
                                      staves[(size_t) std::get<0> (key)].bars[(size_t) std::get<1> (key)].voices[1].symbols.end(), [] (auto& s) { return ! s.isRest(); });
        int balance = 0, extreme = 0;
        const int mid = staves[(size_t) std::get<0> (key)].bottomStep() + 4;
        for (auto* it : group)
            for (auto& h : it->heads)
            {
                balance += h.step - mid;
                if (std::abs (h.step - mid) > std::abs (extreme)) extreme = h.step - mid;
            }
        const bool up = two ? group.front()->up : (extreme != 0 ? extreme : balance) < 0;
        float most = 0.0f;
        for (auto* it : group)
        {
            if (it->up != up)                   // seconds change sides with the stem
            {
                it->up = up;
                for (auto& h : it->heads) h.dx = -h.dx;
            }
            const float reach = space * (kStem - 0.4f + 0.6f * (float) juce::jmax (0, it->symbol->beams() - 2));
            const float middle = sys.staffTop[(size_t) it->staff] + space * 2.0f;
            const float tip = up ? stepY (sys, it->staff, it->heads.back().step) - sys.y - reach : stepY (sys, it->staff, it->heads.front().step) - sys.y + reach;
            it->tip = up ? juce::jmin (tip, middle) : juce::jmax (tip, middle);
        }
        const auto *a = group.front(), *z = group.back();
        const float slope = juce::jlimit (-0.18f, 0.18f, (z->tip - a->tip) / juce::jmax (1.0f, z->x - a->x));
        for (auto* it : group)
        {
            const float line = a->tip + slope * (it->x - a->x);
            most = up ? juce::jmin (most, it->tip - line) : juce::jmax (most, it->tip - line);
        }
        const float from = a->tip + most, x0 = a->x;
        for (auto* it : group) it->tip = from + slope * (it->x - x0);
    }
}

//== Drawing ===================================================================
juce::Rectangle<int> ScoreEditor::scoreArea() const       { return getLocalBounds().withTrimmedTop (barH()).withTrimmedRight (14).withTrimmedBottom (neckHeight()); }
float ScoreEditor::stepY (const System& s, int staff, int step) const
{
    return s.y + s.staffTop[(size_t) staff] + (float) (staves[(size_t) staff].bottomStep() + 8 - step) * space * 0.5f;
}
float ScoreEditor::stringY (const System& s, int string) const
{
    return s.y + s.tabTop + (float) ((int) open.size() - 1 - string) * stringGap();
}
juce::Colour ScoreEditor::inkOf (int voice) const         { return voice == 0 ? Theme::textMain : Theme::textMain.interpolatedWith (Theme::accent, 0.65f); }

void ScoreEditor::glyph (juce::Graphics& g, juce::juce_wchar sign, float x, float y, float size) const
{
    g.fillPath (outlineOf (sign), juce::AffineTransform::scale (space * size).translated (x, y));
}

void ScoreEditor::paint (juce::Graphics& g)
{
    update();
    selected.clear();
    for (auto* n : host.scoreSelection()) selected.insert (n);

    g.fillAll (Theme::bgPanel);
    {
        const juce::Graphics::ScopedSaveState state (g);
        const auto area = scoreArea();
        if (g.reduceClipRegion (area))
        {
            const float top = (float) scroll.getCurrentRangeStart();
            g.addTransform (juce::AffineTransform::translation (0.0f, (float) area.getY() - top));
            const auto visible = g.getClipBounds().toFloat();
            eachPart ([&] (int k)
            {
                for (auto& s : systems)
                    if (s.y - space * 3.0f < visible.getBottom() && s.y + s.height + space * 3.0f > visible.getY())
                        paintSystem (g, s, k);
            });

            if (shown.empty() && ! systems.empty())
            {
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (10.0f));
                g.drawText (cursor.tab ? "Type fret numbers. Up and Down change the string, Left and Right move on, + and - change the length."
                                       : instrument.drums ? "Up and Down choose a drum, Enter writes it, Left and Right move on, + and - change the length."
                                                          : "Type the letters A to G, or double-click the staff. Left and Right move on, + and - change the length.",
                            juce::Rectangle<float> (16.0f, systems.back().y + systems.back().height, (float) area.getWidth() - 32.0f, 20.0f), juce::Justification::centredLeft);
            }
            if (drag == Drag::box && ! box.isEmpty())
            {
                g.setColour (Theme::active.withAlpha (0.15f)); g.fillRect (box);
                g.setColour (Theme::active);                   g.drawRect (box, 1.0f);
            }
        }
    }
    paintToolbar (g);
}

void ScoreEditor::paintToolbar (juce::Graphics& g)
{
    g.setColour (Theme::bgPanel.darker (0.05f));
    g.fillRect (0, 0, getWidth(), barH());
    g.setColour (Theme::border.withAlpha (0.5f));
    g.drawHorizontalLine (barH() - 1, 0.0f, (float) getWidth());

    juce::String text = message;
    if (text.isEmpty() && ! instrument.drums && cursor.tab == false && cursorPlaced)
        text = juce::MidiMessage::getMidiNoteName (cursor.pitch, true, true, 4);
    else if (text.isEmpty() && instrument.drums)
        text = S::drumSign (cursor.pitch).name != nullptr ? juce::String (S::drumSign (cursor.pitch).name) : "Note " + juce::String (cursor.pitch);
    const int beside = (barH() > kRowH ? voice2 : practiceButton)->getRight() + 10;      // room is left behind the first row's last button
    const auto area = juce::Rectangle<int> (beside, 0, getWidth() - beside - 6, kRowH);
    if (area.getWidth() > 40 && text.isNotEmpty() && (message.isEmpty() || area.getWidth() >= 220))
    {
        g.setColour (message.isNotEmpty() ? Theme::meterYellow : Theme::textMuted);
        g.setFont (Theme::uiSize (9.0f));
        g.drawFittedText (text, area, juce::Justification::centredLeft, 2);
    }
    if (message.isNotEmpty() && area.getWidth() < 220)      // no room beside the buttons: over the score
    {
        const juce::Rectangle<int> strip (0, barH(), getWidth(), 24);
        g.setColour (Theme::bgPanel.withAlpha (0.96f));
        g.fillRect (strip);
        g.setColour (Theme::meterYellow);
        g.setFont (Theme::uiSize (10.0f));
        g.drawFittedText (message, strip.reduced (10, 0), juce::Justification::centredLeft, 1);
    }
}

void ScoreEditor::paintSystem (juce::Graphics& g, const System& s, int part)
{
    const float left = boxes[(size_t) s.first].x, right = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
    const auto line = Theme::textMuted.withAlpha (0.55f);

    // What lies outside the clip cannot be written in.
    auto shade = [&] (float from, float to)
    {
        if (to <= from) return;
        g.setColour (Theme::bgBase.withAlpha (0.6f));
        g.fillRect (from, s.y, to - from, s.height);
    };
    const bool paper = paperWidth > 0.0f;
    if (! paper && ! allTracks && bars[(size_t) s.first].start < clipStart - 8) shade (left, xOf (s, clipStart) - space * 1.3f);
    if (! paper && ! allTracks && bars[(size_t) s.last].end() > clipEnd + 8) shade (clipEnd <= bars[(size_t) s.first].start ? left : xOf (s, clipEnd) - space * 1.3f, right);

    // Lines and bar lines.
    g.setColour (line);
    for (float top : s.staffTop)
        for (int i = 0; i < 5; ++i) g.fillRect (left, s.y + top + (float) i * space - 0.5f, right - left, 1.0f);
    if (showsTab())
        for (int i = 0; i < (int) open.size(); ++i) g.fillRect (left, stringY (s, i) - 0.5f, right - left, 1.0f);
    std::vector<std::pair<float, float>> blocks;
    if (! s.staffTop.empty()) blocks.push_back ({ s.y + s.staffTop.front(), s.y + s.staffTop.back() + space * 4.0f });
    if (showsTab()) blocks.push_back ({ stringY (s, (int) open.size() - 1), stringY (s, 0) });
    if (blocks.size() > 1 || s.staffTop.size() > 1) g.fillRect (left, blocks.front().first, 1.2f, blocks.back().second - blocks.front().first);
    for (int b = s.first; b <= s.last; ++b)
        for (auto [from, to] : blocks)
        {
            const float x = boxes[(size_t) b].x + boxes[(size_t) b].width;
            const bool last = b + 1 == (int) bars.size();
            if (const auto* f = formBarOf (b); f != nullptr && f->repeats > 0) continue;
            g.fillRect (x - 1.0f, from, 1.2f, to - from);
            if (last) { g.fillRect (x - space * 0.55f, from, 1.2f, to - from); g.fillRect (x - space * 0.3f, from, space * 0.3f, to - from); }
        }
    for (auto [from, to] : blocks) paintRepeats (g, s, from, to, true);

    if (! others.empty())                          // all parts of a line belong together
    {
        g.setColour (line);
        if (part == 0) g.fillRect (left, blocks.front().first, 1.2f, s.lineBottom - blocks.front().first - space * 1.5f);
        const bool edited = part == myPlace && ! paper;
        g.setColour (edited ? Theme::inkOf (Theme::active) : Theme::textMuted);
        g.setFont (Theme::uiSize (juce::jlimit (7.0f, 12.0f, 8.5f * zoom)).withStyle (edited ? juce::Font::bold : juce::Font::plain));
        g.drawText (name, juce::Rectangle<float> (left + space * 0.6f, s.y + s.nameY, 260.0f, space * 1.8f), juce::Justification::centredLeft, true);
        if (edited) { g.setColour (Theme::active); g.fillRoundedRectangle (left - space * 1.3f, blocks.front().first, 3.0f, blocks.back().second - blocks.front().first, 1.5f); }
    }
    if (part == 0) paintHeader (g, s);
    // A yellow dot: the bar is written more simply than it plays.
    g.setColour (Theme::meterYellow.withAlpha (0.8f));
    for (int b = s.first; b <= s.last && ! paper; ++b)
        if (std::any_of (staves.begin(), staves.end(), [&] (auto& staff) { return staff.bars[(size_t) b].simplified; }))
            g.fillEllipse (part == 0 ? boxes[(size_t) b].x + 5.0f + (float) juce::String (firstBarNumber + b).length() * 7.0f * juce::jmax (1.0f, zoom * 0.9f) : boxes[(size_t) b].x + 3.0f,
                           part == 0 ? s.y + s.numberY + space * 0.9f : blocks.front().first - space * 1.2f, 4.0f, 4.0f);

    for (int k = 0; k < (int) s.staffTop.size(); ++k) paintStaff (g, s, k);
    if (showsStaff()) for (int k = 0; k < (int) s.staffTop.size(); ++k) paintStaffTechniques (g, s, k);
    paintTechniqueRows (g, s);
    if (showsTab())
    {
        paintTab (g, s);
        paintTabTechniques (g, s);
    }
    paintLyrics (g, s);

    // The cursor.
    if (part != myPlace || paper) return;
    if (cursor.at >= bars[(size_t) s.first].start && cursor.at < bars[(size_t) s.last].end())
    {
        const float x = xOf (s, cursor.at);
        const auto colour = (cursor.voice == 0 ? Theme::active : Theme::accent).withAlpha (hasKeyboardFocus (true) || host.scoreSelection().isEmpty() ? 1.0f : 0.6f);
        const float y0 = blocks.front().first - space, y1 = blocks.back().second + space;
        g.setColour (colour.withAlpha (0.12f));
        g.fillRect (x - space * 1.1f, y0, space * 2.2f, y1 - y0);
        g.setColour (colour);
        if (cursor.tab && showsTab())
            g.drawRoundedRectangle (juce::Rectangle<float> (space * 2.4f, stringGap() * 1.05f).withCentre ({ x, stringY (s, cursor.string) }), 2.0f, 1.5f);
        else if (! s.staffTop.empty())
        {
            const int k = s.staffTop.size() > 1 && cursor.pitch < 60 ? 1 : 0;
            const int step = instrument.drums ? S::drumSign (cursor.pitch).step
                                              : S::spell (cursor.pitch + staves[(size_t) k].shift(), bars[(size_t) s.first].fifths).step;
            g.drawRoundedRectangle (juce::Rectangle<float> (space * 2.0f, space * 1.3f).withCentre ({ x, stepY (s, k, step) }), 2.0f, 1.5f);
        }
    }
}

void ScoreEditor::paintStaff (juce::Graphics& g, const System& s, int k)
{
    const auto& staff = staves[(size_t) k];
    const float top = s.y + s.staffTop[(size_t) k], bottom = top + space * 4.0f;

    // Clef, key and time signatures.
    for (int b = s.first; b <= s.last; ++b)
    {
        const auto& box = boxes[(size_t) b];
        const auto& bar = bars[(size_t) b];
        float x = box.x + space * 0.6f;
        g.setColour (Theme::textMain);
        if (b == s.first)
        {
            const auto sign = staff.clef == Clef::treble ? Sign::trebleClef : staff.clef == Clef::treble8 ? Sign::treble8 : staff.clef == Clef::bass ? Sign::bassClef : staff.clef == Clef::bass8 ? Sign::bass8 : Sign::drumClef;
            glyph (g, sign, x, staff.clef == Clef::drums ? top + space * 2.0f : staff.clef == Clef::bass || staff.clef == Clef::bass8 ? top + space : top + space * 3.0f);
            x += space * 3.4f;
        }
        if (box.showsKey && staff.clef != Clef::drums)
        {
            const bool bass = staff.clef == Clef::bass || staff.clef == Clef::bass8;
            static constexpr int sharps[] { 38, 35, 39, 36, 33, 37, 34 }, flats[] { 34, 37, 33, 36, 32, 35, 31 };
            const int before = b == s.first ? 0 : bars[(size_t) b - 1].fifths;
            auto draw = [&] (int fifths, juce::juce_wchar sign)
            {
                for (int i = 0; i < std::abs (fifths); ++i, x += space)
                    glyph (g, sign, x, stepY (s, k, (fifths > 0 ? sharps : flats)[i] - (bass ? 14 : 0)));
            };
            if (bar.fifths == 0 && before != 0) draw (before, Sign::natural);
            else draw (bar.fifths, bar.fifths > 0 ? Sign::sharp : Sign::flat);
            if (bar.fifths != 0 || before != 0) x += space * 0.6f;
        }
        if (box.showsMeter)
        {
            auto number = [&] (int n, float y)
            {
                const auto text = juce::String (n);
                float at = x + (text.length() == 1 ? space * 0.5f : 0.0f);
                for (int i = 0; i < text.length(); ++i, at += space * 1.35f) glyph (g, Sign::digit + (juce::juce_wchar) (text[i] - '0'), at, y);
            };
            number (bar.numerator, top + space);
            number (bar.denominator, top + space * 3.0f);
        }
    }

    std::map<std::tuple<int, int, int>, std::vector<const Item*>> groups;
    for (auto& it : s.items)
    {
        if (it.staff != k) continue;
        const auto& sym = *it.symbol;
        const bool two = it.voice == 1 || std::any_of (staff.bars[(size_t) it.bar].voices[1].symbols.begin(), staff.bars[(size_t) it.bar].voices[1].symbols.end(), [] (auto& x) { return ! x.isRest(); });
        g.setColour (inkOf (it.voice));
        if (sym.isRest())
        {
            const float y = (sym.value == 0 ? top + space : top + space * 2.0f) + (two ? (it.voice == 0 ? -space * 2.0f : space * 2.0f) : 0.0f);
            glyph (g, (juce::juce_wchar) (Sign::wholeRest + sym.value), it.x - space * kHeadHalf, y);
            for (int d = 0; d < sym.dots; ++d) glyph (g, Sign::dot, it.x + space * (0.9f + 0.6f * (float) d), y - space * 0.5f);
            continue;
        }

        // Ledger lines, heads, accidentals and dots.
        const int low = it.heads.front().step, high = it.heads.back().step, bottomStep = staff.bottomStep();
        g.setColour (Theme::textMuted.withAlpha (0.8f));
        for (int step = bottomStep - 2; step >= low; step -= 2) g.fillRect (it.x - space, stepY (s, k, step) - 0.6f, space * 2.0f, 1.2f);
        for (int step = bottomStep + 10; step <= high; step += 2) g.fillRect (it.x - space, stepY (s, k, step) - 0.6f, space * 2.0f, 1.2f);
        std::set<int> dotted;
        for (auto& h : it.heads)
        {
            const float y = stepY (s, k, h.step), x = it.x + h.dx * space;
            const bool chosen = selected.count (shown[(size_t) h.note].note) > 0;
            if (chosen)
            {
                g.setColour (Theme::active.withAlpha (0.35f));
                g.fillEllipse (juce::Rectangle<float> (space * 2.0f, space * 1.7f).withCentre ({ x, y }));
            }
            g.setColour (chosen ? Theme::inkOf (Theme::active) : inkOf (it.voice));
            glyph (g, headSign (h.shape, sym.value), x - space * kHeadHalf, y);
            if (h.accidental != 9)
                glyph (g, h.accidental == 0 ? Sign::natural : h.accidental == 1 ? Sign::sharp : h.accidental == -1 ? Sign::flat : h.accidental == 2 ? Sign::doubleSharp : Sign::doubleFlat,
                       it.x + h.accidentalX * space, y);
            for (int d = 0; d < sym.dots; ++d)
            {
                const int at = h.step % 2 == bottomStep % 2 ? h.step + (it.voice == 1 ? -1 : 1) : h.step;   // dots stand in the spaces
                if (d == 0 && ! dotted.insert (at).second) break;
                glyph (g, Sign::dot, it.x + space * (1.0f + 0.6f * (float) d), stepY (s, k, at));
            }

            // Ties, to the next chord or over the end of the line.
            if (sym.tiedOn)
            {
                float to = boxes[(size_t) s.last].x + boxes[(size_t) s.last].width - space * 0.3f;
                for (auto& other : s.items)
                    if (other.staff == k && other.voice == it.voice && other.symbol->start == sym.end() && ! other.symbol->isRest()) to = other.x - space * 0.75f;
                const bool over = two ? it.voice == 0 : ! it.up;
                const float dir = over ? -1.0f : 1.0f, from = x + space * 0.75f, y0 = y + dir * space * 0.55f, bow = juce::jmin (space * 1.1f, (to - from) * 0.25f + space * 0.3f);
                juce::Path tie;
                tie.startNewSubPath (from, y0);
                tie.quadraticTo ((from + to) * 0.5f, y0 + dir * bow * 1.6f, to, y0);
                tie.quadraticTo ((from + to) * 0.5f, y0 + dir * (bow * 1.6f - space * 0.35f), from, y0);
                g.fillPath (tie);
            }
            if (sym.tiedBack && sym.start == bars[(size_t) s.first].start)
            {
                juce::Path tie;
                const float dir = it.up ? 1.0f : -1.0f, from = x - space * 2.4f, y0 = y + dir * space * 0.55f;
                tie.startNewSubPath (from, y0); tie.quadraticTo (x - space * 1.5f, y0 + dir * space, x - space * 0.7f, y0);
                g.strokePath (tie, juce::PathStrokeType (1.3f));
            }
        }

        if (sym.value == 0) continue;
        // Stem and flag.
        g.setColour (inkOf (it.voice));
        const float x = it.x + (it.up ? kHeadHalf - 0.06f : -kHeadHalf + 0.06f) * space, thick = juce::jmax (1.0f, space * 0.13f);
        const float root = stepY (s, k, it.up ? low : high) + (it.up ? -0.15f : 0.15f) * space, tip = s.y + it.tip;
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x - thick * 0.5f, juce::jmin (root, tip), x + thick * 0.5f, juce::jmax (root, tip)));
        if (sym.beam >= 0) groups[{ it.bar, it.voice, sym.beam }].push_back (&it);
        else if (sym.beams() > 0) glyph (g, (juce::juce_wchar) ((it.up ? Sign::flagUp : Sign::flagDown) + 2 * (juce::jmin (sym.beams(), 5) - 1)), x - thick * 0.5f, tip);
    }
    for (auto& [key, group] : groups) { juce::ignoreUnused (key); paintBeams (g, s, group); }

    // Tuplet numbers.
    for (int b = s.first; b <= s.last; ++b)
        for (int voice = 0; voice < 2; ++voice)
        {
            const auto& v = staff.bars[(size_t) b].voices[(size_t) voice];
            for (int t = 0; t < (int) v.tuplets.size(); ++t)
            {
                const Item *first = nullptr, *last = nullptr;
                float y = bottom;
                bool joined = true, up = voice == 0;
                float edge = top - space * 1.2f;
                for (auto& it : s.items)
                    if (it.staff == k && it.bar == b && it.voice == voice && it.symbol->tuplet == t)
                    {
                        if (first == nullptr) { first = &it; if (! it.heads.empty()) up = it.up; }
                        last = &it;
                        joined = joined && it.symbol->beam >= 0 && it.symbol->beam == first->symbol->beam;
                    }
                if (first == nullptr) continue;
                edge = up ? top - space * 0.9f : bottom + space * 0.9f;
                for (auto& it : s.items)
                    if (it.staff == k && it.bar == b && it.voice == voice && it.symbol->tuplet == t && ! it.heads.empty())
                        edge = up ? juce::jmin (edge, s.y + it.tip - space * 0.9f) : juce::jmax (edge, s.y + it.tip + space * 0.9f);
                y = edge;
                const float x0 = first->x - space * 0.7f, x1 = last->x + space * 0.9f, mid = (x0 + x1) * 0.5f;
                g.setColour (inkOf (voice));
                glyph (g, (juce::juce_wchar) (Sign::tupletDigit + v.tuplets[(size_t) t].number), mid - space * 0.45f, y + space * 0.55f, 0.85f);
                if (! joined)
                {
                    const float hook = up ? space * 0.6f : -space * 0.6f;
                    g.fillRect (x0, y, juce::jmax (0.0f, mid - space * 0.8f - x0), 1.1f);
                    g.fillRect (mid + space * 0.8f, y, juce::jmax (0.0f, x1 - mid - space * 0.8f), 1.1f);
                    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0, juce::jmin (y, y + hook), x0 + 1.1f, juce::jmax (y, y + hook)));
                    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x1 - 1.1f, juce::jmin (y, y + hook), x1, juce::jmax (y, y + hook)));
                }
            }
        }
}

void ScoreEditor::paintBeams (juce::Graphics& g, const System& s, const std::vector<const Item*>& group)
{
    if (group.size() < 2) return;
    const bool tabOnly = ! showsStaff(), up = group.front()->up;
    const float side = tabOnly ? 0.0f : (up ? kHeadHalf - 0.06f : -kHeadHalf + 0.06f) * space;
    const float x0 = group.front()->x + side, y0 = s.y + group.front()->tip;
    const float slope = (group.back()->tip - group.front()->tip) / juce::jmax (1.0f, group.back()->x - group.front()->x);
    const float thick = space * 0.5f, dir = up ? 1.0f : -1.0f;
    auto bar = [&] (float from, float to, int level)
    {
        const float offset = dir * (float) level * space * 0.75f + (up ? 0.0f : -thick);
        juce::Path p;
        p.addQuadrilateral (from, y0 + (from - x0) * slope + offset, to, y0 + (to - x0) * slope + offset,
                            to, y0 + (to - x0) * slope + offset + thick, from, y0 + (from - x0) * slope + offset + thick);
        g.fillPath (p);
    };
    g.setColour (inkOf (group.front()->voice));
    for (int level = 0; level < 5; ++level)
        for (size_t i = 0; i < group.size();)
        {
            if (group[i]->symbol->beams() <= level) { ++i; continue; }
            size_t j = i;
            while (j + 1 < group.size() && group[j + 1]->symbol->beams() > level) ++j;
            const float from = group[i]->x + side;
            if (j > i) bar (from - 0.5f, group[j]->x + side + 0.5f, level);
            else if (i + 1 == group.size() || (i > 0 && group[i]->symbol->start % (kQuarter / 2) != 0)) bar (from - space * 1.1f, from + 0.5f, level);
            else bar (from - 0.5f, from + space * 1.1f, level);
            i = j + 1;
        }
}

void ScoreEditor::paintTab (juce::Graphics& g, const System& s)
{
    const float first = boxes[(size_t) s.first].x;
    const int strings = (int) open.size();
    const auto font = Theme::uiSize (space * 1.18f).withStyle (juce::Font::bold);

    // T A B
    g.setColour (Theme::textMuted);
    const float height = stringGap() * (float) (strings - 1);
    g.setFont (Theme::uiSize (juce::jmin (space * 1.8f, height / 4.0f)).withStyle (juce::Font::bold));
    for (int i = 0; i < 3; ++i)
        g.drawText (juce::String::charToString ((juce::juce_wchar) "TAB"[i]), juce::Rectangle<float> (space * 2.0f, height / 3.0f).withCentre ({ first + space * 1.8f, stringY (s, strings - 1) + height * ((float) i + 0.5f) / 3.0f }), juce::Justification::centred, false);

    std::map<std::tuple<int, int, int>, std::vector<const Item*>> groups;
    const bool rhythm = ! showsStaff();
    if (rhythm)
        for (int b = s.first; b <= s.last; ++b)
            if (boxes[(size_t) b].showsMeter)
            {
                float x = boxes[(size_t) b].x + space * (b == s.first ? 4.2f : 1.0f);
                g.setColour (Theme::textMain);
                const float mid = stringY (s, strings - 1) + height * 0.5f;
                auto number = [&] (int n, float y) { float at = x; for (auto c : juce::String (n)) { glyph (g, Sign::digit + (juce::juce_wchar) (c - '0'), at, y, 1.2f); at += space * 1.6f; } };
                number (bars[(size_t) b].numerator, mid - space * 1.2f);
                number (bars[(size_t) b].denominator, mid + space * 1.2f);
            }

    for (auto& it : s.items)
    {
        const auto& sym = *it.symbol;
        g.setFont (font);
        for (auto& h : it.heads)
        {
            const auto& n = shown[(size_t) h.note];
            const bool chosen = selected.count (n.note) > 0, playable = n.string >= 0;
            const float y = stringY (s, playable ? n.string : 0);
            auto text = ! playable ? juce::MidiMessage::getMidiNoteName (n.note->getNoteNumber(), true, true, 4) : n.dead ? juce::String ("x") : juce::String (n.note->getNoteNumber() - open[(size_t) n.string]);
            if (playable && n.technique.harmonic != S::Harmonic::none && ! n.dead) text = "<" + text + ">";
            if (sym.tiedBack || n.technique.ghost) text = "(" + text + ")";
            const float w = juce::GlyphArrangement::getStringWidth (font, text) + space * 0.5f;
            const auto r = juce::Rectangle<float> (w, stringGap() * 0.92f).withCentre ({ it.x, y });
            g.setColour (chosen ? Theme::active : Theme::bgPanel);
            g.fillRoundedRectangle (r, 2.0f);
            g.setColour (chosen ? Theme::textOn (Theme::active) : ! playable ? Theme::meterRed : inkOf (it.voice).withMultipliedAlpha (sym.tiedBack ? 0.55f : 1.0f));
            g.drawText (text, r.expanded (4.0f, 2.0f), juce::Justification::centred, false);
        }
        if (! rhythm) continue;

        // The rhythm: first voice below the strings, second above.
        const bool up = it.voice == 1;
        const float edge = up ? stringY (s, strings - 1) - space * 0.9f : stringY (s, 0) + space * 0.9f, dir = up ? -1.0f : 1.0f;
        const float tip = edge + dir * space * 2.6f;
        const_cast<Item&> (it).tip = tip - s.y;
        g.setColour (inkOf (it.voice).withMultipliedAlpha (0.85f));
        if (sym.isRest())
        {
            glyph (g, (juce::juce_wchar) (Sign::wholeRest + sym.value), it.x - space * 0.5f, up ? edge - space : (stringY (s, 0) + stringY (s, strings - 1)) * 0.5f);
            continue;
        }
        if (sym.value >= 1)
        {
            const float from = sym.value == 1 ? edge + dir * space * 1.4f : edge;
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (it.x - 0.6f, juce::jmin (from, tip), it.x + 0.6f, juce::jmax (from, tip)));
        }
        for (int d = 0; d < sym.dots; ++d) glyph (g, Sign::dot, it.x + space * (0.5f + 0.5f * (float) d), edge + dir * space * 1.6f);
        if (sym.beam >= 0) groups[{ it.bar, it.voice, sym.beam }].push_back (&it);
        else if (sym.beams() > 0) glyph (g, (juce::juce_wchar) ((up ? Sign::flagUp : Sign::flagDown) + 2 * (juce::jmin (sym.beams(), 5) - 1)), it.x - 0.6f, tip, 0.8f);
        if (const int t = sym.tuplet; t >= 0)
        {
            const auto& v = staves[0].bars[(size_t) it.bar].voices[(size_t) it.voice];
            const auto& tuplet = v.tuplets[(size_t) t];
            if (&v.symbols[(size_t) tuplet.first] == &sym)
            {
                float to = it.x;
                for (auto& other : s.items) if (other.bar == it.bar && other.voice == it.voice && other.symbol == &v.symbols[(size_t) tuplet.last]) to = other.x;
                glyph (g, (juce::juce_wchar) (Sign::tupletDigit + tuplet.number), (it.x + to) * 0.5f - space * 0.4f, tip + (up ? -space * 0.4f : space * 1.4f), 0.8f);
            }
        }
    }
    for (auto& [key, group] : groups) { juce::ignoreUnused (key); paintBeams (g, s, group); }
}

//== Places ====================================================================
juce::Point<float> ScoreEditor::toContent (juce::Point<float> p) const
{
    return { p.x, p.y - (float) barH() + (float) scroll.getCurrentRangeStart() };
}

const ScoreEditor::System* ScoreEditor::systemAt (float y) const
{
    for (auto& s : systems)
        if (y < juce::jmax (s.y + s.height, s.lineBottom)) return &s;
    return systems.empty() ? nullptr : &systems.back();
}

const ScoreEditor::System* ScoreEditor::systemOf (Ticks t) const
{
    for (auto& s : systems)
        if (t < bars[(size_t) s.last].end()) return t >= bars[(size_t) s.first].start ? &s : nullptr;
    return nullptr;
}

float ScoreEditor::xOf (const System& s, Ticks t) const
{
    for (int b = s.first; b <= s.last; ++b)
    {
        if (t >= bars[(size_t) b].end() && b < s.last) continue;
        const auto& box = boxes[(size_t) b];
        Ticks from = box.columns.front().first;
        float x = box.columns.front().second;
        for (size_t i = 1; i <= box.columns.size(); ++i)
        {
            const bool end = i == box.columns.size();
            const Ticks to = end ? bars[(size_t) b].end() : box.columns[i].first;
            const float next = end ? box.x + box.width : box.columns[i].second;
            if (t <= to || end)
                return x + (next - x) * juce::jlimit (0.0f, 1.0f, (float) (t - from) / (float) juce::jmax ((Ticks) 1, to - from));
            from = to; x = next;
        }
    }
    return boxes[(size_t) s.last].x + boxes[(size_t) s.last].width;
}

ScoreEditor::Ticks ScoreEditor::ticksAt (const System& s, float x, bool snapToNotes) const
{
    int b = s.first;
    while (b < s.last && x >= boxes[(size_t) b].x + boxes[(size_t) b].width) ++b;
    const auto& box = boxes[(size_t) b];
    const auto& bar = bars[(size_t) b];
    if (snapToNotes)
        for (auto& [t, at] : box.columns)
            if (std::abs (at - x) < space * 1.25f) return t;
    Ticks from = bar.start;
    float x0 = box.columns.front().second;
    Ticks exact = bar.start;
    for (size_t i = 1; i <= box.columns.size(); ++i)
    {
        const bool end = i == box.columns.size();
        const Ticks to = end ? bar.end() : box.columns[i].first;
        const float x1 = end ? box.x + box.width : box.columns[i].second;
        if (x < x1 || end)
        {
            exact = from + (Ticks) ((float) (to - from) * juce::jlimit (0.0f, 1.0f, (x - x0) / juce::jmax (1.0f, x1 - x0)));
            break;
        }
        from = to; x0 = x1;
    }
    const Ticks grid = juce::jmin (inputLength(), bar.beat());
    return juce::jmin (bar.start + (Ticks) std::llround ((double) (exact - bar.start) / (double) grid) * grid, bar.end() - 1 < bar.start ? bar.start : bar.start + (bar.length - 1) / grid * grid);
}

juce::Rectangle<float> ScoreEditor::boundsOf (const System& s, const Item& it, const Head& h, bool tab) const
{
    if (tab)
        return juce::Rectangle<float> (space * 2.0f, stringGap()).withCentre ({ it.x, stringY (s, juce::jmax (0, shown[(size_t) h.note].string)) });
    return juce::Rectangle<float> (space * 1.6f, space * 1.2f).withCentre ({ it.x + h.dx * space, stepY (s, it.staff, h.step) });
}

int ScoreEditor::noteAt (juce::Point<float> p, bool& onTab) const
{
    const auto* s = systemAt (p.y);
    if (s == nullptr) return -1;
    for (bool tab : { true, false })
        if (tab ? showsTab() : showsStaff())
            for (auto& it : s->items)
                for (auto& h : it.heads)
                    if (boundsOf (*s, it, h, tab).contains (p)) { onTab = tab; return h.note; }
    return -1;
}

/** Only notes of the clip that is edited can be selected. */
void ScoreEditor::choose (const juce::Array<te::MidiNote*>& notes)
{
    juce::Array<te::MidiNote*> own;
    for (auto& n : shown) if (n.mine && notes.contains (n.note)) own.add (n.note);
    host.setScoreSelection (own);
}

double ScoreEditor::clipBeat (Ticks t) const              { return map->toBeat (t) - clip.getContentStartBeat().inBeats(); }
double ScoreEditor::getCursorBeat()                       { update(); return juce::jmax (0.0, clipBeat (cursor.at)); }

//== The cursor ================================================================
const ScoreEditor::Onset* ScoreEditor::onsetAt (Ticks t, int voice) const
{
    for (auto& o : onsets) if (o.start == t && o.voice == voice) return &o;
    return nullptr;
}

ScoreEditor::Ticks ScoreEditor::nextOnset (Ticks t, int voice) const
{
    for (auto& o : onsets) if (o.voice == voice && o.start > t) return o.start;
    return std::numeric_limits<Ticks>::max();
}

ScoreEditor::Ticks ScoreEditor::inputLength() const
{
    const Ticks t = S::lengthOf (inputValue, inputDots);
    return inputTriplet ? t * 2 / 3 : t;
}

void ScoreEditor::moveCursor (Ticks to, bool extend)
{
    const Ticks from = cursor.at;
    cursor.at = juce::jmax (clipStart, to);
    typedFret = -1;
    if (cursor.at >= bars.back().end() || (! allTracks && cursor.at < bars.back().start && bars.back().start >= clipEnd - 8)) collect();   // a bar more, or fewer, is shown
    if (extend)
    {
        if (selectionAnchor < 0) selectionAnchor = from;
        const Ticks a = juce::jmin (selectionAnchor, cursor.at), z = juce::jmax (selectionAnchor, cursor.at);
        juce::Array<te::MidiNote*> chosen;
        for (auto& o : onsets) if (o.start >= a && o.start <= z) for (int n : o.notes) chosen.add (shown[(size_t) n].note);
        choose (chosen);
    }
    else
    {
        selectionAnchor = -1;
        selectUnderCursor();
    }
    showCursor();
    repaint();
}

void ScoreEditor::selectUnderCursor()
{
    juce::Array<te::MidiNote*> chosen;
    if (auto* o = onsetAt (cursor.at, cursor.voice))
        for (int n : o->notes)
            if (cursor.tab ? shown[(size_t) n].string == cursor.string : shown[(size_t) n].note->getNoteNumber() == cursor.pitch)
                chosen.add (shown[(size_t) n].note);
    choose (chosen);
}

void ScoreEditor::stepCursor (int direction, bool extend)
{
    const Ticks at = cursor.at, length = inputLength();
    if (direction > 0)
    {
        const auto* here = onsetAt (at, cursor.voice);
        Ticks to = juce::jmin (here != nullptr ? here->end : at + length, nextOnset (at, cursor.voice));
        for (auto& b : bars) if (at < b.end() && here == nullptr) { to = juce::jmin (to, b.end()); break; }
        return moveCursor (to, extend);
    }
    Ticks to = clipStart;
    for (auto& b : bars) if (b.start < at) to = juce::jmax (to, b.start);
    for (auto& o : onsets)
        if (o.voice == cursor.voice && o.start < at)
            to = juce::jmax (to, o.end >= at ? o.start : juce::jmax (o.end, o.start));
    if (at - length > to)                       // through rests, one value at a time
        to = at - length;
    moveCursor (to, extend);
}

void ScoreEditor::moveLine (int direction)
{
    if (cursor.tab)
    {
        if (cursor.string == (int) open.size() - 1 && direction > 0 && showsStaff())   // from the top string up to the staff
        {
            cursor.tab = false;
            cursor.pitch = open.back();
        }
        else cursor.string = juce::jlimit (0, (int) open.size() - 1, cursor.string + direction);
    }
    else if (instrument.drums)
    {
        const auto& list = S::drumSigns();
        int i = 0;
        while (i < (int) list.size() - 1 && list[(size_t) i].pitch != cursor.pitch) ++i;
        cursor.pitch = list[(size_t) juce::jlimit (0, (int) list.size() - 1, i + direction)].pitch;
    }
    else
    {
        const auto& bar = bars[(size_t) juce::jlimit (0, (int) bars.size() - 1, (int) (std::upper_bound (bars.begin(), bars.end(), cursor.at, [] (Ticks t, auto& b) { return t < b.start; }) - bars.begin()) - 1)];
        const int step = S::spell (cursor.pitch, bar.fifths).step + direction, pitch = S::pitchOf (step, bar.fifths);
        if (showsTab() && direction < 0 && ! open.empty() && pitch < *std::min_element (open.begin(), open.end()))
        {
            cursor.tab = true;
            cursor.string = (int) open.size() - 1;
        }
        else cursor.pitch = juce::jlimit (12, 115, pitch);
    }
    typedFret = -1;
    selectionAnchor = -1;
    selectUnderCursor();
    repaint();
}

void ScoreEditor::showCursor()
{
    update();
    if (const auto* s = systemOf (cursor.at))
    {
        const double top = scroll.getCurrentRangeStart(), h = scoreArea().getHeight();
        if (s->y < top)                                     scroll.setCurrentRangeStart (juce::jmax (0.0, (double) s->y - 4.0));
        else if (s->y + s->height > top + h && s->height < h) scroll.setCurrentRangeStart (s->y + s->height - h + 4.0);
    }
}

//== Editing ===================================================================
void ScoreEditor::say (const juce::String& m)
{
    message = m;
    startTimer (4000);
    repaint();
}

void ScoreEditor::timerCallback()
{
    stopTimer();
    message.clear();
    repaint();
}

void ScoreEditor::sound (int pitch)
{
    if (engine.isRecording()) return;
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (track == nullptr) return;
    track->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, pitch, 0.7f), te::MPESourceID());
    juce::Timer::callAfterDelay (350, [target = te::SafeSelectable<te::AudioTrack> (track), pitch]
    {
        if (auto* t = target.get()) t->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, pitch), te::MPESourceID());
    });
}

void ScoreEditor::changed()
{
    host.scoreEdited();
    refresh();
}

/** Makes the clip long enough for a note that ends here: by whole bars, unless another clip follows. */
bool ScoreEditor::reach (Ticks end)
{
    if (end <= clipEnd + 8) return true;
    if (clip.isLooping()) { say ("The clip loops here. Make it longer in the Timeline first."); return false; }
    auto& ts = clip.edit.tempoSequence;
    const auto last = map->bars (end - 1, end).front();
    const auto to = ts.toTime (te::BeatPosition::fromBeats (map->toBeat (last.start) + map->beatsFor (last.start, last.length)));
    if (auto* track = clip.getClipTrack())
        for (auto* c : track->getClips())
            if (c != &clip && c->getPosition().getStart() < to - te::TimeDuration::fromSeconds (0.001) && c->getPosition().getStart() >= clip.getPosition().getEnd() - te::TimeDuration::fromSeconds (0.001))
            {
                say ("The next clip on the track begins here.");
                return false;
            }
    clip.setEnd (to, true);
    clipEnd = last.end();
    return true;
}

void ScoreEditor::reachBeat (double beat)
{
    update();
    reach (map->toTicks (clip.getContentStartBeat().inBeats() + beat));
}

/** With all tracks shown, the track's other clips are there too. Only a click opens them. */
bool ScoreEditor::belongsElsewhere (const Onset* o)
{
    if (o == nullptr || std::any_of (o->notes.begin(), o->notes.end(), [this] (int i) { return shown[(size_t) i].mine; })) return false;
    say ("These notes are in another clip. Click one to open it.");
    return true;
}

bool ScoreEditor::enterNote (int pitch, int string, bool toggle, bool sameStep)
{
    if (! host.canEditScore() || pitch < 0 || pitch > 127) return false;
    update();
    if (cursor.at >= clipEnd - 8 && clip.isLooping()) { say ("The clip loops here. Make it longer in the Timeline first."); return false; }
    if (belongsElsewhere (onsetAt (cursor.at, cursor.voice))) return false;

    auto* um = &clip.edit.getUndoManager();
    auto& seq = clip.getSequence();
    if (! sameStep) host.beginScoreUndo ("Write Note");
    te::MidiNote* target = nullptr;
    auto mark = [&] (te::MidiNote& n)
    {
        if (string >= 0) n.state.setProperty (IDs::scoreString, (int) open.size() - string, um);
        n.state.removeProperty (IDs::scoreDead, um);
        if (cursor.voice == 1) n.state.setProperty (IDs::scoreVoice, 1, um);
    };

    const auto* here = onsetAt (cursor.at, cursor.voice);
    if (here != nullptr)
    {
        for (int i : here->notes)
        {
            auto& n = shown[(size_t) i];
            if (n.mine && (string >= 0 ? n.string == string : n.note->getNoteNumber() == pitch)) target = n.note;
        }
        if (target != nullptr && toggle)
        {
            seq.removeNote (*target, um);
            host.setScoreSelection ({});
            changed();
            return true;
        }
        if (target != nullptr) target->setNoteNumber (pitch, um);
        else
        {
            const auto own = std::find_if (here->notes.begin(), here->notes.end(), [this] (int i) { return shown[(size_t) i].mine; });
            const auto& first = *shown[(size_t) *own].note;
            target = seq.addNote (pitch, first.getStartBeat(), first.getLengthBeats(), first.getVelocity(), 0, um);
        }
    }
    else
    {
        const Ticks end = juce::jmin (cursor.at + inputLength(), nextOnset (cursor.at, cursor.voice));
        if (! reach (end)) return false;
        const double from = clipBeat (cursor.at);
        if (from < -1.0e-6) return false;
        if (! instrument.drums)                 // a note still sounding in this voice stops here
            for (auto& o : onsets)
                if (o.voice == cursor.voice && o.start < cursor.at)
                    for (int i : o.notes)
                        if (auto& n = *shown[(size_t) i].note; n.getEndBeat().inBeats() > from + 1.0e-4 && n.getStartBeat().inBeats() < from - 1.0e-3 && shown[(size_t) i].mine)
                            n.setStartAndLength (n.getStartBeat(), te::BeatDuration::fromBeats (from - n.getStartBeat().inBeats()), um);
        target = seq.addNote (pitch, te::BeatPosition::fromBeats (juce::jmax (0.0, from)), te::BeatDuration::fromBeats (map->beatsFor (cursor.at, end - cursor.at)), 100, 0, um);
    }
    if (target == nullptr) return false;
    mark (*target);
    host.setScoreSelection ({ target });
    if (string < 0) cursor.pitch = pitch;
    sound (pitch);
    changed();
    return true;
}

bool ScoreEditor::enterFret (int digit)
{
    update();
    const auto now = juce::Time::getMillisecondCounter();
    int fret = digit;
    bool second = false;
    if (typedFret > 0 && now - typedAt < 1000)
        if (const int two = typedFret * 10 + digit; instrument.drums ? two < 100 : two <= 36) { fret = two; second = true; }
    typedFret = fret;
    typedAt = now;
    if (instrument.drums)                       // drums by their General MIDI number, as in Guitar Pro
    {
        if (fret < 27) return true;             // the first digit
        typedFret = -1;
        cursor.pitch = fret;
        enterNote (fret, -1);
        return true;
    }
    if (! cursor.tab || open.empty()) return false;
    const int keep = typedFret;
    // Both digits are one note, and one step to undo.
    typedWritten = enterNote (open[(size_t) cursor.string] + fret, cursor.string, false, second && typedWritten);
    typedFret = keep;
    return true;
}

bool ScoreEditor::enterLetter (int letter)
{
    if (cursor.tab || instrument.drums) return false;
    update();
    int fifths = 0;
    for (auto& b : bars) if (b.start <= cursor.at) fifths = b.fifths;
    // The nearest one to where the cursor is.
    const int step = S::spell (cursor.pitch, fifths).step;
    int best = letter;
    for (int o = 0; o < 10; ++o) if (std::abs (o * 7 + letter - step) < std::abs (best - step)) best = o * 7 + letter;
    enterNote (S::pitchOf (best, fifths), -1);
    return true;
}

void ScoreEditor::setValue (int value, int dots, bool triplet)
{
    update();
    inputValue = juce::jlimit (0, 6, value);
    inputDots = dots;
    inputTriplet = triplet;
    applyLength();
    dirty = true;
    repaint();
}

/** Gives the selected notes, or the chord at the cursor, the chosen length. They end where the next one begins. */
void ScoreEditor::applyLength()
{
    std::set<te::MidiNote*> chosen;
    for (auto* n : host.scoreSelection()) chosen.insert (n);
    const auto* here = onsetAt (cursor.at, cursor.voice);
    if (chosen.size() <= 1 && here != nullptr)
    {
        chosen.clear();
        for (int i : here->notes) if (shown[(size_t) i].mine) chosen.insert (shown[(size_t) i].note);
    }
    if (chosen.empty() || ! host.canEditScore() || instrument.drums) return;

    auto* um = &clip.edit.getUndoManager();
    bool begun = false, shorter = false;
    for (auto& o : onsets)
    {
        const Ticks end = juce::jmin (o.start + inputLength(), nextOnset (o.start, o.voice), juce::jmax (clipEnd, o.end));
        for (int i : o.notes)
            if (auto* n = shown[(size_t) i].note; chosen.count (n) > 0)
            {
                const double length = map->beatsFor (o.start, end - o.start);
                if (std::abs (n->getLengthBeats().inBeats() - length) < 1.0e-6) continue;
                if (! begun) host.beginScoreUndo ("Note Length");
                begun = true;
                shorter = shorter || end < o.start + inputLength();
                n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (length), um);
            }
    }
    if (! begun) return;
    if (shorter) say ("A note ends where the next one begins. Insert makes room.");
    changed();
}

/** Tie: the note before on this string goes on through the cursor. */
void ScoreEditor::tieHere()
{
    update();
    if (! host.canEditScore() || onsetAt (cursor.at, cursor.voice) != nullptr) return;
    const Onset* before = nullptr;
    for (auto& o : onsets) if (o.voice == cursor.voice && o.start < cursor.at && o.end == cursor.at) before = &o;
    if (before == nullptr) return say ("There is no note right before the cursor to tie to.");
    if (belongsElsewhere (before)) return;
    const Ticks end = juce::jmin (cursor.at + inputLength(), nextOnset (cursor.at, cursor.voice));
    host.beginScoreUndo ("Tie Note");
    if (! reach (end)) return;
    for (int i : before->notes)
    {
        if (! shown[(size_t) i].mine) continue;
        auto& n = *shown[(size_t) i].note;
        n.setStartAndLength (n.getStartBeat(), te::BeatDuration::fromBeats (n.getLengthBeats().inBeats() + map->beatsFor (cursor.at, end - cursor.at)), &clip.edit.getUndoManager());
    }
    changed();
}

/** Insert: everything from the cursor on moves later by the chosen length; or earlier, over what is at the cursor. */
void ScoreEditor::shiftTime (bool insert)
{
    update();
    if (! host.canEditScore()) return;
    if (map->isFolded()) return say ("Time cannot be moved while repeated bars are shown once. Turn that off under VIEW first.");
    const Ticks length = inputLength();
    juce::Array<te::MidiNote*> gone, moved;
    Ticks last = 0;
    for (auto& o : onsets)
        for (int i : o.notes)
        {
            if (o.start < cursor.at || ! shown[(size_t) i].mine) continue;
            if (! insert && o.start < cursor.at + length) { gone.add (shown[(size_t) i].note); continue; }
            moved.add (shown[(size_t) i].note);
            last = juce::jmax (last, o.end);
        }
    if (gone.isEmpty() && moved.isEmpty()) return;
    host.beginScoreUndo (insert ? "Insert Time" : "Remove Time");
    if (insert && ! reach (last + length)) return;
    auto* um = &clip.edit.getUndoManager();
    for (auto* n : gone) clip.getSequence().removeNote (*n, um);
    const double origin = clip.getContentStartBeat().inBeats();
    for (auto* n : moved)
    {
        const double from = map->toTicksExact (origin + n->getStartBeat().inBeats()), to = map->toTicksExact (origin + n->getEndBeat().inBeats());
        auto beat = [&] (double t) { const auto whole = (Ticks) std::floor (t); return map->toBeat (whole) + (t - (double) whole) * (map->toBeat (whole + 1) - map->toBeat (whole)); };
        const double shift = (double) (insert ? length : -length), start = beat (from + shift);
        n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, start - origin)), te::BeatDuration::fromBeats (beat (to + shift) - start), um);
    }
    changed();
    dirty = true;
    update();
    selectUnderCursor();
}

/** The same notes on the next string. */
void ScoreEditor::changeStrings (int direction)
{
    update();
    if (open.empty() || ! host.canEditScore()) return;
    std::set<te::MidiNote*> chosen;
    for (auto* n : host.scoreSelection()) chosen.insert (n);
    std::vector<std::pair<te::MidiNote*, int>> to;
    for (auto& o : onsets)
        for (int i : o.notes)
        {
            auto& n = shown[(size_t) i];
            if (chosen.count (n.note) == 0) continue;
            const int string = n.string + direction, pitch = n.note->getNoteNumber();
            if (! juce::isPositiveAndBelow (string, (int) open.size()) || ! juce::isPositiveAndBelow (pitch - open[(size_t) string], 37)) return say ("The note cannot be played on that string.");
            for (int j : o.notes)
                if (shown[(size_t) j].string == string && chosen.count (shown[(size_t) j].note) == 0) return say ("That string already plays another note.");
            to.push_back ({ n.note, string });
        }
    if (to.empty()) return;
    host.beginScoreUndo ("Change String");
    for (auto& [n, string] : to) n->state.setProperty (IDs::scoreString, (int) open.size() - string, &clip.edit.getUndoManager());
    if (to.size() == 1 && cursor.tab) cursor.string = to.front().second;
    changed();
}

void ScoreEditor::setVoice (int voice)
{
    update();
    const auto chosen = host.scoreSelection();
    if (chosen.size() > 1 && host.canEditScore())
    {
        host.beginScoreUndo ("Change Voice");
        for (auto* n : chosen) n->state.setProperty (IDs::scoreVoice, voice, &clip.edit.getUndoManager());
        changed();
    }
    cursor.voice = voice;
    dirty = true;
    repaint();
}

bool ScoreEditor::keyPressed (const juce::KeyPress& key)
{
    update();
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    const bool command = mods.isCommandDown() || mods.isCtrlDown(), alt = mods.isAltDown(), shift = mods.isShiftDown();
    const int across = code == juce::KeyPress::rightKey ? 1 : code == juce::KeyPress::leftKey ? -1 : 0;
    const int along = code == juce::KeyPress::upKey ? 1 : code == juce::KeyPress::downKey ? -1 : 0;

    if (across != 0 && ! alt)
    {
        if (! command) { stepCursor (across, shift); return true; }
        Ticks to = across > 0 ? bars.back().end() : clipStart;   // by bars
        for (auto& b : bars)
            if (across > 0 ? b.start > cursor.at && b.start < to : b.start < cursor.at && b.start > to) to = b.start;
        moveCursor (to, shift);
        return true;
    }
    if (along != 0)
    {
        if (alt)          changeStrings (along);
        else if (shift || command)
        {
            host.transposeScore (along * (command ? 12 : 1));
            if (const auto s = host.scoreSelection(); s.size() == 1 && ! cursor.tab) cursor.pitch = s[0]->getNoteNumber();
        }
        else moveLine (along);
        return true;
    }
    if (code == juce::KeyPress::homeKey) { moveCursor (clipStart, shift); return true; }
    if (code == juce::KeyPress::endKey)
    {
        Ticks to = clipStart;
        for (auto& o : onsets) to = juce::jmax (to, o.start);
        moveCursor (to, shift);
        return true;
    }
    if (code == juce::KeyPress::insertKey) { shiftTime (true); return true; }
   #if JUCE_MAC
    const bool isDelete = code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey;   // the key labelled Delete on a Mac is Backspace
   #else
    const bool isDelete = code == juce::KeyPress::deleteKey;
   #endif
    if (isDelete && shift) { shiftTime (false); return true; }
    if (code == juce::KeyPress::returnKey && ! cursor.tab && ! command && ! alt) { enterNote (cursor.pitch, -1, true); return true; }
    if (command && ! alt && ! shift && (code == '1' || code == '2')) { setVoice (code - '1'); return true; }
    if (command || alt) return false;

    const auto c = key.getTextCharacter();
    if (techniqueKey (c, shift)) return true;
    const int numpad = code >= juce::KeyPress::numberPad0 && code <= juce::KeyPress::numberPad9 ? code - juce::KeyPress::numberPad0 : -1;
    if (numpad >= 0 || (c >= '0' && c <= '9')) return enterFret (numpad >= 0 ? numpad : (int) (c - '0'));
    if (c == '+' || c == '=' || code == juce::KeyPress::numberPadAdd)       { setValue (inputValue - 1, inputDots, inputTriplet); return true; }
    if (c == '-' || code == juce::KeyPress::numberPadSubtract)              { setValue (inputValue + 1, inputDots, inputTriplet); return true; }
    if (c == '.' || c == ',' || code == juce::KeyPress::numberPadDecimalPoint) { setValue (inputValue, inputDots == 0 ? 1 : 0, false); return true; }
    if (c == '/' || code == juce::KeyPress::numberPadDivide)                { setValue (inputValue, 0, ! inputTriplet); return true; }
    const auto lower = juce::CharacterFunctions::toLowerCase (c);
    if (lower == 'l' && ! shift) { tieHere(); return true; }
    if (lower >= 'a' && lower <= 'g' && ! shift) return enterLetter ("\5\6\0\1\2\3\4"[lower - 'a']);
    return false;
}

//== The mouse =================================================================
int ScoreEditor::pitchOfLine (int step) const
{
    int fifths = 0;
    for (auto& b : bars) if (b.start <= cursor.at) fifths = b.fifths;
    return S::pitchOf (step, fifths);
}

int ScoreEditor::partAt (float y) const
{
    for (auto& r : rows) if (y < r.bottom) return r.part;
    return rows.empty() ? 0 : rows.back().part;
}

/** Edits the clip that lies there, when it is not this one. */
bool ScoreEditor::openClipAt (int part, juce::Point<float> p)
{
    if (! allTracks || systems.empty()) return false;
    const double beat = map->toBeat (ticksAt (*systemAt (p.y), p.x, true));
    auto& ts = clip.edit.tempoSequence;
    auto* t = part == myPlace ? clip.getClipTrack() : dynamic_cast<te::ClipTrack*> (others[(size_t) (part < myPlace ? part : part - 1)]->part.track);
    if (t == nullptr) return false;
    te::MidiClip* best = nullptr;
    double nearest = 1.0e12;
    for (auto* c : t->getClips())
        if (auto* m = dynamic_cast<te::MidiClip*> (c))
        {
            const double from = ts.toBeats (c->getPosition().getStart()).inBeats(), to = ts.toBeats (c->getPosition().getEnd()).inBeats();
            const double away = beat < from ? from - beat : beat >= to - 1.0e-6 ? beat - to + 1.0e-3 : 0.0;
            if (away < nearest || (away == nearest && m == &clip)) { nearest = away; best = m; }
        }
    if (best == nullptr || best == &clip) return false;
    arriving = Arrival { best->itemID, scroll.getCurrentRangeStart(), p };
    host.openScoreClip (*best);
    return true;
}

void ScoreEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (e.y < barH()) return;
    update();
    press (toContent (e.position), e.mods);
}

void ScoreEditor::press (juce::Point<float> p, juce::ModifierKeys mods)
{
    const auto* s = systemAt (p.y);
    if (s == nullptr) return;
    drag = Drag::none;
    dragNote = -1;
    if (openClipAt (partAt (p.y), p)) return;
    dragFrom = p;
    dragStarted = false;
    typedFret = -1;
    selectionAnchor = -1;

    dragNote = noteAt (p, dragOnTab);
    if (dragNote >= 0)
    {
        auto* n = shown[(size_t) dragNote].note;
        if (! shown[(size_t) dragNote].mine)    // clips that overlap: the other one's note
        {
            dragNote = -1;
            if (auto* track = clip.getClipTrack())
                for (auto* c : track->getClips())
                    if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m->getSequence().getNotes().contains (n))
                    {
                        arriving = Arrival { m->itemID, scroll.getCurrentRangeStart(), p };
                        return host.openScoreClip (*m);
                    }
            return;
        }
        auto chosen = host.scoreSelection();
        if (mods.isShiftDown() || mods.isCommandDown())
        {
            if (chosen.contains (n)) chosen.removeFirstMatchingValue (n); else chosen.add (n);
            host.setScoreSelection (chosen);
            dragNote = -1;
            return repaint();
        }
        for (auto& o : onsets)
            for (int i : o.notes) if (i == dragNote) { cursor.at = o.start; cursor.voice = o.voice; dragTicks = o.start; }
        cursor.tab = dragOnTab;
        cursor.string = juce::jmax (0, shown[(size_t) dragNote].string);
        cursor.pitch = n->getNoteNumber();
        if (! chosen.contains (n)) host.setScoreSelection ({ n });
        if (mods.isPopupMenu())
        {
            dirty = true;
            repaint();
            return showTechniqueMenu (true);
        }
        sound (n->getNoteNumber());
        drag = Drag::notes;
        dirty = true;                           // the voice buttons
        return repaint();
    }

    // The ends of the pedal's line can be moved.
    if (bool end = false; partAt (p.y) == myPlace)
        if (const int k = pedalAt (*s, p, end); k >= 0)
        {
            if (mods.isPopupMenu())
            {
                juce::PopupMenu menu;
                menu.addItem (1, "Remove Pedal", host.canEditScore());
                return menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<ScoreEditor> (this), at = pedals[(size_t) k].start] (int r)
                {
                    if (safe == nullptr || r == 0) return;
                    safe->update();
                    for (auto& q : std::vector<Pedal> (safe->pedals))
                        if (q.mine && q.start == at) { safe->host.beginScoreUndo ("Remove Pedal"); safe->removePedal (q); return safe->changed(); }
                });
            }
            if (! host.canEditScore()) return;
            drag = Drag::pedal;
            dragPedal = k; dragPedalEnd = end;
            dragTicks = end ? pedals[(size_t) k].to : pedals[(size_t) k].from;
            return repaint();
        }

    // Beside the notes: the cursor goes there, and dragging selects.
    const Ticks at = ticksAt (*s, p.x, true);
    const bool onTab = showsTab() && (! showsStaff() || p.y > s->y + s->tabTop - stringGap() * 0.8f);
    cursor.tab = onTab;
    if (onTab) cursor.string = juce::jlimit (0, (int) open.size() - 1, (int) open.size() - 1 - juce::roundToInt ((p.y - s->y - s->tabTop) / stringGap()));
    else
    {
        size_t k = 0;
        if (s->staffTop.size() > 1 && p.y > s->y + (s->staffTop[0] + s->staffTop[1] + space * 4.0f) * 0.5f) k = 1;
        const int step = staves[k].bottomStep() + 8 - juce::roundToInt ((p.y - s->y - s->staffTop[k]) / (space * 0.5f));
        if (instrument.drums)
        {
            int best = 1000;
            for (auto& d : S::drumSigns()) if (std::abs (d.step - step) < best) { best = std::abs (d.step - step); cursor.pitch = d.pitch; }
        }
        else { cursor.at = at; cursor.pitch = juce::jlimit (0, 127, pitchOfLine (step) - staves[k].shift()); }
    }
    boxBase = mods.isShiftDown() ? host.scoreSelection() : juce::Array<te::MidiNote*>();
    moveCursor (juce::jlimit (clipStart, juce::jmax (clipStart, clipEnd), at));
    if (mods.isShiftDown()) host.setScoreSelection (boxBase);
    drag = Drag::box;
    box = {};
}

void ScoreEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = toContent (e.position);
    if (drag == Drag::box)
    {
        box = juce::Rectangle<float> (dragFrom, p);
        if (box.getWidth() < 4.0f && box.getHeight() < 4.0f) return;
        auto chosen = boxBase;
        for (auto& s : systems)
            for (auto& it : s.items)
                for (auto& h : it.heads)
                    if ((showsTab() && boundsOf (s, it, h, true).intersects (box)) || (showsStaff() && boundsOf (s, it, h, false).intersects (box)))
                        chosen.addIfNotAlreadyThere (shown[(size_t) h.note].note);
        choose (chosen);
        return repaint();
    }
    if (drag == Drag::pedal)
    {
        update();
        const auto* s = systemAt (p.y);
        if (s == nullptr || ! juce::isPositiveAndBelow (dragPedal, (int) pedals.size())) { drag = Drag::none; return; }
        const auto& q = pedals[(size_t) dragPedal];
        const float last = boxes[(size_t) s->last].x + boxes[(size_t) s->last].width;
        const Ticks to = p.x > last - space ? bars[(size_t) s->last].end() : ticksAt (*s, p.x, true);
        // Up to the next press and the one before.
        const Ticks low  = dragPedalEnd ? q.from + 1 : dragPedal > 0 ? juce::jmax (clipStart, pedals[(size_t) dragPedal - 1].to) : clipStart;
        const Ticks high = dragPedalEnd ? (dragPedal + 1 < (int) pedals.size() ? juce::jmin (clipEnd, pedals[(size_t) dragPedal + 1].from) : clipEnd) : q.to - 1;
        if (to >= low && to <= high) dragTicks = to;
        return repaint();
    }
    if (drag != Drag::notes || dragNote < 0 || ! host.canEditScore()) return;
    if (! dragStarted)
    {
        if (p.getDistanceFrom (dragFrom) < 5.0f) return;
        dragStarted = true;
        originals.clear();
        std::set<te::MidiNote*> chosen;
        for (auto* n : host.scoreSelection()) chosen.insert (n);
        for (auto& n : shown) if (chosen.count (n.note) > 0) originals.push_back ({ n.note, n.note->getStartBeat().inBeats(), n.note->getNoteNumber(), n.string });
        host.beginScoreUndo ("Move Notes");
    }
    if (map == nullptr || systems.empty()) return;
    // Undone or deleted while the mouse was held: there is nothing left to move.
    for (auto& o : originals)
        if (! clip.getSequence().getNotes().contains (o.note)) { drag = Drag::none; originals.clear(); return; }
    auto* um = &clip.edit.getUndoManager();
    const auto* s = systemAt (p.y);
    const float rows = (dragFrom.y - p.y) / (dragOnTab ? stringGap() : space * 0.5f);
    const bool sideways = std::abs (p.x - dragFrom.x) > space * 2.0f;
    const Ticks to = sideways ? ticksAt (*s, p.x, true) : dragTicks;
    const double shift = map->toBeat (to) - map->toBeat (dragTicks), end = clipBeat (clipStart) + (map->isFolded() ? map->playedTo() : map->toBeat (clipEnd) - map->toBeat (clipStart));

    double earliest = 0.0, latest = 0.0;
    for (auto& o : originals) { earliest = juce::jmin (earliest, o.start + shift); latest = juce::jmax (latest, o.start + shift - end + 0.01); }
    const int lines = (int) (rows + (rows > 0 ? 0.5f : -0.5f));
    bool fits = true;                           // all of them, or none
    if (dragOnTab)
        for (auto& o : originals)
            fits = fits && juce::isPositiveAndBelow (o.string + lines, (int) open.size()) && juce::isPositiveAndBelow (o.pitch - open[(size_t) (o.string + lines)], 37);
    for (auto& o : originals)
    {
        if (earliest >= -1.0e-6 && latest <= 0.0)
            o.note->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, o.start + shift)), o.note->getLengthBeats(), um);
        if (dragOnTab) { if (fits && lines != 0) o.note->state.setProperty (IDs::scoreString, (int) open.size() - o.string - lines, um); }
        else if (instrument.drums)
        {
            int best = 1000, pitch = o.pitch;
            const int step = S::drumSign (o.pitch).step + lines;
            for (auto& d : S::drumSigns()) if (lines != 0 && std::abs (d.step - step) < best) { best = std::abs (d.step - step); pitch = d.pitch; }
            o.note->setNoteNumber (pitch, um);
        }
        else
        {
            int fifths = 0;
            for (auto& b : bars) if (b.start <= dragTicks) fifths = b.fifths;
            o.note->setNoteNumber (lines == 0 ? o.pitch : S::pitchOf (S::spell (o.pitch, fifths).step + lines, fifths), um);
        }
    }
    refresh();
}

void ScoreEditor::mouseUp (const juce::MouseEvent&)
{
    if (std::exchange (drag, drag == Drag::pedal ? Drag::none : drag) == Drag::pedal)
    {
        movePedal (dragPedal, dragPedalEnd, dragTicks);
        return repaint();
    }
    if (drag == Drag::notes && dragStarted)
    {
        changed();
        update();
        const auto chosen = host.scoreSelection();
        for (auto& o : onsets) for (int i : o.notes) if (! chosen.isEmpty() && shown[(size_t) i].note == chosen[0])
        {
            cursor.at = o.start;
            cursor.pitch = chosen[0]->getNoteNumber();
            cursor.string = juce::jmax (0, shown[(size_t) i].string);
        }
    }
    drag = Drag::none;
    dragNote = -1;
    originals.clear();
    boxBase.clear();
    repaint();
}

void ScoreEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < barH() || cursor.tab || dragStarted) return;
    bool onTab = false;
    update();
    if (noteAt (toContent (e.position), onTab) < 0) enterNote (cursor.pitch, -1);
}

void ScoreEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown()) return setZoom (zoom * (1.0f + w.deltaY * 0.4f));
    scroll.setCurrentRangeStart (scroll.getCurrentRangeStart() - (double) w.deltaY * 160.0);
}

void ScoreEditor::scrollBarMoved (juce::ScrollBar*, double)   { repaint(); }

//== Playback ==================================================================
void ScoreEditor::updatePlayhead (double seconds, bool playing)
{
    const int speed = engine.getPracticeSpeed();
    practiceButton->setText (speed == 100 ? juce::String() : juce::String (speed) + "%");
    practiceButton->setToggleState (speed != 100, juce::dontSendNotification);
    if (dirty || ! laidOut || map == nullptr) return;
    const auto t = map->toTicks (clip.edit.tempoSequence.toBeats (te::TimePosition::fromSeconds (seconds)).inBeats());
    playhead = t;
    juce::Rectangle<int> now;
    if (const auto* s = systemOf (t); s != nullptr && (allTracks || (t >= clipStart && t <= clipEnd)))
    {
        const int index = (int) (s - systems.data());
        if (follow && playing && (index != followedSystem || ! wasPlaying))
        {
            const double top = scroll.getCurrentRangeStart(), h = scoreArea().getHeight();
            const bool tall = s->lineBottom - s->lineTop > h;      // more parts than fit: the edited one stays in view
            if (const double a = tall ? s->y : s->lineTop, z = tall ? s->y + s->height : s->lineBottom; a < top || z > top + h)
                scroll.setCurrentRangeStart (juce::jlimit (0.0, juce::jmax (0.0, (double) contentHeight - h), a - 6.0));
        }
        followedSystem = index;
        const float y = (float) barH() - (float) scroll.getCurrentRangeStart() + (others.empty() ? s->y : s->lineTop);
        now = juce::Rectangle<float> (xOf (*s, t) - 1.0f, y + space, 2.0f, others.empty() ? s->bottom : s->lineBottom - s->lineTop - space * 2.0f).getSmallestIntegerContainer().expanded (1);
    }
    wasPlaying = playing;
    updateNeck (playing);
    if (now == playheadBounds) return;
    if (auto* layer = dynamic_cast<CachedLayer*> (getCachedComponentImage()))
    {
        layer->repaintOverlay (playheadBounds);
        playheadBounds = now;
        layer->repaintOverlay (playheadBounds);
    }
}

void ScoreEditor::paintPlayhead (juce::Graphics& g)
{
    if (playheadBounds.isEmpty()) return;
    g.reduceClipRegion (scoreArea());
    g.setColour (Theme::playhead.withAlpha (0.9f));
    g.fillRect (playheadBounds.reduced (1).withWidth (2));
}

/** The buttons take a second row when one is too narrow for them all. */
int ScoreEditor::barH() const      { return getWidth() > 0 && getWidth() < 754 ? kRowH * 2 - 3 : kRowH; }

void ScoreEditor::resized()
{
    int x = 8, y = 3;
    auto place = [&] (ToolButton& b, int width, int gap) { b.setBounds (x, y, width, kRowH - 7); x += width + gap; };
    for (auto& b : values) place (*b, 24, 2);
    x += 6;
    place (*dotButton, 24, 2); place (*tripletButton, 24, 8);
    place (*voice1, 24, 2); place (*voice2, 24, 8);
    if (barH() > kRowH) { x = 8; y += kRowH - 3; }
    place (*instrumentButton, 112, 4); place (*viewButton, 52, 4); place (*techniqueButton, 86, 4);
    place (*songButton, 48, 4); place (*fileButton, 44, 4); place (*practiceButton, 72, 4);
    const int under = neckHeight();
    if (neck != nullptr) { neck->setVisible (under > 0); neck->setBounds (0, getHeight() - under, getWidth(), under); }
    scroll.setBounds (getWidth() - 14, barH(), 14, getHeight() - barH() - under);
    laidOut = false;
    if (arrival && getHeight() > barH() + 20)       // where the user clicked in the last clip's editor
    {
        const auto here = *arrival;
        arrival.reset();
        update();
        scroll.setCurrentRangeStart (here.scroll);
        press (here.at, juce::ModifierKeys::leftButtonModifier);
        drag = Drag::none;
    }
}

juce::Rectangle<int> ScoreEditor::fileButtonBounds() const        { return fileButton->getBounds(); }
juce::Rectangle<int> ScoreEditor::practiceButtonBounds() const    { return practiceButton->getBounds(); }
juce::Rectangle<int> ScoreEditor::songButtonBounds() const        { return songButton->getBounds(); }
juce::Rectangle<int> ScoreEditor::techniqueButtonBounds() const   { return techniqueButton->getBounds(); }

//== For tests =================================================================
juce::String ScoreEditor::getTabText()
{
    update();
    juce::StringArray out;
    for (auto& o : onsets)
    {
        auto notes = o.notes;
        std::sort (notes.begin(), notes.end(), [this] (int a, int b) { return shown[(size_t) a].string < shown[(size_t) b].string; });
        for (int i : notes)
            out.add (shown[(size_t) i].string < 0 ? juce::String ("?") : juce::String ((int) open.size() - shown[(size_t) i].string) + ":" + juce::String (shown[(size_t) i].note->getNoteNumber() - open[(size_t) shown[(size_t) i].string]));
    }
    return out.joinIntoString (" ");
}

juce::Rectangle<int> ScoreEditor::getNoteBounds (int note, bool tab)
{
    update();
    for (auto& s : systems)
        for (auto& it : s.items)
            for (auto& h : it.heads)
                if (h.note == note)
                    return boundsOf (s, it, h, tab).translated (0.0f, (float) barH() - (float) scroll.getCurrentRangeStart()).toNearestInt();
    return {};
}
