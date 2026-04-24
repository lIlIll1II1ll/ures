#include "ures/ures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct WavData {
    int sample_rate_hz{0};
    std::vector<float> samples;
};

uint16_t ReadU16(std::istream& stream) {
    uint8_t bytes[2]{};
    stream.read(reinterpret_cast<char*>(bytes), 2);
    return static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
}

uint32_t ReadU32(std::istream& stream) {
    uint8_t bytes[4]{};
    stream.read(reinterpret_cast<char*>(bytes), 4);
    return static_cast<uint32_t>(bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (bytes[3] << 24));
}

void WriteU16(std::ostream& stream, uint16_t value) {
    const uint8_t bytes[2]{
        static_cast<uint8_t>(value & 0xffU),
        static_cast<uint8_t>((value >> 8) & 0xffU),
    };
    stream.write(reinterpret_cast<const char*>(bytes), 2);
}

void WriteU32(std::ostream& stream, uint32_t value) {
    const uint8_t bytes[4]{
        static_cast<uint8_t>(value & 0xffU),
        static_cast<uint8_t>((value >> 8) & 0xffU),
        static_cast<uint8_t>((value >> 16) & 0xffU),
        static_cast<uint8_t>((value >> 24) & 0xffU),
    };
    stream.write(reinterpret_cast<const char*>(bytes), 4);
}

WavData ReadWav16Mono(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot open WAV file: " + path);
    }

    char riff[4]{};
    stream.read(riff, 4);
    (void)ReadU32(stream);
    char wave[4]{};
    stream.read(wave, 4);
    if (std::strncmp(riff, "RIFF", 4) != 0 || std::strncmp(wave, "WAVE", 4) != 0) {
        throw std::runtime_error("Not a RIFF/WAVE file: " + path);
    }

    int sample_rate = 0;
    uint16_t channels = 0;
    uint16_t bits_per_sample = 0;
    std::vector<int16_t> pcm;

    while (stream && !stream.eof()) {
        char chunk_id[4]{};
        stream.read(chunk_id, 4);
        if (stream.gcount() != 4) {
            break;
        }
        const uint32_t chunk_size = ReadU32(stream);
        const std::string id(chunk_id, chunk_id + 4);

        if (id == "fmt ") {
            const uint16_t audio_format = ReadU16(stream);
            channels = ReadU16(stream);
            sample_rate = static_cast<int>(ReadU32(stream));
            (void)ReadU32(stream);
            (void)ReadU16(stream);
            bits_per_sample = ReadU16(stream);
            if (chunk_size > 16) {
                stream.seekg(static_cast<std::streamoff>(chunk_size - 16), std::ios::cur);
            }
            if (audio_format != 1 || bits_per_sample != 16 || channels == 0) {
                throw std::runtime_error("Only PCM16 WAV is supported: " + path);
            }
        } else if (id == "data") {
            if (channels == 0 || bits_per_sample != 16) {
                throw std::runtime_error("WAV data appears before supported fmt chunk: " + path);
            }
            const std::size_t sample_words = chunk_size / 2U;
            std::vector<int16_t> interleaved(sample_words);
            stream.read(reinterpret_cast<char*>(interleaved.data()), static_cast<std::streamsize>(sample_words * 2U));
            pcm.reserve(sample_words / channels);
            for (std::size_t index = 0; index + channels <= interleaved.size(); index += channels) {
                int sum = 0;
                for (uint16_t ch = 0; ch < channels; ++ch) {
                    sum += interleaved[index + ch];
                }
                pcm.push_back(static_cast<int16_t>(sum / static_cast<int>(channels)));
            }
        } else {
            stream.seekg(static_cast<std::streamoff>(chunk_size), std::ios::cur);
        }

        if ((chunk_size % 2U) == 1U) {
            stream.seekg(1, std::ios::cur);
        }
    }

    if (sample_rate <= 0 || pcm.empty()) {
        throw std::runtime_error("No PCM data found in WAV: " + path);
    }

    WavData out;
    out.sample_rate_hz = sample_rate;
    out.samples.resize(pcm.size());
    for (std::size_t index = 0; index < pcm.size(); ++index) {
        out.samples[index] = static_cast<float>(pcm[index]) / 32768.0F;
    }
    return out;
}

