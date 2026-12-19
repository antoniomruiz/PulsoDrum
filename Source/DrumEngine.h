#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pulso {
constexpr std::size_t slotCount = 8;
constexpr std::size_t maxFrames = 480000;
constexpr double maxSampleSeconds = 10.0;
constexpr float pi = 3.14159265358979323846f;

inline float dbToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }
inline float finite(float x) noexcept { return std::isfinite(x) ? x : 0.0f; }

struct Sample {
    std::string name;
    double rate = 44100.0;
    std::vector<float> left, right; // right empty for mono
    bool valid() const noexcept {
        return std::isfinite(rate) && rate >= 8000 && rate <= 192000 &&
            !left.empty() && left.size() <= maxFrames &&
            static_cast<double>(left.size()) / rate <= maxSampleSeconds &&
            (right.empty() || right.size() == left.size());
    }
};
using SamplePtr = std::shared_ptr<const Sample>;
using Bank = std::array<SamplePtr, slotCount>;
enum class Mode { layers, roundRobin, velocity };
enum class Demo { kick, snare, tom };

// Drops ownership only on the publisher/cleanup side, never during audio processing.
// A single audio consumer; publisher operations serialized externally.
class BankExchange {
public:
    ~BankExchange() { delete pending.exchange(nullptr); delete retired.exchange(nullptr); delete current; }
    void publish(const Bank& bank) {
        auto next = std::make_unique<Bank>(bank);
        delete pending.exchange(next.release(), std::memory_order_acq_rel);
        reclaim();
    }
    void reclaim() noexcept { delete retired.exchange(nullptr, std::memory_order_acq_rel); }
    // Called at the beginning of an audio block. Reset voices on a changed bank,
    // before ever reading from the previous bank again.
    const Bank* acquire(bool& changed) noexcept {
        changed = false;
        if (retired.load(std::memory_order_acquire) == nullptr) {
            if (auto* next = pending.exchange(nullptr, std::memory_order_acq_rel)) {
                auto* old = current;
                current = next;
                changed = true;
                if (old) retired.store(old, std::memory_order_release);
            }
        }
        return current;
    }
private:
    std::atomic<Bank*> pending { nullptr }, retired { nullptr };
    Bank* current = nullptr; // audio thread only (destruction after processing stopped)
};

struct Settings {
    float thresholdDb = -24.0f, sensitivity = 0.70f, retriggerMs = 22.0f;
    float highpassHz = 35.0f, lowpassHz = 8500.0f, dynamics = 0.65f;
    float pitch = 0.0f, mix = 1.0f, outputDb = 0.0f;
    bool invert = false;
    Mode mode = Mode::layers;
};

struct Hit { bool fired = false; float velocity = 0.0f; float level = 0.0f; };

class Detector {
public:
    void prepare(double rate) noexcept { sr = std::max(8000.0, rate); reset(); setSettings(params); }
    void reset() noexcept { mid = {}; filtered = {}; fast = slow = recentPeak = lastPeak = 0; remaining = 0; armed = true; }
    void setSettings(const Settings& s) noexcept {
        params = s;
        const auto limit = static_cast<float>(sr * 0.45);
        const float hp = std::clamp(s.highpassHz, 10.0f, limit - 10.0f);
        const float lp = std::clamp(s.lowpassHz, hp + 10.0f, limit);
        hpCoef = 1 - std::exp(-2 * pi * hp / static_cast<float>(sr));
        lpCoef = 1 - std::exp(-2 * pi * lp / static_cast<float>(sr));
        fastRelease = timeCoeff(0.004f);
        slowAttack = timeCoeff(0.020f);
        slowRelease = timeCoeff(0.080f);
        peakRelease = timeCoeff(0.060f);
        threshold = dbToGain(std::clamp(s.thresholdDb, -72.0f, 0.0f));
        novelty = 1.20f + (1.0f - std::clamp(s.sensitivity, 0.0f, 1.0f)) * 1.8f;
        peakNovelty = 1.04f + (1.0f - std::clamp(s.sensitivity, 0.0f, 1.0f)) * 0.85f;
        hold = std::max(1, static_cast<int>(sr * 0.001 * std::clamp(s.retriggerMs, 1.0f, 250.0f)));
    }
    Hit process(float l, float r) noexcept {
        l = finite(l); r = finite(r);
        const std::array<float, 2> x { l, r };
        for (std::size_t c = 0; c < 2; ++c) {
            mid[c] += hpCoef * (x[c] - mid[c]);
            const float hp = x[c] - mid[c];
            filtered[c] += lpCoef * (hp - filtered[c]);
        }
        const float level = std::max(std::abs(filtered[0]), std::abs(filtered[1]));
        const float previous = fast;
        fast = std::max(level, fast * fastRelease);
        const float baseline = slow;
        const float peakBaseline = recentPeak * peakRelease;
        recentPeak = std::max(level, peakBaseline);
        slow = level + (slow - level) * (level > slow ? slowAttack : slowRelease);
        if (remaining > 0) --remaining;
        if (!armed && fast < std::max(threshold * 0.55f, lastPeak * 0.28f))
            armed = true;
        const bool newRise = fast > previous * 1.55f && fast > previous + threshold * 0.15f
            && fast > lastPeak * 0.70f;
        const bool transient = fast >= threshold && fast > baseline * novelty && fast > previous
            && fast > peakBaseline * peakNovelty;
        Hit result { false, 0, fast };
        if (remaining == 0 && transient && (armed || newRise)) {
            const float peak = std::clamp(fast, 0.0f, 1.0f);
            result.fired = true;
            result.velocity = std::clamp(std::sqrt(peak), 0.06f, 1.0f);
            armed = false;
            lastPeak = fast;
            remaining = hold;
        } else if (!armed) {
            lastPeak = std::max(lastPeak, fast);
        }
        return result;
    }
private:
    float timeCoeff(float seconds) const noexcept {
        return std::exp(-1.0f / (static_cast<float>(sr) * seconds));
    }
    Settings params;
    double sr = 44100;
    std::array<float, 2> mid {}, filtered {};
    float hpCoef = 0, lpCoef = 0, fastRelease = 0, slowAttack = 0, slowRelease = 0, peakRelease = 0;
    float fast = 0, slow = 0, recentPeak = 0, lastPeak = 0, threshold = 0.06f, novelty = 1.7f, peakNovelty = 1.3f;
    int remaining = 0, hold = 1;
    bool armed = true;
};

