// The Score as files and on paper: MusicXML, ASCII tablature, MIDI, PDF and print.
#include "ScoreEditor.h"
#include "../Score/Sheet.h"
#include "../Score/PdfPages.h"

namespace te = tracktion;
namespace S = Aerion::Score;

namespace
{
    /** Dark ink on white, whatever the theme, for as long as this lives. */
    struct PaperColours
    {
        PaperColours()
        {
            for (auto* c : { &Theme::textMain, &Theme::accent, &Theme::active }) set (*c, juce::Colours::black);
            for (auto* c : { &Theme::bgPanel, &Theme::bgBase, &Theme::surface }) set (*c, juce::Colours::white);
            set (Theme::textMuted, juce::Colour (0xff484848));
            set (Theme::border, juce::Colour (0xff808080));
        }
        ~PaperColours()                                   { for (auto& [c, was] : before) *c = was; }
        void set (juce::Colour& c, juce::Colour to)       { before.push_back ({ &c, c }); c = to; }
        std::vector<std::pair<juce::Colour*, juce::Colour>> before;
    };
}

/** Writes the music anew without the bar the cursor may have opened behind the end. */
void ScoreEditor::withoutCursor (const std::function<void()>& work)
{
    update();
    const auto was = cursor;
    cursor.at = clipStart;
    collect();
    work();
    cursor = was;
    refresh();
}

S::Sheet ScoreEditor::getSheet()
{
    S::Sheet out;
    withoutCursor ([&]
    {
        out.title = clip.edit.state[IDs::scoreTitle].toString();
        out.artist = clip.edit.state[IDs::scoreArtist].toString();
        out.bars = bars;
        const auto keys = engine.getKeyChanges();
        for (size_t b = 0; b < bars.size(); ++b)
        {
            const auto* f = map->isFolded() ? formBarOf ((int) b) : nullptr;
            out.form.push_back (f != nullptr ? *f : S::FormBar { bars[b].numerator, bars[b].denominator });
            bool minor = false;
            for (auto& k : keys) if (k.beat <= map->toBeat (bars[b].start) + 1.0e-3) minor = k.key.minor;
            out.minor.push_back (minor);
            if (f != nullptr)
            {
                const auto& form = *map->getForm();
                for (size_t i = 0; i < form.signs.size(); ++i) if (form.signs[i] == formBars[b]) out.signs[i] = (int) b;
                for (size_t i = 0; i < form.jumps.size(); ++i) if (form.jumps[i] == formBars[b]) out.jumps[i] = (int) b;
            }
        }
        for (auto& m : sections) out.sections.push_back ({ m.at, m.text });
        for (auto& t : tempos)   out.tempos.push_back ({ t.at, t.text.getIntValue() });
        for (auto& f : feels)    out.feels.push_back ({ f.at, f.text.endsWith ("1/16") ? 16 : f.text.endsWith ("1/8") ? 8 : 0 });
        for (auto& c : chordNames) out.chords.push_back ({ c.at, c.name, c.shape });
        eachPart ([&] (int)
        {
            S::SheetPart p;
            p.name = name;
            p.instrument = instrument;
            p.tabOnly = showsTab() && ! showsStaff();
            p.lyrics = lyrics;
            if (trackState.getProperty (IDs::scoreDynamics, false)) p.loudness = loudness;
            for (auto& q : pedals) p.pedals.push_back ({ q.from, q.to });
            for (auto& n : shown)
            {
                S::SheetNote x;
                x.pitch = n.note->getNoteNumber(); x.velocity = n.note->getVelocity();
                x.string = n.string;
                if (n.string >= 0) x.fret = x.pitch - open[(size_t) n.string];
                x.dead = n.dead; x.technique = n.technique; x.next = n.next;
                p.notes.push_back (std::move (x));
            }
            for (auto& s : staves)
                p.staves.push_back ({ s.clef == Clef::treble ? "treble" : s.clef == Clef::treble8 ? "treble8" : s.clef == Clef::bass ? "bass" : s.clef == Clef::bass8 ? "bass8" : "drums", s.notes, s.bars });
            out.parts.push_back (std::move (p));
        });
    });
    return out;
}