void WriteWav16Mono(const std::string& path, const WavData& wav) {
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot write WAV file: " + path);
    }

    const uint32_t data_bytes = static_cast<uint32_t>(wav.samples.size() * 2U);
    stream.write("RIFF", 4);
    WriteU32(stream, 36U + data_bytes);
    stream.write("WAVE", 4);
    stream.write("fmt ", 4);
    WriteU32(stream, 16U);
    WriteU16(stream, 1U);
    WriteU16(stream, 1U);
    WriteU32(stream, static_cast<uint32_t>(wav.sample_rate_hz));
    WriteU32(stream, static_cast<uint32_t>(wav.sample_rate_hz * 2));
    WriteU16(stream, 2U);
    WriteU16(stream, 16U);
    stream.write("data", 4);
    WriteU32(stream, data_bytes);

    for (float sample : wav.samples) {
        const float clipped = std::clamp(sample, -1.0F, 0.999969F);
        const auto pcm = static_cast<int16_t>(std::lrint(clipped * 32767.0F));
        stream.write(reinterpret_cast<const char*>(&pcm), 2);
    }
}

std::string ArgValue(int argc, char** argv, const std::string& name) {
    for (int index = 1; index + 1 < argc; ++index) {
        if (argv[index] == name) {
            return argv[index + 1];
        }
    }
    return {};
}

void PrintUsage() {
    std::cerr << "Usage: ures_wav_demo --mic mic_after_aec.wav --ref render_reference.wav --out output.wav\n";
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mic_path = ArgValue(argc, argv, "--mic");
    const std::string ref_path = ArgValue(argc, argv, "--ref");
    const std::string out_path = ArgValue(argc, argv, "--out");
    if (mic_path.empty() || ref_path.empty() || out_path.empty()) {
        PrintUsage();
        return 2;
    }

    try {
        WavData mic = ReadWav16Mono(mic_path);
        WavData ref = ReadWav16Mono(ref_path);
        if (mic.sample_rate_hz != ref.sample_rate_hz) {
            throw std::runtime_error("Input WAV files must have the same sample rate");
        }

        const std::size_t frame_size = static_cast<std::size_t>(std::max(1, mic.sample_rate_hz / 100));
        const std::size_t total = mic.samples.size();
        ref.samples.resize(total, 0.0F);
        WavData out;
        out.sample_rate_hz = mic.sample_rate_hz;
        out.samples.assign(total, 0.0F);

        ures::Processor processor({0.42F, true, true, mic.sample_rate_hz});
        double avg_echo_like = 0.0;
        double avg_double_talk = 0.0;
        int frames = 0;
        for (std::size_t offset = 0; offset < total; offset += frame_size) {
            const std::size_t count = std::min(frame_size, total - offset);
            ures::SideInfo side;
            side.vad_active = false;
            side.delay_stability_score = 1.0F;
            const auto metrics = processor.ProcessFrame(
                mic.samples.data() + offset,
                ref.samples.data() + offset,
                out.samples.data() + offset,
                count,
                side);
            avg_echo_like += metrics.echo_like_score;
            avg_double_talk += metrics.double_talk_risk;
            ++frames;
        }
        WriteWav16Mono(out_path, out);

        std::cout << "URES processed " << frames << " frames at " << mic.sample_rate_hz << " Hz\n";
        if (frames > 0) {
            std::cout << "avg_echo_like_score=" << (avg_echo_like / frames)
                      << " avg_double_talk_risk=" << (avg_double_talk / frames) << "\n";
        }
        std::cout << "output=" << out_path << "\n";
    } catch (const std::exception& ex) {
        std::cerr << "ures_wav_demo: " << ex.what() << "\n";
        return 1;
    }

    return 0;
}