class Player {
public:
    void prepare(double rate) noexcept { sr = std::max(8000.0, rate); reset(); }
    void setBank(const Bank* b) noexcept { reset(); bank = b; }
    void reset() noexcept { for (auto& v : voices) v = {}; round = 0; stamp = 0; }
    bool hasSamples() const noexcept {
        if (bank) for (const auto& s : *bank) if (s && s->valid()) return true;
        return false;
    }
    void trigger(float velocity, const Settings& s, int explicitSlot = -1) noexcept {
        if (!bank) return;
        std::array<int, slotCount> loaded {};
        int count = 0;
        for (int i = 0; i < static_cast<int>(slotCount); ++i)
            if ((*bank)[i] && (*bank)[i]->valid()) loaded[count++] = i;
        if (count == 0) return;
        const float v = std::clamp(velocity, 0.0f, 1.0f);
        const float amp = 1.0f - std::clamp(s.dynamics, 0.0f, 1.0f) * (1.0f - v);
        const double ratio = std::exp2(static_cast<double>(std::clamp(s.pitch, -12.0f, 12.0f)) / 12.0);
        if (explicitSlot >= 0) {
            if (explicitSlot < static_cast<int>(slotCount) && (*bank)[explicitSlot] && (*bank)[explicitSlot]->valid())
                start((*bank)[explicitSlot].get(), ratio, 1.0f);
        } else if (s.mode == Mode::roundRobin) {
            start((*bank)[loaded[round % count]].get(), ratio, amp);
            round = (round + 1) % count;
        } else if (s.mode == Mode::velocity) {
            const int layer = std::min(count - 1, static_cast<int>(v * count));
            start((*bank)[loaded[layer]].get(), ratio, amp);
        } else {
            const float trim = amp / std::sqrt(static_cast<float>(count));
            for (int i = 0; i < count; ++i)
                start((*bank)[loaded[i]].get(), ratio, trim);
        }
    }
    std::array<float, 2> render() noexcept {
        std::array<float, 2> result {};
        for (auto& v : voices) {
            if (!v.sample) continue;
            const auto& s = *v.sample;
            const auto frame = static_cast<std::size_t>(v.pos);
            if (frame >= s.left.size()) { v = {}; continue; }
            const double frac = v.pos - static_cast<double>(frame);
            const auto next = frame + 1;
            const float l = s.left[frame], lNext = next < s.left.size() ? s.left[next] : 0.0f;
            const auto& right = s.right.empty() ? s.left : s.right;
            const float r = right[frame], rNext = next < right.size() ? right[next] : 0.0f;
            result[0] += (l + (lNext - l) * static_cast<float>(frac)) * v.amp;
            result[1] += (r + (rNext - r) * static_cast<float>(frac)) * v.amp;
            v.pos += v.step;
            if (v.pos >= static_cast<double>(s.left.size())) v = {};
        }
        return result;
    }
private:
    struct Voice { const Sample* sample = nullptr; double pos = 0, step = 1; float amp = 1; std::uint64_t started = 0; };
    void start(const Sample* s, double ratio, float amp) noexcept {
        auto* candidate = &voices[0];
        for (auto& v : voices) {
            if (!v.sample) { candidate = &v; break; }
            if (v.started < candidate->started) candidate = &v;
        }
        *candidate = { s, 0.0, s->rate / sr * ratio, amp, ++stamp };
    }
    std::array<Voice, 128> voices {};
    const Bank* bank = nullptr;
    double sr = 44100;
    std::size_t round = 0;
    std::uint64_t stamp = 0;
};

