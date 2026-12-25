#include "PluginEditor.h"

namespace
{
juce::String text (const char* utf8) { return juce::String::fromUTF8 (utf8); }

struct HeatmapLUT
{
    std::array<juce::PixelARGB, 256> table;
    HeatmapLUT()
    {
        for (int i = 0; i < 256; ++i)
        {
            const auto c = calculateColour (i / 255.0f);
            juce::PixelARGB px;
            px.setARGB (c.getAlpha(), c.getRed(), c.getGreen(), c.getBlue());
            px.premultiply();
            table[(size_t) i] = px;
        }
    }
    static juce::Colour calculateColour (float v)
    {
        // Transparent below noise floor so any theme scopeBg shows through cleanly
        if (v <= 0.04f)
            return juce::Colours::transparentBlack;

        const float norm = juce::jlimit (0.0f, 1.0f, (v - 0.04f) / 0.96f);
        const float shaped = std::pow (norm, 0.72f);

        if (shaped < 0.22f)
        {
            const float t = shaped / 0.22f;
            return juce::Colour (0xff00c8b0).withAlpha (0.20f + 0.65f * t);
        }
        else if (shaped < 0.50f)
        {
            const float t = (shaped - 0.22f) / 0.28f;
            return juce::Colour (0xff00c8b0).interpolatedWith (juce::Colour (0xffffff00), t);
        }
        else if (shaped < 0.80f)
        {
            const float t = (shaped - 0.50f) / 0.30f;
            return juce::Colour (0xffffff00).interpolatedWith (juce::Colour (0xffff2200), t);
        }
        else
        {
            const float t = (shaped - 0.80f) / 0.20f;
            return juce::Colour (0xffff2200).interpolatedWith (juce::Colours::white, t);
        }
    }
    inline juce::PixelARGB get (float v) const noexcept
    {
        const int idx = juce::jlimit (0, 255, (int) (v * 255.0f));
        return table[(size_t) idx];
    }
};
static const HeatmapLUT gHeatmapLUT;
}

OtokirisAudioProcessorEditor::OtokirisAudioProcessorEditor (OtokirisAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    isDarkTheme = processor.getDarkTheme();
    isCyanTheme = processor.getCyanTheme();
    isSlotB     = processor.isAbSlotB();

    setSize (825, 612);
    setResizeLimits (640, 480, 1920, 1440);
    setResizable (true, true);
    updateHeatmapImages (true);
    startTimerHz (25);
}

OtokirisAudioProcessorEditor::~OtokirisAudioProcessorEditor()
{
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus();
}

juce::Rectangle<float> OtokirisAudioProcessorEditor::getScopeNormalizedRect (int scopeIndex) const
{
    const auto* freqCParam = processor.parameters.getRawParameterValue ("frequencyCentre");
    const auto* freqWParam = processor.parameters.getRawParameterValue ("frequencyWidth");
    const float fc = freqCParam != nullptr ? freqCParam->load() : 0.5f;
    const float fw = freqWParam != nullptr ? freqWParam->load() : 0.67f;
    const float y = 1.0f - fc - fw * 0.5f;

    if (scopeIndex == 1) // Position scope (mapped through positionScale warp)
    {
        const auto* cParam = processor.parameters.getRawParameterValue ("positionCentre");
        const auto* wParam = processor.parameters.getRawParameterValue ("positionWidth");
        const auto* sParam = processor.parameters.getRawParameterValue ("positionScale");
        const float c = cParam != nullptr ? cParam->load() : 0.0f;
        const float w = wParam != nullptr ? wParam->load() : 0.55f;
        const float posScale = sParam != nullptr ? sParam->load() : 0.5f;

        const float physL = juce::jlimit (-1.0f, 1.0f, c - w);
        const float physR = juce::jlimit (-1.0f, 1.0f, c + w);
        const float visL = (OtokirisAudioProcessor::warpPan (physL, posScale) + 1.0f) * 0.5f;
        const float visR = (OtokirisAudioProcessor::warpPan (physR, posScale) + 1.0f) * 0.5f;
        return { visL, y, juce::jmax (0.01f, visR - visL), fw };
    }
    else // Depth scope
    {
        const auto* cParam = processor.parameters.getRawParameterValue ("depthCentre");
        const auto* wParam = processor.parameters.getRawParameterValue ("depthWidth");
        const float c = cParam != nullptr ? cParam->load() : 0.5f;
        const float w = wParam != nullptr ? wParam->load() : 1.0f;
        const float x = c - w * 0.5f;
        return { x, y, w, fw };
    }
}

bool OtokirisAudioProcessorEditor::updateHeatmapImages (bool forceRebuild)
{
    const auto* noVisualParam = processor.parameters.getRawParameterValue ("noVisual");
    if (noVisualParam != nullptr && noVisualParam->load() > 0.5f)
        return false;

    const auto* colourScaleParam = processor.parameters.getRawParameterValue ("colourScale");
    const float colourScale = colourScaleParam != nullptr ? colourScaleParam->load() : 0.5f;
    const bool colourChanged = std::abs (colourScale - lastRenderedColourScale) > 1e-4f;

    const bool hasNewFrame = processor.getHeatmapData (rawPanData, rawDepthData, forceRebuild || colourChanged);
    if (! hasNewFrame && ! colourChanged && ! forceRebuild)
        return false;

    lastRenderedColourScale = colourScale;
    const float colourGain = std::pow (3.0f, (colourScale - 0.5f) * 3.5f);

    juce::Image::BitmapData panPixels (panImage, juce::Image::BitmapData::writeOnly);
    juce::Image::BitmapData depthPixels (depthImage, juce::Image::BitmapData::writeOnly);

    constexpr int bands = OtokirisAudioProcessor::numBands;
    constexpr int slots = OtokirisAudioProcessor::numSlots;

    for (int y = 0; y < bands; ++y)
    {
        // 0 = low freq (bottom), bands-1 = high freq (top)
        const int bandIdx = bands - 1 - y;
        auto* panRow = panPixels.getLinePointer (y);
        auto* depthRow = depthPixels.getLinePointer (y);
        for (int x = 0; x < slots; ++x)
        {
            const size_t idx = (size_t) (bandIdx * slots + x);
            const float panVal = juce::jlimit (0.0f, 1.0f, rawPanData[idx] * colourGain);
            const float depthVal = juce::jlimit (0.0f, 1.0f, rawDepthData[idx] * colourGain);

            *reinterpret_cast<juce::PixelARGB*> (panRow + x * panPixels.pixelStride) = gHeatmapLUT.get (panVal);
            *reinterpret_cast<juce::PixelARGB*> (depthRow + x * depthPixels.pixelStride) = gHeatmapLUT.get (depthVal);
        }
    }
    return true;
}

