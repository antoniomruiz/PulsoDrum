#include "DrumEngine.h"
#include "PulsoBank.h"
#include "AudioCapture.h"
#include <sstream>
#include <fstream>
#include <iterator>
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

int main(int argc, char** argv) {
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
    // Portable .pulso container: exact PCM, order, mode and empty slots.
    using namespace pulso::bankfile;
    Contents pack;
    auto named = std::make_shared<Sample>();
    named->name = "Caja suave – café";
    named->rate = 44100;
    named->left = {-0.25f, 0.125f, 0, 0.24f};
    named->right = {0.5f, -0.5f, 0.1f, 0.2f};
    pack.bank[3] = named;
    pack.bank[7] = makeDemo(Demo::tom);
    pack.mode = Mode::velocity;
    const auto encoded = encode(pack);
    check(crc32(reinterpret_cast<const std::uint8_t*>("123456789"), 9) == 0xcbf43926u, "CRC32 matches IEEE known vector");
    Contents reopened; std::string err;
    check(decode(encoded.data(), encoded.size(), reopened, err), "Reads a valid saved .pulso bank");
    check(reopened.mode == Mode::velocity && reopened.bank[0] == nullptr && reopened.bank[7] != nullptr,
          "Preserves mode, order and empty slots");
    check(reopened.bank[3]->name == named->name && reopened.bank[3]->rate == 44100 &&
          reopened.bank[3]->left == named->left && reopened.bank[3]->right == named->right,
          "Preserves UTF-8 name, sample rate and stereo PCM exactly");
    check(reopened.bank[7]->left == pack.bank[7]->left && reopened.bank[7]->right.empty(),
          "Preserves mono sample audio");
    check(encode(reopened) == encoded, "Re-encoding makes byte-identical .pulso");
    const auto emptyFile = encode(Contents{});
    Contents emptyRestored;
    check(decode(emptyFile.data(), emptyFile.size(), emptyRestored, err) &&
          std::all_of(emptyRestored.bank.begin(), emptyRestored.bank.end(), [](const auto& ptr){return !ptr;}),
          "Empty bank round trips");
    auto corrupted = encoded; corrupted[20] ^= 0x20;
    check(!decode(corrupted.data(), corrupted.size(), reopened, err) && reopened.bank[3]->name == named->name,
          "Checksum rejects corrupted data without replacing previous bank");
    check(!decode(encoded.data(), encoded.size()-3, reopened, err), "Rejects truncated bank");
    auto invalidVersion = encoded; invalidVersion[7] = '2';
    check(!decode(invalidVersion.data(), invalidVersion.size(), reopened, err), "Rejects unknown version");
    auto invalidMode = encoded; invalidMode[8] = 9;
    invalidMode.resize(invalidMode.size()-4); put32(invalidMode, crc32(invalidMode.data(), invalidMode.size()));
    check(!decode(invalidMode.data(), invalidMode.size(), reopened, err), "Rejects invalid mode even with a valid checksum");
    auto invalidFrames = encoded; invalidFrames[28] = 0xff; invalidFrames[29] = 0xff;
    invalidFrames[30] = 0xff; invalidFrames[31] = 0x7f;
    invalidFrames.resize(invalidFrames.size()-4); put32(invalidFrames, crc32(invalidFrames.data(), invalidFrames.size()));
    check(!decode(invalidFrames.data(), invalidFrames.size(), reopened, err), "Rejects oversize frame count before allocation");
    auto extra = encoded; extra.resize(extra.size()-4); extra.push_back(1); put32(extra, crc32(extra.data(), extra.size()));
    check(!decode(extra.data(), extra.size(), reopened, err), "Rejects trailing data");
    check(!validName(std::string("Bad\0Name",8)) && !validName(std::string(161,'A')), "Rejects invalid names");
    bool threw = false;
    auto bad = std::make_shared<Sample>(*named); bad->left[0] = std::numeric_limits<float>::quiet_NaN();
    pack.bank[3] = bad;
    try { (void) encode(pack); } catch (const std::exception&) { threw = true; }
    check(threw, "Writer rejects non-finite PCM");
    if (argc == 2) {
        std::ifstream input(argv[1], std::ios::binary);
        Bytes external((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        Contents thirdParty;
        check(decode(external.data(), external.size(), thirdParty, err), "Reads the bank produced by external Python converter");
        check(encode(thirdParty) == external, "External bank survives a byte-exact C++ round trip");
    }

    // Export capture and track handoff: portable tests independent of AU/JUCE.
    capture::Recorder rec;
    std::string captureError;
    check(rec.start(48000, 1, capture::Source::wet, captureError, 0.01), "Arm a mono wet-only capture");
    {
        capture::Recorder::Block block(rec, {true,false,1000}, 4);
        block.push(1,1,1,1);
    }
    check(rec.poll().armed && rec.poll().frames == 0, "Armed capture skips idle transport audio");
    rec.transportReset();
    check(rec.poll().armed, "Host reset before playback does not cancel armed capture");
    {
        capture::Recorder::Block block(rec, {true,true,12345}, 3);
        block.push(0.7f,0.1f,0.9f,0.9f);
        block.push(-0.2f,-0.6f,0.8f,0.8f);
        block.push(0,0,0.8f,0.8f);
    }
    check(rec.poll().recording && rec.poll().frames == 3 && rec.poll().startSample == 12345,
          "Capture starts at playing transport and keeps silent frames");
    {
        capture::Recorder::Block block(rec, {true,false,12348}, 4);
        block.push(1,1,1,1);
    }
    auto takeInfo = rec.poll();
    const auto* take = rec.completedTake();
    check(takeInfo.ready && takeInfo.end == capture::End::transportStopped && takeInfo.frames == 3 && take,
          "Transport stop completes capture without trailing idle blocks");
    check(close(take->pcm[0],0.4f) && close(take->pcm[1],-0.4f) && close(take->pcm[2],0),
          "Wet mono export averages stereo samples and excludes dry/wet mix");
    std::ostringstream waveBytes(std::ios::out | std::ios::binary);
    check(capture::writeWave(waveBytes,*take,captureError), "Exports capture to WAV");
    auto bytes = waveBytes.str();
    auto le = [](const std::string& data, std::size_t offset, std::size_t n) {
        std::uint32_t v = 0;
        for (std::size_t j=0;j<n;++j) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(data[offset+j])) << (8*j);
        return v;
    };
    check(bytes.size()==70 && bytes.substr(0,4)=="RIFF" && le(bytes,4,4)==62 &&
          bytes.substr(8,4)=="WAVE" && bytes.substr(12,4)=="fmt " && le(bytes,20,2)==3 &&
          le(bytes,22,2)==1 && le(bytes,24,4)==48000 && le(bytes,34,2)==32 &&
          bytes.substr(38,4)=="fact" && le(bytes,46,4)==3 && bytes.substr(50,4)=="data" &&
          le(bytes,54,4)==12, "Valid IEEE float WAV mono header and RIFF/fact/data lengths");
    std::uint32_t bits = le(bytes,58,4); float monoValue; std::memcpy(&monoValue,&bits,4);
    check(close(monoValue,0.4f), "WAV contains the captured mono sample");
    check(!rec.start(48000,2,capture::Source::mix,captureError,0.01), "Unsaved take cannot be silently replaced");
    check(rec.discard(), "Discard completed take");
    check(rec.start(96000,2,capture::Source::mix,captureError,0.01), "Arm a stereo output mix take");
    {
        capture::Recorder::Block block(rec, {false,true,std::nullopt}, 2);
        block.push(0.1f,0.2f,1.25f,-1.25f);
        block.push(0.3f,0.4f,0.6f,-0.7f);
        rec.stop();
        check(!rec.poll().ready, "Stopping cannot read or free a block still in flight");
    }
    take=rec.completedTake();
    check(take && take->info().frames==2 && close(take->pcm[0],1.25f) && close(take->pcm[1],-1.25f) &&
          close(take->pcm[2],0.6f) && close(take->pcm[3],-0.7f), "Stereo mix preserves both channels and float peaks");
    std::ostringstream stereoWav(std::ios::out | std::ios::binary);
    check(capture::writeWave(stereoWav,*take,captureError) && le(stereoWav.str(),22,2)==2 &&
          le(stereoWav.str(),24,4)==96000 && le(stereoWav.str(),54,4)==16,
          "Stereo WAV has correct sample rate, channels and byte count");
    check(rec.discard() && rec.start(48000,2,capture::Source::wet,captureError,0.00005),
          "Arm a deliberately capacity-limited test take");
    {
        capture::Recorder::Block block(rec, {false,true,std::nullopt}, 4);
        for (int j=0;j<4;++j) block.push(0.1f,0.2f,0,0);
    }
    takeInfo=rec.poll();
    check(takeInfo.ready && takeInfo.end==capture::End::limit && takeInfo.frames==2,
          "Capacity limit stops exactly without buffer overflow");
    check(rec.discard() && rec.start(48000,1,capture::Source::wet,captureError,0.01),
          "Arm test take after capacity stop");
    {
        capture::Recorder::Block block(rec, {true,true,500}, 2);
        block.push(0.4f,0.4f,0,0); block.push(0.3f,0.3f,0,0);
    }
    {
        capture::Recorder::Block block(rec, {true,true,1000}, 2);
        block.push(1,1,0,0);
    }
    takeInfo=rec.poll();
    check(takeInfo.ready && takeInfo.end==capture::End::discontinuity && takeInfo.frames==2,
          "Transport jump terminates capture instead of splicing different time positions");
    check(rec.discard() && rec.start(48000,1,capture::Source::wet,captureError,0.01),
          "Start after transport jump");
    rec.stop(); take = rec.completedTake();
    std::ostringstream emptyWav;
    check(take && !capture::writeWave(emptyWav,*take,captureError) && emptyWav.str().empty(),
          "Empty take cannot export a fake recording");
    check(rec.discard(), "Empty stopped take can be discarded");
    check(rec.start(48000,1,capture::Source::wet,captureError,0.01), "Arm for sample-rate mismatch test");
    {
        capture::Recorder::Block block(rec, {true,true,0}, 2, 96000);
        block.push(0.7f,0.7f,0,0);
    }
    check(rec.poll().end==capture::End::interrupted && rec.poll().frames == 0 && rec.discard(),
          "Sample-rate changes cannot create a WAV tagged with the wrong rate");
    // Verify that the independent wet tap retains a stereo sample even when the audio bus is mono.
    Engine wetTap; wetTap.prepare(48000); Bank wetBank; wetBank[0] = sample({0.4f},48000,{0.8f});
    wetTap.setBank(&wetBank); Settings wetSettings; wetSettings.thresholdDb=0; wetSettings.mix=0; wetSettings.invert=true; wetSettings.dynamics=0;
    wetTap.setSettings(wetSettings); wetTap.reset(); wetTap.audition(0);
    auto tapped = wetTap.process(0.2f,0.2f,true);
    check(close(tapped.left,0.2f) && close(tapped.wetLeft,-0.4f) && close(tapped.wetRight,-0.8f),
          "Wet tap remains stereo, respects polarity, ignores mix and does not change host dry output");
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
