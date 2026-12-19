#include "PluginEditor.h"

namespace pulso {
namespace {
const juce::Colour bg(0xff101518), panel(0xff1a2226), inset(0xff10191d),
    border(0xff36454b), ink(0xffe6f0ee), muted(0xff8da4a7),
    teal(0xff65e3ce), amber(0xffffb967), red(0xffff7875);
juce::Font font(float size, int flags = juce::Font::plain) {
    return juce::Font(juce::FontOptions(size, flags));
}
void label(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
           float size = 12.0f, juce::Colour colour = muted, bool bold = false,
           juce::Justification align = juce::Justification::centredLeft) {
    g.setColour(colour); g.setFont(font(size, bold ? juce::Font::bold : juce::Font::plain));
    g.drawText(s, r, align, true);
}
void card(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour = panel) {
    g.setColour(colour); g.fillRoundedRectangle(r, 10.0f);
    g.setColour(border); g.drawRoundedRectangle(r, 10.0f, 1.0f);
}
float meterScale(float value) {
    return juce::jlimit(0.0f, 1.0f,
        (juce::Decibels::gainToDecibels(std::max(value, 0.000001f), -60.0f) + 60.0f) / 60.0f);
}
}

PulsoLook::PulsoLook() {
    setColour(juce::Slider::textBoxTextColourId, ink);
    setColour(juce::Slider::textBoxBackgroundColourId, inset);
    setColour(juce::Slider::textBoxOutlineColourId, border);
    setColour(juce::Slider::textBoxHighlightColourId, teal.withAlpha(0.28f));
    setColour(juce::Slider::rotarySliderFillColourId, teal);
    setColour(juce::TextButton::buttonColourId, inset);
    setColour(juce::TextButton::buttonOnColourId, teal.withAlpha(0.25f).overlaidWith(inset.withAlpha(0.2f)));
    setColour(juce::TextButton::textColourOffId, ink);
    setColour(juce::TextButton::textColourOnId, teal);
    setColour(juce::ComboBox::backgroundColourId, inset);
    setColour(juce::ComboBox::outlineColourId, border);
    setColour(juce::ComboBox::textColourId, ink);
    setColour(juce::ComboBox::arrowColourId, teal);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::textColourId, ink);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, teal.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, ink);
    setColour(juce::TooltipWindow::backgroundColourId, inset);
    setColour(juce::TooltipWindow::textColourId, ink);
    setColour(juce::TooltipWindow::outlineColourId, border);
}

void PulsoLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                                float pos, float start, float end, juce::Slider& slider) {
    auto area = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                       static_cast<float>(w), static_cast<float>(h)).reduced(5);
    const float radius = std::min(area.getWidth(), area.getHeight()) * 0.45f;
    if (radius < 6.0f) return;
    const auto c = area.getCentre();
    auto arc = [&](float angle, juce::Colour colour, float width) {
        juce::Path p;
        p.addCentredArc(c.x, c.y, radius, radius, 0, start, angle, true);
        g.setColour(colour); g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved,
                                                               juce::PathStrokeType::rounded));
    };
    arc(end, border.brighter(0.18f), 3.6f);
    const float angle = start + pos * (end - start);
    if (pos > 0.001f) arc(angle, slider.findColour(juce::Slider::rotarySliderFillColourId), 3.6f);
    const auto dial = juce::Rectangle<float>(radius * 1.48f, radius * 1.48f).withCentre(c);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff425159), c.x, dial.getY(),
                                          juce::Colour(0xff1b2529), c.x, dial.getBottom(), false));
    g.fillEllipse(dial);
    g.setColour(border.brighter(0.15f)); g.drawEllipse(dial, 1.1f);
    juce::Path pointer;
    pointer.startNewSubPath(c.x + std::sin(angle) * radius * 0.26f, c.y - std::cos(angle) * radius * 0.26f);
    pointer.lineTo(c.x + std::sin(angle) * radius * 0.63f, c.y - std::cos(angle) * radius * 0.63f);
    g.setColour(ink); g.strokePath(pointer, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved,
                                                              juce::PathStrokeType::rounded));
}
void PulsoLook::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                    const juce::Colour& colour, bool hover, bool down) {
    auto r = button.getLocalBounds().toFloat().reduced(0.5f);
    auto fill = colour;
    if (button.getToggleState()) fill = juce::Colour(0xff23443f);
    if (hover) fill = fill.brighter(0.16f);
    if (down) fill = fill.darker(0.2f);
    if (!button.isEnabled()) fill = fill.withMultipliedAlpha(0.45f);
    g.setColour(fill); g.fillRoundedRectangle(r, 6);
    g.setColour(button.getToggleState() ? teal.withAlpha(0.8f) : border);
    g.drawRoundedRectangle(r, 6, 1.0f);
}
juce::Font PulsoLook::getTextButtonFont(juce::TextButton&, int height) {
    return font(std::min(13.0f, static_cast<float>(height) * 0.55f), juce::Font::bold);
}