void OtokirisAudioProcessorEditor::timerCallback()
{
    const auto* noVisualParam = processor.parameters.getRawParameterValue ("noVisual");
    const bool noVisual = noVisualParam != nullptr && noVisualParam->load() > 0.5f;
    const bool noVisualChanged = (noVisual != lastNoVisual);
    lastNoVisual = noVisual;

    const bool heatmapUpdated = updateHeatmapImages (noVisualChanged && ! noVisual);

    const auto playInfo = processor.getPlayheadInfo();
    const bool playheadChanged = (playInfo.isPlaying != lastWasPlaying)
                              || (std::abs (playInfo.timeSeconds - lastTimeSeconds) > 1e-4);
    lastWasPlaying = playInfo.isPlaying;
    lastTimeSeconds = playInfo.timeSeconds;

    if (! noVisual)
    {
        if (heatmapUpdated || playheadChanged || noVisualChanged)
            repaint();
    }
    else if (playheadChanged || noVisualChanged)
    {
        // Repaint status bar + control panel (y=422..612) in actual scaled component coordinates (L4)
        const auto scale = juce::jmin (getWidth() / 825.0f, getHeight() / 612.0f);
        const auto offsetX = (getWidth() - 825.0f * scale) * 0.5f;
        const auto offsetY = (getHeight() - 612.0f * scale) * 0.5f;
        const auto dirtyBounds = juce::Rectangle<float> (0.0f, 422.0f, 825.0f, 190.0f)
            .transformedBy (juce::AffineTransform::translation (offsetX, offsetY).scaled (scale, scale))
            .getSmallestIntegerContainer();
        repaint (dirtyBounds);
    }
}

