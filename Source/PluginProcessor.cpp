#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <filesystem>
#include <fstream>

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
    const auto previousRate = captureRate.exchange(sr);
    if (previousRate > 0 && previousRate != sr) recorder.interrupt();
    else recorder.transportReset();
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
    std::optional<capture::Recorder::Block> captureBlock;
    if (recorder.activeCapture() && !isNonRealtime()) {
        capture::Transport t;
        if (auto* playHead = getPlayHead()) {
            if (const auto position = playHead->getPosition()) {
                t.knownPlaying = true;
                t.playing = position->getIsPlaying();
                if (const auto time = position->getTimeInSamples()) t.position = static_cast<std::int64_t>(*time);
            }
        }
        captureBlock.emplace(recorder, t, n, captureRate.load(std::memory_order_relaxed));
    }
    std::uint64_t hits = 0;
    for (int i = 0; i < n; ++i) {
        const float left = l[i], right = r ? r[i] : left;
        const auto f = engine.process(left, right, r == nullptr);
        l[i] = f.left;
        if (r) r[i] = f.right;
        if (captureBlock) captureBlock->push(f.wetLeft, f.wetRight, f.left, r ? f.right : f.left);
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

bool PulsoProcessor::startCapture(int channels, capture::Source source, juce::String& error) {
    const auto rate = captureRate.load(std::memory_order_acquire);
    if (rate < 8000 || rate > 192000 || !std::isfinite(rate)) {
        error = "Play Logic once to initialise the audio engine."; return false;
    }
    std::string reason;
    if (!recorder.start(rate, channels, source, reason)) {
        error = juce::String::fromUTF8(reason.c_str()); return false;
    }
    error = juce::String(); return true;
}

bool PulsoProcessor::exportCapture(const juce::File& file, juce::String& error) {
    if (!file.hasFileExtension("wav")) { error = "Choose a .wav filename."; return false; }
    const auto* take = recorder.completedTake();
    if (!take) { error = "Stop the capture and wait for it to finish first."; return false; }
    // The complete take is immutable after the audio reader quiesces. All disk I/O runs on the UI thread.
    try {
        juce::TemporaryFile temp(file);
        std::ofstream out(std::filesystem::u8path(temp.getFile().getFullPathName().toStdString()),
                          std::ios::binary | std::ios::trunc);
        if (!out) { error = "Unable to open temporary audio file."; return false; }
        std::string reason;
        if (!capture::writeWave(out, *take, reason)) {
            error = juce::String::fromUTF8(reason.c_str()); return false;
        }
        out.flush();
        out.close();
        if (!out || !temp.overwriteTargetFileWithTemporary()) {
            error = "Unable to save captured WAV."; return false;
        }
        lastExport = file;
        error = juce::String(); return true;
    } catch (const std::exception& e) {
        error = juce::String::fromUTF8(e.what()); return false;
    }
}

SamplePtr PulsoProcessor::readAudio(const juce::File& file, juce::String& error) {
    if (!file.existsAsFile() || !file.hasFileExtension("wav;wave;aif;aiff;flac")) {
        error = "Choose a standard WAV, AIFF or FLAC audio file."; return {};
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) { error = "Unsupported or damaged audio file."; return {}; }
    const auto frames = reader->lengthInSamples;
    const auto sr = reader->sampleRate;
    if (reader->numChannels < 1 || reader->numChannels > 2 || !std::isfinite(sr) || sr < 8000 || sr > 192000 ||
        frames < 1 || frames > static_cast<juce::int64>(maxFrames) ||
        static_cast<double>(frames) / sr > maxSampleSeconds) {
        error = "Use mono/stereo, 8–192 kHz, <=10 s and <=480,000 frames.";
        return {};
    }
    const int count = static_cast<int>(frames);
    juce::AudioBuffer<float> data(static_cast<int>(reader->numChannels), count);
    data.clear();
    if (!reader->read(&data, 0, count, 0, true, true)) { error = "Audio decoding failed."; return {}; }
    auto sample = std::make_shared<Sample>();
    sample->rate = sr;
    sample->name = file.getFileNameWithoutExtension().substring(0, 160).toStdString();
    if (!bankfile::validName(sample->name)) sample->name = "Imported sample";
    const auto* l = data.getReadPointer(0);
    sample->left.assign(l, l + count);
    if (data.getNumChannels() == 2) {
        const auto* r = data.getReadPointer(1);
        sample->right.assign(r, r + count);
    }
    for (auto& v : sample->left) if (!std::isfinite(v)) { error = "Non-finite audio"; return {}; }
    for (auto& v : sample->right) if (!std::isfinite(v)) { error = "Non-finite audio"; return {}; }
    if (!sample->valid()) { error = "Invalid sample."; return {}; }
    error = juce::String();
    return sample;
}

bool PulsoProcessor::loadAudio(int slot, const juce::File& file, juce::String& error) {
    if (slot < 0 || slot >= static_cast<int>(slotCount)) { error = "Invalid slot"; return false; }
    auto sample = readAudio(file, error);
    if (!sample) return false;
    replaceSlot(slot, std::move(sample));
    return true;
}

void PulsoProcessor::replaceBank(Bank next) {
    std::lock_guard<std::mutex> lock(bankMutex);
    masterBank = std::move(next);
    exchange.publish(masterBank);
}

bool PulsoProcessor::importAudioBank(const juce::Array<juce::File>& files, juce::String& error) {
    if (files.isEmpty() || files.size() > static_cast<int>(slotCount)) {
        error = "Select 1–8 audio files."; return false;
    }
    std::vector<juce::File> ordered;
    for (const auto& file : files) ordered.push_back(file);
    std::sort(ordered.begin(), ordered.end(), [](const juce::File& a, const juce::File& b) {
        const auto cmp = a.getFileName().compareIgnoreCase(b.getFileName());
        return cmp == 0 ? a.getFullPathName().compare(b.getFullPathName()) < 0 : cmp < 0;
    });
    Bank next;
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        next[i] = readAudio(ordered[i], error);
        if (!next[i]) { error = ordered[i].getFileName() + ": " + error; return false; }
    }
    // A validated whole-bank replacement is published atomically; failed import leaves the existing bank intact.
    replaceBank(std::move(next));
    error = juce::String(); return true;
}

