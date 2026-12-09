#include "PluginEditor.h"
#include <cmath>

using veil::Palette;

namespace veil
{
// ------------------------------------------------------------------ look and feel
VeilLookAndFeel::VeilLookAndFeel()
{
    setColour (TextButton::textColourOffId, Palette::ink);
    setColour (TextButton::textColourOnId, Palette::ink);
}

void VeilLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (on ? Palette::pink : (over ? Palette::soft : Palette::panel));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (on ? Palette::deep : Palette::soft.darker (0.1f));
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
}

void VeilLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                        Slider::SliderStyle, Slider&)
{
    const float cy = (float) y + (float) h * 0.5f;
    g.setColour (Palette::soft.darker (0.08f));
    g.fillRoundedRectangle ((float) x, cy - 1.5f, (float) w, 3.0f, 1.5f);
    g.setColour (Palette::pink);
    g.fillRoundedRectangle ((float) x, cy - 1.5f, jmax (0.0f, pos - (float) x), 3.0f, 1.5f);
    g.setColour (Palette::deep);
    g.fillEllipse (pos - 8.0f, cy - 8.0f, 16.0f, 16.0f);
    g.setColour (Palette::panel);
    g.fillEllipse (pos - 3.0f, cy - 3.0f, 6.0f, 6.0f);
}

// ------------------------------------------------------------------ tile
void Tile::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (selected ? Palette::soft : Palette::panel);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (selected ? Palette::deep : Palette::soft.darker (0.1f));
    g.drawRoundedRectangle (r, 12.0f, selected ? 1.6f : 1.0f);

    g.setColour (Palette::mute);
    g.setFont (11.0f);
    g.drawText (String (index + 1), r.reduced (9.0f, 5.0f).toNearestInt(), Justification::topLeft);

    if (pattern.notes.empty() || pattern.lengthBeats <= 0.0) return;

    auto inner = r.reduced (10.0f, 14.0f);
    int mn = 127, mx = 0;
    for (auto& n : pattern.notes) { mn = jmin (mn, n.note); mx = jmax (mx, n.note); }
    const float range = (float) jmax (1, mx - mn);

    g.setColour (selected ? Palette::deep : Palette::pink);
    for (auto& n : pattern.notes)
    {
        const float x = inner.getX() + (float) (n.start / pattern.lengthBeats) * inner.getWidth();
        const float w = jmax (2.0f, (float) (n.length / pattern.lengthBeats) * inner.getWidth());
        const float y = inner.getBottom() - 4.0f - ((float) (n.note - mn) / range) * (inner.getHeight() - 4.0f);
        g.fillRoundedRectangle (x, y, w, 4.0f, 2.0f);
    }
}

// ------------------------------------------------------------------ drag handle
void DragHandle::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Palette::pink);
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (Palette::ink);
    g.setFont (14.0f);
    g.drawText ("drag midi to the piano roll or playlist", getLocalBounds(), Justification::centred);
}

void DragHandle::mouseDrag (const MouseEvent& e)
{
    if (started || e.getDistanceFromDragStart() < 6) return;
    started = true;
    const auto f = proc.writeMidiFile();
    if (f.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles (StringArray (f.getFullPathName()), false, this);
}
} // namespace veil

// ------------------------------------------------------------------ editor
static const char* kPartNames[3] = { "bass", "chords", "melody" };
static const char* kFeelNames[3] = { "half-time", "straight", "double-time" };
static const int kDefaultSound[3] = { 3, 0, 4 };   // bass, chords -> pad, melody -> lead