void OtokirisAudioProcessorEditor::paint (juce::Graphics& graphics)
{
    constexpr float designWidth = 825.0f;
    constexpr float designHeight = 612.0f;
    const auto scale = juce::jmin (getWidth() / designWidth, getHeight() / designHeight);
    const auto offsetX = (getWidth() - designWidth * scale) * 0.5f;
    const auto offsetY = (getHeight() - designHeight * scale) * 0.5f;

    const auto pal = otokiri::getPalette (getCurrentThemeId());

    graphics.fillAll (pal.baseBg);
    graphics.addTransform (juce::AffineTransform::translation (offsetX, offsetY).scaled (scale, scale));
    graphics.setColour (pal.baseBg);
    graphics.fillRect (0, 0, (int) designWidth, (int) designHeight);

    // Top-right Y2K 45-degree circuit lines & mini hexagon accent
    {
        juce::Path decorPath;
        for (int k = 0; k < 2; ++k)
        {
            const float off = static_cast<float> (k) * 4.0f;
            decorPath.startNewSubPath (480.0f, 10.0f + off);
            decorPath.lineTo (562.0f - off, 10.0f + off);
            decorPath.lineTo (578.0f - off, 26.0f + off);
            decorPath.lineTo (670.0f, 26.0f + off);
        }
        graphics.setColour (pal.subDecor);
        graphics.strokePath (decorPath, juce::PathStrokeType (1.4f));

        juce::Path hexPath;
        otokiri::addHexagonToPath (hexPath, 597.0f, 16.0f, 8.5f);
        graphics.setColour (pal.mainAccent);
        graphics.strokePath (hexPath, juce::PathStrokeType (1.5f));
    }

    // Header logo inside solid headerBandBg capsule plate (keeps cyan logo legible in Light themes)
    {
        const auto logoPlate = juce::Rectangle<float> (20.0f, 4.0f, 190.0f, 26.0f);
        graphics.setColour (pal.headerBandBg);
        graphics.fillRoundedRectangle (logoPlate, 13.0f);
        graphics.setColour (pal.textMain);
        graphics.drawRoundedRectangle (logoPlate, 13.0f, 1.5f);

        const auto logoImage = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
        if (! logoImage.isNull())
        {
            graphics.drawImageWithin (logoImage, 28, 6, 174, 22,
                                      juce::RectanglePlacement (juce::RectanglePlacement::centred));
        }
        else
        {
            graphics.setColour (pal.textInverted);
            graphics.setFont (themeFonts.getHeavyFontOptions (14.0f));
            graphics.drawText ("OtokiriScope", logoPlate.toNearestInt(), juce::Justification::centred);
        }
    }

    // Micro spec graphic line next to logo
    {
        const auto specRect = juce::Rectangle<float> (218.0f, 6.0f, 252.0f, 22.0f);
        graphics.setColour (pal.panelBg);
        graphics.fillRoundedRectangle (specRect, 11.0f);
        graphics.setColour (pal.subDecor);
        graphics.drawRoundedRectangle (specRect, 11.0f, 1.3f);
        graphics.setColour (pal.textMain);
        graphics.setFont (themeFonts.getNumericFontOptions (12.0f));
        graphics.drawFittedText ("4096-PT STFT // 75% OLA // VST3",
                                 specRect.reduced (6.0f, 0.0f).toNearestInt(),
                                 juce::Justification::centred, 1, 0.92f);
    }

    enum class CapFont { Numeric, Heavy, Japanese };

    // Capsule button helper (SD-Verb Y2K style: 1.5px solid border, pill corners)
    const auto drawCapsuleButton = [&] (juce::Rectangle<float> bounds, const juce::String& btnText,
                                        bool active, bool disabled = false,
                                        CapFont fontKind = CapFont::Numeric, float explicitFontSize = 13.5f)
    {
        const float corner = bounds.getHeight() * 0.5f;
        if (disabled)
        {
            graphics.setColour (pal.panelBg);
            graphics.fillRoundedRectangle (bounds, corner);
            graphics.setColour (pal.subDecor);
            graphics.drawRoundedRectangle (bounds, corner, 1.2f);
            graphics.setColour (pal.textMain.withAlpha (0.45f));
        }
        else if (active)
        {
            graphics.setColour (pal.mainAccent);
            graphics.fillRoundedRectangle (bounds, corner);
            graphics.setColour (pal.mainAccent);
            graphics.drawRoundedRectangle (bounds, corner, 1.5f);
            graphics.setColour (pal.textInverted);
        }
        else
        {
            graphics.setColour (pal.baseBg);
            graphics.fillRoundedRectangle (bounds, corner);
            graphics.setColour (pal.mainAccent);
            graphics.drawRoundedRectangle (bounds, corner, 1.5f);
            graphics.setColour (pal.textMain);
        }

        const auto fOpt = fontKind == CapFont::Heavy    ? themeFonts.getHeavyFontOptions (explicitFontSize)
                        : fontKind == CapFont::Japanese ? themeFonts.getJapaneseFontOptions (explicitFontSize)
                                                        : themeFonts.getNumericFontOptions (explicitFontSize);
        graphics.setFont (fOpt);
        graphics.drawFittedText (btnText, bounds.reduced (5.0f, 0.0f).toNearestInt(),
                                 juce::Justification::centred, 1, 0.88f);
    };

    // Theme toggle buttons at top-right (matching SD-Verb)
    drawCapsuleButton ({ 678.0f, 5.0f, 64.0f, 24.0f }, isDarkTheme ? "DARK" : "LIGHT", false, false, CapFont::Heavy, 12.0f);
    drawCapsuleButton ({ 748.0f, 5.0f, 65.0f, 24.0f }, isCyanTheme ? "CYAN" : "ORANGE", true, false, CapFont::Heavy, 12.0f);

    // Scope section capsule header badges (y = 36, height = 24)
    drawCapsuleButton ({  20.0f, 36.0f, 200.0f, 24.0f }, text (u8"定位 / PANNING"), true, false, CapFont::Japanese, 14.0f);
    drawCapsuleButton ({ 615.0f, 36.0f, 196.0f, 24.0f }, text (u8"奥行き / DEPTH"), true, false, CapFont::Japanese, 14.0f);

    // 4 dot rings + subtle Y2K accent rule across PANNING header gap
    {
        for (int i = 0; i < 4; ++i)
        {
            const float cx = 232.0f + static_cast<float> (i) * 12.0f;
            const float cy = 48.0f;
            graphics.setColour (pal.mainAccent);
            if (i == 0)
                graphics.fillEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
            else
                graphics.drawEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f, 1.5f);
        }
        graphics.setColour (pal.subDecor);
        graphics.drawHorizontalLine (48, 280.0f, 444.0f);
        graphics.setColour (pal.textMain.withAlpha (0.7f));
        graphics.setFont (themeFonts.getNumericFontOptions (11.5f));
        graphics.drawText ("L - C - R // STFT SPECTRUM", 448, 40, 132, 16, juce::Justification::right);
    }

    const auto leftArea = juce::Rectangle<int> (20, 68, 560, 340);
    const auto rightArea = juce::Rectangle<int> (615, 68, 196, 340);

    const auto* centreParam = processor.parameters.getRawParameterValue ("positionCentre");
    const auto* widthParam = processor.parameters.getRawParameterValue ("positionWidth");
    const auto* freqCentreParam = processor.parameters.getRawParameterValue ("frequencyCentre");
    const auto* freqWidthParam = processor.parameters.getRawParameterValue ("frequencyWidth");
    const auto* depthCentreParam = processor.parameters.getRawParameterValue ("depthCentre");
    const auto* depthWidthParam = processor.parameters.getRawParameterValue ("depthWidth");

    const auto centre = centreParam != nullptr ? centreParam->load() : 0.0f;
    const auto width = widthParam != nullptr ? widthParam->load() : 0.55f;
    const auto freqCentre = freqCentreParam != nullptr ? freqCentreParam->load() : 0.5f;
    const auto freqWidth = freqWidthParam != nullptr ? freqWidthParam->load() : 0.67f;
    const auto depthCentre = depthCentreParam != nullptr ? depthCentreParam->load() : 0.5f;
    const auto depthWidth = depthWidthParam != nullptr ? depthWidthParam->load() : 1.0f;

    const auto* invertParam = processor.parameters.getRawParameterValue ("invertArea");
    const bool invert = invertParam != nullptr && invertParam->load() > 0.5f;

    const auto* noVisualParam = processor.parameters.getRawParameterValue ("noVisual");
    const bool noVisual = noVisualParam != nullptr && noVisualParam->load() > 0.5f;

    // Draw scope screen
    auto drawScopeScreen = [&] (juce::Rectangle<int> area, bool isDepth,
                                const juce::Image& heatmapImg)
    {
        graphics.setColour (pal.scopeBg);
        graphics.fillRect (area);

        if (! noVisual)
            graphics.drawImage (heatmapImg, area.toFloat(), juce::RectanglePlacement::stretchToFit);

        // Grid lines
        graphics.setColour (pal.gridMinor);
        for (const auto fraction : { 0.125f, 0.25f, 0.375f, 0.625f, 0.75f, 0.875f })
            graphics.drawVerticalLine ((int) std::round (area.getX() + area.getWidth() * fraction),
                                       (float) area.getY(), (float) area.getBottom());

        graphics.setColour (pal.gridMajor);
        for (const auto fraction : { 0.50f })
            graphics.drawVerticalLine ((int) std::round (area.getX() + area.getWidth() * fraction),
                                       (float) area.getY(), (float) area.getBottom());

        const auto nyquist = processor.getAnalysisSampleRate() * 0.5;
        for (const auto freq : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            if (freq > nyquist)
                continue;
            const auto fraction = std::log (freq / 20.0) / std::log (nyquist / 20.0);
            const auto y = (int) std::round (area.getBottom() - fraction * area.getHeight());
            graphics.setColour (freq == 1000.0 || freq == 10000.0 ? pal.gridMajor : pal.gridMinor);
            graphics.drawHorizontalLine (y, (float) area.getX(), (float) area.getRight());
        }

        // Crisp 1.5px solid outer border
        graphics.setColour (pal.textMain);
        graphics.drawRect (area.toFloat(), 1.5f);

        // Clip selection rectangle, labels, and watermarks strictly inside scope area
        {
            juce::Graphics::ScopedSaveState scopeClipState (graphics);
            graphics.reduceClipRegion (area);

            // Selection rectangle (derived uniformly from APVTS + positionScale warp)
            const auto normRect = getScopeNormalizedRect (isDepth ? 2 : 1);
            const auto selRect = juce::Rectangle<int> (
                (int) std::round (area.getX() + normRect.getX() * area.getWidth()),
                (int) std::round (area.getY() + normRect.getY() * area.getHeight()),
                (int) std::round (normRect.getWidth() * area.getWidth()),
                (int) std::round (normRect.getHeight() * area.getHeight()));

            if (invert)
            {
                const auto cutFill = juce::Colour (0x55ff2222);
                const auto cutBorder = juce::Colour (0xffff3333);
                graphics.setColour (cutFill);
                graphics.fillRect (selRect);
                graphics.setColour (cutBorder);
                graphics.drawRect (selRect, 2);

                if (selRect.getWidth() >= 36 && selRect.getHeight() >= 16)
                {
                    const auto badgeRect = juce::Rectangle<float> ((float) selRect.getX() + 3.0f, (float) selRect.getY() + 3.0f, 40.0f, 16.0f);
                    graphics.setColour (cutBorder);
                    graphics.fillRoundedRectangle (badgeRect, 8.0f);
                    graphics.setColour (juce::Colours::white);
                    graphics.setFont (themeFonts.getJapaneseFontOptions (11.5f));
                    graphics.drawText (text (u8"消去"), badgeRect.toNearestInt(), juce::Justification::centred);
                }

                graphics.setColour (juce::Colour (0xeeff4444));
                graphics.setFont (themeFonts.getJapaneseFontOptions (12.0f));
                graphics.drawText (text (u8"【反転: 枠内消去】"), area.getRight() - 135, area.getY() + 4, 130, 16,
                                   juce::Justification::right);
            }
            else
            {
                graphics.setColour (pal.selectionFill);
                graphics.fillRect (selRect);
                graphics.setColour (pal.selectionBorder);
                graphics.drawRect (selRect, 2);
            }

            // Frequency labels inside screen
            graphics.setFont (themeFonts.getNumericFontOptions (11.5f));
            const auto labelX = area.getX() + 5;
            for (const auto item : { std::pair<double, const char*> { 20000.0, "20k" },
                                     { 10000.0, "10k" }, { 5000.0, "5k" },
                                     { 1000.0, "1k" }, { 100.0, "100" } })
            {
                if (item.first > nyquist)
                    continue;
                const auto fraction = std::log (item.first / 20.0) / std::log (nyquist / 20.0);
                const auto y = (int) std::round (area.getBottom() - fraction * area.getHeight());
                const auto lblRect = juce::Rectangle<float> ((float) labelX - 2.0f, (float) y - 8.5f, 34.0f, 16.0f);
                graphics.setColour (pal.scopeBg);
                graphics.fillRoundedRectangle (lblRect, 4.0f);
                graphics.setColour (pal.gridMinor);
                graphics.drawRoundedRectangle (lblRect, 4.0f, 1.0f);
                graphics.setColour (juce::Colours::white);
                graphics.drawText (item.second, labelX, y - 8, 30, 15, juce::Justification::centred);
            }

            // Watermark labels L/R or F/B
            graphics.setColour (pal.mainAccent.withAlpha (0.35f));
            graphics.setFont (themeFonts.getHeavyFontOptions (26.0f));
            graphics.drawText (isDepth ? "F" : "L", area.getX() + 6, area.getBottom() - 40, 40, 36,
                               juce::Justification::left);
            graphics.drawText (isDepth ? "B" : "R", area.getRight() - 46, area.getBottom() - 40, 40, 36,
                               juce::Justification::right);
        }

        // Scale labels below screen (y = 409, height = 12)
        graphics.setColour (pal.textMain.withAlpha (0.85f));
        graphics.setFont (themeFonts.getNumericFontOptions (10.5f));
        const auto scaleLabels = isDepth ? std::array<const char*, 5> { "0", "25", "50", "75", "100" }
                                         : std::array<const char*, 5> { "-1", "-0.5", "0", "0.5", "1" };
        for (int i = 0; i < 5; ++i)
        {
            const int labelW = 28;
            graphics.drawText (scaleLabels[(size_t) i],
                               area.getX() + i * (area.getWidth() - labelW) / 4,
                               area.getBottom() + 1, labelW, 12, juce::Justification::centred);
        }
    };

    drawScopeScreen (leftArea, false, panImage);
    drawScopeScreen (rightArea, true, depthImage);

    // Control panel (y = 422 onwards)
    graphics.setColour (pal.panelBg);
    graphics.fillRect (0, 422, (int) designWidth, 190);

    // Status bar (y = 422 to 444)
    graphics.setColour (pal.baseBg);
    graphics.fillRect (0, 422, (int) designWidth, 22);
    graphics.setColour (pal.subDecor);
    graphics.drawHorizontalLine (422, 0.0f, designWidth);
    graphics.drawHorizontalLine (444, 0.0f, designWidth);

    // Formatted frequency and pan text
    const auto nyquist = processor.getAnalysisSampleRate() * 0.5;
    const auto lowFraction = juce::jlimit (0.0f, 1.0f, freqCentre - freqWidth * 0.5f);
    const auto highFraction = juce::jlimit (0.0f, 1.0f, freqCentre + freqWidth * 0.5f);
    const auto lowHz = 20.0 * std::pow (juce::jmax (20.0, nyquist) / 20.0, (double) lowFraction);
    const auto highHz = 20.0 * std::pow (juce::jmax (20.0, nyquist) / 20.0, (double) highFraction);

    const auto formatHz = [nyquist] (double hz) -> juce::String
    {
        if (hz >= nyquist - 60.0)
            return juce::String (nyquist / 1000.0, 1) + " kHz";
        if (hz >= 10000.0)
            return juce::String (hz / 1000.0, 1) + " kHz";
        if (hz >= 1000.0)
            return juce::String (hz / 1000.0, 2) + " kHz";
        return juce::String ((int) std::round (hz)) + " Hz";
    };

    const auto formatPan = [] (float p) -> juce::String
    {
        if (std::abs (p) < 0.01f)
            return "Center";
        if (p < 0.0f)
            return "L " + juce::String (-p, 2);
        return "R " + juce::String (p, 2);
    };

    const auto modePrefix = invert ? text (u8"【反転】 ") : juce::String();
    graphics.setColour (invert ? juce::Colour (0xffff4444) : pal.textMain);
    graphics.setFont (themeFonts.getJapaneseFontOptions (14.0f));
    const auto freqStatus = text (u8"周波数: ") + formatHz (lowHz) + " - " + formatHz (highHz)
                          + " (" + juce::String (freqWidth * 100.0f, 0) + "%)";
    const auto panStatus = text (u8"定位: ") + formatPan (centre) + " (" + text (u8"幅 ")
                         + juce::String (width * 100.0f, 0) + "%)";
    const auto depthStatus = text (u8"奥行: ") + juce::String (depthCentre * 100.0f, 0) + "% ("
                           + text (u8"幅 ") + juce::String (depthWidth * 100.0f, 0) + "%)";

    graphics.drawText (modePrefix + freqStatus + "   |   " + panStatus, 20, 424, 570, 19, juce::Justification::left);
    graphics.setColour (pal.textMain);
    graphics.drawText (depthStatus, 615, 424, 196, 19, juce::Justification::left);

    // Preset action row aligned cleanly under the two scope screens (y = 449, height = 26)
    drawCapsuleButton ({  20.0f, 449.0f, 174.0f, 26.0f }, text (u8"定位最大化"), false, false, CapFont::Japanese, 14.0f);
    drawCapsuleButton ({ 213.0f, 449.0f, 174.0f, 26.0f }, text (u8"定位中央"), false, false, CapFont::Japanese, 14.0f);
    drawCapsuleButton ({ 406.0f, 449.0f, 174.0f, 26.0f }, text (u8"周波数最大化"), false, false, CapFont::Japanese, 14.0f);
    drawCapsuleButton ({ 615.0f, 449.0f, 196.0f, 26.0f }, text (u8"奥行最大化"), false, false, CapFont::Japanese, 14.0f);

    // Crisp vertical column dividers for sliders & toggles
    graphics.setColour (pal.subDecor);
    graphics.drawVerticalLine (346, 482.0f, 566.0f);
    graphics.drawVerticalLine (678, 482.0f, 566.0f);
    graphics.drawHorizontalLine (568, 20.0f, 811.0f);

    // Labels for sliders (larger crisp text, aligned cleanly with 160px sliders + % readouts)
    graphics.setColour (pal.textMain);
    graphics.setFont (themeFonts.getJapaneseFontOptions (14.5f));
    graphics.drawText (text (u8"抽出強度"),       20, 485, 104, 22, juce::Justification::left);
    graphics.drawText (text (u8"境界の滑らかさ"), 20, 513, 108, 22, juce::Justification::left);
    graphics.drawText (text (u8"残響抑制"),       20, 541, 104, 22, juce::Justification::left);
    graphics.drawText (text (u8"再生音量"),      358, 485, 100, 22, juce::Justification::left);
    graphics.drawText (text (u8"定位スケール"),  358, 513, 102, 22, juce::Justification::left);
    graphics.drawText (text (u8"カラースケール"),358, 541, 104, 22, juce::Justification::left);

    const auto drawHorizontalSlider = [&] (float sx, float sy, const char* paramId, float defaultVal)
    {
        const auto* valPtr = processor.parameters.getRawParameterValue (paramId);
        const float norm = juce::jlimit (0.0f, 1.0f, valPtr != nullptr ? valPtr->load() : defaultVal);
        const float sliderW = 160.0f;
        const auto trackRect = juce::Rectangle<float> (sx, sy - 4.0f, sliderW, 8.0f);
        graphics.setColour (pal.baseBg);
        graphics.fillRoundedRectangle (trackRect, 4.0f);
        graphics.setColour (pal.subDecor);
        graphics.drawRoundedRectangle (trackRect, 4.0f, 1.2f);

        const float fillW = norm * sliderW;
        if (fillW > 1.0f)
        {
            graphics.setColour (pal.mainAccent);
            graphics.fillRoundedRectangle (sx, sy - 4.0f, fillW, 8.0f, 4.0f);
        }

        const float knobX = sx + fillW;
        const auto knobRect = juce::Rectangle<float> (knobX - 6.0f, sy - 9.0f, 12.0f, 18.0f);
        graphics.setColour (pal.baseBg);
        graphics.fillRoundedRectangle (knobRect, 5.0f);
        graphics.setColour (pal.mainAccent);
        graphics.drawRoundedRectangle (knobRect, 5.0f, 1.6f);

        // Numeric percentage readout
        graphics.setColour (pal.textMain.withAlpha (0.85f));
        graphics.setFont (themeFonts.getNumericFontOptions (13.0f));
        graphics.drawText (juce::String ((int) std::round (norm * 100.0f)) + "%",
                           (int) (sx + sliderW + 8.0f), (int) (sy - 10.0f), 42, 20, juce::Justification::right);
    };

    // Left sliders (Extraction amount, Mask softness, Reverb reduction)
    drawHorizontalSlider (128.0f, 496.0f, "extractionAmount", 1.0f);
    drawHorizontalSlider (128.0f, 524.0f, "maskSoftness", 0.15f);
    drawHorizontalSlider (128.0f, 552.0f, "reverbReduction", 0.0f);

    // Right sliders (Output volume, Position scale, Colour scale)
    drawHorizontalSlider (462.0f, 496.0f, "outputVolume", 1.0f);
    drawHorizontalSlider (462.0f, 524.0f, "positionScale", 0.5f);
    drawHorizontalSlider (462.0f, 552.0f, "colourScale", 0.5f);

    // Checkboxes (Column 3: x = 690..812, row pitch = 22px)
    for (const auto& item : { std::pair<juce::String, int> { text (u8"定位固定"), 482 },
                              { text (u8"周波数固定"), 504 },
                              { text (u8"抽出エリア反転"), 526 },
                              { text (u8"ビジュアルなし"), 548 } })
    {
        const auto* id = item.second == 482 ? "positionLock"
                       : item.second == 504 ? "frequencyLock"
                       : item.second == 526 ? "invertArea" : "noVisual";
        const auto* value = processor.parameters.getRawParameterValue (id);
        const bool isChecked = value != nullptr && value->load() > 0.5f;
        const auto boxRect = juce::Rectangle<float> (690.0f, (float) item.second, 16.0f, 16.0f);

        if (isChecked)
        {
            const auto fillCol = item.second == 526 ? juce::Colour (0xffff3333) : pal.mainAccent;
            graphics.setColour (fillCol);
            graphics.fillRoundedRectangle (boxRect, 3.5f);
            graphics.setColour (pal.textInverted);
            graphics.fillEllipse (boxRect.reduced (4.5f));
        }
        else
        {
            graphics.setColour (pal.baseBg);
            graphics.fillRoundedRectangle (boxRect, 3.5f);
            graphics.setColour (pal.mainAccent);
            graphics.drawRoundedRectangle (boxRect, 3.5f, 1.5f);
        }

        graphics.setColour (pal.textMain);
        graphics.setFont (themeFonts.getJapaneseFontOptions (13.5f));
        graphics.drawText (item.first, 712, item.second - 2, 102, 20, juce::Justification::left);
    }

    // Bottom transport bar (y = 574, height = 28)
    // "Return to start" / "Play/Stop" buttons are display-only; host transport cannot be controlled from plugin UI.
    drawCapsuleButton ({  94.0f, 574.0f,  78.0f, 28.0f }, text (u8"先頭へ"), false, true, CapFont::Japanese, 13.5f);
    drawCapsuleButton ({ 180.0f, 574.0f, 100.0f, 28.0f }, text (u8"再生 / 停止"), false, true, CapFont::Japanese, 13.5f);
    drawCapsuleButton ({ 288.0f, 574.0f,  80.0f, 28.0f }, isSlotB ? text (u8"Slot B") : text (u8"Slot A"), isSlotB, false, CapFont::Numeric, 14.0f);
    drawCapsuleButton ({ 376.0f, 574.0f, 112.0f, 28.0f }, text (u8"プリセット ▼"), false, false, CapFont::Japanese, 13.5f);

    const auto playInfo = processor.getPlayheadInfo();
    const auto rateText = juce::String (processor.getAnalysisSampleRate(), 0) + " Hz";

    const int totalSecs = (int) playInfo.timeSeconds;
    const int mins = totalSecs / 60;
    const double secs = playInfo.timeSeconds - mins * 60;
    const auto timeText = juce::String::formatted ("%02d:%04.1f", mins, secs);
    const auto bpmText = juce::String (playInfo.bpm, 1) + " BPM ("
                       + juce::String (playInfo.timeSigNumerator) + "/"
                       + juce::String (playInfo.timeSigDenominator) + ")";
    const auto transportText = playInfo.isPlaying ? text (u8"再生中") : text (u8"停止中");

    graphics.setColour (pal.textMain);
    graphics.setFont (themeFonts.getNumericFontOptions (14.0f));
    graphics.drawText (rateText, 20, 578, 72, 20, juce::Justification::left);

    // Host timeline & tempo status
    const auto hostInfoText = bpmText + "  |  " + timeText;
    graphics.drawText (hostInfoText, 498, 578, 226, 20, juce::Justification::left);
    graphics.setColour (playInfo.isPlaying ? pal.mainAccent : pal.textMain.withAlpha (0.65f));
    graphics.setFont (themeFonts.getJapaneseFontOptions (14.5f));
    graphics.drawText (transportText, 730, 578, 81, 20, juce::Justification::right);
}

