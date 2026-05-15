#include "reverb.h"

Reverb::Reverb(uint32_t sampleRate, float wet, float decay) {
    wetMix = wet;

    // Scale Schroeder's classic delay lengths from 44100 Hz to actual sampleRate
    auto scale = [&](int n44k) {
        return static_cast<std::size_t>(static_cast<double>(n44k) * sampleRate / 44100.0);
    };

    // Four parallel comb filters with incommensurate delays
    int combDelays[] = { 1116, 1188, 1277, 1356 };
    combs.resize(4);
    for (int i = 0; i < 4; i++) {
        combs[i].buffer.assign(scale(combDelays[i]), 0.0f);
        combs[i].writeIdx = 0;
        combs[i].feedback = decay;
    }

    // Two series all-pass filters
    int apDelays[] = { 225, 556 };
    allPasses.resize(2);
    for (int i = 0; i < 2; i++) {
        allPasses[i].buffer.assign(scale(apDelays[i]), 0.0f);
        allPasses[i].writeIdx = 0;
        allPasses[i].feedback = 0.7f;
    }
}

float Reverb::process(float in) {
    // Parallel combs
    float wet = 0.0f;
    for (auto& c : combs) wet += c.process(in);
    wet *= 0.25f;  // average of 4 combs

    // Series allpasses
    for (auto& ap : allPasses) wet = ap.process(wet);

    // Dry + wet mix
    return in * (1.0f - wetMix) + wet * wetMix;
}

void Reverb::process(const float* in, float* out, std::size_t n) {
    for (std::size_t i = 0; i < n; i++) {
        out[i] = process(in[i]);
    }
}

void Reverb::reset() {
    for (auto& c : combs) {
        std::fill(c.buffer.begin(), c.buffer.end(), 0.0f);
        c.writeIdx = 0;
    }
    for (auto& ap : allPasses) {
        std::fill(ap.buffer.begin(), ap.buffer.end(), 0.0f);
        ap.writeIdx = 0;
    }
}