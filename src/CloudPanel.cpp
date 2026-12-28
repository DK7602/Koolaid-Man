#include "CloudPanel.h"

using namespace skin;
namespace sv = km::songsavant;

namespace
{
    juce::String ago (juce::int64 ms)
    {
        if (ms <= 0) return "not yet";
        const auto mins = (juce::Time::currentTimeMillis() - ms) / 60000;
        if (mins < 1) return "just now";
        if (mins < 60) return juce::String (mins) + (mins == 1 ? " minute ago" : " minutes ago");
        if (mins < 60 * 24) return juce::String (mins / 60) + (mins / 60 == 1 ? " hour ago" : " hours ago");
        return juce::Time (ms).formatted ("%b %d");
    }

    const juce::Colour ink { 0xff3a0726 };          // dark text on the bright buttons

    void drawCloud (juce::Graphics& g, juce::Rectangle<float> c, bool filled, float stroke)
    {
        // three bumps on a flat bottom
        juce::Path cloud;
        const float bh = c.getHeight();
        cloud.addEllipse (c.getX(), c.getBottom() - bh * 0.62f, bh * 0.62f, bh * 0.62f);
        cloud.addEllipse (c.getX() + c.getWidth() * 0.22f, c.getY(), bh * 0.95f, bh * 0.95f);
        cloud.addEllipse (c.getRight() - bh * 0.7f, c.getBottom() - bh * 0.7f, bh * 0.7f, bh * 0.7f);
        cloud.addRectangle (c.getX() + bh * 0.31f, c.getBottom() - bh * 0.31f, c.getWidth() - bh * 0.66f, bh * 0.31f);
        if (filled) g.fillPath (cloud);
        else g.strokePath (cloud, juce::PathStrokeType (stroke));
    }
}

//==============================================================================
void CloudButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    // fixed colours: it sits on the header art, the same in both looks
    auto r = getLocalBounds().toFloat().reduced (1.5f);
    const bool open = getToggleState();
    const juce::Colour accent = on ? col::cyan : col::yellow;
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.5f), r.getHeight() * 0.5f);
    g.setColour (open ? juce::Colour (0xff1d4c66) : juce::Colour (0xf0140d26).brighter (over ? 0.25f : 0.0f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (accent.withAlpha (over || open ? 1.0f : 0.85f));
    g.drawRoundedRectangle (r.reduced (1.0f), r.getHeight() * 0.5f - 1.0f, on ? 2.2f : 1.6f);
    if (down) { g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }

    auto icon = r.withWidth (r.getHeight() * 1.25f).withTrimmedLeft (r.getHeight() * 0.32f).reduced (0.0f, r.getHeight() * 0.27f);
    g.setColour (accent);
    drawCloud (g, icon, true, 2.0f);
    auto text = r.withTrimmedLeft (icon.getRight() - r.getX() + 6.0f).withTrimmedRight (12.0f);
    g.setFont (Skin::get().heavyItalic (r.getHeight() * 0.56f));
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawText ("CLOUD", text.translated (1.5f, 1.5f), juce::Justification::centred);
    g.setColour (juce::Colours::white);
    g.drawText ("CLOUD", text, juce::Justification::centred);
    if (needsYou)
    {
        g.setColour (juce::Colour (0xffff3b4e));
        g.fillEllipse (r.getRight() - 14.0f, r.getY() - 2.0f, 13.0f, 13.0f);
        g.setColour (juce::Colours::white);
        g.drawEllipse (r.getRight() - 14.0f, r.getY() - 2.0f, 13.0f, 13.0f, 1.4f);
    }
}

//==============================================================================
/** The panel's buttons: bright (the main thing to do) or outlined. */
class CloudPanel::Pill : public juce::Button
{
public:
    Pill (const juce::String& text, bool brightOne) : juce::Button (text), bright (brightOne)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        const float rad = juce::jmin (12.0f, r.getHeight() * 0.5f);
        g.setOpacity (isEnabled() ? 1.0f : 0.45f);
        if (bright)
        {
            juce::ColourGradient grad (col::yellow, 0, r.getY(), juce::Colour (0xffff9d2e), 0, r.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, rad);
        }
        else
        {
            g.setColour (col::menuBg.withAlpha (0.9f));
            g.fillRoundedRectangle (r, rad);
            g.setColour (col::cyan);
            g.drawRoundedRectangle (r.reduced (1.0f), rad, 2.0f);
        }
        if (isEnabled() && (over || down))
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.25f : 0.14f));
            g.fillRoundedRectangle (r, rad);
        }
        g.setFont (Skin::get().heavyItalic (juce::jmin (21.0f, r.getHeight() * 0.48f)));
        g.setColour (bright ? ink : col::text);
        g.drawText (getButtonText(), r.reduced (10.0f, 0.0f), juce::Justification::centred, true);
    }
    bool bright;
};

