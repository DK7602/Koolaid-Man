#include "EffectCards.h"
#include "MoveStackView.h"
#include "MoveProcessors.h"

using namespace skin;
using km::MoveType;

namespace
{
    /** Darkens a card when its move is off. */
    class CardShade : public juce::Component
    {
    public:
        explicit CardShade (juce::Rectangle<int> b) { setBounds (b); setInterceptsMouseClicks (false, false); }
        void setOn (bool on) { if (on != isOn) { isOn = on; repaint(); } }
        void paint (juce::Graphics& g) override
        {
            if (isOn) return;
            g.setColour (col::cardShade);
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (3.0f), 12.0f);
        }
        bool isOn = true;
    };

    /** Detection-strength meter (the little green bars). */
    class Meter : public juce::Component
    {
    public:
        explicit Meter (juce::Rectangle<int> b) { setBounds (b); patch = Skin::get().makePatch (b); setInterceptsMouseClicks (false, false); }
        void setLevel (float l) { if (std::abs (l - level) > 0.001f) { level = l; repaint(); } }
        void paint (juce::Graphics& g) override
        {
            g.drawImageAt (patch, 0, 0);
            const int bars = 6;
            const int lit = juce::roundToInt (level * bars);
            const float bw = (float) getWidth() / bars;
            for (int i = 0; i < bars; ++i)
            {
                const float h = (float) getHeight() * (0.35f + 0.65f * (float) (i + 1) / bars) - 2.0f;
                juce::Rectangle<float> r (i * bw + 1.0f, (float) getHeight() - h - 1.0f, bw - 2.5f, h);
                if (i < lit)
                {
                    juce::ColourGradient cg (juce::Colour (0xff9dff8a), 0, r.getY(), juce::Colour (0xff1fae4a), 0, r.getBottom(), false);
                    g.setGradientFill (cg);
                }
                else g.setColour (juce::Colour (0x66203528));
                g.fillRoundedRectangle (r, 1.5f);
            }
        }
        float level = 0.0f;
        juce::Image patch;
    };

    /** FILL / GATE / ROLL. */
    class ModeButton : public juce::Component
    {
    public:
        ModeButton (juce::Rectangle<int> b, juce::String t) : text (std::move (t)) { setBounds (b); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void setOn (bool b) { if (b != on) { on = b; repaint(); } }
        std::function<void()> onClick;
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            if (on)
            {
                g.setColour (col::lime.withAlpha (0.35f));
                g.fillRoundedRectangle (r.expanded (1.0f), 7.0f);
                juce::ColourGradient cg (juce::Colour (0xffdcff6a), 0, r.getY(), juce::Colour (0xff7ad61e), 0, r.getBottom(), false);
                g.setGradientFill (cg);
                g.fillRoundedRectangle (r.reduced (1.5f), 6.0f);
                g.setColour (juce::Colour (0xff20330a));
                g.drawRoundedRectangle (r.reduced (1.5f), 6.0f, 1.5f);
                g.setFont (Skin::get().bold (19.0f));
                g.setColour (juce::Colour (0xff142006));
                g.drawText (text, r, juce::Justification::centred);
            }
            else
            {
                juce::ColourGradient cg (juce::Colour (0xff3a2f52), 0, r.getY(), juce::Colour (0xff1d172b), 0, r.getBottom(), false);
                g.setGradientFill (cg);
                g.fillRoundedRectangle (r.reduced (1.5f), 6.0f);
                g.setColour (juce::Colour (0xff8a80aa));
                g.drawRoundedRectangle (r.reduced (1.5f), 6.0f, 1.2f);
                drawShadowText (g, text, r, Skin::get().bold (19.0f), juce::Justification::centred,
                                juce::Colour (0xfff7f3ff), juce::Colour (0x8c000000));   // on the card: always light-on-dark
            }
            if (isMouseOver())
            {
                g.setColour (juce::Colours::white.withAlpha (0.1f));
                g.fillRoundedRectangle (r.reduced (1.5f), 6.0f);
            }
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }
        juce::String text;
        bool on = false;
    };


    //==========================================================================
    // Page 2 ("BUILD & DROP") cards, built from the artwork's own card
    //==========================================================================
    constexpr float sourceHue = 0.74f;   // the Atmos card the wide cards are made from

    juce::Colour shiftHue (juce::Colour c, float targetHue)
    {
        if (c.getSaturation() < 0.10f) return c;
        float d = c.getHue() - sourceHue;
        if (d > 0.5f) d -= 1.0f;
        if (d < -0.5f) d += 1.0f;
        if (std::abs (d) > 0.16f) return c;            // keep the green power button, white, etc.
        return c.withHue (std::fmod (targetHue + d + 1.0f, 1.0f));
    }

    /** Builds a wide card (w x h + 4 px glow margin, in design pixels) from the Atmos card art.
        k = 1 builds it at design size from the 1x art, k = 2 at twice the size from the 2x art. */
    juce::Image buildWideCard (int w, int h, float hue, juce::Point<int> knobAt, int k)
    {
        const auto& art = k == 2 ? Skin::get().image2x() : Skin::get().image();
        const juce::Rectangle<int> src (1233 * k, 748 * k, 189 * k, 117 * k);   // Atmos card + 4 px margin
        auto s = art.getClippedImage (src).createCopy().convertedToFormat (juce::Image::ARGB);
        const int sw = s.getWidth(), sh = s.getHeight();
        const int mx = 13 * k, my = 9 * k;
        {
            // clear the card's contents, keeping its border, gradient and power button
            juce::Image::BitmapData bd (s, juce::Image::BitmapData::readWrite);
            const juce::Rectangle<int> power ((1390 - 1233 - 3) * k, (758 - 748 - 3) * k, 31 * k, 28 * k);
            // each row's typical background colour (median brightness), then smoothed
            // vertically, so clearing the title / icon / knobs leaves no streaks or bands
            std::vector<juce::Colour> rowCol ((size_t) sh);
            for (int y = my; y < sh - my; ++y)
            {
                std::vector<juce::Colour> row;
                for (int x = mx; x < sw - mx; ++x)
                    if (! power.contains (x, y)) row.push_back (bd.getPixelColour (x, y));
                std::sort (row.begin(), row.end(), [] (juce::Colour a, juce::Colour b) { return a.getPerceivedBrightness() < b.getPerceivedBrightness(); });
                rowCol[(size_t) y] = row.empty() ? bd.getPixelColour (mx - 1, y) : row[row.size() / 2];
            }
            std::vector<juce::Colour> smooth ((size_t) sh);
            for (int y = my; y < sh - my; ++y)
            {
                float r = 0, g = 0, b = 0; int cnt = 0;
                for (int j = juce::jmax (my, y - 7 * k); j <= juce::jmin (sh - my - 1, y + 7 * k); ++j)
                {
                    r += rowCol[(size_t) j].getFloatRed(); g += rowCol[(size_t) j].getFloatGreen(); b += rowCol[(size_t) j].getFloatBlue(); ++cnt;
                }
                smooth[(size_t) y] = juce::Colour::fromFloatRGBA (r / cnt, g / cnt, b / cnt, 1.0f);
            }
            for (int y = my; y < sh - my; ++y)
                for (int x = mx; x < sw - mx; ++x)
                    if (! power.contains (x, y))
                    {
                        // blend into the border over a few pixels so the bevel stays intact
                        const int edge = juce::jmin (x - mx, sw - mx - 1 - x, y - my, sh - my - 1 - y);
                        const float a = juce::jlimit (0.0f, 1.0f, (edge + 1) / (4.0f * (float) k));
                        bd.setPixelColour (x, y, bd.getPixelColour (x, y).interpolatedWith (smooth[(size_t) y], a));
                    }
            // The Atmos card's cloud icon reaches right up to its left border, where the blend
            // above keeps most of the original, so a ghost of it showed behind every card's icon.
            // Repaint that corner from the same columns further down the card (clean border,
            // nothing on it), shifted to each row's own background colour.
            const int zx0 = 4 * k, zx1 = 26 * k, zy0 = 10 * k, zy1 = 38 * k, down = 30 * k;
            for (int y = zy0; y <= zy1 && y + down < sh - my; ++y)
                for (int x = zx0; x < zx1; ++x)
                {
                    const auto src = bd.getPixelColour (x, y + down);
                    const auto now = smooth[(size_t) y], there = smooth[(size_t) (y + down)];
                    auto ch = [] (float v, float d) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt ((v + d) * 255.0f)); };
                    bd.setPixelColour (x, y, juce::Colour (ch (src.getFloatRed(), now.getFloatRed() - there.getFloatRed()),
                                                           ch (src.getFloatGreen(), now.getFloatGreen() - there.getFloatGreen()),
                                                           ch (src.getFloatBlue(), now.getFloatBlue() - there.getFloatBlue()),
                                                           src.getAlpha()));
                }
        }
        const int W = (w + 8) * k, H = (h + 8) * k;
        juce::Image out (juce::Image::ARGB, W, H, true);
        {
            juce::Graphics g (out);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            const int left = 28 * k, right = 40 * k;   // 9-slice: keep the corners and the power button
            g.drawImage (s, 0, 0, left, H, 0, 0, left, sh);
            g.drawImage (s, left, 0, W - left - right, H, left, 0, sw - left - right, sh);
            g.drawImage (s, W - right, 0, right, H, sw - right, 0, right, sh);
            // the knob ring (with its tick marks) from the Atmos SIZE knob
            auto ring = art.getClippedImage ({ 1273 * k, 781 * k, 54 * k, 54 * k });
            juce::Path circle;
            circle.addEllipse ((float) ((knobAt.x - 27) * k), (float) ((knobAt.y - 27) * k), 54.0f * k, 54.0f * k);
            g.saveState();
            g.reduceClipRegion (circle);
            g.drawImageAt (ring, (knobAt.x - 27) * k, (knobAt.y - 27) * k);
            g.restoreState();
        }
        juce::Image::BitmapData bd (out, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                bd.setPixelColour (x, y, shiftHue (bd.getPixelColour (x, y), hue));
        return out;
    }

    void drawIcon (juce::Graphics& g, MoveType t, juce::Rectangle<float> r)
    {
        juce::Path p;
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        switch (t)
        {
            case MoveType::Riser:     // rising zig-zag with an arrow
                p.startNewSubPath (x, y + h * 0.95f);
                p.lineTo (x + w * 0.3f, y + h * 0.6f); p.lineTo (x + w * 0.45f, y + h * 0.75f); p.lineTo (x + w * 0.8f, y + h * 0.25f);
                p = p.createPathWithRoundedCorners (2.0f);
                { juce::Path s; juce::PathStrokeType (4.0f).createStrokedPath (s, p); p = s; }
                p.addTriangle (x + w * 0.62f, y + h * 0.18f, x + w, y, x + w * 0.9f, y + h * 0.42f);
                break;
            case MoveType::RevCrash:  // cymbal with a back arrow
                p.addEllipse (x + w * 0.05f, y + h * 0.3f, w * 0.9f, h * 0.32f);
                p.addRectangle (x + w * 0.46f, y + h * 0.55f, w * 0.08f, h * 0.45f);
                p.addTriangle (x + w * 0.1f, y + h * 0.1f, x + w * 0.35f, y, x + w * 0.35f, y + h * 0.22f);
                p.addRectangle (x + w * 0.33f, y + h * 0.07f, w * 0.45f, h * 0.08f);
                break;
            case MoveType::Pump:      // ducking envelope
                for (int k = 0; k < 3; ++k)
                {
                    const float x0 = x + k * w / 3.0f;
                    p.addTriangle (x0, y + h, x0, y + h * 0.15f, x0 + w / 3.0f, y + h);
                }
                break;
            case MoveType::Gap:       // pause bars
                p.addRoundedRectangle (x + w * 0.15f, y, w * 0.25f, h, 2.0f);
                p.addRoundedRectangle (x + w * 0.6f, y, w * 0.25f, h, 2.0f);
                break;
            case MoveType::Impact:    // starburst
                p.addStar ({ x + w * 0.5f, y + h * 0.5f }, 8, h * 0.22f, h * 0.55f, 0.2f);
                break;
            case MoveType::Boom:      // speaker
                p.addEllipse (x + w * 0.1f, y, h, h);
                p.addEllipse (x + w * 0.1f + h * 0.3f, y + h * 0.3f, h * 0.4f, h * 0.4f);
                p.setUsingNonZeroWinding (false);
                p.addRectangle (x + w * 0.1f + h + 2.0f, y + h * 0.42f, w - h - w * 0.1f - 2.0f, h * 0.16f);
                break;
            case MoveType::DelayThrow: // echoes getting smaller
                for (int k = 0; k < 4; ++k)
                {
                    const float r = h * (0.5f - 0.09f * k);
                    p.addEllipse (x + w * (0.12f + 0.26f * k) - r * 0.5f, y + h * 0.5f - r * 0.5f, r, r);
                }
                break;
            case MoveType::Bitcrush:  // staircase
                for (int k = 0; k < 5; ++k)
                    p.addRectangle (x + w * 0.2f * k, y + h * (0.8f - 0.18f * k), w * 0.2f + 0.5f, h * (0.2f + 0.18f * k));
                break;
            case MoveType::Phaser:    // rising stripes (barber pole)
                for (int k = 0; k < 4; ++k)
                {
                    const float x0 = x + w * (0.05f + 0.24f * k);
                    p.startNewSubPath (x0, y + h);
                    p.lineTo (x0 + w * 0.12f, y + h);
                    p.lineTo (x0 + w * 0.3f, y);
                    p.lineTo (x0 + w * 0.18f, y);
                    p.closeSubPath();
                }
                break;
            case MoveType::Width:     // arrows out
                p.addTriangle (x, y + h * 0.5f, x + w * 0.3f, y + h * 0.1f, x + w * 0.3f, y + h * 0.9f);
                p.addTriangle (x + w, y + h * 0.5f, x + w * 0.7f, y + h * 0.1f, x + w * 0.7f, y + h * 0.9f);
                p.addRectangle (x + w * 0.28f, y + h * 0.4f, w * 0.44f, h * 0.2f);
                break;
            case MoveType::Scratch:   // record
                p.addEllipse (x + w * 0.5f - h * 0.55f, y - h * 0.05f, h * 1.1f, h * 1.1f);
                p.addEllipse (x + w * 0.5f - h * 0.18f, y + h * 0.32f, h * 0.36f, h * 0.36f);
                p.setUsingNonZeroWinding (false);
                break;
            case MoveType::PreVerb:   // swell into a hit
                p.startNewSubPath (x, y + h * 0.95f);
                p.quadraticTo (x + w * 0.55f, y + h * 0.9f, x + w * 0.72f, y + h * 0.05f);
                p.lineTo (x + w * 0.72f, y + h * 0.95f);
                p.closeSubPath();
                p.addRectangle (x + w * 0.82f, y, w * 0.14f, h * 0.95f);
                break;
            case MoveType::Downlifter:   // falling zig-zag with an arrow
                p.startNewSubPath (x, y);
                p.lineTo (x + w * 0.3f, y + h * 0.35f); p.lineTo (x + w * 0.45f, y + h * 0.2f); p.lineTo (x + w * 0.8f, y + h * 0.7f);
                p = p.createPathWithRoundedCorners (2.0f);
                { juce::Path s; juce::PathStrokeType (4.0f).createStrokedPath (s, p); p = s; }
                p.addTriangle (x + w * 0.62f, y + h * 0.82f, x + w, y + h, x + w * 0.9f, y + h * 0.58f);
                break;
            case MoveType::FilterHandoff: // two filter curves crossing
            {
                juce::Path c;
                c.startNewSubPath (x, y + h * 0.25f); c.lineTo (x + w * 0.4f, y + h * 0.25f); c.quadraticTo (x + w * 0.55f, y + h * 0.25f, x + w * 0.65f, y + h);
                c.startNewSubPath (x + w * 0.35f, y + h); c.quadraticTo (x + w * 0.45f, y + h * 0.25f, x + w * 0.6f, y + h * 0.25f); c.lineTo (x + w, y + h * 0.25f);
                juce::PathStrokeType (3.5f).createStrokedPath (p, c);
                break;
            }
            case MoveType::BassSwap:     // two arrows swapping
                p.addTriangle (x, y + h * 0.3f, x + w * 0.25f, y, x + w * 0.25f, y + h * 0.6f);
                p.addRectangle (x + w * 0.22f, y + h * 0.2f, w * 0.7f, h * 0.2f);
                p.addTriangle (x + w, y + h * 0.7f, x + w * 0.75f, y + h * 0.4f, x + w * 0.75f, y + h);
                p.addRectangle (x + w * 0.08f, y + h * 0.6f, w * 0.7f, h * 0.2f);
                break;
            case MoveType::EchoOut:      // a bar, then echoes getting smaller
                p.addRectangle (x, y, w * 0.14f, h);
                for (int k = 0; k < 3; ++k)
                {
                    const float r = h * (0.55f - 0.14f * k);
                    p.addEllipse (x + w * (0.36f + 0.25f * k) - r * 0.5f, y + h * 0.5f - r * 0.5f, r, r);
                }
                break;
            case MoveType::ReverseIn:    // a reversed wave swelling into a bar line
                p.startNewSubPath (x, y + h * 0.5f);
                for (int k = 0; k <= 12; ++k)
                {
                    const float t = k / 12.0f;
                    p.lineTo (x + w * 0.8f * t, y + h * 0.5f + (k % 2 == 0 ? -1.0f : 1.0f) * h * 0.48f * t);
                }
                { juce::Path s; juce::PathStrokeType (2.5f).createStrokedPath (s, p); p = s; }
                p.addRectangle (x + w * 0.86f, y, w * 0.14f, h);
                break;
            case MoveType::DrumFill:     // drum
                p.addEllipse (x + w * 0.1f, y, w * 0.8f, h * 0.35f);
                p.addRectangle (x + w * 0.1f, y + h * 0.18f, w * 0.8f, h * 0.62f);
                p.addEllipse (x + w * 0.1f, y + h * 0.62f, w * 0.8f, h * 0.35f);
                break;
            case MoveType::HalfTime:     // a long note and two short ones
                p.addRoundedRectangle (x, y + h * 0.2f, w * 0.55f, h * 0.6f, 3.0f);
                p.addRoundedRectangle (x + w * 0.62f, y + h * 0.2f, w * 0.16f, h * 0.6f, 2.0f);
                p.addRoundedRectangle (x + w * 0.84f, y + h * 0.2f, w * 0.16f, h * 0.6f, 2.0f);
                break;
            case MoveType::StopTime:     // stop sign: a square with a bar
                p.addRoundedRectangle (x + w * 0.2f, y, h, h, 3.0f);
                p.setUsingNonZeroWinding (false);
                p.addRectangle (x + w * 0.2f + h * 0.2f, y + h * 0.4f, h * 0.6f, h * 0.2f);
                break;
            case MoveType::VocalThrow:   // a microphone with echo arcs
            case MoveType::VocalChop:    // a microphone cut into slices
            {
                const float mw = h * 0.5f, mx = x + w * 0.08f;
                p.addRoundedRectangle (mx, y, mw, h * 0.6f, mw * 0.5f);
                juce::Path stand;
                stand.addCentredArc (mx + mw * 0.5f, y + h * 0.42f, mw * 0.85f, h * 0.3f, 0.0f, juce::MathConstants<float>::halfPi, juce::MathConstants<float>::pi * 1.5f, true);
                stand.startNewSubPath (mx + mw * 0.5f, y + h * 0.72f);
                stand.lineTo (mx + mw * 0.5f, y + h);
                juce::PathStrokeType (2.0f).createStrokedPath (stand, stand);
                p.addPath (stand);
                if (t == MoveType::VocalThrow)
                    for (int k = 0; k < 3; ++k)
                    {
                        juce::Path arc;
                        const float rr = h * (0.22f + 0.17f * k);
                        arc.addCentredArc (mx + mw * 1.2f, y + h * 0.32f, rr, rr, 0.0f, 0.55f, juce::MathConstants<float>::pi - 0.55f, true);
                        juce::PathStrokeType (2.0f).createStrokedPath (arc, arc);
                        p.addPath (arc);
                    }
                else
                    for (int k = 0; k < 4; ++k)
                        p.addRectangle (x + w * (0.52f + 0.13f * k), y + h * (k % 2 == 0 ? 0.15f : 0.35f), w * 0.07f, h * (k % 2 == 0 ? 0.7f : 0.3f));
                break;
            }
            case MoveType::Radio:        // a little radio: box, speaker, antenna
                p.addRoundedRectangle (x + w * 0.05f, y + h * 0.3f, w * 0.9f, h * 0.7f, 3.0f);
                p.setUsingNonZeroWinding (false);
                p.addEllipse (x + w * 0.14f, y + h * 0.42f, h * 0.46f, h * 0.46f);
                p.addRectangle (x + w * 0.6f, y + h * 0.48f, w * 0.26f, h * 0.1f);
                p.addRectangle (x + w * 0.6f, y + h * 0.68f, w * 0.26f, h * 0.1f);
                {
                    juce::Path ant;
                    ant.startNewSubPath (x + w * 0.3f, y + h * 0.3f);
                    ant.lineTo (x + w * 0.72f, y);
                    juce::PathStrokeType (2.0f).createStrokedPath (ant, ant);
                    p.addPath (ant);
                }
                break;
            case MoveType::Freeze:       // a snowflake
            {
                const float cx = x + w * 0.5f, cy = y + h * 0.5f, rr = h * 0.5f;
                juce::Path flake;
                for (int k = 0; k < 3; ++k)
                {
                    const float a = juce::MathConstants<float>::pi * k / 3.0f;
                    flake.startNewSubPath (cx - rr * std::cos (a), cy - rr * std::sin (a));
                    flake.lineTo (cx + rr * std::cos (a), cy + rr * std::sin (a));
                }
                for (int k = 0; k < 6; ++k)
                {
                    const float a = juce::MathConstants<float>::pi * k / 3.0f;
                    const float bx = cx + rr * 0.6f * std::cos (a), by = cy + rr * 0.6f * std::sin (a);
                    flake.startNewSubPath (bx + rr * 0.3f * std::cos (a + 0.8f), by + rr * 0.3f * std::sin (a + 0.8f));
                    flake.lineTo (bx, by);
                    flake.lineTo (bx + rr * 0.3f * std::cos (a - 0.8f), by + rr * 0.3f * std::sin (a - 0.8f));
                }
                juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, flake);
                break;
            }
            case MoveType::Drive:        // a wave with its tops flattened (clipped)
            {
                juce::Path wv;
                for (int k = 0; k <= 24; ++k)
                {
                    const float tt = k / 24.0f;
                    const float v = juce::jlimit (-0.6f, 0.6f, 1.4f * std::sin (tt * juce::MathConstants<float>::twoPi * 1.5f));
                    const float px = x + w * tt, py = y + h * (0.5f - 0.8f * v);
                    if (k == 0) wv.startNewSubPath (px, py); else wv.lineTo (px, py);
                }
                juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, wv);
                break;
            }
            case MoveType::Resonator:    // a tuning fork
            {
                juce::Path fork;
                const float cx = x + w * 0.5f;
                fork.startNewSubPath (cx - w * 0.16f, y);
                fork.lineTo (cx - w * 0.16f, y + h * 0.5f);
                fork.quadraticTo (cx - w * 0.16f, y + h * 0.68f, cx, y + h * 0.68f);
                fork.quadraticTo (cx + w * 0.16f, y + h * 0.68f, cx + w * 0.16f, y + h * 0.5f);
                fork.lineTo (cx + w * 0.16f, y);
                fork.startNewSubPath (cx, y + h * 0.68f);
                fork.lineTo (cx, y + h);
                juce::PathStrokeType (3.0f).createStrokedPath (p, fork);
                // ringing lines either side
                for (int side = -1; side <= 1; side += 2)
                {
                    juce::Path ring;
                    ring.startNewSubPath (cx + side * w * 0.32f, y + h * 0.1f);
                    ring.lineTo (cx + side * w * 0.32f, y + h * 0.45f);
                    ring.startNewSubPath (cx + side * w * 0.44f, y + h * 0.18f);
                    ring.lineTo (cx + side * w * 0.44f, y + h * 0.37f);
                    juce::PathStrokeType (1.8f).createStrokedPath (ring, ring);
                    p.addPath (ring);
                }
                break;
            }
            default: break;
        }
        g.setColour (juce::Colour (0xaa1a0b2a));
        g.strokePath (p, juce::PathStrokeType (2.5f), juce::AffineTransform::translation (1.0f, 1.5f));
        g.setColour (juce::Colour (0xfffdf6ff));
        g.fillPath (p);
    }

    void drawValueBox (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, bool hover)
    {
        g.setColour (juce::Colour (0x66000000));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 5.0f);
        juce::ColourGradient bg (juce::Colour (0xff22202a), 0, r.getY(), juce::Colour (0xff0b0a10), 0, r.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (juce::Colour (0xff6f6a82));
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        if (hover) { g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r, 5.0f); }
        auto tr = r.reduced (8.0f, 0.0f).withTrimmedRight (14.0f);
        g.setFont (Skin::get().wideBold (15.5f));
        g.setColour (juce::Colour (0x8c000000));
        g.drawFittedText (text, tr.translated (1.0f, 1.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (juce::Colour (0xfff7f3ff));
        g.drawFittedText (text, tr.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        juce::Path tri;
        const float ax = r.getRight() - 12.0f, ay = r.getCentreY();
        tri.addTriangle (ax - 5.0f, ay - 2.5f, ax + 5.0f, ay - 2.5f, ax, ay + 3.5f);
        g.fillPath (tri);
    }

    /** The baked wide card plus its title, icon and labels. */
    class WideCard : public juce::Component
    {
    public:
        WideCard (juce::Rectangle<int> card, MoveType t, float h, juce::String knobLabel, juce::String valueLabel)
            : type (t), hue (h), knobText (std::move (knobLabel)), valueText (std::move (valueLabel)),
              compact (card.getWidth() < 260), knobX (compact ? 50 : 62)
        {
            setBounds (card.expanded (4));
            setInterceptsMouseClicks (false, false);
        }
        juce::Colour faceTint()
        {
            ensure (scale);
            return image.getPixelAt ((4 + knobX - 7) * scale, (4 + 66 - 8) * scale);
        }
        const bool compact;   // the narrow cards on the TRANSITION page
        const int knobX;
        void paint (juce::Graphics& g) override
        {
            ensure (Skin::wantsHiRes (g) ? 2 : 1);   // built from the 2x art on HiDPI screens / big windows
            if (scale == 1)
                g.drawImageAt (image, 0, 0);
            else
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (image, getLocalBounds().toFloat());
            }
            const auto& sk = Skin::get();
            drawIcon (g, type, compact ? juce::Rectangle<float> { 14.0f, 13.0f, 26.0f, 19.0f } : juce::Rectangle<float> { 16.0f, 12.0f, 30.0f, 22.0f });
            const juce::String title (km::cardTitle (type));
            auto titleFont = sk.bold (compact ? 18.5f : 21.0f);
            const float titleW = (float) getWidth() - (compact ? 84.0f : 100.0f);
            // (long names on the narrow cards shrink to fit)
            if (compact)
                while (titleFont.getHeight() > 13.0f && juce::GlyphArrangement::getStringWidth (titleFont, title) > titleW)
                    titleFont = titleFont.withHeight (titleFont.getHeight() - 0.5f);
            drawShadowText (g, title, { compact ? 46.0f : 54.0f, 9.0f, titleW, 28.0f }, titleFont,
                            juce::Justification::centredLeft, juce::Colour (0xfffdf6ff), juce::Colour (0x8c000000));
            drawShadowText (g, knobText, { 4.0f + (float) knobX - 40.0f, 4.0f + 90.0f, 80.0f, 18.0f }, sk.bold (compact ? 15.0f : 17.0f),
                            juce::Justification::centred, juce::Colour (0xfffdf6ff), juce::Colour (0x8c000000));
            if (! compact)
            {
                drawShadowText (g, "TYPE", { 4.0f + 104.0f, 4.0f + 40.0f, 66.0f, 24.0f }, sk.bold (17.0f),
                                juce::Justification::centredRight, juce::Colour (0xfffdf6ff), juce::Colour (0x8c000000));
                drawShadowText (g, valueText, { 4.0f + 104.0f, 4.0f + 72.0f, 66.0f, 24.0f }, sk.bold (17.0f),
                                juce::Justification::centredRight, juce::Colour (0xfffdf6ff), juce::Colour (0x8c000000));
            }
        }
    private:
        void ensure (int k)
        {
            if (version != Skin::get().version() || ! image.isValid() || k != scale)
            {
                image = buildWideCard (getWidth() - 8, getHeight() - 8, hue, { 4 + knobX, 4 + 66 }, k);
                version = Skin::get().version();
                scale = k;
            }
        }
        int scale = 1;
        MoveType type;
        float hue;
        juce::String knobText, valueText;
        juce::Image image;
        int version = -1;
    };

    /** A dropdown value box drawn in the style of the art's boxes. */
    class ArtBox : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit ArtBox (juce::Rectangle<int> b) { setBounds (b); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
        std::function<void()> onClick;
        std::function<void (float)> onWheel;
        void paint (juce::Graphics& g) override { drawValueBox (g, getLocalBounds().toFloat().reduced (1.0f), text, isMouseOver()); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override  { if (e.mouseWasClicked() && onClick) onClick(); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (onWheel) onWheel (w.deltaY); }
        juce::String text;
    };

    /** Covers page 1's cards with the panel's own background when page 2 is showing. */
    class PagePanel : public juce::Component
    {
    public:
        PagePanel() { setBounds (area); setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            if (version != Skin::get().version())
            {
                patch = Skin::get().makePatch (area);
                version = Skin::get().version();
            }
            g.drawImageAt (patch, 0, 0);
        }
        const juce::Rectangle<int> area { 462, 620, 962, 250 };
        juce::Image patch;
        int version = -1;
    };

    /** LIVE PADS: sixteen pads you hold while the DAW plays (or trigger with MIDI notes C1-D#2: two
        banks of eight, like a pad controller's banks A and B), eight knobs that set how they sound
        (turned here or by a MIDI keyboard's knobs), and LAUNCH. */
    class LivePanel : public juce::Component, private juce::Timer
    {
    public:
        explicit LivePanel (KoolaidProcessor& p) : proc (p)
        {
            setBounds (462, 620, 962, 250);
            for (int i = 0; i < km::LiveEngine::numPads; ++i)
                pads[(size_t) i] = padBounds (i);
        }
        ~LivePanel() override { releaseHeld(); proc.learnLiveKnob (-1); }   // closing the window mid-press must not leave a pad stuck on
        void visibilityChanged() override
        {
            if (isVisible()) startTimerHz (30);
            else { stopTimer(); releaseHeld(); if (proc.getLiveKnobLearning() >= 0) proc.learnLiveKnob (-1); }
        }
        void releaseHeld()
        {
            if (pressed >= 0) proc.setLivePad (pressed, false);
            pressed = -1;
        }

        static juce::Colour padColour (int i)
        {
            static const juce::uint32 colours[km::LiveEngine::numPads] = {
                0xffff2d9b, 0xffb13cff, 0xff35e6f2, 0xffb4f53c, 0xffff8a3d, 0xff3d7dff, 0xffa36bff, 0xffff4b4b,
                0xff22c7b8, 0xffe24bd2, 0xffb8f03a, 0xff5a7dff, 0xffffc23d, 0xffff5fa8, 0xff8fdcff, 0xffe0a84a };
            return juce::Colour (colours[juce::jlimit (0, km::LiveEngine::numPads - 1, i)]);
        }
        /** The pad a knob belongs to (for its colour). */
        static int knobPad (int k)
        {
            using E = km::LiveEngine;
            static const int p[E::numKnobs] = { E::stutter, E::roll, E::filter, E::echo, E::wash, E::crush, E::pitchDown, E::gate };
            return p[juce::jlimit (0, E::numKnobs - 1, k)];
        }

        void paint (juce::Graphics& g) override
        {
            const auto& sk = Skin::get();
            const bool light = sk.getTheme() == Theme::light;
            for (int i = 0; i < km::LiveEngine::numPads; ++i)
            {
                const auto r = pads[(size_t) i];
                const auto c = padColour (i);
                const float a = juce::jlimit (0.0f, 1.0f, shown[(size_t) i]);
                const bool held = proc.isLivePadHeld (i) || a > 0.3f;
                if (a > 0.02f)
                {
                    g.setColour (c.withAlpha (0.35f * a));   // glow
                    g.fillRoundedRectangle (r.expanded (4.0f), 14.0f);
                }
                juce::ColourGradient grad (c.withMultipliedBrightness (0.55f + 0.45f * a).withAlpha (light ? 0.75f + 0.25f * a : 0.45f + 0.55f * a), 0, r.getY(),
                                           c.darker (0.9f - 0.5f * a).withAlpha (light ? 0.85f : 0.6f + 0.4f * a), 0, r.getBottom(), false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (r, 11.0f);
                g.setColour (juce::Colours::white.withAlpha (0.10f + 0.25f * a));
                g.fillRoundedRectangle (r.withHeight (r.getHeight() * 0.42f).reduced (4.0f, 3.0f), 8.0f);   // 90s gloss
                g.setColour (held ? juce::Colours::white : c.brighter (0.4f));
                g.drawRoundedRectangle (r.reduced (1.0f), 11.0f, held ? 2.5f : 1.8f);

                // the name, shrunk to fit if it's long
                const juce::String name (km::LiveEngine::padName (i));
                auto font = sk.heavyItalic (21.0f);
                const auto nameArea = r.reduced (6.0f, 0.0f).withTrimmedTop (r.getHeight() * 0.30f);
                while (font.getHeight() > 13.0f && juce::GlyphArrangement::getStringWidth (font, name) > nameArea.getWidth() - 4.0f)
                    font = font.withHeight (font.getHeight() - 0.5f);
                drawShadowText (g, name, nameArea, font, juce::Justification::centred, juce::Colours::white, juce::Colour (0x99000000));
                // the MIDI note in a pill
                const juce::Rectangle<float> pill (r.getRight() - 40.0f, r.getY() + 6.0f, 34.0f, 17.0f);
                g.setColour (juce::Colour (0x8c000000));
                g.fillRoundedRectangle (pill, 8.5f);
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.setFont (sk.bold (12.5f));
                g.drawText (km::LiveEngine::noteName (i), pill, juce::Justification::centred);
            }
            // the knobs
            for (int k = 0; k < km::LiveEngine::numKnobs; ++k)
                paintKnob (g, k);
            // LAUNCH: the edited transition from the next bar line
            {
                const auto r = launchBounds();
                const int st = proc.getLaunchState();
                const bool on = st == 2 || (st == 1 && (blink / 8) % 2 == 0);
                const juce::Colour c1 (0xffff2d9b), c2 (0xffffe14a);
                juce::ColourGradient grad (c1.withAlpha (on ? 1.0f : 0.55f), r.getX(), 0, c2.withAlpha (on ? 1.0f : 0.5f), r.getRight(), 0, false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (r, 12.0f);
                g.setColour (juce::Colours::white.withAlpha (on ? 0.95f : 0.6f));
                g.drawRoundedRectangle (r.reduced (1.0f), 12.0f, on ? 2.5f : 1.5f);
                const juce::String txt = st == 2 ? "LAUNCHED  -  PLAYING THE TRANSITION"
                                       : (st == 1 ? "WAITING FOR THE NEXT BAR..." : "LAUNCH THIS TRANSITION  (FROM THE NEXT BAR)");
                drawShadowText (g, txt, r.withTrimmedRight (60.0f), sk.heavyItalic (21.0f), juce::Justification::centred,
                                juce::Colours::white, juce::Colour (0x99000000));
                const juce::Rectangle<float> pill (r.getRight() - 54.0f, r.getCentreY() - 10.0f, 44.0f, 20.0f);
                g.setColour (juce::Colour (0x8c000000));
                g.fillRoundedRectangle (pill, 10.0f);
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.setFont (sk.bold (14.0f));
                g.drawText (km::LiveEngine::midiNoteName (KoolaidProcessor::launchNote), pill, juce::Justification::centred);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (launchBounds().contains (e.position)) { proc.launchTransition(); repaint(); return; }
            const int k = knobAt (e.position);
            if (k >= 0)
            {
                if (ccPill (k).contains (e.position))
                {
                    if (e.mods.isPopupMenu()) { showControllerMenu (k); return; }
                    proc.learnLiveKnob (proc.getLiveKnobLearning() == k ? -1 : k);   // click again to stop
                    repaint();
                    return;
                }
                dragKnob = k;
                dragStart = proc.getLiveKnob (k);
                proc.setLiveKnob (k, dragStart, true, false);
                return;
            }
            pressed = padAt (e.position);
            if (pressed >= 0) proc.setLivePad (pressed, true);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragKnob < 0) return;
            const float v = juce::jlimit (0.0f, 1.0f, dragStart - (float) e.getDistanceFromDragStartY() / 140.0f);
            proc.setLiveKnob (dragKnob, v, false, false);
            repaint (knobCell (dragKnob).toNearestInt());
        }
        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragKnob >= 0) { proc.setLiveKnob (dragKnob, proc.getLiveKnob (dragKnob), false, true); dragKnob = -1; repaint(); }
            releaseHeld();
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const int k = knobAt (e.position);
            if (k >= 0 && ! ccPill (k).contains (e.position))
            {
                proc.setLiveKnob (k, km::LiveEngine::knobDefault (k), true, true);
                repaint();
            }
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const int k = knobAt (e.position);
            if (k < 0 || w.deltaY == 0.0f) return;
            using E = km::LiveEngine;
            float v = proc.getLiveKnob (k);
            if (k == E::stutterRate || k == E::rollRate || k == E::gateRate)
            {
                // the three lengths: one step at a time
                const int zone = juce::jlimit (0, 2, (int) (v * 3.0f));
                v = (juce::jlimit (0, 2, zone + (w.deltaY > 0 ? 1 : -1)) + 0.5f) / 3.0f;
            }
            else
                v = juce::jlimit (0.0f, 1.0f, v + (w.deltaY > 0 ? 0.05f : -0.05f));
            proc.setLiveKnob (k, v, true, true);
            repaint (knobCell (k).toNearestInt());
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            if (launchBounds().contains (e.position))
            {
                hoverPad = 99;
                if (setTooltipText) setTooltipText ("Plays the transition you're editing (its OUT part, the seam and its IN part) from the next bar line, "
                                                    "then hands back to your track. MIDI E2 or the \"Launch Transition\" parameter do the same.");
                return;
            }
            const int k = knobAt (e.position);
            if (k >= 0)
            {
                const int id = 100 + k + (ccPill (k).contains (e.position) ? 50 : 0);
                if (id != hoverPad && setTooltipText)
                {
                    hoverPad = id;
                    setTooltipText (id >= 150 ? juce::String ("Click, then turn a knob on your MIDI keyboard: that knob turns this one. Click again to stop. "
                                                              "Right-click to put it back to its Arturia knob or to forget it.")
                                              : juce::String (km::LiveEngine::knobHint (k)) + " (drag up / down, double-click to reset)");
                }
                return;
            }
            const int p = padAt (e.position);
            setTooltipFor (p);
        }

        std::function<void (const juce::String&)> setTooltipText;

    private:
        juce::Rectangle<float> padBounds (int i) const
        {
            const int col = i % km::LiveEngine::bankSize, row = i / km::LiveEngine::bankSize;
            const float w = (946.0f - 7.0f * 6.0f) / 8.0f, h = 60.0f;
            return { 8.0f + col * (w + 6.0f), 6.0f + row * (h + 6.0f), w, h };
        }
        juce::Rectangle<float> knobCell (int k) const
        {
            const auto p = padBounds (k);
            return { p.getX(), 140.0f, p.getWidth(), 66.0f };
        }
        juce::Rectangle<float> ccPill (int k) const
        {
            const auto c = knobCell (k);
            return { c.getX() + 50.0f, c.getBottom() - 21.0f, c.getWidth() - 52.0f, 18.0f };
        }
        juce::Rectangle<float> launchBounds() const { return { 8.0f, 212.0f, 946.0f, 30.0f }; }
        int padAt (juce::Point<float> p) const
        {
            for (int i = 0; i < km::LiveEngine::numPads; ++i)
                if (pads[(size_t) i].contains (p)) return i;
            return -1;
        }
        int knobAt (juce::Point<float> p) const
        {
            for (int k = 0; k < km::LiveEngine::numKnobs; ++k)
                if (knobCell (k).contains (p)) return k;
            return -1;
        }
        void paintKnob (juce::Graphics& g, int k)
        {
            const auto& sk = Skin::get();
            const auto cell = knobCell (k);
            const auto c = padColour (knobPad (k));
            const float v = proc.getLiveKnob (k);
            // the cell
            g.setColour (juce::Colour (0x59000000));
            g.fillRoundedRectangle (cell, 9.0f);
            g.setColour (c.withAlpha (0.55f));
            g.drawRoundedRectangle (cell.reduced (0.5f), 9.0f, 1.2f);
            // the knob
            const juce::Point<float> ctr (cell.getX() + 26.0f, cell.getY() + 33.0f);
            const float rad = 19.0f, a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
            const float av = a0 + (a1 - a0) * v;
            g.setColour (juce::Colour (0xff15121c));
            g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (ctr));
            juce::Path track, arc;
            track.addCentredArc (ctr.x, ctr.y, rad - 3.0f, rad - 3.0f, 0.0f, a0, a1, true);
            arc.addCentredArc (ctr.x, ctr.y, rad - 3.0f, rad - 3.0f, 0.0f, a0, av, true);
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (c.brighter (0.2f));
            g.strokePath (arc, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const juce::Point<float> tip (ctr.x + (rad - 8.0f) * std::sin (av), ctr.y - (rad - 8.0f) * std::cos (av));
            g.setColour (juce::Colours::white);
            g.drawLine ({ ctr, tip }, 2.5f);
            // its name, value and keyboard knob
            const float tx = cell.getX() + 50.0f, tw = cell.getWidth() - 52.0f;
            drawShadowText (g, km::LiveEngine::knobName (k), { tx, cell.getY() + 3.0f, tw, 18.0f }, sk.bold (14.0f),
                            juce::Justification::centredLeft, col::text, col::shadow);
            drawShadowText (g, km::LiveEngine::knobValueText (k, v), { tx, cell.getY() + 21.0f, tw, 20.0f }, sk.heavyItalic (17.0f),
                            juce::Justification::centredLeft, c.brighter (0.5f), col::shadow);
            const auto pill = ccPill (k);
            const bool learning = proc.getLiveKnobLearning() == k;
            const int cc = proc.getLiveKnobController (k);
            g.setColour (learning ? (((blink / 6) % 2 == 0) ? col::hotPink : col::hotPink.darker (0.6f)) : juce::Colour (0x8c000000));
            g.fillRoundedRectangle (pill, 9.0f);
            g.setColour (juce::Colours::white.withAlpha (0.92f));
            g.setFont (sk.bold (12.0f));
            g.drawText (learning ? juce::String ("TURN ONE") : (cc >= 0 ? "CC " + juce::String (cc) : juce::String ("LEARN")), pill, juce::Justification::centred);
        }
        void showControllerMenu (int k)
        {
            juce::PopupMenu m;
            const int def = km::LiveEngine::defaultController (k);
            m.addItem (1, "Learn: turn a knob on your keyboard");
            m.addItem (2, "Back to the Arturia knob (CC " + juce::String (def) + ")");
            m.addItem (3, "No keyboard knob");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this, k, def] (int r)
            {
                if (r == 1) proc.learnLiveKnob (k);
                if (r == 2) proc.setLiveKnobController (k, def);
                if (r == 3) proc.setLiveKnobController (k, -1);
                repaint();
            });
        }
        void setTooltipFor (int p)
        {
            if (p == hoverPad) return;
            hoverPad = p;
            if (setTooltipText) setTooltipText (p >= 0 ? juce::String (km::LiveEngine::padHint (p)) + "  (MIDI " + km::LiveEngine::noteName (p)
                                                         + (p < km::LiveEngine::bankSize ? ", pad bank A)" : ", pad bank B)")
                                                       : juce::String());
        }
        void timerCallback() override
        {
            bool changed = false;
            ++blink;
            if (proc.getLaunchState() != lastLaunch || proc.getLaunchState() == 1) { lastLaunch = proc.getLaunchState(); changed = true; }
            for (int i = 0; i < km::LiveEngine::numPads; ++i)
            {
                const float a = juce::jmax (proc.getLiveActivity (i), proc.isLivePadHeld (i) ? 1.0f : 0.0f);
                if (std::abs (a - shown[(size_t) i]) > 0.01f) { shown[(size_t) i] = a; changed = true; }
            }
            // the knobs follow the keyboard (and the learn pill blinks)
            for (int k = 0; k < km::LiveEngine::numKnobs; ++k)
            {
                const float v = proc.getLiveKnob (k);
                const int cc = proc.getLiveKnobController (k);
                if (std::abs (v - knobShown[(size_t) k]) > 1.0e-4f || cc != ccShown[(size_t) k]) { knobShown[(size_t) k] = v; ccShown[(size_t) k] = cc; changed = true; }
            }
            if (proc.getLiveKnobLearning() >= 0 || learnShown) { learnShown = proc.getLiveKnobLearning() >= 0; changed = true; }
            if (changed) repaint();
        }

        KoolaidProcessor& proc;
        std::array<juce::Rectangle<float>, km::LiveEngine::numPads> pads;
        std::array<float, km::LiveEngine::numPads> shown {};
        std::array<float, km::LiveEngine::numKnobs> knobShown {};
        std::array<int, km::LiveEngine::numKnobs> ccShown {};
        int pressed = -1, hoverPad = -2, blink = 0, lastLaunch = 0, dragKnob = -1;
        float dragStart = 0.0f;
        bool learnShown = false;
    };

    /** A LivePanel with a tooltip. */
    class LivePanelWithTip : public LivePanel, public juce::SettableTooltipClient
    {
    public:
        explicit LivePanelWithTip (KoolaidProcessor& p) : LivePanel (p)
        {
            setTooltipText = [this] (const juce::String& t) { setTooltip (t); };
            setTooltip ("Hold a pad while your DAW plays");
        }
    };

    /** MAIN MOVES / BUILD & DROP tabs in the panel's title bar. */
    class PageTab : public juce::Component
    {
    public:
        PageTab (juce::Rectangle<int> b, juce::String t) : text (std::move (t)) { setBounds (b); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        std::function<void()> onClick;
        void setActive (bool a) { if (a != active) { active = a; repaint(); } }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            if (active)
            {
                juce::ColourGradient grad (col::hotPink, r.getX(), 0, juce::Colour (0xffb13cff), r.getRight(), 0, false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
                g.setColour (juce::Colours::white.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
            }
            else
            {
                g.setColour (isMouseOver() ? col::lavender.withAlpha (0.35f) : col::lavender.withAlpha (0.18f));
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
                g.setColour (col::lavender.withAlpha (0.7f));
                g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
            }
            drawShadowText (g, text, r, Skin::get().heavyItalic (16.0f), juce::Justification::centred,
                            active ? juce::Colours::white : col::text,
                            active ? juce::Colour (0x8c000000) : col::shadow);
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override  { if (e.mouseWasClicked() && onClick) onClick(); }
        juce::String text;
        bool active = false;
    };

    enum class ValueKind { none, division, semitones };

    /** Scroll-wheel step for a length / rate box: note values, or seconds when the move is in seconds. */
    void stepLength (km::Move& m, float dy)
    {
        if (m.inSeconds && km::moveHasLength (m.type))
        {
            const auto& c = km::secondsChoices();
            int idx = 0;
            for (int i = 0; i < (int) c.size(); ++i) if (std::abs (c[(size_t) i] - m.seconds) < std::abs (c[(size_t) idx] - m.seconds)) idx = i;
            m.seconds = c[(size_t) juce::jlimit (0, (int) c.size() - 1, idx + (dy > 0 ? 1 : -1))];
        }
        else
            m.division = juce::jlimit (0, 8, m.division + (dy > 0 ? 1 : -1));
    }

    juce::String semiText (int s)     { return s > 0 ? "+" + juce::String (s) : (s < 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")) + juce::String (-s) : "0"); }
    const int semitoneChoices[] = { 24, 19, 12, 7, 5, 3, 2, 1, -1, -2, -3, -5, -7, -12, -19, -24 };
}

struct EffectCards::Card
{
    MoveType type;
    juce::Rectangle<int> bounds;
    std::unique_ptr<CardShade> shade;
    std::unique_ptr<SkinButton> title, power;
    std::unique_ptr<SkinKnob> knob, knob2;
    std::unique_ptr<SkinValueBox> value;
    ValueKind kind = ValueKind::none;
    std::unique_ptr<Meter> meter;
    std::vector<std::unique_ptr<ModeButton>> modes;
    // page 2
    int page = 0;
    std::unique_ptr<WideCard> wide;
    std::unique_ptr<ArtBox> artMode, artValue;

    std::vector<juce::Component*> components() const
    {
        std::vector<juce::Component*> v;
        for (juce::Component* c : { (juce::Component*) wide.get(), (juce::Component*) title.get(), (juce::Component*) knob.get(),
                                    (juce::Component*) knob2.get(), (juce::Component*) value.get(), (juce::Component*) meter.get(),
                                    (juce::Component*) artMode.get(), (juce::Component*) artValue.get(),
                                    (juce::Component*) shade.get(), (juce::Component*) power.get() })
            if (c != nullptr) v.push_back (c);
        for (auto& m : modes) v.push_back (m.get());
        return v;
    }
};

EffectCards::EffectCards (KoolaidProcessor& p, MoveStackView& s, juce::Component& parent) : proc (p), stack (s)
{
    struct Def
    {
        MoveType type;
        juce::Rectangle<int> card, power;
        juce::Point<float> k1, k2;
        juce::Rectangle<int> valueBox;
        ValueKind kind;
        juce::Rectangle<int> meter;
    };
    const juce::Point<float> none { -1.0f, -1.0f };
    const Def defs[] = {
        { MoveType::Reverse,   { 467, 630, 181, 109 }, { 617, 634, 25, 22 }, { 561, 682 }, none, { 566, 709, 62, 22 }, ValueKind::division, {} },
        { MoveType::Chops,     { 661, 630, 181, 109 }, { 809, 634, 25, 22 }, { 751, 687 }, none, { 756, 709, 64, 22 }, ValueKind::division, {} },
        { MoveType::Stutter,   { 852, 630, 183, 109 }, { 1001, 634, 25, 22 }, { 943, 687 }, none, { 949, 709, 66, 22 }, ValueKind::division, {} },
        { MoveType::Pitch,     { 1045, 630, 182, 109 }, { 1193, 634, 25, 22 }, { 1136, 681 }, none, { 1152, 709, 60, 22 }, ValueKind::semitones, {} },
        { MoveType::TapeStop,  { 1235, 630, 183, 109 }, { 1387, 634, 25, 22 }, { 1328, 681 }, none, { 1345, 709, 61, 22 }, ValueKind::division, {} },
        { MoveType::Filter,    { 467, 752, 181, 109 }, { 616, 758, 25, 22 }, { 526, 811 }, { 597, 808 }, {}, ValueKind::none, {} },
        { MoveType::DrumMoves, { 659, 752, 192, 109 }, { 820, 758, 25, 22 }, none, none, {}, ValueKind::none, {} },
        { MoveType::Bass808,   { 861, 752, 176, 109 }, { 1009, 758, 25, 22 }, { 930, 807 }, none, {}, ValueKind::none, { 965, 803, 47, 28 } },
        { MoveType::Hats,      { 1045, 752, 182, 109 }, { 1198, 758, 25, 22 }, { 1121, 808 }, none, {}, ValueKind::none, { 1156, 803, 46, 28 } },
        { MoveType::Atmos,     { 1237, 752, 181, 109 }, { 1390, 758, 25, 22 }, { 1300, 808 }, { 1371, 808 }, {}, ValueKind::none, {} },
    };

    for (auto& d : defs)
    {
        auto c = std::make_unique<Card>();
        auto* card = c.get();
        c->type = d.type;
        c->bounds = d.card;
        c->kind = d.kind;

        c->title = std::make_unique<SkinButton> (juce::Rectangle<int> (d.card.getX() + 6, d.card.getY() + 4, d.power.getX() - d.card.getX() - 10, 28), 6.0f);
        c->title->onClick = [this, card] { showTitleMenu (*card); };
        c->title->setTooltip (juce::String (km::cardTitle (d.type)) + ": click for variations, add/remove from the stack");
        parent.addAndMakeVisible (*c->title);

        const bool sensCard = d.type == MoveType::Bass808 || d.type == MoveType::Hats;
        auto setupKnob = [&] (std::unique_ptr<SkinKnob>& k, juce::Point<float> pos, int which)
        {
            if (pos.x < 0) return;
            k = std::make_unique<SkinKnob> (pos);
            k->onBubble = [this] (SkinKnob& kn, const juce::String& t, bool show) { if (onBubble) onBubble (kn, t, show); };
            if (sensCard)
            {
                k->setDefault (0.55f);
                k->valueText = [] (float v) { return "SENS " + juce::String (juce::roundToInt (v * 100)) + "%"; };
                k->onChange = [this, card] (float v)
                {
                    auto& m = proc.getModel();
                    (card->type == MoveType::Bass808 ? m.sens808 : m.sensHats) = v;
                    if (onEdited) onEdited();
                };
                k->setTooltip ("Detection sensitivity: how easily " + juce::String (d.type == MoveType::Bass808 ? "808s / kicks" : "hi-hats")
                               + " are found in your audio. The meter shows what was found.");
            }
            else
            {
                const auto def = km::defaultMove (d.type);
                k->setDefault (which == 0 ? def.knob : def.knob2);
                k->valueText = [this, card, which] (float) { return km::knobName (card->type, which).toUpperCase() + " " + km::knobValueText (target (card->type), which); };
                k->onChange = [this, card, which] (float v)
                {
                    auto& m = target (card->type);
                    (which == 0 ? m.knob : m.knob2) = v;
                    if (onEdited) onEdited();
                    if (onStackChanged) onStackChanged();
                };
                k->setTooltip (juce::String (km::cardTitle (d.type)) + " " + km::knobName (d.type, which).toUpperCase() + " (drag, double-click to reset)");
            }
            parent.addAndMakeVisible (*k);
        };
        setupKnob (c->knob, d.k1, 0);
        setupKnob (c->knob2, d.k2, 1);

        if (! d.valueBox.isEmpty())
        {
            const auto b = d.valueBox;
            c->value = std::make_unique<SkinValueBox> (b, juce::Rectangle<int> (b.getX() + 3, b.getY() + 3, b.getWidth() - 23, b.getHeight() - 6), 18.0f);
            c->value->setFont (Skin::get().wideBold (16.5f));
            c->value->setFixedDarkStyle();
            c->value->onClick = [this, card] { showValueMenu (*card); };
            c->value->onWheel = [this, card] (float dy)
            {
                auto& m = target (card->type);
                if (card->kind == ValueKind::division)
                    stepLength (m, dy);
                else
                {
                    int idx = 0;
                    for (int i = 0; i < 16; ++i) if (semitoneChoices[i] == m.semitones) idx = i;
                    m.semitones = semitoneChoices[juce::jlimit (0, 15, idx + (dy > 0 ? -1 : 1))];
                }
                if (onEdited) onEdited();
                if (onStackChanged) onStackChanged();
                refresh();
            };
            c->value->setMouseCursor (juce::MouseCursor::PointingHandCursor);
            c->value->setTooltip (d.kind == ValueKind::semitones ? "Pitch target in semitones" : "Length / rate");
            parent.addAndMakeVisible (*c->value);
        }

        if (! d.meter.isEmpty())
        {
            c->meter = std::make_unique<Meter> (d.meter);
            parent.addAndMakeVisible (*c->meter);
        }

        if (d.type == MoveType::DrumMoves)
        {
            const juce::Rectangle<int> r[] = { { 667, 810, 53, 28 }, { 729, 810, 53, 28 }, { 791, 810, 52, 28 } };
            const char* names[] = { "FILL", "GATE", "ROLL" };
            const char* tips[] = { "Snare fill: your snare in 1/4 > 1/8 > 1/16 > 1/32 into the drop",
                                   "Gate the build to the drum hits found in your audio",
                                   "Snare roll: steady 1/16s with a crescendo and rising pitch" };
            for (int i = 0; i < 3; ++i)
            {
                auto mb = std::make_unique<ModeButton> (r[i], names[i]);
                mb->setHelpText (tips[i]);
                mb->onClick = [this, i]
                {
                    auto& m = target (MoveType::DrumMoves);
                    m.mode = i;
                    if (! hasInstance (MoveType::DrumMoves)) togglePower (MoveType::DrumMoves);
                    if (onEdited) onEdited();
                    if (onStackChanged) onStackChanged();
                    refresh();
                };
                parent.addAndMakeVisible (*mb);
                c->modes.push_back (std::move (mb));
            }
        }

        c->shade = std::make_unique<CardShade> (d.card);
        parent.addAndMakeVisible (*c->shade);

        c->power = std::make_unique<SkinButton> (d.power, 5.0f);
        c->power->onClick = [this, card] { togglePower (card->type); };
        c->power->setTooltip ("Turn " + juce::String (km::typeName (d.type)) + " on/off (adds it to the stack if it isn't there)");
        parent.addAndMakeVisible (*c->power);

        cards.push_back (std::move (c));
    }

    //---------------------------------------------------------------------- page 2
    auto panel = std::make_unique<PagePanel>();
    parent.addChildComponent (*panel);
    page2Panel = std::move (panel);

    struct WideDef { MoveType type; juce::Rectangle<int> card; float hue; const char* knob; const char* value; const char* tip; };
    const WideDef wides[] = {
        { MoveType::Riser,    { 466, 630, 306, 109 }, 0.43f, "LEVEL", "LENGTH", "White-noise riser / uplifter sweeping up into the drop" },
        { MoveType::RevCrash, { 790, 630, 306, 109 }, 0.12f, "LEVEL", "LENGTH", "A crash cymbal played backwards, swelling into the downbeat" },
        { MoveType::Pump,     { 1114, 630, 306, 109 }, 0.90f, "DEPTH", "RATE",  "Sidechain pump: ducks the build in time with the beat" },
        { MoveType::Gap,      { 466, 752, 306, 109 }, 0.63f, "DEPTH", "LENGTH", "The breath before the drop: silence or a filter right before it hits" },
        { MoveType::Impact,   { 790, 752, 306, 109 }, 0.03f, "LEVEL", "TAIL",  "Hit + crash on the drop's downbeat (plays after the drop)" },
        { MoveType::Boom,     { 1114, 752, 306, 109 }, 0.79f, "LEVEL", "LENGTH", "Sub boom on the drop's downbeat (plays after the drop)" },
        // page 3: fx moves
        { MoveType::DelayThrow, { 466, 630, 306, 109 }, 0.50f, "FEEDBACK", "TIME", "Tempo-synced echoes: throw the last beat into the delay, or build the echoes up" },
        { MoveType::Bitcrush, { 790, 630, 306, 109 }, 0.27f, "CRUSH", "LENGTH", "Crushes the bits / sample rate more and more into the drop" },
        { MoveType::Phaser,   { 1114, 630, 306, 109 }, 0.86f, "DEPTH", "LENGTH", "Barber-pole: a phaser that rises forever, speeding up into the drop (or a phaser / flanger sweep)" },
        { MoveType::Width,    { 466, 752, 306, 109 }, 0.62f, "AMOUNT", "LENGTH", "Squeezes the build to mono so the drop hits full width (or widens it)" },
        { MoveType::Scratch,  { 790, 752, 306, 109 }, 0.04f, "SPEED", "LENGTH", "Vinyl: baby scratches, a DJ rewind, or a turntable brake into the drop" },
        { MoveType::PreVerb,  { 1114, 752, 306, 109 }, 0.15f, "LEVEL", "LENGTH", "The drop's own downbeat, reverb-swelled in reverse so it rises into the drop" },
        // page 4: transition moves (narrow cards, four across)
        { MoveType::Downlifter,    { 466, 630, 229, 109 }, 0.55f, "LEVEL", "LENGTH", "Falling noise and / or a sub dropping in pitch, right after the seam (the opposite of a riser)" },
        { MoveType::FilterHandoff, { 707, 630, 229, 109 }, 0.33f, "DEPTH", "LENGTH", "The old section's low-pass closes before the seam while the new one opens up from a high-pass after it" },
        { MoveType::BassSwap,      { 948, 630, 229, 109 }, 0.95f, "X-OVER", "LENGTH", "Clean low-end handoff: the old bass fades out before the seam and / or the new bass lands a beat late" },
        { MoveType::EchoOut,       { 1189, 630, 229, 109 }, 0.47f, "FEEDBACK", "TIME", "The music stops a beat before the seam and its last beat echoes on into the new section" },
        { MoveType::ReverseIn,     { 466, 752, 229, 109 }, 0.20f, "LEVEL", "LENGTH", "The new section's first beat, played backwards, sucking into the seam" },
        { MoveType::DrumFill,      { 707, 752, 229, 109 }, 0.08f, "LEVEL", "LENGTH", "A drum fill made from your own detected drums: snare run, kick run, trap fill or tom fill" },
        { MoveType::HalfTime,      { 948, 752, 229, 109 }, 0.70f, "MIX", "LENGTH", "Half-time or double-time feel right before the seam (same pitch), or a tape slow-down" },
        { MoveType::StopTime,      { 1189, 752, 229, 109 }, 0.00f, "DEPTH", "LENGTH", "Everything cuts except one part (the lows, the top, the vocal or the drum hits) right before the seam" },
        // pro fx page
        { MoveType::VocalThrow, { 466, 630, 306, 109 }, 0.78f, "AMOUNT", "LENGTH", "The vocal's last word thrown into echoes and / or a big plate that ring on over the drop (the beat stays as it is)" },
        { MoveType::VocalChop,  { 790, 630, 306, 109 }, 0.84f, "LEVEL", "LENGTH", "The vocal's last word chopped up and stuttered into the drop: faster and faster, climbing the key, or glitched" },
        { MoveType::Radio,      { 1114, 630, 306, 109 }, 0.10f, "AMOUNT", "LENGTH", "The music squeezed into a small radio, a telephone or a megaphone, then full and huge again on the drop" },
        { MoveType::Freeze,     { 466, 752, 306, 109 }, 0.55f, "MIX", "LENGTH", "One moment of the music held and stretched (no rhythm) right up to the drop: steady, swelling, or fading away" },
        { MoveType::Drive,      { 790, 752, 306, 109 }, 0.05f, "DRIVE", "LENGTH", "Warm saturation that grows through the build (tape, tube or overdrive) and cuts clean on the drop" },
        { MoveType::Resonator,  { 1114, 752, 306, 109 }, 0.68f, "LEVEL", "LENGTH", "A metallic ringing tuned to your song's key, swelling into the drop and ringing on for a moment after it" },
    };
    for (auto& d : wides)
    {
        auto c = std::make_unique<Card>();
        auto* card = c.get();
        c->type = d.type;
        c->bounds = d.card;
        c->kind = ValueKind::division;
        c->page = km::cardPage (d.type);
        const auto x = d.card.getX(), y = d.card.getY(), w = d.card.getWidth();

        c->wide = std::make_unique<WideCard> (d.card, d.type, d.hue, d.knob, d.value);
        parent.addChildComponent (*c->wide);

        c->title = std::make_unique<SkinButton> (juce::Rectangle<int> (x + 6, y + 4, w - 44, 30), 6.0f);
        c->title->onClick = [this, card] { showTitleMenu (*card); };
        c->title->setTooltip (juce::String (d.tip) + " - click for variations");
        parent.addChildComponent (*c->title);

        const bool compact = w < 260;
        c->knob = std::make_unique<SkinKnob> (juce::Point<float> ((float) x + (compact ? 50.0f : 62.0f), (float) y + 66.0f));
        c->knob->setTint (c->wide->faceTint());
        c->knob->setDefault (km::defaultMove (d.type).knob);
        c->knob->onBubble = [this] (SkinKnob& kn, const juce::String& t, bool show) { if (onBubble) onBubble (kn, t, show); };
        c->knob->valueText = [this, card] (float) { return km::knobName (card->type, 0).toUpperCase() + " " + km::knobValueText (target (card->type), 0); };
        c->knob->onChange = [this, card] (float v)
        {
            target (card->type).knob = v;
            if (onEdited) onEdited();
            if (onStackChanged) onStackChanged();
        };
        c->knob->setTooltip (juce::String (d.tip) + " (drag, double-click to reset)");
        parent.addChildComponent (*c->knob);

        c->artMode = std::make_unique<ArtBox> (compact ? juce::Rectangle<int> (x + 98, y + 43, 124, 24) : juce::Rectangle<int> (x + 176, y + 43, 122, 24));
        c->artMode->onClick = [this, card] { showTitleMenu (*card); };
        c->artMode->onWheel = [this, card] (float dy)
        {
            auto& m = target (card->type);
            m.mode = juce::jlimit (0, km::modeNames (card->type).size() - 1, m.mode + (dy > 0 ? -1 : 1));
            if (onEdited) onEdited();
            if (onStackChanged) onStackChanged();
            refresh();
        };
        c->artMode->setTooltip ("Variation");
        parent.addChildComponent (*c->artMode);

        c->artValue = std::make_unique<ArtBox> (compact ? juce::Rectangle<int> (x + 98, y + 75, 124, 24) : juce::Rectangle<int> (x + 176, y + 75, 122, 24));
        c->artValue->onClick = [this, card] { showValueMenu (*card, card->artValue.get()); };
        c->artValue->onWheel = [this, card] (float dy)
        {
            auto& m = target (card->type);
            stepLength (m, dy);
            if (onEdited) onEdited();
            if (onStackChanged) onStackChanged();
            refresh();
        };
        c->artValue->setTooltip (compact ? juce::String (d.value).substring (0, 1) + juce::String (d.value).substring (1).toLowerCase()
                                         : juce::String (d.value).toLowerCase().replaceFirstOccurrenceOf ("l", "L"));
        parent.addChildComponent (*c->artValue);

        c->shade = std::make_unique<CardShade> (d.card);
        parent.addChildComponent (*c->shade);

        c->power = std::make_unique<SkinButton> (juce::Rectangle<int> (x + w - 28, y + 6, 25, 22), 5.0f);
        c->power->setArtSource ({ 1390, 758, 25, 22 });
        c->power->onClick = [this, card] { togglePower (card->type); };
        c->power->setTooltip ("Turn " + juce::String (km::typeName (d.type)) + " on/off (adds it to the stack if it isn't there)");
        parent.addChildComponent (*c->power);

        cards.push_back (std::move (c));
    }

    // LIVE PADS page
    {
        auto lp = std::make_unique<LivePanelWithTip> (proc);
        parent.addChildComponent (*lp);
        livePanel = std::move (lp);
    }

    const std::pair<juce::Rectangle<int>, const char*> tabDefs[] = {
        { { 848, 589, 100, 23 }, "MAIN MOVES" }, { { 952, 589, 108, 23 }, "BUILD & DROP" }, { { 1064, 589, 82, 23 }, "FX MOVES" },
        { { 1150, 589, 102, 23 }, "TRANSITION" }, { { 1256, 589, 72, 23 }, "PRO FX" }, { { 1332, 589, 88, 23 }, "LIVE PADS" } };
    for (int i = 0; i < 6; ++i)
    {
        auto t = std::make_unique<PageTab> (tabDefs[i].first, tabDefs[i].second);
        t->onClick = [this, i] { setPage (tabPage[i]); };
        parent.addAndMakeVisible (*t);
        tabs.push_back (std::move (t));
    }

    setPage (0);
    refresh();
}

void EffectCards::setPage (int p)
{
    page = juce::jlimit (0, 5, p);
    page2Panel->setVisible (page >= 1);
    if (page >= 1) page2Panel->toFront (false);
    livePanel->setVisible (page == 4);
    if (page == 4) livePanel->toFront (false);
    for (auto& c : cards)
        for (auto* comp : c->components())
        {
            comp->setVisible (c->page == page);
            if (c->page == page && page >= 1) comp->toFront (false);
        }
    for (size_t i = 0; i < tabs.size(); ++i)
        static_cast<PageTab*> (tabs[i].get())->setActive (tabPage[i] == page);
    if (onPageChanged) onPageChanged();
}

void EffectCards::followSelection()
{
    const int sel = stack.selectedIndex();
    const auto& moves = proc.getModel().moves;
    if (sel >= 0 && sel < (int) moves.size())
    {
        const int want = km::cardPage (moves[(size_t) sel].type);
        if (want != page && page != 4) setPage (want);   // the LIVE PADS page stays put while you perform
    }
    refresh();
}

EffectCards::~EffectCards() = default;

bool EffectCards::hasInstance (MoveType t) const
{
    for (auto& m : proc.getModel().moves)
        if (m.type == t) return true;
    return false;
}

bool EffectCards::anyEnabled (MoveType t) const
{
    for (auto& m : proc.getModel().moves)
        if (m.type == t && m.enabled) return true;
    return false;
}

km::Move& EffectCards::target (MoveType t)
{
    auto& model = proc.getModel();
    const int sel = stack.selectedIndex();
    if (sel >= 0 && model.moves[(size_t) sel].type == t)
        return model.moves[(size_t) sel];
    for (auto& m : model.moves)
        if (m.type == t) return m;
    return model.templates[(size_t) t];
}

void EffectCards::selectType (MoveType t)
{
    const int sel = stack.selectedIndex();
    auto& moves = proc.getModel().moves;
    if (sel >= 0 && moves[(size_t) sel].type == t) return;
    for (auto& m : moves)
        if (m.type == t) { stack.select (m.uid); return; }
}

km::MoveType EffectCards::cardTypeAt (juce::Point<int> p) const
{
    for (auto& c : cards)
        if (c->page == page && c->bounds.contains (p))
            return c->type;
    return MoveType::NumTypes;
}

int EffectCards::ensureInStack (MoveType t)
{
    if (! hasInstance (t))
        togglePower (t);
    else
        selectType (t);
    return target (t).uid;
}

void EffectCards::togglePower (MoveType t)
{
    auto& model = proc.getModel();
    if (hasInstance (t))
    {
        auto& m = target (t);
        m.enabled = ! m.enabled;
        selectType (t);
    }
    else
    {
        auto m = model.templates[(size_t) t];
        m.enabled = true;
        m.uid = 0;
        m.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt (1 << 30);
        auto pos = model.moves.begin();
        while (pos != model.moves.end() && km::canonicalOrder (pos->type) <= km::canonicalOrder (t)) ++pos;
        model.moves.insert (pos, m);
        proc.modelChanged (true);   // assigns the uid
        selectType (t);
    }
    if (onEdited) onEdited();
    if (onStackChanged) onStackChanged();
    refresh();
}

void EffectCards::showTitleMenu (Card& card)
{
    selectType (card.type);
    const auto t = card.type;
    auto& m = target (t);
    juce::PopupMenu menu;
    menu.addSectionHeader (km::cardTitle (t));
    const auto modes = km::modeNames (t);
    for (int i = 0; i < modes.size(); ++i)
        menu.addItem (100 + i, modes[i], true, m.mode == i);
    menu.addSeparator();
    if (km::moveTakesSample (t))
    {
        const bool has = m.hasSample() && hasInstance (t);
        menu.addItem (5, has ? "Your Sample: " + m.sampleName + " (Change...)" : "Use Your Own Sample... (or drop a file here)", true, has);
        menu.addItem (6, "Built-In Sound", has);
        menu.addSeparator();
    }
    if (km::moveHasPattern (t))
    {
        menu.addItem (3, "Step Pattern - Draw It...", true, m.patternOn && hasInstance (t));
        menu.addItem (4, "Built-In Rhythm (No Pattern)", m.patternOn && hasInstance (t));
        menu.addSeparator();
    }
    if (hasInstance (t))
    {
        menu.addItem (1, "Add Another " + juce::String (km::typeName (t)));
        menu.addItem (2, "Remove From Stack");
    }
    else
        menu.addItem (1, "Add To Stack");

    menu.showMenuAsync (menuOptionsFor (card.title.get()), [this, t] (int r)
    {
        if (r == 0) return;
        auto& model = proc.getModel();
        if (r >= 100)
        {
            if (hasInstance (t) && target (t).hasSample()) proc.clearMoveSample (target (t).uid);   // a built-in type replaces your sample
            target (t).mode = r - 100;
            if (! hasInstance (t)) { togglePower (t); return; }
        }
        else if (r == 5)
        {
            if (onLoadSample) onLoadSample (ensureInStack (t));
            return;
        }
        else if (r == 6)
        {
            if (hasInstance (t)) proc.clearMoveSample (target (t).uid);
            if (onStackChanged) onStackChanged();
            refresh();
            return;
        }
        else if (r == 3 || r == 4)
        {
            if (! hasInstance (t)) togglePower (t);          // a pattern needs a move in the stack
            auto& mv = target (t);
            mv.patternOn = r == 3;
            proc.modelChanged (true);
            if (onStackChanged) onStackChanged();
            if (r == 3 && onEditPattern) onEditPattern (mv.uid);
            refresh();
            return;
        }
        else if (r == 1)
        {
            auto m = hasInstance (t) ? target (t) : model.templates[(size_t) t];
            m.uid = 0; m.enabled = true;
            auto pos = model.moves.begin();
            while (pos != model.moves.end() && km::canonicalOrder (pos->type) <= km::canonicalOrder (t)) ++pos;
            model.moves.insert (pos, m);
            proc.modelChanged (true);
        }
        else if (r == 2)
        {
            const int sel = stack.selectedIndex();
            if (sel >= 0 && model.moves[(size_t) sel].type == t)
                model.moves.erase (model.moves.begin() + sel);
            else
                for (auto it = model.moves.begin(); it != model.moves.end(); ++it)
                    if (it->type == t) { model.moves.erase (it); break; }
        }
        if (onEdited) onEdited();
        if (onStackChanged) onStackChanged();
        refresh();
    });
}

void EffectCards::showValueMenu (Card& card, juce::Component* anchor)
{
    selectType (card.type);
    auto& m = target (card.type);
    juce::PopupMenu menu;
    if (card.kind == ValueKind::division)
    {
        const auto ty = card.type;
        menu.addSectionHeader (ty == MoveType::DelayThrow ? "ECHO TIME"
                               : (ty == MoveType::Chops || ty == MoveType::Stutter || ty == MoveType::Pump ? "RATE" : "LENGTH"));
        const bool secs = m.inSeconds && km::moveHasLength (ty);
        for (int i = 0; i < (int) km::divisions().size(); ++i)
            menu.addItem (1 + i, km::divisions()[(size_t) i].longLabel, true, ! secs && m.division == i);
        if (km::moveHasLength (ty))
        {
            // tempo-free: the same length whatever the tempo (handy for intros and FX)
            menu.addSectionHeader ("SECONDS");
            const auto& c = km::secondsChoices();
            for (int i = 0; i < (int) c.size(); ++i)
            {
                const float v = c[(size_t) i];
                menu.addItem (500 + i, juce::String (v, v < 1.0f ? 2 : (v == std::floor (v) ? 0 : 1)) + " sec", true,
                              secs && std::abs (m.seconds - v) < 1.0e-3f);
            }
        }
    }
    else
    {
        menu.addSectionHeader ("SEMITONES");
        for (int i = 0; i < 16; ++i)
            menu.addItem (1000 + semitoneChoices[i] + 100, semiText (semitoneChoices[i]) + " st", true, m.semitones == semitoneChoices[i]);
    }
    const auto t = card.type;
    menu.showMenuAsync (menuOptionsFor (anchor != nullptr ? anchor : card.value.get()), [this, t] (int r)
    {
        if (r == 0) return;
        auto& mv = target (t);
        if (r >= 1000) mv.semitones = r - 1100;
        else if (r >= 500)
        {
            mv.inSeconds = true;
            mv.seconds = km::secondsChoices()[(size_t) juce::jlimit (0, (int) km::secondsChoices().size() - 1, r - 500)];
            mv.customRegion = false;
        }
        else
        {
            mv.inSeconds = false;
            mv.division = r - 1;
            // a new length means "use my natural spot" again (a new rate / echo time doesn't)
            if (t != MoveType::Chops && t != MoveType::Stutter && t != MoveType::Pump && t != MoveType::DelayThrow)
                mv.customRegion = false;
        }
        if (onEdited) onEdited();
        if (onStackChanged) onStackChanged();
        refresh();
    });
}

void EffectCards::refresh()
{
    const auto analysis = proc.getAnalysis();
    for (auto& c : cards)
    {
        const bool on = anyEnabled (c->type);
        c->power->setLit (on);
        c->shade->setOn (on);
        auto& m = target (c->type);

        if (c->type == MoveType::Bass808 || c->type == MoveType::Hats)
        {
            auto& model = proc.getModel();
            if (c->knob && ! c->knob->isDragging())
                c->knob->setValue (c->type == MoveType::Bass808 ? model.sens808 : model.sensHats);
            if (c->meter)
            {
                float level = 0.0f;
                if (analysis != nullptr)
                    level = c->type == MoveType::Bass808 ? analysis->bass.confidence : analysis->hats.confidence;
                c->meter->setLevel (level);
            }
        }
        else
        {
            if (c->knob && ! c->knob->isDragging())  c->knob->setValue (m.knob);
            if (c->knob2 && ! c->knob2->isDragging()) c->knob2->setValue (m.knob2);
        }
        if (c->value)
            c->value->setText (c->kind == ValueKind::semitones ? semiText (m.semitones) : km::moveLengthText (m, false));
        if (c->artValue)
            c->artValue->setText (m.inSeconds && km::moveHasLength (m.type) ? km::moveLengthText (m, false)
                                                                            : juce::String (km::divisions()[(size_t) juce::jlimit (0, 8, m.division)].longLabel).toUpperCase());
        if (c->artMode)
        {
            const auto names = km::modeNames (c->type);
            c->artMode->setText (m.hasSample() && hasInstance (c->type) ? juce::String (juce::CharPointer_UTF8 ("\xe2\x98\x85 ")) + m.sampleName.toUpperCase()
                                                                        : names[juce::jlimit (0, names.size() - 1, m.mode)].toUpperCase());
        }
        if (c->page >= 1 && c->knob && ! c->knob->isDragging())
            c->knob->setValue (m.knob);
        for (size_t i = 0; i < c->modes.size(); ++i)
            c->modes[i]->setOn ((int) i == m.mode);

        const auto modes = km::modeNames (c->type);
        c->title->setTooltip (juce::String (km::cardTitle (c->type)) + " - " + modes[juce::jlimit (0, modes.size() - 1, m.mode)]
                              + " (click for variations)");
    }
}
