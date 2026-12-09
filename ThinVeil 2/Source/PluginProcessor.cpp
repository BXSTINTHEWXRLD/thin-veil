#include "PluginProcessor.h"
#include "PluginEditor.h"

VeilProcessor::VeilProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void VeilProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    scratch.setSize (2, juce::jmax (512, samplesPerBlock), false, true, false);
}

bool VeilProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

// ------------------------------------------------------------------ editor-facing API
bool VeilProcessor::loadSample (const juce::File& f)
{
    auto a = veil::analyseFile (f);
    if (! a.valid) return false;

    loadAuditionAudio (f);

    {
        const juce::ScopedLock sl (lock);
        analysis = std::move (a);
        samplePath = f.getFullPathName();
        settings.keyIndex = 0;
        settings.transpose = 0;
        settings.candidate = 0;
    }
    regenerate();
    return true;
}

void VeilProcessor::loadAuditionAudio (const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) return;

    const int len = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 90.0));
    juce::AudioBuffer<float> b ((int) juce::jmax (1u, r->numChannels), len);
    r->read (&b, 0, len, 0, true, true);

    const juce::ScopedLock sl (lock);
    auditionAudio = std::move (b);
    auditionSR = r->sampleRate;
    auditionLen = len;
}

VeilProcessor::Settings VeilProcessor::getSettings() const
{
    const juce::ScopedLock sl (lock);
    return settings;
}

void VeilProcessor::setSettings (const Settings& s)
{
    int oldSound;
    {
        const juce::ScopedLock sl (lock);
        oldSound = settings.sound;
        settings = s;
    }
    if (s.sound != oldSound && s.sound >= 0 && s.sound < veil::kNumBuiltIn)
        engine.setBuiltIn (s.sound);
    regenerate();
}

juce::String VeilProcessor::loadSoundFile (const juce::File& f)
{
    const auto err = engine.loadSamples (f);
    if (err.isEmpty())
    {
        const juce::ScopedLock sl (lock);
        soundPath = f.getFullPathName();
    }
    return err;
}

veil::Analysis VeilProcessor::getAnalysis() const
{
    const juce::ScopedLock sl (lock);
    return analysis;
}

veil::Pattern VeilProcessor::getPreview (int index) const
{
    const juce::ScopedLock sl (lock);
    return previews[(size_t) juce::jlimit (0, 3, index)];
}

void VeilProcessor::regenerate()
{
    veil::Analysis a;
    Settings s;
    {
        const juce::ScopedLock sl (lock);
        a = analysis;
        s = settings;
    }
    if (! a.valid || a.keys.empty()) return;

    const auto& key = a.keys[(size_t) juce::jlimit (0, (int) a.keys.size() - 1, s.keyIndex)];
    const auto chords = veil::chordsForKey (a, key.tonic, key.minor);

    std::array<veil::Pattern, 4> out;
    for (int c = 0; c < 4; ++c)
    {
        veil::Request r;
        r.part = (veil::Part) s.part;
        r.vibe = s.vibe;
        r.candidate = c;
        r.variation = s.variation;
        r.feel = s.feel;
        r.transpose = s.transpose;
        r.tonic = key.tonic;
        r.minor = key.minor;
        out[(size_t) c] = veil::generate (a, chords, r);
    }

    const juce::ScopedLock sl (lock);
    previews = std::move (out);
    allNotesOffRequested = true;
}

