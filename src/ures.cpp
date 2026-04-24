#include "ures/ures.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ures {
namespace {

float Clamp01(float value) {
    return std::clamp(value, 0.0F, 1.0F);
}

float DbToLinear(float db) {
    return std::pow(10.0F, db / 20.0F);
}

float SoftLimit(float sample) {
    return std::tanh(std::clamp(sample, -4.0F, 4.0F));
}

float EstimateDb(const float* samples, std::size_t sample_count) {
    if (samples == nullptr || sample_count == 0U) {
        return -96.0F;
    }
    double energy = 0.0;
    for (std::size_t index = 0; index < sample_count; ++index) {
        energy += static_cast<double>(samples[index]) * static_cast<double>(samples[index]);
    }
    const double rms = std::sqrt(energy / static_cast<double>(sample_count));
    return static_cast<float>(20.0 * std::log10(std::max(rms, 1.0e-6)));
}

float NormalizeDb(float db, float low, float high) {
    return Clamp01((db - low) / std::max(high - low, 1.0F));
}

float ComputeCorrelation(const float* left, const float* right, std::size_t sample_count) {
    if (left == nullptr || right == nullptr || sample_count < 32U) {
        return 0.0F;
    }

    double left_mean = 0.0;
    double right_mean = 0.0;
    for (std::size_t index = 0; index < sample_count; ++index) {
        left_mean += left[index];
        right_mean += right[index];
    }
    left_mean /= static_cast<double>(sample_count);
    right_mean /= static_cast<double>(sample_count);

    double numerator = 0.0;
    double left_energy = 0.0;
    double right_energy = 0.0;
    for (std::size_t index = 0; index < sample_count; ++index) {
        const double left_value = static_cast<double>(left[index]) - left_mean;
        const double right_value = static_cast<double>(right[index]) - right_mean;
        numerator += left_value * right_value;
        left_energy += left_value * left_value;
        right_energy += right_value * right_value;
    }
    const double denominator = std::sqrt(std::max(left_energy * right_energy, 1.0e-12));
    if (denominator <= 1.0e-12) {
        return 0.0F;
    }
    return static_cast<float>(std::clamp(numerator / denominator, -1.0, 1.0));
}

float ComputeShiftedCorrelation(
    const float* left,
    const float* right,
    std::size_t left_start,
    std::size_t right_start,
    std::size_t length) {
    return ComputeCorrelation(left + left_start, right + right_start, length);
}

float ComputePeakLagCorrelation(
    const float* left,
    const float* right,
    std::size_t sample_count,
    int max_lag_samples = 48) {
    if (left == nullptr || right == nullptr || sample_count < 48U) {
        return std::fabs(ComputeCorrelation(left, right, sample_count));
    }

    float best = 0.0F;
    const int safe_max_lag = std::min<int>(max_lag_samples, static_cast<int>(sample_count / 3U));
    for (int lag = -safe_max_lag; lag <= safe_max_lag; ++lag) {
        const std::size_t left_start = lag < 0 ? static_cast<std::size_t>(-lag) : 0U;
        const std::size_t right_start = lag > 0 ? static_cast<std::size_t>(lag) : 0U;
        const std::size_t window_length = sample_count - static_cast<std::size_t>(std::abs(lag));
        if (window_length < 48U) {
            continue;
        }
        best = std::max(best, std::fabs(ComputeShiftedCorrelation(
                                 left,
                                 right,
                                 left_start,
                                 right_start,
                                 window_length)));
    }
    return best;
}

std::array<float, 6> ExtractFeatures(const float* samples, std::size_t sample_count, float level_db) {
    std::array<float, 6> features{{0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F}};
    features[0] = NormalizeDb(level_db, -75.0F, -12.0F);
    if (samples == nullptr || sample_count == 0U) {
        return features;
    }

    double mean_abs = 0.0;
    double diff_abs = 0.0;
    double low_energy = 0.0;
    double mid_energy = 0.0;
    double high_energy = 0.0;
    double low_state = 0.0;
    double mid_state = 0.0;
    int zero_crossings = 0;
    float previous = samples[0];
    double peak = std::fabs(previous);

    for (std::size_t index = 0; index < sample_count; ++index) {
        const float sample = samples[index];
        peak = std::max(peak, static_cast<double>(std::fabs(sample)));
        mean_abs += std::fabs(sample);
        if (index > 0U) {
            diff_abs += std::fabs(sample - previous);
            if ((sample >= 0.0F) != (previous >= 0.0F)) {
                ++zero_crossings;
            }
        }

        low_state = (0.92 * low_state) + (0.08 * static_cast<double>(sample));
        const double low_component = low_state;
        const double mid_component = static_cast<double>(sample) - low_component;
        mid_state = (0.72 * mid_state) + (0.28 * mid_component);
        const double high_component = mid_component - mid_state;
        low_energy += std::fabs(low_component);
        mid_energy += std::fabs(mid_state);
        high_energy += std::fabs(high_component);
        previous = sample;
    }

    const double sample_count_f = static_cast<double>(sample_count);
    const double abs_floor = std::max(mean_abs / sample_count_f, 1.0e-6);
    const double band_sum = std::max(low_energy + mid_energy + high_energy, 1.0e-6);
    const double low_ratio = low_energy / band_sum;
    const double mid_ratio = mid_energy / band_sum;
    const double high_ratio = high_energy / band_sum;
    const double zcr = static_cast<double>(zero_crossings) / static_cast<double>(std::max<std::size_t>(sample_count - 1U, 1U));
    const double crest = std::min(peak / abs_floor, 8.0);
    const double texture = std::min(diff_abs / std::max(mean_abs, 1.0e-6), 4.0);

    features[1] = static_cast<float>((low_ratio * 2.0) - 1.0);
    features[2] = static_cast<float>((mid_ratio * 2.0) - 1.0);
    features[3] = static_cast<float>((high_ratio * 2.0) - 1.0);
    features[4] = static_cast<float>(std::clamp((zcr * 3.0) - 1.0, -1.0, 1.0));
    features[5] = static_cast<float>(std::clamp(((crest * 0.22) + (texture * 0.18)) - 1.0, -1.0, 1.0));
    return features;
}

float CosineSimilarity(const std::array<float, 6>& left, const std::array<float, 6>& right) {
    double numerator = 0.0;
    double left_norm = 0.0;
    double right_norm = 0.0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        numerator += static_cast<double>(left[index]) * static_cast<double>(right[index]);
        left_norm += static_cast<double>(left[index]) * static_cast<double>(left[index]);
        right_norm += static_cast<double>(right[index]) * static_cast<double>(right[index]);
    }
    const double denominator = std::sqrt(std::max(left_norm * right_norm, 1.0e-8));
    if (denominator <= 1.0e-8) {
        return 0.0F;
    }
    return static_cast<float>(std::clamp(numerator / denominator, -1.0, 1.0));
}

