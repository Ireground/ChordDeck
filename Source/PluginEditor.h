#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class ChordDeckEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    explicit ChordDeckEditor (ChordDeckProcessor&);
    ~ChordDeckEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { fileHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { fileHover = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    using R = juce::Rectangle<float>;

    struct Btn
    {
        R r;
        std::function<juce::String()> text;
        std::function<bool()> on;                 // lit?
        std::function<void (bool right)> click;
        juce::Colour col;
        std::function<bool()> enabled;            // may be empty (= always)
        float font = 11.0f;
        int kind = 0;                             // 0 normal, 1 drag source, 2 listen, 3 solid colour
    };
    struct Sld
    {
        R r;
        const char* id;
        juce::String label;
        float lo, hi, def, wheel;
        juce::Colour col;
        std::function<juce::String (float)> fmt;
    };
    struct Pnl { R r; juce::String title; juce::Colour dot; };

    enum Kind { None, Button, Slider, Slot, Swap, Roll };
    struct Target { Kind kind = None; int index = -1; bool operator!= (const Target& o) const { return kind != o.kind || index != o.index; } };

    void timerCallback() override;
    void layout();
    Target findTarget (juce::Point<float>) const;
    juce::Point<float> toBase (juce::Point<float> p) const { return p / scale; }
    R slotRect (int i) const;
    void refreshAlternatives();
    void flash (const juce::String& msg, bool error = false);
    void startMidiDrag();
    void chooseMidiFile();
    void setSliderValue (int i, float v);

    void drawPanel (juce::Graphics&, const Pnl&) const;
    void drawPill (juce::Graphics&, R, const juce::String&, juce::Colour fill, juce::Colour text, float font = 11.0f) const;
    void drawButton (juce::Graphics&, int i) const;
    void drawSlider (juce::Graphics&, int i) const;
    void drawRoll (juce::Graphics&) const;

    ChordDeckProcessor& proc;
    std::vector<Btn> btns;
    std::vector<Sld> slds;
    std::vector<Pnl> panels;
    R pTitle, pProg, rKey, rStrip, rRoll, rSwap, rInfo;
    std::vector<R> swapRects;
    std::vector<cd::Chord> alts;
    int altsFor = -2, altsVersion = -1;

    float scale = 1.0f;
    bool sizeReady = false;
    Target hover, active;
    int selSlot = -1;
    int dragContent = 0;
    bool midiDragging = false, fileHover = false;
    float dragStartX = 0, dragStartVal = 0;
    juce::String message;
    bool messageError = false;
    double messageTime = -100.0;
    int lastVersion = -1, lastSounding = -2, lastRec = -1;
    double lastPos = -2.0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordDeckEditor)
};