juce::File VeilProcessor::writeMidiFile()
{
    veil::Pattern p;
    veil::Analysis a;
    Settings s;
    {
        const juce::ScopedLock sl (lock);
        p = previews[(size_t) juce::jlimit (0, 3, settings.candidate)];
        a = analysis;
        s = settings;
    }
    if (p.notes.empty()) return {};

    juce::MidiMessageSequence seq;
    for (const auto& n : p.notes)
    {
        seq.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity), n.start * 960.0);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.note), (n.start + n.length) * 960.0);
    }
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (960);
    mf.addTrack (seq);

    static const char* parts[] = { "bass", "chords", "melody" };
    const auto& key = a.keys[(size_t) juce::jlimit (0, (int) a.keys.size() - 1, s.keyIndex)];
    const int tonic = (((key.tonic + s.transpose) % 12) + 12) % 12;

    juce::String name = "THINVEIL_" + juce::String (parts[juce::jlimit (0, 2, s.part)])
                      + "_" + veil::noteName (tonic) + (key.minor ? "min" : "maj")
                      + "_" + juce::String (veil::vibeNames[juce::jlimit (0, veil::kNumVibes - 1, s.vibe)])
                      + "_v" + juce::String (s.candidate + 1) + ".mid";
    name = name.replace ("#", "s");

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("THIN VEIL");
    dir.createDirectory();
    auto f = dir.getChildFile (name);
    f.deleteFile();

    juce::FileOutputStream os (f);
    if (! os.openedOk()) return {};
    mf.writeTo (os);
    os.flush();
    return f;
}

// ------------------------------------------------------------------ audio thread helpers
void VeilProcessor::scheduleNotes (const veil::Pattern& pat, double b0, double bpm, int numSamples, juce::MidiBuffer& out) const
{
    const double sr = getSampleRate();
    if (sr <= 0.0 || bpm <= 0.0 || numSamples <= 0) return;

    const double samplesPerBeat = sr * 60.0 / bpm;
    const double b1 = b0 + (double) numSamples / samplesPerBeat;
    const double L = pat.lengthBeats;
    const int k = (int) std::floor (b0 / L);

    for (const auto& n : pat.notes)
        for (int kk = k; kk <= k + 1; ++kk)
        {
            const double on  = kk * L + n.start;
            const double off = kk * L + n.start + n.length - 0.001;

            if (off >= b0 && off < b1)
                out.addEvent (juce::MidiMessage::noteOff (1, n.note),
                              juce::jlimit (0, numSamples - 1, (int) ((off - b0) * samplesPerBeat)));
            if (on >= b0 && on < b1)
                out.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity),
                              juce::jlimit (0, numSamples - 1, (int) ((on - b0) * samplesPerBeat)));
        }
}

void VeilProcessor::mixAuditionSample (juce::AudioBuffer<float>& audio, int numSamples, double bpm, double startBeat, double loopBeats) const
{
    const double sr = getSampleRate();
    if (auditionLen < 2 || sr <= 0.0 || bpm <= 0.0) return;

    const double srcPerBeat = auditionSR * 60.0 / bpm;
    const double beatsPerOut = bpm / 60.0 / sr;
    const float g = sampleGain.load();
    const int srcCh = auditionAudio.getNumChannels();

    for (int i = 0; i < numSamples; ++i)
    {
        double beat = startBeat + (double) i * beatsPerOut;
        if (beat >= loopBeats) beat -= loopBeats;

        const double pos = beat * srcPerBeat;
        const int i0 = (int) pos;
        if (i0 + 1 >= auditionLen) continue;
        const float fr = (float) (pos - (double) i0);

        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const float* src = auditionAudio.getReadPointer (juce::jmin (ch, srcCh - 1));
            audio.addSample (ch, i, g * (src[i0] + fr * (src[i0 + 1] - src[i0])));
        }
    }
}

