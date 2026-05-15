#include "distance.h"
#include <cmath>
#include <algorithm>

constexpr float REFERENCE_DISTANCE = 1.0f;      // meters
constexpr float MAX_CUTOFF_HZ      = 20000.0f;

DistanceProcessor::DistanceProcessor(uint32_t sr)
    : sampleRate(sr), gain(1.0f), alpha(1.0f), yPrev(0.0f), currentDistance(1.0f) {
    recompute();
}

void DistanceProcessor::setDistance(float d) {
    // Clamp to safe range; mostly to avoid divide-by-zero
    currentDistance = std::max(0.1f, d);
    recompute();
}

void DistanceProcessor::recompute() {
    // 1/r amplitude attenuation, normalized to reference distance
    gain = REFERENCE_DISTANCE / currentDistance;

    // Air absorption: cutoff drops with sqrt(distance)
    float cutoff = MAX_CUTOFF_HZ / std::sqrt(currentDistance);
    cutoff = std::min(cutoff, MAX_CUTOFF_HZ);

    // One-pole LPF coefficient
    alpha = 1.0f - std::exp(-2.0f * 3.14159265f * cutoff / static_cast<float>(sampleRate));
}

void DistanceProcessor::process(const float* in, float* out, std::size_t n) {
    const float a = alpha;
    const float g = gain;
    float y = yPrev;
    for (std::size_t i = 0; i < n; i++) {
        float x = in[i] * g;
        y = a * x + (1.0f - a) * y;
        out[i] = y;
    }
    yPrev = y;
}