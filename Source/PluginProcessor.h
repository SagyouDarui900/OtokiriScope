#pragma once

#include <JuceHeader.h>
#include <array>
#include <vector>

class OtokirisAudioProcessor final : public juce::AudioProcessor
{
public:
    OtokirisAudioProcessor();
    ~OtokirisAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "OtokiriScope"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    static constexpr int numBands = 128;
    static constexpr int numSlots = 128;

    struct HeatmapGrid
    {
        std::array<float, numBands * numSlots> pan {};
        std::array<float, numBands * numSlots> depth {};
    };

    // Returns true if a new frame was swapped in (or forceCopy was true).
    bool getHeatmapData (std::array<float, numBands * numSlots>& outPan,
                         std::array<float, numBands * numSlots>& outDepth,
                         bool forceCopy = false) const noexcept;
    double getAnalysisSampleRate() const noexcept { return analysisSampleRate.load(); }
    bool isHostPlaying() const noexcept { return hostPlaying.load(); }

    // Persistent A/B snapshots & theme state (survive editor close/reopen and DAW save/load)
    struct StateSnapshot
    {
        float posCentre = 0.0f;
        float posWidth = 0.55f;
        float freqCentre = 0.5f;
        float freqWidth = 0.67f;
        float depthCentre = 0.5f;
        float depthWidth = 1.0f;
        float extAmount = 1.0f;
        float maskSoftness = 0.15f;
        float reverbRed = 0.0f;
        float outputVol = 1.0f;
        bool invert = false;
        bool hasValue = false;
    };

    StateSnapshot getAbSlot (bool slotB) const;
    void setAbSlot (bool slotB, const StateSnapshot& snapshot);
    bool isAbSlotB() const noexcept { return activeAbSlotB.load (std::memory_order_relaxed); }
    void setAbSlotB (bool slotB) noexcept { activeAbSlotB.store (slotB, std::memory_order_relaxed); }

    bool getDarkTheme() const noexcept { return darkTheme.load (std::memory_order_relaxed); }
    void setDarkTheme (bool dark) noexcept { darkTheme.store (dark, std::memory_order_relaxed); }
    bool getCyanTheme() const noexcept { return cyanTheme.load (std::memory_order_relaxed); }
    void setCyanTheme (bool cyan) noexcept { cyanTheme.store (cyan, std::memory_order_relaxed); }

    // Non-linear pan mapping for visual zoom/scale (positionScale: 0.5 = linear)
    static float warpPan (float pan, float positionScale) noexcept;
    static float unwarpPan (float warpedPan, float positionScale) noexcept;

    struct PlayheadInfo
    {
        bool isPlaying = false;
        double timeSeconds = 0.0;
        double bpm = 120.0;
        int timeSigNumerator = 4;
        int timeSigDenominator = 4;
        juce::int64 barNumber = 0;
        double ppqPosition = 0.0;
    };
    PlayheadInfo getPlayheadInfo() const noexcept;

private:
    static constexpr int fftOrder = 12;
    static constexpr int fftSize = 1 << fftOrder; // 4096
    static constexpr int hopSize = 1024;          // 75% overlap
    static constexpr int olaBufferSize = fftSize * 4;

    juce::dsp::FFT fft { fftOrder };
    // Third argument is 'bool normalise' in JUCE 8 WindowingFunction constructor.
    // false = peak-normalised to 1.0 (unnormalised power), consistent with 2/3 OLA scaling.
    juce::dsp::WindowingFunction<float> window { fftSize,
        juce::dsp::WindowingFunction<float>::hann, false };

    std::array<float, fftSize * 2> leftFFTData {};
    std::array<float, fftSize * 2> rightFFTData {};

    std::array<std::vector<float>, 2> inputFifo;
    int fifoWritePos = 0;

    std::array<std::vector<float>, 2> outputOlaBuffer;
    int olaReadPos = 0;
    int samplesSinceLastHop = 0;

    // Latency-aligned dry delay buffer for processBlockBypassed() (exact fftSize - 1 samples)
    std::array<std::vector<float>, 2> bypassDelayBuffer;
    int bypassDelayPos = 0;

    // Cached raw parameter pointers (zero string lookups on the audio thread)
    std::atomic<float>* pOutputVolume = nullptr;
    std::atomic<float>* pPositionScale = nullptr;
    std::atomic<float>* pColourScale = nullptr;
    std::atomic<float>* pPositionCentre = nullptr;
    std::atomic<float>* pPositionWidth = nullptr;
    std::atomic<float>* pFrequencyCentre = nullptr;
    std::atomic<float>* pFrequencyWidth = nullptr;
    std::atomic<float>* pDepthCentre = nullptr;
    std::atomic<float>* pDepthWidth = nullptr;
    std::atomic<float>* pPositionLock = nullptr;
    std::atomic<float>* pFrequencyLock = nullptr;
    std::atomic<float>* pInvertArea = nullptr;
    std::atomic<float>* pNoVisual = nullptr;
    std::atomic<float>* pExtractionAmount = nullptr;
    std::atomic<float>* pMaskSoftness = nullptr;
    std::atomic<float>* pReverbReduction = nullptr;

    // Persistent A/B & theme storage
    mutable juce::CriticalSection uiStateLock;
    StateSnapshot abSlotA;
    StateSnapshot abSlotB;
    std::atomic<bool> activeAbSlotB { false };
    std::atomic<bool> darkTheme { true };
    std::atomic<bool> cyanTheme { true };

    // Lock-free 3-slot triple buffer for race-free heatmap sharing (audio producer -> message-thread consumer)
    std::array<HeatmapGrid, 3> heatmapGrids;
    mutable std::atomic<int> middleGridState { 0 }; // bits 0..1: middle slot index, bit 2 (0x4): new frame ready
    int writeGridIndex { 1 };
    mutable int readGridIndex { 2 };
    HeatmapGrid currentAccumulator;
    int silentSampleCount = 0;

    struct BinInfo
    {
        int band;
        float freqHz;
        float logPos;
    };
    std::vector<BinInfo> binMap;
    std::vector<float> smoothedMaskGain;
    std::vector<float> rawMask;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedOutputGain;

    std::atomic<double> analysisSampleRate { 44100.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<double> hostTimeSeconds { 0.0 };
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<int> hostTimeSigNum { 4 };
    std::atomic<int> hostTimeSigDenom { 4 };
    std::atomic<juce::int64> hostBarNumber { 0 };
    std::atomic<double> hostPpqPos { 0.0 };
    juce::int64 lastHostSample = 0;
    bool haveHostPosition = false;

    void processSTFTFrame (bool allowSignalHeatmapFallback);
    void resetSTFTBuffers();
    void updateBinMapping (double sampleRate);
    void sanitizeStateTree (juce::ValueTree& tree);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OtokirisAudioProcessor)
};
