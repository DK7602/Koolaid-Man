#include "TransitionView.h"

using namespace skin;

namespace
{
    constexpr float stripTop = 24.0f, stripH = 21.0f;
    constexpr float songTop = 49.0f, songBottom = 127.0f;
    constexpr float controlsTop = 132.0f, controlsH = 27.0f;

    juce::Colour sectionColour (km::SectionLabel l)
    {
        switch (l)
        {
            case km::SectionLabel::Intro: return juce::Colour (0xff7a6fd6);
            case km::SectionLabel::Verse: return juce::Colour (0xff2fb8c9);
            case km::SectionLabel::Build: return juce::Colour (0xffe0b628);
            case km::SectionLabel::Drop:  return juce::Colour (0xffff2d9b);
            case km::SectionLabel::Break: return juce::Colour (0xff3d7dff);
            case km::SectionLabel::Outro: return juce::Colour (0xff6d5fa8);
            case km::SectionLabel::Chorus:    return juce::Colour (0xffff6a3d);
            case km::SectionLabel::PreChorus: return juce::Colour (0xffd9a21b);
            case km::SectionLabel::Hook:      return juce::Colour (0xffe0407a);
            case km::SectionLabel::Bridge:    return juce::Colour (0xff3fbf6a);
            case km::SectionLabel::Interlude: return juce::Colour (0xff4f8fd0);
            case km::SectionLabel::Solo:      return juce::Colour (0xffa65be0);
            case km::SectionLabel::Part:  break;
        }
        return juce::Colour (0xff6a6680);
    }

    /** A small up / down / switch arrow for a transition kind. */
    void drawKindIcon (juce::Graphics& g, km::TransitionKind k, juce::Rectangle<float> r, juce::Colour c)
    {
        juce::Path p;
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        if (k == km::TransitionKind::Up)        p.addTriangle (x, y + h, x + w * 0.5f, y, x + w, y + h);
        else if (k == km::TransitionKind::Down) p.addTriangle (x, y, x + w, y, x + w * 0.5f, y + h);
        else
        {
            p.addTriangle (x, y + h * 0.3f, x + w * 0.4f, y, x + w * 0.4f, y + h * 0.6f);
            p.addTriangle (x + w, y + h * 0.7f, x + w * 0.6f, y + h * 0.4f, x + w * 0.6f, y + h);
        }
        g.setColour (c);
        g.fillPath (p);
    }

}

TransitionView::TransitionView (KoolaidProcessor& p) : proc (p)
{
    setBounds (18, 350, 1408, 168);
    layoutControls();
    refresh();
}

void TransitionView::layoutControls()
{
    const float y = controlsTop;
    float x = 28.0f;
    auto take = [&] (float w) { juce::Rectangle<float> r (x, y, w, controlsH); x += w + 8.0f; return r; };
    controls[addBtn] = take (122.0f);
    controls[prevBtn] = take (30.0f);
    controls[infoBox] = take (178.0f);
    controls[nextBtn] = take (30.0f);
    controls[kindBox] = take (114.0f);
    controls[inBox] = take (106.0f);
    controls[templatesBtn] = take (110.0f);
    controls[copyBtn] = take (94.0f);
    controls[variationBtn] = take (92.0f);
    controls[sectionsBtn] = take (112.0f);
    controls[deleteBtn] = take (68.0f);
    controls[songSavantBtn] = take (juce::jmin (170.0f, (float) getWidth() - 26.0f - x));   // (only when it's offered)
}

juce::Rectangle<float> TransitionView::displayArea() const { return { 2.0f, 5.0f, (float) getWidth() - 4.0f, (float) getHeight() - 7.0f }; }
juce::Rectangle<float> TransitionView::stripArea() const   { return { 26.0f, stripTop, (float) getWidth() - 52.0f, stripH }; }
juce::Rectangle<float> TransitionView::songArea() const    { return { 26.0f, songTop, (float) getWidth() - 52.0f, songBottom - songTop }; }

double TransitionView::totalBeats() const
{
    double t = proc.getModel().clipLengthBeats();
    if (auto r = proc.getResult(); r != nullptr && r->source == proc.getModel().music && r->samplesPerBeat > 0)
        t = juce::jmax (t, r->beatOf ((double) r->length));
    return juce::jmax (1.0, t);
}

double TransitionView::shownLen() const
{
    const double total = totalBeats();
    return viewLen > 0.0 ? juce::jmin (viewLen, total) : total;
}

double TransitionView::shownStart() const
{
    return viewLen > 0.0 ? juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - shownLen()), viewStart) : 0.0;
}

void TransitionView::clampView()
{
    const double total = totalBeats();
    if (viewLen <= 0.0) return;
    const double minLen = juce::jmin (total, proc.getModel().beatsPerBar());   // at most: one bar across
    viewLen = juce::jlimit (minLen, total, viewLen);
    if (viewLen >= total - 1.0e-6) { viewLen = 0.0; viewStart = 0.0; return; }   // (all of it: fitted)
    viewStart = juce::jlimit (0.0, total - viewLen, viewStart);
}

void TransitionView::zoomBy (double factor, double anchorBeat)
{
    const double len = shownLen(), start = shownStart();
    if (anchorBeat < 0.0) anchorBeat = start + 0.5 * len;
    const double rel = (anchorBeat - start) / juce::jmax (1.0e-9, len);   // the anchor stays where it is on screen
    viewLen = len * factor;
    viewStart = anchorBeat - rel * viewLen;
    clampView();
    repaint();
}

void TransitionView::zoomFit()
{
    viewLen = 0.0;
    viewStart = 0.0;
    repaint();
}

void TransitionView::frame (double fromBeat, double toBeat)
{
    const double bpb = proc.getModel().beatsPerBar();
    const double a = juce::jmax (0.0, fromBeat - bpb), b = toBeat + bpb;
    viewStart = a;
    viewLen = juce::jmax (bpb, b - a);
    clampView();
    repaint();
}

void TransitionView::ensureVisible (double fromBeat, double toBeat)
{
    if (! isZoomed()) return;
    const double start = shownStart(), len = shownLen();
    if (fromBeat >= start && toBeat <= start + len) return;
    if (toBeat - fromBeat > len) { frame (fromBeat, toBeat); return; }
    viewStart = 0.5 * (fromBeat + toBeat) - 0.5 * len;   // centre it, same zoom
    clampView();
    repaint();
}

void TransitionView::tick()
{
    // while zoomed in, the view follows the playhead: a page on when it runs off the right
    // (unless you've scrolled away from it), and to it when playing starts somewhere unseen
    const auto r = proc.getResult();
    const bool playing = r != nullptr && r->samplesPerBeat > 0 && (proc.isPlaying() || proc.isSyncPlayheadActive());
    if (playing)
    {
        const double beat = r->beatOf ((double) proc.getPlayheadSample());
        const double start = shownStart(), len = shownLen();
        const bool shown = beat >= start && beat < start + len;
        if (isZoomed() && ! shown && (! wasPlaying || (playheadWasShown && beat >= start + len)))
        {
            viewStart = ! wasPlaying ? beat - 0.25 * len : beat - 0.02 * len;
            clampView();
        }
        playheadWasShown = beat >= shownStart() && beat < shownStart() + shownLen();
        repaint();
    }
    else if (wasPlaying)
        repaint();   // (take the playhead away)
    wasPlaying = playing;
}

float TransitionView::beatToX (double beat) const
{
    const auto a = songArea();
    return a.getX() + (float) ((beat - shownStart()) / shownLen()) * a.getWidth();
}

double TransitionView::xToBeat (float x) const
{
    const auto a = songArea();
    return shownStart() + (double) (x - a.getX()) / juce::jmax (1.0f, a.getWidth()) * shownLen();
}

double TransitionView::snap (double beat) const
{
    const auto& m = proc.getModel();
    const double grid = proc.getSettings().snap == 0 ? m.beatsPerBar() : (proc.getSettings().snap == 1 ? 1.0 : 0.25);
    return std::round (beat / grid) * grid;
}

void TransitionView::refresh()
{
    sections = proc.getSections();
    transitions = proc.getTransitions();
    repaint();
}

