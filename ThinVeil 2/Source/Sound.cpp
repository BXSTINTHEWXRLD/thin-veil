#include "Sound.h"
#include <cmath>
#include <map>

namespace veil
{
const char* soundNames[kNumBuiltIn] = { "pad", "pluck", "keys", "bass", "lead" };

namespace
{
struct SynthSound : public juce::SynthesiserSound
{
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

struct Params
{
    float saw, pulse, sub, detuneCents;
    float a, d, s, r;
    float cutoff, envAmt, gain;
};

const Params kPresets[kNumBuiltIn] = {
    //  saw   pulse sub   detune  a      d     s     r     cutoff  envAmt  gain
    { 1.0f, 0.0f, 0.3f, 9.0f, 0.25f,  0.5f, 0.8f,  0.8f, 1400.0f,    0.0f, 0.22f },   // pad
    { 1.0f, 0.3f, 0.2f, 6.0f, 0.003f, 0.35f, 0.0f, 0.25f,  500.0f, 5000.0f, 0.30f },   // pluck
    { 0.4f, 0.6f, 0.0f, 4.0f, 0.005f, 0.6f, 0.25f, 0.35f, 2500.0f, 2500.0f, 0.28f },   // keys
    { 0.7f, 0.3f, 0.8f, 0.0f, 0.003f, 0.25f, 0.7f, 0.15f,  700.0f, 1800.0f, 0.38f },   // bass
    { 1.0f, 0.2f, 0.0f, 7.0f, 0.01f,  0.2f, 0.7f,  0.25f, 3500.0f, 1500.0f, 0.24f }    // lead
};

float polyBlep (double t, double dt)
{
    if (t < dt)         { t /= dt;               return (float) (t + t - t * t - 1.0); }
    if (t > 1.0 - dt)   { t = (t - 1.0) / dt;    return (float) (t * t + t + t + 1.0); }
    return 0.0f;
}

float sawWave (double ph, double dt)   { return (float) (2.0 * ph - 1.0) - polyBlep (ph, dt); }
float pulseWave (double ph, double dt) { return (ph < 0.5 ? 1.0f : -1.0f) + polyBlep (ph, dt) - polyBlep (std::fmod (ph + 0.5, 1.0), dt); }

class Voice : public juce::SynthesiserVoice
{
public:
    explicit Voice (const Params& pp) : p (pp) {}

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SynthSound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        freq = juce::MidiMessage::getMidiNoteInHertz (note);
        level = velocity;
        ph1 = ph2 = phs = 0.0;
        lp = 0.0f;
        adsr.setSampleRate (getSampleRate());
        adsr.setParameters ({ p.a, p.d, p.s, p.r });
        adsr.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff) adsr.noteOff();
        else { adsr.reset(); clearCurrentNote(); }
    }

    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! adsr.isActive()) { clearCurrentNote(); return; }

        const double sr = getSampleRate();
        const double ratio = std::pow (2.0, (double) p.detuneCents / 1200.0);
        const double d1 = freq * ratio / sr, d2 = freq / ratio / sr, ds = freq * 0.5 / sr;

        for (int i = 0; i < num; ++i)
        {
            const float env = adsr.getNextSample();
            const float fc = juce::jlimit (60.0f, 14000.0f, p.cutoff + p.envAmt * env);
            const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * fc / (float) sr);

            const float s = p.saw * 0.5f * (sawWave (ph1, d1) + sawWave (ph2, d2))
                          + p.pulse * pulseWave (ph1, d1) * 0.7f
                          + p.sub * std::sin ((float) (juce::MathConstants<double>::twoPi * phs));

            ph1 += d1; if (ph1 >= 1.0) ph1 -= 1.0;
            ph2 += d2; if (ph2 >= 1.0) ph2 -= 1.0;
            phs += ds; if (phs >= 1.0) phs -= 1.0;

            lp += a * (s - lp);
            const float y = lp * env * level * p.gain;
            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.addSample (ch, start + i, y);
        }

        if (! adsr.isActive()) clearCurrentNote();
    }

private:
    Params p;
    juce::ADSR adsr;
    double freq = 440.0, ph1 = 0.0, ph2 = 0.0, phs = 0.0;
    float level = 1.0f, lp = 0.0f;
};

