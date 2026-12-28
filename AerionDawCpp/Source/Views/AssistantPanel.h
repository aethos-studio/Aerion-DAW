#pragma once

// The Refract chat: a chat with the user's own account at an AI provider, which
// can act on the open project. A tab of the Browser, or a window of its own.
// Without an API key it shows how to set one up; an empty chat offers ideas and
// the project's earlier chats.

#include "RefractChat.h"
#include "../UI/Dialogs.h"

//==============================================================================
class AssistantPanel : public juce::Component, private juce::ChangeListener
{
public:
    using Session  = Aerion::Assistant::Session;
    using Provider = Aerion::Assistant::Provider;

    explicit AssistantPanel (Session& s) : session (s), chosen (s.getProvider())
    {
        keyBox.setFont (Theme::uiSize (12.0f));
        keyBox.setColour (juce::TextEditor::backgroundColourId,     Theme::bgBase);
        keyBox.setColour (juce::TextEditor::textColourId,           Theme::textMain);
        keyBox.setColour (juce::TextEditor::outlineColourId,        Theme::border);
        keyBox.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        keyBox.setTitle ("API key");
        keyBox.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        keyBox.setTextToShowWhenEmpty ("Paste your API key", Theme::textMuted);
        keyBox.setSelectAllWhenFocused (true);
        keyBox.onReturnKey = [this] { connect(); };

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

        messages.keepsEnd = true;
        messages.setTitle ("Conversation");
        start.setTitle ("New chat");
        history.setTitle ("Chats of this project");

        composer.input.onReturnKey = [this] { sendInput(); };
        composer.send.onClick      = [this] { if (session.isBusy()) session.stop(); else sendInput(); };
        composer.model.onClick     = [this] { showModels(); };
        composer.onHeightChanged   = [this] { resized(); };
        newChatBtn.onClick = [this] { setHistoryShown (false); session.newChat(); focusInput(); };
        chatsBtn.onClick   = [this] { setHistoryShown (! historyShown); };
        moreBtn.onClick    = [this] { showOptions(); };
        detachBtn.onClick  = [this] { if (onDetachToggled) onDetachToggled(); };

        for (auto* c : std::initializer_list<juce::Component*> { &claudeBtn, &openAIBtn, &geminiBtn, &keyBox, &getKeyBtn, &connectBtn,
                                                                &messages, &start, &history, &composer, &chatsBtn, &newChatBtn, &moreBtn, &detachBtn })
            addAndMakeVisible (c);

        session.addChangeListener (this);
        setSize (270, 500);
        update();
    }

    ~AssistantPanel() override   { session.removeChangeListener (this); }

    std::function<void()> onDetachToggled;

    void setDetached (bool isDetached)
    {
        using Icon = RefractChat::IconButton::Icon;
        detachBtn.setIcon (isDetached ? Icon::dock : Icon::detach, isDetached ? "Back into the Browser" : "Open in its own window");
    }

    void focusInput()
    {
        auto& box = session.isSetUp() ? static_cast<juce::TextEditor&> (composer.input) : keyBox;
        if (box.isShowing())
            box.grabKeyboardFocus();
    }

    /** All chats of the project in place of the one that is open. */
    void setHistoryShown (bool shouldShow)
    {
        historyShown = shouldShow;
        update();
    }