//==============================================================================
CloudPanel::CloudPanel (sv::DropsStore& s) : store (s)
{
    setWantsKeyboardFocus (true);
    setVisible (false);
    homeBtn = std::make_unique<Pill> ("THIS IS MY HOME COMPUTER: TURN IT ON", true);
    laptopBtn = std::make_unique<Pill> ("THIS IS MY LAPTOP: I HAVE A CODE", false);
    joinBtn = std::make_unique<Pill> ("JOIN", true);
    backBtn = std::make_unique<Pill> ("BACK", false);
    codeBtn = std::make_unique<Pill> ("SHOW MY CODE", false);
    syncBtn = std::make_unique<Pill> ("SYNC NOW", true);
    roleBtn = std::make_unique<Pill> ("MAKE THIS MY LAPTOP", false);
    offBtn = std::make_unique<Pill> ("TURN OFF HERE", false);
    closeBtn = std::make_unique<Pill> ("CLOSE", false);
    keepMineBtn = std::make_unique<Pill> ("KEEP THIS COMPUTER'S", true);
    keepTheirsBtn = std::make_unique<Pill> ("KEEP THE OTHER ONE", false);

    homeBtn->onClick = [this] { startHome(); };
    laptopBtn->onClick = [this]
    {
        typingCode = true;
        message.clear();
        refresh();
        codeBox.grabKeyboardFocus();
    };
    joinBtn->onClick = [this] { startJoin(); };
    backBtn->onClick = [this] { typingCode = false; codeBox.clear(); message.clear(); refresh(); };
    codeBtn->onClick = [this] { codeShown = ! codeShown; refresh(); };
    syncBtn->onClick = [this]
    {
        syncAskedAt = juce::Time::currentTimeMillis();
        store.syncNow();
        message = "Syncing...";
        refresh();
    };
    roleBtn->onClick = [this]
    {
        const bool wasHome = ga::loadSettings().role == ga::Role::home;
        store.setRole (wasHome ? ga::Role::away : ga::Role::home);
        message = wasHome ? "This is your laptop now (for all your Grabber Audio apps on it)."
                          : "This is your home computer now (for all your Grabber Audio apps on it).";
        changed();
        refresh();
    };
    offBtn->onClick = [this]
    {
        if (! offArmed)
        {
            offArmed = true;
            message = "Click again to stop syncing on this computer, in all your apps here (the cloud keeps everything).";
            refresh();
            return;
        }
        offArmed = false;
        store.turnOff();
        codeShown = typingCode = false;
        syncAskedAt = 0;
        message = "The cloud is off on this computer. Your drops here and in the cloud are kept.";
        changed();
        refresh();
    };
    closeBtn->onClick = [this] { close(); };
    auto keep = [this] (bool mine)
    {
        if (clashList.empty()) return;
        const auto c = clashList.front();
        store.keep (c.mine, mine);
        message = mine ? "Kept this computer's drops for \"" + c.mine.name + "\"."
                       : "Kept the other computer's drops for \"" + c.mine.name + "\".";
        changed();
        refresh();
    };
    keepMineBtn->onClick = [keep] { keep (true); };
    keepTheirsBtn->onClick = [keep] { keep (false); };
    for (auto* b : pills())
        addChildComponent (b);

    codeBox.setFont (Skin::get().wideBold (24.0f));
    codeBox.setJustification (juce::Justification::centred);
    codeBox.setTextToShowWhenEmpty ("ABCD-EFGH-JKLM-NPQR-STUV", col::textDim);
    codeBox.setInputRestrictions (40);
    codeBox.setColour (juce::TextEditor::backgroundColourId, col::menuBg2);
    codeBox.setColour (juce::TextEditor::textColourId, col::text);
    codeBox.setColour (juce::TextEditor::outlineColourId, col::cyan);
    codeBox.setColour (juce::TextEditor::focusedOutlineColourId, col::yellow);
    codeBox.onReturnKey = [this] { startJoin(); };
    codeBox.onEscapeKey = [this] { close(); };
    addChildComponent (codeBox);
}

