#include "PluginProcessor.h"
#include "PluginEditor.h"

VeilProcessor::VeilProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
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

VeilProcessor::Settings VeilProcessor::getSettings() const
{
    const juce::ScopedLock sl (lock);
    return settings;
}

void VeilProcessor::setSettings (const Settings& s)
{
    {
        const juce::ScopedLock sl (lock);
        settings = s;
    }
    regenerate();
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

// ------------------------------------------------------------------ audio thread
void VeilProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    midi.clear();

    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto p = pos->getPpqPosition()) ppq = *p; else playing = false;
        }
    hostBpm = bpm;

    if (allNotesOffRequested.exchange (false) || (wasPlaying && ! playing))
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    wasPlaying = playing;
    if (! playing || bpm <= 0.0) return;

    const juce::ScopedTryLock tl (lock);
    if (! tl.isLocked()) return;

    const auto& pat = previews[(size_t) juce::jlimit (0, 3, settings.candidate)];
    if (pat.notes.empty() || pat.lengthBeats <= 0.0) return;

    const int numSamples = audio.getNumSamples();
    const double samplesPerBeat = getSampleRate() * 60.0 / bpm;
    const double b0 = ppq;
    const double b1 = ppq + (double) numSamples / samplesPerBeat;
    const double L = pat.lengthBeats;
    const int k = (int) std::floor (b0 / L);

    for (const auto& n : pat.notes)
        for (int kk = k; kk <= k + 1; ++kk)
        {
            const double on  = kk * L + n.start;
            const double off = kk * L + n.start + n.length - 0.001;

            if (off >= b0 && off < b1)
                midi.addEvent (juce::MidiMessage::noteOff (1, n.note),
                               juce::jlimit (0, numSamples - 1, (int) ((off - b0) * samplesPerBeat)));
            if (on >= b0 && on < b1)
                midi.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity),
                               juce::jlimit (0, numSamples - 1, (int) ((on - b0) * samplesPerBeat)));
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
    {
        const juce::ScopedLock sl (lock);
        xml.setAttribute ("sample", samplePath);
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
            const juce::ScopedLock sl (lock);
            analysis = std::move (a);
            samplePath = f.getFullPathName();
        }
    }

    Settings s;
    s.part = xml->getIntAttribute ("part", 0);
    s.vibe = xml->getIntAttribute ("vibe", 0);
    s.candidate = xml->getIntAttribute ("candidate", 0);
    s.variation = xml->getIntAttribute ("variation", 0);
    s.feel = xml->getIntAttribute ("feel", 1);
    s.transpose = xml->getIntAttribute ("transpose", 0);
    s.keyIndex = xml->getIntAttribute ("keyIndex", 0);
    setSettings (s);
}

juce::AudioProcessorEditor* VeilProcessor::createEditor() { return new VeilEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VeilProcessor(); }