void ApplyNoiseGate(
    float* output,
    std::size_t sample_count,
    float input_db,
    bool vad_active,
    float voice_activity,
    float render_activity,
    float far_end_leak_score,
    float nearend_confidence) {
    if (output == nullptr || sample_count == 0U) {
        return;
    }

    const float leak_pressure = std::max(far_end_leak_score, Clamp01((render_activity - 0.08F) / 0.24F));
    if (!vad_active &&
        voice_activity < 0.10F &&
        render_activity < 0.08F &&
        nearend_confidence < 0.20F &&
        input_db <= -66.0F) {
        std::fill(output, output + sample_count, 0.0F);
        return;
    }

    const float quietness = Clamp01((-input_db - 34.0F) / 32.0F);
    float floor = 0.0025F + quietness * 0.0100F;
    if (vad_active || voice_activity > 0.55F) {
        floor *= 0.38F;
    } else if (render_activity < 0.08F) {
        floor *= 1.45F;
    }

    float low_level_gain = 0.55F - (0.48F * quietness);
    if (vad_active || voice_activity > 0.55F) {
        low_level_gain = std::max(low_level_gain, 0.64F);
    }
    if (!vad_active && leak_pressure < 0.12F) {
        low_level_gain *= 0.82F;
    }
    low_level_gain = std::clamp(low_level_gain, 0.05F, 0.95F);

    for (std::size_t index = 0; index < sample_count; ++index) {
        const float absolute = std::fabs(output[index]);
        if (absolute < floor * 0.30F) {
            output[index] = 0.0F;
        } else if (absolute < floor) {
            output[index] *= low_level_gain;
        }
    }
}

