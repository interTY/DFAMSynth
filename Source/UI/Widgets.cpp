#include "Widgets.h"
#include "../LaneTargets.h"

//==============================================================================
Knob::Knob (APVTS& s, const juce::String& id, const juce::String& legend)
    : state (s), paramID (id), legendText (legend), laneTargetIndex (juce::jmax (0, LaneTargets::indexOf (id)))
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                juce::MathConstants<float>::pi * 2.75f, true);
    slider.setMouseDragSensitivity (220);
    // Hold shift for fine adjustment
    slider.setVelocityModeParameters (0.35, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    slider.setScrollWheelEnabled (true);
    addAndMakeVisible (slider);

    attachment = std::make_unique<APVTS::SliderAttachment> (state, paramID, slider);

    if (auto* p = state.getParameter (paramID))
    {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        slider.setTooltip (p->getName (64) + "  -  double-click to reset, shift-drag for fine, click the value to type it"
                           + juce::String (laneTargetIndex > 0 ? ". Drop a sequencer lane here to modulate it." : ""));
    }

    slider.onValueChange = [this] { repaint(); };
    slider.onDragStart = [this] { repaint(); };
    slider.onDragEnd = [this] { repaint(); };
    slider.addMouseListener (this, false);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (15);
    auto valueArea = r.removeFromBottom (15);
    const int side = juce::jmin (r.getWidth(), r.getHeight());
    slider.setBounds (r.withSizeKeepingCentre (side, side));
    if (valueEditor != nullptr)
        valueEditor->setBounds (valueArea.withSizeKeepingCentre (juce::jmin (valueArea.getWidth(), 70), 17));
}

//==============================================================================
double KnobSlider::snapValue (double attemptedValue, DragMode)
{
    if (snapStep <= 0.0 || juce::ModifierKeys::currentModifiers.isShiftDown())
        return attemptedValue;
    return juce::jlimit (getMinimum(), getMaximum(), std::round (attemptedValue / snapStep) * snapStep);
}

void KnobSlider::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
    if (! isEnabled() || wheel.isInertial || delta == 0.0f)
        return;
    const double dir = (wheel.isReversed ? -1.0 : 1.0) * (delta > 0.0f ? 1.0 : -1.0);
    const bool fine = e.mods.isShiftDown() || juce::ModifierKeys::currentModifiers.isShiftDown();

    double v;
    if (snapStep > 0.0)
    {
        const double step = fine ? snapStep * 0.1 : snapStep;
        v = std::round (getValue() / step) * step + dir * step;   // land on the grid
    }
    else
    {
        const double prop = valueToProportionOfLength (getValue()) + dir * (fine ? 0.001 : 0.01);
        v = proportionOfLengthToValue (juce::jlimit (0.0, 1.0, prop));
    }
    setValue (juce::jlimit (getMinimum(), getMaximum(), v), juce::sendNotificationSync);
}

//==============================================================================
bool Knob::applyTypedValue (const juce::String& text)
{
    const auto t = text.trim();
    if (! t.containsAnyOf ("0123456789"))
        return false;
    const double v = slider.getValueFromText (t);
    if (! std::isfinite (v))
        return false;
    slider.setValue (juce::jlimit (slider.getMinimum(), slider.getMaximum(), v), juce::sendNotificationSync);
    return true;
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    // only clicks on the value text below the dial (the slider reports to us too)
    if (e.eventComponent == this && e.y >= getHeight() - 15 && slider.isEnabled())
        showValueEditor();
}

void Knob::showValueEditor()
{
    if (valueEditor != nullptr) return;
    valueEditor = std::make_unique<juce::TextEditor>();
    auto& ed = *valueEditor;
    ed.setJustification (juce::Justification::centred);
    ed.setFont (Theme::font (11.5f, true));
    ed.setColour (juce::TextEditor::backgroundColourId, Theme::panelHi);
    ed.setColour (juce::TextEditor::textColourId, Theme::text);
    ed.setColour (juce::TextEditor::outlineColourId, Theme::accent);
    ed.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
    ed.setText (slider.getTextFromValue (slider.getValue()), false);
    ed.onReturnKey = [this] { closeValueEditor (true); };
    ed.onEscapeKey = [this] { closeValueEditor (false); };
    ed.onFocusLost = [this] { closeValueEditor (true); };
    addAndMakeVisible (ed);
    resized();
    ed.selectAll();
    ed.grabKeyboardFocus();
}