CloudPanel::~CloudPanel()
{
    stopTimer();
}

std::vector<CloudPanel::Pill*> CloudPanel::pills() const
{
    return { homeBtn.get(), laptopBtn.get(), joinBtn.get(), backBtn.get(), codeBtn.get(), syncBtn.get(), roleBtn.get(),
             offBtn.get(), closeBtn.get(), keepMineBtn.get(), keepTheirsBtn.get() };
}

void CloudPanel::clickForTests (const juce::String& text)
{
    for (auto* b : pills())
        if (b->isVisible() && b->isEnabled() && b->getButtonText() == text && b->onClick)
        {
            b->onClick();
            return;
        }
}

void CloudPanel::show()
{
    message.clear();
    syncAskedAt = 0;
    typingCode = offArmed = false;
    store.refresh();          // (when it's on: a sync soon, so what's shown is fresh)
    setVisible (true);
    toFront (true);
    refresh();
    grabKeyboardFocus();
    startTimer (1000);
}

void CloudPanel::close()
{
    stopTimer();
    typingCode = codeShown = offArmed = false;
    codeBox.clear();
    setVisible (false);
    if (onClose) onClose();
}

bool CloudPanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

void CloudPanel::startHome()
{
    if (busy) return;
    busy = true;
    message = "Turning it on...";
    refresh();
    juce::Component::SafePointer<CloudPanel> safe (this);
    juce::Thread::launch ([safe]
    {
        juce::String code;
        const auto problem = sv::DropsStore::turnOn (ga::Role::home, code);
        juce::MessageManager::callAsync ([safe, problem]
        {
            if (safe == nullptr) return;
            safe->busy = false;
            safe->codeShown = problem.isEmpty();
            safe->message = problem.isEmpty() ? juce::String ("It's on. Type the code below on your laptop (in any of your apps).") : problem;
            if (problem.isEmpty()) safe->store.refresh();
            safe->changed();
            safe->refresh();
        });
    });
}

void CloudPanel::startJoin()
{
    if (busy) return;
    if (ga::normaliseCode (codeBox.getText()).isEmpty())
    {
        message = "The code is 20 letters and numbers (dashes and spaces don't matter). Your home computer shows it: CLOUD > SHOW MY CODE.";
        refresh();
        return;
    }
    busy = true;
    message = "Joining...";
    refresh();
    juce::Component::SafePointer<CloudPanel> safe (this);
    const auto typed = codeBox.getText();
    juce::Thread::launch ([safe, typed]
    {
        const auto problem = sv::DropsStore::join (typed, ga::Role::away);
        juce::MessageManager::callAsync ([safe, problem]
        {
            if (safe == nullptr) return;
            safe->busy = false;
            if (problem.isEmpty())
            {
                safe->typingCode = false;
                safe->codeBox.clear();
                safe->store.refresh();
                safe->syncAskedAt = juce::Time::currentTimeMillis();   // (the message says when the first sync is done)
            }
            safe->message = problem.isEmpty() ? juce::String ("Joined. The drops from your home computer are coming down now.") : problem;
            safe->changed();
            safe->refresh();
        });
    });
}

