#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Analysis.h"
#include "Generator.h"
#include "Sound.h"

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
        int sound = 3;       // 0..4 built-in presets, 5 = loaded sample bank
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

    // sound bank + audition
    juce::String loadSoundFile (const juce::File&);          // empty string on success
    juce::String getSoundName() const { return engine.getName(); }
    void setAuditioning (bool b) { auditioning = b; }
    bool isAuditioning() const { return auditioning.load(); }
    void setHostSound (bool b) { hostSound = b; }
    bool getHostSound() const { return hostSound.load(); }
    void setMix (float sample, float sound) { sampleGain = sample; soundGain = sound; }
    float getSampleGain() const { return sampleGain.load(); }
    float getSoundGain() const { return soundGain.load(); }

    std::atomic<double> hostBpm { 0.0 };

    // ---- AudioProcessor
    void prepareToPlay (double, int) override;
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
    void loadAuditionAudio (const juce::File&);
    void scheduleNotes (const veil::Pattern&, double startBeat, double bpm, int numSamples, juce::MidiBuffer&) const;
    void mixAuditionSample (juce::AudioBuffer<float>&, int numSamples, double bpm, double startBeat, double loopBeats) const;

    mutable juce::CriticalSection lock;
    veil::Analysis analysis;
    Settings settings;
    std::array<veil::Pattern, 4> previews;
    juce::String samplePath, soundPath;

    // audition: the dropped sample is kept in memory and looped together with the generated part
    juce::AudioBuffer<float> auditionAudio;
    double auditionSR = 44100.0;
    int auditionLen = 0;
    double auditionBeat = 0.0;

    veil::SoundEngine engine;
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer engineMidi;

    std::atomic<bool> auditioning { false }, hostSound { false };
    std::atomic<float> sampleGain { 0.7f }, soundGain { 0.8f };
    std::atomic<bool> allNotesOffRequested { false };
    bool wasPlaying = false, wasAuditioning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VeilProcessor)
};
