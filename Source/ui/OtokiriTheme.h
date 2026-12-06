#pragma once

#include <JuceHeader.h>
#include <cmath>

namespace otokiri
{

enum class ThemeId : int
{
    LightOrange = 0,
    DarkOrange  = 1,
    LightCyan   = 2,
    DarkCyan    = 3
};

struct ColorPalette
{
    juce::Colour baseBg;
    juce::Colour panelBg;
    juce::Colour scopeBg;
    juce::Colour mainAccent;
    juce::Colour subDecor;
    juce::Colour textMain;
    juce::Colour textInverted;
    juce::Colour headerBandBg;
    juce::Colour gridMajor;
    juce::Colour gridMinor;
    juce::Colour selectionBorder;
    juce::Colour selectionFill;
};

inline ColorPalette getPalette (ThemeId id) noexcept
{
    switch (id)
    {
        case ThemeId::LightOrange:
            return {
                juce::Colour (0xFFFFFFFF), // baseBg (pure white)
                juce::Colour (0xFFFFF7EC), // panelBg (warm crisp off-white)
                juce::Colour (0xFF1F1812), // scopeBg (dark brown-black for crisp heatmap)
                juce::Colour (0xFFFF8C00), // mainAccent (vivid orange)
                juce::Colour (0xFFFFCC80), // subDecor (light orange)
                juce::Colour (0xFF3B2E25), // textMain (dark brown)
                juce::Colour (0xFFFFFFFF), // textInverted (pure white)
                juce::Colour (0xFF3B2E25), // headerBandBg (dark brown)
                juce::Colour (0xFFFF9800), // gridMajor
                juce::Colour (0xFF663D00), // gridMinor
                juce::Colour (0xFFFF6D00), // selectionBorder
                juce::Colour (0x44FF8C00)  // selectionFill
            };
        case ThemeId::DarkOrange:
            return {
                juce::Colour (0xFF1E1F22), // baseBg (dark charcoal)
                juce::Colour (0xFF26282C), // panelBg
                juce::Colour (0xFF141517), // scopeBg
                juce::Colour (0xFFFF9800), // mainAccent
                juce::Colour (0xFF663D00), // subDecor
                juce::Colour (0xFFF2F3F5), // textMain
                juce::Colour (0xFFFFFFFF), // textInverted
                juce::Colour (0xFFCC6E00), // headerBandBg
                juce::Colour (0xFFFF9800), // gridMajor
                juce::Colour (0xFF663D00), // gridMinor
                juce::Colour (0xFFFFAB40), // selectionBorder
                juce::Colour (0x44FF9800)  // selectionFill
            };
        case ThemeId::LightCyan:
            return {
                juce::Colour (0xFFFFFFFF), // baseBg
                juce::Colour (0xFFF2F9FC), // panelBg
                juce::Colour (0xFF101C24), // scopeBg
                juce::Colour (0xFF0096D6), // mainAccent
                juce::Colour (0xFF80D8FF), // subDecor
                juce::Colour (0xFF1E2A32), // textMain
                juce::Colour (0xFFFFFFFF), // textInverted
                juce::Colour (0xFF1E2A32), // headerBandBg
                juce::Colour (0xFF00B4F0), // gridMajor
                juce::Colour (0xFF004C6B), // gridMinor
                juce::Colour (0xFF00E5FF), // selectionBorder
                juce::Colour (0x4400B4F0)  // selectionFill
            };
        case ThemeId::DarkCyan:
        default:
            return {
                juce::Colour (0xFF1B2024), // baseBg
                juce::Colour (0xFF22282D), // panelBg
                juce::Colour (0xFF0E151A), // scopeBg
                juce::Colour (0xFF00B4F0), // mainAccent
                juce::Colour (0xFF004C6B), // subDecor
                juce::Colour (0xFFEDF2F7), // textMain
                juce::Colour (0xFFFFFFFF), // textInverted
                juce::Colour (0xFF0077A8), // headerBandBg
                juce::Colour (0xFF00B4F0), // gridMajor
                juce::Colour (0xFF004C6B), // gridMinor
                juce::Colour (0xFF00E5FF), // selectionBorder
                juce::Colour (0x4400B4F0)  // selectionFill
            };
    }
}

class ThemeFonts
{
public:
    ThemeFonts()
    {
        heavyTypeface = juce::Typeface::createSystemTypefaceFor (
            BinaryData::EncodeSansExpandedBlack_ttf,
            BinaryData::EncodeSansExpandedBlack_ttfSize);
        numericTypeface = juce::Typeface::createSystemTypefaceFor (
            BinaryData::ChakraPetchSemiBold_ttf,
            BinaryData::ChakraPetchSemiBold_ttfSize);
        japaneseTypeface = juce::Typeface::createSystemTypefaceFor (
            BinaryData::RocknRollOneRegular_ttf,
            BinaryData::RocknRollOneRegular_ttfSize);
    }

    juce::FontOptions getHeavyFontOptions (float height) const
    {
        if (heavyTypeface != nullptr)
            return juce::FontOptions (heavyTypeface).withHeight (height);
        return juce::FontOptions (height, juce::Font::bold);
    }

    juce::FontOptions getNumericFontOptions (float height) const
    {
        if (numericTypeface != nullptr)
            return juce::FontOptions (numericTypeface).withHeight (height);
        return juce::FontOptions (height, juce::Font::bold);
    }

    juce::FontOptions getJapaneseFontOptions (float height) const
    {
        if (japaneseTypeface != nullptr)
            return juce::FontOptions (japaneseTypeface).withHeight (height);
        return juce::FontOptions ("BIZ UDGothic", height, juce::Font::bold)
            .withFallbacks ({ "Meiryo UI", "Yu Gothic UI" });
    }

private:
    juce::Typeface::Ptr heavyTypeface;
    juce::Typeface::Ptr numericTypeface;
    juce::Typeface::Ptr japaneseTypeface;
};

inline void addHexagonToPath (juce::Path& path, float cx, float cy, float radius)
{
    constexpr float kDeg60 = 1.0471975511965977f;
    for (int i = 0; i < 6; ++i)
    {
        const float angle = static_cast<float> (i) * kDeg60;
        const float px = cx + radius * std::cos (angle);
        const float py = cy + radius * std::sin (angle);
        if (i == 0)
            path.startNewSubPath (px, py);
        else
            path.lineTo (px, py);
    }
    path.closeSubPath();
}

} // namespace otokiri