void TransitionView::rebuildPeaks()
{
    const auto r = proc.getResult();
    const int w = (int) songArea().getWidth();
    if (r == nullptr || r->source == nullptr || r->length <= 0)
    {
        peakLo.clear();
        peakHi.clear();
        peaksFor = nullptr;
        return;
    }
    const double start = shownStart(), len = shownLen();
    if (peaksFor == r.get() && peaksVersion == r->version && peaksWidth == w && peaksStart == start && peaksLen == len)
        return;
    peaksFor = r.get();
    peaksVersion = r->version;
    peaksWidth = w;
    peaksStart = start;
    peaksLen = len;
    peakLo.assign ((size_t) w, 0.0f);
    peakHi.assign ((size_t) w, 0.0f);
    const double beatsPerCol = len / juce::jmax (1, w);
    const int stride = juce::jmax (1, (int) (beatsPerCol * r->samplesPerBeat / 256.0));   // enough points per column for the shape
    for (int col = 0; col < w; ++col)
    {
        // (columns are beats: they follow the song's tempo changes)
        const auto a = (juce::int64) r->sampleOf (start + col * beatsPerCol), b = juce::jmin (r->length, (juce::int64) r->sampleOf (start + (col + 1) * beatsPerCol));
        float lo = 0.0f, hi = 0.0f;
        for (auto i = a; i < b; i += stride)
        {
            const float v = 0.5f * (r->mixAt (0, i) + r->mixAt (1, i));
            lo = juce::jmin (lo, v);
            hi = juce::jmax (hi, v);
        }
        peakLo[(size_t) col] = lo;
        peakHi[(size_t) col] = hi;
    }
}