void ApplySpeechCompensation(
    float* output,
    std::size_t sample_count,
    bool speech_active,
    float voice_activity,
    float render_activity,
    float correlation,
    Processor::GainState& gain) {
    if (output == nullptr || sample_count == 0U) {
        return;
    }

    if (speech_active && voice_activity >= 0.50F) {
        ++gain.speech_frames;
        gain.silence_frames = 0;
        float desired_gain_db = 1.8F * Clamp01((voice_activity - 0.45F) / 0.45F);
        desired_gain_db *= 1.0F - (0.50F * Clamp01((correlation - 0.06F) / 0.18F));
        desired_gain_db *= 1.0F - (0.24F * render_activity);
        gain.target_gain = std::clamp(DbToLinear(desired_gain_db), 1.0F, 1.26F);
        const float smoothing = gain.speech_frames <= 8 ? 0.035F : 0.020F;
        gain.current_gain = ((1.0F - smoothing) * gain.current_gain) + (smoothing * gain.target_gain);
    } else {
        gain.speech_frames = 0;
        ++gain.silence_frames;
        gain.target_gain = 1.0F;
        gain.current_gain = (0.98F * gain.current_gain) + 0.02F;
    }
    gain.current_gain = std::clamp(gain.current_gain, 1.0F, 1.26F);

    float low_state = 0.0F;
    const float presence_amount = speech_active ? std::clamp(0.025F + 0.055F * voice_activity, 0.0F, 0.08F) : 0.0F;
    for (std::size_t index = 0; index < sample_count; ++index) {
        const float input = output[index] * gain.current_gain;
        low_state = (0.88F * low_state) + (0.12F * input);
        const float presence = input - low_state;
        output[index] = SoftLimit(input + presence * presence_amount * 0.45F);
    }
}

}  // namespace

Processor::Processor(Config config)
    : config_(config) {}

void Processor::Reset() {
    tracker_ = {};
    gain_ = {};
}

Metrics Processor::ProcessFrame(
    const std::vector<float>& mic_after_aec,
    const std::vector<float>& render_reference,
    std::vector<float>& output,
    const SideInfo& side_info) {
    output.resize(mic_after_aec.size());
    return ProcessFrame(
        mic_after_aec.data(),
        render_reference.empty() ? nullptr : render_reference.data(),
        output.data(),
        mic_after_aec.size(),
        side_info);
}