    /** Takes in the session's state now rather than on its next message (for tests). */
    void update()
    {
        const bool chat = session.isSetUp(), busy = session.isBusy();
        const auto& entries = session.getEntries();
        historyShown = historyShown && chat;
        for (auto* c : std::initializer_list<juce::Component*> { &claudeBtn, &openAIBtn, &geminiBtn, &keyBox, &getKeyBtn, &connectBtn })
        {
            c->setVisible (! chat);
            c->setEnabled (! busy);
        }
        for (auto* c : std::initializer_list<juce::Component*> { &chatsBtn, &newChatBtn, &moreBtn })
        {
            c->setVisible (chat);
            c->setEnabled (! busy);
        }

        if (chat)
            keyBox.clear();   // kept by the system's key store now, not here
        claudeBtn.strong = chosen == Provider::claude;
        openAIBtn.strong = chosen == Provider::openAI;
        geminiBtn.strong = chosen == Provider::gemini;

        using Icon = RefractChat::IconButton::Icon;
        chatsBtn.setIcon (historyShown ? Icon::back : Icon::chats, historyShown ? "Back to the chat" : "Chats of this project");
        composer.send.setIcon (busy ? Icon::stop : Icon::send, busy ? "Stop" : "Send");
        composer.model.setButtonText (session.getModelName());
        composer.model.setEnabled (! busy);

        const bool toEnd = messages.isAtEnd() || (shown < entries.size() && entries.back().kind == Kind::user);
        if (shownChat != session.getChatNumber() || shown > entries.size())
        {
            messages.clear();
            steps = nullptr;
            working = nullptr;
            shown = 0;
            shownChat = session.getChatNumber();
        }
        if (working == nullptr)
            working = &messages.add (std::make_unique<RefractChat::Working>(), 12);
        const bool newOnes = shown < entries.size();
        for (; shown < entries.size(); ++shown)
            append (entries[shown]);
        working->setVisible (busy);
        working->setActivity (session.getActivity());

        composer.setVisible (chat && ! historyShown);
        messages.setVisible (chat && ! historyShown && ! entries.empty());
        start.setVisible (chat && ! historyShown && entries.empty());
        history.setVisible (historyShown);
        if (start.isVisible())   fillStart();
        if (history.isVisible()) fillHistory();

        resized();
        messages.arrange (toEnd || newOnes);
        start.arrange (false);
        history.arrange (false);
        repaint();
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (10, 8);
        auto top = b.removeFromTop (26);
        detachBtn.setBounds (top.removeFromRight (26));

        if (! session.isSetUp())
        {
            titleArea = top;
            b.removeFromTop (8);
            markArea = b.removeFromTop (48);
            b.removeFromTop (10);
            introArea = b.removeFromTop (82);
            auto providers = b.removeFromTop (28);
            const int third = (providers.getWidth() - 8) / 3;
            claudeBtn.setBounds (providers.removeFromLeft (third));
            geminiBtn.setBounds (providers.removeFromRight (third));
            openAIBtn.setBounds (providers.reduced (4, 0));
            b.removeFromTop (8);
            keyBox.setBounds (b.removeFromTop (28));
            b.removeFromTop (8);
            auto actions = b.removeFromTop (28);
            connectBtn.setBounds (actions.removeFromRight (actions.getWidth() / 2 - 2));
            getKeyBtn.setBounds (actions.withTrimmedRight (4));
            b.removeFromTop (8);
            statusArea = b.removeFromTop (48);
            noteArea = b.removeFromTop (160);
            return;
        }

        moreBtn.setBounds (top.removeFromRight (26));
        newChatBtn.setBounds (top.removeFromRight (26));
        chatsBtn.setBounds (historyShown ? top.removeFromLeft (26) : top.removeFromRight (26));
        markArea = historyShown ? juce::Rectangle<int>() : top.removeFromLeft (20).withSizeKeepingCentre (18, 18);
        titleArea = top.withTrimmedLeft (6).withTrimmedRight (4);
        b.removeFromTop (8);
        history.setBounds (b);

        statusArea = b.removeFromBottom (16);
        b.removeFromBottom (2);
        composer.setSize (b.getWidth(), composer.getHeight());   // the text wraps at this width
        composer.setBounds (b.removeFromBottom (juce::jmin (composer.getIdealHeight(), juce::jmax (68, b.getHeight() / 2))));
        b.removeFromBottom (8);
        messages.setBounds (b);
        start.setBounds (b);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        const bool chat = session.isSetUp(), busy = session.isBusy();
        if (! markArea.isEmpty())
            RefractChat::drawMark (g, markArea.toFloat());

        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        g.drawText (historyShown ? juce::String ("Chats") : chat && session.getChatTitle().isNotEmpty() ? session.getChatTitle() : juce::String ("Refract"),
                    titleArea, juce::Justification::centredLeft, true);

        if (! chat)
        {
            g.setFont (Theme::uiSize (11.0f));
            const auto who = Aerion::Assistant::providerName (chosen);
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

        if (! historyShown)
        {
            g.setColour (Theme::textMuted.withAlpha (0.8f));
            g.setFont (Theme::uiSize (9.0f));
            g.drawText ("Refract can make mistakes.", statusArea, juce::Justification::centred, true);
        }
    }

private:
    using Kind = Aerion::Assistant::Entry::Kind;

    struct FlatButton : juce::Button
    {
        explicit FlatButton (const juce::String& text) : juce::Button (text) { setButtonText (text); }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const float alpha = isEnabled() ? 1.0f : 0.45f;
            if (strong)
                g.setGradientFill (RefractChat::spectrum (r, alpha * (down ? 0.45f : over ? 0.36f : 0.24f)));
            else
                g.setColour (Theme::surface.brighter (down ? 0.2f : over ? 0.1f : 0.0f).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, 7.0f);
            if (strong) g.setGradientFill (RefractChat::spectrum (r, alpha));
            else        g.setColour ((hasKeyboardFocus (false) ? Theme::accent : Theme::border).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r, 7.0f, hasKeyboardFocus (false) ? 1.6f : 1.0f);
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (9.5f).withStyle (juce::Font::bold));
            g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        }