//==============================================================================
void TransitionView::paint (juce::Graphics& g)
{
    const auto& sk = Skin::get();
    const auto& m = proc.getModel();
    if (stripVersion != sk.version())
    {
        topStrip = sk.makePatch ({ 680, 350, 526, 7 });
        bottomStrip = sk.makePatch ({ 680, 513, 526, 6 });
        stripVersion = sk.version();
    }
    g.drawImageAt (topStrip, 680 - getX(), 0);
    g.drawImageAt (bottomStrip, 680 - getX(), 513 - getY());
    const auto bg = displayArea();
    g.setColour (col::display);
    g.fillRoundedRectangle (bg, 7.0f);

    if (! proc.hasMusic())
    {
        drawShadowText (g, "TRANSITIONS", bg.withTrimmedBottom (70.0f).withTrimmedTop (16.0f), sk.heavyItalic (32.0f),
                        juce::Justification::centred, col::lavender);
        drawShadowText (g, proc.songSavantOffered()
                               ? "Capture or drag in your song first, or pick SONG SAVANT (bottom right) to bring in a song you made there."
                               : "Capture or drag in your song first: Koolaid Man finds its parts, then you put a transition on any line between them.",
                        bg.withTrimmedTop (86.0f), sk.semibold (18.0f), juce::Justification::centredTop, col::textDim);
        paintSongSavant (g);
        return;
    }

    g.saveState();
    g.reduceClipRegion (bg.toNearestInt());
    const double bpb = m.beatsPerBar();
    const double total = totalBeats();
    const auto song = songArea();
    const auto strip = stripArea();
    const double vStart = shownStart(), vLen = shownLen(), vEnd = vStart + vLen;
    // (zoomed in, nothing spills past the song's edges)
    g.reduceClipRegion (juce::Rectangle<float> (song.getX() - 1.0f, bg.getY(), song.getWidth() + 2.0f, bg.getHeight()).toNearestInt());

    // bar grid and numbers; zoomed in, the beats (and 16ths) too
    {
        const double pxPerBeat = song.getWidth() / vLen, pxPerBar = pxPerBeat * bpb;
        const double unit = 4.0 / juce::jmax (1, m.tsDen);   // one beat of the time signature
        const double pxPerUnit = pxPerBeat * unit;
        if (pxPerUnit > 12.0)
        {
            const double step = pxPerUnit > 110.0 ? 0.25 : unit;
            for (auto k = (juce::int64) std::floor (vStart / step); k * step <= vEnd + 1.0e-6; ++k)
            {
                const double beat = (double) k * step;
                const double inBar = std::fmod (beat, bpb);
                if (inBar < 1.0e-6 || bpb - inBar < 1.0e-6) continue;   // (a bar line)
                const bool onBeat = std::abs (std::fmod (beat, unit)) < 1.0e-6;
                const float x = beatToX (beat);
                g.setColour (col::gridLine.withAlpha (onBeat ? 0.55f : 0.25f));
                g.fillRect (x, songTop, 1.0f, songBottom - songTop);
                if (onBeat && pxPerUnit > 44.0)
                    drawShadowText (g, km::formatBarPosition (beat, m, false), { x + 2.0f, 7.0f, 52.0f, 14.0f }, sk.semibold (12.0f),
                                    juce::Justification::centredLeft, col::textDim.withAlpha (0.8f));
            }
        }
        const int every = pxPerBar > 46 ? 1 : (pxPerBar > 22 ? 2 : (pxPerBar > 11 ? 4 : (pxPerBar > 5 ? 8 : 16)));
        for (int bar = juce::jmax (0, (int) std::floor (vStart / bpb)); bar * bpb <= juce::jmin (total, vEnd) + 1.0e-6; ++bar)
        {
            const float x = beatToX (bar * bpb);
            g.setColour (col::gridLine);
            g.fillRect (x, songTop, 1.0f, songBottom - songTop);
            if (bar % every == 0)
                drawShadowText (g, juce::String (m.clipStartBar + bar), { x + 2.0f, 6.0f, 40.0f, 16.0f }, sk.bold (14.0f),
                                juce::Justification::centredLeft, col::text);
        }
    }

    // section strip
    for (int i = 0; i < (int) sections.size(); ++i)
    {
        const auto& s = sections[(size_t) i];
        if (s.end < vStart || s.start > vEnd) continue;   // (off screen)
        const float x0 = beatToX (s.start), x1 = beatToX (s.end);
        juce::Rectangle<float> r (x0 + 1.0f, strip.getY(), juce::jmax (2.0f, x1 - x0 - 2.0f), strip.getHeight());
        const bool hot = (hover.kind == Hit::section && hover.index == i);
        const auto c = sectionColour (s.label);
        g.setColour (c.withAlpha (hot ? 0.85f : 0.6f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (c.brighter (0.4f).withAlpha (0.9f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        const juce::String name = (proc.areSectionsManual() && sections.size() == 1 && s.name.isEmpty()) ? juce::String() : km::sectionDisplayName (s);
        const auto f = sk.bold (14.5f);
        const auto vis = r.getIntersection (strip);   // (zoomed in: the name sits in the part you can see)
        if (vis.getWidth() > juce::GlyphArrangement::getStringWidth (f, name) + 8.0f)
            drawShadowText (g, name, vis, f, juce::Justification::centred, juce::Colours::white, juce::Colour (0x8c000000));
        else if (vis.getWidth() > 14.0f)
            drawShadowText (g, name.substring (0, 1), vis, f, juce::Justification::centred, juce::Colours::white, juce::Colour (0x8c000000));
    }
    if (proc.areSectionsManual() && sections.size() == 1)
        drawShadowText (g, "MANUAL MAP: CLICK THE STRIP TO SPLIT IT INTO PARTS, THEN NAME THEM", strip, sk.bold (14.0f),
                        juce::Justification::centred, juce::Colours::white, juce::Colour (0x8c000000));
    // the lines between parts: a "+" to put a transition there
    for (int i = 1; i < (int) sections.size(); ++i)
    {
        const float x = beatToX (sections[(size_t) i].start);
        const bool hot = (hover.kind == Hit::sectionLine && hover.index == i) || (drag.kind == Hit::sectionLine && drag.index == i);
        g.setColour (juce::Colours::white.withAlpha (hot ? 0.95f : 0.55f));
        g.fillRect (x - (hot ? 1.5f : 0.75f), strip.getY() - 2.0f, hot ? 3.0f : 1.5f, strip.getHeight() + 4.0f);
        if (hot)
        {
            const juce::Rectangle<float> plus (x - 9.0f, strip.getCentreY() - 9.0f, 18.0f, 18.0f);
            g.setColour (col::hotPink);
            g.fillEllipse (plus);
            g.setColour (juce::Colours::white);
            g.fillRect (plus.getCentreX() - 5.0f, plus.getCentreY() - 1.25f, 10.0f, 2.5f);
            g.fillRect (plus.getCentreX() - 1.25f, plus.getCentreY() - 5.0f, 2.5f, 10.0f);
        }
    }

    // the song
    rebuildPeaks();
    if (! peakHi.empty())
    {
        const float mid = (songTop + songBottom) * 0.5f, half = (songBottom - songTop) * 0.46f;
        float peak = 0.05f;
        for (size_t i = 0; i < peakHi.size(); ++i) peak = juce::jmax (peak, peakHi[i], -peakLo[i]);
        juce::Path wave;
        const int w = (int) peakHi.size();
        wave.startNewSubPath (song.getX(), mid);
        for (int i = 0; i < w; ++i) wave.lineTo (song.getX() + (float) i, mid - peakHi[(size_t) i] / peak * half);
        for (int i = w - 1; i >= 0; --i) wave.lineTo (song.getX() + (float) i, mid - peakLo[(size_t) i] / peak * half);
        wave.closeSubPath();
        g.setColour (col::waveOut.withAlpha (0.75f));
        g.fillPath (wave);
    }

    // transitions
    for (auto& t : transitions)
    {
        if (t.endBeats() < vStart || t.zoneStart > vEnd) continue;   // (off screen)
        const bool active = t.id == m.transitionId;
        const bool hot = hover.kind == Hit::transition && hover.index == t.id;
        const float x0 = beatToX (t.zoneStart), x1 = beatToX (t.zoneEnd), x2 = beatToX (t.endBeats());
        const juce::Rectangle<float> out (x0, songTop, x1 - x0, songBottom - songTop), in (x1, songTop, x2 - x1, songBottom - songTop);
        const float a = active ? 0.42f : (hot ? 0.3f : 0.18f);
        juce::ColourGradient og (col::hotPink.withAlpha (a * 0.4f), out.getX(), 0, col::hotPink.withAlpha (a), out.getRight(), 0, false);
        g.setGradientFill (og);
        g.fillRect (out);
        if (in.getWidth() > 0.5f)
        {
            juce::ColourGradient ig (col::cyan.withAlpha (a), in.getX(), 0, col::cyan.withAlpha (a * 0.25f), in.getRight(), 0, false);
            g.setGradientFill (ig);
            g.fillRect (in);
        }
        g.setColour ((active ? juce::Colour (0xffff5cc3) : col::hotPink.withAlpha (0.5f)));
        g.drawRect (out.withRight (in.getWidth() > 0.5f ? in.getRight() : out.getRight()), active ? 2.0f : 1.0f);
        g.setColour (juce::Colours::white.withAlpha (active ? 1.0f : 0.6f));
        g.fillRect (x1 - (active ? 1.0f : 0.5f), songTop, active ? 2.0f : 1.0f, songBottom - songTop);

        // a chip with the kind and where it lands
        // FOLLOW MIX: its bars changed while it played - play it once more to hear the new mix
        const auto& replay = proc.getFollowStatus().replay;
        const bool stale = proc.isFollowingMix() && std::find (replay.begin(), replay.end(), t.id) != replay.end();
        // where it starts > where it lands (the drop)
        const juce::String label = transitionKindShort (t.kind) + " " + km::formatBarPosition (t.zoneStart, m, false)
                                 + " > " + km::formatBarPosition (t.zoneEnd, m, false) + (stale ? "  PLAY AGAIN" : "");
        const auto f = sk.bold (14.0f);
        const float cw = juce::GlyphArrangement::getStringWidth (f, label) + 30.0f;
        juce::Rectangle<float> chip (juce::jmax (song.getX(), x1 - cw * 0.5f), songTop + 3.0f, cw, 18.0f);
        chip = chip.withX (juce::jmin (chip.getX(), song.getRight() - cw));
        g.setColour (stale ? juce::Colour (0xffe08a00) : (active ? col::hotPink : juce::Colour (0xff3a2550).withAlpha (0.9f)));
        g.fillRoundedRectangle (chip, 9.0f);
        g.setColour (juce::Colours::white.withAlpha (active ? 0.9f : 0.5f));
        g.drawRoundedRectangle (chip, 9.0f, 1.0f);
        drawKindIcon (g, t.kind, { chip.getX() + 8.0f, chip.getY() + 4.5f, 11.0f, 9.0f }, juce::Colours::white);
        g.setFont (f);
        g.setColour (juce::Colours::white);
        g.drawText (label, chip.withTrimmedLeft (22.0f).withTrimmedRight (6.0f), juce::Justification::centredLeft);

        if (active)
        {
            // handles: OUT start, seam, IN end
            auto handle = [&] (float x, Hit::Kind k, juce::Colour c)
            {
                const bool h = hover.kind == k || drag.kind == k;
                juce::Path tri;
                const float sz = h ? 13.0f : 10.0f;
                tri.addTriangle (x - sz * 0.6f, songBottom + 1.0f, x + sz * 0.6f, songBottom + 1.0f, x, songBottom + 1.0f - sz);
                g.setColour (juce::Colours::white);
                g.fillPath (tri);
                g.setColour (c);
                g.strokePath (tri, juce::PathStrokeType (1.5f));
            };
            handle (x0, Hit::outStart, col::hotPink);
            handle (x1, Hit::seam, juce::Colours::white);
            handle (x2, Hit::inEnd, col::cyan);
        }
    }

    // SONG B: from its seam on, the song is song B
    if (m.songB.active())
        for (auto& t : transitions)
            if (t.id == m.songB.atTransition)
            {
                if (t.zoneEnd > vEnd) break;
                const float x = juce::jmax (song.getX(), beatToX (t.zoneEnd));
                const juce::Rectangle<float> rb (x, songTop, song.getRight() - x, songBottom - songTop);
                g.setColour (col::lime.withAlpha (0.10f));
                g.fillRect (rb);
                g.setColour (col::lime.withAlpha (0.7f));
                g.fillRect (rb.withHeight (3.0f).withY (songBottom - 3.0f));
                const juce::String label = "SONG B: " + proc.songBName();
                const auto f = sk.bold (14.0f);
                const float w = juce::jmin (rb.getWidth() - 8.0f, juce::GlyphArrangement::getStringWidth (f, label) + 20.0f);
                if (w > 60.0f)
                {
                    const juce::Rectangle<float> chip (rb.getRight() - w - 4.0f, songBottom - 24.0f, w, 18.0f);
                    g.setColour (col::lime.darker (0.5f).withAlpha (0.9f));
                    g.fillRoundedRectangle (chip, 9.0f);
                    g.setFont (f);
                    g.setColour (juce::Colours::white);
                    g.drawFittedText (label, chip.reduced (8.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
                }
            }

    // playhead (in sync, or the local preview)
    double playBeat = -1.0;
    {
        const auto r = proc.getResult();
        if (r != nullptr && r->samplesPerBeat > 0 && (proc.isPlaying() || proc.isSyncPlayheadActive() || proc.hasMusic()))
        {
            playBeat = r->beatOf ((double) proc.getPlayheadSample());
            const float x = beatToX (playBeat);
            const bool moving = proc.isPlaying() || proc.isSyncPlayheadActive();
            g.setColour (proc.isSyncPlayheadActive() ? col::yellow : juce::Colours::white.withAlpha (moving ? 1.0f : 0.55f));
            g.fillRect (x - 0.75f, stripTop, 1.5f, songBottom - stripTop);
        }
    }
    // where the mouse is
    if (hoverBeat >= 0.0 && drag.kind != Hit::ruler)
    {
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (beatToX (hoverBeat) - 0.5f, songTop, 1.0f, songBottom - songTop);
    }
    g.restoreState();

    // zoomed in: where the view sits in the song
    if (isZoomed())
    {
        const juce::Rectangle<float> track (song.getX(), songBottom + 1.5f, song.getWidth(), 3.0f);
        g.setColour (col::lavender.withAlpha (0.18f));
        g.fillRoundedRectangle (track, 1.5f);
        const float tx = track.getX() + (float) (vStart / total) * track.getWidth();
        const float tw = juce::jmax (12.0f, (float) (vLen / total) * track.getWidth());
        g.setColour (col::lavender.withAlpha (0.8f));
        g.fillRoundedRectangle ({ juce::jmin (tx, track.getRight() - tw), track.getY(), tw, track.getHeight() }, 1.5f);
    }

    // readout (top right): where the playhead is, and where the mouse is
    {
        float right = song.getRight();
        auto chip = [&] (const juce::String& text, juce::Colour c)
        {
            const auto f = sk.bold (14.0f);
            const float w = juce::GlyphArrangement::getStringWidth (f, text) + 18.0f;
            const juce::Rectangle<float> r (right - w, 5.0f, w, 18.0f);
            g.setColour (juce::Colour (0xff0b0a10).withAlpha (0.88f));
            g.fillRoundedRectangle (r, 9.0f);
            g.setColour (c.withAlpha (0.8f));
            g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f);
            g.setFont (f);
            g.setColour (c);
            g.drawText (text, r, juce::Justification::centred);
            right = r.getX() - 6.0f;
        };
        if (playBeat >= 0.0)
            chip ((proc.isPlaying() || proc.isSyncPlayheadActive() ? "PLAYING " : "PLAY FROM ") + km::formatBarPosition (playBeat, m, true), proc.isSyncPlayheadActive() ? col::yellow : juce::Colours::white);
        if (hoverBeat >= 0.0)
            chip ("MOUSE " + km::formatBarPosition (hoverBeat, m, true), juce::Colour (0xfff7f3ff));
        if (isZoomed())
            chip (juce::String (vLen / bpb, vLen / bpb < 10.0 ? 1 : 0) + " BARS SHOWN", col::lavender);
    }

    paintSongSavant (g);

    // control bar
    auto pill = [&] (Control c, const juce::String& text, bool enabled, bool accent)
    {
        const auto r = controls[(size_t) c];
        const bool h = hover.kind == Hit::control && hover.index == (int) c && enabled;
        if (accent)
        {
            juce::ColourGradient grad (col::hotPink, r.getX(), 0, juce::Colour (0xffb13cff), r.getRight(), 0, false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, 7.0f);
            if (h) { g.setColour (juce::Colours::white.withAlpha (0.15f)); g.fillRoundedRectangle (r, 7.0f); }
        }
        else
        {
            g.setColour (h ? col::lavender.withAlpha (0.35f) : col::lavender.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 7.0f);
            g.setColour (col::lavender.withAlpha (enabled ? 0.7f : 0.3f));
            g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
        }
        drawShadowText (g, text, r.reduced (6.0f, 0.0f), sk.bold (15.5f), juce::Justification::centred,
                        accent ? juce::Colours::white : (enabled ? col::text : col::textDim),
                        accent ? juce::Colour (0x8c000000) : col::shadow);
    };
    const int n = (int) transitions.size();
    int idx = 0;
    for (int i = 0; i < n; ++i) if (transitions[(size_t) i].id == m.transitionId) idx = i;
    pill (addBtn, "+ ADD TRANSITION", true, true);
    pill (prevBtn, "<", n > 1, false);
    {
        const auto r = controls[infoBox];
        g.setColour (juce::Colour (0xff0b0a10).withAlpha (0.8f));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (col::hotPink.withAlpha (0.8f));
        g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.2f);
        drawKindIcon (g, m.kind, { r.getX() + 10.0f, r.getCentreY() - 5.0f, 13.0f, 10.0f }, col::hotPink);
        // starts > lands (the kind is the icon, and in the KIND box)
        const juce::String txt = juce::String (idx + 1) + " / " + juce::String (n) + "   " + km::formatBarPosition (m.zoneStart, m, false)
                               + "  >  " + km::formatBarPosition (m.zoneEnd, m, false);
        // (always light-on-dark, whatever the theme)
        drawShadowText (g, txt, r.withTrimmedLeft (30.0f).withTrimmedRight (6.0f), sk.bold (15.5f), juce::Justification::centredLeft,
                        juce::Colour (0xfff7f3ff), juce::Colour (0x8c000000));
    }
    pill (nextBtn, ">", n > 1, false);
    pill (kindBox, "KIND: " + km::transitionKindShort (m.kind) + "  v", true, false);
    pill (inBox, "IN: " + (m.inBeats < 0.01 ? juce::String ("NONE") : km::formatLength (m.inBeats, bpb)) + "  v", true, false);
    pill (templatesBtn, "TEMPLATES  v", true, false);
    pill (copyBtn, "COPY TO  v", n > 1 || ! proc.getSections().empty(), false);
    pill (variationBtn, "VARIATION", ! m.moves.empty(), false);
    pill (sectionsBtn, juce::String (proc.areSectionsManual() ? "MANUAL MAP" : (proc.areSectionsEdited() ? "AUTO MAP*" : "AUTO MAP")) + "  v", true, false);
    pill (deleteBtn, "DELETE", n > 1, false);
}

//==============================================================================
TransitionView::Hit TransitionView::hitTest (juce::Point<float> p) const
{
    Hit h;
    if (controls[songSavantBtn].contains (p) && proc.songSavantOffered()) { h.kind = Hit::control; h.index = songSavantBtn; return h; }
    if (! proc.hasMusic()) return h;
    for (int c = 0; c < numControls; ++c)
        if (c != songSavantBtn && controls[(size_t) c].contains (p)) { h.kind = Hit::control; h.index = c; return h; }

    const auto& m = proc.getModel();
    if (p.y >= songTop - 2.0f && p.y <= songBottom + 4.0f)
    {
        const float x0 = beatToX (m.zoneStart), x1 = beatToX (m.zoneEnd), x2 = beatToX (m.zoneEnd + m.inBeats);
        if (std::abs (p.x - x1) < 6.0f) { h.kind = Hit::seam; return h; }
        if (std::abs (p.x - x0) < 6.0f) { h.kind = Hit::outStart; return h; }
        if (std::abs (p.x - x2) < 6.0f && m.inBeats > 0.0) { h.kind = Hit::inEnd; return h; }
        if (std::abs (p.x - x2) < 6.0f && p.y > songBottom - 14.0f) { h.kind = Hit::inEnd; return h; }
    }
    if (p.y >= stripTop - 3.0f && p.y <= stripTop + stripH + 3.0f)
    {
        for (int i = 1; i < (int) sections.size(); ++i)
            if (std::abs (p.x - beatToX (sections[(size_t) i].start)) < 6.0f) { h.kind = Hit::sectionLine; h.index = i; return h; }
        for (int i = 0; i < (int) sections.size(); ++i)
            if (p.x >= beatToX (sections[(size_t) i].start) && p.x < beatToX (sections[(size_t) i].end)) { h.kind = Hit::section; h.index = i; return h; }
    }
    if (p.y >= 4.0f && p.y < stripTop - 1.0f && p.x >= songArea().getX() && p.x <= songArea().getRight())
    {
        h.kind = Hit::ruler;
        return h;
    }
    if (songArea().contains (p))
    {
        for (auto& t : transitions)
            if (p.x >= beatToX (t.zoneStart) && p.x <= beatToX (t.endBeats())) { h.kind = Hit::transition; h.index = t.id; return h; }
        h.kind = Hit::empty;
    }
    return h;
}

void TransitionView::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.position);
    if (h.kind != hover.kind || h.index != hover.index) { hover = h; repaint(); }
    {
        const auto song = songArea();
        const bool over = proc.hasMusic() && e.position.x >= song.getX() && e.position.x <= song.getRight()
                          && e.position.y >= stripTop - 2.0f && e.position.y <= songBottom + 4.0f;
        const double b = over ? juce::jmax (0.0, xToBeat (e.position.x)) : -1.0;
        if (b != hoverBeat) { hoverBeat = b; repaint(); }
    }
    switch (h.kind)
    {
        case Hit::outStart: case Hit::seam: case Hit::inEnd: case Hit::sectionLine:
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            break;
        case Hit::control: case Hit::section: case Hit::transition: case Hit::empty:
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            break;
        case Hit::ruler: setMouseCursor (isZoomed() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor); break;
        case Hit::none: setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }
    juce::String tip;
    switch (h.kind)
    {
        case Hit::sectionLine: tip = "Click: put a transition on this line. Drag: move the line."; break;
        case Hit::section:     tip = "Click: say what this part is (CHORUS, BRIDGE, HOOK...), give it your own name, or split it"; break;
        case Hit::transition:  tip = h.index == proc.getModel().transitionId ? "The transition you're editing (its moves are in the stack below). Double-click: zoom to it"
                                                                            : "Click to edit this transition. Double-click: zoom to it"; break;
        case Hit::outStart:    tip = "Drag: where the OUT part starts (the end of the old section)"; break;
        case Hit::seam:        tip = "Drag: move the whole transition (the seam is where the new section starts)"; break;
        case Hit::inEnd:       tip = "Drag: how far the IN part reaches into the new section"; break;
        case Hit::empty:       tip = "Click to put a transition here. Ctrl + mouse wheel: zoom in / out"; break;
        case Hit::ruler:       tip = isZoomed() ? "Click: play from here. Drag: scroll. Double-click: show the whole song" : "Click: play from here. Ctrl + mouse wheel (or + at the top): zoom in. Double-click: zoom to the transition you're editing"; break;
        case Hit::control:
        {
            static const char* tips[numControls] = { "Add a transition: on the section lines, or wherever you click on the song",
                                                     "Edit the previous transition", "The transition you're editing: where it starts > where it lands (the drop)", "Edit the next transition",
                                                     "Up (build into), Down (break out) or Switch (same energy)",
                                                     "How far into the new section the IN moves reach",
                                                     "51 ready-made transitions in 14 genres, an Up, a Down and a Switch for each",
                                                     "Copy this transition (its kind, moves and lengths) to others: every VERSE > DROP line, every transition, or one you pick",
                                                     "The same moves with fresh settings - keep pressing until it's right (locked moves stay)",
                                                     "The song's parts: find them again, or put a transition on every line",
                                                     "Delete this transition" };
            tip = tips[h.index];
            break;
        }
        case Hit::none: break;
    }
    setTooltip (tip);
}

void TransitionView::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    hoverBeat = -1.0;
    repaint();
}

void TransitionView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! proc.hasMusic()) return;
    const auto song = songArea();
    const double anchor = e.position.x >= song.getX() && e.position.x <= song.getRight() ? xToBeat (e.position.x) : -1.0;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        if (std::abs (w.deltaY) > 0.0f) zoomBy (w.deltaY > 0 ? 0.8 : 1.25, anchor);
        return;
    }
    if (! isZoomed()) return;
    const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    viewStart = shownStart() - d * shownLen() * 0.5;
    clampView();
    repaint();
}