VeilEditor::VeilEditor (VeilProcessor& p)
    : AudioProcessorEditor (&p), proc (p), dragHandle (p)
{
    setLookAndFeel (&laf);
    setSize (700, 670);

    auto styleToggle = [this] (TextButton& b, const String& text, int group)
    {
        b.setButtonText (text);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (group);
        addAndMakeVisible (b);
    };

    for (int i = 0; i < 3; ++i)
    {
        styleToggle (partBtns[i], kPartNames[i], 1001);
        partBtns[i].onClick = [this, i] { if (partBtns[i].getToggleState()) change ([i] (VeilProcessor::Settings& s) { s.part = i; if (s.sound != veil::kNumBuiltIn) s.sound = kDefaultSound[i]; }); };
    }
    for (int i = 0; i < veil::kNumVibes; ++i)
    {
        styleToggle (vibeBtns[i], veil::vibeNames[i], 1002);
        vibeBtns[i].onClick = [this, i] { if (vibeBtns[i].getToggleState()) change ([i] (VeilProcessor::Settings& s) { s.vibe = i; }); };
    }
    for (int i = 0; i < 4; ++i)
    {
        styleToggle (keyBtns[i], "", 1003);
        keyBtns[i].onClick = [this, i] { if (keyBtns[i].getToggleState()) change ([i] (VeilProcessor::Settings& s) { s.keyIndex = i; }); };
    }

    shuffleBtn.onClick = [this] { change ([] (VeilProcessor::Settings& s) { ++s.variation; }); };
    addAndMakeVisible (shuffleBtn);

    for (int i = 0; i < 4; ++i)
    {
        tiles[i].index = i;
        tiles[i].onClick = [this, i] { change ([i] (VeilProcessor::Settings& s) { s.candidate = i; }); };
        addAndMakeVisible (tiles[i]);
    }

    keySlider.setSliderStyle (Slider::LinearHorizontal);
    keySlider.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    keySlider.setRange (-12.0, 12.0, 1.0);
    keySlider.setDoubleClickReturnValue (true, 0.0);
    keySlider.onValueChange = [this] { const int v = (int) keySlider.getValue(); change ([v] (VeilProcessor::Settings& s) { s.transpose = v; }); };
    addAndMakeVisible (keySlider);

    feelSlider.setSliderStyle (Slider::LinearHorizontal);
    feelSlider.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    feelSlider.setRange (0.0, 2.0, 1.0);
    feelSlider.setDoubleClickReturnValue (true, 1.0);
    feelSlider.onValueChange = [this] { const int v = (int) feelSlider.getValue(); change ([v] (VeilProcessor::Settings& s) { s.feel = v; }); };
    addAndMakeVisible (feelSlider);

    for (int i = 0; i < veil::kNumBuiltIn; ++i)
    {
        styleToggle (soundBtns[i], veil::soundNames[i], 1004);
        soundBtns[i].onClick = [this, i] { if (soundBtns[i].getToggleState()) change ([i] (VeilProcessor::Settings& s) { s.sound = i; }); };
    }
    sfzBtn.onClick = [this] { chooseSound(); };
    addAndMakeVisible (sfzBtn);

    auto styleMix = [this] (Slider& s, double initial)
    {
        s.setSliderStyle (Slider::LinearHorizontal);
        s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
        s.setRange (0.0, 1.0, 0.01);
        s.setValue (initial, dontSendNotification);
        s.onValueChange = [this] { proc.setMix ((float) sampleMixSlider.getValue(), (float) soundMixSlider.getValue()); };
        addAndMakeVisible (s);
    };
    styleMix (sampleMixSlider, (double) proc.getSampleGain());
    styleMix (soundMixSlider, (double) proc.getSoundGain());

    auditionBtn.setClickingTogglesState (true);
    auditionBtn.onClick = [this]
    {
        const bool on = auditionBtn.getToggleState();
        proc.setAuditioning (on);
        auditionBtn.setButtonText (on ? "stop" : "audition  (sample + midi loop)");
    };
    addAndMakeVisible (auditionBtn);

    hostBtn.setClickingTogglesState (true);
    hostBtn.setToggleState (proc.getHostSound(), dontSendNotification);
    hostBtn.onClick = [this] { proc.setHostSound (hostBtn.getToggleState()); };
    addAndMakeVisible (hostBtn);

    addAndMakeVisible (dragHandle);

    refresh();
    startTimerHz (4);
}

VeilEditor::~VeilEditor()
{
    stopTimer();
    proc.setAuditioning (false);
    setLookAndFeel (nullptr);
}

void VeilEditor::resized()
{
    const int m = 28, w = getWidth() - m * 2;
    dropRect = Rectangle<float> ((float) m, 62.0f, (float) w, 96.0f);

    rowKey = 176; rowPart = 216; rowVibe = 256; rowSound = 400; rowKeyShift = 440; rowFeel = 478; rowMix = 516; rowAudition = 558;
    const int labelW = 62, bx = m + labelW;

    for (int i = 0; i < 4; ++i) keyBtns[i].setBounds (bx + i * 104, rowKey, 98, 28);
    for (int i = 0; i < 3; ++i) partBtns[i].setBounds (bx + i * 94, rowPart, 88, 28);
    shuffleBtn.setBounds (getWidth() - m - 96, rowPart, 96, 28);
    for (int i = 0; i < veil::kNumVibes; ++i) vibeBtns[i].setBounds (bx + i * 100, rowVibe, 94, 28);

    const int tw = (w - 3 * 12) / 4;
    for (int i = 0; i < 4; ++i) tiles[i].setBounds (m + i * (tw + 12), 302, tw, 82);

    keySlider.setBounds (bx, rowKeyShift, 360, 28);
    feelSlider.setBounds (bx, rowFeel, 360, 28);
    for (int i = 0; i < veil::kNumBuiltIn; ++i) soundBtns[i].setBounds (bx + i * 70, rowSound, 64, 28);
    sfzBtn.setBounds (bx + veil::kNumBuiltIn * 70, rowSound, 90, 28);
    sampleMixSlider.setBounds (bx, rowMix, 140, 28);
    soundMixSlider.setBounds (bx + 226, rowMix, 140, 28);
    auditionBtn.setBounds (m, rowAudition, w - 156, 36);
    hostBtn.setBounds (getWidth() - m - 144, rowAudition, 144, 36);
    dragHandle.setBounds (m, 606, w, 36);
}