//==============================================================================
juce::String CloudPanel::problemText (const juce::String& err)
{
    if (err == "offline" || err == "server-error") return "Couldn't reach the cloud (no internet?). It keeps trying by itself.";
    if (err == "unknown-code")
        return "The cloud doesn't know this computer's code. Compare it with your home computer's (SHOW MY CODE on both): "
               "if they differ, TURN OFF HERE and join again with the home computer's code.";
    if (err == "bad-code") return "This computer's code isn't a whole code. TURN OFF HERE and join again with your home computer's code.";
    if (err == "busy") return "Another copy of Koolaid Man on this computer is syncing: it tries again in a moment.";
    if (err == "cloud-full") return "Your cloud is full (8 GB). Nothing new goes up until there's room.";
    if (err.startsWith ("The cloud refused")) return err;
    return "The cloud's answer wasn't what Koolaid Man expected (" + err + "). It tries again every few minutes.";
}

bool CloudPanel::needsYou (sv::DropsStore& s)
{
    if (! sv::DropsStore::cloudIsOn()) return false;
    const auto err = s.sync().lastError();
    return ! s.clashes().empty() || err == "unknown-code" || err == "bad-code" || err == "cloud-full" || err.startsWith ("The cloud refused");
}

juce::String CloudPanel::statusLine() const
{
    if (! sv::DropsStore::cloudIsOn()) return "Off";
    auto& sync = store.sync();
    auto err = sync.lastError();
    if (err == "off") err.clear();
    const int waiting = sync.waiting();
    const bool neverSynced = sync.lastSynced() <= 0;
    if (err == "offline" || err == "server-error")
        return waiting > 0 ? "No internet right now: " + juce::String (waiting) + (waiting == 1 ? " change waits" : " changes wait")
                                 + " to go up (it catches up by itself)"
                           : "No internet right now: it catches up by itself";
    if (err.startsWith ("The cloud refused") || err == "cloud-full" || (err.isNotEmpty() && neverSynced)) return problemText (err);
    if (waiting > 0) return juce::String (waiting) + (waiting == 1 ? " change" : " changes") + " going up...";
    if (neverSynced) return "Syncing for the first time...";
    return "Up to date (synced " + ago (sync.lastSynced()) + ")";
}

juce::String CloudPanel::dropsLine() const
{
    const auto c = store.count();
    if (c.songs == 0)
        return "Drops: none yet. Make transitions for a Song Savant song and save your project: they go up then";
    return "Drops: " + juce::String (c.transitions) + (c.transitions == 1 ? " transition" : " transitions") + " in the cloud, for "
           + juce::String (c.songs) + (c.songs == 1 ? " song" : " songs");
}

juce::StringArray CloudPanel::infoLines() const
{
    juce::StringArray lines;
    const auto s = ga::loadSettings();
    lines.add ("This computer: " + s.deviceName + (s.role == ga::Role::home ? ", your home computer"
                                                  : s.role == ga::Role::away ? ", your laptop (away from home)"
                                                                             : ", not set as home or laptop yet"));
    lines.add (statusLine());
    lines.add (dropsLine());
    lines.add ("What goes up: the transitions you make for Song Savant songs, each time you save your project");
    juce::StringArray others;
    for (auto& d : store.computers())
        if (d.id != s.deviceId && ! d.deleted)
        {
            const auto role = juce::JSON::parse (d.data).getProperty ("role", {}).toString();
            others.add (d.name + (role == "home" ? " (home)" : role == "away" ? " (laptop)" : "") + ", seen " + ago (d.modified));
        }
    lines.add (others.isEmpty() ? juce::String ("Your other computers: none yet (type the code on your other computer)")
                                : "Your other computers: " + others.joinIntoString ("; "));
    return lines;
}