// SFZ note values are numbers or names like c4, f#3, bb2 (c4 = middle C = 60).
int noteToMidi (juce::String s)
{
    s = s.trim().toLowerCase();
    if (s.isEmpty()) return -1;
    if (s.containsOnly ("-0123456789")) return s.getIntValue();

    static const int base[] = { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
    const int letter = (int) s[0] - (int) 'a';
    if (letter < 0 || letter > 6) return -1;

    int pc = base[letter], i = 1;
    if (i < s.length() && s[i] == '#') { ++pc; ++i; }
    else if (i < s.length() && s[i] == 'b') { --pc; ++i; }
    return (s.substring (i).getIntValue() + 1) * 12 + pc;
}

struct Region
{
    juce::File sample;
    int lo = 0, hi = 127, root = 60, loVel = 1, hiVel = 127;
};

std::vector<Region> parseSfz (const juce::File& file)
{
    using Ops = std::map<juce::String, juce::String>;
    Ops ctrl, glob, grp, reg, scratch;
    Ops* target = &scratch;
    bool inRegion = false;
    std::vector<Region> out;

    auto flush = [&]
    {
        if (! inRegion) return;
        inRegion = false;

        Ops m = glob;
        for (auto& kv : grp) m[kv.first] = kv.second;
        for (auto& kv : reg) m[kv.first] = kv.second;
        reg.clear();
        if (m.find ("sample") == m.end()) return;

        const auto dp = ctrl["default_path"].replace ("\\", "/").trim();
        const auto base = dp.isEmpty() ? file.getParentDirectory() : file.getParentDirectory().getChildFile (dp);

        Region r;
        r.sample = base.getChildFile (m["sample"].replace ("\\", "/").trim());
        if (m.count ("key"))          { r.lo = r.hi = r.root = noteToMidi (m["key"]); }
        if (m.count ("lokey"))        r.lo = noteToMidi (m["lokey"]);
        if (m.count ("hikey"))        r.hi = noteToMidi (m["hikey"]);
        if (m.count ("pitch_keycenter")) r.root = noteToMidi (m["pitch_keycenter"]);
        else if (! m.count ("key"))   r.root = (r.lo == r.hi) ? r.lo : 60;
        if (m.count ("lovel"))        r.loVel = m["lovel"].getIntValue();
        if (m.count ("hivel"))        r.hiVel = m["hivel"].getIntValue();
        if (r.lo < 0 || r.hi < r.lo || r.root < 0) return;
        out.push_back (r);
    };

    juce::StringArray lines;
    lines.addLines (file.loadFileAsString());

    for (auto line : lines)
    {
        line = line.upToFirstOccurrenceOf ("//", false, false).trim();
        if (line.isEmpty() || line.startsWithChar ('#')) continue;
        line = line.replace ("<", " <").replace (">", "> ");

        juce::String lastKey;
        for (auto& tok : juce::StringArray::fromTokens (line, " \t", ""))
        {
            if (tok.startsWithChar ('<'))
            {
                lastKey = {};
                if (tok == "<region>")                 { flush(); inRegion = true; reg.clear(); target = &reg; }
                else if (tok == "<group>")             { flush(); grp.clear(); target = &grp; }
                else if (tok == "<global>")            { flush(); glob.clear(); grp.clear(); target = &glob; }
                else if (tok == "<master>")            { flush(); grp.clear(); target = &grp; }
                else if (tok == "<control>")           { flush(); target = &ctrl; }
                else                                   { flush(); scratch.clear(); target = &scratch; }
                continue;
            }

            const auto key = tok.upToFirstOccurrenceOf ("=", false, false);
            if (tok.contains ("=") && key.isNotEmpty() && key.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"))
            {
                lastKey = key;
                (*target)[key] = tok.fromFirstOccurrenceOf ("=", false, false);
            }
            else if (lastKey.isNotEmpty())
            {
                (*target)[lastKey] += " " + tok;   // sample paths can contain spaces
            }
        }
    }
    flush();
    return out;
}
} // namespace

// ------------------------------------------------------------------ engine
SoundEngine::SoundEngine() { setBuiltIn (3); }

void SoundEngine::prepare (double sr)
{
    const juce::ScopedLock sl (lock);
    sampleRate = sr > 0.0 ? sr : 44100.0;
    if (synth != nullptr) synth->setCurrentPlaybackSampleRate (sampleRate);
}

void SoundEngine::install (std::unique_ptr<juce::Synthesiser> s, const juce::String& newName)
{
    const juce::ScopedLock sl (lock);
    s->setCurrentPlaybackSampleRate (sampleRate);
    synth = std::move (s);
    name = newName;
}

void SoundEngine::setBuiltIn (int index)
{
    index = juce::jlimit (0, kNumBuiltIn - 1, index);
    auto s = std::make_unique<juce::Synthesiser>();
    for (int i = 0; i < 12; ++i) s->addVoice (new Voice (kPresets[index]));
    s->addSound (new SynthSound());
    install (std::move (s), soundNames[index]);
}

juce::String SoundEngine::loadSamples (const juce::File& file)
{
    if (! file.existsAsFile()) return "That file could not be found.";

    std::vector<Region> regions;
    if (file.hasFileExtension ("sfz"))
    {
        regions = parseSfz (file);
    }
    else
    {
        Region r;                       // a single audio file becomes a one-sample instrument across the keyboard
        r.sample = file;
        r.lo = 0; r.hi = 127; r.root = 60;
        regions.push_back (r);
    }
    if (regions.empty()) return "No regions found in that file.";

    // SFZ velocity layers would all trigger at once in this simple sampler, so keep one layer per key range.
    std::vector<Region> kept;
    auto score = [] (const Region& r) { return (r.loVel <= 100 && 100 <= r.hiVel) ? 1000 : r.hiVel; };
    for (auto& r : regions)
    {
        bool merged = false;
        for (auto& k : kept)
            if (k.lo == r.lo && k.hi == r.hi && k.root == r.root)
            {
                if (score (r) > score (k)) k = r;
                merged = true;
                break;
            }
        if (! merged) kept.push_back (r);
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    auto s = std::make_unique<juce::Synthesiser>();
    for (int i = 0; i < 16; ++i) s->addVoice (new juce::SamplerVoice());

    int loaded = 0;
    for (auto& r : kept)
    {
        if (loaded >= 400) break;
        if (! r.sample.existsAsFile()) continue;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (r.sample));
        if (reader == nullptr) continue;

        juce::BigInteger notes;
        notes.setRange (r.lo, juce::jmax (1, r.hi - r.lo + 1), true);
        s->addSound (new juce::SamplerSound (r.sample.getFileNameWithoutExtension(), *reader, notes, r.root, 0.003, 0.35, 20.0));
        ++loaded;
    }

    if (loaded == 0) return "None of the samples in that file could be loaded (check the sample paths and formats).";

    install (std::move (s), file.getFileNameWithoutExtension());
    return {};
}

juce::String SoundEngine::getName() const
{
    const juce::ScopedLock sl (lock);
    return name;
}

void SoundEngine::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int numSamples)
{
    const juce::ScopedTryLock tl (lock);
    if (! tl.isLocked() || synth == nullptr) return;
    synth->renderNextBlock (buffer, midi, 0, numSamples);
}
}
