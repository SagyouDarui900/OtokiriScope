#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

OtokirisAudioProcessor::OtokirisAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputFifo[0].resize (fftSize, 0.0f);
    inputFifo[1].resize (fftSize, 0.0f);
    outputOlaBuffer[0].resize (olaBufferSize, 0.0f);
    outputOlaBuffer[1].resize (olaBufferSize, 0.0f);
    bypassDelayBuffer[0].resize (fftSize - 1, 0.0f);
    bypassDelayBuffer[1].resize (fftSize - 1, 0.0f);

    pOutputVolume     = parameters.getRawParameterValue ("outputVolume");
    pPositionScale    = parameters.getRawParameterValue ("positionScale");
    pColourScale      = parameters.getRawParameterValue ("colourScale");
    pPositionCentre   = parameters.getRawParameterValue ("positionCentre");
    pPositionWidth    = parameters.getRawParameterValue ("positionWidth");
    pFrequencyCentre  = parameters.getRawParameterValue ("frequencyCentre");
    pFrequencyWidth   = parameters.getRawParameterValue ("frequencyWidth");
    pDepthCentre      = parameters.getRawParameterValue ("depthCentre");
    pDepthWidth       = parameters.getRawParameterValue ("depthWidth");
    pPositionLock     = parameters.getRawParameterValue ("positionLock");
    pFrequencyLock    = parameters.getRawParameterValue ("frequencyLock");
    pInvertArea       = parameters.getRawParameterValue ("invertArea");
    pNoVisual         = parameters.getRawParameterValue ("noVisual");
    pExtractionAmount = parameters.getRawParameterValue ("extractionAmount");
    pMaskSoftness     = parameters.getRawParameterValue ("maskSoftness");
    pReverbReduction  = parameters.getRawParameterValue ("reverbReduction");

    updateBinMapping (44100.0);
}

OtokirisAudioProcessor::StateSnapshot OtokirisAudioProcessor::getAbSlot (bool slotB) const
{
    const juce::ScopedLock sl (uiStateLock);
    return slotB ? abSlotB : abSlotA;
}

void OtokirisAudioProcessor::setAbSlot (bool slotB, const StateSnapshot& snapshot)
{
    const juce::ScopedLock sl (uiStateLock);
    if (slotB)
        abSlotB = snapshot;
    else
        abSlotA = snapshot;
}

bool OtokirisAudioProcessor::getHeatmapData (std::array<float, numBands * numSlots>& outPan,
                                             std::array<float, numBands * numSlots>& outDepth,
                                             bool forceCopy) const noexcept
{
    bool updated = false;
    if ((middleGridState.load (std::memory_order_acquire) & 0x4) != 0)
    {
        const int prev = middleGridState.exchange (readGridIndex, std::memory_order_acq_rel);
        readGridIndex = prev & 0x3;
        updated = true;
    }
    if (updated || forceCopy)
    {
        outPan = heatmapGrids[(size_t) readGridIndex].pan;
        outDepth = heatmapGrids[(size_t) readGridIndex].depth;
    }
    return updated;
}

float OtokirisAudioProcessor::warpPan (float pan, float positionScale) noexcept
{
    const float exponent = std::pow (2.0f, (0.5f - positionScale) * 2.5f);
    if (std::abs (pan) < 1e-6f || std::abs (exponent - 1.0f) < 1e-4f)
        return pan;
    const float sign = pan >= 0.0f ? 1.0f : -1.0f;
    return sign * std::pow (juce::jlimit (0.0f, 1.0f, std::abs (pan)), exponent);
}

float OtokirisAudioProcessor::unwarpPan (float warpedPan, float positionScale) noexcept
{
    const float exponent = std::pow (2.0f, (0.5f - positionScale) * 2.5f);
    if (std::abs (warpedPan) < 1e-6f || std::abs (exponent - 1.0f) < 1e-4f)
        return warpedPan;
    const float invExp = 1.0f / juce::jmax (0.01f, exponent);
    const float sign = warpedPan >= 0.0f ? 1.0f : -1.0f;
    return sign * std::pow (juce::jlimit (0.0f, 1.0f, std::abs (warpedPan)), invExp);
}