struct Frame { float left = 0, right = 0, detector = 0; bool hit = false; float wetLeft = 0, wetRight = 0; };
class Engine {
public:
    void prepare(double rate) noexcept {
        sampleRate = rate; detector.prepare(rate); player.prepare(rate);
        smoothing = 1.0f - std::exp(-1.0f / (static_cast<float>(std::max(rate, 8000.0)) * 0.008f));
        smoothMix = params.mix; smoothGain = dbToGain(params.outputDb);
    }
    void setBank(const Bank* b) noexcept { player.setBank(b); samplesReady = player.hasSamples(); }
    void setSettings(const Settings& s) noexcept {
        params = s; detector.setSettings(s);
        mixTarget = samplesReady ? std::clamp(s.mix, 0.0f, 1.0f) : 0.0f;
        gainTarget = dbToGain(s.outputDb);
    }
    void reset() noexcept { detector.reset(); player.reset(); smoothMix = mixTarget; smoothGain = gainTarget; }
    void audition(int slot) noexcept { player.trigger(1.0f, params, slot); }
    Frame process(float left, float right, bool mono) noexcept {
        left = finite(left); right = mono ? left : finite(right);
        const auto hit = detector.process(left, right);
        if (hit.fired) player.trigger(hit.velocity, params);
        const auto wet = player.render();
        // Empty bank always passes the dry signal; no silence while setting up.
        smoothMix += (mixTarget - smoothMix) * smoothing;
        smoothGain += (gainTarget - smoothGain) * smoothing;
        const float m = samplesReady ? smoothMix : 0.0f;
        const float sign = params.invert ? -1.0f : 1.0f;
        const float wetL = mono ? 0.5f * (wet[0] + wet[1]) : wet[0];
        return { finite((left * (1 - m) + wetL * m * sign) * smoothGain),
                 finite((right * (1 - m) + wet[1] * m * sign) * smoothGain),
                 hit.level, hit.fired, finite(wet[0] * sign * smoothGain), finite(wet[1] * sign * smoothGain) };
    }
private:
    Settings params;
    Detector detector;
    Player player;
    double sampleRate = 44100;
    bool samplesReady = false;
    float smoothing = 1.0f, smoothMix = 1.0f, smoothGain = 1.0f, mixTarget = 1.0f, gainTarget = 1.0f;
};

// Original synthetic one-shots. No third-party recordings or audio assets.
inline SamplePtr makeDemo(Demo type) {
    auto s = std::make_shared<Sample>();
    s->rate = 48000;
    const float duration = type == Demo::kick ? 0.44f : type == Demo::snare ? 0.34f : 0.65f;
    s->name = type == Demo::kick ? "Pulso Kick" : type == Demo::snare ? "Pulso Snare" : "Pulso Tom";
    s->left.resize(static_cast<std::size_t>(s->rate * duration));
    std::uint32_t rand = 0x9e3779b9u;
    float phase = 0, previous = 0, low = 0;
    for (std::size_t i = 0; i < s->left.size(); ++i) {
        const float t = static_cast<float>(i / s->rate);
        rand ^= rand << 13; rand ^= rand >> 17; rand ^= rand << 5;
        const float noise = static_cast<float>(rand & 0x00ffffff) / 8388608.0f - 1.0f;
        low += 0.22f * (noise - low);
        const float bright = 0.7f * (noise - previous) + 0.3f * (noise - low);
        previous = noise;
        const float freq = type == Demo::kick ? 48 + 110 * std::exp(-t * 44) :
                           type == Demo::tom ? 105 + 115 * std::exp(-t * 22) : 165 + 85 * std::exp(-t * 52);
        phase += 2 * pi * freq / static_cast<float>(s->rate);
        float x = 0;
        if (type == Demo::kick) x = 0.92f * std::sin(phase) * std::exp(-t * 10) + 0.12f * bright * std::exp(-t * 155);
        else if (type == Demo::snare) x = 0.53f * std::sin(phase) * std::exp(-t * 30) + 0.44f * bright * std::exp(-t * 15);
        else x = (0.72f * std::sin(phase) + 0.19f * std::sin(phase * 1.47f)) * std::exp(-t * 8) + 0.14f * bright * std::exp(-t * 110);
        const float edge = std::min(1.0f, (duration - t) / 0.008f);
        s->left[i] = x * std::clamp(edge, 0.0f, 1.0f);
    }
    float peak = 0;
    for (const auto x : s->left) peak = std::max(peak, std::abs(x));
    if (peak > 0) for (auto& x : s->left) x *= 0.84f / peak;
    return s;
}
}