juce::String CloudPanel::offText() const
{
    if (typingCode)
        return "Type the code your home computer shows (CLOUD > SHOW MY CODE, in Koolaid Man or any of your Grabber Audio apps). "
               "Then the drops you make here are at home too, and the other way round.";
    return "Keep the drops you make for your Song Savant songs in your own cloud, so the transitions you make on your laptop are "
           "there at home too (and the other way round).\n\n"
           "One code covers all your Grabber Audio apps on a computer: turned on in Song Savant, it's on here too. Start on your "
           "home computer: TURN IT ON shows a code. Type that code on your laptop. No internet? It keeps working and catches up later.";
}

void CloudPanel::timerCallback()
{
    if (! isVisible()) return;
    if (syncAskedAt > 0)
    {
        const auto now = juce::Time::currentTimeMillis();
        const auto err = store.sync().lastError();
        if (store.sync().lastSynced() >= syncAskedAt)
        {
            message = "Synced just now. " + dropsLine() + ".";
            syncAskedAt = 0;
        }
        else if (now - syncAskedAt > waitBeforeSayingItFailedMs && err.isNotEmpty() && err != "off")
        {
            message = "Couldn't sync: " + problemText (err);
            syncAskedAt = 0;
        }
        else if (now - syncAskedAt > waitBeforeGivingUpMs)
        {
            message = "No answer from the cloud yet. It keeps trying by itself; check the internet connection.";
            syncAskedAt = 0;
        }
    }
    refresh();
}

void CloudPanel::refresh()
{
    const bool on = sv::DropsStore::cloudIsOn();
    clashList = on ? store.clashes() : std::vector<ga::Sync::Clash> {};
    homeBtn->setVisible (! on && ! typingCode);
    laptopBtn->setVisible (! on && ! typingCode);
    codeBox.setVisible (! on && typingCode);
    joinBtn->setVisible (! on && typingCode);
    backBtn->setVisible (! on && typingCode);
    for (auto* b : { homeBtn.get(), laptopBtn.get(), joinBtn.get() }) b->setEnabled (! busy);
    for (auto* b : { codeBtn.get(), syncBtn.get(), roleBtn.get(), offBtn.get() }) b->setVisible (on);
    codeBtn->setButtonText (codeShown ? "HIDE MY CODE" : "SHOW MY CODE");
    roleBtn->setButtonText (ga::loadSettings().role == ga::Role::home ? "MAKE THIS MY LAPTOP" : "MAKE THIS MY HOME COMPUTER");
    offBtn->setButtonText (offArmed ? "YES, TURN IT OFF" : "TURN OFF HERE");
    keepMineBtn->setVisible (on && ! clashList.empty());
    keepTheirsBtn->setVisible (on && ! clashList.empty());
    closeBtn->setVisible (true);
    resized();
    repaint();
}

