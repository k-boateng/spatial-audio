#pragma once
#include <vector>
#include <string>
#include <cstdint>

struct WavData {
    std::vector<float> samples;  // Audio samples normalized to [-1.0, 1.0]
    uint32_t sampleRate = 0;      // e.g. 44100
    uint16_t numChannels = 0;     // 1 = mono, 2 = stereo
    uint16_t bitsPerSample = 0;   // 16 for our supported case
};

WavData loadWav(const std::string& path);