// ------------------------------------------------------------------ audio thread
void VeilProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    midi.clear();
    engineMidi.clear();
    const int n = audio.getNumSamples();

    bool hostPlaying = false;
    double ppq = 0.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto p = pos->getPpqPosition()) ppq = *p; else hostPlaying = false;
        }
    hostBpm = bpm;

    const bool wantAudition = auditioning.load() && ! hostPlaying;   // the host transport wins over audition

    const bool off = allNotesOffRequested.exchange (false)
                  || (wasPlaying && ! hostPlaying)
                  || (wasAuditioning && ! wantAudition);
    if (off)
    {
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        engineMidi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    }
    if (wantAudition && ! wasAuditioning) auditionBeat = 0.0;
    wasPlaying = hostPlaying;
    wasAuditioning = wantAudition;

    {
        const juce::ScopedTryLock tl (lock);
        if (tl.isLocked())
        {
            const auto& pat = previews[(size_t) juce::jlimit (0, 3, settings.candidate)];
            if (! pat.notes.empty() && pat.lengthBeats > 0.0)
            {
                if (hostPlaying && bpm > 0.0)
                {
                    scheduleNotes (pat, ppq, bpm, n, midi);
                    if (hostSound.load()) engineMidi.addEvents (midi, 0, n, 0);
                }
                else if (wantAudition && analysis.valid && analysis.bpm > 0.0)
                {
                    scheduleNotes (pat, auditionBeat, analysis.bpm, n, engineMidi);
                    mixAuditionSample (audio, n, analysis.bpm, auditionBeat, pat.lengthBeats);

                    auditionBeat += (double) n * analysis.bpm / 60.0 / juce::jmax (1.0, getSampleRate());
                    while (auditionBeat >= pat.lengthBeats) auditionBeat -= pat.lengthBeats;
                }
            }
        }
    }

    if (scratch.getNumSamples() >= n)
    {
        scratch.clear (0, n);
        engine.render (scratch, engineMidi, n);
        const float g = soundGain.load();
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.addFrom (ch, 0, scratch, juce::jmin (ch, scratch.getNumChannels() - 1), 0, n, g);
    }
}

// ------------------------------------------------------------------ state
void VeilProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const auto s = getSettings();
    juce::XmlElement xml ("THINVEIL");
    xml.setAttribute ("part", s.part);
    xml.setAttribute ("vibe", s.vibe);
    xml.setAttribute ("candidate", s.candidate);
    xml.setAttribute ("variation", s.variation);
    xml.setAttribute ("feel", s.feel);
    xml.setAttribute ("transpose", s.transpose);
    xml.setAttribute ("keyIndex", s.keyIndex);
    xml.setAttribute ("sound", s.sound);
    xml.setAttribute ("sampleGain", (double) sampleGain.load());
    xml.setAttribute ("soundGain", (double) soundGain.load());
    xml.setAttribute ("hostSound", hostSound.load());
    {
        const juce::ScopedLock sl (lock);
        xml.setAttribute ("sample", samplePath);
        xml.setAttribute ("soundPath", soundPath);
    }
    copyXmlToBinary (xml, dest);
}

void VeilProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("THINVEIL")) return;

    juce::File f (xml->getStringAttribute ("sample"));
    if (f.existsAsFile())
    {
        auto a = veil::analyseFile (f);
        if (a.valid)
        {
            loadAuditionAudio (f);
            const juce::ScopedLock sl (lock);
            analysis = std::move (a);
            samplePath = f.getFullPathName();
        }
    }

    sampleGain = (float) xml->getDoubleAttribute ("sampleGain", 0.7);
    soundGain = (float) xml->getDoubleAttribute ("soundGain", 0.8);
    hostSound = xml->getBoolAttribute ("hostSound", false);

    Settings s;
    s.part = xml->getIntAttribute ("part", 0);
    s.vibe = xml->getIntAttribute ("vibe", 0);
    s.candidate = xml->getIntAttribute ("candidate", 0);
    s.variation = xml->getIntAttribute ("variation", 0);
    s.feel = xml->getIntAttribute ("feel", 1);
    s.transpose = xml->getIntAttribute ("transpose", 0);
    s.keyIndex = xml->getIntAttribute ("keyIndex", 0);
    s.sound = xml->getIntAttribute ("sound", 3);

    if (s.sound == veil::kNumBuiltIn)
    {
        const juce::File sf (xml->getStringAttribute ("soundPath"));
        if (sf.existsAsFile() && loadSoundFile (sf).isEmpty()) { /* loaded */ }
        else s.sound = 3;
    }
    if (s.sound >= 0 && s.sound < veil::kNumBuiltIn) engine.setBuiltIn (s.sound);

    {
        const juce::ScopedLock sl (lock);
        settings = s;
    }
    regenerate();
}

juce::AudioProcessorEditor* VeilProcessor::createEditor() { return new VeilEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VeilProcessor(); }