void Knob::closeValueEditor (bool apply)
{
    if (valueEditor == nullptr) return;
    const auto text = valueEditor->getText();
    // delete after the TextEditor's own callback has returned
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Knob> (this), text, apply]
    {
        if (safe == nullptr || safe->valueEditor == nullptr) return;
        if (apply) safe->applyTypedValue (text);
        safe->valueEditor.reset();
        safe->repaint();
    });
}

void Knob::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    const bool hot = slider.isMouseOverOrDragging();

    g.setFont (Theme::legend (10.0f));
    g.setColour (hot ? Theme::text : Theme::textDim);
    g.drawText (legendText, r.removeFromTop (15), juce::Justification::centred, false);

    g.setFont (Theme::font (11.5f, hot));
    g.setColour (slider.isMouseButtonDown() ? Theme::accentHi : (hot ? Theme::text : Theme::text.withAlpha (0.78f)));
    g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromBottom (15), juce::Justification::centred, false);
}

bool Knob::isInterestedInDragSource (const SourceDetails& d)
{
    return laneTargetIndex > 0 && d.description.toString().startsWith ("lane:");
}

void Knob::itemDropped (const SourceDetails& d)
{
    dropHover = false;
    const int lane = d.description.toString().fromFirstOccurrenceOf ("lane:", false, false).getIntValue();
    LaneTargets::assign (state, lane, paramID);
    repaint();
}

void Knob::setLaneMarks (const std::array<float, 5>& marks)
{
    bool changed = false;
    for (size_t i = 0; i < marks.size(); ++i)
        changed |= std::abs (marks[i] - laneMarks[i]) > 1.0e-4f;
    if (! changed) return;
    laneMarks = marks;
    repaint();
}

void Knob::paintOverChildren (juce::Graphics& g)
{
    const auto sb = slider.getBounds().toFloat();
    const auto c = sb.getCentre();
    const float radius = sb.getWidth() * 0.5f;
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;

    if (dropHover)
    {
        g.setColour (Theme::accentHi.withAlpha (0.9f));
        g.drawEllipse (sb.reduced (-1.0f), 2.0f);
    }

    int ring = 0;
    for (int l = 0; l < 5; ++l)
    {
        const float v = laneMarks[(size_t) l];
        if (v < 0.0f) continue;
        const auto col = Theme::laneColour (l);
        const float r = radius + 1.5f + 3.0f * (float) ring++;
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0.0f, a0, a1, true);
        g.setColour (col.withAlpha (0.55f));
        g.strokePath (arc, juce::PathStrokeType (1.5f));
        const float a = a0 + juce::jlimit (0.0f, 1.0f, v) * (a1 - a0);
        const juce::Point<float> dot (c.x + r * std::sin (a), c.y - r * std::cos (a));
        g.setColour (col);
        g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (dot));
    }
}

//==============================================================================
SegmentedControl::SegmentedControl (APVTS& state, const juce::String& paramID, juce::StringArray segmentLabels,
                                    const juce::String& legend, bool isVertical)
    : labels (std::move (segmentLabels)), legendText (legend), vertical (isVertical)
{
    if (auto* p = state.getParameter (paramID))
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            selected = juce::roundToInt (v);
            repaint();
        });
        attachment->sendInitialUpdate();
        setTooltip (p->getName (64));
    }
}

juce::Rectangle<float> SegmentedControl::segmentArea() const
{
    auto r = getLocalBounds().toFloat();
    if (legendText.isNotEmpty())
        r.removeFromTop (17.0f);
    return r.reduced (1.0f);
}

juce::Rectangle<float> SegmentedControl::segmentBounds (int i) const
{
    auto area = segmentArea();
    const int n = juce::jmax (1, labels.size());
    if (vertical)
    {
        const float h = area.getHeight() / (float) n;
        return { area.getX(), area.getY() + h * (float) i, area.getWidth(), h };
    }
    const float w = area.getWidth() / (float) n;
    return { area.getX() + w * (float) i, area.getY(), w, area.getHeight() };
}

