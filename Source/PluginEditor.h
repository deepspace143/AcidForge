#pragma once
#include "PluginProcessor.h"
#include "ForgeLookAndFeel.h"
#include <array>

//==============================================================================
// Piano-roll style editor for the current pattern (one 16-step section at a time).
class StepGrid : public juce::Component, private juce::Timer
{
public:
    explicit StepGrid (AcidForgeProcessor& p);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    void setSection (int s) { section = juce::jlimit (0, 3, s); repaint(); }
    int  getSection() const { return section; }
    void shiftView (int semitones) { viewBase = juce::jlimit (0, 96, viewBase + semitones); repaint(); }

    static constexpr int labelW = 46, headerH = 26, colW = 52, noteRows = 25, rowH = 10, extraRowH = 16, numExtra = 7;
    static int totalHeight() { return headerH + noteRows * rowH + numExtra * extraRowH + 2; }
    static int totalWidth()  { return labelW + 16 * colW; }

private:
    void timerCallback() override { repaint(); }
    bool locate (juce::Point<int> pt, int& step, int& row, int& extra) const;

    AcidForgeProcessor& proc;
    int section = 0, viewBase = 36;
    int dragStep = -1, dragStartCv = 0;
};

//==============================================================================
class AcidForgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AcidForgeEditor (AcidForgeProcessor&);
    ~AcidForgeEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    struct Combo
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
    };
    struct Toggle
    {
        juce::ToggleButton button;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    };

    void timerCallback() override;
    void refreshPatternControls();
    void addKnob (Knob& k, const char* id, const char* text);
    void addCombo (Combo& c, const char* id, const char* text);
    void addToggle (Toggle& t, const char* id, const char* text);
    avl::Pattern& pat() { return proc.currentPattern(); }

    ForgeLookAndFeel laf;      // declared first: destroyed after all child components
    AcidForgeProcessor& proc;

    Knob tune, sub, cutoff, res, tracking, envMod, envDecay, accDecay, accent, vcaDecay, modAtt, modDec, modVcf, modVca, volume;
    Combo mainWave, subWave, subOct, seqMode, bank, patt, track;
    Toggle fullRange, extCutoff, run, rtAcc, rtSld, rtEnv, rtMute;
    juce::Slider tempo { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> tempoAtt;
    juce::Label tempoLabel;

    // pattern-level (not automatable) controls
    juce::ComboBox lengthBox, timeSigBox, shuffleBox, dirBox;
    juce::Slider   transposeSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::TextButton secBtn[4], octDown { "Oct -" }, octUp { "Oct +" };
    juce::TextButton clearBtn { "Clear" }, copyBtn { "Copy" }, pasteBtn { "Paste" },
                     rotLBtn { "<" }, rotRBtn { ">" }, randBtn { "Random" };
    juce::Label patLabel, hint;

    StepGrid grid;
    int shownBank = -1, shownPatt = -1;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> groups;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AcidForgeEditor)
};
