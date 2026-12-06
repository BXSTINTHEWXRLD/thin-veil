#pragma once
#include "Analysis.h"

namespace veil
{
constexpr int kNumVibes = 5;
extern const char* vibeNames[kNumVibes];   // soulful, dark, dreamy, lifted, tense

enum class Part { Bass = 0, Chords = 1, Melody = 2 };

struct Note
{
    double start = 0.0;    // in beats from the start of the loop
    double length = 1.0;   // in beats
    int note = 60;
    int velocity = 90;
};

struct Pattern
{
    std::vector<Note> notes;
    double lengthBeats = 4.0;
};

struct Request
{
    Part part = Part::Bass;
    int vibe = 0;
    int candidate = 0;     // 0..3
    int variation = 0;     // bumps when the user hits shuffle
    int feel = 1;          // 0 half-time, 1 straight, 2 double-time
    int transpose = 0;     // semitones
    int tonic = 0;
    bool minor = false;
};

Pattern generate (const Analysis&, const std::vector<Chord>&, const Request&);
}