OtokirisAudioProcessor::PlayheadInfo OtokirisAudioProcessor::getPlayheadInfo() const noexcept
{
    PlayheadInfo info;
    info.isPlaying = hostPlaying.load (std::memory_order_relaxed);
    info.timeSeconds = hostTimeSeconds.load (std::memory_order_relaxed);
    info.bpm = hostBpm.load (std::memory_order_relaxed);
    info.timeSigNumerator = hostTimeSigNum.load (std::memory_order_relaxed);
    info.timeSigDenominator = hostTimeSigDenom.load (std::memory_order_relaxed);
    info.barNumber = hostBarNumber.load (std::memory_order_relaxed);
    info.ppqPosition = hostPpqPos.load (std::memory_order_relaxed);
    return info;
}

juce::AudioProcessorValueTreeState::ParameterLayout OtokirisAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "outputVolume", "Output Volume", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "positionScale", "Position Scale", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "colourScale", "Colour Scale", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "positionCentre", "Position Centre", juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "positionWidth", "Position Width", juce::NormalisableRange<float> (0.05f, 1.0f), 0.55f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "frequencyCentre", "Frequency Centre", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "frequencyWidth", "Frequency Width", juce::NormalisableRange<float> (0.02f, 1.0f), 0.67f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "depthCentre", "Depth Centre", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "depthWidth", "Depth Width", juce::NormalisableRange<float> (0.02f, 1.0f), 1.0f));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        "positionLock", "Position Lock", false));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        "frequencyLock", "Frequency Lock", false));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        "invertArea", "Invert Area", false));
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        "noVisual", "No Visual", false));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "extractionAmount", "Extraction Amount", juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "maskSoftness", "Mask Softness", juce::NormalisableRange<float> (0.0f, 1.0f), 0.15f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "reverbReduction", "Reverb Reduction", juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f));
    return { params.begin(), params.end() };
}

void OtokirisAudioProcessor::updateBinMapping (double sampleRate)
{
    const int numBins = fftSize / 2 + 1;
    binMap.resize ((size_t) numBins);
    smoothedMaskGain.assign ((size_t) numBins, 1.0f);
    rawMask.assign ((size_t) numBins, 1.0f);
    const double nyquist = sampleRate * 0.5;
    const double logMin = std::log (20.0);
    const double logMax = std::log (juce::jmax (20.0, nyquist));
    const double logRange = juce::jmax (1e-6, logMax - logMin);

    for (int k = 0; k < numBins; ++k)
    {
        const float freq = (float) (k * sampleRate / fftSize);
        float logPos = 0.0f;
        if (freq > 20.0f)
            logPos = juce::jlimit (0.0f, 1.0f, (float) ((std::log ((double) freq) - logMin) / logRange));

        const int band = juce::jlimit (0, numBands - 1, (int) std::round (logPos * (numBands - 1)));
        binMap[(size_t) k] = { band, freq, logPos };
    }
}

void OtokirisAudioProcessor::resetSTFTBuffers()
{
    std::fill (inputFifo[0].begin(), inputFifo[0].end(), 0.0f);
    std::fill (inputFifo[1].begin(), inputFifo[1].end(), 0.0f);
    std::fill (outputOlaBuffer[0].begin(), outputOlaBuffer[0].end(), 0.0f);
    std::fill (outputOlaBuffer[1].begin(), outputOlaBuffer[1].end(), 0.0f);
    std::fill (bypassDelayBuffer[0].begin(), bypassDelayBuffer[0].end(), 0.0f);
    std::fill (bypassDelayBuffer[1].begin(), bypassDelayBuffer[1].end(), 0.0f);
    fifoWritePos = 0;
    olaReadPos = 0;
    bypassDelayPos = 0;
    samplesSinceLastHop = 0;
    leftFFTData.fill (0.0f);
    rightFFTData.fill (0.0f);

    currentAccumulator.pan.fill (0.0f);
    currentAccumulator.depth.fill (0.0f);
    heatmapGrids[(size_t) writeGridIndex].pan.fill (0.0f);
    heatmapGrids[(size_t) writeGridIndex].depth.fill (0.0f);
    const int prev = middleGridState.exchange (writeGridIndex | 0x4, std::memory_order_acq_rel);
    writeGridIndex = prev & 0x3;
    std::fill (smoothedMaskGain.begin(), smoothedMaskGain.end(), 1.0f);
    std::fill (rawMask.begin(), rawMask.end(), 1.0f);
    silentSampleCount = 0;
}

