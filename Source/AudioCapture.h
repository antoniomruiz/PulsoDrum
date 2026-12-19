#pragma once
#include "DrumEngine.h"
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <ostream>

namespace pulso::capture {
enum class Source { wet, mix };
enum class End { none, manual, transportStopped, limit, discontinuity, interrupted };
constexpr std::int64_t unknownPosition = std::numeric_limits<std::int64_t>::min();
constexpr std::size_t memoryLimit = 192u * 1024u * 1024u;
constexpr double maxSeconds = 480.0;

struct Transport {
    bool knownPlaying = false;
    bool playing = true;
    std::optional<std::int64_t> position;
};
struct Info {
    bool exists = false, armed = false, recording = false, ready = false;
    End end = End::none;
    Source source = Source::wet;
    int channels = 2;
    double rate = 0;
    std::size_t frames = 0, capacity = 0;
    std::int64_t startSample = unknownPosition;
};

class Take {
public:
    Take(double sr, int count, Source input, double secs = maxSeconds)
        : rate(sr), channels(count), source(input) {
        if (!std::isfinite(sr) || sr < 8000 || sr > 192000 || (count != 1 && count != 2) ||
            !std::isfinite(secs) || secs <= 0) throw std::invalid_argument("Invalid capture configuration");
        const auto byTime = static_cast<std::size_t>(sr * std::min(maxSeconds, secs));
        capacity = std::max<std::size_t>(1, std::min(byTime, memoryLimit / (static_cast<std::size_t>(count) * sizeof(float))));
        // The entire buffer is allocated by the UI before it is published to the audio thread.
        pcm.resize(capacity * static_cast<std::size_t>(channels));
    }
    bool beginBlock(Transport t, int block) noexcept {
        if (end.load(std::memory_order_acquire) != End::none) return false;
        if (t.knownPlaying && !t.playing) {
            if (started.load(std::memory_order_relaxed)) requestEnd(End::transportStopped);
            return false;
        }
        if (started.load(std::memory_order_relaxed) && expected && t.position && *expected != *t.position) {
            requestEnd(End::discontinuity); return false;
        }
        if (!started.load(std::memory_order_relaxed)) {
            startSample.store(t.position.value_or(unknownPosition), std::memory_order_relaxed);
            started.store(true, std::memory_order_release);
        }
        if (t.position && *t.position <= std::numeric_limits<std::int64_t>::max() - block)
            expected = *t.position + block;
        else expected.reset();
        return true;
    }
    void push(float left, float right) noexcept {
        if (written >= capacity) return;
        const auto idx = written * static_cast<std::size_t>(channels);
        left = finite(left); right = finite(right);
        if (channels == 1) pcm[idx] = finite(left * 0.5f + right * 0.5f);
        else { pcm[idx] = left; pcm[idx+1] = right; }
        ++written;
    }
    void commit() noexcept {
        published.store(written, std::memory_order_release);
        if (written == capacity) requestEnd(End::limit);
    }
    void requestEnd(End reason) noexcept {
        auto expectedEnd = End::none;
        end.compare_exchange_strong(expectedEnd, reason, std::memory_order_acq_rel);
    }
    Info info() const noexcept {
        Info result;
        result.exists = true; result.end = end.load(std::memory_order_acquire);
        result.frames = published.load(std::memory_order_acquire);
        result.armed = result.end == End::none && !started.load(std::memory_order_acquire);
        result.recording = result.end == End::none && !result.armed;
        result.rate = rate; result.channels = channels; result.source = source; result.capacity = capacity;
        result.startSample = startSample.load(std::memory_order_relaxed);
        return result;
    }
    double rate;
    int channels;
    Source source;
    std::size_t capacity = 0;
    std::vector<float> pcm;
    std::atomic<End> end { End::none };
private:
    // Only the single audio processing thread accesses these two fields.
    std::size_t written = 0;
    std::optional<std::int64_t> expected;
    std::atomic<std::size_t> published {0};
    std::atomic<bool> started {false};
    std::atomic<std::int64_t> startSample {unknownPosition};
};

class Recorder {
public:
    // The host must have stopped processBlock before destroying the processor.
    // The UI owns current. Only active and the audio read-side counter cross threads.
    static_assert(std::atomic<unsigned>::is_always_lock_free, "Lock-free counter required");
    static_assert(std::atomic<Take*>::is_always_lock_free, "Lock-free pointer required");
    class Block {
    public:
        Block(Recorder& r, Transport t, int samples, double hostRate = 0.0) noexcept : recorder(r) {
            recorder.readers.fetch_add(1, std::memory_order_seq_cst);
            take = recorder.active.load(std::memory_order_seq_cst);
            if (take) {
                if (hostRate > 0 && std::abs(hostRate - take->rate) > 0.1) take->requestEnd(End::interrupted);
                else enabled = take->beginBlock(t, samples);
            }
        }
        ~Block() {
            if (enabled) take->commit();
            recorder.readers.fetch_sub(1, std::memory_order_seq_cst);
        }
        Block(const Block&) = delete;
        Block& operator=(const Block&) = delete;
        void push(float wetL, float wetR, float mixL, float mixR) noexcept {
            if (!enabled) return;
            if (take->source == Source::wet) take->push(wetL, wetR);
            else take->push(mixL, mixR);
        }
    private:
        Recorder& recorder;
        Take* take = nullptr;
        bool enabled = false;
    };
    bool activeCapture() const noexcept { return active.load(std::memory_order_seq_cst) != nullptr; }
    // Called only on UI/control thread.
    Info poll() noexcept {
        if (!current) return {};
        const auto reason = current->end.load(std::memory_order_acquire);
        if (reason != End::none) {
            auto* p = current.get();
            active.compare_exchange_strong(p, nullptr, std::memory_order_seq_cst);
        }
        auto result = current->info();
        result.ready = result.end != End::none && active.load(std::memory_order_seq_cst) == nullptr
            && readers.load(std::memory_order_seq_cst) == 0;
        return result;
    }
    bool start(double rate, int channels, Source source, std::string& error, double seconds = maxSeconds) {
        // Preserve an existing take until the user explicitly discards it.
        if (current) { error = "Save or discard the previous take first."; return false; }
        try {
            auto next = std::make_unique<Take>(rate, channels, source, seconds);
            current = std::move(next);
            active.store(current.get(), std::memory_order_seq_cst);
            error.clear(); return true;
        } catch (const std::exception& e) {
            error = e.what(); return false;
        }
    }
    // Same hazard protocol as the audio block: no object can be reclaimed while held.
    void interrupt(End reason = End::interrupted) noexcept {
        readers.fetch_add(1, std::memory_order_seq_cst);
        if (auto* p = active.exchange(nullptr, std::memory_order_seq_cst)) p->requestEnd(reason);
        readers.fetch_sub(1, std::memory_order_seq_cst);
    }
    // Hosts may reset processing immediately before playback. Preserve an armed,
    // not-yet-started capture, but terminate an already recording take.
    void transportReset() noexcept {
        readers.fetch_add(1, std::memory_order_seq_cst);
        if (auto* p = active.load(std::memory_order_seq_cst))
            if (p->info().recording) p->requestEnd(End::interrupted);
        readers.fetch_sub(1, std::memory_order_seq_cst);
    }
    void stop() noexcept { interrupt(End::manual); }
    bool discard() noexcept {
        const auto status = poll();
        if (!status.exists) return true;
        if (!status.ready) return false;
        current.reset(); return true;
    }
    const Take* completedTake() noexcept {
        return poll().ready ? current.get() : nullptr;
    }
private:
    std::unique_ptr<Take> current;
    std::atomic<Take*> active {nullptr};
    std::atomic<unsigned> readers {0};
};

inline void writeLE16(std::ostream& out, std::uint16_t v) {
    const char b[] { static_cast<char>(v), static_cast<char>(v >> 8) }; out.write(b, 2);
}
inline void writeLE32(std::ostream& out, std::uint32_t v) {
    const char b[] { static_cast<char>(v), static_cast<char>(v >> 8),
                     static_cast<char>(v >> 16), static_cast<char>(v >> 24) }; out.write(b, 4);
}
// IEEE float32 RIFF WAV, includes a fact chunk. Writes only on the UI/file I/O thread.
inline bool writeWave(std::ostream& out, const Take& take, std::string& error) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "IEEE754 required");
    const auto info = take.info();
    if (info.end == End::none || info.frames == 0 || info.frames > take.capacity) {
        error = "No completed audio capture."; return false;
    }
    const auto rate = static_cast<std::uint32_t>(std::llround(take.rate));
    const auto channels = static_cast<std::uint16_t>(take.channels);
    const auto count = info.frames * channels;
    const auto bytes = static_cast<std::uint32_t>(count * 4);
    out.write("RIFF",4); writeLE32(out, bytes + 50u); out.write("WAVE",4);
    out.write("fmt ",4); writeLE32(out,18); writeLE16(out,3); writeLE16(out, channels);
    writeLE32(out, rate); writeLE32(out,rate * channels * 4); writeLE16(out,channels*4);
    writeLE16(out,32); writeLE16(out,0); // cbSize
    out.write("fact",4); writeLE32(out,4); writeLE32(out,static_cast<std::uint32_t>(info.frames));
    out.write("data",4); writeLE32(out,bytes);
    std::array<char,16384> buffer {};
    for (std::size_t i = 0; i < count;) {
        const auto n = std::min(count - i, buffer.size()/4);
        for (std::size_t j=0; j<n; ++j) {
            const float value = take.pcm[i+j]; std::uint32_t bits; std::memcpy(&bits,&value,4);
            for (int k=0;k<4;++k) buffer[j*4+static_cast<std::size_t>(k)] = static_cast<char>(bits >> (k*8));
        }
        out.write(buffer.data(), static_cast<std::streamsize>(n*4)); i += n;
        if (!out) { error = "Failed writing audio data."; return false; }
    }
    if (!out) { error = "Failed writing WAV."; return false; }
    error.clear(); return true;
}
}
