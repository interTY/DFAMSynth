#pragma once

#include <JuceHeader.h>

// Visual language for DFAM Synth: dark instrument panel, cream legends,
// one warm amber accent for "value", a cool cyan for modulation.
namespace Theme
{
    const juce::Colour bg        { 0xff0d0e11 };
    const juce::Colour panel     { 0xff16181d };
    const juce::Colour panelHi   { 0xff1c1f25 };
    const juce::Colour edge      { 0xff262a32 };
    const juce::Colour well      { 0xff101216 };   // recessed areas (tracks, cells)
    const juce::Colour track     { 0xff2a2e37 };
    const juce::Colour text      { 0xffece5d6 };   // cream
    const juce::Colour textDim   { 0xff8d919c };
    const juce::Colour textFaint { 0xff565a64 };
    const juce::Colour accent    { 0xffff8c42 };   // amber
    const juce::Colour accentHi  { 0xffffb27a };
    const juce::Colour cool      { 0xff5ec8e5 };   // modulation
    const juce::Colour go        { 0xff7bd88f };   // run

    // One colour per free sequencer lane (marks on the knobs they modulate)
    inline juce::Colour laneColour (int lane)
    {
        static const juce::Colour c[] = { juce::Colour (0xffff6b8b), juce::Colour (0xffb48cff), juce::Colour (0xff7bd88f),
                                          juce::Colour (0xffffd166), juce::Colour (0xff5ec8e5) };
        return c[(lane % 5 + 5) % 5];
    }

    inline juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    // Icons for the random buttons: a die, plus what it rolls (drum = beat,
    // note = groove, step row = rhythm, knob = kit)
    inline void drawDie (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        r = r.withSizeKeepingCentre (std::min (r.getWidth(), r.getHeight()), std::min (r.getWidth(), r.getHeight()));
        g.setColour (c);
        g.drawRoundedRectangle (r.reduced (0.75f), r.getWidth() * 0.22f, 1.4f);
        const float d = std::max (2.2f, r.getWidth() * 0.2f), q = r.getWidth() * 0.26f;
        const auto ctr = r.getCentre();
        for (auto o : { juce::Point<float> (-q, -q), juce::Point<float> (q, -q), juce::Point<float> (0, 0),
                        juce::Point<float> (-q, q), juce::Point<float> (q, q) })
            g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (ctr + o));
    }

    inline void drawIcon (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> r, juce::Colour c)
    {
        if (name == "dice")
        {
            drawDie (g, r.withSizeKeepingCentre (std::min (r.getHeight(), 16.0f), std::min (r.getHeight(), 16.0f)), c);
            return;
        }
        const float s = std::min (r.getHeight(), 17.0f);
        auto both = r.withSizeKeepingCentre (2.0f * s + 4.0f, s);
        drawDie (g, both.removeFromLeft (s).reduced (0.5f), c.withAlpha (0.85f));
        both.removeFromLeft (4.0f);
        auto a = both;
        g.setColour (c);
        if (name == "beat")   // drum, side view
        {
            auto body = a.reduced (1.0f, 2.5f);
            const float eh = body.getHeight() * 0.36f;
            g.drawEllipse (body.withHeight (eh), 1.3f);
            g.drawLine (body.getX(), body.getY() + eh * 0.5f, body.getX(), body.getBottom() - eh * 0.5f, 1.3f);
            g.drawLine (body.getRight(), body.getY() + eh * 0.5f, body.getRight(), body.getBottom() - eh * 0.5f, 1.3f);
            juce::Path bottom;
            bottom.addCentredArc (body.getCentreX(), body.getBottom() - eh * 0.5f, body.getWidth() * 0.5f, eh * 0.5f, 0.0f,
                                  juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi * 3.0f, true);
            g.strokePath (bottom, juce::PathStrokeType (1.3f));
        }
        else if (name == "groove")   // eighth note
        {
            const float hw = a.getWidth() * 0.42f, hh = a.getHeight() * 0.3f;
            const auto head = juce::Rectangle<float> (hw, hh).withBottomY (a.getBottom()).withX (a.getX() + 1.0f);
            g.fillEllipse (head);
            const float sx = head.getRight() - 0.8f;
            g.drawLine (sx, head.getCentreY(), sx, a.getY() + 0.5f, 1.4f);
            juce::Path flag;
            flag.startNewSubPath (sx, a.getY() + 0.5f);
            flag.quadraticTo (sx + a.getWidth() * 0.45f, a.getY() + a.getHeight() * 0.3f, sx + a.getWidth() * 0.3f, a.getY() + a.getHeight() * 0.6f);
            g.strokePath (flag, juce::PathStrokeType (1.4f));
        }
        else if (name == "rhythm")   // a step row: hits and rests
        {
            const float cell = (a.getWidth() + 2.0f) / 3.0f;
            const bool on[] = { true, false, true };
            for (int i = 0; i < 3; ++i)
            {
                auto b = juce::Rectangle<float> (cell - 1.6f, a.getHeight() * 0.62f).withCentre ({ a.getX() - 1.0f + cell * (i + 0.5f), a.getCentreY() });
                if (on[i]) g.fillRoundedRectangle (b, 1.0f);
                else       g.drawRoundedRectangle (b.reduced (0.5f), 1.0f, 1.0f);
            }
        }
        else if (name == "kit")   // a knob: the sound
        {
            auto k = a.withSizeKeepingCentre (a.getHeight() - 2.0f, a.getHeight() - 2.0f);
            g.drawEllipse (k, 1.4f);
            const float ang = -2.3f;   // pointer at about 8 o'clock -> 1 o'clock
            const auto ctr = k.getCentre();
            g.drawLine (ctr.x, ctr.y, ctr.x + std::sin (ang + 3.0f) * k.getWidth() * 0.4f, ctr.y - std::cos (ang + 3.0f) * k.getWidth() * 0.4f, 1.6f);
        }
    }

    // Small caps legend with a little tracking
    inline juce::Font legend (float size = 10.5f)
    {
        return juce::Font (juce::FontOptions (size, juce::Font::bold).withKerningFactor (0.08f));
    }
}

class DfamLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DfamLookAndFeel()
    {
        using namespace Theme;
        setColour (juce::ResizableWindow::backgroundColourId, bg);

        setColour (juce::ComboBox::backgroundColourId, well);
        setColour (juce::ComboBox::outlineColourId, edge);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, textDim);

        setColour (juce::PopupMenu::backgroundColourId, panelHi);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.85f));
        setColour (juce::PopupMenu::highlightedTextColourId, bg);
        setColour (juce::PopupMenu::headerTextColourId, textDim);

        setColour (juce::TextButton::buttonColourId, panelHi);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, bg);

        setColour (juce::Label::textColourId, text);
        setColour (juce::TooltipWindow::backgroundColourId, panelHi);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, edge);

        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, edge);
        setColour (juce::TextEditor::backgroundColourId, well);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, edge);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
        setColour (juce::CaretComponent::caretColourId, accent);

        setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffcdc6b6));
        setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff0a0b0d));
        setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff6d6a62));
        setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, accent);
        setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.35f));
        setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.4f));
        setColour (juce::MidiKeyboardComponent::textLabelColourId, juce::Colour (0xff6d6a62));
        setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, panelHi);
        setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, textDim);
    }

    // ---------- Knobs ----------
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        using namespace Theme;
        auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat();
        const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto c = bounds.getCentre();
        const float r = size * 0.5f - 2.0f;
        const float arcW = juce::jmax (2.5f, size * 0.065f);
        const bool hot = s.isMouseOverOrDragging();
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float r0 = r - arcW * 0.5f;

        // Track
        juce::Path trackArc;
        trackArc.addCentredArc (c.x, c.y, r0, r0, 0.0f, startAngle, endAngle, true);
        g.setColour (track);
        g.strokePath (trackArc, { arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });

        // Value arc (from the centre for bipolar params)
        const float fromAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        if (std::abs (angle - fromAngle) > 0.01f)
        {
            juce::Path valueArc;
            valueArc.addCentredArc (c.x, c.y, r0, r0, 0.0f, juce::jmin (fromAngle, angle), juce::jmax (fromAngle, angle), true);
            auto col = hot ? accentHi : accent;
            if (hot)
            {
                g.setColour (col.withAlpha (0.18f));
                g.strokePath (valueArc, { arcW * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
            }
            g.setColour (col);
            g.strokePath (valueArc, { arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        }

        // Cap
        const float capR = r - arcW - juce::jmax (3.0f, size * 0.07f);
        auto cap = juce::Rectangle<float> (capR * 2, capR * 2).withCentre (c);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (cap.translated (0, 2.0f).expanded (1.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff353943), c.x, cap.getY(),
                                                 juce::Colour (0xff1b1d22), c.x, cap.getBottom(), false));
        g.fillEllipse (cap);
        g.setColour (juce::Colour (0xff434854));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);

        // Pointer
        juce::Path p;
        const float pw = juce::jmax (2.0f, size * 0.045f);
        p.addRoundedRectangle (-pw * 0.5f, -capR + capR * 0.18f, pw, capR * 0.55f, pw * 0.5f);
        g.setColour (text);
        g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    }

    // ---------- Horizontal bars (mod amount, glide) ----------
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                           float, float, juce::Slider::SliderStyle, juce::Slider& s) override
    {
        using namespace Theme;
        auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (0.5f);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const auto col = s.findColour (juce::Slider::trackColourId);
        const bool hot = s.isMouseOverOrDragging();

        g.setColour (well);
        g.fillRoundedRectangle (b, 4.0f);
        g.setColour (hot ? edge.brighter (0.3f) : edge);
        g.drawRoundedRectangle (b, 4.0f, 1.0f);

        const float zeroX = bipolar ? b.getCentreX() : b.getX();
        auto fill = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zeroX, sliderPos), b.getY() + 2,
                                                                juce::jmax (zeroX, sliderPos), b.getBottom() - 2);
        g.setColour (col.withAlpha (hot ? 0.75f : 0.55f));
        g.fillRoundedRectangle (fill.reduced (0, 0), 3.0f);
        if (bipolar)
        {
            g.setColour (textFaint);
            g.fillRect (zeroX - 0.5f, b.getY() + 3, 1.0f, b.getHeight() - 6);
        }

        g.setColour (text);
        g.setFont (Theme::font (11.0f, true));
        g.drawText (s.getTextFromValue (s.getValue()), b.toNearestInt(), juce::Justification::centred);
    }

    // ---------- Buttons ----------
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool over, bool down) override
    {
        using namespace Theme;
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        auto onCol = b.findColour (juce::TextButton::buttonOnColourId);
        if (b.getProperties().contains ("accent"))
        {
            // Highlighted action buttons (randomizers): amber outline + tint
            g.setColour (accent.withAlpha (down ? 0.38f : (over ? 0.26f : 0.14f)));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (accent.withAlpha (over ? 1.0f : 0.75f));
            g.drawRoundedRectangle (r, 5.0f, 1.2f);
            return;
        }
        auto base = on ? onCol : panelHi;
        if (down) base = base.brighter (0.15f);
        else if (over) base = base.brighter (0.07f);
        g.setColour (base);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (on ? onCol.brighter (0.2f) : (over ? edge.brighter (0.4f) : edge));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        const auto icon = b.getProperties()["icon"].toString();
        if (icon.isEmpty())
        {
            juce::LookAndFeel_V4::drawButtonText (g, b, over, down);
            return;
        }
        const auto col = b.getProperties().contains ("accent") ? (over || down ? Theme::accentHi : Theme::accent)
                                                               : (over || down ? Theme::text : Theme::text.withAlpha (0.78f));
        Theme::drawIcon (g, icon, b.getLocalBounds().toFloat().reduced (3.0f), col);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    {
        return Theme::legend (juce::jmin (11.5f, h * 0.48f));
    }

    // ---------- ComboBoxes ----------
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        using namespace Theme;
        auto r = juce::Rectangle<int> (w, h).toFloat().reduced (0.5f);
        g.setColour (well);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (box.isMouseOver (true) ? edge.brighter (0.4f) : edge);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        juce::Path arrow;
        const float ax = (float) w - 13.0f, ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 4, ay - 2);
        arrow.lineTo (ax, ay + 2);
        arrow.lineTo (ax + 4, ay - 2);
        g.setColour (textDim);
        g.strokePath (arrow, { 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        return Theme::font (juce::jmin (13.0f, box.getHeight() * 0.52f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    juce::Font getPopupMenuFont() override { return Theme::font (13.5f); }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (Theme::panelHi);
        g.setColour (Theme::edge);
        g.drawRect (0, 0, w, h);
    }
};
