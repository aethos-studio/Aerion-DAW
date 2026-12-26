#pragma once

// The Assistant: a chat with the user's own account at an AI provider, which can
// act on the open project. A tab of the Browser, or a window of its own. Without
// an API key it shows how to set one up.

#include "ViewShared.h"
#include "../UI/Dialogs.h"
#include "../Assistant/Assistant.h"

//==============================================================================
class AssistantPanel : public juce::Component, private juce::ChangeListener
{
public:
    using Session  = Aerion::Assistant::Session;
    using Provider = Aerion::Assistant::Provider;

    explicit AssistantPanel (Session& s) : session (s), chosen (s.getProvider())
    {
        for (auto* e : { &keyBox, &transcript, static_cast<juce::TextEditor*> (&input) })
        {
            e->setFont (Theme::uiSize (12.0f));
            e->setColour (juce::TextEditor::backgroundColourId,     Theme::bgBase);
            e->setColour (juce::TextEditor::textColourId,           Theme::textMain);
            e->setColour (juce::TextEditor::outlineColourId,        Theme::border);
            e->setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        }

        keyBox.setTitle ("API key");
        keyBox.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        keyBox.setTextToShowWhenEmpty ("Paste your API key", Theme::textMuted);
        keyBox.setSelectAllWhenFocused (true);
        keyBox.onReturnKey = [this] { connect(); };

        transcript.setTitle ("Conversation");
        transcript.setMultiLine (true, true);
        transcript.setReadOnly (true);
        transcript.setCaretVisible (false);
        transcript.setScrollbarsShown (true);
        transcript.setIndents (8, 6);
        transcript.setColour (juce::TextEditor::focusedOutlineColourId, Theme::border);

        input.setTitle ("Message to Refract");
        input.setMultiLine (true, true);
        input.setReturnKeyStartsNewLine (false);
        input.setTextToShowWhenEmpty ("Ask for something...", Theme::textMuted);
        input.setIndents (8, 6);
        input.onReturnKey = [this] { sendInput(); };

        claudeBtn.onClick  = [this] { choose (Provider::claude); };
        openAIBtn.onClick  = [this] { choose (Provider::openAI); };
        geminiBtn.onClick  = [this] { choose (Provider::gemini); };
        getKeyBtn.onClick  = [this]
        {
            juce::URL (chosen == Provider::claude ? "https://platform.claude.com/settings/keys"
                       : chosen == Provider::openAI ? "https://platform.openai.com/api-keys"
                                                    : "https://aistudio.google.com/api-keys").launchInDefaultBrowser();
        };
        connectBtn.strong  = true;
        connectBtn.onClick = [this] { connect(); };
        sendBtn.strong     = true;
        sendBtn.onClick    = [this] { if (session.isBusy()) session.stop(); else sendInput(); };
        newChatBtn.onClick = [this] { session.newChat(); focusInput(); };
        optionsBtn.onClick = [this] { showOptions(); };
        detachBtn.onClick  = [this] { if (onDetachToggled) onDetachToggled(); };

        for (auto* c : std::initializer_list<juce::Component*> { &claudeBtn, &openAIBtn, &geminiBtn, &keyBox, &getKeyBtn, &connectBtn,
                                                                &transcript, &input, &sendBtn, &newChatBtn, &optionsBtn, &detachBtn })
            addAndMakeVisible (c);

        session.addChangeListener (this);
        setSize (270, 500);
        update();
    }

    ~AssistantPanel() override   { session.removeChangeListener (this); }

    std::function<void()> onDetachToggled;

    void setDetached (bool isDetached)
    {
        detachBtn.setButtonText (isDetached ? "DOCK" : "DETACH");
        detachBtn.setTooltip (isDetached ? "Back into the Browser" : "Open in its own window");
    }

    void focusInput()
    {
        auto& box = session.isSetUp() ? static_cast<juce::TextEditor&> (input) : keyBox;
        if (box.isShowing())
            box.grabKeyboardFocus();
    }

