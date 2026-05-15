#pragma once
#include <cstddef>
#include <cstdint>

// Distance attenuation + air absorption (one-pole low-pass).
// Operates on a mono signal block.
class DistanceProcessor {
public:
    DistanceProcessor(uint32_t sampleRate);

    // Set source distance in meters. Safe to call between blocks.
    void setDistance(float distanceMeters);

    // Process one block in place (or src != dst for out-of-place).
    void process(const float* in, float* out, std::size_t n);

private:
    uint32_t sampleRate;
    float gain;         // current amplitude scaling
    float alpha;        // current LPF coefficient
    float yPrev;        // LPF state

    void recompute();
    float currentDistance;
};