int ScoreEditor::writePdf (juce::OutputStream& to, const juce::String& fallbackTitle, bool letter)
{
    const float pageW = letter ? 612.0f : 595.28f, pageH = letter ? 792.0f : 841.89f, margin = 40.0f, foot = 18.0f;
    const auto title = clip.edit.state[IDs::scoreTitle].toString(), artist = clip.edit.state[IDs::scoreArtist].toString();
    const auto heading = title.isNotEmpty() ? title : fallbackTitle;
    Aerion::PdfPages pages (pageW, pageH, heading);

    const float zoomWas = zoom, spaceWas = space;
    withoutCursor ([&]
    {
        const PaperColours colours;
        zoom = 1.0f; space = 7.0f;
        selected.clear();
        float scale = others.empty() ? 0.76f : 0.62f;      // points for each unit of the screen
        const float top = heading.isNotEmpty() || artist.isNotEmpty() ? 58.0f : 0.0f;
        for (int run = 0; run < 4; ++run)                  // the tallest line must fit a page
        {
            paperWidth = (pageW - margin * 2.0f) / scale;
            layOut();
            float tallest = 1.0f;
            for (auto& s : systems) tallest = juce::jmax (tallest, s.lineBottom - s.lineTop);
            const float room = (pageH - margin * 2.0f - foot - top) / scale;
            if (tallest <= room) break;
            scale *= juce::jmax (0.4f, room / tallest * 0.98f);
        }

        std::vector<std::pair<int, int>> lines;            // of each page
        const float room = (pageH - margin * 2.0f - foot) / scale;
        for (int i = 0; i < (int) systems.size();)
        {
            const float from = systems[(size_t) i].lineTop, most = room - (lines.empty() ? top / scale : 0.0f);
            int last = i;
            while (last + 1 < (int) systems.size() && systems[(size_t) last + 1].lineBottom - from <= most) ++last;
            lines.push_back ({ i, last });
            i = last + 1;
        }
        for (int page = 0; page < (int) lines.size(); ++page)
            pages.addPage ([&] (juce::Graphics& g)
            {
                const float width = pageW - margin * 2.0f;
                const auto at = [&] (float y, float h) { return juce::Rectangle<float> (margin, y, width, h); };
                g.setColour (juce::Colours::black);
                float y = margin;
                if (page == 0 && top > 0.0f)
                {
                    g.setFont (juce::Font (Theme::uiSize (20.0f)).withHeight (24.0f).withStyle (juce::Font::bold));
                    g.drawText (heading, at (margin - 6.0f, 28.0f), juce::Justification::centred, true);
                    g.setFont (juce::Font (Theme::uiSize (10.0f)).withHeight (12.0f));
                    g.drawText (artist, at (margin + 28.0f, 14.0f), juce::Justification::centredRight, true);
                    if (others.empty()) g.drawText (name, at (margin + 28.0f, 14.0f), juce::Justification::centredLeft, true);
                    y += top;
                }
                g.setFont (juce::Font (Theme::uiSize (10.0f)).withHeight (11.0f));
                if (lines.size() > 1) g.drawText (juce::String (page + 1), at (pageH - margin - 10.0f, 12.0f), juce::Justification::centred, false);
                const juce::Graphics::ScopedSaveState state (g);
                const auto [first, last] = lines[(size_t) page];
                g.addTransform (juce::AffineTransform::translation (0.0f, -systems[(size_t) first].lineTop).scaled (scale).translated (margin, y));
                eachPart ([&] (int k) { for (int i = first; i <= last; ++i) paintSystem (g, systems[(size_t) i], k); });
            });
        paperWidth = 0.0f;
        zoom = zoomWas; space = spaceWas;
    });
    return pages.write (to) ? pages.size() : 0;
}

void ScoreEditor::showFileMenu()
{
    update();
    juce::PopupMenu menu, paper;
    bool tab = false;
    eachPart ([&] (int) { tab = tab || ! instrument.strings.empty() || instrument.drums; });
    menu.addSectionHeader (allTracks ? juce::String ("All tracks, as shown") : "\"" + name + "\", as shown");
    menu.addItem (1, "Export PDF...");
    menu.addItem (2, "Print...");
    paper.addItem (10, "A4", true, ! usesLetter());
    paper.addItem (11, "Letter", true, usesLetter());
    menu.addSubMenu ("Paper", paper);
    menu.addSeparator();
    menu.addItem (3, "Export MusicXML...");
    menu.addItem (4, "Export ASCII Tab...", tab);
    menu.addSectionHeader ("The whole song");
    menu.addItem (5, "Export MIDI...");
    menu.addItem (6, "Title and Composer...", host.canEditScore());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (fileButtonBounds())), [safe = juce::Component::SafePointer<ScoreEditor> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 2)      safe->print();
        else if (r == 6) safe->askForTitle();
        else if (r >= 10) { if (auto* s = safe->engine.getUserSettings()) s->setValue ("score.paper", r == 11 ? "letter" : "a4"); }
        else             safe->exportAs (r == 1 ? "pdf" : r == 3 ? "musicxml" : r == 4 ? "tab" : "mid");
    });
}