    /** Takes in the session's state now rather than on its next message (for tests). */
    void update()
    {
        const bool chat = session.isSetUp(), busy = session.isBusy();
        for (auto* c : std::initializer_list<juce::Component*> { &claudeBtn, &openAIBtn, &geminiBtn, &keyBox, &getKeyBtn, &connectBtn })
        {
            c->setVisible (! chat);
            c->setEnabled (! busy);
        }
        for (auto* c : std::initializer_list<juce::Component*> { &transcript, &input, &sendBtn, &newChatBtn, &optionsBtn })
            c->setVisible (chat);

        if (chat)
            keyBox.clear();   // kept by the system's key store now, not here
        claudeBtn.strong = chosen == Provider::claude;
        openAIBtn.strong = chosen == Provider::openAI;
        geminiBtn.strong = chosen == Provider::gemini;
        newChatBtn.setEnabled (! busy);
        optionsBtn.setEnabled (! busy);
        sendBtn.setButtonText (busy ? "STOP" : "SEND");

        const auto& entries = session.getEntries();
        if (shown > entries.size() || entries.empty())
        {
            transcript.clear();
            shown = 0;
        }
        for (; shown < entries.size(); ++shown)
            append (entries[shown]);
        transcript.setVisible (chat && shown > 0);
        resized();
        repaint();
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (8);
        auto top = b.removeFromTop (24);
        detachBtn.setBounds (top.removeFromRight (58));
        top.removeFromRight (4);

        if (! session.isSetUp())
        {
            titleArea = top;
            b.removeFromTop (10);
            introArea = b.removeFromTop (78);
            auto providers = b.removeFromTop (26);
            const int third = (providers.getWidth() - 8) / 3;
            claudeBtn.setBounds (providers.removeFromLeft (third));
            geminiBtn.setBounds (providers.removeFromRight (third));
            openAIBtn.setBounds (providers.reduced (4, 0));
            b.removeFromTop (8);
            keyBox.setBounds (b.removeFromTop (28));
            b.removeFromTop (8);
            auto actions = b.removeFromTop (26);
            connectBtn.setBounds (actions.removeFromRight (actions.getWidth() / 2 - 2));
            getKeyBtn.setBounds (actions.withTrimmedRight (4));
            b.removeFromTop (8);
            statusArea = b.removeFromTop (48);
            noteArea = b.removeFromTop (150);
            return;
        }

        optionsBtn.setBounds (top.removeFromRight (62));
        top.removeFromRight (4);
        newChatBtn.setBounds (top.removeFromRight (40));
        titleArea = top.withTrimmedRight (4);
        b.removeFromTop (6);
        auto bottom = b.removeFromBottom (24);
        sendBtn.setBounds (bottom.removeFromRight (62));
        statusArea = bottom.withTrimmedRight (6);
        b.removeFromBottom (6);
        input.setBounds (b.removeFromBottom (62));
        b.removeFromBottom (6);
        transcript.setBounds (b);
        introArea = b.reduced (6, 10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        const bool chat = session.isSetUp(), busy = session.isBusy();

        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        g.drawText (chat ? session.getModelName() : juce::String ("REFRACT"), titleArea, juce::Justification::centredLeft, true);

        g.setFont (Theme::uiSize (11.0f));
        if (! chat)
        {
            const auto who = Aerion::Assistant::providerName (chosen);
            g.setColour (Theme::textMain);
            g.drawFittedText ("Ask for things in your project and have them done: write melodies, chords and drums as MIDI, balance "
                              "the mix, set plugins, sort and colour tracks. It uses your own account.", introArea, juce::Justification::topLeft, 5, 1.0f);

            const auto& problem = session.getSetupProblem();
            g.setColour (problem.isNotEmpty() && ! busy ? Theme::meterYellow : Theme::textMuted);
            g.drawFittedText (busy ? session.getActivity() : problem, statusArea, juce::Justification::topLeft, 3, 1.0f);

            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            const auto terms = chosen == Provider::gemini
                ? juce::String ("This needs a Gemini API key. Google bills it by use; on its free tier, Google may use what you send to improve its products.")
                : "This needs an API key, which " + who + " bills by use; a " + juce::String (chosen == Provider::claude ? "Claude" : "ChatGPT")
                      + " subscription does not include it.";
            g.drawFittedText (terms + " The key is kept by this computer's own key store, for all your projects.\n\n"
                                    "What you type and details of the project, such as track, clip and plugin names and settings, are sent to "
                                  + who + ". Audio never is.",
                              noteArea, juce::Justification::topLeft, 11, 1.0f);
            return;
        }

        if (session.getEntries().empty())
        {
            g.setColour (Theme::textMuted);
            g.drawFittedText ("For example:\n\n\"Write an 8-bar melody over the chords.\"\n\n\"Colour the drum tracks red and put them in a folder.\"\n\n"
                              "\"Which tracks have no plugins?\"\n\n\"The vocal gets lost in the chorus. Help me fix it.\"",
                              introArea, juce::Justification::topLeft, 14, 1.0f);
        }
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f));
        g.drawText (busy ? session.getActivity() : juce::String ("It can make mistakes."), statusArea, juce::Justification::centredLeft, true);
    }

