#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include "DSP/AcidVoice.h"
#include "Sequencer.h"

class AcidForgeProcessor : public juce::AudioProcessor
{
public:
    AcidForgeProcessor();
    ~AcidForgeProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "AcidForge"; }
    bool acceptsMidi() const override { return true; }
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

    // ---- used by the editor
    int currentBank() const;
    int currentPatternIndex() const;
    avl::Pattern& currentPattern() { return song->patterns[currentBank()][currentPatternIndex()]; }

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<avl::Song> song;     // NOTE: edited from the UI thread, read on the audio thread (plain bytes)
    avl::Sequencer seq;
    avl::Pattern copyBuffer;
    bool copyValid = false;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float raw (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    avl::AcidVoice voice;
    double sampleRate = 44100.0;

    // MIDI play state (monophonic, last-note priority)
    int  held[16] {};
    int  heldCount = 0;
    bool modCcOn = false;

    // transport state
    double internalPpq = 0.0, expectedPpq = 0.0;
    int    lastMode = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AcidForgeProcessor)
};