void TransitionView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    if (! proc.hasMusic() || scaleFactor <= 0.0f) return;
    zoomBy (1.0 / scaleFactor, xToBeat (e.position.x));
}

void TransitionView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.position);
    const auto& m = proc.getModel();
    if (h.kind == Hit::ruler)
    {
        if (isZoomed()) zoomFit();
        else frame (m.zoneStart, m.zoneEnd + m.inBeats);
        return;
    }
    if (h.kind == Hit::transition || h.kind == Hit::outStart || h.kind == Hit::seam || h.kind == Hit::inEnd)
    {
        const int id = h.kind == Hit::transition ? h.index : m.transitionId;
        for (auto& t : transitions)
            if (t.id == id) frame (t.zoneStart, t.endBeats());
    }
}

void TransitionView::mouseDown (const juce::MouseEvent& e)
{
    drag = hitTest (e.position);
    dragged = false;
    dragOrigin = xToBeat (e.position.x);
    panOrigin = shownStart();
    if (drag.kind == Hit::control) { clickControl ((Control) drag.index); drag = {}; }
}

void TransitionView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag.kind == Hit::none || e.getDistanceFromDragStart() < 3) return;
    dragged = true;
    if (drag.kind == Hit::ruler)
    {
        if (! isZoomed()) return;
        viewStart = panOrigin - (double) (e.position.x - e.mouseDownPosition.x) / juce::jmax (1.0f, songArea().getWidth()) * shownLen();
        clampView();
        repaint();
        return;
    }
    auto& m = proc.getModel();
    const double beat = snap (xToBeat (e.position.x));
    switch (drag.kind)
    {
        case Hit::outStart: m.zoneStart = juce::jmin (beat, m.zoneEnd - 0.25); break;
        case Hit::seam:
        {
            const double d = beat - m.zoneEnd;
            m.zoneStart += d;
            m.zoneEnd += d;
            if (m.zoneStart < 0.0) { m.zoneEnd -= m.zoneStart; m.zoneStart = 0.0; }
            break;
        }
        case Hit::inEnd: m.inBeats = juce::jmax (0.0, beat - m.zoneEnd); break;
        case Hit::sectionLine:
        {
            auto s = sections;
            const int i = drag.index;
            if (i <= 0 || i >= (int) s.size()) return;
            const double bar = m.beatsPerBar();
            const double lo = s[(size_t) i - 1].start + bar, hi = (i + 1 < (int) s.size() ? s[(size_t) i + 1].start : m.clipLengthBeats()) - bar;
            if (hi < lo) return;
            const double b = juce::jlimit (lo, hi, std::round (xToBeat (e.position.x) / bar) * bar);
            s[(size_t) i].start = b;
            s[(size_t) i - 1].end = b;
            sections = s;
            repaint();
            return;
        }
        default: return;
    }
    if (onEdited) onEdited();
    refresh();
}