private:
    struct FlatButton : juce::Button
    {
        explicit FlatButton (const juce::String& text) : juce::Button (text) { setButtonText (text); }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const float alpha = isEnabled() ? 1.0f : 0.45f;
            auto fill = strong ? Theme::accent.withAlpha (0.18f) : Theme::surface;
            if (over || down)
                fill = strong ? Theme::accent.withAlpha (down ? 0.4f : 0.28f) : fill.brighter (down ? 0.2f : 0.1f);
            g.setColour (fill.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour ((strong || hasKeyboardFocus (false) ? Theme::accent : Theme::border).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        }

        bool strong = false;
    };

    /** Return sends, Shift+Return starts a new line. */
    struct InputBox : juce::TextEditor
    {
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0))
            {
                insertTextAtCaret ("\n");
                return true;
            }
            return juce::TextEditor::keyPressed (key);
        }
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override   { update(); }

    void choose (Provider p)
    {
        if (p != chosen)
            keyBox.clear();   // one provider's key is of no use to the other
        chosen = p;
        update();
    }

    void connect()   { session.setUp (chosen, keyBox.getText()); }

    void sendInput()
    {
        if (session.isBusy() || input.getText().trim().isEmpty())
            return;
        session.send (input.getText());
        input.clear();
    }

    void append (const Session::Entry& entry)
    {
        using Kind = Session::Entry::Kind;
        const auto body = Theme::uiSize (12.0f), small = Theme::uiSize (10.0f);
        const auto afterStep = shown > 0 && session.getEntries()[shown - 1].kind == Kind::step;

        transcript.moveCaretToEnd();
        if (shown > 0)
            write (entry.kind == Kind::step && afterStep ? "\n" : "\n\n", small, Theme::textMuted);
        if (entry.kind == Kind::user)
            write ("YOU\n", Theme::uiSize (9.0f).withStyle (juce::Font::bold), Theme::accent);

        switch (entry.kind)
        {
            case Kind::user:
            case Kind::assistant: write (entry.text, body, Theme::textMain); break;
            case Kind::step:      write (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2 ")) + entry.text, small, Theme::textMuted); break;
            case Kind::problem:   write (entry.text, body, Theme::meterYellow); break;
        }
        transcript.moveCaretToEnd();
    }

    void write (const juce::String& text, const juce::Font& font, juce::Colour colour)
    {
        transcript.setFont (font);
        transcript.setColour (juce::TextEditor::textColourId, colour);
        transcript.insertTextAtCaret (text);
    }

    void showOptions()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Model");
        const auto models = session.getModels();
        for (int i = 0; i < models.size(); ++i)
            m.addItem (100 + i, models.getReference (i).name, true, models.getReference (i).id == session.getModel());
        m.addSeparator();
        m.addItem (1, "Remove API Key...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (optionsBtn),
                         [safe = juce::Component::SafePointer<AssistantPanel> (this), models] (int r)
        {
            if (safe == nullptr || r == 0)
                return;
            if (r >= 100 && r - 100 < models.size())
                safe->session.setModel (models.getReference (r - 100).id);
            else if (r == 1)
                Dialogs::confirm ("Remove the API key?", "Refract forgets the key and this chat. To use it again, or another "
                                  "provider, you enter a key.", "Remove", "Cancel", [safe] (bool yes)
                {
                    if (yes && safe != nullptr)
                        safe->session.removeKey();
                });
        });
    }

    Session& session;
    Provider chosen;
    size_t shown = 0;   // entries already in the transcript

    FlatButton claudeBtn { "CLAUDE" }, openAIBtn { "OPENAI" }, geminiBtn { "GEMINI" }, getKeyBtn { "GET A KEY" }, connectBtn { "CONNECT" };
    juce::TextEditor keyBox;
    juce::TextEditor transcript;
    InputBox input;
    FlatButton sendBtn { "SEND" }, newChatBtn { "NEW" }, optionsBtn { "OPTIONS" }, detachBtn { "DETACH" };
    juce::Rectangle<int> titleArea, introArea, statusArea, noteArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AssistantPanel)
};