PulsoEditor::PulsoEditor(PulsoProcessor& p) : AudioProcessorEditor(&p), processor(p) {
    setLookAndFeel(&look);
    const std::array<const char*, 9> names { "THRESHOLD", "SENSITIVITY", "RETRIGGER",
        "LOW CUT", "HIGH CUT", "DYNAMICS", "MIX", "PITCH", "OUTPUT" };
    const std::array<const char*, 9> param { ids::threshold, ids::sensitivity, ids::retrigger,
        ids::highpass, ids::lowpass, ids::dynamics, ids::mix, ids::pitch, ids::output };
    const std::array<const char*, 9> tips {
        "Minimum filtered signal level for drum detection.",
        "Higher values allow less pronounced transients.",
        "Minimum time between automatic triggers.",
        "High-pass filter on the detector only; reduces low-frequency bleed.",
        "Low-pass filter on the detector only; reduces cymbal bleed.",
        "How much input hit velocity changes sample volume.",
        "0% original audio, 100% sample replacement. Empty bank passes dry audio.",
        "Transposition in semitones, applied to newly triggered voices.",
        "Gain after dry/wet mix. Watch the output meter for clipping."
    };
    const std::array<const char*, 9> suffix { " dB", " %", " ms", " Hz", " Hz", " %", " %", " st", " dB" };
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        auto& k = knobs[i];
        k.label.setText(names[i], juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setFont(font(11.5f, juce::Font::bold));
        k.label.setColour(juce::Label::textColourId, muted);
        addAndMakeVisible(k.label);
        k.dial.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.dial.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f,
                                   juce::MathConstants<float>::pi * 2.75f, true);
        k.dial.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 84, 22);
        k.dial.setTooltip(tips[i]);
        k.dial.setName(names[i]);
        // The text box carries the engineering unit; APVTS owns the actual range.
        k.attachment = std::make_unique<SliderAttachment>(processor.parameters, param[i], k.dial);
        const auto unit = juce::String(suffix[i]);
        const int precision = (i == 0 || i == 7 || i == 8) ? 1 : 0;
        k.dial.textFromValueFunction = [unit, precision](double value) { return juce::String(value, precision) + unit; };
        k.dial.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue(); };
        k.dial.updateText();
        k.dial.setColour(juce::Slider::rotarySliderFillColourId, i >= 6 ? amber : teal);
        addAndMakeVisible(k.dial);
    }
    mode.addItem("Layer · all samples", 1);
    mode.addItem("Round Robin · alternate", 2);
    mode.addItem("Velocity · soft to loud", 3);
    mode.setTooltip("Layer: all loaded slots. Round Robin: alternate. Velocity: order slots soft to loud.");
    addAndMakeVisible(mode);
    modeAttachment = std::make_unique<ComboAttachment>(processor.parameters, ids::mode, mode);
    polarity.setClickingTogglesState(true);
    polarity.setTooltip("Invert the polarity of the sample signal only. Does not time-align samples.");
    addAndMakeVisible(polarity);
    polarityAttachment = std::make_unique<ButtonAttachment>(processor.parameters, ids::invert, polarity);
    for (auto* b : { &kick, &snare, &tom }) {
        b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff243939));
        b->setTooltip("Load original synthetic demonstration sound into the selected slot.");
        addAndMakeVisible(*b);
    }
    kick.onClick = [this] { loadDemo(Demo::kick); };
    snare.onClick = [this] { loadDemo(Demo::snare); };
    tom.onClick = [this] { loadDemo(Demo::tom); };
    for (int i = 0; i < static_cast<int>(slotCount); ++i) {
        auto& row = rows[static_cast<std::size_t>(i)];
        row.select.setTooltip("Select this slot for loading a factory demo.");
        row.load.setButtonText("FILE");
        row.load.setTooltip("Load a WAV, AIFF or FLAC file into slot " + juce::String(i + 1));
        row.play.setButtonText("▶");
        row.play.setTooltip("Audition sample through the wet output. Logic must be processing audio.");
        row.clear.setButtonText("×");
        row.clear.setTooltip("Remove this sample.");
        row.select.onClick = [this, i] { setSelected(i); };
        row.load.onClick = [this, i] { chooseFile(i); };
        row.play.onClick = [this, i] { processor.audition(i); setSelected(i); };
        row.clear.onClick = [this, i] {
            processor.clearSlot(i); setSelected(i); refreshBank(); status("Slot " + juce::String(i + 1) + " cleared.");
        };
        for (auto* b : { &row.select, &row.load, &row.play, &row.clear }) addAndMakeVisible(*b);
    }
    statusLabel.setFont(font(12.0f));
    statusLabel.setColour(juce::Label::textColourId, muted);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setMinimumHorizontalScale(0.85f);
    addAndMakeVisible(statusLabel);
    for (auto* button : { &importBank, &openBank, &saveBank }) {
        button->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff243939));
        addAndMakeVisible(*button);
    }
    importBank.setTooltip("Select 1–8 WAV/AIFF/FLAC files. Replaces all slots. Files are sorted by name.");
    openBank.setTooltip("Open a .pulso bank. Replaces all slots and restores playback mode.");
    saveBank.setTooltip("Export the eight slots and playback mode as one portable .pulso file.");
    importBank.onClick = [this] { chooseBank(BankAction::importAudio); };
    openBank.onClick = [this] { chooseBank(BankAction::openPulso); };
    saveBank.onClick = [this] { chooseBank(BankAction::savePulso); };
    captureChannels.addItem("Mono", 1); captureChannels.addItem("Stereo", 2);
    captureChannels.setSelectedId(2, juce::dontSendNotification);
    captureChannels.setTooltip("Capture in one channel or two channels. Mono sums left and right at equal gain.");
    captureSource.addItem("Samples only", 1); captureSource.addItem("Output mix", 2);
    captureSource.setSelectedId(1, juce::dontSendNotification);
    captureSource.setTooltip("Samples only ignores the dry/wet blend. Output mix records the actual plugin output.");
    for (auto* c : { &captureChannels, &captureSource }) addAndMakeVisible(*c);
    for (auto* b : { &captureToggle, &exportWav, &revealWav, &discardTake }) addAndMakeVisible(*b);
    addAndMakeVisible(dragWav);
    captureToggle.setTooltip("Arm while stopped, then press Play in Logic. Stop to finish the take.");
    exportWav.setTooltip("Export the finished take as a 32-bit float WAV.");
    dragWav.setTooltip("Click and drag the exported file below existing Logic tracks to create an audio track.");
    revealWav.setTooltip("Reveal the exported WAV in Finder.");
    discardTake.setTooltip("Discard the in-memory take. Does not delete exported files.");
    captureToggle.onClick = [this] { captureAction(); };
    exportWav.onClick = [this] { chooseCaptureFile(); };
    discardTake.onClick = [this] {
        if (processor.discardCapture()) status("Take discarded. Any exported WAV remains on disk.");
        else status("Stop and wait for the capture to finish.", true);
        refreshCapture();
    };
    revealWav.onClick = [this] {
        const auto file = processor.lastCaptureFile();
        if (file.existsAsFile()) file.revealToUser();
        else status("Export a WAV first.", true);
    };
    // A click is a Finder fallback; dragging invokes the native file-drop operation.
    dragWav.onClick = revealWav.onClick;
    captureStatus.setFont(font(11.5f, juce::Font::bold));
    captureStatus.setColour(juce::Label::textColourId, muted);
    captureStatus.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(captureStatus);
    refreshCapture();
    status("Open a .pulso, import audio or choose an original demo.");
    refreshBank();
    setSelected(0);
    setSize(1080, 751);
    setResizable(false, false);
    startTimerHz(30);
}
PulsoEditor::~PulsoEditor() {
    stopTimer();
    chooser.reset();
    setLookAndFeel(nullptr);
}

