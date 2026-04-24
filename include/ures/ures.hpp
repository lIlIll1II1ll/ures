#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace ures {

struct Config {
    float post_aec_strength{0.42F};
    bool noise_gate_enabled{true};
    bool speech_compensation_enabled{true};
    int sample_rate_hz{16000};
};

struct SideInfo {
    bool vad_active{false};
    float near_vad_probability{0.0F};
    float near_vad_probability_ema{0.0F};
    float render_activity_ema{0.0F};
    float delay_stability_score{1.0F};
    bool capture_clipped{false};
    bool aec_ready{true};
};

struct Metrics {
    float input_db{-96.0F};
    float render_db{-96.0F};
    float correlation{0.0F};
    float echo_corr_peak{0.0F};
    float render_activity{0.0F};
    float voice_activity{0.0F};
    float far_end_leak_score{0.0F};
    float echo_like_score{0.0F};
    float double_talk_risk{0.0F};
    float nearend_dominant_confidence{0.0F};
    float dominant_speaker_confidence{0.0F};
    float preserve_preference{0.0F};
    float effective_strength{0.0F};
    bool likely_false_near_vad{false};
};

class Processor {
  public:
    struct GainState {
        float current_gain{1.0F};
        float target_gain{1.0F};
        int speech_frames{0};
        int silence_frames{0};
    };

    explicit Processor(Config config = {});

    void Reset();

    Metrics ProcessFrame(
        const float* mic_after_aec,
        const float* render_reference,
        float* output,
        std::size_t sample_count,
        const SideInfo& side_info = {});

    Metrics ProcessFrame(
        const std::vector<float>& mic_after_aec,
        const std::vector<float>& render_reference,
        std::vector<float>& output,
        const SideInfo& side_info = {});

  private:
    struct TrackerState {
        std::array<float, 6> prototype{};
        bool prototype_ready{false};
        int bootstrap_frames{0};
        int hold_frames{0};
        float smoothed_confidence{0.0F};
        float echo_like_ema{0.0F};
        float nearend_dominant_ema{0.0F};
        float double_talk_risk_ema{0.0F};
        float echo_corr_peak_recent_max{0.0F};
        int double_talk_hold_frames{0};
    };

    Config config_{};
    TrackerState tracker_{};
    GainState gain_{};
};

}  // namespace ures