bool ScoreEditor::writeFile (const juce::File& file)
{
    juce::TemporaryFile temporary (file);
    const auto extension = file.getFileExtension().toLowerCase();
    bool ok = false;
    if (extension == ".pdf" || extension == ".mid")
    {
        juce::FileOutputStream out (temporary.getFile());
        if (! out.openedOk()) return false;
        ok = extension == ".pdf" ? writePdf (out, file.getFileNameWithoutExtension(), usesLetter()) > 0 : S::toMidiFile (engine).writeTo (out);
        out.flush();
        ok = ok && out.getStatus().wasOk();
    }
    else
    {
        auto sheet = getSheet();
        if (sheet.title.isEmpty()) sheet.title = file.getFileNameWithoutExtension();
        const auto text = extension == ".tab" || extension == ".txt" ? S::toAsciiTab (sheet) : S::toMusicXml (sheet);
        ok = text.isNotEmpty() && temporary.getFile().replaceWithText (text, false, false, "\n");
    }
    return ok && temporary.overwriteTargetFileWithTemporary();
}

bool ScoreEditor::usesLetter() const
{
    if (auto* s = engine.getUserSettings())
        if (const auto chosen = s->getValue ("score.paper", {}); chosen.isNotEmpty()) return chosen == "letter";
    const auto region = juce::SystemStats::getUserRegion().toUpperCase();
    return region == "US" || region == "CA" || region == "MX" || region == "PH";
}

void ScoreEditor::exportAs (const juce::String& extension)
{
    auto* settings = engine.getUserSettings();
    const juce::File folder (settings != nullptr ? settings->getValue ("score.exportFolder", {}) : juce::String());
    const auto start = folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const auto title = clip.edit.state[IDs::scoreTitle].toString();
    const auto called = juce::File::createLegalFileName (title.isNotEmpty() ? title : allTracks || extension == "mid" ? juce::String ("Song") : name);
    chooser = std::make_unique<juce::FileChooser> (extension == "pdf" ? "Export PDF" : extension == "mid" ? "Export MIDI" : extension == "tab" ? "Export ASCII Tab" : "Export MusicXML",
                                                   start.getChildFile (called + "." + extension), extension == "tab" ? juce::String ("*.tab;*.txt") : "*." + extension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<ScoreEditor> (this), extension] (const juce::FileChooser& c)
    {
        auto file = c.getResult();
        if (safe == nullptr || file == juce::File()) return;
        if (! file.hasFileExtension (extension == "tab" ? "tab;txt" : extension))
        {
            file = file.withFileExtension (extension);
            if (file.existsAsFile())        // the dialog asked about another name
                return safe->say ("\"" + file.getFileName() + "\" is there already. Choose another name.");
        }
        if (auto* s = safe->engine.getUserSettings()) s->setValue ("score.exportFolder", file.getParentDirectory().getFullPathName());
        safe->say (safe->writeFile (file) ? "Saved " + file.getFileName() : "\"" + file.getFileName() + "\" could not be written.");
    });
}

/** The pages open in the system's PDF viewer, whose dialog knows the printers. */
void ScoreEditor::print()
{
    const auto title = clip.edit.state[IDs::scoreTitle].toString();
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Aerion Print");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile (juce::File::createLegalFileName (title.isNotEmpty() ? title : name.isNotEmpty() ? name : juce::String ("Score")), ".pdf");
    if (! writeFile (file)) return say ("The pages could not be written.");
    say (file.startAsProcess() ? "Print from the PDF viewer that opens" : "No PDF viewer was found. Use Export PDF instead.");
}

void ScoreEditor::askForTitle()
{
    auto* alert = new juce::AlertWindow ("Title and Composer", "They stand on printed pages and in exported files.", juce::MessageBoxIconType::NoIcon);
    alert->addTextEditor ("title", clip.edit.state[IDs::scoreTitle].toString(), "Title");
    alert->addTextEditor ("artist", clip.edit.state[IDs::scoreArtist].toString(), "Composer or artist");
    alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ScoreEditor> (this), alert] (int r)
    {
        const std::unique_ptr<juce::AlertWindow> owned (alert);
        if (safe == nullptr || r != 1 || ! safe->host.canEditScore()) return;
        safe->host.beginScoreUndo ("Title and Composer");
        auto& state = safe->clip.edit.state;
        auto* um = &safe->clip.edit.getUndoManager();
        for (auto [id, field] : { std::pair { &IDs::scoreTitle, "title" }, { &IDs::scoreArtist, "artist" } })
            if (const auto text = alert->getTextEditorContents (field).trim(); text.isNotEmpty()) state.setProperty (*id, text, um); else state.removeProperty (*id, um);
        safe->engine.notifyEditContentChanged();
    }), false);
}
