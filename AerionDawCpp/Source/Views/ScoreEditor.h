#pragma once

// The Score: a MIDI clip as standard notation and tablature. It lives inside the
// clip's Piano Roll, which owns the selection, the clipboard and the commands
// that change selected notes; both show the same notes.

#include "ViewShared.h"
#include "../Score/ScoreTrack.h"
#include "../Score/Technique.h"
#include "../Score/ChordShapes.h"
#include "../Score/Form.h"
#include "../Score/ScaleFinder.h"
#include "../Score/SpeedTrainer.h"

class NeckView;

namespace Aerion::Score { struct Sheet; }

/** What the Score needs from the Piano Roll around it. */
struct ScoreHost
{
    virtual ~ScoreHost() = default;
    virtual juce::Array<tracktion::MidiNote*> scoreSelection() = 0;
    virtual void setScoreSelection (const juce::Array<tracktion::MidiNote*>&) = 0;
    virtual bool canEditScore() = 0;
    virtual void beginScoreUndo (const juce::String& name) = 0;
    /** After every change to the notes. */
    virtual void scoreEdited() = 0;
    virtual bool runPianoRollAction (const juce::String& id) = 0;
    virtual void transposeScore (int semitones) = 0;
    /** Shows another clip in this one's place. */
    virtual void openScoreClip (tracktion::MidiClip&) = 0;
};

/** One track of the Score, written and laid out. */
struct ScorePart
{
    using Ticks = Aerion::Score::Ticks;
    enum class Clef { treble, treble8, bass, bass8, drums };

    struct Shown                               // a note of the clip
    {
        tracktion::MidiNote* note = nullptr;
        int string = -1;                       // 0 = the lowest; -1: cannot be played
        bool dead = false;
        Aerion::Score::Technique technique;
        int next = -1;                         // the note after it on its string
        Ticks written = -1;                    // where it stands in the score
        bool mine = true;                      // in the clip being edited, not in another one of its track
    };
    struct Staff
    {
        Clef clef = Clef::treble;
        std::vector<int> notes;                // of `shown`, in the order written
        std::vector<Aerion::Score::WrittenBar> bars;
        int shift() const                      { return clef == Clef::treble8 || clef == Clef::bass8 ? 12 : 0; }
        int bottomStep() const                 { return clef == Clef::bass || clef == Clef::bass8 ? 18 : 30; }   // G2, E4
    };
    struct Head
    {
        int note = 0, step = 0;
        int accidental = 9;                    // 9: none is shown
        float dx = 0.0f, accidentalX = 0.0f;   // staff spaces from the chord's place
        Aerion::Score::Head shape = Aerion::Score::Head::normal;
    };
    struct Item                                // a chord or rest at its place
    {
        int staff = 0, voice = 0, bar = 0;
        const Aerion::Score::Symbol* symbol = nullptr;
        float x = 0.0f;
        std::vector<Head> heads;               // from the lowest
        bool up = true;
        float tip = 0.0f;                      // the end of the stem, from the system's top
    };
    struct BarBox
    {
        float x = 0.0f, width = 0.0f;
        std::vector<std::pair<Ticks, float>> columns;   // where time is, in the content
        bool showsMeter = false, showsKey = false;
    };
    struct System
    {
        int first = 0, last = 0;               // bars
        float y = 0.0f, height = 0.0f;
        std::vector<float> staffTop;           // from y
        float tabTop = 0.0f, bottom = 0.0f;
        std::vector<int> rows;                 // of technique signs, from rowTop down
        float rowTop = 0.0f;
        std::vector<Item> items;
        int verses = 0;                        // lines of lyrics, from lyricTop down
        float lyricTop = 0.0f;
        // The same for all parts: where the line of music begins and ends in the content, and what stands over it.
        float lineTop = 0.0f, lineBottom = 0.0f;
        float marksY = -1.0f, diagramY = -1.0f, chordY = -1.0f, endingY = -1.0f, numberY = 0.0f, nameY = 0.0f;
    };
    struct Onset { Ticks start = 0, end = 0; int voice = 0; std::vector<int> notes; };
    struct Pedal { Ticks from = 0, to = 0; double start = 0.0, end = 0.0; bool mine = true; };   // as drawn, and in beats of its clip
    enum class View { both, tab, staff };

    juce::ValueTree trackState;
    tracktion::Track* track = nullptr;         // only for the parts that are not being edited, while they are fresh
    juce::String name;
    Aerion::Score::Instrument instrument;
    View view = View::both;
    std::vector<int> open;                     // with the capo on
    std::vector<Shown> shown;
    std::vector<Staff> staves;
    std::vector<Onset> onsets;
    std::map<Ticks, int> loudness;             // where a sign for it stands: 0 = ppp .. 7 = fff
    std::set<Ticks> graces;                    // chords with a small note in front
    std::vector<Pedal> pedals;                 // pressed from..to, in order
    std::map<Ticks, juce::StringArray> lyrics; // by the time the bar is played
    std::vector<System> systems;
};

