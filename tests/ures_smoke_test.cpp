#include "ures/ures.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

float Rms(const std::vector<float>& samples) {
    double energy = 0.0;
    for (float sample : samples) {
        energy += static_cast<double>(sample) * static_cast<double>(sample);
    }
    return static_cast<float>(std::sqrt(energy / static_cast<double>(samples.size())));
}

std::vector<float> Sine(std::size_t count, float frequency_hz, float sample_rate_hz, float gain) {
    std::vector<float> out(count, 0.0F);
    constexpr float kPi = 3.14159265358979323846F;
    for (std::size_t index = 0; index < count; ++index) {
        out[index] = gain * std::sin(2.0F * kPi * frequency_hz * static_cast<float>(index) / sample_rate_hz);
    }
    return out;
}

}  // namespace

int main() {
    constexpr int kSampleRate = 16000;
    constexpr std::size_t kFrame = kSampleRate / 100;

    ures::Processor processor;
    const auto render = Sine(kFrame, 440.0F, static_cast<float>(kSampleRate), 0.35F);
    std::vector<float> echo = render;
    for (float& sample : echo) {
        sample *= 0.55F;
    }

    std::vector<float> output;
    ures::SideInfo echo_side;
    echo_side.render_activity_ema = 0.9F;
    for (int frame = 0; frame < 30; ++frame) {
        processor.ProcessFrame(echo, render, output, echo_side);
    }
    const float echo_in = Rms(echo);
    const float echo_out = Rms(output);
    if (!(echo_out < echo_in * 0.82F)) {
        std::cerr << "Echo suppression smoke test failed: in=" << echo_in << " out=" << echo_out << "\n";
        return EXIT_FAILURE;
    }

    processor.Reset();
    const auto speech = Sine(kFrame, 220.0F, static_cast<float>(kSampleRate), 0.24F);
    const std::vector<float> quiet_ref(kFrame, 0.0F);
    ures::SideInfo speech_side;
    speech_side.vad_active = true;
    speech_side.near_vad_probability = 0.9F;
    speech_side.near_vad_probability_ema = 0.9F;
    for (int frame = 0; frame < 30; ++frame) {
        processor.ProcessFrame(speech, quiet_ref, output, speech_side);
    }
    const float speech_out = Rms(output);
    if (!(speech_out > Rms(speech) * 0.65F)) {
        std::cerr << "Near speech preservation smoke test failed: in=" << Rms(speech) << " out=" << speech_out << "\n";
        return EXIT_FAILURE;
    }

    std::cout << "URES smoke test passed\n";
    return EXIT_SUCCESS;
}