void TransitionView::mouseUp (const juce::MouseEvent& e)
{
    const auto d = drag;
    drag = {};
    if (dragged)
    {
        if (d.kind == Hit::sectionLine)
        {
            proc.setSections (sections);
            songChanged();
        }
        return;
    }
    if (! e.mouseWasClicked()) return;
    // a click on the bar numbers (or on the transition you're editing): the play line goes there
    if (d.kind == Hit::ruler || (d.kind == Hit::transition && d.index == proc.getModel().transitionId))
    {
        auto& m = proc.getModel();
        if (m.music != nullptr)
        {
            const double beat = juce::jlimit (0.0, m.clipLengthBeats(), dragOrigin);
            const bool switched = proc.playFrom ((juce::int64) m.beatToSample (beat, m.music->sampleRate));
            if (onPlayFrom) onPlayFrom (switched);
            repaint();
        }
        return;
    }
    switch (d.kind)
    {
        case Hit::sectionLine: showLineMenu (d.index); break;
        case Hit::section:     showSectionMenu (d.index, dragOrigin); break;
        case Hit::transition:
            if (d.index != proc.getModel().transitionId)
            {
                proc.selectTransition (d.index);
                songChanged();
            }
            break;
        case Hit::empty: showEmptyMenu (dragOrigin); break;
        default: break;
    }
}

//==============================================================================
void TransitionView::songChanged()
{
    refresh();
    {
        const auto& m = proc.getModel();   // zoomed in: keep the transition you're editing in view
        ensureVisible (m.zoneStart, m.zoneEnd + m.inBeats);
    }
    if (onSongChanged) onSongChanged();
}

void TransitionView::addAt (double seamBeat, km::TransitionKind kind)
{
    const int id = proc.addTransition (seamBeat, kind);
    if (id == 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No room here",
                                                "There's already a transition there, or no room before it. Drag the other "
                                                "transition's edges to make space, or pick another line.");
        return;
    }
    songChanged();
}

void TransitionView::clickControl (Control c)
{
    switch (c)
    {
        case addBtn:      showAddMenu(); break;
        case prevBtn:     stepTransition (-1); break;
        case nextBtn:     stepTransition (1); break;
        case kindBox:     showKindMenu(); break;
        case inBox:       showInMenu(); break;
        case sectionsBtn: showSectionsMenu(); break;
        case templatesBtn: showTemplatesMenu(); break;
        case copyBtn:     showCopyMenu(); break;
        case songSavantBtn:
            if (onSongSavantMenu)
                onSongSavantMenu (menuOptionsFor (this).withTargetScreenArea (localAreaToGlobal (controls[songSavantBtn].toNearestInt())));
            break;
        case variationBtn:
            if (! proc.getModel().moves.empty())
            {
                proc.varyTransition();
                songChanged();
            }
            break;
        case deleteBtn:
            if (transitions.size() > 1)
            {
                proc.removeTransition (proc.getModel().transitionId);
                songChanged();
            }
            break;
        case infoBox: case numControls: break;
    }
}

void TransitionView::stepTransition (int delta)
{
    const int n = (int) transitions.size();
    if (n < 2) return;
    int idx = 0;
    for (int i = 0; i < n; ++i) if (transitions[(size_t) i].id == proc.getModel().transitionId) idx = i;
    proc.selectTransition (transitions[(size_t) ((idx + delta + n) % n)].id);
    songChanged();
}

