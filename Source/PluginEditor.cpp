#include "PluginEditor.h"

namespace
{
    const juce::Colour white (0xfff7faf8), green (0xff17b866), black (0xff0b0f0d);
}

BrisaEditor::BrisaEditor (BrisaProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setSize (700, 420);
    startTimerHz (30);
}

void BrisaEditor::timerCallback()
{
    shownReduction += 0.35f * (proc.reductionDb.load() - shownReduction);
    repaint();
}

juce::Point<float> BrisaEditor::airNode() const
{
    return { xFor (value ("airFreq")), graph().getBottom() - 25.0f - value ("airGain") / 18.0f * 220.0f };
}

juce::Point<float> BrisaEditor::satNode() const
{
    return { xFor (value ("satFreq")), graph().getBottom() - 25.0f - value ("satDrive") * 220.0f };
}

int BrisaEditor::hit (juce::Point<float> p) const
{
    if (p.getDistanceFrom (satNode()) < 16.0f) return 2;
    if (p.getDistanceFrom (airNode()) < 28.0f) return 1;
    return 0;
}

void BrisaEditor::paint (juce::Graphics& g)
{
    g.fillAll (white);
    g.setColour (black);
    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    g.drawText ("BRISA", 30, 18, 200, 36, juce::Justification::centredLeft);

    const auto area = graph();
    g.fillRoundedRectangle (area, 14.0f);

    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    for (float hz : { 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        g.setColour (white.withAlpha (0.12f));
        g.drawVerticalLine ((int) xFor (hz), area.getY(), area.getBottom());
        g.setColour (white.withAlpha (0.5f));
        g.drawText (juce::String ((int) hz / 1000) + "k", (int) xFor (hz) - 20, (int) area.getBottom() - 18, 40, 14,
                    juce::Justification::centred);
    }

    // Curva real del realce (shelf de primer orden) menos la reduccion dinamica
    const float fc = value ("airFreq");
    const float gain = juce::Decibels::decibelsToGain (value ("airGain") - shownReduction);
    juce::Path curve;
    for (int i = 0; i <= 320; ++i)
    {
        const float x = area.getX() + area.getWidth() * (float) i / 320.0f;
        const float r = hzFor (x) / fc;
        const float mag = std::sqrt ((1.0f + gain * gain * r * r) / (1.0f + r * r));
        const float y = juce::jlimit (area.getY() + 4.0f, area.getBottom() - 4.0f,
                                      area.getBottom() - 25.0f - juce::Decibels::gainToDecibels (mag) / 18.0f * 220.0f);
        if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
    }
    g.setColour (green);
    g.strokePath (curve, juce::PathStrokeType (3.0f));

    // Nodo principal: el anillo muestra la compresion
    const auto a = airNode();
    g.setColour (green);
    g.fillEllipse (juce::Rectangle<float> (30, 30).withCentre (a));
    juce::Path ring;
    ring.addCentredArc (a.x, a.y, 22, 22, 0, -2.4f, -2.4f + 4.8f * value ("comp"), true);
    g.setColour (white);
    g.strokePath (ring, juce::PathStrokeType (4.0f));

    // Nodo de saturacion
    const auto s = satNode();
    g.setColour (white);
    g.fillEllipse (juce::Rectangle<float> (22, 22).withCentre (s));
    g.setColour (green);
    g.drawEllipse (juce::Rectangle<float> (22, 22).withCentre (s), 3.0f);

    g.setColour (black);
    g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
    g.drawText ("BRILLO  " + juce::String (value ("airFreq") / 1000.0f, 1) + " kHz   +" + juce::String (value ("airGain"), 1)
                + " dB   COMP " + juce::String (juce::roundToInt (value ("comp") * 100)) + "%   GR -"
                + juce::String (shownReduction, 1) + " dB", 30, 350, 640, 22, juce::Justification::centredLeft);
    g.setColour (green.darker (0.3f));
    g.drawText (juce::String::fromUTF8 (u8"ARM\u00d3NICOS  ") + juce::String (value ("satFreq") / 1000.0f, 1) + " kHz   "
                + juce::String (juce::roundToInt (value ("satDrive") * 100)) + "%", 30, 372, 640, 22,
                juce::Justification::centredLeft);
    g.setColour (black.withAlpha (0.55f));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.drawText (juce::String::fromUTF8 (u8"Arrastra los nodos \u00b7 Rueda o Shift+arrastrar en el nodo verde = compresi\u00f3n \u00b7 Doble clic = reset"),
                30, 396, 640, 18, juce::Justification::centredLeft);
}

void BrisaEditor::mouseDown (const juce::MouseEvent& e)
{
    dragging = hit (e.position);
    compDrag = dragging == 1 && e.mods.isShiftDown();
    startY = e.position.y;
    startComp = value ("comp");

    if (compDrag) param ("comp").beginChangeGesture();
    else if (dragging == 1) { param ("airFreq").beginChangeGesture(); param ("airGain").beginChangeGesture(); }
    else if (dragging == 2) { param ("satFreq").beginChangeGesture(); param ("satDrive").beginChangeGesture(); }
}

void BrisaEditor::mouseDrag (const juce::MouseEvent& e)
{
    const float level = juce::jlimit (0.0f, 1.0f, (graph().getBottom() - 25.0f - e.position.y) / 220.0f);

    if (compDrag) set ("comp", juce::jlimit (0.0f, 1.0f, startComp + (startY - e.position.y) / 150.0f));
    else if (dragging == 1) { set ("airFreq", juce::jlimit (3000.0f, 16000.0f, hzFor (e.position.x))); set ("airGain", level * 18.0f); }
    else if (dragging == 2) { set ("satFreq", juce::jlimit (1000.0f, 12000.0f, hzFor (e.position.x))); set ("satDrive", level); }
}

void BrisaEditor::mouseUp (const juce::MouseEvent&)
{
    if (compDrag) param ("comp").endChangeGesture();
    else if (dragging == 1) { param ("airFreq").endChangeGesture(); param ("airGain").endChangeGesture(); }
    else if (dragging == 2) { param ("satFreq").endChangeGesture(); param ("satDrive").endChangeGesture(); }
    dragging = 0;
    compDrag = false;
}

void BrisaEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = hit (e.position);
    auto reset = [this] (const char* id) { param (id).setValueNotifyingHost (param (id).getDefaultValue()); };
    if (n == 1) { reset ("airFreq"); reset ("airGain"); reset ("comp"); }
    if (n == 2) { reset ("satFreq"); reset ("satDrive"); }
}

void BrisaEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (hit (e.position) == 1)
        set ("comp", juce::jlimit (0.0f, 1.0f, value ("comp") + w.deltaY * 0.25f));
}