int SegmentedControl::segmentAt (juce::Point<float> p) const
{
    for (int i = 0; i < labels.size(); ++i)
        if (segmentBounds (i).contains (p))
            return i;
    return -1;
}

void SegmentedControl::paint (juce::Graphics& g)
{
    if (legendText.isNotEmpty())
    {
        g.setFont (Theme::legend (10.0f));
        g.setColour (Theme::textDim);
        g.drawText (legendText, getLocalBounds().removeFromTop (15), juce::Justification::centred, false);
    }

    auto area = segmentArea();
    g.setColour (Theme::well);
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (Theme::edge);
    g.drawRoundedRectangle (area, 5.0f, 1.0f);

    const float fontSize = juce::jlimit (9.5f, 12.0f, (vertical ? segmentBounds (0).getHeight() : area.getHeight()) * 0.5f);
    for (int i = 0; i < labels.size(); ++i)
    {
        auto sb = segmentBounds (i).reduced (2.0f);
        if (i == selected)
        {
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (sb, 3.5f);
        }
        else if (i == hovered)
        {
            g.setColour (Theme::panelHi.brighter (0.08f));
            g.fillRoundedRectangle (sb, 3.5f);
        }
        g.setFont (Theme::legend (fontSize));
        g.setColour (i == selected ? Theme::bg : (i == hovered ? Theme::text : Theme::textDim));
        g.drawText (labels[i], sb.toNearestInt(), juce::Justification::centred, false);
    }
}

void SegmentedControl::mouseDown (const juce::MouseEvent& e)
{
    const int i = segmentAt (e.position);
    if (i >= 0 && attachment != nullptr)
        attachment->setValueAsCompleteGesture ((float) i);
}

void SegmentedControl::mouseMove (const juce::MouseEvent& e)
{
    const int i = segmentAt (e.position);
    if (i != hovered) { hovered = i; repaint(); }
}

void SegmentedControl::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

//==============================================================================
ToggleChip::ToggleChip (APVTS& state, const juce::String& paramID, const juce::String& text, juce::Colour onColour)
    : label (text), onCol (onColour)
{
    if (auto* p = state.getParameter (paramID))
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            on = v > 0.5f;
            repaint();
        });
        attachment->sendInitialUpdate();
        setTooltip (p->getName (64));
    }
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ToggleChip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool over = isMouseOver();
    g.setColour (on ? onCol.withAlpha (0.16f) : (over ? Theme::panelHi.brighter (0.06f) : Theme::panelHi));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? onCol.withAlpha (0.7f) : (over ? Theme::edge.brighter (0.4f) : Theme::edge));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    auto inner = r.reduced (8.0f, 0.0f);
    auto ledArea = inner.removeFromLeft (8.0f).withSizeKeepingCentre (7.0f, 7.0f);
    if (on)
    {
        g.setColour (onCol.withAlpha (0.35f));
        g.fillEllipse (ledArea.expanded (3.0f));
    }
    g.setColour (on ? onCol : Theme::textFaint);
    g.fillEllipse (ledArea);

    g.setFont (Theme::legend (juce::jmin (11.0f, r.getHeight() * 0.46f)));
    g.setColour (on ? Theme::text : Theme::textDim);
    g.drawText (label, inner.withTrimmedLeft (6.0f).toNearestInt(), juce::Justification::centred, false);
}

void ToggleChip::mouseDown (const juce::MouseEvent&)
{
    if (attachment != nullptr)
        attachment->setValueAsCompleteGesture (on ? 0.0f : 1.0f);
}