void OtokirisAudioProcessor::prepareToPlay (double sampleRate, int)
{
    const auto sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    analysisSampleRate.store (sr);
    setLatencySamples (fftSize - 1);

    inputFifo[0].resize (fftSize, 0.0f);
    inputFifo[1].resize (fftSize, 0.0f);
    outputOlaBuffer[0].resize (olaBufferSize, 0.0f);
    outputOlaBuffer[1].resize (olaBufferSize, 0.0f);
    bypassDelayBuffer[0].resize (fftSize - 1, 0.0f);
    bypassDelayBuffer[1].resize (fftSize - 1, 0.0f);

    updateBinMapping (sr);
    resetSTFTBuffers();

    const float initialGain = pOutputVolume != nullptr ? pOutputVolume->load (std::memory_order_relaxed) : 1.0f;
    smoothedOutputGain.reset (sr, 0.02);
    smoothedOutputGain.setCurrentAndTargetValue (initialGain);

    haveHostPosition = false;
    hostPlaying.store (false);
}

void OtokirisAudioProcessor::releaseResources()
{
}

bool OtokirisAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();
    const auto& mainInput  = layouts.getMainInputChannelSet();

    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
        return false;

    if (mainInput != juce::AudioChannelSet::mono() && mainInput != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

namespace
{
inline float fastHypot (float r, float i) noexcept
{
    return std::sqrt (r * r + i * i + 1e-12f);
}

// Smooth Hermite roll-off curve starting at rectangle boundary.
// Guarantees 1.0 everywhere inside the selected range and at center, with no edge clipping.
inline float smoothMask (float dist, float halfSpan, float softness) noexcept
{
    if (dist <= halfSpan)
        return 1.0f;
    const float s = juce::jmax (0.001f, softness);
    if (dist >= halfSpan + s)
        return 0.0f;
    const float t = (halfSpan + s - dist) / s;
    return t * t * (3.0f - 2.0f * t);
}
}

void OtokirisAudioProcessor::processSTFTFrame (bool allowSignalHeatmapFallback)
{
    // Extract last fftSize samples from circular inputFifo with analysis window
    for (int i = 0; i < fftSize; ++i)
    {
        const int readIdx = (fifoWritePos - fftSize + i + fftSize) % fftSize;
        leftFFTData[(size_t) i] = inputFifo[0][(size_t) readIdx];
        rightFFTData[(size_t) i] = inputFifo[1][(size_t) readIdx];
    }
    std::fill (leftFFTData.begin() + fftSize, leftFFTData.end(), 0.0f);
    std::fill (rightFFTData.begin() + fftSize, rightFFTData.end(), 0.0f);

    window.multiplyWithWindowingTable (leftFFTData.data(), fftSize);
    window.multiplyWithWindowingTable (rightFFTData.data(), fftSize);

    fft.performRealOnlyForwardTransform (leftFFTData.data());
    fft.performRealOnlyForwardTransform (rightFFTData.data());

    // Cached parameters (zero string lookups on audio thread)
    const float freqCentre   = pFrequencyCentre  != nullptr ? pFrequencyCentre->load (std::memory_order_relaxed) : 0.5f;
    const float freqWidth    = pFrequencyWidth   != nullptr ? pFrequencyWidth->load (std::memory_order_relaxed) : 0.67f;
    const float panCentre    = pPositionCentre   != nullptr ? pPositionCentre->load (std::memory_order_relaxed) : 0.0f;
    const float panWidth     = pPositionWidth    != nullptr ? pPositionWidth->load (std::memory_order_relaxed) : 0.55f;
    const float panScale     = pPositionScale    != nullptr ? pPositionScale->load (std::memory_order_relaxed) : 0.5f;
    const float depthCentre  = pDepthCentre      != nullptr ? pDepthCentre->load (std::memory_order_relaxed) : 0.5f;
    const float depthWidth   = pDepthWidth       != nullptr ? pDepthWidth->load (std::memory_order_relaxed) : 1.0f;
    const float extAmount    = pExtractionAmount != nullptr ? pExtractionAmount->load (std::memory_order_relaxed) : 1.0f;
    const float maskSoftness = juce::jmax (0.005f, pMaskSoftness != nullptr ? pMaskSoftness->load (std::memory_order_relaxed) : 0.15f);
    const bool invert        = pInvertArea       != nullptr && pInvertArea->load (std::memory_order_relaxed) > 0.5f;
    const float reverbRed    = pReverbReduction  != nullptr ? pReverbReduction->load (std::memory_order_relaxed) : 0.0f;

    const bool noVisual      = pNoVisual         != nullptr && pNoVisual->load (std::memory_order_relaxed) > 0.5f;
    const bool updateHeatmap = !noVisual && (hostPlaying.load (std::memory_order_relaxed) || allowSignalHeatmapFallback);
    if (updateHeatmap)
    {
        // Decay accumulator for responsive transients
        for (float& v : currentAccumulator.pan)
            v *= 0.60f;
        for (float& v : currentAccumulator.depth)
            v *= 0.60f;
    }

    const int numBins = fftSize / 2 + 1;
    for (int k = 0; k < numBins; ++k)
    {
        const float realL = leftFFTData[(size_t) (2 * k)];
        const float imagL = leftFFTData[(size_t) (2 * k + 1)];
        const float realR = rightFFTData[(size_t) (2 * k)];
        const float imagR = rightFFTData[(size_t) (2 * k + 1)];

        const float magL = fastHypot (realL, imagL);
        const float magR = fastHypot (realR, imagR);
        const float sumMag = magL + magR + 1e-6f;

        // Pan estimation: -1 (Left) to +1 (Right) in linear physical pan space
        const float rawPan = (magR - magL) / sumMag;

        // Depth / Diffuseness estimation from Mid/Side components
        const float realMid = (realL + realR) * 0.5f;
        const float imagMid = (imagL + imagR) * 0.5f;
        const float realSide = (realL - realR) * 0.5f;
        const float imagSide = (imagL - imagR) * 0.5f;
        const float magMid = fastHypot (realMid, imagMid);
        const float magSide = fastHypot (realSide, imagSide);
        const float depth = magSide / (magMid + magSide + 1e-6f); // 0 (direct/front) to 1 (diffuse/back)

        // Visual Heatmap accumulation with dynamic log-compression for punchy, crisp visuals
        const auto& bInfo = binMap[(size_t) k];
        const int band = bInfo.band;
        const float avgMag = 0.5f * (magL + magR);

        if (updateHeatmap)
        {
            const float visualMag = juce::jlimit (0.0f, 1.0f, std::log1pf (avgMag * 15.0f) / 4.5f);
            const float visualPan = warpPan (rawPan, panScale);

            const int panSlot = juce::jlimit (0, numSlots - 1, (int) std::round ((visualPan + 1.0f) * 0.5f * (numSlots - 1)));
            const int depthSlot = juce::jlimit (0, numSlots - 1, (int) std::round (depth * (numSlots - 1)));
            const size_t panIdx = (size_t) (band * numSlots + panSlot);
            const size_t depthIdx = (size_t) (band * numSlots + depthSlot);

            currentAccumulator.pan[panIdx] = juce::jmax (currentAccumulator.pan[panIdx], visualMag);
            currentAccumulator.depth[depthIdx] = juce::jmax (currentAccumulator.depth[depthIdx], visualMag);
        }

        // STFT Spectral Mask calculation with smooth Hermite roll-off
        const float logPos = bInfo.logPos;
        const float freqDist = std::abs (logPos - freqCentre);
        // When freqWidth >= 0.98, full spectrum pass (avoids edge attenuation at max width)
        const float freqMask = (freqWidth >= 0.98f) ? 1.0f
                                                     : smoothMask (freqDist, freqWidth * 0.5f, maskSoftness);

        // Pan mask operates in linear physical pan space [-1, +1] matching parameter values
        const float panDist = std::abs (rawPan - panCentre);
        const float panHalfSpan = panWidth * 1.0f;
        // When panWidth >= 0.98, full pan pass (avoids edge attenuation at max width)
        const float panMask = (panWidth >= 0.98f) ? 1.0f
                                                   : smoothMask (panDist, panHalfSpan, maskSoftness);

        // Depth mask: smooth blend from full-pass to active mask as depthWidth decreases from 1.0 to 0.90
        // This avoids the hard switch artefact at the bypass threshold.
        float depthMask = 1.0f;
        {
            const float depthDist = std::abs (depth - depthCentre);
            const float activeMask = smoothMask (depthDist, depthWidth * 0.5f, maskSoftness);
            // Crossfade: fully bypassed at depthWidth >= 1.0, fully active at depthWidth <= 0.90
            const float blend = juce::jlimit (0.0f, 1.0f, (1.0f - depthWidth) / 0.10f);
            depthMask = 1.0f + blend * (activeMask - 1.0f);
        }

        float mask = freqMask * panMask * depthMask;
        if (invert)
            mask = 1.0f - mask;

        // Reverb reduction suppresses high-depth (ambient/diffuse) components regardless of invert mode
        if (reverbRed > 0.0f)
            mask *= juce::jmax (0.0f, 1.0f - reverbRed * 0.6f * depth);

        rawMask[(size_t) k] = mask;
    }

    // Step 2: Spectral smoothing (3-tap kernel) + temporal smoothing to eliminate musical noise / fluttering
    for (int k = 0; k < numBins; ++k)
    {
        const float mPrev = k > 0 ? rawMask[(size_t) (k - 1)] : rawMask[0];
        const float mCurr = rawMask[(size_t) k];
        const float mNext = k + 1 < numBins ? rawMask[(size_t) (k + 1)] : mCurr;
        const float smoothSpectralMask = 0.20f * mPrev + 0.60f * mCurr + 0.20f * mNext;

        const float targetGain = (1.0f - extAmount) + extAmount * smoothSpectralMask;
        float& prevGain = smoothedMaskGain[(size_t) k];
        // Fast attack (0.75) for crisp transients; gentle release (0.35) for smooth, natural decay
        const float coeff = targetGain > prevGain ? 0.75f : 0.35f;
        prevGain += coeff * (targetGain - prevGain);
        const float binGain = prevGain;

        leftFFTData[(size_t) (2 * k)]     *= binGain;
        leftFFTData[(size_t) (2 * k + 1)] *= binGain;
        rightFFTData[(size_t) (2 * k)]     *= binGain;
        rightFFTData[(size_t) (2 * k + 1)] *= binGain;
    }

    // Swap heatmap buffer (lock-free triple-buffer handoff to UI thread)
    if (updateHeatmap)
    {
        heatmapGrids[(size_t) writeGridIndex] = currentAccumulator;
        const int prev = middleGridState.exchange (writeGridIndex | 0x4, std::memory_order_acq_rel);
        writeGridIndex = prev & 0x3;
    }

    // Inverse STFT
    fft.performRealOnlyInverseTransform (leftFFTData.data());
    fft.performRealOnlyInverseTransform (rightFFTData.data());

    // Synthesis Hann window & OLA scaling (2/3 for 75% Hann OLA; JUCE IFFT already normalizes by 1/fftSize)
    window.multiplyWithWindowingTable (leftFFTData.data(), fftSize);
    window.multiplyWithWindowingTable (rightFFTData.data(), fftSize);
    const float olaScale = 2.0f / 3.0f;

    // Overlap-add into output circular buffer (aligned with olaReadPos for exact fftSize - 1 latency)
    const int targetPos = olaReadPos;
    for (int i = 0; i < fftSize; ++i)
    {
        const int idx = (targetPos + i) % olaBufferSize;
        outputOlaBuffer[0][(size_t) idx] += leftFFTData[(size_t) i] * olaScale;
        outputOlaBuffer[1][(size_t) idx] += rightFFTData[(size_t) i] * olaScale;
    }
}

void OtokirisAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused (midiMessages);

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    bool hasValidPlayhead = false;
    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto position = hostPlayHead->getPosition())
        {
            hasValidPlayhead = true;
            const auto playing = position->getIsPlaying() || isNonRealtime();
            const auto wasPlaying = hostPlaying.load();
            hostPlaying.store (playing);

            const auto samplePos = position->getTimeInSamples();
            const auto currentSample = samplePos.hasValue() ? *samplePos : lastHostSample;
            const auto discontinuity = playing && wasPlaying && samplePos.hasValue() && haveHostPosition
                && (currentSample < lastHostSample - (juce::int64) numSamples
                    || currentSample - lastHostSample > (juce::int64) numSamples * 4);

            if ((playing && ! wasPlaying) || discontinuity)
                resetSTFTBuffers();

            lastHostSample = currentSample + numSamples;
            haveHostPosition = true;

            if (auto seconds = position->getTimeInSeconds())
                hostTimeSeconds.store (*seconds, std::memory_order_relaxed);
            if (auto bpmVal = position->getBpm())
                hostBpm.store (*bpmVal, std::memory_order_relaxed);
            if (auto sig = position->getTimeSignature())
            {
                hostTimeSigNum.store (sig->numerator, std::memory_order_relaxed);
                hostTimeSigDenom.store (sig->denominator, std::memory_order_relaxed);
            }
            if (auto bars = position->getBarCount())
                hostBarNumber.store (*bars, std::memory_order_relaxed);
            if (auto ppq = position->getPpqPosition())
                hostPpqPos.store (*ppq, std::memory_order_relaxed);
        }
    }

    const int numTotalIn = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels());
    const int numTotalOut = juce::jmin (buffer.getNumChannels(), getTotalNumOutputChannels());
    if (numTotalOut <= 0)
        return;

    const auto* leftIn = numTotalIn > 0 ? buffer.getReadPointer (0) : nullptr;
    const auto* rightIn = numTotalIn > 1 ? buffer.getReadPointer (1) : leftIn;

    auto* leftOut = buffer.getWritePointer (0);
    auto* rightOut = numTotalOut > 1 ? buffer.getWritePointer (1) : nullptr;

    const float outputGain = pOutputVolume != nullptr ? pOutputVolume->load (std::memory_order_relaxed) : 1.0f;
    smoothedOutputGain.setTargetValue (outputGain);

    // Check input activity to skip STFT processing during prolonged silence (L7)
    bool blockHasSignal = false;
    if (leftIn != nullptr)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float l = std::isfinite (leftIn[s]) ? leftIn[s] : 0.0f;
            const float r = (rightIn != nullptr && std::isfinite (rightIn[s])) ? rightIn[s] : 0.0f;
            if (std::abs (l) > 1e-7f || std::abs (r) > 1e-7f)
            {
                blockHasSignal = true;
                break;
            }
        }
    }

    const bool signalHeatmapFallback = !hasValidPlayhead && blockHasSignal;

    if (blockHasSignal)
    {
        silentSampleCount = 0;
    }
    else
    {
        silentSampleCount = juce::jmin (olaBufferSize, silentSampleCount + numSamples);
        if (silentSampleCount >= olaBufferSize)
        {
            smoothedOutputGain.skip (numSamples);
            buffer.clear();
            return;
        }
    }

    for (int s = 0; s < numSamples; ++s)
    {
        // Guard input samples against NaN/Inf so STFT/OLA buffers can never be permanently poisoned
        const float inL = (leftIn != nullptr && std::isfinite (leftIn[s])) ? leftIn[s] : 0.0f;
        const float inR = (rightIn != nullptr && std::isfinite (rightIn[s])) ? rightIn[s] : 0.0f;

        // Push incoming samples to input circular FIFO
        inputFifo[0][(size_t) fifoWritePos] = inL;
        inputFifo[1][(size_t) fifoWritePos] = inR;
        fifoWritePos = (fifoWritePos + 1) % fftSize;

        if (++samplesSinceLastHop >= hopSize)
        {
            samplesSinceLastHop = 0;
            processSTFTFrame (signalHeatmapFallback);
        }

        // Pull processed sample from output overlap-add buffer (sample-accurate gain smoothing)
        const float gain = smoothedOutputGain.getNextValue();
        float outL = outputOlaBuffer[0][(size_t) olaReadPos] * gain;
        float outR = outputOlaBuffer[1][(size_t) olaReadPos] * gain;
        if (! std::isfinite (outL)) outL = 0.0f;
        if (! std::isfinite (outR)) outR = 0.0f;

        outputOlaBuffer[0][(size_t) olaReadPos] = 0.0f;
        outputOlaBuffer[1][(size_t) olaReadPos] = 0.0f;
        olaReadPos = (olaReadPos + 1) % olaBufferSize;

        if (rightOut != nullptr)
        {
            leftOut[s] = outL;
            rightOut[s] = outR;
        }
        else
        {
            // Mono output mixdown
            leftOut[s] = (outL + outR) * 0.5f;
        }
    }
}

void OtokirisAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer,
                                                   juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused (midiMessages);

    const int numSamples = buffer.getNumSamples();
    const int delayLen = (int) bypassDelayBuffer[0].size();
    if (numSamples <= 0 || delayLen <= 0)
        return;

    const int numCh = juce::jmin (buffer.getNumChannels(), 2);
    auto* ch0 = numCh > 0 ? buffer.getWritePointer (0) : nullptr;
    auto* ch1 = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int s = 0; s < numSamples; ++s)
    {
        const float inL = (ch0 != nullptr && std::isfinite (ch0[s])) ? ch0[s] : 0.0f;
        const float inR = (ch1 != nullptr && std::isfinite (ch1[s])) ? ch1[s] : inL;

        const float dL = bypassDelayBuffer[0][(size_t) bypassDelayPos];
        const float dR = bypassDelayBuffer[1][(size_t) bypassDelayPos];

        bypassDelayBuffer[0][(size_t) bypassDelayPos] = inL;
        bypassDelayBuffer[1][(size_t) bypassDelayPos] = inR;
        bypassDelayPos = (bypassDelayPos + 1) % delayLen;

        if (ch0 != nullptr && ch1 != nullptr)
        {
            ch0[s] = dL;
            ch1[s] = dR;
        }
        else if (ch0 != nullptr)
        {
            ch0[s] = (dL + dR) * 0.5f;
        }
    }
}

