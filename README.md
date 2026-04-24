# URES

**URES** means **User-Centric Residual Echo Suppression**.

It is a small real-time post-AEC processor for voice interaction systems. URES does not replace an acoustic echo canceller. It runs **after** an AEC and uses the AEC output plus the render/far-end reference to decide how much residual echo should be suppressed while preserving near-end speech.

```text
far-end render reference ─────┐
                              ├──> URES ──> enhanced near-end audio
mic after AEC ────────────────┘
```

The main idea is simple: do not optimize only for "quiet". Optimize for the user being heard.

## What URES Does

URES combines several lightweight real-time decisions:

- Render-reference activity tracking.
- Near-end speech observation.
- Frame correlation and peak-lag correlation.
- Echo-like / near-end-dominant / double-talk state smoothing.
- User-centric preservation scoring.
- Residual echo suppression.
- Light noise gating and speech compensation.

It exposes interpretable metrics that are useful for debugging live audio systems:

```text
far_end_leak_score
echo_like_score
double_talk_risk
nearend_dominant_confidence
preserve_preference
effective_strength
```

## What URES Is Not

URES is not:

- A full AEC implementation.
- A neural network model.
- A replacement for correct render/capture delay alignment.
- A virtual audio device, ALSA service, or robot UI.

Use WebRTC AEC, SpeexDSP, hardware AEC, or another echo canceller first. Then place URES behind it as a residual echo and speech-preservation layer.

## Build

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## C++ API

URES processes short PCM frames. A typical real-time setup uses 10 ms frames.

```cpp
#include "ures/ures.hpp"

ures::Processor processor;

std::vector<float> mic_after_aec(160);
std::vector<float> render_reference(160);
std::vector<float> output;

ures::SideInfo side;
side.vad_active = true;
side.near_vad_probability = 0.8f;
side.delay_stability_score = 1.0f;

ures::Metrics metrics = processor.ProcessFrame(
    mic_after_aec,
    render_reference,
    output,
    side);
```

Samples are expected to be floating-point PCM in `[-1.0, 1.0]`.

## WAV Demo

The demo accepts mono/stereo PCM16 WAV files. Stereo files are downmixed to mono.

```bash
cmake -S . -B build
cmake --build build -j

./build/ures_wav_demo \
  --mic mic_after_aec.wav \
  --ref render_reference.wav \
  --out enhanced.wav
```

The `--mic` input should ideally be the signal after your AEC. If you pass a raw microphone signal, URES can still attenuate correlated residuals, but it is not designed to replace the main echo canceller.

## Integration Pattern

Recommended chain:

```text
WebRTC AEC / SpeexDSP / hardware AEC
        ↓
      URES
        ↓
optional RNNoise / DTLN / ASR frontend
```

For live systems, keep delay alignment and render-reference timing stable. URES can smooth decision-making, but it cannot recover from a completely wrong reference stream.

## License

MIT License.

This repository intentionally contains only the standalone URES core and examples. It does not include robot-specific ALSA configuration, virtual sound cards, DTLN model files, private runtime data, or deployment scripts.
