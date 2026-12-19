#pragma once
#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace pulso {
class PulsoLook final : public juce::LookAndFeel_V4 {
public:
    PulsoLook();
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int height) override;
};

class PulsoEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PulsoEditor(PulsoProcessor&);
    ~PulsoEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    struct Knob {
        juce::Label label;
        juce::Slider dial;
        std::unique_ptr<SliderAttachment> attachment;
    };
    struct Slot {
        juce::TextButton select, load, play, clear;
    };
    void timerCallback() override;
    void chooseFile(int slot);
    void refreshBank();
    void setSelected(int slot);
    void loadDemo(Demo);
    void paintWave(juce::Graphics&, juce::Rectangle<float>);
    void paintMeter(juce::Graphics&, juce::Rectangle<float>, float, const juce::String&);
    void status(const juce::String&, bool error = false);

    PulsoProcessor& processor;
    PulsoLook look;
    juce::TooltipWindow tooltips { this, 700 };
    std::array<Knob, 9> knobs;
    std::array<Slot, slotCount> rows;
    juce::ComboBox mode;
    juce::TextButton polarity { "POLARITY Ø" };
    juce::TextButton kick { "Kick" }, snare { "Snare" }, tom { "Tom" };
    std::unique_ptr<ComboAttachment> modeAttachment;
    std::unique_ptr<ButtonAttachment> polarityAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label statusLabel;
    Bank lastBank;
    int selected = 0;
    std::uint64_t lastHit = 0;
    float flash = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PulsoEditor)
};
}