void OtokirisAudioProcessor::sanitizeStateTree (juce::ValueTree& tree)
{
    for (int i = 0; i < tree.getNumChildren(); ++i)
    {
        auto child = tree.getChild (i);
        if (! child.hasType ("PARAM"))
            continue;

        const juce::String id = child.getProperty ("id").toString();
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameters.getParameter (id));
        if (ranged == nullptr)
            continue;

        const auto range = ranged->getNormalisableRange();
        const float rawVal = (float) child.getProperty ("value", ranged->convertFrom0to1 (ranged->getDefaultValue()));
        const float safeVal = std::isfinite (rawVal)
            ? juce::jlimit (range.start, range.end, rawVal)
            : ranged->convertFrom0to1 (ranged->getDefaultValue());
        child.setProperty ("value", safeVal, nullptr);
    }
}

juce::AudioProcessorEditor* OtokirisAudioProcessor::createEditor()
{
    return new OtokirisAudioProcessorEditor (*this);
}

void OtokirisAudioProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto state = parameters.copyState();

    // Persist UI theme & A/B slots inside state tree (separate child nodes ignored by APVTS params)
    state.removeChild (state.getChildWithName ("OTOKIRI_UI"), nullptr);
    juce::ValueTree uiNode ("OTOKIRI_UI");
    uiNode.setProperty ("darkTheme", darkTheme.load (std::memory_order_relaxed), nullptr);
    uiNode.setProperty ("cyanTheme", cyanTheme.load (std::memory_order_relaxed), nullptr);
    uiNode.setProperty ("activeAbSlotB", activeAbSlotB.load (std::memory_order_relaxed), nullptr);

    auto writeSlot = [&] (const char* name, const StateSnapshot& snap)
    {
        if (! snap.hasValue)
            return;
        juce::ValueTree node (name);
        node.setProperty ("posCentre", snap.posCentre, nullptr);
        node.setProperty ("posWidth", snap.posWidth, nullptr);
        node.setProperty ("freqCentre", snap.freqCentre, nullptr);
        node.setProperty ("freqWidth", snap.freqWidth, nullptr);
        node.setProperty ("depthCentre", snap.depthCentre, nullptr);
        node.setProperty ("depthWidth", snap.depthWidth, nullptr);
        node.setProperty ("extAmount", snap.extAmount, nullptr);
        node.setProperty ("maskSoftness", snap.maskSoftness, nullptr);
        node.setProperty ("reverbRed", snap.reverbRed, nullptr);
        node.setProperty ("outputVol", snap.outputVol, nullptr);
        node.setProperty ("invert", snap.invert, nullptr);
        uiNode.appendChild (node, nullptr);
    };

    {
        const juce::ScopedLock sl (uiStateLock);
        writeSlot ("SlotA", abSlotA);
        writeSlot ("SlotB", abSlotB);
    }

    state.appendChild (uiNode, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void OtokirisAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    if (auto xmlState = getXmlFromBinary (data, sizeInBytes))
    {
        if (! xmlState->hasTagName (parameters.state.getType()))
            return;

        auto tree = juce::ValueTree::fromXml (*xmlState);
        if (! tree.isValid())
            return;

        // Extract UI state node before replacing APVTS parameter tree
        if (auto uiNode = tree.getChildWithName ("OTOKIRI_UI"); uiNode.isValid())
        {
            darkTheme.store ((bool) uiNode.getProperty ("darkTheme", true), std::memory_order_relaxed);
            cyanTheme.store ((bool) uiNode.getProperty ("cyanTheme", true), std::memory_order_relaxed);
            activeAbSlotB.store ((bool) uiNode.getProperty ("activeAbSlotB", false), std::memory_order_relaxed);

            auto readFinite = [] (const juce::ValueTree& n, const char* prop, float defVal, float minVal, float maxVal)
            {
                const float v = (float) n.getProperty (prop, defVal);
                return std::isfinite (v) ? juce::jlimit (minVal, maxVal, v) : defVal;
            };

            auto readSlot = [&] (const char* name) -> StateSnapshot
            {
                StateSnapshot snap;
                if (auto node = uiNode.getChildWithName (name); node.isValid())
                {
                    snap.hasValue     = true;
                    snap.posCentre    = readFinite (node, "posCentre", 0.0f, -1.0f, 1.0f);
                    snap.posWidth     = readFinite (node, "posWidth", 0.55f, 0.05f, 1.0f);
                    snap.freqCentre   = readFinite (node, "freqCentre", 0.5f, 0.0f, 1.0f);
                    snap.freqWidth    = readFinite (node, "freqWidth", 0.67f, 0.02f, 1.0f);
                    snap.depthCentre  = readFinite (node, "depthCentre", 0.5f, 0.0f, 1.0f);
                    snap.depthWidth   = readFinite (node, "depthWidth", 1.0f, 0.02f, 1.0f);
                    snap.extAmount    = readFinite (node, "extAmount", 1.0f, 0.0f, 1.0f);
                    snap.maskSoftness = readFinite (node, "maskSoftness", 0.15f, 0.0f, 1.0f);
                    snap.reverbRed    = readFinite (node, "reverbRed", 0.0f, 0.0f, 1.0f);
                    snap.outputVol    = readFinite (node, "outputVol", 1.0f, 0.0f, 1.0f);
                    snap.invert       = (bool) node.getProperty ("invert", false);
                }
                return snap;
            };

            const juce::ScopedLock sl (uiStateLock);
            abSlotA = readSlot ("SlotA");
            abSlotB = readSlot ("SlotB");
            tree.removeChild (uiNode, nullptr);
        }

        sanitizeStateTree (tree);
        parameters.replaceState (tree);
        updateHostDisplay();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OtokirisAudioProcessor();
}