        bool strong = false;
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
        if (session.isBusy() || composer.input.getText().trim().isEmpty())
            return;
        session.send (composer.input.getText());
        composer.input.clear();
        resized();
    }

    void append (const Aerion::Assistant::Entry& entry)
    {
        // The working sign stays the last one.
        if (entry.kind == Kind::step)
        {
            if (steps == nullptr)
                steps = &messages.insertBeforeLast (std::make_unique<RefractChat::Steps>(), 8);
            steps->add (entry.text);
            return;
        }
        steps = nullptr;
        messages.insertBeforeLast (std::make_unique<RefractChat::Message> (entry.kind, entry.text), entry.kind == Kind::user ? 16 : 10);
    }

    //==============================================================================
    // A row's click may take the row away: it is acted on afterwards.
    std::function<void()> later (std::function<void (AssistantPanel&)> f)
    {
        return [safe = juce::Component::SafePointer<AssistantPanel> (this), f = std::move (f)]
        {
            juce::MessageManager::callAsync ([safe, f] { if (safe != nullptr) f (*safe); });
        };
    }

    void addChats (RefractChat::Column& column, size_t most)
    {
        const auto& chats = session.getChats();
        for (size_t i = 0; i < juce::jmin (most, chats.size()); ++i)
        {
            const auto id = chats[i].id;
            column.add (std::make_unique<RefractChat::Row> (chats[i].title, RefractChat::whenText (chats[i].changed),
                                                            later ([id] (auto& p) { p.historyShown = false; p.session.resume (id); p.focusInput(); }),
                                                            later ([id] (auto& p) { p.session.deleteChat (id); })), 5);
        }
    }

    void fillStart()
    {
        start.clear();
        start.add (std::make_unique<RefractChat::Welcome>());
        for (auto* idea : { "Write an 8-bar melody over the chords", "Put the drum tracks in a red folder",
                            "Which tracks have no plugins?", "The vocal gets lost in the chorus. Help me fix it" })
            start.add (std::make_unique<RefractChat::Row> (idea, juce::String(), later ([idea] (auto& p)
            {
                p.composer.input.setText (idea);   // to change or send
                p.composer.input.moveCaretToEnd();
                p.resized();
                p.focusInput();
            })), 5);

        const auto count = session.getChats().size();
        if (count == 0)
            return;
        start.add (std::make_unique<RefractChat::Heading> ("Go on with"), 14);
        addChats (start, 3);
        if (count > 3)
            start.add (std::make_unique<RefractChat::Row> ("All " + juce::String ((int) count) + " chats", juce::String(),
                                                           later ([] (auto& p) { p.setHistoryShown (true); })), 5);
    }

    void fillHistory()
    {
        history.clear();
        if (session.getChats().empty())
            history.add (std::make_unique<RefractChat::Note> ("Your chats about this project appear here, so you can go on with them later."));
        addChats (history, session.getChats().size());
    }

    //==============================================================================
    void showModels()
    {
        juce::PopupMenu m;
        const auto models = session.getModels();
        for (int i = 0; i < models.size(); ++i)
            m.addItem (100 + i, models.getReference (i).name, true, models.getReference (i).id == session.getModel());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (composer.model),
                         [safe = juce::Component::SafePointer<AssistantPanel> (this), models] (int r)
        {
            if (safe != nullptr && r >= 100 && r - 100 < models.size())
                safe->session.setModel (models.getReference (r - 100).id);
        });
    }

    void showOptions()
    {
        juce::PopupMenu m;
        m.addItem (2, "Delete This Chat", ! session.getEntries().empty());
        m.addSeparator();
        m.addItem (1, "Remove API Key...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreBtn),
                         [safe = juce::Component::SafePointer<AssistantPanel> (this)] (int r)
        {
            if (safe == nullptr)
                return;
            if (r == 2)
                safe->session.deleteChat (safe->session.getChatId());
            else if (r == 1)
                Dialogs::confirm ("Remove the API key?", "Refract forgets the key. To use it again, or another provider, you enter a key. "
                                  "Your chats stay with their projects.", "Remove", "Cancel", [safe] (bool yes)
                {
                    if (yes && safe != nullptr)
                        safe->session.removeKey();
                });
        });
    }

    Session& session;
    Provider chosen;
    size_t shown = 0;       // entries already among the messages
    int shownChat = -1;     // the chat they are from
    bool historyShown = false;

    FlatButton claudeBtn { "CLAUDE" }, openAIBtn { "OPENAI" }, geminiBtn { "GEMINI" }, getKeyBtn { "GET A KEY" }, connectBtn { "CONNECT" };
    juce::TextEditor keyBox;
    RefractChat::Column messages, start, history;
    RefractChat::Steps* steps = nullptr;       // of `messages`, while more may come
    RefractChat::Working* working = nullptr;   // of `messages`, always the last
    RefractChat::Composer composer;
    using IconButton = RefractChat::IconButton;
    IconButton chatsBtn { IconButton::Icon::chats, "Chats of this project" }, newChatBtn { IconButton::Icon::add, "New chat" },
               moreBtn { IconButton::Icon::more, "Options" }, detachBtn { IconButton::Icon::detach, "Open in its own window" };
    juce::Rectangle<int> markArea, titleArea, introArea, statusArea, noteArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AssistantPanel)
};