void PulsoEditor::status(const juce::String& text, bool error) {
    statusLabel.setColour(juce::Label::textColourId, error ? red : muted);
    statusLabel.setText(text, juce::dontSendNotification);
}
void PulsoEditor::setSelected(int i) {
    selected = juce::jlimit(0, static_cast<int>(slotCount) - 1, i);
    for (int n = 0; n < static_cast<int>(slotCount); ++n)
        rows[static_cast<std::size_t>(n)].select.setToggleState(n == selected, juce::dontSendNotification);
    repaint(686, 76, 370, 560);
}
void PulsoEditor::refreshBank() {
    const auto bank = processor.getBank();
    for (std::size_t i = 0; i < slotCount; ++i) {
        const auto& s = bank[i];
        const juce::String prefix = juce::String(static_cast<int>(i + 1)).paddedLeft('0', 2) + "  ";
        rows[i].select.setButtonText(prefix + (s ? juce::String::fromUTF8(s->name.c_str()) : juce::String("Empty")));
        rows[i].play.setEnabled(s != nullptr);
        rows[i].clear.setEnabled(s != nullptr);
    }
    lastBank = bank;
}
void PulsoEditor::loadDemo(Demo type) {
    processor.loadDemo(selected, type); refreshBank();
    status("Demo loaded into slot " + juce::String(selected + 1) + ".");
}
void PulsoEditor::chooseFile(int slot) {
    if (chooser) return;
    setSelected(slot);
    chooser = std::make_unique<juce::FileChooser>("Choose a drum sample (WAV, AIFF, FLAC)",
                  juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.wave;*.aif;*.aiff;*.flac");
    juce::Component::SafePointer<PulsoEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, slot](const juce::FileChooser& result) {
            if (safe == nullptr) return;
            const auto file = result.getResult();
            if (file != juce::File()) {
                juce::String error;
                if (safe->processor.loadAudio(slot, file, error)) {
                    safe->refreshBank(); safe->status("Loaded " + file.getFileName());
                } else safe->status(error, true);
            }
            // Defer chooser deletion until its callback has unwound; keep editor lifetime safe.
            juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->chooser.reset(); });
        });
}
void PulsoEditor::chooseBank(BankAction action) {
    if (chooser) return;
    const bool saving = action == BankAction::savePulso;
    const bool importing = action == BankAction::importAudio;
    auto folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (saving) folder = folder.getChildFile("Pulso Bank.pulso");
    chooser = std::make_unique<juce::FileChooser>(
        saving ? "Save samples as a .pulso bank" :
            importing ? "Import 1–8 audio files (replace all slots)" : "Open .pulso (replace all slots)",
        folder, importing ? "*.wav;*.wave;*.aif;*.aiff;*.flac" : "*.pulso");
    juce::Component::SafePointer<PulsoEditor> safe(this);
    int flags = juce::FileBrowserComponent::canSelectFiles;
    flags |= saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting)
                    : juce::FileBrowserComponent::openMode;
    if (importing) flags |= juce::FileBrowserComponent::canSelectMultipleItems;
    chooser->launchAsync(flags, [safe, saving, importing](const juce::FileChooser& result) {
        if (safe == nullptr) return;
        juce::String error;
        if (importing) {
            const auto files = result.getResults();
            if (!files.isEmpty()) {
                if (safe->processor.importAudioBank(files, error)) {
                    safe->refreshBank(); safe->setSelected(0);
                    safe->status("Imported " + juce::String(files.size()) + " sample(s). SAVE .PULSO to export.");
                } else safe->status(error, true);
            }
        } else {
            const auto file = result.getResult();
            if (file != juce::File()) {
                if (saving) {
                    if (safe->processor.savePulso(file, error))
                        safe->status("Saved " + file.getFileName());
                    else safe->status(error, true);
                } else {
                    if (safe->processor.openPulso(file, error)) {
                        safe->refreshBank(); safe->setSelected(0); safe->status("Opened " + file.getFileName());
                    } else safe->status(error, true);
                }
            }
        }
        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->chooser.reset(); });
    });
}

