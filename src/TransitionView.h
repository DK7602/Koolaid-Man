#pragma once

#include "Skin.h"
#include "PluginProcessor.h"

/** TRANSITIONS tab: the whole song with its section map and every transition on it.

    - Section strip (top): the song's parts. Click a line between two parts to put a
      transition there (the kind the energy change suggests is first), drag a line to move
      it, click a part to rename it or split it.
    - The song (middle): each transition's OUT part (pink), seam (white line) and IN part
      (cyan). Click one to edit it; drag the edges of the one you're editing.
    - Control bar (bottom): add / step through / change / delete transitions.
    - Zoom: ctrl + mouse wheel (around the mouse), the + / - / fit buttons, or double-click a
      transition. Zoomed in: the wheel or dragging the bar numbers scrolls, beats get numbered,
      and the view follows the playhead. The readout (top right) says where you are. */
class TransitionView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TransitionView (KoolaidProcessor&);

    void refresh();                           // the model / result changed
    /** Zoom: < 1 zooms in (around 'anchorBeat', or the middle of the view). */
    void zoomBy (double factor, double anchorBeat = -1.0);
    void zoomFit();                           // the whole song
    void frame (double fromBeat, double toBeat);   // show this stretch (a little around it)
    bool isZoomed() const noexcept { return viewLen > 0.0; }
    void tick();                              // (timer) follow the playhead while zoomed in
    std::function<void()> onEdited;           // the edited transition changed (re-render, mark the preset)
    std::function<void()> onSongChanged;      // transitions added / removed / selected: refresh everything
    std::function<void (bool playbackSwitched)> onPlayFrom;   // a click on the bar numbers put the play line there
    std::function<void (juce::PopupMenu::Options)> onSongSavantMenu;   // SONG SAVANT clicked (the editor shows its menu)
    /** Ask for a line of text (title, message, starting text, what to do with it on OK). */
    std::function<void (const juce::String&, const juce::String&, const juce::String&, std::function<void (const juce::String&)>)> onAskText;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Where the controls are (for tests and the snapshot tool). */
    enum Control { addBtn = 0, prevBtn, infoBox, nextBtn, kindBox, inBox, templatesBtn, copyBtn, variationBtn, sectionsBtn, deleteBtn,
                   songSavantBtn,   // (top left, only when Song Savant is on this computer or drops are here)
                   numControls };
    juce::Rectangle<float> controlBounds (Control c) const { return controls[(size_t) c]; }

private:
    juce::Rectangle<float> displayArea() const;
    juce::Rectangle<float> stripArea() const;
    juce::Rectangle<float> songArea() const;
    float beatToX (double beat) const;
    double xToBeat (float x) const;
    double totalBeats() const;
    double shownStart() const;                // the beats on screen
    double shownLen() const;
    void clampView();
    void ensureVisible (double fromBeat, double toBeat);
    double snap (double beat) const;
    void layoutControls();

    struct Hit
    {
        enum Kind { none, control, sectionLine, section, transition, outStart, seam, inEnd, empty, ruler } kind = none;
        int index = -1;   // control / section line / section / transition id
    };
    Hit hitTest (juce::Point<float>) const;

    void clickControl (Control);
    void showLineMenu (int line);
    void showSectionMenu (int section, double atBeat);
    void showEmptyMenu (double atBeat);
    void showKindMenu();
    void showInMenu();
    void showSectionsMenu();
    void showAddMenu();
    void showTemplatesMenu();
    void showCopyMenu();
    void addSongBMenu (juce::PopupMenu&);
    void handleSongBItem (int);
    std::unique_ptr<juce::FileChooser> chooser;
    void stepTransition (int delta);
    void addAt (double seamBeat, km::TransitionKind);
    void songChanged();
    void paintSongSavant (juce::Graphics&);

    void rebuildPeaks();

    KoolaidProcessor& proc;
    std::vector<km::Section> sections;
    std::vector<km::Transition> transitions;
    std::array<juce::Rectangle<float>, numControls> controls;
    std::vector<float> peakLo, peakHi;
    const void* peaksFor = nullptr;
    int peaksVersion = -1, peaksWidth = 0;
    double peaksStart = -1.0, peaksLen = -1.0;

    // ZOOM: the beats on screen (viewLen 0: the whole song)
    double viewStart = 0.0, viewLen = 0.0;
    double panOrigin = 0.0;                   // viewStart when a ruler drag began
    double hoverBeat = -1.0;                  // where the mouse is over the song (for the readout)
    bool playheadWasShown = false, wasPlaying = false;

    Hit hover, drag;
    double dragOrigin = 0.0;
    bool dragged = false;
    juce::Image topStrip, bottomStrip;
    int stripVersion = -1;
};
