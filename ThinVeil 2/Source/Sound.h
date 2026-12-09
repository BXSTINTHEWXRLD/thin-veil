#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace veil
{
constexpr int kNumBuiltIn = 5;
extern const char* soundNames[kNumBuiltIn];   // pad, pluck, keys, bass, lead

// Plays MIDI through either a built-in synth preset or a sample bank (.sfz or a single audio file).
class SoundEngine
{
public:
    SoundEngine();

    void prepare (double sampleRate);
    void setBuiltIn (int index);

    // .sfz (common subset) or a single audio file. Returns an error message, or an empty string on success.
    juce::String loadSamples (const juce::File& file);

    juce::String getName() const;

    // Adds the rendered audio into the buffer. Call from the audio thread.
    void render (juce::AudioBuffer<float>&, const juce::MidiBuffer&, int numSamples);

private:
    void install (std::unique_ptr<juce::Synthesiser> s, const juce::String& newName);

    mutable juce::CriticalSection lock;
    std::unique_ptr<juce::Synthesiser> synth;
    double sampleRate = 44100.0;
    juce::String name;
};
}