juce::String PulsoEditor::captureTime(std::size_t frames, double rate) {
    if (rate <= 0) return "00:00";
    const auto seconds = static_cast<int>(static_cast<double>(frames) / rate);
    return juce::String(seconds / 60).paddedLeft('0', 2) + ":" + juce::String(seconds % 60).paddedLeft('0', 2);
}

void PulsoEditor::captureAction() {
    const auto info = processor.captureInfo();
    if (info.armed || info.recording) {
        processor.stopCapture();
        status("Capture stopped. Export the take when ready.");
    } else if (!info.exists) {
        juce::String error;
        if (processor.startCapture(captureChannels.getSelectedId() == 1 ? 1 : 2,
                captureSource.getSelectedId() == 1 ? capture::Source::wet : capture::Source::mix, error))
            status("Capture armed. Play Logic from the desired start; stop after the final tail.");
        else status(error, true);
    } else {
        status("Export or discard the previous take first.", true);
    }
    refreshCapture();
}

void PulsoEditor::chooseCaptureFile() {
    if (chooser) return;
    const auto info = processor.captureInfo();
    if (!info.ready || !info.frames) { status("No completed capture to export.", true); return; }
    auto file = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                    .getChildFile(info.channels == 1 ? "Pulso Mono.wav" : "Pulso Stereo.wav");
    chooser = std::make_unique<juce::FileChooser>("Export WAV capture", file, "*.wav");
    juce::Component::SafePointer<PulsoEditor> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                        juce::FileBrowserComponent::warnAboutOverwriting,
        [safe](const juce::FileChooser& result) {
            if (safe == nullptr) return;
            const auto target = result.getResult();
            if (target != juce::File()) {
                juce::String error;
                if (safe->processor.exportCapture(target, error)) {
                    // Release memory only after a successful export; lastExport retains the actual path.
                    safe->processor.discardCapture();
                    safe->status("WAV exported. Drag to empty Tracks area at the original start position.");
                } else safe->status(error, true);
                safe->refreshCapture();
            }
            juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->chooser.reset(); });
        });
}