//==============================================================================
CycleChip::CycleChip (APVTS& state, const juce::String& paramID, juce::StringArray stateLabels,
                      juce::Array<juce::Colour> stateColours)
    : labels (std::move (stateLabels)), colours (std::move (stateColours))
{
    param = state.getParameter (paramID);
    if (param != nullptr)
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v)
        {
            index = juce::jlimit (0, juce::jmax (0, labels.size() - 1), juce::roundToInt (v));
            repaint();
        });
        attachment->sendInitialUpdate();
        setTooltip (param->getName (64) + "  -  click to step through");
    }
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void CycleChip::paint (juce::Graphics& g)
{
    const bool on = index > 0;
    const auto col = colours[index];
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool over = isMouseOver();
    g.setColour (on ? col.withAlpha (0.16f) : (over ? Theme::panelHi.brighter (0.06f) : Theme::panelHi));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? col.withAlpha (0.7f) : (over ? Theme::edge.brighter (0.4f) : Theme::edge));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    auto inner = r.reduced (8.0f, 0.0f);
    auto ledArea = inner.removeFromLeft (8.0f).withSizeKeepingCentre (7.0f, 7.0f);
    if (on)
    {
        g.setColour (col.withAlpha (0.35f));
        g.fillEllipse (ledArea.expanded (3.0f));
    }
    g.setColour (on ? col : Theme::textFaint);
    g.fillEllipse (ledArea);

    g.setFont (Theme::legend (juce::jmin (11.0f, r.getHeight() * 0.46f)));
    g.setColour (on ? Theme::text : Theme::textDim);
    g.drawText (labels[index], inner.withTrimmedLeft (6.0f).toNearestInt(), juce::Justification::centred, false);
}

void CycleChip::mouseDown (const juce::MouseEvent&)
{
    if (attachment == nullptr || param == nullptr || labels.isEmpty()) return;
    const int next = (index + 1) % labels.size();
    attachment->setValueAsCompleteGesture ((float) next);
}

//==============================================================================
StepLane::StepLane (APVTS& state, const juce::StringArray& paramIDs, bool snapToSemitones, const juce::String& lengthParamID)
    : snap (snapToSemitones)
{
    if (auto* lp = state.getParameter (lengthParamID))
    {
        lengthAttachment = std::make_unique<juce::ParameterAttachment> (*lp, [this] (float v)
        {
            length = juce::jlimit (1, kSteps, juce::roundToInt (v));
            repaint();
        });
        lengthAttachment->sendInitialUpdate();
    }
    for (int i = 0; i < kSteps; ++i)
    {
        params[(size_t) i] = state.getParameter (paramIDs[i]);
        jassert (params[(size_t) i] != nullptr);
        attachments[(size_t) i] = std::make_unique<juce::ParameterAttachment> (*params[(size_t) i], [this, i] (float v)
        {
            values[(size_t) i] = v;
            repaint();
        });
        attachments[(size_t) i]->sendInitialUpdate();
    }
    bipolar = params[0]->getNormalisableRange().start < 0.0f;
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    setTooltip ("Click or drag across the steps to draw values. Double-click a step to reset it. "
                "Right-click a step to end the lane there (its length)."
                + juce::String (snap ? " Hold shift for fine (unsnapped) pitch." : ""));
}

juce::Rectangle<float> StepLane::cellBounds (int step) const
{
    const float w = (float) getWidth() / (float) kSteps;
    return juce::Rectangle<float> (w * (float) step, 0.0f, w, (float) getHeight()).reduced (3.0f, 2.0f);
}

int StepLane::stepAt (float x) const
{
    return juce::jlimit (0, kSteps - 1, (int) (x / ((float) getWidth() / (float) kSteps)));
}

void StepLane::setActiveStep (int step)
{
    if (step != activeStep) { activeStep = step; repaint(); }
}

