#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "DrumEngine.h"
#include "PulsoBank.h"
#include "AudioCapture.h"
#include <mutex>

namespace pulso {
namespace ids {
inline constexpr auto threshold = "threshold";
inline constexpr auto sensitivity = "sensitivity";
inline constexpr auto retrigger = "retrigger";
inline constexpr auto highpass = "highpass";
inline constexpr auto lowpass = "lowpass";
inline constexpr auto dynamics = "dynamics";
inline constexpr auto mix = "mix";
inline constexpr auto pitch = "pitch";
inline constexpr auto output = "output";
inline constexpr auto invert = "invert";
inline constexpr auto mode = "mode";
}

class PulsoProcessor final : public juce::AudioProcessor {
public:
    PulsoProcessor();
    ~PulsoProcessor() override = default;

    const juce::String getName() const override { return "Pulso Drum"; }
    void prepareToPlay(double sampleRate, int maxBlockSize) override;
    void releaseResources() override { recorder.transportReset(); engine.reset(); }
    void reset() override { recorder.transportReset(); engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();

    bool loadAudio(int slot, const juce::File& file, juce::String& error);
    bool importAudioBank(const juce::Array<juce::File>& files, juce::String& error);
    bool openPulso(const juce::File& file, juce::String& error);
    bool savePulso(const juce::File& file, juce::String& error) const;
    bool startCapture(int channels, capture::Source source, juce::String& error);
    void stopCapture() noexcept { recorder.stop(); }
    capture::Info captureInfo() noexcept { return recorder.poll(); }
    bool discardCapture() noexcept { return recorder.discard(); }
    bool exportCapture(const juce::File& file, juce::String& error);
    juce::File lastCaptureFile() const { return lastExport; } // UI thread only
    void loadDemo(int slot, Demo type);
    void clearSlot(int slot);
    Bank getBank() const;
    void audition(int slot) noexcept { auditionSlot.store(slot, std::memory_order_release); }
    void reclaimBanks() noexcept { exchange.reclaim(); }

    static constexpr int historySize = 240;
    struct HistoryPoint { float input = 0, detector = 0; bool hit = false; };
    std::array<HistoryPoint, historySize> getHistory() const noexcept;
    std::uint64_t getHitCount() const noexcept { return hitCount.load(std::memory_order_relaxed); }
    float getInputPeak() const noexcept { return inputPeak.load(std::memory_order_relaxed); }
    float getOutputPeak() const noexcept { return outputPeak.load(std::memory_order_relaxed); }

private:
    struct HistoryCell {
        std::atomic<float> input { 0 }, detector { 0 };
        std::atomic<bool> hit { false };
    };
    void replaceSlot(int slot, SamplePtr);
    void replaceBank(Bank);
    static SamplePtr readAudio(const juce::File&, juce::String&);
    Settings readSettings() const noexcept;
    void writeHistory(float input, float detection, bool fired) noexcept;

    mutable std::mutex bankMutex; // UI/state threads only
    std::array<std::atomic<float>*, 11> rawParams {}; // resolved once, outside processBlock
    Bank masterBank;
    BankExchange exchange;
    Engine engine;
    capture::Recorder recorder;
    std::atomic<double> captureRate {0};
    juce::File lastExport; // message thread only
    std::array<HistoryCell, historySize> history {};
    std::atomic<std::uint64_t> historyEnd { 0 }, hitCount { 0 };
    std::atomic<int> auditionSlot { -1 };
    std::atomic<float> inputPeak { 0 }, outputPeak { 0 };
    int hop = 400, hopCounter = 0;
    float hopInput = 0, hopDetector = 0;
    bool hopHit = false;
    float meterInput = 0, meterOutput = 0, meterDecay = 0.999f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PulsoProcessor)
};
}