void PulsoEditor::refreshCapture() {
    const auto info = processor.captureInfo();
    const auto file = processor.lastCaptureFile();
    captureToggle.setEnabled(!info.exists || info.armed || info.recording);
    captureToggle.setButtonText(info.armed || info.recording ? "STOP" : "ARM CAPTURE");
    captureChannels.setEnabled(!info.exists); captureSource.setEnabled(!info.exists);
    exportWav.setEnabled(info.ready && info.frames > 0);
    discardTake.setEnabled(info.ready);
    const bool exported = file.existsAsFile();
    dragWav.setVisible(exported); revealWav.setVisible(exported);
    if (exported) dragWav.setFile(file);
    juce::String state;
    if (info.armed) state = "ARMED · " + captureTime(info.capacity, info.rate) + " MAX";
    else if (info.recording) state = "REC " + captureTime(info.frames, info.rate) + " / " + captureTime(info.capacity, info.rate);
    else if (info.exists && !info.ready) state = "FINISHING…";
    else if (info.end == capture::End::limit) state = "LIMIT · " + captureTime(info.frames, info.rate);
    else if (info.end == capture::End::discontinuity) state = "JUMP · " + captureTime(info.frames, info.rate);
    else if (info.end == capture::End::interrupted) state = "STOPPED · " + captureTime(info.frames, info.rate);
    else if (info.ready) state = "TAKE · " + captureTime(info.frames, info.rate);
    else state = exported ? "WAV READY" : "READY";
    captureStatus.setText(state, juce::dontSendNotification);
    captureStatus.setColour(juce::Label::textColourId, info.recording ? red : info.armed ? amber : muted);
    if (info.exists && info.startSample != capture::unknownPosition)
        captureStatus.setTooltip("Start position in host samples: " + juce::String(static_cast<juce::int64>(info.startSample)));
    else captureStatus.setTooltip("Exported audio starts at capture start. Align manually at the same timeline position.");
}

void PulsoEditor::timerCallback() {
    processor.reclaimBanks();
    refreshCapture();
    if (processor.getBank() != lastBank) refreshBank();
    const auto count = processor.getHitCount();
    if (count != lastHit) { flash = 1.0f; lastHit = count; }
    else flash *= 0.78f;
    repaint();
}