void TransitionView::showLineMenu (int line)
{
    if (line <= 0 || line >= (int) sections.size()) return;
    const auto& a = sections[(size_t) line - 1];
    const auto& b = sections[(size_t) line];
    const double at = b.start;
    const auto& m = proc.getModel();
    const auto names = km::sectionLabelNames();
    juce::PopupMenu menu;
    menu.addSectionHeader ("BAR " + km::formatBarPosition (at, m, false) + ":  " + km::sectionDisplayName (a) + "  >  " + km::sectionDisplayName (b));
    int existing = 0;
    for (auto& t : transitions) if (std::abs (t.zoneEnd - at) < 0.5) existing = t.id;
    if (existing != 0)
        menu.addItem (20, "Edit the transition on this line", existing != m.transitionId);
    else
    {
        const auto suggested = km::suggestTransitionKind (a, b);
        menu.addItem (1 + (int) suggested, "Add " + km::transitionKindNames()[(int) suggested] + " here (suggested)");
        for (int k = 0; k < km::numTransitionKinds; ++k)
            if (k != (int) suggested) menu.addItem (1 + k, "Add " + km::transitionKindNames()[k] + " here");
    }
    menu.addSeparator();
    menu.addItem (10, "Remove this line (join the two parts)");
    menu.showMenuAsync (menuOptionsFor (this), [this, line, at, existing] (int r)
    {
        if (r >= 1 && r <= km::numTransitionKinds) addAt (at, (km::TransitionKind) (r - 1));
        else if (r == 20) { proc.selectTransition (existing); songChanged(); }
        else if (r == 10)
        {
            auto s = sections;
            if (line > 0 && line < (int) s.size())
            {
                s[(size_t) line - 1].end = s[(size_t) line].end;
                s.erase (s.begin() + line);
                proc.setSections (s);
                songChanged();
            }
        }
    });
}

void TransitionView::showSectionMenu (int section, double atBeat)
{
    if (section < 0 || section >= (int) sections.size()) return;
    const auto names = km::sectionLabelNames();
    const auto& s = sections[(size_t) section];
    const auto& m = proc.getModel();
    const double bar = m.beatsPerBar();
    const double splitAt = std::round (atBeat / bar) * bar;
    juce::PopupMenu menu;
    menu.addSectionHeader ("BAR " + km::formatBarPosition (s.start, m, false) + " - " + km::sectionDisplayName (s) + ": THIS PART IS...");
    for (auto l : km::sectionLabelMenuOrder())
        menu.addItem (100 + (int) l, names[(int) l], true, s.label == l && s.name.isEmpty());
    menu.addSeparator();
    menu.addItem (2, s.name.isNotEmpty() ? "Rename It... (now \"" + s.name + "\")" : "Name It Yourself... (e.g. VERSE 2, BEAT SWITCH)");
    if (s.name.isNotEmpty())
        menu.addItem (3, "Use The Label Again (" + names[(int) s.label] + ")");
    menu.addSeparator();
    const bool canSplit = splitAt >= s.start + bar - 1.0e-6 && splitAt <= s.end - bar + 1.0e-6;
    menu.addItem (1, "Split it at bar " + km::formatBarPosition (splitAt, m, false), canSplit);
    menu.showMenuAsync (menuOptionsFor (this), [this, section, splitAt] (int r)
    {
        auto secs = sections;
        if (section >= (int) secs.size()) return;
        if (r == 2)
        {
            if (! onAskText) return;
            const double at = secs[(size_t) section].start;
            onAskText ("NAME THIS PART", "What should this part be called? (e.g. VERSE 2, HOOK, BEAT SWITCH)",
                       secs[(size_t) section].name.isNotEmpty() ? secs[(size_t) section].name : km::sectionDisplayName (secs[(size_t) section]),
                       [this, at] (const juce::String& text)
            {
                auto now = proc.getSections();   // (the map as it is when you press OK)
                for (auto& x : now)
                    if (std::abs (x.start - at) < 1.0e-6)
                    {
                        auto name = text.trim().toUpperCase().substring (0, 32);
                        x.name = name == km::sectionLabelNames()[(int) x.label] ? juce::String() : name;
                    }
                proc.setSections (now);
                songChanged();
            });
            return;
        }
        if (r == 3) secs[(size_t) section].name = {};
        else if (r >= 100) { secs[(size_t) section].label = (km::SectionLabel) (r - 100); secs[(size_t) section].name = {}; }
        else if (r == 1)
        {
            km::Section add = secs[(size_t) section];
            add.start = splitAt;
            secs[(size_t) section].end = splitAt;
            secs.insert (secs.begin() + section + 1, add);
        }
        else return;
        proc.setSections (secs);
        songChanged();
    });
}

void TransitionView::showEmptyMenu (double atBeat)
{
    const auto& m = proc.getModel();
    const double seam = std::round (atBeat / m.beatsPerBar()) * m.beatsPerBar();
    juce::PopupMenu menu;
    menu.addSectionHeader ("SEAM AT BAR " + km::formatBarPosition (seam, m, false));
    for (int k = 0; k < km::numTransitionKinds; ++k)
        menu.addItem (1 + k, "Add " + km::transitionKindNames()[k]);
    menu.showMenuAsync (menuOptionsFor (this), [this, seam] (int r)
    {
        if (r >= 1 && r <= km::numTransitionKinds) addAt (seam, (km::TransitionKind) (r - 1));
    });
}

void TransitionView::showKindMenu()
{
    const auto& m = proc.getModel();
    juce::PopupMenu menu;
    menu.addSectionHeader ("WHAT THIS TRANSITION DOES");
    for (int k = 0; k < km::numTransitionKinds; ++k)
        menu.addItem (1 + k, km::transitionKindNames()[k], true, (int) m.kind == k);
    menu.addSeparator();
    menu.addSectionHeader ("START OVER WITH ITS MOVES");
    for (int k = 0; k < km::numTransitionKinds; ++k)
        menu.addItem (11 + k, km::transitionKindNames()[k] + " + its starting moves");
    addSongBMenu (menu);
    menu.showMenuAsync (menuOptionsFor (this), [this] (int r)
    {
        if (r >= 50) { handleSongBItem (r); return; }
        if (r >= 1 && r <= km::numTransitionKinds) proc.setTransitionKind ((km::TransitionKind) (r - 1), false);
        else if (r >= 11 && r < 11 + km::numTransitionKinds) proc.setTransitionKind ((km::TransitionKind) (r - 11), true);
        else return;
        songChanged();
    });
}

void TransitionView::showInMenu()
{
    const auto& m = proc.getModel();
    const double bpb = m.beatsPerBar();
    const double choices[] = { 0.0, 1.0, 0.5 * bpb, bpb, 2.0 * bpb, 4.0 * bpb };
    juce::PopupMenu menu;
    menu.addSectionHeader ("IN: INTO THE NEW SECTION");
    for (int i = 0; i < 6; ++i)
        menu.addItem (1 + i, choices[i] < 0.01 ? juce::String ("None") : km::formatLength (choices[i], bpb), true,
                      std::abs (m.inBeats - choices[i]) < 1.0e-6);
    menu.showMenuAsync (menuOptionsFor (this), [this, choices] (int r)
    {
        if (r < 1 || r > 6) return;
        proc.getModel().inBeats = choices[r - 1];
        if (onEdited) onEdited();
        refresh();
    });
}