void StepLane::paint (juce::Graphics& g)
{
    for (int i = 0; i < kSteps; ++i)
    {
        // steps past the lane's end are dimmed (they don't play)
        const bool pastEnd = i >= length;
        if (pastEnd)
            g.beginTransparencyLayer (0.3f);
        auto* p = params[(size_t) i];
        const auto& range = p->getNormalisableRange();
        auto cell = cellBounds (i);
        const bool active = (i == activeStep);
        const bool hover = (i == hoverStep);

        g.setColour (active ? Theme::panelHi.brighter (0.05f) : Theme::well);
        g.fillRoundedRectangle (cell, 4.0f);

        // Bar
        auto inner = cell.reduced (3.0f);
        const float norm = range.convertTo0to1 (values[(size_t) i]);
        const float valueY = inner.getBottom() - norm * inner.getHeight();
        const float zeroY = bipolar ? inner.getBottom() - range.convertTo0to1 (0.0f) * inner.getHeight()
                                    : inner.getBottom();
        auto bar = juce::Rectangle<float>::leftTopRightBottom (inner.getX(), juce::jmin (valueY, zeroY),
                                                               inner.getRight(), juce::jmax (valueY, zeroY));
        const auto col = active ? Theme::accentHi : Theme::accent;
        g.setColour (col.withAlpha (hover || dragging ? 0.42f : 0.28f));
        g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (col);
        g.fillRoundedRectangle (inner.getX(), valueY - 1.0f, inner.getWidth(), 2.5f, 1.0f);

        if (bipolar)
        {
            g.setColour (Theme::textFaint.withAlpha (0.6f));
            g.fillRect (inner.getX(), zeroY - 0.5f, inner.getWidth(), 1.0f);
        }

        // Value legend (only where it fits)
        if (cell.getHeight() >= 22.0f && cell.getWidth() >= 34.0f)
        {
            g.setFont (Theme::font (10.0f, hover || active));
            g.setColour (hover || active ? Theme::text : Theme::textDim.withAlpha (0.8f));
            auto txt = p->getText (p->convertTo0to1 (values[(size_t) i]), 0);
            // Put the legend in whichever half of the cell is away from the bar's edge
            const bool top = (valueY - cell.getY()) > cell.getHeight() * 0.5f;
            auto textArea = top ? cell.withHeight (14.0f).translated (0.0f, 1.0f)
                                : cell.withTrimmedTop (cell.getHeight() - 14.0f).translated (0.0f, -1.0f);
            g.drawText (txt, textArea.toNearestInt(), juce::Justification::centred, false);
        }

        g.setColour (active ? Theme::accent.withAlpha (0.9f) : (hover ? Theme::edge.brighter (0.5f) : Theme::edge));
        g.drawRoundedRectangle (cell, 4.0f, active ? 1.5f : 1.0f);
        if (pastEnd)
            g.endTransparencyLayer();
    }
}

void StepLane::setFromMouse (const juce::MouseEvent& e)
{
    const int step = stepAt (e.position.x);
    auto inner = cellBounds (step).reduced (3.0f);
    const float norm = juce::jlimit (0.0f, 1.0f, (inner.getBottom() - e.position.y) / inner.getHeight());

    auto valueFor = [&] (int i, float n)
    {
        const auto& range = params[(size_t) i]->getNormalisableRange();
        float v = range.convertFrom0to1 (n);
        if (snap && ! e.mods.isShiftDown())
            v = std::round (v);
        return range.snapToLegalValue (v);
    };

    // Fill skipped steps when dragging quickly, so a sweep draws a smooth line
    if (lastDragStep >= 0 && std::abs (step - lastDragStep) > 1)
    {
        const int dir = step > lastDragStep ? 1 : -1;
        const float startNorm = params[(size_t) lastDragStep]->convertTo0to1 (values[(size_t) lastDragStep]);
        for (int i = lastDragStep + dir; i != step; i += dir)
        {
            const float t = (float) (i - lastDragStep) / (float) (step - lastDragStep);
            attachments[(size_t) i]->setValueAsCompleteGesture (valueFor (i, startNorm + (norm - startNorm) * t));
        }
    }

    attachments[(size_t) step]->setValueAsCompleteGesture (valueFor (step, norm));
    lastDragStep = step;
    hoverStep = step;
}

void StepLane::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (lengthAttachment != nullptr)
            lengthAttachment->setValueAsCompleteGesture ((float) (stepAt (e.position.x) + 1));
        return;
    }
    if (e.getNumberOfClicks() > 1)
        return;
    dragging = true;
    lastDragStep = -1;
    setFromMouse (e);
}

void StepLane::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)   // right-click (length) or double-click: never paint
        return;
    setFromMouse (e);
}

void StepLane::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    lastDragStep = -1;
    repaint();
}

void StepLane::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int step = stepAt (e.position.x);
    auto* p = params[(size_t) step];
    attachments[(size_t) step]->setValueAsCompleteGesture (p->convertFrom0to1 (p->getDefaultValue()));
}

void StepLane::mouseMove (const juce::MouseEvent& e)
{
    const int s = stepAt (e.position.x);
    if (s != hoverStep) { hoverStep = s; repaint(); }
}

void StepLane::mouseExit (const juce::MouseEvent&)
{
    hoverStep = -1;
    repaint();
}

//==============================================================================
void Scope::pushSamples (const float* data, int num)
{
    samples.assign (data, data + num);
    repaint();
}