void OtokirisAudioProcessorEditor::resized()
{
}

void OtokirisAudioProcessorEditor::applyPreset (int presetId)
{
    const double nyquist = processor.getAnalysisSampleRate() * 0.5;
    const auto hzToNorm = [nyquist] (double hz) -> float
    {
        return juce::jlimit (0.0f, 1.0f, (float) (std::log (juce::jmax (20.0, hz) / 20.0)
                                                  / std::log (juce::jmax (20.0, nyquist) / 20.0)));
    };

    const auto setParam = [this] (const char* id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
    };

    switch (presetId)
    {
        case 1: // Vocal Extract (Center)
        {
            const float low = hzToNorm (220.0);
            const float high = hzToNorm (8000.0);
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 0.32f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.20f);
            setParam ("depthWidth", 0.40f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 2: // Vocal Cut / Karaoke (Invert Center)
        {
            const float low = hzToNorm (220.0);
            const float high = hzToNorm (8000.0);
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 0.32f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.20f);
            setParam ("depthWidth", 0.40f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (1.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 3: // Bass Extract
        {
            const float low = hzToNorm (30.0);
            const float high = hzToNorm (320.0);
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 0.28f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.15f);
            setParam ("depthWidth", 0.35f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 4: // Guitar Left
        {
            const float low = hzToNorm (150.0);
            const float high = hzToNorm (6500.0);
            setParam ("positionCentre", -0.65f);
            setParam ("positionWidth", 0.42f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.30f);
            setParam ("depthWidth", 0.60f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 5: // Guitar Right
        {
            const float low = hzToNorm (150.0);
            const float high = hzToNorm (6500.0);
            setParam ("positionCentre", 0.65f);
            setParam ("positionWidth", 0.42f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.30f);
            setParam ("depthWidth", 0.60f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 6: // Snare / Drums
        {
            const float low = hzToNorm (120.0);
            const float high = hzToNorm (12000.0);
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 0.45f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.35f);
            setParam ("depthWidth", 0.70f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 7: // High Arpeggio (1.2kHz - Nyquist)
        {
            const float low = hzToNorm (1200.0);
            const float high = 1.0f; // up to Nyquist
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 1.0f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.5f);
            setParam ("depthWidth", 1.0f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 8: // Ultra High / Air (3.5kHz - Nyquist)
        {
            const float low = hzToNorm (3500.0);
            const float high = 1.0f; // up to Nyquist
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 1.0f);
            setParam ("frequencyCentre", (low + high) * 0.5f);
            setParam ("frequencyWidth", high - low);
            setParam ("depthCentre", 0.5f);
            setParam ("depthWidth", 1.0f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        case 9: // Reset All (Full spectrum & full pan)
        {
            setParam ("positionCentre", 0.0f);
            setParam ("positionWidth", 1.0f);
            setParam ("frequencyCentre", 0.5f);
            setParam ("frequencyWidth", 1.0f);
            setParam ("depthCentre", 0.5f);
            setParam ("depthWidth", 1.0f);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.0f);
                p->endChangeGesture();
            }
            break;
        }
        default:
            break;
    }
    repaint();
}

void OtokirisAudioProcessorEditor::mouseDown (const juce::MouseEvent& event)
{
    if (! event.mods.isLeftButtonDown() || event.mods.isPopupMenu())
        return;

    const auto scale = juce::jmin (getWidth() / 825.0f, getHeight() / 612.0f);
    const auto point = (event.position - juce::Point<float> ((getWidth() - 825.0f * scale) * 0.5f,
                                                              (getHeight() - 612.0f * scale) * 0.5f)) / scale;
    const auto setParameter = [this] (const char* id, float value, bool withGesture = true)
    {
        if (auto* parameter = processor.parameters.getParameter (id))
        {
            if (withGesture)
                parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            if (withGesture)
                parameter->endChangeGesture();
        }
    };
    const auto toggleParameter = [this] (const char* id)
    {
        if (auto* parameter = processor.parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getValue() > 0.5f ? 0.0f : 1.0f);
            parameter->endChangeGesture();
        }
    };

    const auto getParamVal = [this] (const char* id) -> float
    {
        if (auto* parameter = processor.parameters.getRawParameterValue (id))
            return parameter->load();
        return 0.0f;
    };

    // Theme toggle buttons (top-right, y = 5, height = 24)
    if (juce::Rectangle<float> (678.0f, 5.0f, 64.0f, 24.0f).contains (point))
    {
        isDarkTheme = ! isDarkTheme;
        processor.setDarkTheme (isDarkTheme);
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (748.0f, 5.0f, 65.0f, 24.0f).contains (point))
    {
        isCyanTheme = ! isCyanTheme;
        processor.setCyanTheme (isCyanTheme);
        repaint();
        return;
    }

    // Preset buttons (y = 449, height = 26)
    if (juce::Rectangle<float> (20.0f, 449.0f, 174.0f, 26.0f).contains (point))
    {
        const float currentW = getParamVal ("positionWidth");
        const float currentC = getParamVal ("positionCentre");
        if (currentW >= 0.98f)
        {
            setParameter ("positionCentre", savedBtnPosCentre);
            setParameter ("positionWidth", savedBtnPosWidth);
        }
        else
        {
            savedBtnPosCentre = currentC;
            savedBtnPosWidth = currentW;
            setParameter ("positionCentre", 0.0f);
            setParameter ("positionWidth", 1.0f);
        }
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (213.0f, 449.0f, 174.0f, 26.0f).contains (point))
    {
        setParameter ("positionCentre", 0.0f);
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (406.0f, 449.0f, 174.0f, 26.0f).contains (point))
    {
        const float currentW = getParamVal ("frequencyWidth");
        const float currentC = getParamVal ("frequencyCentre");
        if (currentW >= 0.98f)
        {
            setParameter ("frequencyCentre", savedBtnFreqCentre);
            setParameter ("frequencyWidth", savedBtnFreqWidth);
        }
        else
        {
            savedBtnFreqCentre = currentC;
            savedBtnFreqWidth = currentW;
            setParameter ("frequencyCentre", 0.5f);
            setParameter ("frequencyWidth", 1.0f);
        }
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (615.0f, 449.0f, 196.0f, 26.0f).contains (point))
    {
        const float currentW = getParamVal ("depthWidth");
        const float currentC = getParamVal ("depthCentre");
        if (currentW >= 0.98f)
        {
            setParameter ("depthCentre", savedBtnDepthCentre);
            setParameter ("depthWidth", savedBtnDepthWidth);
        }
        else
        {
            savedBtnDepthCentre = currentC;
            savedBtnDepthWidth = currentW;
            setParameter ("depthCentre", 0.5f);
            setParameter ("depthWidth", 1.0f);
        }
        repaint();
        return;
    }

    // Checkboxes (y = 482, 504, 526, 548)
    else if (juce::Rectangle<float> (690.0f, 480.0f, 124.0f, 20.0f).contains (point))
    {
        toggleParameter ("positionLock");
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (690.0f, 502.0f, 124.0f, 20.0f).contains (point))
    {
        toggleParameter ("frequencyLock");
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (690.0f, 524.0f, 124.0f, 20.0f).contains (point))
    {
        toggleParameter ("invertArea");
        repaint();
        return;
    }
    else if (juce::Rectangle<float> (690.0f, 546.0f, 124.0f, 20.0f).contains (point))
    {
        toggleParameter ("noVisual");
        repaint();
        return;
    }

    // A/B switch button
    else if (juce::Rectangle<float> (288.0f, 574.0f, 80.0f, 28.0f).contains (point))
    {
        auto captureSnapshot = [&] () -> OtokirisAudioProcessor::StateSnapshot
        {
            OtokirisAudioProcessor::StateSnapshot dst;
            dst.posCentre    = getParamVal ("positionCentre");
            dst.posWidth     = getParamVal ("positionWidth");
            dst.freqCentre   = getParamVal ("frequencyCentre");
            dst.freqWidth    = getParamVal ("frequencyWidth");
            dst.depthCentre  = getParamVal ("depthCentre");
            dst.depthWidth   = getParamVal ("depthWidth");
            dst.extAmount    = getParamVal ("extractionAmount");
            dst.maskSoftness = getParamVal ("maskSoftness");
            dst.reverbRed    = getParamVal ("reverbReduction");
            dst.outputVol    = getParamVal ("outputVolume");
            dst.invert       = getParamVal ("invertArea") > 0.5f;
            dst.hasValue     = true;
            return dst;
        };

        auto loadSnapshot = [&] (const OtokirisAudioProcessor::StateSnapshot& src)
        {
            if (! src.hasValue)
                return;
            setParameter ("positionCentre",   src.posCentre);
            setParameter ("positionWidth",    src.posWidth);
            setParameter ("frequencyCentre",  src.freqCentre);
            setParameter ("frequencyWidth",   src.freqWidth);
            setParameter ("depthCentre",      src.depthCentre);
            setParameter ("depthWidth",       src.depthWidth);
            setParameter ("extractionAmount", src.extAmount);
            setParameter ("maskSoftness",     src.maskSoftness);
            setParameter ("reverbReduction",  src.reverbRed);
            setParameter ("outputVolume",     src.outputVol);
            if (auto* p = processor.parameters.getParameter ("invertArea"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (src.invert ? 1.0f : 0.0f);
                p->endChangeGesture();
            }
        };

        if (! isSlotB)
        {
            processor.setAbSlot (false, captureSnapshot());
            loadSnapshot (processor.getAbSlot (true));
            isSlotB = true;
        }
        else
        {
            processor.setAbSlot (true, captureSnapshot());
            loadSnapshot (processor.getAbSlot (false));
            isSlotB = false;
        }
        processor.setAbSlotB (isSlotB);
        repaint();
        return;
    }

    // Preset dropdown menu
    else if (juce::Rectangle<float> (376.0f, 574.0f, 112.0f, 28.0f).contains (point))
    {
        juce::PopupMenu menu;
        menu.addItem (1, text (u8"1. ボーカル抽出 (Center 220Hz-8kHz)"));
        menu.addItem (2, text (u8"2. ボーカル除去 / カラオケ (Invert Center)"));
        menu.addItem (3, text (u8"3. ベース抽出 (Center 30Hz-320Hz)"));
        menu.addItem (4, text (u8"4. ギター L (Left 150Hz-6.5kHz)"));
        menu.addItem (5, text (u8"5. ギター R (Right 150Hz-6.5kHz)"));
        menu.addItem (6, text (u8"6. ドラム / スネア (120Hz-12kHz)"));
        menu.addItem (7, text (u8"7. 高音 / アルペジオ (1.2kHz-Nyquist)"));
        menu.addItem (8, text (u8"8. 超高音 / エアー感 (3.5kHz-Nyquist)"));
        menu.addSeparator();
        menu.addItem (9, text (u8"9. 全体リセット (All-Pass)"));
        juce::Component::SafePointer<OtokirisAudioProcessorEditor> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options(), [safeThis] (int result) {
            if (safeThis != nullptr && result > 0)
                safeThis->applyPreset (result);
        });
        return;
    }

    // Sliders (width = 160px)
    else if (juce::Rectangle<float> (128.0f, 486.0f, 160.0f, 20.0f).contains (point))
        activeControl = 4;
    else if (juce::Rectangle<float> (128.0f, 514.0f, 160.0f, 20.0f).contains (point))
        activeControl = 5;
    else if (juce::Rectangle<float> (128.0f, 542.0f, 160.0f, 20.0f).contains (point))
        activeControl = 6;
    else if (juce::Rectangle<float> (462.0f, 486.0f, 160.0f, 20.0f).contains (point))
        activeControl = 1;
    else if (juce::Rectangle<float> (462.0f, 514.0f, 160.0f, 20.0f).contains (point))
        activeControl = 2;
    else if (juce::Rectangle<float> (462.0f, 542.0f, 160.0f, 20.0f).contains (point))
        activeControl = 3;
    else
        activeControl = 0;

    if (activeControl != 0)
    {
        const auto isAdvanced = activeControl >= 4;
        const auto sliderX = isAdvanced ? 128.0f : 462.0f;
        const auto value = juce::jlimit (0.0f, 1.0f, (point.x - sliderX) / 160.0f);
        const auto* id = activeControl == 1 ? "outputVolume"
                      : activeControl == 2 ? "positionScale"
                      : activeControl == 3 ? "colourScale"
                      : activeControl == 4 ? "extractionAmount"
                      : activeControl == 5 ? "maskSoftness" : "reverbReduction";
        if (auto* param = processor.parameters.getParameter (id))
            param->beginChangeGesture();
        setParameter (id, value, false);
        repaint();
        return;
    }

    // Scope selection rectangles
    const auto left = juce::Rectangle<float> (20.0f, 68.0f, 560.0f, 340.0f);
    const auto right = juce::Rectangle<float> (615.0f, 68.0f, 196.0f, 340.0f);
    activeScope = left.contains (point) ? 1 : (right.contains (point) ? 2 : 0);
    if (activeScope == 0)
        return;

    const auto positionLocked = processor.parameters.getRawParameterValue ("positionLock");
    const auto frequencyLocked = processor.parameters.getRawParameterValue ("frequencyLock");
    const auto scope = activeScope == 1 ? left : right;

    const auto normCurrent = getScopeNormalizedRect (activeScope);
    const auto current = juce::Rectangle<float> (
        scope.getX() + normCurrent.getX() * scope.getWidth(),
        scope.getY() + normCurrent.getY() * scope.getHeight(),
        normCurrent.getWidth() * scope.getWidth(),
        normCurrent.getHeight() * scope.getHeight());

    const auto margin = 10.0f;
    dragEdges = (std::abs (point.x - current.getX()) <= margin ? 1 : 0)
              | (std::abs (point.x - current.getRight()) <= margin ? 2 : 0)
              | (std::abs (point.y - current.getY()) <= margin ? 4 : 0)
              | (std::abs (point.y - current.getBottom()) <= margin ? 8 : 0);

    if (positionLocked != nullptr && positionLocked->load() > 0.5f)
        dragEdges &= ~3;
    if (frequencyLocked != nullptr && frequencyLocked->load() > 0.5f)
        dragEdges &= ~12;

    draggingPosition = current.expanded (margin, margin).contains (point);
    dragStart = point;
    dragAreaAtStart = normCurrent;

    // Begin automation gesture for all parameters modified by scope dragging
    if (draggingPosition)
    {
        const auto centreId = activeScope == 1 ? "positionCentre" : "depthCentre";
        const auto widthId  = activeScope == 1 ? "positionWidth"  : "depthWidth";
        for (const char* id : { centreId, widthId, "frequencyCentre", "frequencyWidth" })
            if (auto* p = processor.parameters.getParameter (id))
                p->beginChangeGesture();
    }
    else
    {
        activeScope = 0;
    }
}

void OtokirisAudioProcessorEditor::mouseDrag (const juce::MouseEvent& event)
{
    const auto scale = juce::jmin (getWidth() / 825.0f, getHeight() / 612.0f);
    const auto point = (event.position - juce::Point<float> ((getWidth() - 825.0f * scale) * 0.5f,
                                                              (getHeight() - 612.0f * scale) * 0.5f)) / scale;

    if (activeControl != 0)
    {
        const auto sliderX = activeControl >= 4 ? 128.0f : 462.0f;
        const auto value = juce::jlimit (0.0f, 1.0f, (point.x - sliderX) / 160.0f);
        const auto* id = activeControl == 1 ? "outputVolume"
                      : activeControl == 2 ? "positionScale"
                      : activeControl == 3 ? "colourScale"
                      : activeControl == 4 ? "extractionAmount"
                      : activeControl == 5 ? "maskSoftness" : "reverbReduction";
        if (auto* parameter = processor.parameters.getParameter (id))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        repaint();
        return;
    }

    if (! draggingPosition)
        return;

    const auto scope = activeScope == 1 ? juce::Rectangle<float> (20.0f, 68.0f, 560.0f, 340.0f)
                                        : juce::Rectangle<float> (615.0f, 68.0f, 196.0f, 340.0f);

    // Shift key enables fine precision tuning (0.2x drag speed)
    const float speed = event.mods.isShiftDown() ? 0.2f : 1.0f;
    const auto deltaX = ((point.x - dragStart.x) / scope.getWidth()) * speed;
    const auto deltaY = ((point.y - dragStart.y) / scope.getHeight()) * speed;

    auto area = dragAreaAtStart;

    if (dragEdges & 1) area.setLeft (area.getX() + deltaX);
    if (dragEdges & 2) area.setRight (area.getRight() + deltaX);
    if (dragEdges & 4) area.setTop (area.getY() + deltaY);
    if (dragEdges & 8) area.setBottom (area.getBottom() + deltaY);
    if (dragEdges == 0)
        area.setPosition (area.getX() + deltaX, area.getY() + deltaY);

    const bool posLocked = processor.parameters.getRawParameterValue ("positionLock") != nullptr
                        && processor.parameters.getRawParameterValue ("positionLock")->load() > 0.5f;
    const bool freqLocked = processor.parameters.getRawParameterValue ("frequencyLock") != nullptr
                         && processor.parameters.getRawParameterValue ("frequencyLock")->load() > 0.5f;

    if (posLocked)
        area.setX (dragAreaAtStart.getX());
    if (freqLocked)
        area.setY (dragAreaAtStart.getY());

    area = area.constrainedWithin (juce::Rectangle<float> (0.0f, 0.0f, 1.0f, 1.0f));

    // Magnetic edge snapping for easy boundary / Nyquist selection (skip snapped axis if locked)
    // Use setLeft/setTop during edge resizing so the opposite edge stays fixed (L1),
    // and setX/setY when moving the whole rectangle (dragEdges == 0).
    if (! freqLocked)
    {
        if (area.getY() < 0.02f)
        {
            if (dragEdges & 4)
                area.setTop (0.0f);
            else
                area.setY (0.0f);
        }
        if (area.getBottom() > 0.98f)
        {
            if (dragEdges & 8)
                area.setBottom (1.0f);
            else
                area.setY (1.0f - area.getHeight());
        }
    }
    if (! posLocked)
    {
        if (area.getX() < 0.02f)
        {
            if (dragEdges & 1)
                area.setLeft (0.0f);
            else
                area.setX (0.0f);
        }
        if (area.getRight() > 0.98f)
        {
            if (dragEdges & 2)
                area.setRight (1.0f);
            else
                area.setX (1.0f - area.getWidth());
        }
    }

    float centre = 0.0f;
    float width = area.getWidth();
    if (activeScope == 1)
    {
        const auto* sParam = processor.parameters.getRawParameterValue ("positionScale");
        const float posScale = sParam != nullptr ? sParam->load() : 0.5f;
        const float visPanL = area.getX() * 2.0f - 1.0f;
        const float visPanR = area.getRight() * 2.0f - 1.0f;
        const float physL = OtokirisAudioProcessor::unwarpPan (visPanL, posScale);
        const float physR = OtokirisAudioProcessor::unwarpPan (visPanR, posScale);
        centre = juce::jlimit (-1.0f, 1.0f, (physL + physR) * 0.5f);
        width  = juce::jlimit (0.05f, 1.0f, (physR - physL) * 0.5f);
    }
    else
    {
        centre = juce::jlimit (0.0f, 1.0f, area.getCentreX());
    }

    const auto centreId = activeScope == 1 ? "positionCentre" : "depthCentre";
    const auto widthId = activeScope == 1 ? "positionWidth" : "depthWidth";

    if (auto* parameter = processor.parameters.getParameter (centreId))
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (centre));
    if (auto* parameter = processor.parameters.getParameter (widthId))
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (width));
    if (auto* parameter = processor.parameters.getParameter ("frequencyCentre"))
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f - area.getCentreY()));
    if (auto* parameter = processor.parameters.getParameter ("frequencyWidth"))
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (area.getHeight()));

    repaint();
}

void OtokirisAudioProcessorEditor::mouseUp (const juce::MouseEvent&)
{
    // End automation gesture for scope drag parameters
    if (draggingPosition && activeScope != 0)
    {
        const auto centreId = activeScope == 1 ? "positionCentre" : "depthCentre";
        const auto widthId  = activeScope == 1 ? "positionWidth"  : "depthWidth";
        for (const char* id : { centreId, widthId, "frequencyCentre", "frequencyWidth" })
            if (auto* p = processor.parameters.getParameter (id))
                p->endChangeGesture();
    }

    // End automation gesture for slider control
    if (activeControl != 0)
    {
        const auto* id = activeControl == 1 ? "outputVolume"
                      : activeControl == 2 ? "positionScale"
                      : activeControl == 3 ? "colourScale"
                      : activeControl == 4 ? "extractionAmount"
                      : activeControl == 5 ? "maskSoftness" : "reverbReduction";
        if (auto* p = processor.parameters.getParameter (id))
            p->endChangeGesture();
    }

    draggingPosition = false;
    dragEdges = 0;
    activeScope = 0;
    activeControl = 0;
}

void OtokirisAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (! event.mods.isLeftButtonDown() || event.mods.isPopupMenu())
        return;

    // Close any gesture started by the first mouseDown before issuing discrete double-click gestures
    mouseUp (event);

    const auto scale = juce::jmin (getWidth() / 825.0f, getHeight() / 612.0f);
    const auto point = (event.position - juce::Point<float> ((getWidth() - 825.0f * scale) * 0.5f,
                                                              (getHeight() - 612.0f * scale) * 0.5f)) / scale;
    const auto left  = juce::Rectangle<float> (20.0f, 68.0f, 560.0f, 340.0f);
    const auto right = juce::Rectangle<float> (615.0f, 68.0f, 196.0f, 340.0f);

    const int scopeIdx = left.contains (point) ? 1 : (right.contains (point) ? 2 : 0);
    if (scopeIdx == 0)
        return; // Ignore double-clicks on buttons, sliders, and checkboxes (M2)

    const auto setParameter = [this] (const char* id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
    };

    const auto getParamVal = [this] (const char* id) -> float
    {
        if (auto* parameter = processor.parameters.getRawParameterValue (id))
            return parameter->load();
        return 0.0f;
    };

    if (scopeIdx == 1)
    {
        const float curW = getParamVal ("positionWidth");
        const float curC = getParamVal ("positionCentre");
        const float curFW = getParamVal ("frequencyWidth");
        const float curFC = getParamVal ("frequencyCentre");

        if (! hasSavedPosition)
        {
            savedPositionCentre = curC;
            savedPositionWidth = curW;
            savedPositionFreqCentre = curFC;
            savedPositionFreqWidth = curFW;
            hasSavedPosition = true;

            setParameter ("positionCentre", 0.0f);
            setParameter ("positionWidth", 1.0f);
            setParameter ("frequencyCentre", 0.5f);
            setParameter ("frequencyWidth", 1.0f);
        }
        else
        {
            setParameter ("positionCentre", savedPositionCentre);
            setParameter ("positionWidth", savedPositionWidth);
            setParameter ("frequencyCentre", savedPositionFreqCentre);
            setParameter ("frequencyWidth", savedPositionFreqWidth);
            hasSavedPosition = false;
        }
    }
    else if (scopeIdx == 2)
    {
        const float curW = getParamVal ("depthWidth");
        const float curC = getParamVal ("depthCentre");
        const float curFW = getParamVal ("frequencyWidth");
        const float curFC = getParamVal ("frequencyCentre");

        if (! hasSavedDepth)
        {
            savedDepthCentre = curC;
            savedDepthWidth = curW;
            savedDepthFreqCentre = curFC;
            savedDepthFreqWidth = curFW;
            hasSavedDepth = true;

            setParameter ("depthCentre", 0.5f);
            setParameter ("depthWidth", 1.0f);
            setParameter ("frequencyCentre", 0.5f);
            setParameter ("frequencyWidth", 1.0f);
        }
        else
        {
            setParameter ("depthCentre", savedDepthCentre);
            setParameter ("depthWidth", savedDepthWidth);
            setParameter ("frequencyCentre", savedDepthFreqCentre);
            setParameter ("frequencyWidth", savedDepthFreqWidth);
            hasSavedDepth = false;
        }
    }

    repaint();
}
