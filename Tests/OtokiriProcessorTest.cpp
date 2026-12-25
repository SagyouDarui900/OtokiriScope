#include "../Source/PluginProcessor.h"
#include <cmath>
#include <iostream>
#include <limits>

namespace
{
int failures = 0;

void check (bool cond, const char* msg)
{
    if (! cond)
    {
        std::cerr << "[FAIL] " << msg << "\n";
        ++failures;
    }
    else
    {
        std::cout << "[PASS] " << msg << "\n";
    }
}

void testNanGuard()
{
    OtokirisAudioProcessor proc;
    proc.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;

    // Inject NaN and Inf into the first block
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* p = buf.getWritePointer (ch);
        for (int i = 0; i < 512; ++i)
            p[i] = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * i / 48000.0f);
        p[10] = std::numeric_limits<float>::quiet_NaN();
        p[20] = std::numeric_limits<float>::infinity();
        p[30] = -std::numeric_limits<float>::infinity();
    }

    bool allFinite = true;
    for (int block = 0; block < 20; ++block)
    {
        if (block > 0)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* p = buf.getWritePointer (ch);
                for (int i = 0; i < 512; ++i)
                    p[i] = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * (block * 512 + i) / 48000.0f);
            }
        }
        proc.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                if (! std::isfinite (buf.getSample (ch, i)))
                    allFinite = false;
    }

    check (allFinite, "processBlock output remains finite after NaN/Inf input");
}

void testHeatmapFallbackWithoutPlayhead()
{
    OtokirisAudioProcessor proc;
    proc.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;

    // Feed enough sine blocks (> hopSize = 1024) without a PlayHead
    for (int block = 0; block < 16; ++block)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* p = buf.getWritePointer (ch);
            for (int i = 0; i < 512; ++i)
                p[i] = 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 1000.0f * (block * 512 + i) / 48000.0f);
        }
        proc.processBlock (buf, midi);
    }

    std::array<float, OtokirisAudioProcessor::numBands * OtokirisAudioProcessor::numSlots> pan {};
    std::array<float, OtokirisAudioProcessor::numBands * OtokirisAudioProcessor::numSlots> depth {};
    const bool updated = proc.getHeatmapData (pan, depth, false);

    float maxEnergy = 0.0f;
    for (float v : pan)
        maxEnergy = juce::jmax (maxEnergy, v);

    check (updated && maxEnergy > 0.001f, "Heatmap updates via signal fallback when PlayHead is null");
}

void testBypassLatencyAlignment()
{
    OtokirisAudioProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    const int expectedLatency = proc.getLatencySamples();

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;

    int impulseIndex = -1;
    for (int block = 0; block < 16; ++block)
    {
        buf.clear();
        if (block == 0)
        {
            buf.setSample (0, 0, 1.0f);
            buf.setSample (1, 0, 1.0f);
        }
        proc.processBlockBypassed (buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            if (buf.getSample (0, i) > 0.9f)
                impulseIndex = block * 512 + i;
        }
    }

    check (impulseIndex == expectedLatency, "processBlockBypassed aligns dry impulse with reported latency");
}

void testStatePersistenceAndSanitization()
{
    juce::MemoryBlock stateData;
    {
        OtokirisAudioProcessor proc;
        proc.setDarkTheme (false);
        proc.setCyanTheme (false);
        proc.setAbSlotB (true);

        OtokirisAudioProcessor::StateSnapshot a;
        a.hasValue = true;
        a.posCentre = -0.5f;
        a.freqCentre = 0.7f;
        proc.setAbSlot (false, a);

        if (auto* p = proc.parameters.getParameter ("outputVolume"))
            p->setValueNotifyingHost (p->convertTo0to1 (0.42f));

        proc.getStateInformation (stateData);
    }

    {
        OtokirisAudioProcessor proc;
        proc.setStateInformation (stateData.getData(), (int) stateData.getSize());

        const auto vol = proc.parameters.getRawParameterValue ("outputVolume")->load();
        const auto a = proc.getAbSlot (false);
        check (std::abs (vol - 0.42f) < 1e-3f, "State restores parameter outputVolume");
        check (! proc.getDarkTheme() && ! proc.getCyanTheme(), "State restores theme selection");
        check (proc.isAbSlotB() && a.hasValue && std::abs (a.posCentre - (-0.5f)) < 1e-4f,
               "State restores A/B slot snapshot and active slot");
    }

    // Corrupt XML with out-of-range and NaN values
    {
        OtokirisAudioProcessor proc;
        auto state = proc.parameters.copyState();
        for (int i = 0; i < state.getNumChildren(); ++i)
        {
            auto child = state.getChild (i);
            if (child.getProperty ("id").toString() == "outputVolume")
                child.setProperty ("value", 99.0f, nullptr);
            if (child.getProperty ("id").toString() == "positionCentre")
                child.setProperty ("value", std::numeric_limits<float>::quiet_NaN(), nullptr);
        }
        juce::MemoryBlock badData;
        if (auto xml = state.createXml())
        {
            struct XmlHelper : public juce::AudioProcessor
            {
                static void write (const juce::XmlElement& e, juce::MemoryBlock& dest)
                {
                    copyXmlToBinary (e, dest);
                }
                void prepareToPlay (double, int) override {}
                void releaseResources() override {}
                void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
                juce::AudioProcessorEditor* createEditor() override { return nullptr; }
                bool hasEditor() const override { return false; }
                const juce::String getName() const override { return {}; }
                bool acceptsMidi() const override { return false; }
                bool producesMidi() const override { return false; }
                double getTailLengthSeconds() const override { return 0.0; }
                int getNumPrograms() override { return 1; }
                int getCurrentProgram() override { return 0; }
                void setCurrentProgram (int) override {}
                const juce::String getProgramName (int) override { return {}; }
                void changeProgramName (int, const juce::String&) override {}
                void getStateInformation (juce::MemoryBlock&) override {}
                void setStateInformation (const void*, int) override {}
            };
            XmlHelper::write (*xml, badData);
        }

        proc.setStateInformation (badData.getData(), (int) badData.getSize());
        const auto vol = proc.parameters.getRawParameterValue ("outputVolume")->load();
        const auto pan = proc.parameters.getRawParameterValue ("positionCentre")->load();
        check (std::isfinite (vol) && vol <= 1.0f && vol >= 0.0f, "Sanitize clamps out-of-range outputVolume");
        check (std::isfinite (pan) && std::abs (pan) <= 1.0f, "Sanitize recovers NaN positionCentre");
    }
}

void testWarpPanRoundTrip()
{
    bool ok = true;
    for (float scale : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        for (float pan : { -1.0f, -0.6f, -0.2f, 0.0f, 0.2f, 0.6f, 1.0f })
        {
            const float back = OtokirisAudioProcessor::unwarpPan (
                OtokirisAudioProcessor::warpPan (pan, scale), scale);
            if (std::abs (back - pan) > 1e-3f)
                ok = false;
        }
    }
    check (ok, "warpPan/unwarpPan round-trip accuracy");
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    testNanGuard();
    testHeatmapFallbackWithoutPlayhead();
    testBypassLatencyAlignment();
    testStatePersistenceAndSanitization();
    testWarpPanRoundTrip();
    std::cout << (failures == 0 ? "ALL TESTS PASSED\n" : "TESTS FAILED\n");
    return failures == 0 ? 0 : 1;
}