class ScoreEditor : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::ScrollBar::Listener,
                    private juce::ValueTree::Listener,
                    private juce::Timer,
                    private ScorePart
{
public:
    ScoreEditor (ScoreHost&, tracktion::MidiClip&, AudioEngineManager&);
    ~ScoreEditor() override;

    /** The project, the clip or a setting changed: the music is written anew before the next paint. */
    void refresh();
    void selectionChanged()                    { repaint(); }
    void updatePlayhead (double seconds, bool playing);
    void setFollowPlayback (bool shouldFollow) { follow = shouldFollow; }

    /** Where Paste goes, in the clip's beats. */
    double getCursorBeat();
    /** Makes the clip long enough for notes up to this beat, as when pasting. */
    void reachBeat (double clipBeat);
    bool keyPressed (const juce::KeyPress&) override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override   { setZoom (zoom * scaleFactor); }

    //== For tests ============================================================
    /** The strings and frets shown, in time order: "6:3 5:2". */
    juce::String getTabText();
    /** Where a note is drawn, in this component: in the tab, or else on the staff. */
    juce::Rectangle<int> getNoteBounds (int noteIndex, bool tab);
    /** The notes with techniques, in time order: "57[pm h] 59[vib:1]". */
    juce::String getTechniqueText();
    juce::String getPedalText();
    /** What Shift+P and a drag of one end of the pedal's line do. */
    void togglePedal();
    void movePedal (int index, bool end, Ticks to);
    int getNumSystems()                        { update(); return (int) systems.size(); }
    int getNumBars()                           { update(); return (int) bars.size(); }
    int getNumParts()                          { update(); return (int) others.size() + 1; }
    /** What the SONG menu does, on the selected bars or the one at the cursor. */
    juce::String repeatBars (int times);
    juce::String addEnding();
    void writeLyrics (const juce::String& text);
    juce::String getLyrics();
    void setFeel (int kind, bool wholeSong);
    void nameSection (const juce::String& name);
    void setAllTracks (bool);
    juce::String toggleSign (int sign);
    juce::String toggleJump (int jump);
    void writeChord (const Aerion::Score::ChordFrets&);

    /** What is shown, for the files other programs read. */
    Aerion::Score::Sheet getSheet();
    /** The kind follows from the name: .pdf, .musicxml, .tab or .txt, .mid (the whole song). */
    bool writeFile (const juce::File&);
    /** Returns the number of pages. */
    int writePdf (juce::OutputStream&, const juce::String& title, bool letter);

    // Practising.
    /** 0: none, 1: a fretboard, 2: a keyboard, under the Score. */
    void showNeck (int mode);
    NeckView* getNeck()                        { return neck.get(); }
    void showScale (Aerion::Score::RootedScale);
    void setKeyTo (Aerion::Score::RootedScale);
    std::vector<Aerion::Score::ScaleMatch> findScalesHere();
    /** Loops the selected bars, or the clip, and plays them faster and faster. Returns why it cannot. */
    juce::String startTrainer (Aerion::Score::SpeedTrainer::Plan);

    /** Bars that are played again follow a change made to them the first time. The
        Piano Roll calls this after each change, within its undo step. */
    void mirrorRepeats();

private:
    struct Cursor { Ticks at = 0; int string = 0; int pitch = 60; int voice = 0; bool tab = true; };

    //== Writing and laying out
    void update();
    void collect();
    void layOut();
    void layOutSystem (System&, float extraTop);
    struct Column { std::set<Ticks> graces; std::map<Ticks, float> words; std::vector<std::vector<Ticks>> times; bool staff = false; };
    float widthOf (int bar, const Column&, std::vector<std::pair<Ticks, float>>& columns) const;
    void collectSong();
    void collectPart (const std::vector<tracktion::MidiClip*>&);
    void collectOthers();
    template <typename Function> void eachPart (Function&&);
    std::map<Ticks, std::vector<juce::String>> passTexts() const;
    Clef clefFor (const std::vector<int>& notes) const;
    bool showsTab() const                      { return view != View::staff && ! instrument.strings.empty(); }
    bool showsStaff() const                    { return view != View::tab || instrument.strings.empty(); }
    float stringGap() const                    { return space * 1.5f; }

    //== Drawing
    void paintToolbar (juce::Graphics&);
    void paintSystem (juce::Graphics&, const System&, int part);
    void paintHeader (juce::Graphics&, const System&);
    void paintRepeats (juce::Graphics&, const System&, float top, float bottom, bool dots);
    void paintLyrics (juce::Graphics&, const System&);
    const Aerion::Score::FormBar* formBarOf (int bar) const;
    void paintStaff (juce::Graphics&, const System&, int staff);
    void paintTab (juce::Graphics&, const System&);
    void paintBeams (juce::Graphics&, const System&, const std::vector<const Item*>&);
    void paintPlayhead (juce::Graphics&);
    void paintTechniqueRows (juce::Graphics&, const System&);
    void paintTabTechniques (juce::Graphics&, const System&);
    void paintStaffTechniques (juce::Graphics&, const System&, int staff);
    void paintArc (juce::Graphics&, float x0, float y0, float x1, float y1, float height) const;
    float stepY (const System& s, int staff, int step) const;
    float stringY (const System& s, int string) const;
    void glyph (juce::Graphics&, juce::juce_wchar, float x, float y, float size = 1.0f) const;
    juce::Colour inkOf (int voice) const;

    //== Places
    const System* systemAt (float y) const;
    const System* systemOf (Ticks) const;
    float xOf (const System&, Ticks) const;
    Ticks ticksAt (const System&, float x, bool snapToNotes) const;
    juce::Point<float> toContent (juce::Point<float> p) const;
    int noteAt (juce::Point<float> content, bool& onTab) const;
    juce::Rectangle<float> boundsOf (const System&, const Item&, const Head&, bool tab) const;
    void showCursor();
    void press (juce::Point<float> content, juce::ModifierKeys);
    bool openClipAt (int part, juce::Point<float> content);
    int partAt (float y) const;
    void choose (const juce::Array<tracktion::MidiNote*>&);
    juce::Rectangle<int> scoreArea() const;

    //== The cursor and editing
    const Onset* onsetAt (Ticks, int voice) const;
    Ticks nextOnset (Ticks, int voice) const;
    Ticks inputLength() const;
    void moveCursor (Ticks to, bool extendSelection = false);
    void stepCursor (int direction, bool extendSelection);
    void moveLine (int direction);
    void selectUnderCursor();
    bool enterFret (int digit);
    bool enterLetter (int letter);
    bool enterNote (int pitch, int string, bool toggle = false, bool sameStep = false);   // whether it was written
    void setValue (int value, int dots, bool triplet);
    void applyLength();
    void tieHere();
    void shiftTime (bool insert);
    void changeStrings (int direction);
    void setVoice (int voice);
    bool reach (Ticks end);
    bool belongsElsewhere (const Onset*);
    void changed();
    void say (const juce::String& message);
    void sound (int pitch);
    int pitchOfLine (int step) const;
    double clipBeat (Ticks) const;

    //== Techniques (ScoreTechniques.cpp)
    static constexpr float kRowSpaces = 1.9f;
    std::vector<int> techniqueRows (const System&, bool& bends) const;
    bool techniqueKey (juce::juce_wchar, bool shift);
    void showTechniqueMenu (bool atNote);
    void openBendEditor (bool whammy);
    bool editTechniques (const juce::String& undoName, const std::function<void (Aerion::Score::Technique&, const Shown&)>& change);
    void toggleTechnique (const juce::String& name, const std::function<bool (const Aerion::Score::Technique&)>& has, const std::function<void (Aerion::Score::Technique&, bool)>& set);
    void toggleLink (const juce::String& name, const std::function<bool (const Aerion::Score::Technique&)>& has, const std::function<void (Aerion::Score::Technique&, bool)>& set);
    bool allSelected (const std::function<bool (const Aerion::Score::Technique&)>& has);
    void toggleDead();
    void findLoudness();
    float pedalRowY (const System&) const;     // its middle; -1: this line has none

    //== The sustain pedal (ScorePedal.cpp)
    void findPedals (const std::vector<tracktion::MidiClip*>&);
    void paintPedals (juce::Graphics&, const System&, float y);
    void eachPass (Ticks from, Ticks to, const std::function<void (double, double)>& work);
    std::pair<Ticks, Ticks> chosenSpan();
    bool pedalCovers (Ticks from, Ticks to) const;
    void removePedal (const Pedal&);
    int pedalAt (const System&, juce::Point<float>, bool& end) const;
    juce::Rectangle<int> techniqueButtonBounds() const, songButtonBounds() const, fileButtonBounds() const, practiceButtonBounds() const;

    //== The song (ScoreSong.cpp)
    void showSongMenu();
    void askForLyrics();
    void askForSection();
    void openChordFinder();
    std::pair<int, int> chosenBars();
    Aerion::Score::Form currentForm();
    int formIndexOf (const Aerion::Score::Form&, int bar) const;
    juce::String changeForm (const juce::String& undoName, const Aerion::Score::Form& from, const Aerion::Score::Form& to, std::vector<int> sources);
    void report (const juce::String& problem);
    bool showsDiagrams() const;
    bool setting (const char* key, bool otherwise) const;

    //== Files and paper (ScoreFiles.cpp)
    void showFileMenu();
    void exportAs (const juce::String& extension);
    void print();
    void askForTitle();
    void withoutCursor (const std::function<void()>&);
    bool usesLetter() const;

    //== Practising (ScorePractice.cpp)
    void showPracticeMenu();
    void openPractice();
    void openScaleFinder();
    std::pair<tracktion::TimeRange, juce::String> passage();
    int neckMode() const;
    int neckHeight() const;
    void refreshNeck();
    void updateNeck (bool playing);
    void pickNote (int string, int pitch);

    //== Settings
    void showInstrumentMenu();
    void showViewMenu();
    void askForTuning();
    void setTrackProperty (const juce::Identifier&, const juce::var&, const juce::String& undoName);
    void setZoom (float);

    void scrollBarMoved (juce::ScrollBar*, double) override;
    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;

    ScoreHost& host;
    tracktion::MidiClip& clip;
    AudioEngineManager& engine;
    juce::ValueTree watched;                   // the edited clip's track

    bool dirty = true, laidOut = false;
    std::unique_ptr<Aerion::Score::SongMap> map;
    // The other tracks, when all are shown: each is written anew only when it changed.
    struct Watch;
    struct Other { ScorePart part; std::unique_ptr<Watch> watch; };
    std::vector<std::unique_ptr<Other>> others;
    std::vector<Aerion::Score::Bar> songBefore;   // what the other parts were written for
    bool foldBefore = false;
    int myPlace = 0;                           // of the edited track among the parts
    bool allTracks = false;
    struct Row { float top, bottom; int part; };
    std::vector<Row> rows;                     // the parts down the page
    std::map<Ticks, std::vector<juce::String>> passes;   // what repeated bars held before a change
    std::vector<int> formBars;                 // of `bars`; -1: outside the form
    struct Mark { Ticks at; juce::String text; };
    std::vector<Mark> sections, tempos, feels;
    struct Arrival { tracktion::EditItemID clip; double scroll = 0.0; juce::Point<float> at; };
    static std::optional<Arrival> arriving;    // from one clip's editor to the next one's
    std::optional<Arrival> arrival;
    std::vector<Aerion::Score::Bar> bars;
    int firstBarNumber = 1;
    Ticks clipStart = 0, clipEnd = 0;
    std::vector<BarBox> boxes;
    struct ChordName { Ticks at; juce::String name; Aerion::Score::ChordFrets shape; };
    std::vector<ChordName> chordNames;
    float contentHeight = 0.0f;
    float zoom = 1.0f, space = 7.0f;
    float paperWidth = 0.0f;                   // while pages are drawn
    std::unique_ptr<juce::FileChooser> chooser;

    Cursor cursor;
    bool cursorPlaced = false;
    int inputValue = 2, inputDots = 0;
    bool inputTriplet = false;
    int typedFret = -1;
    bool typedWritten = false;                 // its first digit is a note already
    juce::uint32 typedAt = 0;
    Ticks selectionAnchor = -1;

    enum class Drag { none, box, notes, pedal };
    Drag drag = Drag::none;
    bool dragOnTab = false, dragStarted = false;
    juce::Point<float> dragFrom;
    juce::Rectangle<float> box;
    int dragNote = -1, dragPedal = -1;
    bool dragPedalEnd = false;
    Ticks dragTicks = 0;
    struct Original { tracktion::MidiNote* note; double start; int pitch, string; };
    std::vector<Original> originals;
    juce::Array<tracktion::MidiNote*> boxBase;

    bool follow = true, wasPlaying = false;
    int followedSystem = -1;
    Ticks playhead = -1;
    juce::Rectangle<int> playheadBounds;

    juce::String message;
    std::set<tracktion::MidiNote*> selected;   // for one paint

    class ToolButton;
    std::vector<std::unique_ptr<ToolButton>> values;
    std::unique_ptr<ToolButton> dotButton, tripletButton, voice1, voice2, instrumentButton, viewButton, techniqueButton, songButton, fileButton, practiceButton;
    std::unique_ptr<NeckView> neck;
    juce::ScrollBar scroll { true };
    static constexpr int kRowH = 28;           // of the toolbar
    int barH() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreEditor)
};

/** Calls this once for every part, from the top, with that part's music in place of the edited one's. */
template <typename Function>
void ScoreEditor::eachPart (Function&& f)
{
    for (int k = 0; k <= (int) others.size(); ++k)
    {
        if (k == myPlace) { f (k); continue; }
        auto& other = others[(size_t) (k < myPlace ? k : k - 1)]->part;
        std::swap (static_cast<ScorePart&> (*this), other);
        f (k);
        std::swap (static_cast<ScorePart&> (*this), other);
    }
}