bool PulsoProcessor::openPulso(const juce::File& file, juce::String& error) {
    if (!file.existsAsFile() || !file.hasFileExtension("pulso") || file.getSize() <= 0 ||
        file.getSize() > static_cast<juce::int64>(bankfile::maxBytes)) {
        error = "Choose a valid .pulso file (max 32 MiB)."; return false;
    }
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes)) { error = "Unable to read bank."; return false; }
    bankfile::Contents next;
    std::string reason;
    if (!bankfile::decode(bytes.getData(), bytes.getSize(), next, reason)) {
        error = juce::String::fromUTF8(reason.c_str()); return false;
    }
    replaceBank(std::move(next.bank));
    if (auto* mode = parameters.getParameter(ids::mode)) {
        mode->beginChangeGesture();
        mode->setValueNotifyingHost(mode->convertTo0to1(static_cast<float>(next.mode)));
        mode->endChangeGesture();
    }
    error = juce::String(); return true;
}

bool PulsoProcessor::savePulso(const juce::File& file, juce::String& error) const {
    if (!file.hasFileExtension("pulso")) { error = "Use the .pulso extension."; return false; }
    try {
        bankfile::Contents pack { getBank(), readSettings().mode };
        const auto bytes = bankfile::encode(pack);
        juce::TemporaryFile temp(file);
        if (!temp.getFile().replaceWithData(bytes.data(), bytes.size()) ||
            !temp.overwriteTargetFileWithTemporary()) {
            error = "Unable to save bank."; return false;
        }
        error = juce::String(); return true;
    } catch (const std::exception& e) {
        error = juce::String::fromUTF8(e.what()); return false;
    }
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
