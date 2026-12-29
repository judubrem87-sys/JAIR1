#pragma once
#include "PluginProcessor.h"

class BrisaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BrisaEditor (BrisaProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    juce::RangedAudioParameter& param (const char* id) const { return *proc.apvts.getParameter (id); }
    float value (const char* id) const { return proc.apvts.getRawParameterValue (id)->load(); }
    void set (const char* id, float v) { param (id).setValueNotifyingHost (param (id).convertTo0to1 (v)); }

    juce::Rectangle<float> graph() const { return { 30.0f, 70.0f, 640.0f, 270.0f }; }
    float xFor (float hz) const { return graph().getX() + graph().getWidth() * std::log (hz / 500.0f) / std::log (40.0f); }
    float hzFor (float x) const { return 500.0f * std::pow (40.0f, (x - graph().getX()) / graph().getWidth()); }
    juce::Point<float> airNode() const;
    juce::Point<float> satNode() const;
    int hit (juce::Point<float>) const;

    BrisaProcessor& proc;
    int dragging = 0;   // 1 = brillo, 2 = saturacion
    bool compDrag = false;
    float startY = 0, startComp = 0, shownReduction = 0;
};
