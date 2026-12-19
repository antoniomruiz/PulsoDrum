#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace pulso {
using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout PulsoProcessor::makeLayout() {
    APVTS::ParameterLayout layout;
    auto addFloat = [&](const char* id, const char* name, float min, float max,
                        float step, float def, const char* unit, float centre = 0.0f) {
        juce::NormalisableRange<float> range(min, max, step);
        if (centre > min && centre < max) range.setSkewForCentre(centre);
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(id, 1), name, range, def,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    addFloat(ids::threshold, "Threshold", -60, 0, 0.1f, -24, "dB");
    addFloat(ids::sensitivity, "Sensitivity", 0, 100, 1, 70, "%");
    addFloat(ids::retrigger, "Retrigger", 2, 150, 1, 22, "ms", 22);
    addFloat(ids::highpass, "Detector High Pass", 20, 2000, 1, 35, "Hz", 160);
    addFloat(ids::lowpass, "Detector Low Pass", 200, 18000, 1, 8500, "Hz", 3500);
    addFloat(ids::dynamics, "Dynamics", 0, 100, 1, 65, "%");
    addFloat(ids::mix, "Mix", 0, 100, 1, 100, "%");
    addFloat(ids::pitch, "Sample Pitch", -12, 12, 0.1f, 0, "st");
    addFloat(ids::output, "Output Gain", -24, 12, 0.1f, 0, "dB");
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(ids::invert, 1), "Wet Polarity Invert", false));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(ids::mode, 1), "Sample Mode",
        juce::StringArray { "Layer", "Round Robin", "Velocity" }, 0));
    return layout;
}

PulsoProcessor::PulsoProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PULSO_PARAMS", makeLayout()) {
    const std::array<const char*, 11> paramIDs { ids::threshold, ids::sensitivity, ids::retrigger,
        ids::highpass, ids::lowpass, ids::dynamics, ids::mix, ids::pitch, ids::output, ids::invert, ids::mode };
    for (std::size_t i = 0; i < paramIDs.size(); ++i) rawParams[i] = parameters.getRawParameterValue(paramIDs[i]);
    masterBank[0] = makeDemo(Demo::snare);
    exchange.publish(masterBank);
}

bool PulsoProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

Settings PulsoProcessor::readSettings() const noexcept {
    const auto raw = [this](std::size_t i) { return rawParams[i]->load(std::memory_order_relaxed); };
    Settings s;
    s.thresholdDb = raw(0);
    s.sensitivity = raw(1) / 100;
    s.retriggerMs = raw(2);
    s.highpassHz = raw(3);
    s.lowpassHz = raw(4);
    s.dynamics = raw(5) / 100;
    s.mix = raw(6) / 100;
    s.pitch = raw(7);
    s.outputDb = raw(8);
    s.invert = raw(9) > 0.5f;
    s.mode = static_cast<Mode>(juce::jlimit(0, 2, static_cast<int>(raw(10))));
    return s;
}

void PulsoProcessor::prepareToPlay(double sr, int) {
    engine.prepare(sr);
    bool changed = false;
    engine.setBank(exchange.acquire(changed));
    engine.setSettings(readSettings());
    engine.reset();
    hop = std::max(1, static_cast<int>(sr / 120.0));
    hopCounter = 0;
    hopInput = hopDetector = meterInput = meterOutput = 0;
    hopHit = false;
    meterDecay = static_cast<float>(std::exp(-1.0 / (std::max(sr, 8000.0) * 0.22)));
    historyEnd.store(0);
    hitCount.store(0);
    inputPeak.store(0);
    outputPeak.store(0);
    auditionSlot.store(-1);
    for (auto& cell : history) {
        cell.input.store(0); cell.detector.store(0); cell.hit.store(false);
    }
    setLatencySamples(0);
}

void PulsoProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    const int n = buffer.getNumSamples(), channels = getTotalNumInputChannels();
    for (int c = channels; c < getTotalNumOutputChannels(); ++c) buffer.clear(c, 0, n);
    if (channels < 1 || n == 0) return;
    bool changed = false;
    const auto* bank = exchange.acquire(changed);
    if (changed) engine.setBank(bank);
    engine.setSettings(readSettings());
    const int requested = auditionSlot.exchange(-1, std::memory_order_acq_rel);
    if (requested >= 0) engine.audition(requested);
    auto* l = buffer.getWritePointer(0);
    auto* r = channels > 1 ? buffer.getWritePointer(1) : nullptr;
    std::uint64_t hits = 0;
    for (int i = 0; i < n; ++i) {
        const float left = l[i], right = r ? r[i] : left;
        const auto f = engine.process(left, right, r == nullptr);
        l[i] = f.left;
        if (r) r[i] = f.right;
        const float input = std::max(std::abs(finite(left)), std::abs(finite(right)));
        const float output = r ? std::max(std::abs(f.left), std::abs(f.right)) : std::abs(f.left);
        meterInput = std::max(input, meterInput * meterDecay);
        meterOutput = std::max(output, meterOutput * meterDecay);
        hopInput = std::max(hopInput, input);
        hopDetector = std::max(hopDetector, f.detector);
        hopHit = hopHit || f.hit;
        if (f.hit) ++hits;
        if (++hopCounter >= hop) {
            writeHistory(hopInput, hopDetector, hopHit);
            hopCounter = 0; hopInput = hopDetector = 0; hopHit = false;
        }
    }
    if (hits) hitCount.fetch_add(hits, std::memory_order_relaxed);
    inputPeak.store(meterInput, std::memory_order_relaxed);
    outputPeak.store(meterOutput, std::memory_order_relaxed);
}

void PulsoProcessor::writeHistory(float input, float detection, bool fired) noexcept {
    const auto end = historyEnd.load(std::memory_order_relaxed);
    auto& cell = history[end % historySize];
    cell.input.store(input, std::memory_order_relaxed);
    cell.detector.store(detection, std::memory_order_relaxed);
    cell.hit.store(fired, std::memory_order_relaxed);
    historyEnd.store(end + 1, std::memory_order_release);
}
std::array<PulsoProcessor::HistoryPoint, PulsoProcessor::historySize> PulsoProcessor::getHistory() const noexcept {
    std::array<HistoryPoint, historySize> result {};
    const auto end = historyEnd.load(std::memory_order_acquire);
    const auto count = std::min(end, static_cast<std::uint64_t>(historySize));
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto& cell = history[(end - count + i) % historySize];
        result[historySize - count + i] = {
            cell.input.load(std::memory_order_relaxed),
            cell.detector.load(std::memory_order_relaxed),
            cell.hit.load(std::memory_order_relaxed)
        };
    }
    return result;
}

Bank PulsoProcessor::getBank() const {
    std::lock_guard<std::mutex> lock(bankMutex);
    return masterBank;
}
void PulsoProcessor::replaceSlot(int slot, SamplePtr sample) {
    if (slot < 0 || slot >= static_cast<int>(slotCount)) return;
    std::lock_guard<std::mutex> lock(bankMutex);
    masterBank[static_cast<std::size_t>(slot)] = std::move(sample);
    exchange.publish(masterBank);
}
void PulsoProcessor::loadDemo(int slot, Demo type) { replaceSlot(slot, makeDemo(type)); }
void PulsoProcessor::clearSlot(int slot) { replaceSlot(slot, nullptr); }