void Scope::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Theme::well);
    g.fillRoundedRectangle (r, 5.0f);

    // Graticule
    g.setColour (Theme::edge.withAlpha (0.6f));
    for (int i = 1; i < 8; ++i)
        g.fillRect (r.getX() + r.getWidth() * (float) i / 8.0f, r.getY() + 4, 1.0f, r.getHeight() - 8);
    for (int i = 1; i < 4; ++i)
        g.fillRect (r.getX() + 4, r.getY() + r.getHeight() * (float) i / 4.0f, r.getWidth() - 8, 1.0f);
    g.setColour (Theme::textFaint.withAlpha (0.5f));
    g.fillRect (r.getX() + 4, r.getCentreY(), r.getWidth() - 8, 1.0f);

    const int total = (int) samples.size();
    const int window = total / 2;
    if (window > 8)
    {
        // Stabilise on a rising zero crossing in the older half of the buffer
        int start = 0;
        for (int i = window - 1; i > 1; --i)
            if (samples[(size_t) i - 1] <= 0.0f && samples[(size_t) i] > 0.0f) { start = i; break; }

        float peak = 0.05f;
        for (int i = 0; i < window; ++i)
            peak = juce::jmax (peak, std::abs (samples[(size_t) (start + i)]));
        const float gain = 0.9f / juce::jmax (peak, 0.35f);  // gentle auto-range

        juce::Path path;
        auto inner = r.reduced (4.0f);
        for (int i = 0; i < window; ++i)
        {
            const float x = inner.getX() + inner.getWidth() * (float) i / (float) (window - 1);
            const float y = inner.getCentreY() - juce::jlimit (-1.0f, 1.0f, samples[(size_t) (start + i)] * gain) * inner.getHeight() * 0.5f;
            if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
        }
        g.setColour (Theme::accent.withAlpha (0.18f));
        g.strokePath (path, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved));
        g.setColour (Theme::accent);
        g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved));
    }

    g.setColour (Theme::edge);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
}

//==============================================================================
void Led::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto dot = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()) * 0.55f,
                                        juce::jmin (r.getWidth(), r.getHeight()) * 0.55f);
    if (level > 0.0f)
    {
        g.setColour (colour.withAlpha (0.35f * level));
        g.fillEllipse (dot.expanded (dot.getWidth() * 0.5f));
    }
    g.setColour (Theme::textFaint.interpolatedWith (colour, level));
    g.fillEllipse (dot);
}

//==============================================================================
LengthBox::LengthBox (APVTS& state, const juce::String& paramID)
{
    if (auto* p = state.getParameter (paramID))
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            value = juce::jlimit (1, 16, juce::roundToInt (v));
            repaint();
        });
        attachment->sendInitialUpdate();
    }
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Lane length (1-16 steps): drag up/down, double-click for 8. Right-click a step also sets the end.");
}

void LengthBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool over = isMouseOver();
    g.setColour (over ? Theme::panelHi.brighter (0.06f) : Theme::well);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (value != 8 ? Theme::accent.withAlpha (0.8f) : Theme::edge);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setFont (Theme::font (11.5f, true));
    g.setColour (value != 8 ? Theme::accentHi : Theme::textDim);
    g.drawText (juce::String (value), r.toNearestInt(), juce::Justification::centred, false);
}

void LengthBox::mouseDown (const juce::MouseEvent&)
{
    dragStartValue = value;
    if (attachment != nullptr) attachment->beginGesture();
}

void LengthBox::mouseDrag (const juce::MouseEvent& e)
{
    const int v = juce::jlimit (1, 16, dragStartValue - e.getDistanceFromDragStartY() / 8);
    if (v != value && attachment != nullptr)
        attachment->setValueAsPartOfGesture ((float) v);
}

void LengthBox::mouseUp (const juce::MouseEvent&)
{
    if (attachment != nullptr) attachment->endGesture();
}

void LengthBox::mouseDoubleClick (const juce::MouseEvent&)
{
    if (attachment != nullptr) attachment->setValueAsCompleteGesture (8.0f);
}