void PulsoEditor::resized() {
    for (int i = 0; i < 9; ++i) {
        const int col = i % 3, row = i / 3;
        const int x = 40 + col * 207, y = 305 + row * 104;
        knobs[static_cast<std::size_t>(i)].label.setBounds(x, y, 198, 18);
        knobs[static_cast<std::size_t>(i)].dial.setBounds(x + 32, y + 20, 134, 83);
    }
    mode.setBounds(706, 130, 330, 32);
    kick.setBounds(706, 194, 104, 30);
    snare.setBounds(819, 194, 104, 30);
    tom.setBounds(932, 194, 104, 30);
    for (int i = 0; i < static_cast<int>(slotCount); ++i) {
        auto& r = rows[static_cast<std::size_t>(i)];
        const int y = 255 + i * 41;
        r.select.setBounds(706, y, 189, 34);
        r.load.setBounds(901, y, 57, 34);
        r.play.setBounds(964, y, 33, 34);
        r.clear.setBounds(1003, y, 33, 34);
    }
    polarity.setBounds(706, 585, 143, 30);
    importBank.setBounds(24, 635, 213, 30);
    openBank.setBounds(245, 635, 190, 30);
    saveBank.setBounds(443, 635, 190, 30);
    captureChannels.setBounds(24, 678, 98, 30);
    captureSource.setBounds(130, 678, 146, 30);
    captureToggle.setBounds(284, 678, 132, 30);
    exportWav.setBounds(424, 678, 120, 30);
    dragWav.setBounds(552, 678, 145, 30);
    revealWav.setBounds(705, 678, 78, 30);
    discardTake.setBounds(791, 678, 86, 30);
    captureStatus.setBounds(885, 678, 171, 30);
    statusLabel.setBounds(24, 724, 1032, 22);
}

void PulsoEditor::paintMeter(juce::Graphics& g, juce::Rectangle<float> r, float value, const juce::String& title) {
    label(g, title, r.withWidth(32).toNearestInt(), 11, muted, true);
    auto bar = r.withTrimmedLeft(38).withTrimmedRight(48).reduced(0, 6);
    g.setColour(inset); g.fillRoundedRectangle(bar, 3);
    const auto fill = bar.withWidth(bar.getWidth() * meterScale(value));
    g.setColour(value >= 1.0f ? red : teal); g.fillRoundedRectangle(fill, 3);
    const float dB = juce::Decibels::gainToDecibels(value, -60.0f);
    label(g, (value < 0.001f ? juce::String("-∞") : juce::String(dB, 1)) + " dB",
        r.withLeft(r.getRight() - 47).toNearestInt(), 11, value >= 1.0f ? red : ink, false, juce::Justification::centredRight);
}

