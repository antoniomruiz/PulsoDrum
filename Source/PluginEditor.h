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
    enum class BankAction { importAudio, openPulso, savePulso };
    void chooseBank(BankAction);
    void refreshBank();
    void captureAction();
    void chooseCaptureFile();
    void refreshCapture();
    static juce::String captureTime(std::size_t frames, double rate);
    class DragExportButton final : public juce::TextButton {
    public:
        DragExportButton() : juce::TextButton("DRAG TO LOGIC") {}
        void setFile(juce::File path) { file = std::move(path); setEnabled(file.existsAsFile()); }
        void mouseDown(const juce::MouseEvent& e) override { dragging = false; juce::TextButton::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!dragging && e.getDistanceFromDragStart() > 5 && file.existsAsFile()) {
                dragging = true;
                juce::StringArray files; files.add(file.getFullPathName());
                if (!juce::DragAndDropContainer::performExternalDragDropOfFiles(files, false, this))
                    file.revealToUser();
            } else if (!dragging) juce::TextButton::mouseDrag(e);
        }
    private:
        juce::File file;
        bool dragging = false;
    };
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
    juce::TextButton importBank { "IMPORT AUDIO BANK" }, openBank { "OPEN .PULSO" }, saveBank { "SAVE .PULSO" };
    juce::ComboBox captureChannels, captureSource;
    juce::TextButton captureToggle { "ARM CAPTURE" }, exportWav { "EXPORT WAV" },
                     revealWav { "FINDER" }, discardTake { "DISCARD" };
    DragExportButton dragWav;
    juce::Label captureStatus;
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
