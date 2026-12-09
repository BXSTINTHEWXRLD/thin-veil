#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

namespace veil
{
struct Chord    { int root = 0; bool minor = false; };
struct KeyGuess { int tonic = 0; bool minor = false; float score = 0.f; };

struct Analysis
{
    bool valid = false;
    juce::String fileName;
    double bpm = 120.0;
    double durationSec = 0.0;
    int bars = 1;
    std::vector<KeyGuess> keys;                    // best guess first
    std::vector<std::array<float, 12>> barChroma;  // one chroma vector per bar
};

// Reads an audio file and estimates tempo, loop length in bars, key candidates and per-bar harmony.
Analysis analyseFile (const juce::File& file);

// Picks the most likely triad for every bar, biased toward chords that belong to the given key.
std::vector<Chord> chordsForKey (const Analysis&, int tonic, bool minor);

juce::String noteName (int pitchClass);
juce::String keyName (int tonic, bool minor);
bool pcInScale (int pitchClass, int tonic, bool minor);
}