void VeilEditor::paint (Graphics& g)
{
    g.fillAll (Palette::bg);

    g.setColour (Palette::ink);
    g.setFont (22.0f);
    g.drawText ("T H I N   V E I L", 28, 18, 360, 30, Justification::centredLeft);

    const double host = proc.hostBpm.load();
    g.setColour (Palette::mute);
    g.setFont (12.0f);
    if (host > 0.0)
        g.drawText ("project " + String (host, 1) + " bpm", getWidth() - 228, 22, 200, 22, Justification::centredRight);

    // drop zone
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (dropRect, 20.0f);
    g.setColour (hover ? Palette::deep : Palette::pink);
    g.drawRoundedRectangle (dropRect, 20.0f, hover ? 2.2f : 1.4f);

    auto dr = dropRect.toNearestInt();
    if (analysis.valid)
    {
        g.setColour (Palette::ink);
        g.setFont (18.0f);
        g.drawText (analysis.fileName, dr.removeFromTop (54).reduced (20, 0).withTrimmedTop (14), Justification::centredLeft, true);
        g.setColour (Palette::deep);
        g.setFont (14.0f);
        g.drawText (String (analysis.bpm, 1) + " bpm   /   " + String (analysis.bars) + (analysis.bars == 1 ? " bar" : " bars")
                        + "   /   " + veil::keyName (analysis.keys[0].tonic, analysis.keys[0].minor),
                    dr.reduced (20, 0), Justification::centredLeft);
    }
    else
    {
        g.setColour (Palette::mute);
        g.setFont (16.0f);
        g.drawText ("drop a sample here  (or click to browse)", dr, Justification::centred);
    }

    // row labels
    g.setColour (Palette::mute);
    g.setFont (12.5f);
    auto label = [&] (const String& t, int y) { g.drawText (t, 28, y, 60, 28, Justification::centredLeft); };
    label ("key", rowKey);
    label ("part", rowPart);
    label ("vibe", rowVibe);
    label ("sound", rowSound);
    label ("mix", rowMix);
    label ("shift", rowKeyShift);
    label ("feel", rowFeel);

    {
        const auto cur = proc.getSettings();
        g.setColour (Palette::ink);
        g.setFont (13.0f);
        const String soundLabel = cur.sound == veil::kNumBuiltIn ? proc.getSoundName() : String ("built-in " + String (veil::soundNames[jlimit (0, veil::kNumBuiltIn - 1, cur.sound)]));
        g.drawText (soundLabel, 28 + 62 + veil::kNumBuiltIn * 70 + 96, rowSound, 140, 28, Justification::centredLeft, true);
        g.setColour (Palette::mute);
        g.setFont (11.5f);
        g.drawText ("sample", 28 + 62 + 146, rowMix, 70, 28, Justification::centredLeft);
        g.drawText ("sound", 28 + 62 + 226 + 146, rowMix, 70, 28, Justification::centredLeft);
    }

    // key shift readout
    const auto s = proc.getSettings();
    const int rx = 28 + 62 + 360 + 20;
    if (analysis.valid)
    {
        const auto& k = analysis.keys[(size_t) jlimit (0, (int) analysis.keys.size() - 1, s.keyIndex)];
        const int tonic = (((k.tonic + s.transpose) % 12) + 12) % 12;

        g.setColour (Palette::ink);
        g.setFont (15.0f);
        g.drawText (veil::keyName (tonic, k.minor), rx, rowKeyShift - 2, 200, 18, Justification::centredLeft);
        g.setColour (Palette::mute);
        g.setFont (11.5f);
        g.drawText (s.transpose == 0 ? "matches the sample"
                                     : "pitch sample " + String (s.transpose > 0 ? "+" : "") + String (s.transpose) + " st to match",
                    rx, rowKeyShift + 15, 200, 16, Justification::centredLeft);

        const double mult = s.feel == 0 ? 0.5 : (s.feel == 2 ? 2.0 : 1.0);
        g.setColour (Palette::ink);
        g.setFont (15.0f);
        g.drawText (kFeelNames[jlimit (0, 2, s.feel)], rx, rowFeel - 2, 200, 18, Justification::centredLeft);
        g.setColour (Palette::mute);
        g.setFont (11.5f);
        g.drawText ("rhythm at " + String (analysis.bpm * mult, 0) + " bpm feel", rx, rowFeel + 15, 200, 16, Justification::centredLeft);
    }

    // close-key markers under the key slider (same key, fourth, fifth)
    g.setColour (Palette::pink);
    for (int v : { -7, -5, 0, 5, 7 })
    {
        const float x = (float) keySlider.getX() + keySlider.getPositionOfValue ((double) v);
        g.fillEllipse (x - 2.5f, (float) keySlider.getBottom() - 2.0f, 5.0f, 5.0f);
    }
    for (int v : { 0, 1, 2 })
    {
        const float x = (float) feelSlider.getX() + feelSlider.getPositionOfValue ((double) v);
        g.fillEllipse (x - 2.5f, (float) feelSlider.getBottom() - 2.0f, 5.0f, 5.0f);
    }
}

