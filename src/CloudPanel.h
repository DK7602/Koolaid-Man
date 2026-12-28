#pragma once

// The CLOUD button (in the header) and its panel: working away from home (the Grabber Audio Cloud).
// Off: turn it on here (this is my home computer) or type the code from it (this is my laptop). One code covers every
// Grabber Audio app on a computer, so a code typed in Song Savant already counts here.
// On: this computer and whether it's home or the laptop, how the syncing is going, the drops in the cloud, your other
// computers, the code, drops saved on both computers (keep one), SYNC NOW, home / laptop, TURN OFF HERE.

#include "Skin.h"
#include "SongSavantLink.h"

/** The header's cloud button: dim when the cloud is off, lit when it's on, a red dot when something needs you. */
class CloudButton : public juce::Button
{
public:
    explicit CloudButton (juce::Rectangle<int> designBounds) : juce::Button ("CLOUD")
    {
        setBounds (designBounds);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void setState (bool isOn, bool needsYouNow)
    {
        if (isOn != on || needsYouNow != needsYou) { on = isOn; needsYou = needsYouNow; repaint(); }
    }
    bool on = false, needsYou = false;
};

class CloudPanel : public juce::Component, private juce::Timer
{
public:
    explicit CloudPanel (km::songsavant::DropsStore&);
    ~CloudPanel() override;

    void show();
    void close();
    std::function<void()> onClose, onChanged;   // onChanged: turned on / off, home / laptop, a drop plan kept

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** How it's going, in a line: "Off", "Up to date (synced 2 minutes ago)", "Couldn't reach the cloud..." */
    juce::String statusLine() const;
    /** A sync problem in plain words (the cloud's error code: "offline", "unknown-code"...). */
    static juce::String problemText (const juce::String& error);
    /** Something the owner should look at: drops saved on both computers, or a problem syncing won't get past by itself. */
    static bool needsYou (km::songsavant::DropsStore&);

    // (the tests and the screenshots)
    juce::String messageText() const              { return message; }
    juce::StringArray infoLines() const;
    void showCodeForTests (bool b)                { codeShown = b; refresh(); }
    void typeCodeForTests()                       { typingCode = true; refresh(); }
    void clickForTests (const juce::String& buttonText);
    void tickForTests()                           { timerCallback(); }
    juce::int64 waitBeforeSayingItFailedMs = 6000;   // after SYNC NOW, an error is told after this long
    juce::int64 waitBeforeGivingUpMs = 90000;

private:
    class Pill;
    km::songsavant::DropsStore& store;
    std::unique_ptr<Pill> homeBtn, laptopBtn, joinBtn, backBtn, codeBtn, syncBtn, roleBtn, offBtn, closeBtn, keepMineBtn, keepTheirsBtn;
    juce::TextEditor codeBox;
    juce::Rectangle<float> card, textArea, codeArea, clashArea, messageArea;
    bool typingCode = false, codeShown = false, busy = false, offArmed = false;
    juce::String message;                  // what just happened ("Synced just now...")
    juce::int64 syncAskedAt = 0;          // SYNC NOW was clicked then (ms): the message says how it went
    std::vector<ga::Sync::Clash> clashList;

    void refresh();
    void startHome();
    void startJoin();
    void changed()                        { if (onChanged) onChanged(); }
    void timerCallback() override;
    juce::String dropsLine() const;
    juce::String offText() const;
    std::vector<Pill*> pills() const;
};
