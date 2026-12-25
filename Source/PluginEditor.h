#pragma once

#include "PluginProcessor.h"
#include "ui/OtokiriTheme.h"

class OtokirisAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit OtokirisAudioProcessorEditor (OtokirisAudioProcessor&);
    ~OtokirisAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void timerCallback() override;

private:
    OtokirisAudioProcessor& processor;

    juce::Image panImage { juce::Image::ARGB, OtokirisAudioProcessor::numSlots, OtokirisAudioProcessor::numBands, true };
    juce::Image depthImage { juce::Image::ARGB, OtokirisAudioProcessor::numSlots, OtokirisAudioProcessor::numBands, true };

    otokiri::ThemeFonts themeFonts;
    bool isDarkTheme = true;
    bool isCyanTheme = true;
    otokiri::ThemeId getCurrentThemeId() const noexcept
    {
        if (isDarkTheme)
            return isCyanTheme ? otokiri::ThemeId::DarkCyan : otokiri::ThemeId::DarkOrange;
        return isCyanTheme ? otokiri::ThemeId::LightCyan : otokiri::ThemeId::LightOrange;
    }

    std::array<float, OtokirisAudioProcessor::numBands * OtokirisAudioProcessor::numSlots> rawPanData {};
    std::array<float, OtokirisAudioProcessor::numBands * OtokirisAudioProcessor::numSlots> rawDepthData {};
    float lastRenderedColourScale = -1.0f;
    bool lastWasPlaying = false;
    double lastTimeSeconds = -1.0;
    bool lastNoVisual = false;

    bool draggingPosition = false;
    bool hasSavedPosition = false;
    float savedPositionCentre = 0.0f;
    float savedPositionWidth = 0.55f;
    float savedPositionFreqCentre = 0.5f;
    float savedPositionFreqWidth = 0.67f;

    bool hasSavedDepth = false;
    float savedDepthCentre = 0.5f;
    float savedDepthWidth = 1.0f;
    float savedDepthFreqCentre = 0.5f;
    float savedDepthFreqWidth = 0.67f;

    float savedBtnPosCentre = 0.0f;
    float savedBtnPosWidth = 0.55f;
    float savedBtnFreqCentre = 0.5f;
    float savedBtnFreqWidth = 0.67f;
    float savedBtnDepthCentre = 0.5f;
    float savedBtnDepthWidth = 1.0f;

    juce::Point<float> dragStart;
    juce::Rectangle<float> dragAreaAtStart;
    int activeScope = 0;
    int dragEdges = 0;
    int activeControl = 0;

    juce::Rectangle<float> getScopeNormalizedRect (int scopeIndex) const;

    bool isSlotB = false;

    bool updateHeatmapImages (bool forceRebuild = false);
    void applyPreset (int presetId);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OtokirisAudioProcessorEditor)
};
