#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "Generator.h"

class VeilProcessor : public juce::AudioProcessor
{
public:
    struct Settings
    {
        int part = 0;        // 0 bass, 1 chords, 2 melody
        int vibe = 0;
        int candidate = 0;   // 0..3
        int variation = 0;
        int feel = 1;        // 0 half, 1 straight, 2 double
        int transpose = 0;   // semitones, -12..12
        int keyIndex = 0;    // which detected key to use
    };

    VeilProcessor();
    ~VeilProcessor() override = default;

    // ---- used by the editor (message thread)
    bool loadSample (const juce::File&);
    Settings getSettings() const;
    void setSettings (const Settings&);
    veil::Analysis getAnalysis() const;
    veil::Pattern getPreview (int index) const;
    juce::File writeMidiFile();

    std::atomic<double> hostBpm { 0.0 };

    // ---- AudioProcessor
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "THIN VEIL"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void regenerate();

    mutable juce::CriticalSection lock;
    veil::Analysis analysis;
    Settings settings;
    std::array<veil::Pattern, 4> previews;
    juce::String samplePath;

    std::atomic<bool> allNotesOffRequested { false };
    bool wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VeilProcessor)
};