void TransitionView::paintSongSavant (juce::Graphics& g)
{
    // SONG SAVANT (the end of the control bar): its menu; plain warnings for a song from it (top left)
    if (! proc.songSavantOffered()) return;
    const auto& sk = Skin::get();
    const auto r = controls[songSavantBtn];
    const bool linked = proc.getSongSavantSong().active();
    const auto warnings = proc.songSavantWarnings (true);
    const bool h = hover.kind == Hit::control && hover.index == songSavantBtn;
    const auto c = ! warnings.isEmpty() ? col::yellow : (linked ? col::cyan : col::lavender);
    g.setColour (h ? c.withAlpha (0.3f) : c.withAlpha (0.14f));
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (c.withAlpha (0.85f));
    g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.2f);
    drawShadowText (g, juce::String (warnings.isEmpty() ? "" : "! ") + "SONG SAVANT  v", r.reduced (6.0f, 0.0f), sk.bold (15.5f),
                    juce::Justification::centred, col::text, col::shadow);
    if (warnings.isEmpty()) return;

    float x = songArea().getX() + 2.0f;
    for (auto& w : warnings)
    {
        const auto f = sk.bold (14.0f);
        const auto text = "! " + w;
        const float wd = juce::jmin (juce::GlyphArrangement::getStringWidth (f, text) + 18.0f, songArea().getRight() - 340.0f - x);
        if (wd < 60.0f) break;
        const juce::Rectangle<float> cr (x, 5.0f, wd, 18.0f);
        g.setColour (juce::Colour (0xff0b0a10).withAlpha (0.92f));
        g.fillRoundedRectangle (cr, 9.0f);
        g.setColour (col::yellow.withAlpha (0.85f));
        g.drawRoundedRectangle (cr.reduced (0.5f), 9.0f, 1.0f);
        g.setFont (f);
        g.setColour (col::yellow);
        g.drawFittedText (text, cr.reduced (8.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
        x = cr.getRight() + 6.0f;
    }
}

void TransitionView::showSectionsMenu()
{
    juce::PopupMenu menu;
    const bool manual = proc.areSectionsManual();
    menu.addSectionHeader ("SECTION MAP (" + juce::String ((int) sections.size()) + " PARTS)");
    menu.addItem (10, "AUTO MAP: find the parts from the audio", true, ! manual);
    menu.addItem (11, "MANUAL: draw the parts yourself (start from one part)", true, manual && ! proc.areSectionsEdited());
    menu.addItem (12, "MANUAL: start from the Auto Map, then change it", true, manual && proc.areSectionsEdited());
    menu.addSeparator();
    menu.addItem (1, "Put a transition on every line (suggested kinds)", sections.size() > 1);
    menu.addItem (2, manual ? "Clear the manual map (back to one part)" : "Undo my changes (find the parts again)", proc.areSectionsEdited());
    menu.addSeparator();
    menu.addItem (3, "How it works...");
    menu.showMenuAsync (menuOptionsFor (this), [this] (int r)
    {
        if (r == 1)
        {
            int added = 0;
            const auto secs = sections;
            for (int i = 1; i < (int) secs.size(); ++i)
            {
                bool taken = false;
                for (auto& t : proc.getTransitions()) taken |= std::abs (t.zoneEnd - secs[(size_t) i].start) < 0.5;
                if (! taken && proc.addTransitionAtSection (i) != 0) ++added;
            }
            songChanged();
            if (added == 0)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Nothing added",
                                                        "Every line already has a transition, or there's no room next to the ones you have.");
        }
        else if (r == 2) { proc.resetSections(); songChanged(); }
        else if (r == 10) { proc.setSectionsManual (false); songChanged(); }
        else if (r == 11) { proc.setSectionsManual (true, false); songChanged(); }
        else if (r == 12) { proc.setSectionsManual (true, true); songChanged(); }
        else if (r == 3)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Section map",
                "Koolaid Man listens to how the sound, harmony, loudness, low end and drums change from bar to bar, "
                "and draws a line wherever the song moves into a new part.\n\n"
                "Click a line to put a transition there (the suggested kind follows the energy: into a drop = Up, "
                "out of one = Down, otherwise Switch). Drag a line to move it, click a part to rename or split it.\n\n"
                "AUTO MAP finds the parts for you. MANUAL starts as one part (or a copy of the auto map) and you draw "
                "the lines: click a part and choose Split, then name it.");
    });
}

void TransitionView::showAddMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("ADD A TRANSITION");
    juce::PopupMenu lines;
    for (int i = 1; i < (int) sections.size(); ++i)
    {
        const auto& s = sections[(size_t) i];
        bool taken = false;
        for (auto& t : transitions) taken |= std::abs (t.zoneEnd - s.start) < 0.5;
        const auto kind = km::suggestTransitionKind (sections[(size_t) i - 1], s);
        lines.addItem (100 + i, "Bar " + km::formatBarPosition (s.start, proc.getModel(), false) + ": "
                       + km::sectionDisplayName (sections[(size_t) i - 1]) + " > " + km::sectionDisplayName (s)
                       + "  (" + km::transitionKindShort (kind) + ")", ! taken);
    }
    menu.addSubMenu ("On a section line", lines, sections.size() > 1);
    menu.addItem (1, "On every section line", sections.size() > 1);
    menu.addSeparator();
    menu.addItem (2, "Anywhere: click the song where it should land", false);
    menu.showMenuAsync (menuOptionsFor (this), [this] (int r)
    {
        if (r >= 100)
        {
            const int i = r - 100;
            if (i > 0 && i < (int) sections.size()) addAt (sections[(size_t) i].start, km::suggestTransitionKind (sections[(size_t) i - 1], sections[(size_t) i]));
        }
        else if (r == 1)
        {
            for (int i = 1; i < (int) sections.size(); ++i)
            {
                bool taken = false;
                for (auto& t : proc.getTransitions()) taken |= std::abs (t.zoneEnd - sections[(size_t) i].start) < 0.5;
                if (! taken) proc.addTransitionAtSection (i);
            }
            songChanged();
        }
    });
}

void TransitionView::showTemplatesMenu()
{
    const auto& m = proc.getModel();
    const auto& all = km::transitionTemplates();
    auto label = [] (const km::TransitionTemplate& t)
    {
        return t.name + "   (" + km::transitionKindShort (t.kind) + ", " + juce::String ((int) t.outBars) + (t.outBars == 1.0 ? " bar" : " bars")
             + (t.inBars > 0 ? " + " + juce::String ((int) t.inBars) + " in)" : juce::String (")"));
    };
    juce::PopupMenu menu;
    menu.addSectionHeader ("TEMPLATES FOR " + km::transitionKindShort (m.kind));
    for (int i = 0; i < (int) all.size(); ++i)
        if (all[(size_t) i].kind == m.kind)
            menu.addItem (1 + i, all[(size_t) i].genre + ":  " + label (all[(size_t) i]));
    menu.addSeparator();
    menu.addSectionHeader ("ALL, BY GENRE");
    for (auto& genre : km::transitionGenres())
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].genre == genre)
                sub.addItem (1 + i, label (all[(size_t) i]));
        menu.addSubMenu (genre, sub);
    }
    menu.showMenuAsync (menuOptionsFor (this), [this] (int r)
    {
        const auto& list = km::transitionTemplates();
        if (r < 1 || r > (int) list.size()) return;
        proc.applyTransitionTemplate (list[(size_t) r - 1]);
        songChanged();
    });
}