bool PulsoProcessor::loadWav(int slot, const juce::File& file, juce::String& error) {
    if (slot < 0 || slot >= static_cast<int>(slotCount)) {
        error = "Invalid slot"; return false;
    }
    if (!file.existsAsFile() || !file.hasFileExtension("wav;wave")) {
        error = "Choose a WAV file."; return false;
    }
    auto stream = file.createInputStream();
    if (!stream || !stream->openedOk()) { error = "Unable to open file."; return false; }
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    if (!reader) { error = "Unsupported or damaged WAV."; return false; }
    const auto frames = reader->lengthInSamples;
    const auto sr = reader->sampleRate;
    if (reader->numChannels < 1 || reader->numChannels > 2 || !std::isfinite(sr) || sr < 8000 || sr > 192000 ||
        frames < 1 || frames > static_cast<juce::int64>(maxFrames) ||
        static_cast<double>(frames) / sr > maxSampleSeconds) {
        error = "Use mono/stereo WAV, 8–192 kHz, <=10 s and <=480,000 frames.";
        return false;
    }
    const int count = static_cast<int>(frames);
    juce::AudioBuffer<float> data(static_cast<int>(reader->numChannels), count);
    data.clear();
    if (!reader->read(&data, 0, count, 0, true, true)) { error = "WAV decoding failed."; return false; }
    auto sample = std::make_shared<Sample>();
    sample->rate = sr;
    sample->name = file.getFileNameWithoutExtension().substring(0, 160).toStdString();
    const auto* l = data.getReadPointer(0);
    sample->left.assign(l, l + count);
    if (data.getNumChannels() == 2) {
        const auto* r = data.getReadPointer(1);
        sample->right.assign(r, r + count);
    }
    for (auto& v : sample->left) v = finite(v);
    for (auto& v : sample->right) v = finite(v);
    if (!sample->valid()) { error = "Invalid sample."; return false; }
    replaceSlot(slot, std::move(sample));
    error = juce::String();
    return true;
}

// Embed sample PCM in the Logic project rather than depending on external paths.
void PulsoProcessor::getStateInformation(juce::MemoryBlock& dest) {
    const auto bank = getBank();
    const auto tree = parameters.copyState();
    const auto xml = tree.createXml();
    if (!xml) return;
    juce::MemoryOutputStream out(dest, false);
    out.writeInt(0x50534431); // PSD1, schema v1
    out.writeString(xml->toString());
    for (const auto& sample : bank) {
        if (!sample || !sample->valid()) { out.writeInt(0); continue; }
        out.writeInt(static_cast<int>(sample->left.size()));
        out.writeInt(sample->right.empty() ? 1 : 2);
        out.writeDouble(sample->rate);
        out.writeString(juce::String::fromUTF8(sample->name.c_str()));
        for (const auto v : sample->left) out.writeFloat(v);
        for (const auto v : sample->right) out.writeFloat(v);
    }
}

void PulsoProcessor::setStateInformation(const void* data, int bytes) {
    if (data == nullptr || bytes < 4 || bytes > 40 * 1024 * 1024) return;
    juce::MemoryInputStream in(data, static_cast<std::size_t>(bytes), false);
    if (in.readInt() != 0x50534431) return;
    const auto xmlText = in.readString();
    if (xmlText.getNumBytesAsUTF8() > 65536) return;
    auto xml = juce::parseXML(xmlText);
    if (!xml) return;
    const auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.isValid() || !tree.hasType(parameters.state.getType())) return;
    Bank newBank;
    for (auto& sample : newBank) {
        if (in.getNumBytesRemaining() < 4) return;
        const int frames = in.readInt();
        if (frames == 0) continue;
        if (frames < 0 || frames > static_cast<int>(maxFrames) || in.getNumBytesRemaining() < 12) return;
        const int channels = in.readInt();
        const double sr = in.readDouble();
        if ((channels != 1 && channels != 2) || !std::isfinite(sr) || sr < 8000 || sr > 192000 ||
            static_cast<double>(frames) / sr > maxSampleSeconds) return;
        const auto name = in.readString();
        if (name.length() > 160 || in.getNumBytesRemaining() < static_cast<juce::int64>(frames) * channels * 4) return;
        auto s = std::make_shared<Sample>();
        s->name = name.toStdString(); s->rate = sr;
        s->left.resize(static_cast<std::size_t>(frames));
        for (auto& v : s->left) v = finite(in.readFloat());
        if (channels == 2) {
            s->right.resize(static_cast<std::size_t>(frames));
            for (auto& v : s->right) v = finite(in.readFloat());
        }
        if (!s->valid()) return;
        sample = std::move(s);
    }
    {
        std::lock_guard<std::mutex> lock(bankMutex);
        masterBank = std::move(newBank);
        exchange.publish(masterBank);
    }
    parameters.replaceState(tree);
}

juce::AudioProcessorEditor* PulsoProcessor::createEditor() { return new PulsoEditor(*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pulso::PulsoProcessor(); }
