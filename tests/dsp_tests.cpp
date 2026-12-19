#include "DrumEngine.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>

using namespace pulso;
static int checks = 0;
void check(bool pass, const char* message) {
    ++checks;
    if (!pass) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
    std::cout << "PASS: " << message << '\n';
}
bool close(float a, float b, float eps = 0.0001f) { return std::abs(a - b) < eps; }
SamplePtr sample(std::initializer_list<float> l, double sr = 48000, std::initializer_list<float> r = {}) {
    auto s = std::make_shared<Sample>(); s->rate = sr; s->left = l; s->right = r; return s;
}
int runHits(double sr, const Settings& settings, const std::vector<double>& times,
            float amplitude = 0.8f, bool opposite = false) {
    Detector d; d.prepare(sr); d.setSettings(settings);
    unsigned next = 0; int hits = 0;
    for (int i = 0; i < static_cast<int>(sr); ++i) {
        float x = 0;
        if (next < times.size() && i == static_cast<int>(times[next] * sr)) { x = amplitude; ++next; }
        if (d.process(x, opposite ? -x : x).fired) ++hits;
    }
    return hits;
}

int main() {
    Settings s; s.thresholdDb = -28; s.retriggerMs = 20;
    for (const double sr : { 44100.0, 48000.0, 96000.0 }) {
        check(runHits(sr, s, {0.1, 0.2, 0.3, 0.6}) == 4, "Detects isolated impulses at host sample rates");
        check(runHits(sr, s, {0.1, 0.106, 0.112, 0.19}) == 2, "Rejects rapid retriggers inside minimum interval");
        check(runHits(sr, s, {0.1, 0.2}, 0.003f) == 0, "Rejects signal below threshold");
        check(runHits(sr, s, {0.1, 0.2}, 0.8f, true) == 2, "Stereo opposite polarity does not cancel detection");
        check(runHits(sr, s, {}) == 0, "Silence does not trigger");
    }

    Detector filter; filter.prepare(48000);
    Settings f = s; f.highpassHz = 1000; f.lowpassHz = 15000; filter.setSettings(f);
    float maxLow = 0;
    for (int i = 0; i < 48000; ++i) {
        const float v = 0.5f * std::sin(2 * pi * 35 * i / 48000);
        const auto h = filter.process(v, v);
        if (i > 24000) maxLow = std::max(maxLow, h.level);
    }
    check(maxLow < 0.025f, "Detector high-pass attenuates bass leakage");
    filter.reset(); f.highpassHz = 20; f.lowpassHz = 250; filter.setSettings(f);
    float maxHigh = 0;
    for (int i = 0; i < 48000; ++i) {
        const float v = 0.5f * std::sin(2 * pi * 10000 * i / 48000);
        const auto h = filter.process(v, v);
        if (i > 24000) maxHigh = std::max(maxHigh, h.level);
    }
    check(maxHigh < 0.03f, "Detector low-pass attenuates high-frequency leakage");

    Player p; p.prepare(48000);
    Bank b; b[0] = sample({0.2f, 0.4f, 0.8f}, 48000, {0.1f, 0.2f, 0.4f});
    p.setBank(&b); s.dynamics = 0;
    p.trigger(1, s); auto first = p.render();
    check(close(first[0], 0.2f) && close(first[1], 0.1f), "Stereo sample begins at correct channel values");
    check(close(p.render()[0], 0.4f) && close(p.render()[0], 0.8f) && close(p.render()[0], 0.0f), "Sample ends without out-of-bounds read");
    b[0] = sample({0.1f, 0.5f, 0.9f}, 24000);
    p.setBank(&b); p.trigger(1, s);
    check(close(p.render()[0], 0.1f) && close(p.render()[0], 0.3f), "Linear interpolation preserves sample rate");
    s.pitch = 12; p.reset(); p.trigger(1, s);
    check(close(p.render()[0], 0.1f) && close(p.render()[0], 0.5f), "Octave up doubles playback speed");
    s.pitch = 0; b[0] = sample({0.4f}); b[3] = sample({0.8f}); p.setBank(&b);
    s.mode = Mode::layers; p.trigger(1, s);
    check(close(p.render()[0], 1.2f / std::sqrt(2.0f)), "Layers mix occupied slots with headroom trim");
    s.mode = Mode::roundRobin; p.reset(); p.trigger(1, s); auto a = p.render()[0]; p.trigger(1, s); auto c = p.render()[0];
    check(close(a, 0.4f) && close(c, 0.8f), "Round robin cycles occupied slots only");
    s.mode = Mode::velocity; p.reset(); p.trigger(0.1f, s); a = p.render()[0]; p.trigger(0.9f, s); c = p.render()[0];
    check(close(a, 0.4f) && close(c, 0.8f), "Velocity mode chooses lower and higher slots");
    s.dynamics = 1; p.reset(); p.trigger(0.25f, s, -1);
    check(close(p.render()[0], 0.1f), "Dynamics scales sample amplitude");

    Engine engine; engine.prepare(48000); Bank empty; engine.setBank(&empty);
    s.mix = 1; s.outputDb = 0; engine.setSettings(s); engine.reset();
    auto frame = engine.process(0.4f, -0.3f, false);
    check(close(frame.left, 0.4f) && close(frame.right, -0.3f), "Empty bank passes dry audio");
    b[0] = sample({0.4f, 0.4f}, 48000, {0.8f, 0.8f}); b[3].reset();
    engine.setBank(&b); s.dynamics = 0; s.invert = true; engine.setSettings(s); engine.reset(); engine.audition(0);
    frame = engine.process(0, 0, true);
    check(close(frame.left, -0.6f), "Mono output downmixes stereo and supports wet polarity inversion");
    s.mix = 0; engine.setSettings(s); engine.reset(); engine.audition(0);
    frame = engine.process(0.25f, 0.35f, false);
    check(close(frame.left, 0.25f) && close(frame.right, 0.35f), "Dry mix excludes sample");

    for (const auto type : {Demo::kick, Demo::snare, Demo::tom}) {
        auto demo = makeDemo(type); float peak = 0; bool allFinite = true;
        for (auto v : demo->left) { peak = std::max(peak, std::abs(v)); allFinite = allFinite && std::isfinite(v); }
        check(demo->valid() && allFinite && close(peak, 0.84f), "Original demo valid, finite and peak-normalised");
    }
    for (const auto type : {Demo::kick, Demo::snare, Demo::tom}) {
        auto demo = makeDemo(type);
        Detector d; d.prepare(48000); Settings st; d.setSettings(st);
        int hitTotal = 0;
        for (int i = 0; i < 96000; ++i) {
            float x = 0;
            for (int j = 0; j < 4; ++j) {
                const int offset = i - (4800 + j * 24000);
                if (offset >= 0 && offset < static_cast<int>(demo->left.size()))
                    x += 0.8f * demo->left[static_cast<std::size_t>(offset)];
            }
            if (d.process(x, x).fired) ++hitTotal;
        }
        check(hitTotal == 4, "Four synthetic drum hits detected without tail retriggers");
    }
    // Publisher + simulated audio thread: no allocation/destruction in acquire.
    BankExchange mailbox; Bank source; source[0] = sample({0.25f}); mailbox.publish(source);
    std::atomic<bool> done {false}, valid {true};
    std::thread audio([&]{
        Player player; player.prepare(48000); Settings st; st.dynamics = 0;
        while (!done.load(std::memory_order_acquire)) {
            bool changed = false;
            const auto* bank = mailbox.acquire(changed);
            if (changed) player.setBank(bank);
            player.trigger(1, st);
            const auto value = player.render()[0];
            if (!std::isfinite(value) || value < 0 || value > 1) valid.store(false);
        }
    });
    for (int i = 0; i < 10000; ++i) {
        source[0] = sample({(i % 100) / 100.0f});
        mailbox.publish(source);
        if (i % 7 == 0) mailbox.reclaim();
    }
    done.store(true, std::memory_order_release); audio.join();
    mailbox.reclaim();
    check(valid.load(), "Concurrent bank handoff survives 10,000 replacements");
    std::cout << checks << " checks passed.\n";
}