void CloudPanel::resized()
{
    card = getLocalBounds().toFloat().withSizeKeepingCentre (juce::jmin (980.0f, (float) getWidth() - 40.0f),
                                                               juce::jmin (690.0f, (float) getHeight() - 40.0f));
    auto r = card.reduced (44.0f, 28.0f);
    r.removeFromTop (98.0f);                              // the title
    auto bottom = r.removeFromBottom (50.0f);
    closeBtn->setBounds (bottom.removeFromRight (130.0f).toNearestInt());
    if (sv::DropsStore::cloudIsOn())
    {
        bottom.removeFromRight (12.0f);
        offBtn->setBounds (bottom.removeFromRight (offArmed ? 230.0f : 200.0f).toNearestInt());
        bottom.removeFromRight (12.0f);
        roleBtn->setBounds (bottom.removeFromRight (340.0f).toNearestInt());
        syncBtn->setBounds (bottom.removeFromLeft (170.0f).toNearestInt());
        r.removeFromBottom (12.0f);
        messageArea = r.removeFromBottom (30.0f);
        r.removeFromBottom (6.0f);
        clashArea = clashList.empty() ? juce::Rectangle<float>() : r.removeFromBottom (112.0f);
        if (! clashList.empty())
        {
            auto row = clashArea.reduced (18.0f, 12.0f).removeFromBottom (42.0f);
            keepMineBtn->setBounds (row.removeFromLeft (270.0f).toNearestInt());
            row.removeFromLeft (12.0f);
            keepTheirsBtn->setBounds (row.removeFromLeft (250.0f).toNearestInt());
            r.removeFromBottom (10.0f);
        }
        codeArea = r.removeFromBottom (codeShown ? 108.0f : 58.0f);
        codeBtn->setBounds (codeArea.withTrimmedLeft (codeArea.getWidth() - 220.0f).reduced (8.0f, 0.0f)
                                    .removeFromTop (58.0f).reduced (0.0f, 8.0f).toNearestInt());
        r.removeFromBottom (10.0f);
        textArea = r;
    }
    else
    {
        juce::AttributedString a;
        a.append (offText(), Skin::get().wide (20.0f), col::text);
        juce::TextLayout layout;
        layout.createLayout (a, r.getWidth());
        textArea = r.removeFromTop (layout.getHeight() + 14.0f);
        r.removeFromTop (14.0f);
        if (typingCode)
        {
            auto row = r.removeFromTop (54.0f);
            backBtn->setBounds (row.removeFromRight (120.0f).toNearestInt());
            row.removeFromRight (12.0f);
            joinBtn->setBounds (row.removeFromRight (130.0f).toNearestInt());
            row.removeFromRight (12.0f);
            codeBox.setBounds (row.toNearestInt());
        }
        else
        {
            homeBtn->setBounds (r.removeFromTop (54.0f).withWidth (560.0f).toNearestInt());
            r.removeFromTop (14.0f);
            laptopBtn->setBounds (r.removeFromTop (54.0f).withWidth (560.0f).toNearestInt());
        }
        r.removeFromTop (14.0f);
        messageArea = r.removeFromTop (60.0f);
        codeArea = clashArea = {};
    }
}