//==============================================================================
StepModeRow::StepModeRow (APVTS& state, const juce::String& modePrefix, const juce::String& lengthParamID)
{
    if (auto* lp = state.getParameter (lengthParamID))
    {
        lengthAttachment = std::make_unique<juce::ParameterAttachment> (*lp, [this] (float v)
        {
            length = juce::jlimit (1, kSteps, juce::roundToInt (v));
            repaint();
        });
        lengthAttachment->sendInitialUpdate();
    }
    for (int i = 0; i < kSteps; ++i)
    {
        params[(size_t) i] = state.getParameter (modePrefix + juce::String (i + 1));
        jassert (params[(size_t) i] != nullptr);
        attachments[(size_t) i] = std::make_unique<juce::ParameterAttachment> (*params[(size_t) i], [this, i] (float v)
        {
            modes[(size_t) i] = v;
            repaint();
        });
        attachments[(size_t) i]->sendInitialUpdate();
    }
    setTooltip ("STEP: click to cycle PLAY > REST (-, the last hit rings on) > TIE (arc, no hit, the pitch moves on) "
                "> x2 / x3 / x4 (ratchet: repeats inside the step). Right-click = PLAY.");
}

juce::String StepModeRow::labelFor (int mode, int step)
{
    switch (mode)
    {
        case 1:  return "-";
        case 2:  return "~";
        case 3:  return "x2";
        case 4:  return "x3";
        case 5:  return "x4";
        default: return juce::String (step + 1);
    }
}

juce::Rectangle<float> StepModeRow::cellBounds (int step) const
{
    const float w = (float) getWidth() / (float) kSteps;
    return juce::Rectangle<float> (w * (float) step, 0.0f, w, (float) getHeight()).reduced (3.0f, 2.0f);
}

void StepModeRow::setMode (int step, int mode)
{
    if (step < 0 || step >= kSteps) return;
    attachments[(size_t) step]->setValueAsCompleteGesture ((float) mode);
}

void StepModeRow::cycleStep (int step)  { if (step >= 0 && step < kSteps) setMode (step, (modeOf (step) + 1) % 6); }
void StepModeRow::resetStep (int step)  { setMode (step, 0); }

void StepModeRow::setActiveStep (int step)
{
    if (step != activeStep) { activeStep = step; repaint(); }
}

void StepModeRow::mouseDown (const juce::MouseEvent& e)
{
    const int step = juce::jlimit (0, kSteps - 1, (int) (e.position.x / ((float) getWidth() / (float) kSteps)));
    if (e.mods.isPopupMenu()) resetStep (step);
    else                      cycleStep (step);
}

void StepModeRow::mouseMove (const juce::MouseEvent& e)
{
    const int step = juce::jlimit (0, kSteps - 1, (int) (e.position.x / ((float) getWidth() / (float) kSteps)));
    if (step != hoverStep) { hoverStep = step; repaint(); }
}

void StepModeRow::mouseExit (const juce::MouseEvent&)
{
    hoverStep = -1;
    repaint();
}

void StepModeRow::paint (juce::Graphics& g)
{
    for (int i = 0; i < kSteps; ++i)
    {
        const bool pastEnd = i >= length;
        if (pastEnd) g.beginTransparencyLayer (0.35f);
        auto cell = cellBounds (i);
        const int mode = modeOf (i);
        const bool active = i == activeStep, hover = i == hoverStep;
        auto pill = cell.withSizeKeepingCentre (std::min (cell.getWidth(), 34.0f), std::min (cell.getHeight(), 19.0f));

        if (active)
        {
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        }
        else if (mode != 0 || hover)
        {
            g.setColour (mode != 0 ? Theme::cool.withAlpha (hover ? 0.28f : 0.16f) : Theme::panelHi);
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        }

        const auto col = active ? Theme::bg : (mode != 0 ? Theme::cool : (hover ? Theme::text : Theme::textDim));
        g.setColour (col);
        if (mode == 2)   // TIE: an arc
        {
            juce::Path arc;
            const auto c = pill.getCentre();
            arc.addCentredArc (c.x, c.y + 3.5f, 8.0f, 6.0f, 0.0f, -1.35f, 1.35f, true);
            g.strokePath (arc, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            g.setFont (Theme::legend (mode == 1 ? 14.0f : 11.0f));
            g.drawText (labelFor (mode, i), pill.toNearestInt(), juce::Justification::centred, false);
        }
        if (pastEnd) g.endTransparencyLayer();
    }
}
