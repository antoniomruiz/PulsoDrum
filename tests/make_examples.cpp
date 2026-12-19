#include "DrumEngine.h"
#include <fstream>
#include <filesystem>
#include <iostream>
using namespace pulso;

void le16(std::ostream& out, std::uint16_t v) {
    out.put(static_cast<char>(v & 255)); out.put(static_cast<char>((v >> 8) & 255));
}
void le32(std::ostream& out, std::uint32_t v) {
    le16(out, static_cast<std::uint16_t>(v & 65535)); le16(out, static_cast<std::uint16_t>(v >> 16));
}
void wav(const std::filesystem::path& path, const std::vector<float>& data) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot write WAV");
    const auto bytes = static_cast<std::uint32_t>(2 * data.size());
    out.write("RIFF",4); le32(out,36+bytes); out.write("WAVEfmt ",8); le32(out,16);
    le16(out,1); le16(out,1); le32(out,48000); le32(out,96000); le16(out,2); le16(out,16);
    out.write("data",4); le32(out,bytes);
    for (const auto value : data) {
        const auto v = static_cast<std::int16_t>(std::lround(32767 * std::clamp(value,-1.0f,1.0f)));
        le16(out, static_cast<std::uint16_t>(v));
    }
    if (!out) throw std::runtime_error("WAV write error");
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "Provide output directory\n"; return 1; }
    const std::filesystem::path dest(argv[1]); std::filesystem::create_directories(dest);
    const auto kick=makeDemo(Demo::kick), snare=makeDemo(Demo::snare), tom=makeDemo(Demo::tom);
    wav(dest/"Pulso-Kick.wav",kick->left);
    wav(dest/"Pulso-Snare.wav",snare->left);
    wav(dest/"Pulso-Tom.wav",tom->left);
    std::vector<float> track(48000*4);
    for(int j=0;j<7;++j) {
        auto start=static_cast<std::size_t>(4800+24000*j);
        const float amp = j%3==0 ? 0.85f : j%3==1 ? 0.55f : 0.32f;
        for(std::size_t k=0;k<snare->left.size() && start+k<track.size();++k) track[start+k]+=amp*snare->left[k];
    }
    wav(dest/"Prueba-caja-7-golpes.wav",track);
}