//==============================================================================
// COPY TO: the edited transition onto others - every one on the same kind of section line
// (VERSE > DROP...), every one in the song, or one you pick
void TransitionView::showCopyMenu()
{
    const auto& m = proc.getModel();
    const auto secs = proc.getSections();
    const auto all = proc.getTransitions();
    const auto names = km::sectionLabelNames();
    auto pairOf = [&] (double seam) -> std::pair<int, int>
    {
        const auto ab = proc.sectionsAround (seam);
        if (ab.first < 0) return { -1, -1 };
        return { (int) secs[(size_t) ab.first].label, (int) secs[(size_t) ab.second].label };
    };
    auto lineName = [&] (std::pair<int, int> p)
    {
        return names[juce::jlimit (0, names.size() - 1, p.first)] + " > " + names[juce::jlimit (0, names.size() - 1, p.second)];
    };
    const auto mine = pairOf (m.zoneEnd);

    std::vector<int> others, sameLine;
    for (auto& t : all)
    {
        if (t.id == m.transitionId) continue;
        others.push_back (t.id);
        if (mine.first >= 0 && pairOf (t.zoneEnd) == mine) sameLine.push_back (t.id);
    }
    // the same kind of section line, with no transition on it yet
    std::vector<double> emptyLines, emptySameLines;
    for (int i = 1; i < (int) secs.size(); ++i)
    {
        const double seam = secs[(size_t) i].start;
        const bool taken = std::any_of (all.begin(), all.end(), [seam] (const km::Transition& t)
                                        { return seam > t.zoneStart - 1.0e-6 && seam < t.endBeats() + 1.0e-6; });
        if (taken) continue;
        emptyLines.push_back (seam);
        if (mine.first >= 0 && std::make_pair ((int) secs[(size_t) i - 1].label, (int) secs[(size_t) i].label) == mine)
            emptySameLines.push_back (seam);
    }

    const juce::String what = km::transitionKindShort (m.kind) + " " + km::formatBarPosition (m.zoneEnd, m, false);
    juce::PopupMenu menu;
    menu.addSectionHeader ("COPY THIS TRANSITION (" + what + ") TO...");
    auto count = [] (size_t n, const char* one, const char* many) { return juce::String ((int) n) + " " + (n == 1 ? one : many); };
    if (mine.first >= 0)
    {
        const auto line = lineName (mine);
        menu.addItem (1, "Every other " + line + " transition (" + count (sameLine.size(), "transition", "transitions") + ")", ! sameLine.empty());
        menu.addItem (2, "Every " + line + " line, adding transitions where there are none ("
                           + count (sameLine.size() + emptySameLines.size(), "line", "lines") + ")",
                      ! emptySameLines.empty());
    }
    else
    {
        menu.addItem (-1, "(This one isn't on a section line, so there's no 'same kind' to copy to)", false);
    }
    menu.addItem (3, "Every other transition in the song (" + count (others.size(), "transition", "transitions") + ")", ! others.empty());
    menu.addItem (4, "Every section line in the song, adding transitions where there are none ("
                       + count (others.size() + emptyLines.size(), "line", "lines") + ")", ! emptyLines.empty());
    juce::PopupMenu one;
    for (auto& t : all)
    {
        if (t.id == m.transitionId) continue;
        const auto p = pairOf (t.zoneEnd);
        one.addItem (1000 + t.id, km::transitionKindShort (t.kind) + " at " + km::formatBarPosition (t.zoneEnd, m, false)
                                  + (p.first >= 0 ? "   (" + lineName (p) + ")" : juce::String()) + "   - " + t.presetName);
    }
    menu.addSubMenu ("Just One...", one, ! others.empty());
    menu.addSeparator();
    menu.addItem (-1, "Copies the kind, every move, the OUT and IN lengths. Each copy stays on its own line. (Undo takes it back.)", false);

    menu.showMenuAsync (menuOptionsFor (this), [this, sameLine, others, emptyLines, emptySameLines] (int r)
    {
        int done = 0;
        if (r == 1) done = proc.copyTransitionTo (sameLine);
        else if (r == 2) done = proc.copyTransitionTo (sameLine, emptySameLines);
        else if (r == 3) done = proc.copyTransitionTo (others);
        else if (r == 4) done = proc.copyTransitionTo (others, emptyLines);
        else if (r >= 1000) done = proc.copyTransitionTo ({ r - 1000 });
        else return;
        if (done > 0) songChanged();
    });
}

//==============================================================================
void TransitionView::addSongBMenu (juce::PopupMenu& menu)
{
    const auto& m = proc.getModel();
    const auto& b = m.songB;
    menu.addSeparator();
    menu.addSectionHeader ("SONG B: BEAT SWITCH / NEXT SONG");
    if (! proc.hasSongB())
    {
        menu.addItem (50, "Load Song B (switch into it here)...");
        return;
    }
    menu.addItem (51, "Switch into \"" + proc.songBName() + "\" on this transition", true, b.atTransition == m.transitionId);
    juce::PopupMenu tempo;
    const double det = proc.songBDetectedBpm();
    if (det > 1.0)
    {
        tempo.addItem (60, "Detected: " + juce::String (det, 2) + " BPM", true, std::abs (b.bpm - det) < 0.005);
        tempo.addItem (61, "Half: " + juce::String (det * 0.5, 2) + " BPM", true, std::abs (b.bpm - det * 0.5) < 0.005);
        tempo.addItem (62, "Double: " + juce::String (det * 2.0, 2) + " BPM", true, std::abs (b.bpm - det * 2.0) < 0.005);
    }
    tempo.addItem (63, "Same as the song (no stretch)", true, b.bpm <= 1.0 || std::abs (b.bpm - m.bpmAt (m.zoneEnd)) < 0.005);
    tempo.addItem (64, "Type its tempo...");
    menu.addSubMenu ("Its tempo (" + juce::String (b.bpm > 1.0 ? b.bpm : m.bpmAt (m.zoneEnd), 2) + " BPM, stretched to " + juce::String (m.bpmAt (m.zoneEnd), 2) + ")", tempo);
    juce::PopupMenu key;
    const int match = proc.songBKeyMatch();
    key.addItem (70, "Match the song's key (" + juce::String (match > 0 ? "+" : "") + juce::String (match) + " st)", true, b.semitones == match && match != 0);
    for (int k = -6; k <= 6; ++k)
        key.addItem (80 + k + 6, (k > 0 ? "+" : "") + juce::String (k) + " st", true, b.semitones == k);
    menu.addSubMenu ("Its key (" + juce::String (b.semitones > 0 ? "+" : "") + juce::String (b.semitones) + " st)", key);
    juce::PopupMenu land;
    const double bpb = m.beatsPerBar();
    for (int bar : { 1, 2, 3, 5, 9, 17, 33 })
        land.addItem (200 + bar, "Its bar " + juce::String (bar) + (bar == 1 ? " (the very start)" : ""), true, std::abs (b.startBeat - (bar - 1) * bpb) < 1.0e-6);
    menu.addSubMenu ("Which bar of it lands on the seam", land);
    juce::PopupMenu blend;
    blend.addItem (130, "Cut over on the seam", true, b.blend == 0);
    blend.addItem (131, "Mix it in under the OUT part (needs its bars before the landing)", true, b.blend == 1);
    menu.addSubMenu ("Blend", blend);
    juce::PopupMenu level;
    level.addItem (140, "Match the song's loudness", true, b.autoGain);
    for (int k = 0; k < 5; ++k)
    {
        const int db = -6 + 3 * k;
        level.addItem (141 + k, (db > 0 ? "+" : "") + juce::String (db) + " dB", true, std::abs (b.gainDb - (float) db) < 0.01f);
    }
    menu.addSubMenu ("Its level", level);
    menu.addItem (50, "Load a different Song B...");
    menu.addItem (150, "Remove Song B");
}

void TransitionView::handleSongBItem (int r)
{
    auto& m = proc.getModel();
    auto& b = m.songB;
    const double det = proc.songBDetectedBpm();
    if (r == 50)
    {
        chooser = std::make_unique<juce::FileChooser> ("Song B: the next song or beat", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            juce::String err;
            if (! proc.loadSongB (f, err))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't load Song B", err);
            songChanged();
        });
        return;
    }
    if (r == 150) { proc.clearSongB(); songChanged(); return; }
    if (r == 64)
    {
        auto* w = new juce::AlertWindow ("Song B's tempo", "Its own tempo in BPM (it's stretched to the song's tempo, same pitch):", juce::MessageBoxIconType::QuestionIcon);
        w->addTextEditor ("bpm", juce::String (b.bpm > 1.0 ? b.bpm : m.bpmAt (m.zoneEnd), 2));
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res)
        {
            if (res == 1)
            {
                const double v = w->getTextEditorContents ("bpm").getDoubleValue();
                if (v >= 40.0 && v <= 300.0) { proc.getModel().songB.bpm = v; if (onEdited) onEdited(); refresh(); }
            }
        }), true);
        return;
    }
    if (r == 51)      b.atTransition = b.atTransition == m.transitionId ? 0 : m.transitionId;
    else if (r == 60) b.bpm = det;
    else if (r == 61) b.bpm = det * 0.5;
    else if (r == 62) b.bpm = det * 2.0;
    else if (r == 63) b.bpm = 0.0;
    else if (r == 70) b.semitones = proc.songBKeyMatch();
    else if (r >= 80 && r <= 92) b.semitones = r - 86;
    else if (r >= 201 && r < 300) b.startBeat = (r - 200 - 1) * m.beatsPerBar();
    else if (r == 130 || r == 131) b.blend = r - 130;
    else if (r == 140) b.autoGain = ! b.autoGain;
    else if (r >= 141 && r <= 145) b.gainDb = (float) (-6 + 3 * (r - 141));
    else return;
    if (onEdited) onEdited();
    songChanged();
}
