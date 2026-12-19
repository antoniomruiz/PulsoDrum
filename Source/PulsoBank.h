#pragma once
#include "DrumEngine.h"
#include <cstring>
#include <limits>
#include <stdexcept>

namespace pulso::bankfile {
// PULSOBK1: portable uncompressed little-endian audio bank, v1.
// Byte layout documented in docs/FORMATO-PULSO.md. No executable content.
constexpr std::array<std::uint8_t, 8> magic { 'P','U','L','S','O','B','K','1' };
constexpr std::size_t maxBytes = 32 * 1024 * 1024;
constexpr std::size_t maxNameBytes = 640;
constexpr std::size_t headerBytes = 16;
struct Contents { Bank bank {}; Mode mode = Mode::layers; };
using Bytes = std::vector<std::uint8_t>;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "IEEE754 float required");
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559, "IEEE754 double required");

inline std::uint32_t crc32(const std::uint8_t* data, std::size_t n) noexcept {
    static const auto table = [] {
        std::array<std::uint32_t,256> t {};
        for (std::uint32_t i = 0; i < 256; ++i) {
            auto c = i;
            for (int bit = 0; bit < 8; ++bit) c = (c >> 1) ^ ((c & 1u) ? 0xedb88320u : 0u);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xffffffffu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 255u] ^ (c >> 8);
    return c ^ 0xffffffffu;
}
inline void put32(Bytes& b, std::uint32_t x) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(x >> (i * 8)));
}
inline void put64(Bytes& b, std::uint64_t x) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>(x >> (i * 8)));
}
inline void putFloat(Bytes& b, float v) {
    if (!std::isfinite(v)) throw std::runtime_error("Sample contains non-finite audio");
    std::uint32_t bits; std::memcpy(&bits, &v, 4); put32(b, bits);
}
inline bool validName(const std::string& str) noexcept {
    if (str.empty() || str.size() > maxNameBytes) return false;
    // UTF-8 validation (reject embedded NUL, controls, overlongs, surrogates).
    std::size_t i = 0, characters = 0;
    while (i < str.size()) {
        if (++characters > 160) return false;
        const auto first = static_cast<std::uint8_t>(str[i++]);
        if (first < 0x80) {
            if (first < 32 || first == 127) return false;
            continue;
        }
        int count; std::uint32_t cp, min;
        if ((first & 0xe0) == 0xc0) { count = 1; cp = first & 0x1f; min = 0x80; }
        else if ((first & 0xf0) == 0xe0) { count = 2; cp = first & 0x0f; min = 0x800; }
        else if ((first & 0xf8) == 0xf0) { count = 3; cp = first & 0x07; min = 0x10000; }
        else return false;
        if (str.size() - i < static_cast<std::size_t>(count)) return false;
        for (int j = 0; j < count; ++j) {
            const auto next = static_cast<std::uint8_t>(str[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 63);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
inline Bytes encode(const Contents& pack) {
    const auto mode = static_cast<unsigned>(pack.mode);
    if (mode > 2) throw std::runtime_error("Invalid playback mode");
    std::size_t required = headerBytes + 4 + slotCount * 4;
    for (const auto& s : pack.bank) {
        if (!s) continue;
        if (!s->valid() || !validName(s->name)) throw std::runtime_error("Invalid sample or name");
        required += 4 + 8 + 4 + s->name.size() + (s->left.size() + s->right.size()) * 4;
    }
    if (required > maxBytes) throw std::runtime_error("Bank too large");
    Bytes out; out.reserve(required);
    out.insert(out.end(), magic.begin(), magic.end());
    put32(out, mode); put32(out, static_cast<std::uint32_t>(slotCount));
    for (const auto& s : pack.bank) {
        if (!s) { put32(out, 0); continue; }
        put32(out, static_cast<std::uint32_t>(s->left.size()));
        put32(out, s->right.empty() ? 1u : 2u);
        std::uint64_t bits; std::memcpy(&bits, &s->rate, 8); put64(out, bits);
        put32(out, static_cast<std::uint32_t>(s->name.size()));
        out.insert(out.end(), s->name.begin(), s->name.end());
        for (auto v : s->left) putFloat(out, v);
        for (auto v : s->right) putFloat(out, v);
    }
    put32(out, crc32(out.data(), out.size()));
    return out;
}

class Reader {
public:
    Reader(const std::uint8_t* d, std::size_t size) : data(d), len(size) {}
    void require(std::size_t count) const {
        if (count > len - pos) throw std::runtime_error("Truncated bank file");
    }
    std::uint32_t read32() {
        require(4); std::uint32_t r = 0;
        for (int j = 0; j < 4; ++j) r |= static_cast<std::uint32_t>(data[pos++]) << (8*j);
        return r;
    }
    std::uint64_t read64() {
        require(8); std::uint64_t r = 0;
        for (int j = 0; j < 8; ++j) r |= static_cast<std::uint64_t>(data[pos++]) << (8*j);
        return r;
    }
    float readFloat() {
        const auto bits = read32(); float v; std::memcpy(&v,&bits,4);
        if (!std::isfinite(v)) throw std::runtime_error("Non-finite audio sample");
        return v;
    }
    std::string name(std::size_t size) {
        if (size > maxNameBytes || size == 0) throw std::runtime_error("Invalid name size");
        require(size);
        std::string n(reinterpret_cast<const char*>(data + pos), size);
        pos += size;
        if (!validName(n)) throw std::runtime_error("Invalid UTF-8 sample name");
        return n;
    }
    void skip(std::size_t size) { require(size); pos += size; }
    bool done() const noexcept { return pos == len; }
private:
    const std::uint8_t* data;
    std::size_t len, pos = 0;
};

inline bool decode(const void* ptr, std::size_t n, Contents& output, std::string& error) {
    try {
        if (!ptr || n < headerBytes + slotCount * 4 + 4 || n > maxBytes)
            throw std::runtime_error("Invalid bank size");
        const auto* d = static_cast<const std::uint8_t*>(ptr);
        if (!std::equal(magic.begin(), magic.end(), d))
            throw std::runtime_error("Unknown .pulso format or version");
        Reader checksum(d + n - 4, 4);
        if (checksum.read32() != crc32(d, n-4)) throw std::runtime_error("Bank checksum failed");
        Reader read(d, n-4);
        read.skip(magic.size());
        const auto mode = read.read32(), slots = read.read32();
        if (mode > 2 || slots != slotCount) throw std::runtime_error("Invalid bank header");
        Contents next; next.mode = static_cast<Mode>(mode);
        for (auto& sample : next.bank) {
            const auto frames = read.read32();
            if (frames == 0) continue;
            const auto channels = read.read32();
            const auto bits = read.read64(); double sr; std::memcpy(&sr,&bits,8);
            if (frames > maxFrames || (channels != 1 && channels != 2) || !std::isfinite(sr) ||
                sr < 8000 || sr > 192000 || static_cast<double>(frames) / sr > maxSampleSeconds)
                throw std::runtime_error("Invalid sample length, channels or rate");
            const auto nameLen = read.read32();
            auto name = read.name(nameLen);
            read.require(static_cast<std::size_t>(frames) * channels * 4);
            auto s = std::make_shared<Sample>();
            s->name = std::move(name); s->rate = sr;
            s->left.resize(frames);
            for (auto& v : s->left) v = read.readFloat();
            if (channels == 2) {
                s->right.resize(frames);
                for (auto& v : s->right) v = read.readFloat();
            }
            if (!s->valid()) throw std::runtime_error("Invalid decoded sample");
            sample = std::move(s);
        }
        if (!read.done()) throw std::runtime_error("Unexpected trailing data");
        output = std::move(next); error.clear(); return true;
    } catch (const std::exception& e) {
        error = e.what(); return false;
    }
}
}