void PulsoEditor::paintWave(juce::Graphics& g, juce::Rectangle<float> r) {
    g.setColour(inset); g.fillRoundedRectangle(r, 6);
    const auto plot = r.reduced(10, 10);
    const float mid = plot.getCentreY(), half = plot.getHeight() * 0.48f;
    g.setColour(border.withAlpha(0.6f));
    for (int i = 0; i <= 8; ++i) {
        const float x = plot.getX() + plot.getWidth() * static_cast<float>(i) / 8.0f;
        g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
    }
    for (int i = 0; i <= 4; ++i)
        g.drawHorizontalLine(static_cast<int>(plot.getY() + plot.getHeight() * i / 4.0f), plot.getX(), plot.getRight());
    const auto data = processor.getHistory();
    juce::Path waveform, detection;
    auto xOf = [&](int i) { return plot.getX() + plot.getWidth() * static_cast<float>(i) /
                                 static_cast<float>(PulsoProcessor::historySize - 1); };
    waveform.startNewSubPath(xOf(0), mid);
    for (int i = 0; i < PulsoProcessor::historySize; ++i) {
        const auto& p = data[static_cast<std::size_t>(i)];
        const float x = xOf(i), a = meterScale(p.input) * half;
        waveform.lineTo(x, mid - a);
        const float d = mid - meterScale(p.detector) * half;
        if (i == 0) detection.startNewSubPath(x, d); else detection.lineTo(x, d);
    }
    for (int i = PulsoProcessor::historySize - 1; i >= 0; --i)
        waveform.lineTo(xOf(i), mid + meterScale(data[static_cast<std::size_t>(i)].input) * half);
    waveform.closeSubPath();
    g.setColour(teal.withAlpha(0.26f)); g.fillPath(waveform);
    g.setColour(teal.withAlpha(0.85f)); g.strokePath(waveform, juce::PathStrokeType(0.8f));
    g.setColour(amber.withAlpha(0.88f)); g.strokePath(detection, juce::PathStrokeType(1.0f));
    const auto threshold = processor.parameters.getRawParameterValue(ids::threshold)->load();
    const float line = mid - ((threshold + 60.0f) / 60.0f) * half;
    const float dash[] { 5.0f, 4.0f };
    g.setColour(amber.withAlpha(0.6f));
    g.drawDashedLine(juce::Line<float>(plot.getX(), line, plot.getRight(), line), dash, 2, 1);
    for (int i = 0; i < PulsoProcessor::historySize; ++i) {
        if (!data[static_cast<std::size_t>(i)].hit) continue;
        const auto x = xOf(i);
        g.setColour(amber.withAlpha(0.72f)); g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
        g.setColour(amber); g.fillEllipse(x - 2.6f, plot.getY(), 5.2f, 5.2f);
    }
}
void PulsoEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    // Wordmark and compact global metering.
    g.setColour(teal); g.fillRoundedRectangle(24, 18, 8, 41, 4);
    label(g, "PULSO", {44, 13, 135, 32}, 28, ink, true);
    label(g, "DRUM REPLACER", {45, 45, 220, 17}, 12, teal, true);
    g.setColour(border); g.drawVerticalLine(176, 18, 59);
    label(g, "AMR-Sound", {188, 16, 130, 25}, 18, ink, true);
    label(g, "v0.3.1", {189, 43, 125, 17}, 11, muted);
    g.setColour(flash > 0.05f ? teal.withMultipliedAlpha(0.35f + flash * 0.65f) : border);
    g.fillEllipse(326, 26, 13, 13);
    label(g, "HITS  " + juce::String(static_cast<juce::int64>(processor.getHitCount())), {347, 20, 120, 25}, 13, ink, true);
    paintMeter(g, {505, 13, 550, 24}, processor.getInputPeak(), "IN");
    paintMeter(g, {505, 39, 550, 24}, processor.getOutputPeak(), "OUT");

    card(g, {24, 76, 644, 194});
    label(g, "TRANSIENT MONITOR", {40, 88, 248, 23}, 14, ink, true);
    label(g, "2 SEC  /  LOG LEVEL", {490, 88, 158, 23}, 11, muted, false, juce::Justification::centredRight);
    paintWave(g, {40, 117, 612, 119});
    g.setColour(teal); g.fillRoundedRectangle(41, 248, 12, 4, 2);
    label(g, "Input", {59, 240, 72, 20}, 11, muted);
    g.setColour(amber); g.fillRoundedRectangle(139, 248, 12, 4, 2);
    label(g, "Detector / threshold", {157, 240, 156, 20}, 11, muted);
    g.setColour(amber); g.fillEllipse(327, 246, 8, 8);
    label(g, "Detected hit", {341, 240, 110, 20}, 11, muted);

    card(g, {24, 282, 644, 341});
    label(g, "DETECTION & OUTPUT", {40, 285, 600, 19}, 12, ink, true);
    g.setColour(border.withAlpha(0.6f));
    for (int i = 1; i <= 2; ++i) {
        g.drawVerticalLine(36 + i * 207, 308, 614);
        g.drawHorizontalLine(304 + i * 104, 40, 652);
    }

    card(g, {686, 76, 370, 547});
    label(g, "SAMPLE BANK", {706, 87, 190, 25}, 16, ink, true);
    int populated = 0;
    for (const auto& s : lastBank) if (s) ++populated;
    label(g, juce::String(populated) + " / 8", {949, 88, 87, 23}, 13, teal, true, juce::Justification::centredRight);
    label(g, "PLAYBACK MODE", {706, 111, 330, 17}, 11, muted, true);
    label(g, "DEMO → SELECTED SLOT " + juce::String(selected + 1), {706, 174, 330, 18}, 11, muted, true);
    label(g, "SLOT / SAMPLE", {706, 232, 175, 20}, 11, muted, true);
    label(g, "LOAD", {901, 232, 57, 20}, 10, muted, true, juce::Justification::centred);
    label(g, "PLAY", {964, 232, 33, 20}, 10, muted, true, juce::Justification::centred);
    label(g, "DEL", {1003, 232, 33, 20}, 10, muted, true, juce::Justification::centred);
    label(g, "Wet only", {857, 586, 177, 24}, 11, muted);
    label(g, "Import / Open replaces the bank. Save first.", {648, 635, 408, 30}, 12, muted);
    g.setColour(border); g.drawHorizontalLine(671, 24, 1056);
}
}