void VeilEditor::mouseDown (const MouseEvent& e)
{
    if (! dropRect.contains (e.position)) return;

    chooser = std::make_unique<FileChooser> ("choose a sample", File(), "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.m4a");
    Component::SafePointer<VeilEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (safe != nullptr && f.existsAsFile()) safe->loadFile (f);
                          });
}

bool VeilEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
    {
        const auto ext = File (f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".mp3" || ext == ".flac" || ext == ".ogg" || ext == ".m4a")
            return true;
    }
    return false;
}

void VeilEditor::filesDropped (const StringArray& files, int, int)
{
    hover = false;
    if (files.size() > 0) loadFile (File (files[0]));
    repaint();
}

void VeilEditor::loadFile (const File& f)
{
    proc.loadSample (f);
    refresh();
}

void VeilEditor::change (std::function<void (VeilProcessor::Settings&)> fn)
{
    auto s = proc.getSettings();
    fn (s);
    proc.setSettings (s);
    refresh();
}

void VeilEditor::refresh()
{
    analysis = proc.getAnalysis();
    const auto s = proc.getSettings();

    for (int i = 0; i < 3; ++i) partBtns[i].setToggleState (i == s.part, dontSendNotification);
    for (int i = 0; i < veil::kNumVibes; ++i) vibeBtns[i].setToggleState (i == s.vibe, dontSendNotification);

    for (int i = 0; i < 4; ++i)
    {
        const bool has = analysis.valid && i < (int) analysis.keys.size();
        keyBtns[i].setVisible (has);
        if (has)
        {
            keyBtns[i].setButtonText (veil::keyName (analysis.keys[(size_t) i].tonic, analysis.keys[(size_t) i].minor));
            keyBtns[i].setToggleState (i == s.keyIndex, dontSendNotification);
        }
        tiles[i].pattern = proc.getPreview (i);
        tiles[i].selected = (i == s.candidate);
        tiles[i].repaint();
    }

    for (int i = 0; i < veil::kNumBuiltIn; ++i) soundBtns[i].setToggleState (i == s.sound, dontSendNotification);
    sfzBtn.setToggleState (s.sound == veil::kNumBuiltIn, dontSendNotification);
    keySlider.setValue ((double) s.transpose, dontSendNotification);
    feelSlider.setValue ((double) s.feel, dontSendNotification);
    repaint();
}

void VeilEditor::timerCallback()
{
    repaint (getWidth() - 240, 14, 220, 36);
}

void VeilEditor::chooseSound()
{
    chooser = std::make_unique<FileChooser> ("choose an sfz or a sample", File(), "*.sfz;*.wav;*.aif;*.aiff;*.flac;*.ogg");
    Component::SafePointer<VeilEditor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (safe == nullptr || ! f.existsAsFile()) return;

                              const auto err = safe->proc.loadSoundFile (f);
                              if (err.isNotEmpty())
                                  AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "THIN VEIL", err);
                              else
                                  safe->change ([] (VeilProcessor::Settings& s) { s.sound = veil::kNumBuiltIn; });
                          });
}
