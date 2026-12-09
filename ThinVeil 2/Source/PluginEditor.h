#pragma once
#include "PluginProcessor.h"

using namespace juce;

namespace veil
{
struct Palette
{
    static inline const Colour bg    { 0xfffff7fa };
    static inline const Colour panel { 0xffffffff };
    static inline const Colour soft  { 0xfffde6ee };
    static inline const Colour pink  { 0xfff29cbb };
    static inline const Colour deep  { 0xffe0628f };
    static inline const Colour ink   { 0xff4a3b42 };
    static inline const Colour mute  { 0xffb9a3ac };
};

class VeilLookAndFeel : public LookAndFeel_V4
{
public:
    VeilLookAndFeel();
    void drawButtonBackground (Graphics&, Button&, const Colour&, bool over, bool down) override;
    void drawLinearSlider (Graphics&, int x, int y, int w, int h, float pos, float, float,
                           Slider::SliderStyle, Slider&) override;
};

// Small piano-roll preview of one generated candidate.
class Tile : public Component
{
public:
    std::function<void()> onClick;
    Pattern pattern;
    bool selected = false;
    int index = 0;

    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override { if (onClick) onClick(); }
};

// Drag this into FL Studio's piano roll or playlist.
class DragHandle : public Component
{
public:
    explicit DragHandle (VeilProcessor& p) : proc (p) { setMouseCursor (MouseCursor::DraggingHandCursor); }
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override { started = false; }
    void mouseDrag (const MouseEvent&) override;

private:
    VeilProcessor& proc;
    bool started = false;
};
}

class VeilEditor : public AudioProcessorEditor,
                   public FileDragAndDropTarget,
                   private Timer
{
public:
    explicit VeilEditor (VeilProcessor&);
    ~VeilEditor() override;

    void paint (Graphics&) override;
    void resized() override;
    void mouseDown (const MouseEvent&) override;

    bool isInterestedInFileDrag (const StringArray&) override;
    void filesDropped (const StringArray&, int, int) override;
    void fileDragEnter (const StringArray&, int, int) override { hover = true; repaint(); }
    void fileDragExit (const StringArray&) override { hover = false; repaint(); }

private:
    void timerCallback() override;
    void loadFile (const File&);
    void chooseSound();
    void change (std::function<void (VeilProcessor::Settings&)>);
    void refresh();

    VeilProcessor& proc;
    veil::VeilLookAndFeel laf;
    veil::Analysis analysis;
    bool hover = false;

    TextButton partBtns[3], vibeBtns[veil::kNumVibes], keyBtns[4], shuffleBtn { "shuffle" };
    veil::Tile tiles[4];
    Slider keySlider, feelSlider;
    TextButton soundBtns[veil::kNumBuiltIn], sfzBtn { "load sfz" }, auditionBtn { "audition  (sample + midi loop)" }, hostBtn { "play in project" };
    Slider sampleMixSlider, soundMixSlider;
    veil::DragHandle dragHandle;
    std::unique_ptr<FileChooser> chooser;

    Rectangle<float> dropRect;
    int rowKey = 0, rowPart = 0, rowVibe = 0, rowKeyShift = 0, rowFeel = 0, rowSound = 0, rowMix = 0, rowAudition = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VeilEditor)
};