void CloudPanel::paint (juce::Graphics& g)
{
    const auto& sk = Skin::get();
    g.fillAll (juce::Colours::black.withAlpha (sk.getTheme() == Theme::light ? 0.35f : 0.6f));

    // the card, like the manual
    auto c = card;
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (c.translated (0.0f, 6.0f), 18.0f);
    juce::ColourGradient bg (col::panelTop, 0, c.getY(), col::panelBot, 0, c.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRoundedRectangle (c, 18.0f);
    g.setColour (col::cyan.withAlpha (0.25f));
    g.drawRoundedRectangle (c.reduced (1.0f), 18.0f, 7.0f);
    g.setColour (col::cyan);
    g.drawRoundedRectangle (c.reduced (2.5f), 17.0f, 2.5f);
    g.setColour (col::hotPink.withAlpha (0.7f));
    g.drawRoundedRectangle (c.reduced (7.0f), 13.0f, 1.2f);

    // the title
    auto top = card.reduced (44.0f, 28.0f).removeFromTop (98.0f);
    auto titleRow = top.removeFromTop (56.0f);
    g.setColour (col::cyan);
    drawCloud (g, titleRow.withWidth (58.0f).reduced (0.0f, 12.0f), true, 2.0f);
    auto title = titleRow.withTrimmedLeft (74.0f);
    g.setFont (sk.heavyItalic (44.0f));
    g.setColour (ink);
    g.drawText ("CLOUD", title.translated (3.0f, 3.0f), juce::Justification::centredLeft);
    juce::ColourGradient tg (col::yellow, 0, title.getY() + 8.0f, col::hotPink, 0, title.getBottom() - 4.0f, false);
    g.setGradientFill (tg);
    g.drawText ("CLOUD", title, juce::Justification::centredLeft);
    g.setColour (sk.getTheme() == Theme::light ? juce::Colour (0xff1d7fc4) : col::cyan);
    g.setFont (sk.bold (21.0f));
    g.drawText ("Your drops on your laptop and at home", top.removeFromTop (30.0f), juce::Justification::centredLeft, true);

    const bool on = sv::DropsStore::cloudIsOn();
    if (! on)
    {
        juce::AttributedString a;
        a.append (offText(), sk.wide (20.0f), col::text);
        a.setLineSpacing (3.0f);
        juce::TextLayout layout;
        layout.createLayout (a, textArea.getWidth());
        layout.draw (g, textArea);
    }
    else
    {
        auto t = textArea;
        for (auto& line : infoLines())
        {
            juce::AttributedString a;
            a.append (line, sk.wide (19.5f), col::text);
            juce::TextLayout layout;
            layout.createLayout (a, t.getWidth() - 22.0f);
            const float h = juce::jmax (34.0f, layout.getHeight() + 10.0f);
            auto row = t.removeFromTop (h);
            g.setColour (col::cyan);
            g.fillEllipse (row.getX(), row.getY() + 12.0f, 8.0f, 8.0f);
            layout.draw (g, row.withTrimmedLeft (22.0f).withTrimmedTop (5.0f));
        }

        // the code (only when asked: it works like a password)
        auto cb = codeArea;
        g.setColour (col::menuBg.withAlpha (0.7f));
        g.fillRoundedRectangle (cb, 12.0f);
        auto in = cb.reduced (18.0f, 8.0f);
        g.setColour (col::textDim);
        g.setFont (sk.bold (19.0f));
        g.drawText ("Your sync code", in.removeFromTop (42.0f), juce::Justification::centredLeft, true);
        if (codeShown)
        {
            g.setColour (col::yellow);
            g.setFont (sk.wideBold (28.0f));
            g.drawText (ga::showCode (ga::loadSettings().code), in.removeFromTop (30.0f), juce::Justification::centredLeft, true);
            g.setColour (col::textDim);
            g.setFont (sk.wide (16.0f));
            g.drawText ("Type it on your other computer. Keep it to yourself: it works like a password.", in, juce::Justification::centredLeft, true);
        }

        // drops saved on both computers before they caught up
        if (! clashList.empty())
        {
            const auto& cl = clashList.front();
            g.setColour (col::yellow.withAlpha (0.12f));
            g.fillRoundedRectangle (clashArea, 12.0f);
            g.setColour (col::yellow);
            g.drawRoundedRectangle (clashArea, 12.0f, 1.4f);
            auto in2 = clashArea.reduced (18.0f, 10.0f);
            g.setFont (sk.bold (20.0f));
            g.setColour (col::text);
            g.drawText ("The drops for \"" + cl.mine.name + "\" were changed on both computers"
                            + (clashList.size() > 1 ? "   (+" + juce::String ((int) clashList.size() - 1) + " more)" : juce::String()),
                        in2.removeFromTop (26.0f), juce::Justification::centredLeft, true);
            g.setColour (col::textDim);
            g.setFont (sk.wide (16.0f));
            g.drawText ("Which ones do you want to keep?", in2.removeFromTop (22.0f), juce::Justification::centredLeft, true);
        }
    }

    if (message.isNotEmpty())
    {
        juce::AttributedString a;
        a.append (message, sk.bold (19.0f), sk.getTheme() == Theme::light ? juce::Colour (0xffe0258f) : col::yellow);
        juce::TextLayout layout;
        layout.createLayout (a, messageArea.getWidth());
        layout.draw (g, messageArea);
    }
}