Metrics Processor::ProcessFrame(
    const float* mic_after_aec,
    const float* render_reference,
    float* output,
    std::size_t sample_count,
    const SideInfo& side_info) {
    Metrics metrics;
    if (mic_after_aec == nullptr || output == nullptr || sample_count == 0U) {
        return metrics;
    }
    std::copy(mic_after_aec, mic_after_aec + sample_count, output);

    std::vector<float> zero_reference;
    if (render_reference == nullptr) {
        zero_reference.assign(sample_count, 0.0F);
        render_reference = zero_reference.data();
    }

    metrics.input_db = EstimateDb(mic_after_aec, sample_count);
    metrics.render_db = EstimateDb(render_reference, sample_count);
    metrics.correlation = std::fabs(ComputeCorrelation(mic_after_aec, render_reference, sample_count));
    metrics.echo_corr_peak = ComputePeakLagCorrelation(mic_after_aec, render_reference, sample_count);
    metrics.render_activity = Clamp01((metrics.render_db + 72.0F) / 44.0F);
    const float input_activity = Clamp01((metrics.input_db + 70.0F) / 45.0F);
    metrics.voice_activity = std::max(
        side_info.vad_active ? std::max(side_info.near_vad_probability, input_activity) : input_activity,
        side_info.near_vad_probability_ema);

    const float legacy_far_end_leak_score = std::max(
        Clamp01((metrics.render_activity - 0.08F) / 0.25F),
        Clamp01((metrics.correlation - 0.05F) / 0.18F));
    const float render_activity_ema = std::max(side_info.render_activity_ema, metrics.render_activity);
    const float near_vad_probability_ema = std::max(side_info.near_vad_probability_ema, metrics.voice_activity * 0.72F);
    const float delay_stability_score = std::clamp(side_info.delay_stability_score, 0.0F, 1.0F);

    tracker_.echo_corr_peak_recent_max =
        std::max(metrics.echo_corr_peak, tracker_.echo_corr_peak_recent_max * 0.88F);
    const float echo_corr_score = Clamp01((metrics.echo_corr_peak - 0.08F) / 0.42F);
    const float echo_recent_score = Clamp01((tracker_.echo_corr_peak_recent_max - 0.10F) / 0.38F);

    const auto features = ExtractFeatures(mic_after_aec, sample_count, metrics.input_db);
    const bool candidate_clean_speech =
        side_info.vad_active &&
        metrics.voice_activity >= 0.55F &&
        metrics.input_db > -44.0F &&
        metrics.render_activity < 0.16F &&
        metrics.correlation < 0.10F;

    if (candidate_clean_speech) {
        if (tracker_.bootstrap_frames == 0) {
            tracker_.prototype = features;
        } else {
            const float update_alpha = tracker_.prototype_ready ? 0.06F : 0.16F;
            for (std::size_t index = 0; index < tracker_.prototype.size(); ++index) {
                tracker_.prototype[index] =
                    ((1.0F - update_alpha) * tracker_.prototype[index]) + (update_alpha * features[index]);
            }
        }
        ++tracker_.bootstrap_frames;
        if (tracker_.bootstrap_frames >= 8) {
            tracker_.prototype_ready = true;
        }
    } else if (!side_info.vad_active && tracker_.bootstrap_frames > 0) {
        tracker_.bootstrap_frames = std::max(0, tracker_.bootstrap_frames - 1);
    }

    float similarity = tracker_.prototype_ready
                           ? 0.5F * (CosineSimilarity(features, tracker_.prototype) + 1.0F)
                           : 0.0F;
    if (!tracker_.prototype_ready && tracker_.bootstrap_frames >= 4) {
        similarity = 0.42F + 0.05F * static_cast<float>(tracker_.bootstrap_frames - 4);
    }
    similarity = std::clamp(similarity, 0.0F, 1.0F);

    const float near_clean_speech_score = std::clamp(
        Clamp01((metrics.voice_activity - 0.48F) / 0.42F) *
            (1.0F - 0.62F * echo_corr_score) *
            (0.78F + 0.22F * delay_stability_score) *
            (side_info.capture_clipped ? 0.85F : 1.0F),
        0.0F,
        1.0F);
    const float echo_like_target = std::clamp(
        0.34F * render_activity_ema +
            0.30F * echo_corr_score +
            0.18F * Clamp01((metrics.correlation - 0.05F) / 0.18F) +
            0.16F * echo_recent_score +
            0.10F * (1.0F - delay_stability_score) +
            0.06F * (side_info.capture_clipped ? 1.0F : 0.0F) -
            0.28F * near_clean_speech_score,
        0.0F,
        1.0F);
    const float echo_smoothing = echo_like_target > tracker_.echo_like_ema ? 0.24F : 0.10F;
    tracker_.echo_like_ema =
        ((1.0F - echo_smoothing) * tracker_.echo_like_ema) + (echo_smoothing * echo_like_target);
    tracker_.echo_like_ema = std::clamp(tracker_.echo_like_ema, 0.0F, 1.0F);

    const float near_vad_gate = Clamp01((near_vad_probability_ema - 0.30F) / 0.42F);
    float nearend_target = std::clamp(
        near_vad_gate *
            (0.46F * Clamp01((metrics.voice_activity - 0.42F) / 0.40F) +
             0.24F * similarity +
             0.18F * (candidate_clean_speech ? 1.0F : 0.0F) +
             0.12F * delay_stability_score) -
            0.34F * tracker_.echo_like_ema -
            0.14F * render_activity_ema -
            0.10F * (side_info.capture_clipped ? 1.0F : 0.0F),
        0.0F,
        1.0F);
    if (!side_info.vad_active && near_vad_probability_ema < 0.48F) {
        nearend_target = std::min(nearend_target, 0.12F + 0.20F * near_vad_gate);
    }
    const float nearend_smoothing =
        nearend_target > tracker_.nearend_dominant_ema
            ? (side_info.vad_active ? 0.18F : 0.06F)
            : (near_vad_probability_ema < 0.40F ? 0.26F : 0.10F);
    tracker_.nearend_dominant_ema =
        ((1.0F - nearend_smoothing) * tracker_.nearend_dominant_ema) + (nearend_smoothing * nearend_target);
    tracker_.nearend_dominant_ema = std::clamp(tracker_.nearend_dominant_ema, 0.0F, 1.0F);

    const float ambiguity = 1.0F - Clamp01(std::fabs(tracker_.echo_like_ema - tracker_.nearend_dominant_ema) / 0.55F);
    float double_talk_target = std::clamp(
        render_activity_ema * std::max(tracker_.nearend_dominant_ema, near_vad_probability_ema * 0.76F) *
            (0.55F + 0.45F * ambiguity),
        0.0F,
        1.0F);
    if (tracker_.echo_like_ema > 0.70F && tracker_.nearend_dominant_ema < 0.22F) {
        double_talk_target *= 0.55F;
    }
    if (tracker_.nearend_dominant_ema > 0.70F && tracker_.echo_like_ema < 0.20F) {
        double_talk_target *= 0.45F;
    }
    const float double_talk_smoothing = double_talk_target > tracker_.double_talk_risk_ema ? 0.22F : 0.08F;
    tracker_.double_talk_risk_ema =
        ((1.0F - double_talk_smoothing) * tracker_.double_talk_risk_ema) + (double_talk_smoothing * double_talk_target);
    tracker_.double_talk_risk_ema = std::clamp(tracker_.double_talk_risk_ema, 0.0F, 1.0F);
    if (tracker_.double_talk_risk_ema >= 0.56F) {
        tracker_.double_talk_hold_frames = std::min(tracker_.double_talk_hold_frames + 2, 24);
    } else if (tracker_.double_talk_hold_frames > 0) {
        --tracker_.double_talk_hold_frames;
    }

    metrics.echo_like_score = tracker_.echo_like_ema;
    metrics.double_talk_risk =
        tracker_.double_talk_hold_frames > 0 ? std::max(tracker_.double_talk_risk_ema, 0.52F) : tracker_.double_talk_risk_ema;
    metrics.nearend_dominant_confidence = tracker_.nearend_dominant_ema;
    metrics.far_end_leak_score = std::clamp(
        (0.55F * legacy_far_end_leak_score) + (0.45F * tracker_.echo_like_ema),
        0.0F,
        1.0F);

    float target_confidence = 0.0F;
    if (side_info.vad_active) {
        target_confidence =
            0.18F +
            0.46F * metrics.voice_activity +
            0.32F * similarity +
            0.10F * (candidate_clean_speech ? 1.0F : 0.0F) -
            0.52F * metrics.far_end_leak_score +
            0.12F * tracker_.nearend_dominant_ema;
        target_confidence = std::clamp(target_confidence, 0.0F, 1.0F);
    }
    const float confidence_smoothing = side_info.vad_active ? 0.14F : 0.05F;
    tracker_.smoothed_confidence =
        ((1.0F - confidence_smoothing) * tracker_.smoothed_confidence) + (confidence_smoothing * target_confidence);
    tracker_.smoothed_confidence = std::clamp(tracker_.smoothed_confidence, 0.0F, 1.0F);
    metrics.dominant_speaker_confidence = std::clamp(
        tracker_.smoothed_confidence +
            ((side_info.vad_active || near_vad_probability_ema >= 0.58F) ? 0.10F * tracker_.nearend_dominant_ema : 0.0F),
        0.0F,
        1.0F);

    const bool near_single_talk =
        side_info.vad_active &&
        metrics.nearend_dominant_confidence >= 0.50F &&
        metrics.far_end_leak_score < 0.24F;
    const bool double_talk = metrics.double_talk_risk >= 0.56F;
    metrics.likely_false_near_vad =
        side_info.vad_active &&
        metrics.render_activity > 0.16F &&
        metrics.echo_like_score >= 0.30F &&
        metrics.nearend_dominant_confidence < 0.52F &&
        metrics.double_talk_risk < 0.72F;
    metrics.preserve_preference = std::clamp(
        0.40F +
            0.24F * metrics.voice_activity +
            0.20F * metrics.dominant_speaker_confidence +
            0.18F * metrics.nearend_dominant_confidence +
            0.20F * (near_single_talk ? 1.0F : 0.0F) -
            0.24F * metrics.far_end_leak_score -
            0.12F * metrics.echo_like_score -
            0.24F * (metrics.likely_false_near_vad ? 1.0F : 0.0F) -
            0.12F * (double_talk ? 1.0F : 0.0F),
        0.18F,
        0.96F);

    const float base_strength = std::clamp(config_.post_aec_strength, 0.08F, 0.88F);
    float strength = base_strength * (0.30F + 0.52F * std::max(metrics.render_activity, metrics.correlation));
    if (side_info.vad_active) {
        strength *= 0.32F + 0.24F * (1.0F - metrics.preserve_preference) + 0.12F * metrics.far_end_leak_score;
        if (near_single_talk) {
            strength *= 0.68F;
        }
        if (double_talk) {
            strength *= 0.82F;
        }
        if (metrics.likely_false_near_vad) {
            strength = std::clamp(
                std::max(
                    strength * 1.55F + 0.08F,
                    0.34F + 0.40F * metrics.echo_like_score + 0.18F * metrics.far_end_leak_score),
                0.18F,
                0.82F);
        }
    } else if (metrics.render_activity > 0.18F) {
        strength *= 0.88F;
    }
    metrics.effective_strength = std::clamp(strength, 0.06F, 0.58F);

    float ref_peak = 0.01F;
    for (std::size_t index = 0; index < sample_count; ++index) {
        ref_peak = std::max(ref_peak, std::fabs(render_reference[index]));
    }

    for (std::size_t index = 0; index < sample_count; ++index) {
        float sample = output[index];
        const float ref_factor = std::clamp(std::fabs(render_reference[index]) / ref_peak, 0.0F, 1.0F);
        float suppression = metrics.effective_strength * (0.28F + 0.68F * std::max(ref_factor, metrics.correlation));
        if (side_info.vad_active) {
            suppression *= 0.38F + 0.34F * (1.0F - metrics.preserve_preference);
        } else {
            suppression *= 0.82F + 0.26F * metrics.render_activity;
        }

        if (std::fabs(sample) < 0.018F) {
            sample *= std::max(0.12F, 1.0F - suppression * 1.18F);
        } else if (metrics.likely_false_near_vad) {
            sample *= std::max(0.10F, 1.0F - suppression * (1.02F + 0.30F * metrics.echo_like_score));
        } else if (!side_info.vad_active) {
            sample *= std::max(0.24F, 1.0F - suppression * 0.74F);
        } else if (metrics.correlation > 0.14F && metrics.render_activity > 0.22F) {
            sample *= std::max(0.60F, 1.0F - suppression * 0.24F);
        }
        output[index] = SoftLimit(sample);
    }

    if (config_.noise_gate_enabled) {
        ApplyNoiseGate(
            output,
            sample_count,
            metrics.input_db,
            side_info.vad_active,
            metrics.voice_activity,
            metrics.render_activity,
            metrics.far_end_leak_score,
            metrics.nearend_dominant_confidence);
    }
    if (config_.speech_compensation_enabled) {
        ApplySpeechCompensation(
            output,
            sample_count,
            side_info.vad_active || metrics.nearend_dominant_confidence > 0.50F,
            metrics.voice_activity,
            metrics.render_activity,
            metrics.correlation,
            gain_);
    }
    return metrics;
}

}  // namespace ures
